#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""在 blutter-ios 目录里预编译指定 Dart 版本的 VM 分析器（含 snapshot hash）。

用法：
  python3 build_dartvm.py <blutter_dir> <dart_version> <os> <arch> <snapshot_hash>
例：
  python3 build_dartvm.py $RUNNER_TEMP/blutter 3.6.0 ios arm64 f956f595844a2f845a55707faaaa51e4

blutter-ios 自带的 extract_dart_info 只识别 ELF，对 iOS Mach-O 会在
extract_dart_info() 处直接失败；这里绕过它，直接用 App 里读出的 hash
调用 dartvm_fetch_build.fetch_and_build()。
"""
import os
import sys


def main():
    if len(sys.argv) != 6:
        print(__doc__)
        sys.exit(2)
    blutter_dir, version, os_name, arch, snapshot_hash = sys.argv[1:6]
    os.chdir(blutter_dir)
    sys.path.insert(0, blutter_dir)
    from dartvm_fetch_build import DartLibInfo, fetch_and_build  # noqa: E402

    info = DartLibInfo(
        version, os_name, arch,
        has_compressed_ptrs=(os_name != 'ios'),
        snapshot_hash=snapshot_hash,
    )
    fetch_and_build(info)
    print(['lib' + info.lib_name + '.a', 'built OK'])


if __name__ == '__main__':
    main()
