# SDK 组件与配置归属

[八阶段计划](README.md) · [下一节：后续接口与联调约定](contracts.md)

## 3. 现有能力与需要补齐的组件

**第三阶段验证基线**：EScreen `0dc6853` 后的工作树、同级 Buildroot `ecbf9bf2`、device-rockchip `3ff52d7` 和 1.91 eMMC 构建输出。当时的 SDK 含本地改动，仅凭提交号不能复现完整镜像。新版本需重新核对生成的安装树和最终镜像。以下是源码、安装树与镜像事实，**不是实板测试记录**。2.29 的差异来自设备树，实际节点需在对应机型上确认。

| 模块 | 可复用 | 接入时要处理的问题 |
| --- | --- | --- |
| 运行环境 | BusyBox init、系统 D-Bus、GLib/GIO、cJSON、eudev | 在 `S30dbus` 后启动服务，`S32escreen` 不等待无线设备就绪。现有 [CMake 后端选择](../../apps/setting/CMakeLists.txt)是编译期选择，不是运行时切换。 |
| 显示 | 1.91 AMOLED 只允许 DCS 调亮度；2.29 LCD 只允许外置 PWM 调光 | [按机型验证背光](phase2/hardware.md#硬件核对)：1.91 使用原版标准背光接口，缓存并非硬件读回；2.29 仍有面板占位时序，PWM 写索引而非占空比。清除键盘直写冲突，跨应用计时，不覆盖用户亮度或争夺 DRM。 |
| 键盘与电池 | [UART-HID 读取](../../apps/setting/src/backend/common/uart_hid.c)与[服务查询器](../../services/settingsd/keyboard/keyboard.c)已接入；应用不再自行发起 HID 写入 | [1.91 预查](phase3/protocol.md#191-实板预查)确认 2 B 查询、22 B 状态报告。电池字段依次是状态（0 未知、1 未充电、2 充电中）和估算电量。服务串行查询并处理主动推送，不把状态流量当输入；见[调度及过期规则](phase3/lifecycle.md#队列与超时)。内置版另查 [power_supply](https://docs.kernel.org/power/power_supply_class.html)，不能仅凭温度通道推算电量。 |
| WLAN | RTL8723DU、[wpa_supplicant 控制接口](https://w1.fi/wpa_supplicant/devel/ctrl_iface_page.html)、libwpa_client、libnl、udhcpc、iproute2 | `S99wpa-supplicant` 在无保存网络时跳过启动，停止时会结束所有 DHCP 客户端。改为可空配置启动、按接口管理租约；WLAN 与 USB 统一处理路由优先级和 DNS。暂不增加网络管理套件。 |
| USB | ConfigFS、FunctionFS、ADB 和 RNDIS | `S45usbconfig` 与 `S50usbdevice.sh` 可能操作同一 Gadget，`S60netdevice` 还会写固定地址。先统一用户态控制入口。该镜像未启用 `CONFIG_USB_CONFIGFS_ECM` 和 `BR2_PACKAGE_UMTPRD`；[分项核验](phase5/README.md#能力判定)后再决定如何补齐，不能凭缺项直接改内核。 |
| 蓝牙 | BlueZ、蓝牙 USB 驱动、HID/HOG 插件 | 通过 [Adapter](https://bluez.readthedocs.io/en/latest/adapter-api/)、[Device](https://bluez.readthedocs.io/en/latest/device-api/) 和 [Agent](https://bluez.readthedocs.io/en/latest/agent-api/) 接口处理发现、连接和配对。不要把已配对当作已连接。 |
| 声音与麦克风 | ALSA、BlueALSA 及其 ALSA 插件、Rockchip 音频处理库 | 确认 BlueALSA 自启动、设备角色与播放路由；采集单独确认可用输入。保留 1.91 麦克风排除规则。接入 3A 前验证采集格式和回声参考信号。 |
| 其他系统功能 | 设备树、procfs、tzdata、ntpd；已有[分区读取](../../apps/setting/src/backend/common/storage.c)、[重启请求](../../apps/setting/src/backend/common/system.c)和[包管理器](../packages.md) | 确认实板 RTC、启动校时和 Loader 行为。应用更新与系统升级分开；现有功能不因替换后端而丢失。 |

## 4. 配置归属与生命周期

第一阶段使用 **JSON + cJSON**。偏好数据量小，服务串行处理写入，不引入数据库。下表是设备上的目标布局；第一阶段只落地[首批字段](phase1/preferences.md#首批配置)，不提前启用网络或其他硬件。

| 设备路径 | 所有者与用途 |
| --- | --- |
| `/etc/pgs/hardware.json` | 固件提供的机型规则，包括显示标定、键盘查询开关、电池类型、麦克风排除表。只有明确指定且机型匹配才用内置电池，否则共享。 |
| `/etc/pgs/defaults.json` | 固件提供的出厂偏好。与用户文件分开，重置时读取并校验，不从正在更新的应用目录取值。 |
| `/userdata/pgs/system/settings.json` | 现有 schema 1 的 10 项显示、声音和电池偏好。旧解析器拒绝未知组，新功能建议分文件存储，见[兼容策略](contracts.md#6-后续阶段共用契约)。 |
| `/userdata/pgs/system/settings.bak` | 上一次通过校验的系统偏好，用于故障恢复，不是应用回滚目录。 |
| `/userdata/pgs/system/initialized` | 一次性导入标记。主备丢失时不得当成首次引导。 |
| `/userdata/pgs/system/networks.json` | 第四阶段拟加入。按稳定网络标识保存自动加入、DHCP 或静态地址配置，不含认证密钥。 |
| `/userdata/pgs/system/private/wpa_supplicant.conf` | 第四阶段由 wpa_supplicant 管理认证资料。只在验证成功后保留，限制文件访问，不在普通查询中返回。 |
| `/userdata/pgs/system/usb.json` | 第五阶段拟存放已确认的功能组合与静态网络配置。试运行记录不当成已确认值。 |
| `/userdata/pgs/system/bluetooth.json` | 第六阶段拟存放适配器偏好和本机名称。配对材料不进入此文件。 |
| `/userdata/lib/bluetooth/` | BlueZ 管理配对资料。当前 SDK 将其存储根设为 `/data`，打包镜像中该路径指向 `/userdata`。不复制密钥。 |
| `/userdata/pgs/system/audio.json` | 第七阶段拟加入。按稳定硬件标识保存首选路由、输入增益和处理偏好，主音量仍在 `settings.json`；不使用声卡序号、扫描行号或临时槽位。 |
| `/userdata/pgs/system/locale.json` | 第八阶段拟存放语言、时区、时制和自动校时意图。内置电池沿用首批两个偏好，不重复保存。 |
| `/userdata/pgs/apps/<id>/` | 延续[应用私有目录约定](../architecture.md#应用元数据)。桌面选择、主题、存档和日志不搬入系统偏好。软件源、缓存和收件箱仍由包管理器管理。 |

**后续字段规划**（不属于第一阶段的写入接口）：

| 分组 | 保存什么 | 不保存什么 |
| --- | --- | --- |
| WLAN 与蓝牙 | 各自的启用状态、网络自动加入偏好、蓝牙本机名称和可发现偏好 | 扫描列表、当前连接状态、配对码 |
| USB | 总开关、ADB、MTP、网络开关、`rndis` 或 `ecm`、本机地址、网关、掩码和 DNS | 线缆连接状态、临时接口编号、联网检测结果 |
| 音频 | 首选输入输出、麦克风静音、各设备独立参数。首选设备掉线时临时回退，不抹掉用户选择 | 当前 ALSA 枚举序号、临时音频流、录音数据 |
| 语言与时间 | 语言代码（如 `zh-cn`）、时区名（如 `Asia/Shanghai`）、自动校时和 24 小时制开关 | 菜单下标、当前时间、上次同步结果 |

**保存时机。** 开关确认后提交；滑杆拖动只预览、松手提交；连续按键建议合并最后约 500 ms 的变化。网络表单点「保存」后才提交。能立即执行的硬件修改先检查能力、应用并核对，再持久化；保存失败要恢复原值或明确提示实际状态。暂不支持、延后执行及空闲策略的例外见[显示事务](phase2/brightness.md#保存与执行)。电量、信号、租约、分区占用和错误计数是读数，不是偏好。

**升级与清理。** 应用更新或回滚只切换程序；清除应用数据只清该应用配置。「重置设置」恢复普通系统偏好，不等于忘记网络、取消配对或清空用户分区。后续增加新的重置范围时同步修订确认文案和测试。语言由第八阶段从桌面私有配置迁到系统偏好，桌面以后只读系统语言，避免两处互相覆盖。

## 5. 交付前检查

- **确认镜像内容。** 规划时暂存树和已打包镜像的布局不一致。第一阶段已重建本地根文件系统；已出厂设备仍需分别核对。联调要分别检查安装树、最终镜像和实板，不能只看编译成功。旧布局先走[应用迁移](../build.md#单应用升级与旧数据迁移)。
- **区分工厂镜像和升级镜像。** 现有整机刷写清单包含 `userdata.img`。建议工厂初始化可写入用户分区，日常固件升级排除该分区，并用升级前后的偏好和存档对照验证。不要用覆盖用户分区的整刷验证配置持久化。
- **限制数据访问。** 当前开发镜像的 USB 文件共享范围过宽。产品配置只导出专用交换目录；用户凭据不进入共享目录、普通 JSON、日志、命令行或广播信号。目录权限不能隔离同一特权身份运行的应用，详见[第一阶段的权限边界](phase1/dbus.md#总线接口与权限)。
