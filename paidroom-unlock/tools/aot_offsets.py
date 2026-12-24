#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""从 Flutter AOT 快照生成付费房补丁偏移。

用法（电脑上，macOS/Linux）：
  python3 tools/aot_offsets.py --ipa 91直播_4.3.8_收费房解锁.ipa \
      --blutter ~/tools/blutter/blutter.py --out-dir .
  # 已有 blutter 输出目录时：
  python3 tools/aot_offsets.py --app Payload/JYZB.app/Frameworks/App.framework/App \
      --blutter-output /path/blutter_out --out-dir .

产物：
  offsets.h        给 Theos tweak 编译
  frida/offsets.js 给 frida/paidroom.js 加载（frida -l offsets.js -l paidroom.js）
"""
import argparse
import json
import os
import plistlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

# (显示名, 函数名正则, 补丁种类)
TARGETS = [
    ("_needPay",               r"_needPay(?:@\d+)?",              "false"),
    ("n3edPay",               r"n3edPay(?:@\d+)?",              "false"),
    ("isPreviewExpired2",     r"isPreviewExpired2(?:@\d+)?",    "false"),
    ("isPreviewExpired",      r"isPreviewExpired(?:@\d+)?",     "false"),
    ("isPreviewFinishedFor",  r"isPreviewFinishedFor(?:@\d+)?", "false"),
    ("isPreviewing2",         r"isPreviewing2(?:@\d+)?",        "true"),
    ("isPreviewingFor",       r"isPreviewingFor(?:@\d+)?",      "true"),
    ("_updatePreviewCountdown", r"_updatePreviewCountdown(?:@\d+)?", "nop"),
    ("_startPreviewTimer",    r"_startPreviewTimer(?:@\d+)?",   "nop"),
]

SUFFIXES = (".txt", ".asm", ".s", ".dis", ".log", ".dart", ".json")


def macho_slice(data):
    """返回 (slice_bytes, is_fat)。fat 文件取 arm64 切片。"""
    magic = struct.unpack_from(">I", data, 0)[0]
    if magic == 0xCAFEBABE:
        n = struct.unpack_from(">I", data, 4)[0]
        for i in range(n):
            cputype, cpusub, off, size, align = struct.unpack_from(">IIIII", data, 8 + i * 20)
            if cputype == 0x0100000C:  # CPU_TYPE_ARM64
                return data[off:off + size], True
        raise SystemExit("fat 二进制里没有 arm64 切片")
    return data, False


def text_range(slice_bytes):
    """解析 __TEXT,__text 的 (vmaddr, size)。"""
    magic = struct.unpack_from("<I", slice_bytes, 0)[0]
    if magic != 0xFEEDFACF:
        raise SystemExit("不是 64 位 Mach-O: %08x" % magic)
    ncmds = struct.unpack_from("<I", slice_bytes, 16)[0]
    off = 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", slice_bytes, off)
        if cmd == 0x19:  # LC_SEGMENT_64
            nsects = struct.unpack_from("<I", slice_bytes, off + 64)[0]
            so = off + 72
            for _ in range(nsects):
                sect = slice_bytes[so:so + 16].split(b"\0")[0].decode()
                seg = slice_bytes[so + 16:so + 32].split(b"\0")[0].decode()
                addr, sz = struct.unpack_from("<QQ", slice_bytes, so + 32)
                if seg == "__TEXT" and sect == "__text":
                    return addr, sz
                so += 80
        off += size
    raise SystemExit("找不到 __TEXT,__text")


def extract_app_from_ipa(ipa_path, workdir):
    with zipfile.ZipFile(ipa_path) as z:
        names = [n for n in z.namelist() if n.endswith("Frameworks/App.framework/App")]
        if not names:
            raise SystemExit("IPA 里找不到 App.framework/App")
        name = names[0]
        dst = os.path.join(workdir, "App.aot")
        with z.open(name) as src, open(dst, "wb") as out:
            shutil.copyfileobj(src, out)
        return dst


def run_blutter(blutter_py, app_file, outdir):
    cmd = [sys.executable, blutter_py, app_file, outdir]
    print("[*] 运行:", " ".join(cmd))
    r = subprocess.run(cmd, cwd=os.path.dirname(os.path.abspath(blutter_py)) or None)
    if r.returncode != 0:
        raise SystemExit("blutter 失败 (exit %d)。跑完后可用 --blutter-output 指向输出目录。" % r.returncode)


HEX_RE = re.compile(r"0x[0-9a-fA-F]+|(?<![0-9A-Za-z_])[0-9a-fA-F]{6,16}(?![0-9A-Za-z_])")


def to_vma(token, text_addr, text_size):
    s = token[2:] if token.lower().startswith("0x") else token
    try:
        v = int(s, 16)
    except ValueError:
        return None
    if text_addr <= v < text_addr + text_size:
        return v
    if 0 <= v < text_size:
        return text_addr + v
    return None


ADDR_RE = re.compile(r"addr:\s*(0x[0-9a-fA-F]+)")


def scan_dir(root, text_addr, text_size):
    """流式扫描 blutter 的 asm 输出。

    blutter 的函数头格式（DartFunction::PrintHead）：
        bool _needPay@2133391581() {
          // ** addr: 0x9a120, size: 0x1b0
    因此名字与地址不在同一行：命中名字后向下看 3 行找 `addr:`。
    同时兼容 `0x9a120  _needPay` 这种同一行格式。
    """
    hits = {label: [] for label, _, _ in TARGETS}
    compiled = [(label, re.compile(rx), kind) for label, rx, kind in TARGETS]

    def add(label, vma, name, path, text):
        if not any(h[0] == vma for h in hits[label]):
            hits[label].append((vma, name, path, text))

    for dirpath, _, files in os.walk(root):
        for fn in files:
            if not fn.lower().endswith(SUFFIXES):
                continue
            path = os.path.join(dirpath, fn)
            try:
                if os.path.getsize(path) > 400 * 1024 * 1024:
                    continue
            except OSError:
                continue
            try:
                with open(path, "r", errors="ignore") as f:
                    pending = []  # [(label, name, lines_left)]
                    for line in f:
                        if pending:
                            still = []
                            for label, name, left in pending:
                                m = ADDR_RE.search(line)
                                if m:
                                    vma = to_vma(m.group(1), text_addr, text_size)
                                    if vma is not None:
                                        add(label, vma, name, path, line.strip()[:180])
                                elif left > 1:
                                    still.append((label, name, left - 1))
                            pending = still

                        low = line.lower()
                        if not ("pay" in low or "preview" in low):
                            continue
                        for label, rx, kind in compiled:
                            m = rx.search(line)
                            if not m:
                                continue
                            # 1) 同一行格式：名字前紧挨着地址
                            same = None
                            for t in HEX_RE.finditer(line):
                                gap = m.start() - t.end()
                                if -1 <= gap <= 4:
                                    v = to_vma(t.group(0), text_addr, text_size)
                                    if v is not None:
                                        same = v
                                        break
                            if same is not None:
                                add(label, same, m.group(0), path, line.strip()[:180])
                                continue
                            # 2) blutter 格式：后续行里的 addr:
                            pending.append((label, m.group(0), 3))
            except OSError:
                continue
    return hits


def write_outputs(chosen, out_dir):
    header = os.path.join(out_dir, "offsets.h")
    js = os.path.join(out_dir, "frida", "offsets.js")
    os.makedirs(os.path.dirname(js), exist_ok=True)

    with open(header, "w") as f:
        f.write("#ifndef PAIDROOM_OFFSETS_H\n#define PAIDROOM_OFFSETS_H\n")
        f.write("typedef enum { AOT_PATCH_FALSE = 0, AOT_PATCH_TRUE = 1, AOT_PATCH_NOP = 2 } aot_patch_kind_t;\n")
        f.write("typedef struct { const char *name; unsigned int rva; aot_patch_kind_t kind; } aot_patch_t;\n")
        f.write("static const aot_patch_t g_aot_patches[] = {\n")
        for name, rva, kind in chosen:
            k = {"false": "AOT_PATCH_FALSE", "true": "AOT_PATCH_TRUE", "nop": "AOT_PATCH_NOP"}[kind]
            f.write('    { "%s", 0x%08xu, %s },\n' % (name, rva, k))
        f.write("};\n#endif\n")

    with open(js, "w") as f:
        f.write("globalThis.OFFSETS = { patches: [\n")
        for name, rva, kind in chosen:
            f.write('    { name: %s, rva: 0x%x, kind: "%s" },\n' % (json.dumps(name), rva, kind))
        f.write("] };\n")
    print("[*] 已写入", header, "和", js)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ipa", help="原始 IPA（从中提取 App.framework/App）")
    ap.add_argument("--app", help="已提取的 App.framework/App 文件")
    ap.add_argument("--blutter", help="blutter.py 路径（自动运行）")
    ap.add_argument("--blutter-output", help="已有 blutter 输出目录")
    ap.add_argument("--out-dir", default=".", help="工程根目录（写 offsets.h 与 frida/offsets.js）")
    ap.add_argument("--extra", action="append", default=[],
                    help="手工追加偏移 name=0xRVA:false（可多次）")
    ap.add_argument("--allow-missing", action="store_true", help="_needPay 未命中时仍继续")
    args = ap.parse_args()

    tmp = tempfile.mkdtemp(prefix="paidroom_")
    try:
        app_file = args.app
        if not app_file and args.ipa:
            app_file = extract_app_from_ipa(args.ipa, tmp)
            print("[*] 提取 AOT:", app_file)
        if not app_file or not os.path.isfile(app_file):
            raise SystemExit("需要 --app 或 --ipa")

        data = open(app_file, "rb").read()
        sl, is_fat = macho_slice(data)
        text_addr, text_size = text_range(sl)
        print("[*] __TEXT,__text vmaddr=0x%x size=0x%x fat=%s" % (text_addr, text_size, is_fat))

        # blutter 更常吃薄片；给一份薄切片
        thin = os.path.join(tmp, "App.arm64")
        open(thin, "wb").write(sl)

        outroot = args.blutter_output
        if not outroot and args.blutter:
            outroot = os.path.join(tmp, "blutter_out")
            run_blutter(args.blutter, thin, outroot)
        if not outroot:
            raise SystemExit("需要 --blutter 或 --blutter-output")

        hits = scan_dir(outroot, text_addr, text_size)
        chosen = []
        missing_req = False
        for label, rx, kind in TARGETS:
            cand = hits[label]
            if not cand:
                print("[ ] %-24s 未找到" % label)
                if label == "_needPay":
                    missing_req = True
                continue
            # 多处命中时，打印所有候选并要求人工确认（取第一个并给出提示）
            if len(cand) > 1:
                print("[!] %s 有多个候选: %s" % (label, ", ".join("0x%x" % c[0] for c in cand)))
            vma, name, path, line = cand[0]
            chosen.append((name, vma, kind))
            print("[+] %-24s 0x%-8x %-28s %s" % (label, vma, name, os.path.basename(path)))

        for e in args.extra:
            try:
                nm, rest = e.rsplit("=", 1)
                rv, kd = rest.split(":")
                chosen.append((nm, int(rv, 0), kd))
                print("[+] 手工 %-24s 0x%x %s" % (nm, int(rv, 0), kd))
            except Exception:
                raise SystemExit("--extra 格式应为 name=0xRVA:false")

        if missing_req and not args.allow_missing:
            print("\n[!] 没有找到 _needPay。检查 blutter 输出里是否存在该函数名，"
                  "或人工确认后用 --extra _needPay@xxxx=0xRVA:false 追加。")
            sys.exit(2)
        if not chosen:
            raise SystemExit("没有可写入的补丁")

        write_outputs(chosen, args.out_dir)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    main()
