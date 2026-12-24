#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把 PaidRoomUnlock.dylib 注入 IPA 并（可选）重签。

用法（macOS / Linux，需 Python 3.9+）：
  python3 tools/inject_ipa.py --ipa 91直播_4.3.8_收费房解锁.ipa \
      --dylib .theos/obj/PaidRoomUnlock.dylib --out 91直播_4.3.8_unlocked.ipa \
      --codesign      # macOS：codesign --force --deep --sign -；越狱可换成 --ldid /path/ldid

做的事：
  1. 解包 IPA；
  2. 复制 dylib 到 xxx.app/PaidRoomUnlock.dylib；
  3. 给主程序加一条 LC_LOAD_DYLIB（@executable_path/PaidRoomUnlock.dylib）；
  4. 调 codesign / ldid 重签；
  5. 重新打包。
"""
import argparse
import os
import plistlib
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

DYLIB_NAME = "PaidRoomUnlock.dylib"
DYLIB_PATH = "@executable_path/" + DYLIB_NAME
LC_LOAD_DYLIB = 0xC
ALIGN8 = lambda n: (n + 7) & ~7


def read_load_commands(data):
    magic, cputype, cpusub, filetype, ncmds, sizeofcmds = struct.unpack_from("<IiiIII", data, 0)
    if magic != 0xFEEDFACF:
        raise SystemExit("主程序不是 thin arm64 Mach-O（magic=%08x），需要先用 lipo 抽 arm64 切片" % magic)
    off = 32
    dylibs = []
    min_section_off = None
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, off)
        if cmd in (0xC, 0x80000018, 0x8000001C):
            names_off = struct.unpack_from("<I", data, off + 8)[0]
            nm = data[off + names_off:off + size].split(b"\0")[0].decode("utf-8", "replace")
            dylibs.append(nm)
        if cmd == 0x19:
            nsects = struct.unpack_from("<I", data, off + 64)[0]
            so = off + 72
            for _ in range(nsects):
                fo = struct.unpack_from("<I", data, so + 48)[0]
                if fo > 0 and (min_section_off is None or fo < min_section_off):
                    min_section_off = fo
                so += 80
        off += size
    return ncmds, sizeofcmds, dylibs, min_section_off


def inject(data, path):
    ncmds, sizeofcmds, dylibs, min_section_off = read_load_commands(data)
    if path in dylibs:
        print("[*] 已有加载项", path)
        return bytearray(data)

    raw = path.encode("utf-8") + b"\0"
    cmdsize = ALIGN8(24 + len(raw))
    end = 32 + sizeofcmds
    if min_section_off is None or end + cmdsize > min_section_off:
        raise SystemExit("头部空余不足（end=0x%x, 需 0x%x, 首个 section=0x%x）。"
                         % (end, cmdsize, min_section_off or 0))

    out = bytearray(data)
    struct.pack_into("<IIIIII", out, end,
                     LC_LOAD_DYLIB, cmdsize, 24, 0, 0x00010000, 0x00010000)
    out[end + 24:end + 24 + len(raw)] = raw
    struct.pack_into("<II", out, 16, ncmds + 1, sizeofcmds + cmdsize)
    print("[+] LC_LOAD_DYLIB 注入 %s (cmdsize=%d)" % (path, cmdsize))
    return out


def find_app_dir(root):
    payload = os.path.join(root, "Payload")
    for name in os.listdir(payload):
        if name.endswith(".app"):
            return os.path.join(payload, name)
    raise SystemExit("Payload 里找不到 .app")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ipa", required=True)
    ap.add_argument("--dylib", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--codesign", action="store_true", help="macOS: codesign --force --deep --sign -")
    ap.add_argument("--ldid", help="ldid 可执行文件路径（越狱包）")
    args = ap.parse_args()

    tmp = tempfile.mkdtemp(prefix="paidroom_ipa_")
    try:
        with zipfile.ZipFile(args.ipa) as z:
            z.extractall(tmp)
        app_dir = find_app_dir(tmp)
        with open(os.path.join(app_dir, "Info.plist"), "rb") as f:
            info = plistlib.load(f)
        exe = info["CFBundleExecutable"]
        exe_path = os.path.join(app_dir, exe)

        shutil.copy2(args.dylib, os.path.join(app_dir, DYLIB_NAME))
        data = open(exe_path, "rb").read()
        new = inject(data, DYLIB_PATH)
        if new != data:
            open(exe_path, "wb").write(new)

        if args.codesign:
            run = ["codesign", "--force", "--deep", "--sign", "-", app_dir]
            print("[*]", " ".join(run))
            subprocess.run(run, check=True)
        if args.ldid:
            print("[*] ldid -S", exe)
            subprocess.run([args.ldid, "-S", exe_path], check=True)
            subprocess.run([args.ldid, "-S", os.path.join(app_dir, DYLIB_NAME)], check=True)

        if os.path.exists(args.out):
            os.remove(args.out)
        with zipfile.ZipFile(args.out, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
            for dirpath, _, files in os.walk(tmp):
                for fn in files:
                    full = os.path.join(dirpath, fn)
                    rel = os.path.relpath(full, tmp).replace(os.sep, "/")
                    z.write(full, rel)
        print("[+] 输出:", args.out, "(%d bytes)" % os.path.getsize(args.out))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    main()
