#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
inject_ipa.py — 把编译好的 PaidRoomUnlock.dylib 注入 小妲己 IPA。

用法:
    python3 inject_ipa.py 小妲己.ipa PaidRoomUnlock.dylib 小妲己_paidroom.ipa
    # 可选: --ldid 使用 ldid -S 重新签名(需要本机有 ldid)
    #       --name @executable_path/PaidRoomUnlock.dylib  (默认)

原理: 在主程序 Mach-O 头部 load commands 后的零填充区写入一个新的
LC_LOAD_DYLIB 命令（不移动任何 section，所有 fileoff 保持有效），
并把 dylib 放到 .app 根目录。
"""
import argparse, os, shutil, struct, subprocess, sys, tempfile, zipfile

MH_MAGIC_64 = 0xFEEDFACF
LC_SEGMENT_64 = 0x19
LC_LOAD_DYLIB = 0x0C
MAX_CMDS = 4096

def add_load_dylib(binary_path: str, dylib_install_name: str) -> None:
    with open(binary_path, "rb") as f:
        data = bytearray(f.read())

    magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved = struct.unpack_from("<IiiIIIII", data, 0)
    if magic != MH_MAGIC_64:
        raise RuntimeError("不是 64-bit 小端 Mach-O: 0x%x" % magic)

    # 找 __TEXT segment 的 fileoff 作为可用填充上界（首个 section 文件偏移）
    first_off = None
    off = 32
    for i in range(ncmds):
        cmd, cmdsize = struct.unpack_from("<II", data, off)
        if cmd == LC_SEGMENT_64:
            nsects = struct.unpack_from("<I", data, off + 64)[0]
            so = off + 72
            for j in range(nsects):
                sect_off = struct.unpack_from("<I", data, so + 48)[0]
                if sect_off > 0 and (first_off is None or sect_off < first_off):
                    first_off = sect_off
                so += 80
        off += cmdsize
    if first_off is None:
        raise RuntimeError("没有找到 section")

    name = dylib_install_name.encode("utf-8") + b"\x00"
    name_off = 24
    cmdsize = (name_off + len(name) + 7) & ~7
    end = 32 + sizeofcmds
    if end + cmdsize > first_off:
        raise RuntimeError("头部填充不足: 需要 %d, 可用 %d" % (cmdsize, first_off - end))

    cmd = bytearray(cmdsize)
    struct.pack_into("<IIIIII", cmd, 0, LC_LOAD_DYLIB, cmdsize, name_off, 2, 0x10000, 0x10000)
    cmd[name_off:name_off + len(name)] = name
    # 写入 padding（原为 0）
    data[end:end + cmdsize] = cmd
    struct.pack_into("<I", data, 16, ncmds + 1)          # ncmds
    struct.pack_into("<I", data, 20, sizeofcmds + cmdsize)  # sizeofcmds

    with open(binary_path, "wb") as f:
        f.write(data)
    print("[+] LC_LOAD_DYLIB added: %s (+%d bytes, commands end 0x%x / first section 0x%x)" %
          (dylib_install_name, cmdsize, end + cmdsize, first_off))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("ipa")
    ap.add_argument("dylib")
    ap.add_argument("output")
    ap.add_argument("--name", default="@executable_path/PaidRoomUnlock.dylib")
    ap.add_argument("--app-exe", default="Live-Audience", help="app 主程序名")
    ap.add_argument("--ldid", action="store_true", help="对二进制和 dylib 执行 ldid -S")
    ap.add_argument("--frameworks", action="store_true", help="把 dylib 放到 .app/Frameworks/ 并配合 @rpath 名称")
    args = ap.parse_args()

    if not os.path.isfile(args.dylib):
        sys.exit("dylib not found: " + args.dylib)

    tmp = tempfile.mkdtemp(prefix="paidroom_ipa_")
    try:
        with zipfile.ZipFile(args.ipa) as z:
            names = z.namelist()
            z.extractall(tmp)
        app_dir = None
        for n in names:
            p = os.path.join(tmp, n)
            if n.startswith("Payload/") and n.endswith(".app/") and os.path.isdir(p):
                app_dir = p.rstrip("/")
                break
        if not app_dir:
            sys.exit("找不到 Payload/*.app")
        exe = os.path.join(app_dir, args.app_exe)
        if not os.path.isfile(exe):
            sys.exit("主程序不存在: " + exe)

        if args.frameworks:
            fw_dir = os.path.join(app_dir, "Frameworks")
            os.makedirs(fw_dir, exist_ok=True)
            dst_dylib = os.path.join(fw_dir, os.path.basename(args.name))
        else:
            dst_dylib = os.path.join(app_dir, os.path.basename(args.name))
        shutil.copyfile(args.dylib, dst_dylib)
        add_load_dylib(exe, args.name)

        if args.ldid:
            for p in (exe, dst_dylib):
                subprocess.check_call(["ldid", "-S", p])
            print("[+] ldid -S done")

        out_abs = os.path.abspath(args.output)
        if os.path.exists(out_abs):
            os.remove(out_abs)
        with zipfile.ZipFile(out_abs, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
            for n in names:
                full = os.path.join(tmp, n)
                if os.path.isdir(full):
                    continue
                arc = os.path.relpath(full, tmp).replace(os.sep, "/")
                z.write(full, arc)
            z.write(dst_dylib, os.path.relpath(dst_dylib, tmp).replace(os.sep, "/"))
        print("[+] wrote", out_abs)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

if __name__ == "__main__":
    main()
