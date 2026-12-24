# 设置应用：联调与实板验收

适用 RK3506、536×240 横屏。先看[设置使用指南](settings.md)核对操作，再按[架构指南](setting-architecture.md)定位代码。下面是复测步骤，不是当前固件的验收结果。PC 模拟器和 ARM 构建通过不能证明外设、重启或 Loader 已在板上验证。

## 交付前检查

**内核改动必须有验证结论、确有必要且已向用户单独说明。** 详见[开发限制](dev-handoff.md#内核改动硬性限制)和[本轮复核](setting-device/phase2/hardware.md#内核改动复核)。

新版实板先走[第一阶段验收](setting-device/phase1/verification.md#验收记录)：核对服务、系统总线策略和固件模板。第三阶段须按下述顺序成套升级，不能先启动新查询器。下文涉及模拟网络、USB 和音频外设的步骤仅在 PC 模拟后端复测，不代表实板已支持。

- **界面**：在 [PC 模拟器](../sim/README.md)上使用独立数据目录测试按键、触控、取消和错误恢复。不要拿日常环境的配置做清除或重置测试。
- **应用包**：核对清单版本、共享库、图标、出厂模板和硬件规则。资源或清单有变化时安装完整包，不能只复制二进制。
- **系统组件**：回滚的锁内版本复核需要配套的 [pgs-pkg](../tools/pgs-pkg)。UART-HID 的诊断属性来自同级 SDK 内核模块，不在设置应用包内。记录设备型号、应用版本、内核版本和驱动版本，区分未提供数据与真实零值。
- **实板**：使用有恢复手段的测试板验证分区、串口与电源操作。普通应用测试不需要整机刷写。重启及进入 Loader 前先保存工作，确认 USB 和供电条件。

第三阶段部署前先读[协议证据](setting-device/phase3/protocol.md#已核对的事实)和[升级与回退顺序](setting-device/phase3/verification.md#升级与回退)。旧设置应用和旧键盘主题都会主动写 hidraw，不能与新查询器同时启用。先退出两个旧进程、停止 S31，再替换应用、总线策略、服务与配套规则；重载总线策略后启动 S31。核对服务独占读写 fd，主题和 Monitor 只读；旧版回退先停查询。见[第三阶段实测与待验证项](setting-device/phase3/verification.md#当前验证基线)。

## 代码入口

| 入口 | 作用 |
| --- | --- |
| [main.c](../apps/setting/main.c) | LVGL 初始化、键盘分组、BACK / MENU 和淡入 |
| [pgs_app_setting.c](../apps/setting/src/pgs_app_setting.c) / [ui/](../apps/setting/src/ui/) | LVGL 生命周期、输入分发、共用首页及卡片。主循环在回调结束后刷新页面 |
| [menus/](../apps/setting/src/menus/) / [wlan/](../apps/setting/src/menus/wlan/) | 各页面和选项定义；WLAN 按列表、详情、IP、密码和连接进度拆分 |
| [settings_model.c](../apps/setting/src/settings_model.c) / [core/](../apps/setting/src/core/) | 无 LVGL 依赖的通用路由、选项读取、草稿及提交 |
| [键盘查询](../services/settingsd/keyboard/)与[快照](../modules/settings_client/keyboard_wire.c) | 只允许受信配置开启，运行态与偏好分离；应用不能传原始命令或设备路径 |
| [backend/](../apps/setting/src/backend/) | 设置与设备接口；设备端使用系统偏好服务；共用 UART-HID、存储、系统命令和包管理实现 |
| [icons/](../apps/setting/resources/icons/) | 9 个原始入口和 19 个蓝牙设备类型的 96×96 透明 PNG，由 [CMake](../apps/setting/CMakeLists.txt) 随应用资源安装；麦克风入口复用 [bt-mic.png](../apps/setting/resources/icons/bluetooth/bt-mic.png) |
| [test_setting.c](../sim/tools/test_setting.c) / [test_setting_backend.c](../sim/tools/test_setting_backend.c) | 模拟流程回归与独立后端契约测试，无需板子 |

设计源：[Figma 蓝牙设备图标](https://www.figma.com/design/rsOQ9SOvLCLuFn0xStbX6v/Escreen?node-id=4082-568) · [Figma 设置图标组](https://www.figma.com/design/rsOQ9SOvLCLuFn0xStbX6v/Escreen?node-id=4073-568)，复用[原菜单图标](https://www.figma.com/design/rsOQ9SOvLCLuFn0xStbX6v/Escreen?node-id=2004-404)的渐变底图、蒙版、圆角和描边。

## 本轮重点回归

| 页面 | 操作与期望 |
| --- | --- |
| 键盘 → 详细信息 | 入口只显示一行。进入后测试四页循环、横滑、圆点跳转、R 刷新、Esc 逐级返回。重进回第一页。切换已枚举、仅有串口和无接口三种输入，设备移除后不残留名称或 VID/PID。 |
| 键盘 → 通信统计 | 用真实串口核对波特率、HID 与 EScreen 版本、收发长度和能力。第一次成功枚举不计重新枚举，刷新不增加计数。旧驱动缺失项显示 `--`。用[满帧公式](setting-architecture.md#键盘uart-hid-枚举信息)复核收发速率。 |
| 电池 | 模拟 78% 时共享版显示「约 80%」，缺失读数时显示未知。内置版设 20% 阈值，模拟未充电的 20% 和 21%，只有前者提醒。模拟充电后提示消失。重开后偏好仍在；不匹配的机型或重复配置回退共享版。实板核对未进主题即有电量、状态推送不唤醒、服务断开撤旧值、重连自动恢复；无采样服务时不应显示示例读数。 |
| 更多设置 → 存储空间 | 核对系统与用户分区的已用容量、总容量、百分比；用户分区未挂载时不能重复列出根分区数据。 |
| 更多设置 → 系统管理 | 三个弹窗均默认取消；直接 Enter 或 Esc 不执行，取消后焦点留在原行，点击遮罩不激活底层行。模板损坏时重置失败且原配置仍在，正常重置保留硬件规则、其他应用、日志和存档。 |
| 重启 / 升级模式 | 在 PC 确认只出现模拟结果。实板分别确认普通重启后返回桌面、进入 Loader 后电脑可识别 USB 设备；仅看到「已发送」不能算通过。 |
| 应用 → 已安装应用 | 安装两个不同版本后断网，取消一次回滚再确认一次。检查程序版本、配置和存档，重启应用后生效。另测在确认期间用其他任务切换版本，旧确认不能继续切换；回列表核对新版本。 |

## 其他交互回归

### 导航与 WLAN

- 纯黑首页，5 列 × 2 行。第一行：WLAN、蓝牙、USB、键盘、显示；第二行：声音、麦克风、应用、电池、更多设置。图标下不放文字，顶部显示选中项及摘要，选中时放大提亮。
- 方向键移动，Enter 进入、切换或确认；编辑时 Esc 撤销，其余页面 Esc 逐级返回。首页 Esc 弹出 BACK / MENU，BACK 继续使用，MENU 淡出并返回桌面。不要在输入回调里递归调用 `lv_timer_handler()`，此前会导致返回菜单卡死。
- WLAN 左侧图标下方是开关。右侧三组共用一种网络行：已保存只显示扫描范围内的已存网络；附近网络排除当前连接和已保存的网络。每个网络只出现一次，都能进入详情。
- PC 预览：WLAN 左图标 74 px，选中开关时放大到 80 px，下方开关不带文字。开关、自动加入和焦点描边使用菜单的蓝粉渐变；当前连接用玫瑰色勾号和暖色信号图标标识。
- 两组模拟扫描各有 10 个网络，列表每屏 5 行，标注 2.4 GHz / 5 GHz，右侧滚动条显示列表位置。左键选择开关，右键回列表，上下选择，Enter 查看详情。按 R 或选「刷新」，右上角显示「正在扫描」和转圈动画。约 1.8 秒后 Home 从已保存列表消失，再刷新后恢复；若 Home 正连接则仍保留在首行。扫描期间可浏览原列表，Esc 或进入详情取消扫描。忽略网络需二次确认。
- 已连接网络的详情展示路由器地址、连接速度和 Wi-Fi 标准。按 ↑ 再按 Enter 或点击「IP 设置」进入。左右切换 DHCP / 静态 IP，静态模式下可编辑地址、路由器、子网掩码和 DNS。Enter 确认单项后选「保存」提交。Esc 取消当前字段；有未保存修改时返回会弹窗，默认「继续编辑」。改回原值或只查看 DHCP 地址直接返回。配置按网络独立保存，忽略网络时清除。
- 静态 IP 单项先校验格式和地址类型；保存时再检查 IP 与路由器是否同网段、互不冲突且可用。失败会保留草稿并聚焦问题项。切回 DHCP 不会把本轮未保存的地址覆盖到上次静态配置。
- 回归检查：选中 Workshop，按左键移到开关，按 R 待扫描结束后右移，应仍选中 Workshop，而非排序变化后的同一行。若目标已消失则回到首行。
- 首次连接 Pixel Hotspot 时，使用实体键盘输入 8 至 63 个可打印 ASCII 字符的**测试密码**，支持方向键、Backspace、Delete、Home、End。R 在输入框内是普通字符。Enter 提交，Esc 取消。控制器检查长度后将输入借给后端调用；模拟后端不验证、不保存密码。已保存网络和开放的「访客网络」无需输入密码。
- 连接进度按需显示「断开旧网络 → 连接 → 验证 → 获取 IP → 测试网络」，开放网络跳过验证。断开、关闭 WLAN、自动加入和忽略已连接网络也有过渡。取得 IP 前 Esc 保留原连接；之后只跳过测试。自动加入也测试，未联网或超时不撤销连接。完成后回到列表，右上角保留结果。

### 蓝牙、声音与麦克风

- 蓝牙目前使用中心设备模拟后端，点击开关右侧齿轮进入「本机设置」，可改名或切换可被发现。键盘从列表按左键选开关，再按右键选齿轮，Enter 进入。Esc 逐级返回到齿轮，右键回原设备。蓝牙关闭时仍可改名。R 刷新后 Pebble M350 若未连接则显示离线。首次给 K380 配对时，Enter 模拟键盘端确认，30 秒未确认可重试，Esc 可取消。也可同时连接鼠标、耳机。列表末尾进入“不常见设备”子页面可测试手环核对配对码、传感器以及仅广播的信标。
- 设备图标回归：在详情和配对中核对键盘、鼠标、通用 HID、耳机、音箱和手柄。进入“不常见设备”子页面检查穿戴设备、电脑、手机等，未识别的设备应使用蓝牙标志。蓝牙主列表、本机设置和整机蓝牙开关不应沿用上一个外设图标。
- 音频回归：依次连接 Soundcore Q30、Desk Speaker，确认仅耳机显示扬声器标记；打开音箱详情，启用「媒体音频」，应保持两台连接但仅音箱为输出。断开音箱应切回耳机，手动关闭耳机输出或断开最后一台音频设备应回到系统声卡。在「声音 → 输出设备」检查当前输出标记与蓝牙列表一致。
- 声音页左侧为静音开关，右侧为媒体音量、输出设备、按键音和系统提示音。静音时拖动音量并切换提示音，确认静音仍开启；取消静音后保留新值。「输出设备」只列系统声卡和已连接的蓝牙音频设备。未连接、仅配对、纯输入设备不出现。按 R 不扫描。选中另一台设备应直接切换并返回，不显示配对或连接进度；切回系统声卡不应断开蓝牙。蓝牙关闭时仅有系统声卡。
- 麦克风：191 的 ACODEC 麦克风硬件不可用，[配置](../apps/setting/resources/config.json)按机型排除该卡，并继续过滤 ES8311 回环。未连接其他输入时应显示「暂无可用麦克风」。在蓝牙设置中连接有麦克风的耳机或耳麦后，设备列表只列可用输入。
- 输入设备回归：点选设备切换输入；按 → 或点齿轮只调整该设备。蓝牙和外接麦克风只有增益，内置麦克风另有 AEC、ANS、AGC。AGC 开启时手动增益置灰；确认关闭后恢复原值。切换设备不串用参数，设备掉线应退出详情，不影响播放输出。

### 应用与 USB

- 应用回归：↑↓ 选行或滑动，只有可更新项显示标记。设备与包管理模拟根支持[签名源与安装](packages.md)，卸载仍为预览。清除数据会实际删除对应用户配置，使用隔离的 `PGS_DATA_DIR` 测试。确认框默认取消，进度按 Esc 不删除。确认后应保留存档和日志并重新统计，重新打开列表不会重建文件，重新启动对应应用后才恢复私有配置。清除设置应用的私有配置不重置系统偏好。
- USB 页左侧是总开关，右上角显示 USB 线缆状态，有联网结果时并列显示。点击开关或按 ←、Enter 切换；关闭后只能操作总开关或返回。重新开启后按 → 回到之前的列表项，检查三项开关和网络配置均保留，旧测试结果已清除。总开关仅写入模拟值 `KEY_USB_ENABLED`，尚未接入 USB 时钟控制。
- 右侧「USB 调试」「文件传输 (MTP)」「USB共享网络」独立切换。关闭共享后，「网络配置」保留原值并置灰，点击无效，上下键跳过。重新开启共享后才能进入配置，不自动执行测试。网络配置按电脑系统选择 Windows（RNDIS）或 macOS / Linux（ECM），只支持静态 IPv4。切换模式和确认字段只改草稿。编辑时 Esc 取消单项；整页有修改时返回会询问是否放弃，默认继续编辑。改回原值应直接退出。
- 保存回归：切换模式后按「保存」，观察停止 USB → 重新枚举 → 连接 → 配置 IP → 测试网络；只改地址则从配置 IP 开始。提交前可取消并继续编辑，提交后 Esc 可跳过测试。测试无响应或超时仍显示「配置完成」，回列表后右上角保留测试结果。关闭共享后清除测试结果，保留线缆状态。
- 「测试」在「保存」右侧，等高等宽。网络开启且没有未保存更改时可用，也可在表单按 R。仅检查已保存配置，不重复提交，结束后回表单。USB 和 WLAN 测试时只提示「链接测试可能需要几秒钟」，右上角显示「已连接」或「未连接到互联网」。PC 模拟器分别发起异步 ping，实际探测的是宿主机当前网络，并非实板链路。
- 模拟电脑共享网络时，网关填电脑的 USB 网卡地址；只有电脑提供 DNS 转发时才可用同一地址作为 DNS。检查同址、跨网段和广播地址被拒绝，修改 DNS 后保存并重进可回读。模拟器不修改电脑共享或实板网络。

### 显示

1.91 正式规则已启用主亮度、空闲变暗和自动息屏。64 是非零档下限，只有满足唤醒保护条件且到达息屏截止时才写 0。2.29 暂无实板规则。先做[只读盘点](setting-device/phase2/hardware.md#上板先做只读盘点)，再按[工程机标定](setting-device/phase2/hardware.md#工程机标定)和[验收表](setting-device/phase2/verification.md#验收表)分别核对。不要向猜测出的节点试写。

- 增量部署须核对 S31、服务、规则的 root 属主、七个应用的程序和清单、core 0.1.1 槽、键盘直写及旧 Idle 规则。旧槽 0.1.0 保留。核对板端 `/etc/pgs/hardware.json` 中 1.91 的 `allow_off=true`，重启 S31，确认监护和工作进程都在运行，快照 `can_off=true`。只换应用不会更新服务或固件规则，旧前台没有唤醒保护声明时不允许自动息屏。
- 开机时不打开设置，先读取观察工具和标准背光缓存。状态为 `Accepted` 不代表光学验证通过。测试前备份主备与标记；自动化结束核对版本再恢复，用户后来产生的偏好不能覆盖。实测范围和数据见[1.91 联调记录](setting-device/phase2/evidence.md#191-第二阶段实板联调)。

- [Monitor Input 唤醒](setting-device/phase2/wake.md#monitor-input-唤醒)：输出切换到电脑，桌面和键盘主题页分别等待变暗，再按普通键。确认主档恢复、电脑正常收键、前台不误操作；电量和 WPM 等状态轮询不应阻止再次变暗。
- 显示页从上到下为「屏幕亮度」「息屏时间」「变暗亮度」「变暗时间」。左侧图标固定；↑↓ 选行、←→ 直接调整，Esc 返回。默认 65% 亮度、30 秒后变暗至 20%、5 分钟后息屏。检查屏幕亮度从 65% 降至 5% 再恢复，变暗亮度上限应为 39% → 3% → 39%，已选比例不漂移。两个计时不能同为 3 分钟；永不变暗时变暗亮度不可选；永不息屏不影响变暗。
- 检查长 SSID 只在超宽时截断或滚动，英寸符号使用 ASCII 双引号，避免目标字体缺字。

## 测试与增量编译

先完成[无屏测试](setting-architecture.md#回归验证)和[SDK 首次构建](../README.md#2-首次构建-sdk)。以下在仓库根目录执行，使用同级 SDK 的 Buildroot 增量编译并生成精简版。仅需暂存单个应用时也可使用 `pgs bundle-setting`，它不生成签名包。

```bash
set -e
stage=$(mktemp -d)
br="$(realpath ../sdk/buildroot/output/rockchip_rk3506_pgs)"
make -C ../sdk/buildroot O="$br" ARCH=arm pgs-escreen-rebuild
"$br/host/bin/arm-linux-strip" --strip-unneeded -R .comment \
  -o "$stage/pgs_setting" "$br/target/usr/lib/pgs/apps/setting/pgs_setting"
sha256sum "$stage/pgs_setting"
(cd "$br/target/usr/lib/pgs/apps/setting/resources" && sha256sum defaults.json config.json icons/*.png icons/bluetooth/*.png)
```

## 实板替换

**先检查远程状态。** 在 Windows 工作台建立到编译机的反向隧道后，运行 `"$RK" doctor --json`。若服务器本地端口未监听，重连隧道；若板和 ADB 在线但 `control: false`，在「设备设置 → 远程 Agent 授权」勾选交互控制，并为「本次授权」选择有效时长再保存。默认「保持原到期时间」不会给已过期的授权续期。ADB 增量测试不需要开放分区烧录权限。

**不要混用两套启动布局。** 若仍从 `/usr/bin/pgs_menu` 启动，先退出正在运行的设置，按旧布局迁移流程备份并导入数据，再切换匹配的启动脚本、桌面、会话总线入口和版本化运行库。只替换设置会让旧桌面和新设置分别操作不同的“当前应用”记录。新系统服务走 System Bus，桌面切换仍走 Session Bus。[1.91 板验证记录](setting-device/phase1/verification.md#2026-12-22-实板验证)列出了实际验证步骤与边界。

优先走[完整包安装](packages.md#5-下载安装与回滚)，这样清单、签名、资源与版本一致，能够回滚。旧布局首次升级请先按[迁移步骤](build.md#单应用升级与旧数据迁移)处理。

以下单文件替换只用于临时联调，**绕过包管理器，不产生上一版备份**。仅在测试板已有匹配的清单、共享库、图标、出厂模板和硬件配置时使用。先在设置首页按 Esc → MENU，确认桌面恢复且旧应用已退出。

沿用上一步的 `stage`。将 `RK` 指向已配置的 RK-Bench 客户端，`RK_BOARD` 指向测试板别名，核对设备列表和目标绑定后再替换：

```bash
(
  set -e
  : "${RK:?请指定 RK-Bench 客户端}" "${RK_BOARD:?请指定测试板别名}"
  export RK_BOARD RK_SESSION="setting-$$"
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

核对哈希后从桌面启动「设置」，不要直接后台拉起第二个前台应用。遇到 `TARGET_MISMATCH` 时先检查工作台的设备连接和绑定。记录实际测试结果，未执行的硬件操作标为未验证。

另见[应用说明](apps.md)、[进程交接架构](architecture.md)和[Buildroot 集成](build.md#buildroot-集成)。
