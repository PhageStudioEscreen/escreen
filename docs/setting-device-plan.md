# EScreen 实板设置后端开发计划

**状态：第一阶段已实现，1.91 实板已验证偏好链路，验收范围见下文。** 详见[实现、构建与测试记录](setting-device-phase1.md)和[设置应用架构](setting-architecture.md)。阶段 2–8 仍是规划。第一阶段只保存偏好，不控制硬件。

目标是让用户在「设置」里改一次，退出应用后仍生效，重启设备后能恢复。亮度、网络和音频等系统功能不应依赖「设置」或桌面进程一直运行。

## 1. 谁负责什么

```text
设置 UI ── 实板后端 ──┐
桌面、其他应用 ───────┴─ libpgs_settings ── System D-Bus ── pgs-settingsd
                                                               ├─ 读硬件规则和出厂值
                                                               ├─ 校验并保存系统偏好
                                                               └─ 连接驱动和系统服务

设置 UI ── 模拟后端 ── 隔离测试数据（PC，不接宿主机系统总线）
设置 → 应用 ────────── pgs-pkg（安装、更新、回滚仍走包管理器）
```

| 组件 | 位置与责任 |
| --- | --- |
| 设置前端 | 保留 [LVGL 视图和页面控制器](../apps/setting/src/menus/)，只处理交互、草稿、确认和结果展示。 |
| 实板与模拟后端 | 在现有[后端接口](../apps/setting/src/backend/settings_backend.h)后使用[设备实现](../apps/setting/src/backend/device/)。保留 [mock/](../apps/setting/src/backend/mock/) 和无屏测试。[共用实现](../apps/setting/src/backend/common/)负责包管理、分区、UART-HID 和电源命令。 |
| C 客户端 | [静态客户端](../modules/settings_client/pgs_settings.h)。封装连接、快照、异步请求和变更通知。桌面与其他应用不解析系统配置文件。 |
| 常驻服务 | [pgs-settingsd](../services/settingsd/)。一个不链接 LVGL 的 C 进程，内部按配置、总线、显示、音频、网络等分模块，按需接入硬件。系统偏好只由它写入。 |
| 同级 SDK | Buildroot 声明依赖、安装服务、总线策略、出厂文件和启动脚本；内核、设备树、固件由 SDK 维护。不把系统服务当成普通应用发布。 |

