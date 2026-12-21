# EScreen 191 临时交接 · 设置应用

更新：2026-12-19。**实板暂时离线，先用 [PC 模拟器](../sim/README.md) 调整 UI。用户确认 UI 完成后，再接真实后端。**

## 现场状态

- 以下命令在 escreen 仓库根目录执行。当前构建使用同级的 `../sdk/`；`../lyra/` 是旧仓库，仅供对照。
- `escreen` 分支为 `master`，本轮设置应用基于 `9ed470b` 开发。下述实板部署只覆盖原来的 9 个入口图标；更新后需要一起安装蓝牙设备图标和麦克风排除配置。
- 191 板（RK3506，128 MB，LVGL 横屏 536×240）已通过 RK-Bench + ADB 单独更新并运行 `pgs_setting`。本地 SDK 的 `rootfs.img`、`update.img` 也已重新打包，未整机重刷。
- 上次部署的应用与镜像内应用 SHA-256 均为 `3138906c6581636c3ed5636f1cf47a61b42e8852a6b55efbcfa389aab0b2df9b`。镜像与实板的 9 个图标均已核对。交接时再次查询，RK-Bench 可达，但 ADB 设备列表为空；这不是上次部署失败。下次下载前重新确认设备。

## 从哪里接手

先看[设置应用架构与修改指南](setting-architecture.md)。当前源码已按选项拆分，上述实板记录与镜像哈希对应重构前的部署。

| 入口 | 作用 |
| --- | --- |
| [main.c](../apps/setting/main.c) | LVGL 初始化、键盘分组、BACK / MENU 和淡入 |
| [pgs_app_setting.c](../apps/setting/src/pgs_app_setting.c) / [ui/](../apps/setting/src/ui/) | LVGL 生命周期、输入分发、共用首页及卡片。主循环在回调结束后刷新页面 |
| [menus/](../apps/setting/src/menus/) / [wlan/](../apps/setting/src/menus/wlan/) | 各页面和选项定义；WLAN 按列表、详情、IP、密码和连接进度拆分 |
| [settings_model.c](../apps/setting/src/settings_model.c) / [core/](../apps/setting/src/core/) | 无 LVGL 依赖的通用路由、选项读取、草稿及提交 |
| [backend/](../apps/setting/src/backend/) | 普通设置、USB 网络配置、WLAN 和蓝牙服务接口；默认实现与示例值位于 mock/ |
| [icons/](../apps/setting/resources/icons/) | 9 个原始入口和 19 个蓝牙设备类型的 96×96 透明 PNG，由 [CMake](../apps/setting/CMakeLists.txt) 随应用资源安装；麦克风入口复用 [bt-mic.png](../apps/setting/resources/icons/bluetooth/bt-mic.png) |
| [test_setting.c](../sim/tools/test_setting.c) / [test_setting_backend.c](../sim/tools/test_setting_backend.c) | 模拟流程回归与独立后端契约测试，无需板子 |

