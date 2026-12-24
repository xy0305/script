#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""给 blutter-ios 的 ElfHelper.cpp 打 Mach-O 解析补丁。

fork (24h7d/blutter-ios-support) 的 Mach-O 分支用了 dart::mach_o::symtab_command /
dysymtab_command / LC_SYMTAB 等类型，这些在 Dart 3.6 的头文件里不存在，编译会挂。
本脚本把该分支整段替换成 tools/elfhelper_macos.inc 里的自包含实现。

用法：
  python3 patch_blutter.py /path/to/blutter
"""
import os
import sys


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        sys.exit(2)
    blutter_dir = sys.argv[1]
    here = os.path.dirname(os.path.abspath(__file__))
    inc = open(os.path.join(here, "elfhelper_macos.inc"), "r").read()
    target = os.path.join(blutter_dir, "blutter", "src", "ElfHelper.cpp")
    src = open(target, "r").read()
    if "self-contained Mach-O 64 parsing" in src:
        print("[*] ElfHelper.cpp already patched")
        return

    fn = src.index("ELFHELPER_SENTINEL" if False else "ElfHelper::MapLibAppSo")
    start = src.index("#if defined(DART_TARGET_OS_MACOS)", fn)
    end = src.index("\n#else", start)
    out = src[:start] + inc.rstrip("\n") + src[end:]
    open(target, "w").write(out)
    print("[*] patched", target)


if __name__ == "__main__":
    main()
