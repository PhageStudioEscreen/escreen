# 设置应用架构与修改指南

适用于 [apps/setting](../apps/setting/)。页面操作和截图见[设置使用指南](settings.md)，部署和验收见[设置交接](setting-handoff.md)。

> [设备设置服务](../services/settingsd/)已接入系统总线。已保存 [10 项偏好](setting-device/phase1/preferences.md#字段和界面转换)，1.91 已启用主亮度、空闲变暗和受保护的自动息屏，音频和电源仍只保存偏好。详见[第二阶段显示实现](setting-device/phase2/README.md)与[八阶段计划](setting-device/README.md)。[第三阶段键盘与共享电池](setting-device/phase3/README.md)已接入独立查询线程、系统总线快照和两个只读应用。

PC 默认使用[模拟后端](../apps/setting/src/backend/mock/)，ARM 默认使用[设备后端](../apps/setting/src/backend/device/)，两者复用[平台代码](../apps/setting/src/backend/common/)。PC 与实板共用模型和 LVGL 视图，差别在于编译选项和可用服务：

| 功能 | PC 模拟器 | 实板默认实现 |
| --- | --- | --- |
| 键盘、存储空间 | 键盘样例或指定测试目录；分区使用示例容量 | UART-HID 枚举、可选协议查询与驱动计数；读取实际分区 |
| 电池 | 示例读数可通过环境变量覆盖 | 共享版使用键盘样本，缺失时显示未知；内置版仅保存偏好，不把键盘当屏幕电池 |
| 文件与包 | 重置、清除会写入测试目录；配置包管理根后可实际安装和回滚测试包 | 配套包管理器操作安装目录，私有配置独立保存 |
| 重新启动、升级模式 | 仅预览，不能调用主机重启命令 | 确认后请求设备重启或进入 Loader |
| 显示、声音 | 交互模拟 | 服务保存偏好并按机型执行显示策略；声音只保存，无服务时只读 |
| WLAN、蓝牙、USB、麦克风、语言和时间 | 交互模拟；连通性检测可能实际发起 ping | 暂不提供模拟连接、模拟采集或写入；未实现的入口显示不可用 |

### 实板功能与后续设计

这一页以代码当前行为为准。第 4–8 阶段共享[模块接入与兼容约定](setting-device/contracts.md#6-后续阶段共用契约)，不修改已有 10 项偏好的含义。下列链接指向待实现的设备控制，不表示相应页面已在实板开放。

| 当前能复用的 UI / 数据 | 实板仍缺少的部分 |
| --- | --- |
| [WLAN 连接、密码、地址编辑](#wlan按流程拆分) | [第四阶段](setting-device/phase4/README.md)：真实无线事件、凭据、DHCP、路由和 DNS |
| [USB 组合与静态 IPv4](#usb通过电脑共享的网络上网) | [第五阶段](setting-device/phase5/README.md)：单一 Gadget 控制者、主机验证、断线恢复 |
| [蓝牙列表、配对界面](#蓝牙中心设备) | [第六阶段](setting-device/phase6/README.md)：BlueZ 身份、Agent 请求、真实连接与忘记 |
| [声音偏好](#声音音量与输出设备)及[麦克风规则](#麦克风机型排除规则与设备设置) | [第七阶段](setting-device/phase7/README.md)：实际 PCM、静音、输入输出路由和处理链路 |
| [更多设置](#更多设置)与[内置电池偏好](#电池共享与内置) | [第八阶段](setting-device/phase8/README.md)：跨应用语言与时间、RTC、内置电量计和省电执行 |

## 先找修改位置

以下路径以 [apps/setting/src](../apps/setting/src/) 为根。要改一个选项，先到对应目录，不必从主循环往下找。

| 需要修改 | 文件 | 修改内容 |
| --- | --- | --- |
| 屏幕亮度、变暗亮度 | [brightness/option.h](../apps/setting/src/menus/display/brightness/option.h)、[dim_level/option.h](../apps/setting/src/menus/display/dim_level/option.h) | `minimum`、`maximum`、`step` |
| 变暗时间、息屏时间 | [dim/option.h](../apps/setting/src/menus/display/dim/option.h)、[timeout/option.h](../apps/setting/src/menus/display/timeout/option.h) | 独立时长表同时记录秒数和文案，0 表示「永不」 |
| 显示列表顺序、首页摘要 | [display/page.c](../apps/setting/src/menus/display/page.c) | `items` 排列和 `summary` 回调 |
| 亮度初值、USB 状态、设备信息等示例值 | [backend/mock/values.c](../apps/setting/src/backend/mock/values.c) | 按逻辑键初始化，和卡片位置无关 |
| Wi-Fi 热点、信号、扫描结果、耗时 | [backend/mock/wifi.c](../apps/setting/src/backend/mock/wifi.c) | `networks`、`scans`、`duration_ms` |
| 纯视觉调整 | [ui/](../apps/setting/src/ui/) 或对应菜单的 `view.c` | 通用控件改共享视图，单页特例留在本页 |
| 首页图标顺序、子页登记 | [menus/registry.def](../apps/setting/src/menus/registry.def) | `CATEGORY` 是首页入口，`SUBPAGE` 只登记子页 |

### 目录与屏幕的对应关系

普通页面的每个选项在自己目录下定义 `option.h`，有子页的选项在同一个目录里另放 `page.c`。例如 [更多 → 语言和时间](../apps/setting/src/menus/more/language/) 中，`option.h` 是父页入口，`page.c` 管理子页四个选项，`locale/option.h` 才是语言选择。键盘入口、更多设置和它的四个子页使用纵向列表。键盘详情和系统管理等需要翻页、弹窗或进度的页面另有专用控制器。

| 一级菜单 | 目录内的入口 |
| --- | --- |
| [WLAN](../apps/setting/src/menus/wlan/) | 列表、网络详情、密码、IP 设置、连接进度，见下文 |
| [蓝牙](../apps/setting/src/menus/bluetooth/) | 电源、本机设置（名称与可被发现）、分组列表、设备详情、配对进度 |
| [USB](../apps/setting/src/menus/usb/) | 总开关、线缆状态、USB 调试、文件传输 (MTP)、USB共享网络、网络配置 |
| [键盘](../apps/setting/src/menus/keyboard/) | 详细信息 → 设备信息、接口信息、功能支持、通信统计（只读） |
| [显示](../apps/setting/src/menus/display/) | 屏幕亮度、息屏时间、变暗亮度、变暗时间 |
| [声音](../apps/setting/src/menus/sound/) | 静音、媒体音量、输出设备、按键音、系统提示音 |
| [麦克风](../apps/setting/src/menus/microphone/) | 输入静音、设备列表、各设备独立增益、内置麦克风 3A |
| [应用](../apps/setting/src/menus/apps/) | 应用列表、版本与更新提示、存储详情、操作确认与进度 |
| [电池](../apps/setting/src/menus/battery/) | 共享：估算电量、充电状态；内置：电量、充电状态、可选传感器读数、低电量提醒、省电模式 |
| [更多设置](../apps/setting/src/menus/more/) | about/本机信息、language/语言和时间、proxy/网络代理、storage/存储空间、[backup/备份与恢复](../apps/setting/src/menus/more/backup/)、system/系统管理 |

## 依赖方向

```text
main.c → pgs_app_setting.c            LVGL 生命周期、分发按键/点击、延迟重绘
          ├─ ui/                      首页、卡片、共用控件、专用视图注册
          └─ menus/*/view.c           需要独立布局时使用，例如 WLAN
                   │ 输入 ↓  ↑ 读取模型、渲染
         settings_model.c + core/     页面路由、焦点、编辑草稿、注册表
          ├─ menus/*/page.c           组合选项、计算摘要与联动
          └─ menus/*/controller.c     特殊交互、校验、命令及状态转换
                   │ 请求 ↓  ↑ 结果快照
         backend/*.h                  纯 C 数据和函数表，不使用 LVGL
                   │
         backend/mock/ 或 device/     编译期选择；两者复用 common/
```

- **前端**：[pgs_app_setting.c](../apps/setting/src/pgs_app_setting.c) 管理一个 LVGL 屏幕。控件只把输入交给模型，读取当前快照；不执行系统命令、扫描、联网或持久化。事件回调结束后，主循环再清理和构建页面，不能在回调内递归执行 `lv_timer_handler()`。
- **模型**：[settings_model.h](../apps/setting/src/settings_model.h) 保存每个实例的导航、编辑草稿和后端快照。页面描述为只读数据。[settings_model.c](../apps/setting/src/settings_model.c) 处理通用输入，单页联动由本页 `resolve` 修改选项副本。例如[更多设置](../apps/setting/src/menus/more/page.c) 根据语言选项更新“语言和时间”入口摘要。
- **后端**：[settings_backend.h](../apps/setting/src/backend/settings_backend.h) 定义普通设置的键和值及 USB 网络配置，[wifi_backend.h](../apps/setting/src/backend/wifi_backend.h) 定义 Wi-Fi 命令和快照，[bluetooth_backend.h](../apps/setting/src/backend/bluetooth_backend.h) 定义中心设备的蓝牙服务。实现不接收页面编号、卡片位置、鼠标事件或 LVGL 对象，也不引用任何菜单文件。模型和后端可脱离图形库编译测试。

## 设备偏好：草稿与回执

同步提供方的 `write` 返回成功仍表示已更新。设备端走 `stage`，更新的只是页面草稿。[设备适配器](../apps/setting/src/backend/device/device.c)独立维护已提交快照、在途补丁、后续输入和重置确认版本。滑杆松手、开关、离页主动提交；连按合并 500 ms。[客户端](../modules/settings_client/client.c)在独立 GLib 上下文中订阅、读写和重连；主线程轮询结果。冲突或超时后先核对，绝不自动用新版本重发。MENU 等待提交，超时可核对或再次退出。电量、存储和其他页面任务不随系统偏好重置。

## 键盘：UART-HID 枚举信息

[键盘页](../apps/setting/src/menus/keyboard/page.c)只有一行「详细信息」，点击整行或按 Enter 才开始本页的 sysfs 详情复查。服务端查询和电池采样不依赖详情页打开。每次进入详情从「设备信息」开始，左右键或横向滑动循环翻页，点底部圆点可直接跳转。详情打开期间每秒复查一次，Enter 或 R 立即刷新。Esc 或点击左侧图标返回键盘入口并停止本页轮询，再返回设置首页。

| 页面 | 显示内容与来源 |
| --- | --- |
| 设备信息 | 同一 HID 设备的名称、VID/PID、设备版本和 EScreen 协议版本。设备版本取自 `input/inputN/id/version`，与另两个协议版本互不替代。 |
| 接口信息 | 通过设备树别名确认的 UART 口、Linux 分配的 `serialN-M`、波特率、HID 协议版本和最大收发报告长度。没有别名就只显示 Linux 设备名，不按编号推测 UART。 |
| 功能支持 | [解析报告描述符](../apps/setting/src/backend/common/hid_reports.c)，显示标准键盘、NKRO、鼠标、多媒体控制、系统控制、游戏手柄、VIA 和 EScreen 接口。勾号表示描述符声明，横线表示未声明，问号表示无法判断。NKRO 识别键盘用途页的多键位图；VIA 和 EScreen 要求同一应用集合实例内的收发用途、报告 ID 和字段布局匹配，不能将不同集合的输入和输出拼成一个接口。接口声明不表示固件已实现全部命令。 |
| 通信统计 | 驱动累计的错误、超时、重新枚举次数，以及按最大报告长度计算的理论收发载荷速率；缺失的读数用 `--`，不会把未知计成零。 |

[读取后端](../apps/setting/src/backend/common/uart_hid.c)只使用设备树 `compatible` 匹配 `pgs,hid-over-uart` 的串口和它下面的 `BUS_RS232`（0013）HID 子设备。串口存在但没有 HID 子设备时，第二页只给出接口和配置波特率。SDK 驱动在注册 HID 前校验波特率，191 设备树配置 UART3、1000000 baud；缺少 `baudrate` 属性时采用驱动默认的 115200，格式错误不猜值。枚举状态不是在线探测结果。

**查询所有权**：只有[设置服务的查询线程](../services/settingsd/keyboard/keyboard.c)根据固件规则主动查询。[设备校验](../apps/setting/src/backend/common/hid_transport.c)复核总线、VID/PID、端口、字符设备与 sysfs 父子关系、已打开节点的描述符。遇到多个候选、异常布局或已知上限不足（收 22 B、发 2 B）不写。先发 `0E 01` 识别协议，确认 `0001` 后才能查询电池与主题；[报告契约](setting-device/phase3/protocol.md#报告契约)区分 2 B 请求、22 B 状态、描述符长度和传输上限。不能再用 4 B 缓冲截断读取。模拟器不打开真实设备。

**应用**：[设备后端](../apps/setting/src/backend/device/device.c)在详情可见时异步读取 sysfs，按同一端口和实例合并[服务快照](../modules/settings_client/pgs_keyboard.h)；刷新不重查已确认的版本。键盘主题先就绪[只读队列](../apps/keyboard/src/keyboard_hidraw.c)，再请求服务补齐初始状态，动画事件仅供本地消费。两个应用从同一键盘快照取电池，断开、换代或过期清除旧值；状态变更不增加偏好修订号。详见[验证记录](setting-device/phase3/verification.md#当前验证基线)。

**Monitor Input**：键盘输出至其他主机时，设置服务可以通过同一 UART-HID 的独立只读队列接收报告 `0x0F`。仅更新显示活动时间，不触发协议查询，也不依赖键盘主题应用常驻。详见[报告校验与唤醒](setting-device/phase2/wake.md#monitor-input-唤醒)。

**SDK 驱动接口**：使用配套的 `kernel-6.1/drivers/hid/uart-hid/uart-hid-core.c` 构建并加载 UART-HID 模块后，串口设备目录下的 `uart_hid/` 提供只读属性。仅升级设置应用不会更新驱动。按设备树端口累计，核心模块卸载或重启后清零。

- `errors`：写失败、帧失步、报告拒收及无效回复等。连续为重新同步而丢弃的字节只记一次。
- `timeouts`：等待回复超时、发送超时或丢弃停滞的残帧。不把普通空闲和 UI 刷新计入超时。
- `reenumerations`：该端口第一次成功注册之后又成功注册 HID 的次数。打开页面、翻页、设备复位或失败的探测不计数。
- `hid_version` 是 HID 描述符 BCD 版本。`input_max`、`output_max` 是扣除两字节长度字之后的报告上限。页面取传输上限与报告描述符最大长度的较小值；旧内核没有上限时仅按报告描述符估算。

**理论速率**：收、发方向均以屏幕为参照。设 `R` 为最大报告字节数（含报告 ID），编号报告的 `I=1`，无编号的 `I=0`。8N1 每传输一字节占 10 位。输入帧 IREP 有 4 字节魔数和 2 字节长度，输出帧 OREP 另有 2 字节寄存器地址。满帧有效载荷速率为 `baud × (R − I) / [10 × (R + 帧头长度)]` B/s。示例：1000000 baud、收发各 32 B 且都有 ID 时，得到 81.58 / 77.50 kB/s（1 kB = 1000 B）。这不是实测速率，不包含空闲、命令往返或处理延迟。

回归：[接口与描述符](../sim/tools/test_uart_hid.c)、[键盘翻页与速率](../sim/tools/test_setting.c)。

## 更多设置

[主列表](../apps/setting/src/menus/more/page.c)依次是本机信息、语言和时间、存储空间、系统管理。[列表视图](../apps/setting/src/menus/more/view.c)沿用显示页的双分组布局。方向键逐行选择，Enter 或点击进入，Esc 或左侧图标返回原选中行。语言和时区先编辑草稿，再按 Enter 确认或 Esc 取消；自动校时和 24 小时制直接切换。当前为模拟设置，不改主机语言或时间。

[本机信息](../apps/setting/src/backend/device/about.c)由设备端异步读取设备树、内核版本和 MemTotal；系统内存指 Linux 管理的容量，不是焊接容量或当前剩余量。系统偏好服务不可用时仍可查询。

[存储空间](../apps/setting/src/menus/more/storage/page.c)只列系统分区和用户分区。每行显示「已用容量 / 总容量」，使用率和进度条按同一比例计算。入口摘要显示用户分区的已用容量和总容量。进入更多设置或存储空间时，[后端](../apps/setting/src/backend/common/storage.c)重新读取根分区和 `/userdata`，未使用的保留块不计入已用容量。容量按 MiB / GiB / TiB 显示。服务和页面共用[挂载身份核对](../utils/pgs_mount.c)，核对独立 ext4 卷、同一启动盘及 userdata 分区名；未独立挂载的用户分区或无效读数显示「暂无数据」。PC 模拟器使用示例容量，不读取宿主机磁盘。

[系统管理](../apps/setting/src/menus/more/system/page.c)依次列出「重置设置」「重新启动」「升级模式」。点击整行或按 Enter 打开[确认对话框](../apps/setting/src/menus/more/system/view.c)，默认选中「取消」。←→ 选择，Enter 确认；Esc 只关闭弹窗，保留原选中行。对话框打开时不能选底层项目。软件包更新和回滚仍在「应用」中操作。

- **重置设置**：实板确认后用打开弹窗时的代次和修订号请求[系统服务](setting-device/phase1/storage.md#保存与重置)，仅重置显示、声音和电池偏好，清除旧备份。PC [模拟后端](../apps/setting/src/backend/mock/values.c)先校验出厂模板中的亮度及变暗上限、音量和开关。允许旧模板缺少电池分组；若存在，该组必须提供有效提醒档位和省电开关。成功原子替换私有配置后才应用新快照；模板无效或写入失败时保持原配置。不会清空用户分区、其他应用的配置、存档或包内硬件规则。模拟器也会实际重置自己的设置偏好。
- **重新启动 / 升级模式**：仅设备构建启用[电源命令](../apps/setting/src/backend/common/system.c)。通过 SDK 的 BusyBox 分别请求 `/sbin/reboot` 和 `/sbin/reboot loader`，不使用强制重启。异步等待命令退出时禁止重复提交；命令成功仅表示请求已发送，本页不再接受第二次提交。进入 Loader 模式后需用 USB 连接电脑，不会自动刷写固件。PC 模拟器和无屏测试不调用主机重启命令。

## 电池：共享与内置

每台设备只显示一个版本。设备服务从 `/etc/pgs/hardware.json`、模拟器从包内[硬件配置](../apps/setting/resources/config.json)读取 `battery`，不从用户偏好、屏幕尺寸、充电状态或温度传感器推断类型。修改后实板重启服务，模拟器重启应用。

| `battery` 的值 | 生效范围 |
| --- | --- |
| `{"type":"shared"}`（出厂值）、缺失、`battery`、`type` 或 `models` 字段重复、类型不认识或配置损坏 | 共享电池 |
| `{"type":"internal"}` | 使用此包的所有设备均为内置电池版 |
| `{"type":"internal","models":["PhageStudio EScreen 2.29"]}` | 示例：仅当设备树型号完整匹配时为内置；列表为空、无效、未匹配或读不到型号时均为共享 |

- **共享电池**：[页面](../apps/setting/src/menus/battery/page.c)只使用键盘上报的电量和是否在充电。首页摘要和详情使用同一估算，例如 78% 显示「约 80%」。十格电量条取近似值，低于 10% 显示「不足 10%」，四舍五入到 100% 时显示「90% 以上」。即使报到 100% 也不据此判定充满。不显示电压、温度、续航或管理开关。点击左侧图标或 Esc 返回。
- **内置电池**：[视图](../apps/setting/src/menus/battery/view.c)显示原始百分比和连续电量条。「已充满」只认后端明确报告。电压和温度分别按是否有读数显示。↑↓ 切换设置行，←→ 或点击指定提醒档位，Enter 切换省电模式。提醒可选关闭、10%、20%、30%，默认 20%；仅当明确未充电且有效电量不高于阈值时显示右上角提醒和首页电池角标。充电时不会弹出低电量提醒。
- **偏好与硬件分离**：[出厂模板](../apps/setting/resources/defaults.json)中的 `battery.warning_percent` 为 0、10、20、30（0 关闭），`battery.saver` 为布尔值。实板由服务更新系统偏好；PC 只更新私有配置的对应字段，保留其他设置；写入失败时保留原值，不覆盖损坏的配置。旧配置缺少电池字段时使用默认值。清除设置应用数据不改变硬件类型。
- **后端边界**：[快照](../apps/setting/src/backend/settings_backend.h)中 `KEY_BATTERY_LEVEL.number` 在 `battery.level_reported` 为真且数值在 0–100 时有效，充电状态使用 `KEY_BATTERY_CHARGING.number`，两项可独立缺失。内置电池电压以 mV 上报，0 表示不可用；温度以 0.1 °C 上报，单独标记是否有效。[模拟后端](../apps/setting/src/backend/mock/values.c)只在 PC 和无屏测试中注入示例数据，实板在没有采样服务时保持未知。省电模式只保存偏好，不切换硬件电源策略。[回归用例](../sim/tools/test_setting_battery.c)覆盖配置匹配、共享只读、缺失读数、提醒边界、旧配置和写入失败。

## 显示：亮度与空闲时间

[显示页](../apps/setting/src/menus/display/page.c)沿用 USB 的双分组列表。上组为屏幕亮度和息屏时间，下组为变暗亮度和变暗时间。[视图](../apps/setting/src/menus/display/view.c)左侧图标固定显示，模拟器右上角提供时间摘要和限制提示，设备端显示执行能力、故障或保存进度。前端不直接写背光。[显示控制器](../services/settingsd/display/display.c)独立计算亮度和空闲截止。1.91 走原版 DCS，2.29 只匹配 PWM，未标定时仅保存偏好。当前正式参数和逐项结果以[第二阶段实板记录](setting-device/phase2/evidence.md#191-第二阶段实板联调)为准。

[前台输入保护](../utils/pgs_wake.c)用短生命周期进程锁协调，core 0.1.1 在 libinput 入队前过滤唤醒动作，直接读取 evdev 的两款游戏也使用相同截止时间；不独占带 POWER 的 UART 键盘。激活息屏还要求输入源完整、前台已接入、监护存活以及固件明确允许。任一条件缺失都不能把新偏好当作已经熄光。

- **亮度**：屏幕亮度默认 65%，范围 5% 至 100%，每次调整 5 个百分点。变暗亮度默认 20%，每次调整 1 个百分点，范围为 1% 至屏幕亮度的 60%（向下取整）。[亮度联动](../apps/setting/src/backend/display_config.h)保留用户设定的比例，屏幕亮度变化时重新计算，不用上一次取整后的结果递推。两条滑杆共用 0–100% 刻度，短竖线标出变暗上限。例如屏幕亮度为 65% 时上限为 39%，降至 5% 时仍可选 1% 至 3%。
- **计时**：两项都从最后一次操作起算。息屏可选 3、5、10、15、30 分钟或永不，默认 5 分钟；变暗可选 15、20、25、30、45 秒，1、2、3 分钟或永不，默认 30 秒。变暗必须先于息屏：一项选了 3 分钟，另一项跳过 3 分钟，不自动改写对方。永不变暗时保留变暗亮度，但置灰并跳过；永不息屏时仍可变暗；二者均为永不则常亮。
- **操作**：↑↓ 只选行，←→ 直接调整，时间和亮度到边界即停止。模拟端更新内存，设备端合并连按后异步保存。触控可点时间两侧箭头或拖动亮度滑杆，松手才提交一次。Esc 直接返回，不用 Enter 确认。写入失败时保持原值并提示重试。

## 声音：音量与输出设备

[声音页](../apps/setting/src/menus/sound/page.c)与显示页共用[双分组列表和滑杆](../apps/setting/src/ui/controls.c)。图标下方的「静音」开关打开表示静音；音量、输出设备、按键音和系统提示音仍可配置。静音不会清空音量，调节音量或切换输出也不会自行解除静音。将媒体音量降到 0 不改变静音开关或提示音偏好。

- **主页面**：↑↓ 选项，音量行 ←→ 每次调整 5 个百分点（0–100%），触控拖动松手时提交一次。音量行按 ↑ 或从其他行按 ← 选中静音，→ 返回原行。Enter 切换开关或进入输出列表。输出行显示设备名，右上角显示本机、蓝牙设备类型和可用电量，静音时显示静音状态。
- **[输出列表](../apps/setting/src/menus/sound/output/)**：第一行固定为系统声卡，下面只列出已连接且可播放的蓝牙耳机、耳麦和音箱。按稳定设备槽位保留焦点，不依赖扫描可见性。无蓝牙服务、蓝牙关闭或没有已连接音频设备时，只显示系统声卡。扫描、配对和连接均在蓝牙页完成。
- **切换输出**：↑↓ 选中，Enter 或点按直接切换声卡，成功后返回声音页。选择当前输出不重复写入。若目标已断开或切换失败，保留选择页并提示重试，不尝试重连。声音页与[蓝牙详情](../apps/setting/src/menus/bluetooth/details/audio/)共用同一输出记录，切换不改变蓝牙连接、静音或音量。当前只更新模拟状态。

## 麦克风：机型排除规则与设备设置

[麦克风页](../apps/setting/src/menus/microphone/page.c)直接列出可用输入，左侧保留独立于播放的麦克风静音开关。↑↓ 选行，点按未选用的设备或按 Enter 切换输入；点齿轮或按 → 打开该设备的设置，不切换输入。当前输入也可按 Enter 进入设置。Esc 返回列表并保留焦点。

- **配置位置**：[硬件规则源](../apps/setting/resources/config.json)既用于构建固件，也随应用安装供模拟器按[清单](../apps/setting/base/info.json)读取。实板由[设置服务](../services/settingsd/config/store.c)读取 `/etc/pgs/hardware.json`，按机型过滤后发布给客户端；只换应用资源不能改变运行中的固件规则。修改对应文件后分别重启服务或模拟应用。规则无效时禁用本机采集；蓝牙输入是否可用需独立确认。
- **排除规则**：[解析器](../apps/setting/src/core/mic_config.c)读取 `microphone.excluded_inputs`。按 `card` 精确匹配稳定声卡名称或 ID，不用枚举序号或界面昵称。可选的 `device` 指定采集 PCM 号，省略时排除该卡全部采集端。可选的 `model` 精确匹配设备树型号；省略时对所有机型生效。读取不到型号时保守应用全部排除规则。每个机型最多 8 条有效规则，卡名最多 63 字节。仅过滤输入，不影响播放。
- **191 硬件限制**：[模拟清单](../apps/setting/src/backend/mock/values.c)保留硬件能枚举的原始端点。所有机型排除 ES8311 的 AEC 回环和 Loopback。仅 `PhageStudio EScreen 1.91` 另行排除存在硬件缺陷的 `rk3506-acodec-mic` 和 `rk3506acodecmic`，不能因为设备树有此节点就把它当成可用话筒。板端读取 `/proc/device-tree/model`；PC 模拟器默认 191，可用 `PGS_ESCREEN_MODEL=229` 模拟另一机型的输入策略。
- **[设备设置](../apps/setting/src/menus/microphone/view.c)**：增益范围 0–100%，默认 60%，步长 5 个百分点。只有后端明确标记 `built_in` 的本机输入有回声消除（AEC）、噪声抑制（ANS）、自动增益（AGC）开关；启用 AGC 时跳过手动增益，关闭后恢复原值。蓝牙和其他外接输入只有增益。每次通过 `write_mic` 指定目标设备槽位和参数，不使用全局增益或全局 3A。调整非当前设备不会改变输入、输出或静音。当前只做模拟，不录音、不运行 DSP。
- **选择与掉线**：[输入控制器](../apps/setting/src/menus/microphone/input/controller.c)在默认选择、列表和提交时应用同一规则。蓝牙端必须已连接并明确报告 `has_microphone`，不能仅凭支持播放判定。首选输入不可用时优先回退到合格的本机输入，其次为蓝牙输入。正在设置的设备掉线时退出子页，不把操作转给回退设备。若均不存在，只显示「暂无可用麦克风」，不提供虚构的系统声卡或可写控件。

## 应用：列表、存储与操作

- **清单**：[平台提供方](../apps/setting/src/backend/common/apps.c)只读枚举 `$PGS_SHARE_DIR/apps/<id>/info.json`，源码预览兼容 `<id>/base/info.json`。名称优先取 `name.zh-cn`，其次取 `name.en`；缺少名称或版本的条目跳过。先按 `index`、再按目录名排序。图标取清单旁的 `icon.png`，解码失败时用「应用」图标。版本和[配置位置](architecture.md#应用元数据)来自包内清单，更新提示来自最近一次已验证的软件源清单，非托管 PC 预览除外。
- **[软件源](packages.md)**：默认只有官方 GitHub 源。自定义软件源可在核对公钥后添加、启停、改名、更换仓库或删除。管理独立于应用配置。
- **[磁盘占用](../apps/setting/src/backend/common/storage.c)**：进入详情时才分别统计应用包和私有数据目录，按实际分配的 512 字节块汇总后转为 KiB，与 `du -skx` 对照。包含目录，不跟随符号链接，不跨挂载点，同一目录树内的硬链接只算一次。缺少私有目录时显示 0，读取失败时不显示伪造总量。共享 core、字体及系统 D-Bus 注册链接不在包内。源码预览只计 `base/`、私有 `resources/` 和可用的本机二进制，不计工程源码，标注“预览”。
- **[应用主页](../apps/setting/src/menus/apps/manage/view.c)**：已安装应用、未安装应用、下载缓存三行，下方为本地安装和软件源。已安装列表展示实际来源，未安装列表按应用 ID 合并；版本页逐个展示来源、版本与缓存状态。支持明确换源、降级、仅下载，非官方安装必须确认。
- **[详情与确认](../apps/setting/src/menus/apps/detail/view.c)**：总占用为应用包与私有目录之和。没有候选时禁用版本选择。仅当私有配置是可安全清除的普通文件，且模板可读、可用于初始化时才启用「清除数据」。即使目录里有日志或存档，缺少配置时也不能清除。所有确认框默认选「取消」。
- **[回滚](packages.md#回滚刚更新的应用)**：从本地 `apps/.previous-<id>` 读取上一版，不依赖软件源或下载缓存。按数字比较三段版本，仅在备份更旧且对应运行库存在时显示入口；确认后复核两端版本，独立调用 `pgs-pkg rollback <id>`。成功后重新读取应用清单、来源、更新提示和占用。列表刷新后重新核对选中项；版本在确认期间发生变化时返回列表，不复用旧的操作焦点。回滚不恢复用户数据，运行中的设置需退出重开。
- **[进度与结果](../apps/setting/src/menus/apps/progress/controller.c)**：在设备或已指定独立包管理根时，安装及更新通过[独立进程](../apps/setting/src/backend/common/packages.c)执行。下载结束前可取消；切换安装目录时不可取消。更新界面只在安装完成、目录重新读取并核对版本后报告成功。卸载仍只改进程内快照。清除数据在最后一步重新解析应用清单，确认路径没有变化后才实际删除该应用的用户配置。执行中 Esc 可取消。完成后重新统计磁盘占用，不把整个目录算作释放空间；即使没有其他文件，空目录本身仍可能占用一个磁盘块。
- **[配置生命周期](../utils/pgs_paths.c)**：清单中的 `paths.defaults` 是包内只读配置模板，`paths.config` 是私有配置。升级、枚举和打开详情不重建用户配置。首次启动或清除后再次启动才初始化。不会清除出厂模板、麦克风排除规则、电池类型、主题、ROM、存档、最高分或日志。PC 的亮度和声音更改只在进程内模拟。设备服务仅首次导入旧私有配置；应用重建私有模板不会覆盖系统偏好。
- **回归**：[应用测试](../sim/tools/test_setting_apps.c)覆盖更新后回滚、配置重置、清除前取消、失败重试、文件保留、占用重算、焦点与空列表。[路径测试](../sim/tools/test_pgs_paths.c)覆盖并发初始化、升级、损坏或缺失的模板、链接隔离、主题和存档。

## WLAN：按流程拆分

| 功能 | 主要入口 |
| --- | --- |
| 选中、分组、扫描后恢复焦点 | [list/controller.c](../apps/setting/src/menus/wlan/list/controller.c)、[list/view.c](../apps/setting/src/menus/wlan/list/view.c) |
| 开关与刷新动画 | [list/power](../apps/setting/src/menus/wlan/list/power/)、[list/scan](../apps/setting/src/menus/wlan/list/scan/) |
| 详情操作 | [details/controller.c](../apps/setting/src/menus/wlan/details/controller.c) 组合 [连接/断开](../apps/setting/src/menus/wlan/details/connect/)、[自动加入](../apps/setting/src/menus/wlan/details/auto_join/)、[忽略](../apps/setting/src/menus/wlan/details/forget/) |
| IP 配置 | [details/ip](../apps/setting/src/menus/wlan/details/ip/) 下的 mode、address、router、mask、dns、save；[控制器](../apps/setting/src/menus/wlan/details/ip/controller.c) 统一校验草稿 |
| 密码与进度 | [password](../apps/setting/src/menus/wlan/password/)、[progress/view.c](../apps/setting/src/menus/wlan/progress/view.c) |

`settings_wifi_t` 存放焦点和表单，`wifi_snapshot_t` 是已发布的网络状态。网络 ID 是稳定槽位，不能用排序后的行号代替；`connected = -1` 表示未连接。可见 ID 按当前连接、已保存、附近网络去重分组。上限为 `WIFI_CAPACITY`，当前模拟库有 11 个网络，两轮各可见 10 个。新增样例时同步调整两轮 ID 和数组长度。

连接、断开、扫描等命令立即返回。当前页面的 `tick` 调用后端 `poll`，用返回值区分无变化、阶段变化和快照更新。阶段切换复用同一个进度面板和圆弧。

- **加入网络与访问互联网是两件事**：[模拟后端](../apps/setting/src/backend/mock/wifi.c)在获得 IP 时发布新连接，再异步测试互联网。手动连接、切换和自动加入走同一流程。取得 IP 前取消保留原网络和测试结果；之后 Esc 只跳过测试，不撤销连接或忘记新网络。离开 WLAN 后继续回收已取消的探测任务。
- **测试结果**：USB 和 WLAN 复用[异步探测](../apps/setting/src/backend/mock/network_ping.c)和[状态文案](../apps/setting/src/ui/network_status.c)，各自保存结果。测试阶段至少显示 1.8 秒，最多等待 7 秒。右上角显示「已连接」或「未连接到互联网」。WLAN 列表刷新时临时显示扫描状态，刷新后恢复结果；断开或修改生效的 IP 配置后清除旧结果。PC 模拟器只探测宿主机当前网络，不会实际切换无线网络。
- **IP 设置**：Enter 确认单项，整页「保存」才提交。Esc 先取消正在编辑的字段；返回时若有效配置发生变化，USB 和 WLAN 共用[确认框](../apps/setting/src/ui/network_input.c)，默认「继续编辑」。DHCP 预填地址不算修改，切回 DHCP 不覆盖上一次已提交的静态配置。

密码输入框属于前端。新加密网络提交时，控制器校验长度，将仅在本次调用有效的字符串传给 `join`；已保存或开放网络传 `NULL`。模拟实现不读取、不记录密码。异步实现不能持有控件内部指针或将密码写到日志。当前 noVNC 链路仅用于测试，不要输入真实凭据。

## 蓝牙：中心设备

[蓝牙入口](../apps/setting/src/menus/bluetooth/page.c) 将控制器注册到通用路由。[模拟后端](../apps/setting/src/backend/mock/bluetooth.c) 维护本机状态和设备槽位，每台设备独立记录可见、已配对和已连接状态。与 WLAN 不同，连接新外设不应断开已有外设。真实适配器应按稳定身份映射槽位，不用名称或扫描顺序作为主键。

| 功能 | 实现与交互约定 |
| --- | --- |
| 本机设置 | [电源](../apps/setting/src/menus/bluetooth/power/)与 WLAN 共用左侧布局。开关右侧齿轮进入[本机设置](../apps/setting/src/menus/bluetooth/local/)，其中[名称](../apps/setting/src/menus/bluetooth/local/name/)和[可被发现](../apps/setting/src/menus/bluetooth/local/discoverable/)各自独立。可被发现控制其他设备能否找到本机，不影响主动扫描。关闭蓝牙断开连接并关闭可见性，保留本机名称与配对记录。 |
| 分组和排序 | [列表控制器](../apps/setting/src/menus/bluetooth/list/controller.c) 按已连接 → 已保存 → 附近设备分组。组内键盘、鼠标、耳机及耳麦优先，其后是音箱、手柄和通用 HID；同优先级按信号排序。附近的穿戴设备、传感器、信标及未知类型在[不常见设备子页](../apps/setting/src/menus/bluetooth/list/uncommon/)独立列出，点击、Enter 或右键进入。子页支持刷新；从详情返回保留选中项和滚动位置。配对成功后设备回到主列表。 |
| 设备操作 | [详情](../apps/setting/src/menus/bluetooth/details/) 显示类型、协议、蓝牙地址、信号及设备报告的电量。断开保留配对，忽略需二次确认。离线设备可忽略但不能重连；仅广播设备不可配对。 |
| 音频输出 | [「媒体音频」开关](../apps/setting/src/menus/bluetooth/details/audio/) 只对已连接的耳机、耳麦和音箱可操作。列表中的扬声器标记和[声音页](../apps/setting/src/menus/sound/page.c)共用同一输出状态，不依赖行号。 |
| 配对 | [进度页](../apps/setting/src/menus/bluetooth/progress/) 显示连接、验证、配对和服务发现。键盘显示输入码，数字比较设备需核对确认，免码设备自动推进。模拟验证等待 30 秒，超时可重试，完成前可取消；重连已配对设备不重复验证。 |
| 共用控件 | [radio.c](../apps/setting/src/ui/radio.c) 和 [steps.c](../apps/setting/src/ui/steps.c) 提供开关、焦点、扫描、单行输入和分段动画。蓝牙与 WLAN 共用渲染，不共用设备状态。 |

[蓝牙回归测试](../sim/tools/test_setting_bluetooth.c) 通过模拟时间检查列表排序、子页返回与焦点恢复、离线设备、配对码、超时、取消、多设备并存和断开重连。模拟确认不等于真实的外设鉴权。

**连接状态和播放设备分开管理。** 每台设备可以独立连接，但 `bt_snapshot_t.audio_output` 只保存一个设备 ID，或用 `BT_SYSTEM_AUDIO` 表示系统声卡。在蓝牙页连接首台音频设备后自动选中，后续连接不抢占。声音页只切换现有输出。手动关闭当前输出会直接切回系统声卡，不断开蓝牙。当前输出断开或被忽略时，模拟后端按稳定槽位顺序选择剩余已连接的耳机或音箱；没有可用设备或关闭蓝牙时回退系统声卡。取消蓝牙连接操作不会改变路由。真实后端需在音频服务确认切换后再发布快照；当前模拟实现不会改变主机声卡。

### 设备图标与快照边界

[设备类型表](../apps/setting/src/menus/bluetooth/devices/controller.c) 统一映射类型、中文标签、图标路径和排序优先级。后端只提供类型，设备名称或蓝牙地址不会拼入文件路径。增加一种设备时，更新 [后端枚举](../apps/setting/src/backend/bluetooth_backend.h)、类型表、[模拟设备目录](../apps/setting/src/backend/mock/bluetooth.c) 和 [类型测试](../sim/tools/test_setting_bluetooth.c)。耳机、耳麦和音箱允许输出，只有麦克风的设备不计入输出。

- [Figma 源稿](https://www.figma.com/design/rsOQ9SOvLCLuFn0xStbX6v/Escreen?node-id=4082-568) 为 608×480 的透明画板，按 1× 导出 PNG，每格从 `(128 × 列, 128 × 行)` 开始，列和行从 0 计数。裁取 96×96，不缩放，保留透明通道。共 5 列 × 4 行：
  1. 键盘、鼠标、HID、耳机、音箱
  2. 手柄、穿戴设备、传感器、信标、手机
  3. 电脑、打印机、遥控器、平板、麦克风
  4. 电视、耳麦、相机、定位器、蓝牙兜底
- 前 19 张安装到 [icons/bluetooth/](../apps/setting/resources/icons/bluetooth/)。末格是参考，运行时复用首页的 [蓝牙标志](../apps/setting/resources/icons/settings-bluetooth.png)。鼠标由 Figma 生成后调整，键盘和蓝牙来自原设置图标，其他轮廓基于 Microsoft Fluent UI System Icons 1.1.348 调整，随资源保留 [MIT 许可](../apps/setting/resources/icons/bluetooth/LICENSE-Fluent.txt)。
- [图标加载器](../apps/setting/src/ui/home.c) 仅额外缓存一个解码后的 96×96 BGRA 图标（36 KiB 像素数据），在旧页面被清理后切换，未知类型、缺图、解码失败或尺寸不符均回退到蓝牙图标。详情与对应设备的进度页共用同一映射。
- 本机设置不阻塞扫描，扫描完成时保留改名草稿。实际设备掉线后重新检查可用操作；未配对目标消失时退出详情并清除确认态。真实键盘需要对端完成配对码输入，本机 Enter 只在模拟模式下代替键盘确认。

## USB：通过电脑共享的网络上网

[USB 主列表](../apps/setting/src/menus/usb/page.c)左侧是[总开关](../apps/setting/src/menus/usb/power/)。线缆状态显示在右上角，有联网测试结果时两者并列显示；线缆接入不代表互联网可用。按 ← 聚焦总开关，Enter 切换，→ 回到原列表项。关闭时只写入 `KEY_USB_ENABLED`，清除旧联网结果，隐藏并禁用子项；重新开启时保留各子项、模式和 IPv4 配置。总开关为后续硬件时钟控制预留入口，当前只更新模拟状态，**不控制时钟、不改变实板功耗**。

[USB 调试](../apps/setting/src/menus/usb/adb/)、[文件传输](../apps/setting/src/menus/usb/mtp/)和[USB共享网络](../apps/setting/src/menus/usb/tethering/)分别通过 `write` 提交。三个开关互不联动。只有开启「USB共享网络」后才能进入「网络配置」。关闭共享后保留已保存的模式和地址，配置行置灰、不响应点击，方向键跳过该行；重新开启不会自动保存或测试。

- **方向**：电脑共享网络给屏幕。界面按电脑系统显示 Windows（RNDIS）和 macOS / Linux（ECM）。[选择模式](../apps/setting/src/menus/usb/tethering/mode/)只修改草稿，保留已填地址，不重启 USB、不测试。USB 只配置静态 IPv4。
- **静态字段**：[本机 IP](../apps/setting/src/menus/usb/tethering/address/)属于屏幕；[网关](../apps/setting/src/menus/usb/tethering/gateway/)填写电脑 USB 网卡的固定 IP，而非电脑的 WLAN IP。两端使用相同的[子网掩码](../apps/setting/src/menus/usb/tethering/mask/)。[DNS](../apps/setting/src/menus/usb/tethering/dns/)可填提供 DNS 转发的电脑 USB 地址或其他可达的解析服务器。
- **编辑与校验**：USB 与 WLAN 复用[字段定义](../apps/setting/src/backend/ipv4_config.h)、[两列输入控件](../apps/setting/src/ui/network_input.c)和[校验](../apps/setting/src/core/ipv4.c)，草稿和已提交值彼此独立。单项确认检查格式，整页保存时才检查本机地址和网关是否同网段、互不相同且可用。DNS 可以与网关相同，也可以不在 USB 网段。
- **退出与撤销**：[表单控制器](../apps/setting/src/menus/usb/tethering/controller.c)按协议和四个地址的实际字符串比较草稿。编辑中 Esc 只撤销当前输入；离开有更改的表单时弹出「继续编辑 / 放弃更改」，默认继续编辑，保留原焦点。改回原值直接返回。
- **保存进度**：[进度控制器](../apps/setting/src/menus/usb/tethering/test/controller.c)与[视图](../apps/setting/src/menus/usb/tethering/test/view.c)复用 WLAN 的分段进度控件。仅在协议改变时预演「停止 USB → 重新枚举 → 连接」。配置 IP 阶段结束时用 [save_usb_network](../apps/setting/src/backend/settings_backend.h) 一次提交协议与四个字段。提交前 Esc 回草稿，提交失败保留草稿供重试。未提供保存回调时，右侧只显示三个开关。
- **连通性**：保存成功且网络已开启时自动测试；「测试」或 R 只复测已保存配置，不写入、不重新枚举。存在未保存更改、网络关闭或缺少 `ping_usb` 时禁用手动测试。测试阶段通过 `poll` 等待结果，超时或无响应也显示「配置完成」，右上角单独显示连通性。此时 Esc 只跳过检测，不回滚已经保存的配置。手动测试结束回表单，保存结束回 USB 列表。
- **模拟范围**：[模拟设置](../apps/setting/src/backend/mock/values.c)仅在进程内有效。停用、枚举及连接是前端演示，不修改电脑共享、ConfigFS、网络接口或路由。PC 模拟器的 ping 不能验证屏幕的 USB 链路、静态地址或 DNS。当前 SDK 的 `S45usbconfig` 只有 ADB、MTP 和 RNDIS；实板支持 ECM 需启用 `CONFIG_USB_CONFIGFS_ECM` 并适配启动脚本。
- **回归验证**：[USB 回归测试](../sim/tools/test_setting_usb.c)用可控的异步结果覆盖总开关、共享开关与配置入口联动、保存、放弃、失败重试、无响应和超时，不访问网络。

## 扩展与替换

**修改已有选项**：只改该目录下的 `option.h`。可用类型为只读信息、子页入口、开关、百分比和枚举选择。若变更枚举顺序，检查模拟值与将来真实值的索引映射。新增有状态选项需要在后端契约中登记逻辑键，并提供初值。

**新增普通页面**：按 [更多设置](../apps/setting/src/menus/more/) 创建 `page.c` 和对应的选项目录，在注册表添加 `CATEGORY(ID, name)` 或 `SUBPAGE(ID, name)`，导出 `name_page`。子页由父页 `ITEM_LINK.target` 指向；首页图标默认取 `resources/icons/settings-<icon>.png`，带子目录的相对路径可复用已有资源。首页两行五列，普通页默认使用 2×2 卡片。纵向列表在页面定义中设置 `list_rows` 为实际行数（1–4），并在 [ui/custom.c](../apps/setting/src/ui/custom.c) 注册对应视图。普通选择项最多四个值，时长项由各自的时长表定义；当前返回逻辑支持一级入口加一层普通子页。更多层级不能只加描述，需扩展导航栈或用专用控制器。

**新增独立交互**：参考 [WLAN 页面](../apps/setting/src/menus/wlan/page.c) 的 `settings_controller_t`，并在 [ui/custom.c](../apps/setting/src/ui/custom.c) 注册 `settings_view_t`。前者负责进入、选择、输入和时间推进，后者处理 LVGL 生命周期、文本输入和增量刷新。[CMake](../apps/setting/CMakeLists.txt) 递归收集菜单目录中的 `page.c`、`controller.c`、`view.c`；其他命名的源文件需要显式登记。不要直接包含另一个 .c 文件。

**替换模拟实现**：

- 测试或组合不同服务：通过 `settings_init_with_backend()` 传入生命周期覆盖模型的函数表。普通项 `load` 发布初始值，`write` 报告成功或失败，选填的 `poll` 发布电量等变化。WLAN、蓝牙和应用各有独立函数表，可以分别替换。未配置蓝牙服务时显示“蓝牙不可用”，缺少应用清单服务时显示“无法读取应用列表”。
- 设备回调：`read_keyboard` 和 `read_partitions` 分别填充只读快照。[系统管理控制器](../apps/setting/src/menus/more/system/page.c)只在确认后调用 `system_action`。首次调用的任务号为 0；异步操作返回 `SYSTEM_PENDING` 时必须给出正任务号，后续调用用它轮询原请求。任务号无效或缺少回调时按失败处理。
- 整体替换：新建后端目录，在其顶层 .c 文件中实现并导出唯一的 `settings_default_backend`。配置 CMake 时传入 `-DPGS_SETTING_BACKEND_DIR=/绝对路径/后端目录`。留空按平台选择，不会同时链接两套实现。主机显式选择 device 时仅连接 `PGS_TEST_BUS_ADDRESS` 指向的私有总线。
- 硬件 I/O 放到后端。回调在应用线程执行，不能等待网络或调用 LVGL。建议后台服务将事件排队，由 `poll` 在主线程发布完整快照。连接中的阶段表、目标 ID 和字符串要在视图使用期间有效。网络等后续硬件操作不可把模拟计时视为真实成功。

## 备份服务边界

[设备客户端](../apps/setting/src/backend/common/backup.c)复用有界异步子进程管道，仅向固定程序发送单行 JSON。设备端请求为 `/usr/bin/pgs-backup request`，模拟和无屏测试只在显式指定隔离的 `PGS_BACKUP_TEST_TOOL` 时运行夹具。旧固件、损坏回执、指纹不完整和复核失败都不降级为直接读写文件。退出时释放任务句柄，已提交的写入不自动重放。

[导航测试](../apps/setting/tests/backup_ui.c)默认通过[协议夹具](../apps/setting/tests/test_backup_ui.py)验证错误回执和逐个公钥确认；在下方无屏构建完成后，给 CTest 设置 `ESCREEN_TEST_HISTORY` 为配套 Buildroot 的 `board/rockchip/rk3506/pgs-overlay/usr/libexec/pgs/history` 绝对路径，运行 `ctest --test-dir build-sim/setting-tests -R test_setting_backup_ui --output-on-failure` 可用同一组按键和临时设备根调用真实备份模块。两者都不重启主机或键盘。

## 回归验证

设备服务和客户端有[独立的隔离测试](setting-device/phase1/verification.md#主机与实板分开验收)，使用临时根和私有 D-Bus。

[CI Build](ci.md#怎样看-pr-检查结果) 对设置模型和后端执行 GCC 静态分析，并用 AddressSanitizer 和 UBSan 运行 10 项无屏测试。其中[系统管理测试](../sim/tools/test_setting_system.c)检查损坏模板不会覆盖有效配置、重置不改硬件规则或存档，以及重启和升级只走预览。[应用测试](../sim/tools/test_setting_apps.c)与[包管理测试](../sim/tools/test_pgs_packages.py)分别检查界面行为和实际目录切换。

本地无屏测试从仓库根目录运行，只需 Linux 主机上的 C 编译器和 CMake，不依赖 SDK、LVGL 或屏幕：

```sh
cmake -S apps/setting -B build-sim/setting-tests -DPGS_SETTING_TESTS_ONLY=ON
cmake --build build-sim/setting-tests -j4
ctest --test-dir build-sim/setting-tests --output-on-failure
```

[菜单与模拟流程测试](../sim/tools/test_setting.c) 覆盖页面可达性、摘要、编辑、扫描、连接、密码和 IP 配置。[替换后端测试](../sim/tools/test_setting_backend.c) 不链接默认模拟实现，验证键值读写、撤销、写入失败与重试、去重和异步快照。[麦克风测试](../sim/tools/test_setting_microphone.c)读取实际 JSON，覆盖机型排除、无设备、输入切换、热拔插、内置 3A 及设备间的参数隔离。

只构建设置应用的 PC 可执行文件（需要主机 SDL2 等开发库），可在第一行追加后端目录参数：

```sh
cmake -S apps/setting -B build-sim/setting-only
cmake --build build-sim/setting-only --target pgs_setting -j4
```

在现有 SDK 工作区中启动浏览器预览（使用工作区的 `build-sim` 构建目录）：

```sh
source env.sh
pgs sim-web-detach PGS_APPS=setting
```

从 [PC 模拟器](../sim/README.md) 查看实际渲染。重点检查首页、各项摘要、子页返回焦点、连接阶段的连续动画和取消后的状态。实板编译和部署另见 [设置交接](setting-handoff.md)。