保留现有 [Session D-Bus 前后台切换协议](architecture.md#d-bus-协调协议)。设备管理用独立的 **System D-Bus**，不在桌面切换接口上追加硬件命令。应用退出不终止服务；服务暂时不可用也不能卡住桌面。

## 2. 八个阶段与验收目标

先把偏好保存、恢复和出错处理做通，再逐项让硬件执行。**保存的目标值、硬件实际值、设备是否支持**是三件事。每阶段沿用 PC 模拟、无屏回归和 ARM 构建，涉及硬件的结论另做实板验收。

| 阶段 | 交付范围 | 如何证明完成 |
| --- | --- | --- |
| [1. 设置服务与配置](setting-device-phase1.md) | 服务、C 客户端、配置校验、迁移、备份、重置、开机加载 | 修改亮度偏好，第二个客户端收到通知；退出设置、重启服务和设备后仍可读回。此阶段不以面板变亮为通过条件。 |
| 2. 显示与本机信息 | **先接通真实亮度**，再做自动变暗、息屏、唤醒、本机信息和分区复核 | 改亮度后核对面板与驱动读数；切换应用仍计时，唤醒恢复用户亮度；用户分区缺失时不重复统计根分区。 |
| 3. 键盘与共享电池 | 复用 UART-HID 枚举、版本和统计；串行处理键盘请求，加入电池查询 | 插拔、超时、重新枚举后不残留旧数据；电量只显示估算值，缺少充电状态不影响电量展示。 |
| 4. WLAN | 扫描、连接、忘记、自动加入、DHCP、静态 IPv4、DNS 和检测 | 空白设备能首连；错误密码不记为成功；重启后可重连，切换 WLAN 不破坏 USB 路由。 |
| 5. USB | 统一 Gadget 管理，接入 ADB、MTP、RNDIS、ECM 和静态网络配置 | 屏幕可通过 Windows 的 RNDIS 或 macOS/Linux 的 ECM 使用电脑共享的网络；重枚举失败可恢复原组合和调试通道。 |
| 6. 蓝牙 | 开关、改名、发现、配对确认、连接、忘记和重连 | 真实外设完成配对；取消不留伪连接；重启保留配对，支持多个外设并存。 |
| 7. 音频 | 先做 ALSA 与蓝牙播放、静音、输入选择和增益，再接回声消除、降噪与自动增益 | 实际播放与采集验证路由；拔出设备正确回退；通过处理前后录音验证算法，不以开关状态代替效果。 |
| 8. 语言、时间与电源 | 统一语言、时区、12/24 小时制、自动校时；按硬件接入内置电池和省电策略 | 桌面与设置显示一致；离线、联网和重启分别验证时间；无电量计的机型不显示假读数。 |

## 3. 现有能力与需要补齐的组件

规划时的基线为 EScreen `de05e2d` 和同级 RK3506 SDK 的 1.91 eMMC 配置。以下是源码、Buildroot 安装树和本地镜像的核对结果，**不是实板测试记录**。2.29 的差异来自设备树，实际节点需在对应机型上确认。

| 模块 | 可复用 | 接入时要处理的问题 |
| --- | --- | --- |
| 运行环境 | BusyBox init、系统 D-Bus、GLib/GIO、cJSON、eudev | 在 `S30dbus` 后启动服务，`S32escreen` 不等待无线设备就绪。现有 [CMake 后端选择](../apps/setting/CMakeLists.txt)是编译期选择，不是运行时切换。 |
| 显示 | 1.91 为 DSI 面板，SDK 的 `panel-simple` 有 DCS 背光实现；2.29 为 PWM 分档背光 | 运行时枚举 [backlight](https://docs.kernel.org/gpu/backlight.html) 节点，按实际范围映射百分比。空闲计时跨前台应用，变暗或息屏不能覆盖用户亮度；不与前台应用争夺 DRM。 |
| 键盘与电池 | [UART-HID 读取](../apps/setting/src/backend/common/uart_hid.c)和[版本查询](../apps/setting/src/backend/common/hid_version.c)已经存在；配套键盘固件有 `0x24` 查询 | 同一设备的查询共用队列，不直接占用串口。应答有效载荷为状态（0 未知、1 未充电、2 充电中）和电量。建议平时每 30 秒读一次，查看电池时加快。内置版另查 [power_supply](https://docs.kernel.org/power/power_supply_class.html)，不能仅凭温度通道推算电量。 |
| WLAN | RTL8723DU、[wpa_supplicant 控制接口](https://w1.fi/wpa_supplicant/devel/ctrl_iface_page.html)、libwpa_client、libnl、udhcpc、iproute2 | `S99wpa-supplicant` 在无保存网络时跳过启动，停止时会结束所有 DHCP 客户端。改为可空配置启动、按接口管理租约；WLAN 与 USB 统一处理路由优先级和 DNS。暂不增加网络管理套件。 |
| USB | ConfigFS、FunctionFS、ADB 和 RNDIS | `S45usbconfig` 与 `S50usbdevice.sh` 可能操作同一 Gadget，`S60netdevice` 还会写固定地址。只保留一个配置入口。补齐 `CONFIG_USB_CONFIGFS_ECM`、`BR2_PACKAGE_UMTPRD` 及配套脚本，限制 MTP 导出范围。 |
| 蓝牙 | BlueZ、蓝牙 USB 驱动、HID/HOG 插件 | 通过 [Adapter](https://bluez.readthedocs.io/en/latest/adapter-api/)、[Device](https://bluez.readthedocs.io/en/latest/device-api/) 和 [Agent](https://bluez.readthedocs.io/en/latest/agent-api/) 接口处理发现、连接和配对。不要把已配对当作已连接。 |
| 声音与麦克风 | ALSA、BlueALSA 及其 ALSA 插件、Rockchip 音频处理库 | 确认 BlueALSA 自启动、设备角色与播放路由；采集单独确认可用输入。保留 1.91 麦克风排除规则。接入 3A 前验证采集格式和回声参考信号。 |
| 其他系统功能 | 设备树、procfs、tzdata、ntpd；已有[分区读取](../apps/setting/src/backend/common/storage.c)、[重启请求](../apps/setting/src/backend/common/system.c)和[包管理器](packages.md) | 确认实板 RTC、启动校时和 Loader 行为。应用更新与系统升级分开；现有功能不因替换后端而丢失。 |

## 4. 配置归属与生命周期

第一阶段使用 **JSON + cJSON**。偏好数据量小，服务串行处理写入，不引入数据库。下表是设备上的目标布局；第一阶段只落地[首批字段](setting-device-phase1.md#首批配置)，不提前启用网络或其他硬件。

| 设备路径 | 所有者与用途 |
| --- | --- |
| `/etc/pgs/hardware.json` | 固件提供的机型规则，如电池类型、麦克风排除表。只有明确指定且机型匹配才用内置电池，否则共享。 |
| `/etc/pgs/defaults.json` | 固件提供的出厂偏好。与用户文件分开，重置时读取并校验，不从正在更新的应用目录取值。 |
| `/userdata/pgs/system/settings.json` | 服务保存的普通系统偏好及版本。先保存显示、声音和电池偏好，后续扩展无线开关、USB 模式与地址、输入输出选择、语言和时间。 |
| `/userdata/pgs/system/settings.bak` | 上一次通过校验的系统偏好，用于故障恢复，不是应用回滚目录。 |
| `/userdata/pgs/system/initialized` | 一次性导入标记。主备丢失时不得当成首次引导。 |
| `/userdata/pgs/system/networks.json` | 第四阶段加入。按稳定网络标识保存自动加入、DHCP 或静态地址配置，不含认证密钥。 |
| `/userdata/pgs/system/private/wpa_supplicant.conf` | 第四阶段由 wpa_supplicant 管理认证资料。只在验证成功后保留，限制文件访问，不在普通查询中返回。 |
| `/userdata/lib/bluetooth/` | BlueZ 管理配对资料。当前 SDK 将其存储根设为 `/data`，打包镜像中该路径指向 `/userdata`。不复制密钥。 |
| `/userdata/pgs/system/audio.json` | 第七阶段加入。按稳定硬件标识保存各输入增益、处理偏好与输出音量，不使用声卡序号、扫描行号或临时槽位。 |
| `/userdata/pgs/apps/<id>/` | 延续[应用私有目录约定](architecture.md#应用元数据)。桌面选择、主题、存档和日志不搬入系统偏好。软件源、缓存和收件箱仍由包管理器管理。 |

**后续字段规划**（不属于第一阶段的写入接口）：

| 分组 | 保存什么 | 不保存什么 |
| --- | --- | --- |
| WLAN 与蓝牙 | 各自的启用状态、网络自动加入偏好、蓝牙本机名称和可发现偏好 | 扫描列表、当前连接状态、配对码 |
| USB | 总开关、ADB、MTP、网络开关、`rndis` 或 `ecm`、本机地址、网关、掩码和 DNS | 线缆连接状态、临时接口编号、联网检测结果 |
| 音频 | 首选输入输出、麦克风静音、各设备独立参数。优先设备掉线时临时回退，不抹掉用户选择 | 当前 ALSA 枚举序号、临时音频流、录音数据 |
| 语言与时间 | 语言代码（如 `zh-cn`）、时区名（如 `Asia/Shanghai`）、自动校时和 24 小时制开关 | 菜单下标、当前时间、上次同步结果 |

**保存时机。** 开关确认后提交；滑杆拖动只预览、松手提交；连续按键建议合并最后约 500 ms 的变化。网络表单点「保存」后才提交。接入硬件后先检查能力、应用并核对结果，再持久化；保存失败要恢复原值或明确提示实际状态。电量、信号、租约、分区占用和错误计数是读数，不是偏好。

**升级与清理。** 应用更新或回滚只切换程序；清除应用数据只清该应用配置。「重置设置」恢复普通系统偏好，不等于忘记网络、取消配对或清空用户分区。后续增加新的重置范围时同步修订确认文案和测试。语言由第八阶段从桌面私有配置迁到系统偏好，桌面以后只读系统语言，避免两处互相覆盖。

## 5. 交付前检查

- **确认镜像内容。** 规划时暂存树和已打包镜像的布局不一致。第一阶段已重建本地根文件系统；已出厂设备仍需分别核对。联调要分别检查安装树、最终镜像和实板，不能只看编译成功。旧布局先走[应用迁移](build.md#单应用升级与旧数据迁移)。
- **区分工厂镜像和升级镜像。** 现有整机刷写清单包含 `userdata.img`。建议工厂初始化可写入用户分区，日常固件升级排除该分区，并用升级前后的偏好和存档对照验证。不要用覆盖用户分区的整刷验证配置持久化。
- **限制数据访问。** 当前开发镜像的 USB 文件共享范围过宽。产品配置只导出专用交换目录；用户凭据不进入共享目录、普通 JSON、日志、命令行或广播信号。目录权限不能隔离同一特权身份运行的应用，详见[第一阶段的权限边界](setting-device-phase1.md#总线接口与权限)。