设计源：[Figma 蓝牙设备图标](https://www.figma.com/design/rsOQ9SOvLCLuFn0xStbX6v/Escreen?node-id=4082-568) · [Figma 设置图标组](https://www.figma.com/design/rsOQ9SOvLCLuFn0xStbX6v/Escreen?node-id=4073-568)，复用[原菜单图标](https://www.figma.com/design/rsOQ9SOvLCLuFn0xStbX6v/Escreen?node-id=2004-404)的渐变底图、蒙版、圆角和描边。工作区另有 `../temp/escreen-settings.html` 交互稿和 `../temp/escreen-settings-icons.zip`，它们不在应用仓库内，编译不依赖它们。

## 已确认的交互与验收点

- 纯黑首页，5 列 × 2 行。第一行：WLAN、蓝牙、USB、键盘、显示；第二行：声音、麦克风、应用、电池、更多设置。图标下不放文字，顶部显示选中项及摘要，选中时放大提亮。
- 方向键移动，Enter 进入、切换或确认；编辑时 Esc 撤销，其余页面 Esc 逐级返回。首页 Esc 弹出 BACK / MENU，BACK 继续使用，MENU 淡出并返回桌面。不要在输入回调里递归调用 `lv_timer_handler()`，此前会导致返回菜单卡死。
- WLAN 左侧图标下方是开关。右侧三组共用一种网络行：已保存只显示扫描范围内的已存网络；附近网络排除当前连接和已保存的网络。每个网络只出现一次，都能进入详情。
- 12 月 18 日 PC 预览（尚未部署到实板）：WLAN 左图标 74 px，选中开关时放大到 80 px，下方开关不带文字。开关、自动加入和焦点描边使用菜单的蓝粉渐变；当前连接用玫瑰色勾号和暖色信号图标标识。
- 两组模拟扫描各有 10 个网络，列表每屏 5 行，标注 2.4 GHz / 5 GHz，右侧滚动条显示列表位置。左键选择开关，右键回列表，上下选择，Enter 查看详情。按 R 或选「刷新」，右上角显示「正在扫描」和转圈动画。约 1.8 秒后 Home 从已保存列表消失，再刷新后恢复；若 Home 正连接则仍保留在首行。扫描期间可浏览原列表，Esc 或进入详情取消扫描。忽略网络需二次确认。
- 已连接网络的详情展示路由器地址、连接速度和 Wi-Fi 标准。按 ↑ 再按 Enter 或点击「IP 设置」进入。左右切换 DHCP / 静态 IP，静态模式下可编辑地址、路由器、子网掩码和 DNS。Enter 确认单项后选「保存」提交。Esc 取消当前字段；有未保存修改时返回会弹窗，默认「继续编辑」。改回原值或只查看 DHCP 地址直接返回。配置按网络独立保存，忽略网络时清除。
- 静态 IP 单项先校验格式和地址类型；保存时再检查 IP 与路由器是否同网段、互不冲突且可用。失败会保留草稿并聚焦问题项。切回 DHCP 不会把本轮未保存的地址覆盖到上次静态配置。
- 回归检查：选中 Workshop，按左键移到开关，按 R 待扫描结束后右移，应仍选中 Workshop，而非排序变化后的同一行。若目标已消失则回到首行。
- 首次连接 Pixel Hotspot 时，使用实体键盘输入 8 至 63 个可打印 ASCII 字符的**测试密码**，支持方向键、Backspace、Delete、Home、End。R 在输入框内是普通字符。Enter 提交，Esc 取消。控制器检查长度后将输入借给后端调用；模拟后端不验证、不保存密码。已保存网络和开放的「访客网络」无需输入密码。
- 连接进度按需显示「断开旧网络 → 连接 → 验证 → 获取 IP → 测试网络」，开放网络跳过验证。断开、关闭 WLAN、自动加入和忽略已连接网络也有过渡。取得 IP 前 Esc 保留原连接；之后只跳过测试。自动加入也测试，未联网或超时不撤销连接。完成后回到列表，右上角保留结果。
- 蓝牙目前使用中心设备模拟后端，点击开关右侧齿轮进入「本机设置」，可改名或切换可被发现。键盘从列表按左键选开关，再按右键选齿轮，Enter 进入。Esc 逐级返回到齿轮，右键回原设备。蓝牙关闭时仍可改名。R 刷新后 Pebble M350 若未连接则显示离线。首次给 K380 配对时，Enter 模拟键盘端确认，30 秒未确认可重试，Esc 可取消。也可同时连接鼠标、耳机。列表末尾进入“不常见设备”子页面可测试手环核对配对码、传感器以及仅广播的信标。
- 设备图标回归：在详情和配对中核对键盘、鼠标、通用 HID、耳机、音箱和手柄。进入“不常见设备”子页面检查穿戴设备、电脑、手机等，未识别的设备应使用蓝牙标志。蓝牙主列表、本机设置和整机蓝牙开关不应沿用上一个外设图标。
- 音频回归：依次连接 Soundcore Q30、Desk Speaker，确认仅耳机显示扬声器标记；打开音箱详情，启用「媒体音频」，应保持两台连接但仅音箱为输出。断开音箱应切回耳机，手动关闭耳机输出或断开最后一台音频设备应回到系统声卡。在「声音 → 输出设备」检查当前输出标记与蓝牙列表一致。
- 声音页左侧为静音开关，右侧为媒体音量、输出设备、按键音和系统提示音。静音时拖动音量并切换提示音，确认静音仍开启；取消静音后保留新值。「输出设备」只列系统声卡和已连接的蓝牙音频设备。未连接、仅配对、纯输入设备不出现。按 R 不扫描。选中另一台设备应直接切换并返回，不显示配对或连接进度；切回系统声卡不应断开蓝牙。蓝牙关闭时仅有系统声卡。
- 麦克风：191 的 ACODEC 麦克风硬件不可用，[配置](../apps/setting/resources/config.json)按机型排除该卡，并继续过滤 ES8311 回环。未连接其他输入时应显示「暂无可用麦克风」。在蓝牙设置中连接有麦克风的耳机或耳麦后，设备列表只列可用输入。
- 输入设备回归：点选设备切换输入；按 → 或点齿轮只调整该设备。蓝牙和外接麦克风只有增益，内置麦克风另有 AEC、ANS、AGC。AGC 开启时手动增益置灰；确认关闭后恢复原值。切换设备不串用参数，设备掉线应退出详情，不影响播放输出。
- 应用回归：↑↓ 选行或滑动，只有可更新项显示标记。设备与包管理模拟根支持[签名源与安装](packages.md)，卸载仍为预览。清除数据会实际删除对应用户配置，使用隔离的 `PGS_DATA_DIR` 测试。确认框默认取消，进度按 Esc 不删除。确认后应保留存档和日志并重新统计，重新打开列表不会重建文件，重新启动对应应用后才恢复出厂配置。
- USB 页左侧是总开关，右上角显示 USB 线缆状态，有联网结果时并列显示。点击开关或按 ←、Enter 切换；关闭后只能操作总开关或返回。重新开启后按 → 回到之前的列表项，检查三项开关和网络配置均保留，旧测试结果已清除。总开关仅写入模拟值 `KEY_USB_ENABLED`，尚未接入 USB 时钟控制。
- 右侧「USB 调试」「文件传输 (MTP)」「USB共享网络」独立切换。关闭共享后，「网络配置」保留原值并置灰，点击无效，上下键跳过。重新开启共享后才能进入配置，不自动执行测试。网络配置按电脑系统选择 Windows（RNDIS）或 macOS / Linux（ECM），只支持静态 IPv4。切换模式和确认字段只改草稿。编辑时 Esc 取消单项；整页有修改时返回会询问是否放弃，默认继续编辑。改回原值应直接退出。
- 保存回归：切换模式后按「保存」，观察停止 USB → 重新枚举 → 连接 → 配置 IP → 测试网络；只改地址则从配置 IP 开始。提交前可取消并继续编辑，提交后 Esc 可跳过测试。测试无响应或超时仍显示「配置完成」，回列表后右上角保留测试结果。关闭共享后清除测试结果，保留线缆状态。
- 「测试」在「保存」右侧，等高等宽。网络开启且没有未保存更改时可用，也可在表单按 R。仅检查已保存配置，不重复提交，结束后回表单。USB 和 WLAN 测试时只提示「链接测试可能需要几秒钟」，右上角显示「已连接」或「未连接到互联网」。PC 模拟器分别发起异步 ping，实际探测的是宿主机当前网络，并非实板链路。
- Windows ICS 模拟示例：电脑 USB 网卡固定地址 `192.168.137.1`，屏幕 `192.168.137.100`，两端掩码 `255.255.255.0`，屏幕网关与 DNS 均为 `192.168.137.1`。网关以电脑实际 USB 地址为准；若电脑不提供 DNS 转发，填写其他可达的 DNS。回归时检查同址、跨网段和广播地址被拒绝，修改 DNS 后保存并重进可回读。
- 以上只改模拟设置。SDK 的 `S60netdevice` 仍预设 `10.80.83.100`，未接入屏幕设置或修改 Windows ICS，ECM 尚未在内核启用。
- [键盘页](setting-architecture.md#键盘uart-hid-枚举信息)只读。检查串口键盘已枚举、仅配置接口和接口缺失三种情况。检查四页循环翻页及滑动；核对 VID / PID、设备版本、EScreen 查询结果、HID 版本、报告长度和能力。装载新版 SDK 驱动后核对计数，首次枚举不计重枚举，旧驱动缺失计数显示横线。拔出并由内核注销设备后不应保留旧标识。
- 显示页从上到下为「屏幕亮度」「息屏时间」「变暗亮度」「变暗时间」。左侧图标固定；↑↓ 选行、←→ 直接调整，Esc 返回。默认 65% 亮度、30 秒后变暗至 20%、5 分钟后息屏。检查屏幕亮度从 65% 降至 5% 再恢复，变暗亮度上限应为 39% → 3% → 39%，已选比例不漂移。两个计时不能同为 3 分钟；永不变暗时变暗亮度不可选；永不息屏不影响变暗。
- 电池默认显示键盘共享的估算电量与充电状态。只有[硬件配置](../apps/setting/resources/config.json)明确启用内置版时才显示精确百分比、可用的电压和温度，以及低电量提醒和省电开关。测试未充电且电量低于阈值时的首页角标、接入充电后的提示消失，以及偏好重启后保留。详见[电池类型和设置](setting-architecture.md#电池共享与内置)。
- **模拟范围**：内置电池的提醒阈值和省电偏好写入私有配置，但读数是模拟值，不会控制实板电源。WLAN、蓝牙、USB、显示、声音、麦克风、更多设置的界面调整只在本进程有效。比如 Studio、78% 电量和 65% 亮度不是实测；切换 ADB、重启或恢复设置不会改变系统。真实扫描、鉴权、联网、音频路由等均未接入。
- 已修正实板上的两个显示问题：SSID 仅在实测文本超宽时截断或滚动；英寸符号用 ASCII 双引号避免字体缺字。上次实板抓屏暂存于 `/tmp/rk191-setting-ui/`：`ready.png`、`wireless.png`、`savedlist.png`、`refreshed.png`、`about2.png`。临时目录可能被清理。

## 测试与增量编译

从 `escreen/` 根目录运行。第一段测状态机；第二段用新 SDK 的 Buildroot 增量编译，并在临时目录生成精简版，不修改源码目录中的文件。

```bash
set -e
cmake -S apps/setting -B build-sim/setting-tests -DPGS_SETTING_TESTS_ONLY=ON
cmake --build build-sim/setting-tests -j4
ctest --test-dir build-sim/setting-tests --output-on-failure

stage=$(mktemp -d)
br="$(realpath ../sdk/buildroot/output/rockchip_rk3506_pgs)"
make -C ../sdk/buildroot O="$br" ARCH=arm pgs-escreen-rebuild
"$br/host/bin/arm-linux-strip" --strip-unneeded -R .comment \
  -o "$stage/pgs_setting" "$br/target/usr/lib/pgs/apps/setting/pgs_setting"
sha256sum "$stage/pgs_setting"
(cd "$br/target/usr/lib/pgs/apps/setting/resources" && sha256sum defaults.json config.json icons/*.png icons/bluetooth/*.png)
```

## 实板替换

下面的单文件替换仅适用于已经采用新布局、已安装清单指定版本与配置的共享库的系统。旧版首次升级请按[完整迁移步骤](build.md#单应用升级与旧数据迁移)处理，不能只推送设置二进制。清单、图标或配置变化时优先使用 `pgs bundle-setting` 生成完整应用包。

Windows 主机 `kyan-thinkbook`（`10.42.35.200`），板别名 `bench-1`。以下沿用上一步的 `stage`。RK-Bench 环境变量只在子 Shell 中设置，避免影响 SDK 的 `build.sh`。

先在板上通过 **Esc → MENU** 退出设置，确认桌面恢复。**替换前必须先终止旧应用**。下面只更新二进制，适用于板上已安装相同图标与配置的情况；首次安装或更换图标时，另将上面打印校验值的 `icons/` 目录同步到板端 `/usr/lib/pgs/apps/setting/resources/icons/`。 首次安装或更改电池类型、麦克风排除规则时，同步 `config.json` 到 `/usr/lib/pgs/apps/setting/resources/config.json`。

```bash
(
  set -e
  RK="$HOME/.local/bin/rk-kyan-thinkbook"
  export RK_BOARD=bench-1 RK_SESSION="setting-$$"
  "$RK" devices list --json
  "$RK" adb wait --timeout 15s --json
  "$RK" adb push "$stage/pgs_setting" /tmp/pgs_setting.new --json
  "$RK" adb shell --json -- sh -c '
    set -e
    if pidof pgs_setting; then echo "设置仍在运行，未替换"; exit 1; fi
    pidof pgs_menu
    cp /tmp/pgs_setting.new /usr/lib/pgs/apps/setting/pgs_setting.next
    chmod 755 /usr/lib/pgs/apps/setting/pgs_setting.next
    mv /usr/lib/pgs/apps/setting/pgs_setting.next /usr/lib/pgs/apps/setting/pgs_setting
    sync
    sha256sum /usr/lib/pgs/apps/setting/pgs_setting'
)
```

核对哈希后从桌面启动「设置」，不要直接后台拉起第二个前台应用。遇到 `TARGET_MISMATCH` 时先检查 Windows 工作台的设备连接和绑定。完整镜像更新才走 SDK 打包、`reboot loader`、RK-Bench 经 SMB 和 RockUSB 烧写；日常 UI 迭代无需整刷。

更多背景见 [开发交接备忘](dev-handoff.md)、[应用说明](apps.md)、[进程交接架构](architecture.md)。RK-Bench 命令手册在同级仓库的 `../RK-Bench/AGENT_GUIDE.md`（相对 `escreen/`）。
