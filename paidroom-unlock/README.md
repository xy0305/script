# PaidRoomUnlock — 91直播 4.3.8 收费房解锁插件

目标：`com.star.live911`（91直播 / 内部工程 `jj_live`，Flutter 3 AOT）。
解包后确认：

| 项 | 结论 |
| --- | --- |
| 架构 | Flutter，Dart 逻辑在 `Frameworks/App.framework/App` 的 `__TEXT,__text`（约 12.1 MB），Dart 快照数据在 `__TEXT,__const`（`_kDartIsolateSnapshotData = 0xc2be40`，`_kDartIsolateSnapshotInstructions = 0xe900`） |
| 主程序 | `JYZB`（thin arm64，Info.plist `CFBundleExecutable`），头部空余 2440 字节，可注入 `LC_LOAD_DYLIB` |
| 收费房入口 | `package:jj_live/page/live/audience/view/mask/audience_pay_live_view.dart` → `AudiencePayLiveView`，判定函数 `_needPay@2133391581`（日志 `needPay >>> ignore while previewing, liveId:`） |
| 试看控制 | `PaidPreviewCountdownOverlay` / `paid_preview_countdown_view.dart`：`isPreviewExpired2`、`isPreviewFinishedFor`、`_updatePreviewCountdown`、`_startPreviewTimer` |
| 收费字段 | `needPay` / `n3edPay` / `payLive`、`feeType`（`ic_room_type_ticket.png` 门票、`ic_room_type_time.png` 计时）、`feePrice`、`feeTime`、`previewTime` |
| 相关接口 | `/app/live/joinRoom`、`/app/live/pay`、`/app/live/changeFee`、`/room/staticData/live`、`/room/dynamicData` |
| 现成注入物 | 原包已带 `bdlpj3OH2G.dylib`（cpp-httplib 0.58 / NSURLSession / UIWindow 造标签，带 `91v@246002@…` 串，非本插件的一部分） |

`App.framework/App` 符号表只剩 5 个符号（`_kDartIsolateSnapshotData`、`_kDartIsolateSnapshotInstructions`、`_kDartVmSnapshotData`、`_kDartVmSnapshotInstructions`、`dyld_stub_binder`），Dart 函数没有名字地址，所以偏移要靠 blutter 反汇编 AOT 快照得到，工具会自动做这一步。

## 目录

```
Tweak.x                Theos 插件：启动后定位 App.framework/App，按 offsets.h 改写 Dart 函数入口
Makefile / control     Theos 工程文件
frida/paidroom.js      Frida 版（免编译），读 frida/offsets.js
tools/aot_offsets.py   从 IPA/App 生成 offsets.h + frida/offsets.js
tools/inject_ipa.py    注入 dylib 到 IPA（纯 Python 加 LC_LOAD_DYLIB）+ 可选重签
```

## 使用的补丁语义

| 函数（blutter 中的名字） | 改写 | 作用 |
| --- | --- | --- |
| `_needPay`、`n3edPay` | `mov w0,#0; ret` | 收费房判定恒为 false，不弹 `AudiencePayLiveView` |
| `isPreviewExpired2`、`isPreviewFinishedFor` | `mov w0,#0; ret` | 试看永不过期 |
| `isPreviewing2`、`isPreviewingFor` | `mov w0,#1; ret` | 保持试看态（该态下 `_needPay` 会主动忽略 needPay） |
| `_updatePreviewCountdown`、`schedulePreviewUpdate` | `ret` | 倒计时不再扣减 |

写入位置为函数入口（arm64：`00 00 80 52 C0 03 5F D6` = `mov w0,#0 ; ret`；`C0 03 5F D6` = `ret`）。Dart AOT 在 arm64 上用 `x0` 返回，布尔为 0/1。

## 一、生成偏移（在电脑上跑，macOS/Linux + Python 3.9+）

```bash
# 1) 准备 blutter（需要能解析 iOS Flutter AOT 的版本，如 blutter-ios / blutter 支持 App.framework/App）
#    https://github.com/worawit/blutter 及其 iOS 分支，按其 README 编译出 blutter.py

cd paidroom-unlock
python3 tools/aot_offsets.py \
  --ipa "/path/91直播_4.3.8_收费房解锁.ipa" \
  --blutter "/path/to/blutter/blutter.py" \
  --out-dir .
```

- 脚本会解出 `App.framework/App`（fat 单 arm64 切片），解析 `__TEXT,__text` 的 `vmaddr=0x4000,size=0xc1ef70`，调用 blutter，然后在其输出文本里按函数名匹配地址。地址必须落在 `0x4000..0xc22f70` 内才接受。
- 已有 blutter 输出时：`python3 tools/aot_offsets.py --app App --blutter-output /path/blutter_out --out-dir .`
- 输出：`offsets.h`（Theos 用）与 `frida/offsets.js`（Frida 用）。
- `_needPay` 未命中时脚本会列出候选并退出。可先看 blutter 输出里带 `pay` 的名字，再手工补：
  `--extra "_needPay@2133391581=0x9a120:false"`（地址用 blutter 给出的 VMA）。
- 一次命中多个候选时脚本会打印全部地址，保留第一个；需要换时同样用 `--extra` 指定（同名条目后者生效需删掉自动项，直接改 `offsets.js` 里 rva 即可）。

## 二、Theos 插件

```bash
export THEOS=/opt/theos
make clean && make package
# 产物：packages/com.paidroom.unlock_1.0_iphoneos-arm64.deb
# 越狱机：dpkg -i packages/*.deb，重启 App（或 respring）
```

注入包（非越狱 / TrollStore / Sideloadly 用）：

```bash
python3 tools/inject_ipa.py \
  --ipa "/path/91直播_4.3.8_收费房解锁.ipa" \
  --dylib ".theos/obj/PaidRoomUnlock.dylib" \
  --out "91直播_4.3.8_unlocked.ipa" \
  --codesign         # macOS：codesign --force --deep --sign -
# 越狱重签可用：--ldid /path/to/ldid
```

`inject_ipa.py` 只加 `LC_LOAD_DYLIB @executable_path/PaidRoomUnlock.dylib`，不破坏原有 `bdlpj3OH2G.dylib` 加载项。

## 三、Frida 版（不用编译）

```bash
# 越狱机：frida-server 运行后
frida -U -f com.star.live911 -l frida/offsets.js -l frida/paidroom.js --no-pause

# 已注入 FridaGadget 的包：
frida -U -n JYZB -l frida/offsets.js -l frida/paidroom.js
```

日志 `[PaidRoomUnlock] patched _needPay@… @0x… (false)` 表示写入成功。

## 四、排查

- 日志里 `App.framework base = 0x…` 说明找到了 `App.framework/App`；`vm_protect … failed` 表示该页无法改（换 Frida 版或确认越狱环境允许改 `__TEXT`）。
- 进收费房仍弹付费遮罩：`_needPay` 偏移不对，重跑 blutter 并核对地址（必须是函数第一条指令的 VMA）。
- 进去了但试看结束被断开：说明断流在服务端（`joinRoom` 只发了试看凭据且不续期），客户端侧只能绕过遮罩和倒计时，继续播放取决于服务端试看流是否还在推。
- 该 App 的 API 为 HTTPS，数据由 Dart `HttpClient` 经 Flutter.framework 内置 BoringSSL 收发，成品里没有导出 `SSL_read/SSL_write` 符号；因此本插件走 AOT 补丁而不是抓包改写 JSON，不依赖 BoringSSL 符号。
