#!/usr/bin/env python3
"""给交叉编译出来的 dylib 补 LC_LOAD_DYLIB（libobjc/Foundation/UIKit/libSystem）。
原因：无 SDK 交叉编译时 `-undefined dynamic_lookup` 不会写依赖，dyld 会先初始化这个
dylib、再初始化 libobjc/Foundation，构造函数里一碰 objc_getClass 就崩；而且符号绑定
也没有 two-level namespace 约束。补上后加载顺序和符号解析都正常。
"""
import struct, sys

LIBS = [
    "/usr/lib/libobjc.A.dylib",
    "/System/Library/Frameworks/Foundation.framework/Foundation",
    "/System/Library/Frameworks/UIKit.framework/UIKit",
    "/usr/lib/libSystem.B.dylib",
]

LC_LOAD_DYLIB = 0xC
LC_SEGMENT_64 = 0x19
LC_CODE_SIGNATURE = 0x1D


def build_cmd(path: str) -> bytes:
    name = path.encode() + b"\0"
    size = 24 + len(name)
    pad = (-size) % 8
    size += pad
    body = struct.pack("<IIIIII", LC_LOAD_DYLIB, size, 24, 2, 0x10000, 0x10000) + name + b"\0" * pad
    return body


def main(path: str) -> int:
    data = bytearray(open(path, "rb").read())
    magic, cputype, cpusub, filetype, ncmds, sizeofcmds, flags, res = struct.unpack_from("<IiiIIIII", data, 0)
    if magic != 0xFEEDFACF:
        print("not a 64-bit Mach-O"); return 1
    if filetype != 6:
        print("not a dylib (filetype=%d)" % filetype); return 1

    # 现有命令里有没有已经写过
    off = 32
    existing = set()
    first_sec_off = None
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, off)
        if cmd == LC_LOAD_DYLIB:
            nameoff = struct.unpack_from("<I", data, off + 8)[0]
            nm = data[off + nameoff:off + size].split(b"\0")[0].decode("utf-8", "replace")
            existing.add(nm)
        if cmd == LC_SEGMENT_64:
            nsects = struct.unpack_from("<I", data, off + 64)[0]
            p = off + 72
            for _ in range(nsects):
                s_off = struct.unpack_from("<I", data, p + 48)[0]
                if s_off and (first_sec_off is None or s_off < first_sec_off):
                    first_sec_off = s_off
                p += 80
        off += size

    todo = [l for l in LIBS if l not in existing]
    if not todo:
        print("all dylibs already present"); return 0

    blob = b"".join(build_cmd(l) for l in todo)
    end = 32 + sizeofcmds
    limit = first_sec_off if first_sec_off else len(data)
    if end + len(blob) > limit:
        print("no room: need %d, have %d" % (len(blob), limit - end)); return 1

    data[end:end + len(blob)] = blob
    struct.pack_into("<I", data, 16, ncmds + len(todo))
    struct.pack_into("<I", data, 20, sizeofcmds + len(blob))
    open(path, "wb").write(data)
    print("added %d LC_LOAD_DYLIB, cmds %d -> %d, size %d -> %d" %
          (len(todo), ncmds, ncmds + len(todo), sizeofcmds, sizeofcmds + len(blob)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
