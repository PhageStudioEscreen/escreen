# 浏览器查看模拟器(路线 A:Xvfb + x11vnc + noVNC)

主机没有图形界面时,把 PC 模拟器(`make sim` 产物)的 SDL 窗口画进虚拟 X
显示,经 VNC 转发到网页,局域网任意设备用浏览器即可查看和键盘操作。

## 链路

```
pgs_menu 或 pgs_setting (SDL2, DISPLAY=:99)
   └─> Xvfb(虚拟 X 服务器,:99)
         └─> x11vnc(VNC 服务,:5900,可选密码)
               └─> websockify/noVNC(HTTP+WS,:6080)
                     └─> 浏览器 http://<host>:6080/vnc.html
```

按键/鼠标:浏览器 → websockify → VNC → x11vnc → Xvfb(:99)→ SDL → LVGL,
全链路现成,无需本工程任何代码改动。

## 使用

```sh
# 在 escreen/ 目录下执行。首次安装网页依赖需要 root:
sudo bash sim/install-sim-deps.sh

# 构建并启动一个应用。修改代码后重跑同一条命令即可刷新应用。
make sim-web-detach PGS_APPS=setting  # 直接打开设置，不依赖板子或菜单进程
make sim-web-detach                   # 切回默认菜单
make sim-web PGS_APPS=setting         # 前台运行，Ctrl+C 全部停止

make sim-status                       # 查看进程和浏览器地址
make sim-stop                         # 停止全部
```

打开打印的 noVNC 链接，使用方向键、Enter 和 Esc 操作。设置页面按 536×240
显示，浏览器等比缩放；默认从源码读取设置图标和菜单字体，无需更新 Buildroot。
WLAN 中按 R 启动模拟扫描。选 Pixel Hotspot → 连接，用实体键盘输入 8 至 63 位
测试密码后按 Enter，可查看切换网络的各阶段。获得 IP 前按 Esc 取消切换，之后只跳过互联网测试，不会断开新网络。模拟器不验证
真实密码，默认网页连接未加密，**请勿输入真实密码**。已连接网络的「IP 设置」有更改时，按 Esc 返回会先询问是否放弃。
蓝牙页点击齿轮进入本机设置，或从列表按 ←、→、Enter。Esc 返回齿轮，→ 回设备列表。选 K380 蓝牙键盘 → 配对并连接，看到配对码后按 Enter 模拟外设确认。R 刷新；列表末尾可进入“不常见设备”子页面。
USB 图标下方是总开关，按 ←、Enter 切换，→ 回到原列表项。关闭后保留各子项和网络配置，暂不控制时钟。右上角显示 USB 线缆状态。开启「USB共享网络」后才能进入「网络配置」；关闭共享时配置行置灰，方向键跳过，点击无效。配置时选择 Windows（RNDIS）或 macOS / Linux（ECM），填写静态 IPv4 地址、网关、掩码和 DNS。Enter 只确认单项；有未保存的修改时，Esc 返回会询问是否放弃。
选「保存」才提交。模式有变化时，先演示停止 USB、重新枚举、连接，再配置 IP 和测试联网。测试结果显示在右上角，不影响保存。仅复测时选「测试」或按 R，需要先保存更改。
USB 和 WLAN 在右上角显示联网测试结果。USB 主列表中，联网结果与线缆状态并列显示。模拟器通过宿主机当前网络异步执行 ping，不验证实板链路，也不修改宿主机网络。
[键盘页](../docs/setting-architecture.md#键盘uart-hid-枚举信息)用 ←→、横向滑动或下方圆点切换设备信息、接口信息、功能支持和通信统计。默认显示标有「模拟」的样例，不访问宿主机键盘。每秒复查，Enter 或 R 手动刷新，Esc 或点击左侧图标返回。第四页速率为满帧估算，非实际流量。
显示页 ↑↓ 选行、←→ 直接调整，或拖动滑杆、点击时间两侧的箭头。无需 Enter 确认，Esc 直接返回。默认屏幕亮度 65%，变暗亮度 20%（上限 39%），空闲 30 秒后变暗、5 分钟后息屏。变暗须早于息屏，一项设为 3 分钟时，另一项跳过 3 分钟。均支持「永不」。模拟器不预演变暗或实际息屏。
声音页 ↑↓ 选项，音量行 ←→ 调节，按 ↑ 可选图标下的静音开关。Enter 切换静音、按键音或系统提示音。「输出设备」默认只有系统声卡。先在蓝牙页连接 Soundcore Q30 或 Desk Speaker，再回到声音页，点按设备或用 ↑↓ 和 Enter 直接切换输出，不断开已连接的设备。静音、音量和输出只作用于模拟状态。
麦克风在声音右侧。默认模拟 191，[配置](../apps/setting/resources/config.json)会排除 ES8311 回环和该机型不可用的 ACODEC 麦克风。未连接其他输入时显示「暂无可用麦克风」。在蓝牙页连接 Soundcore Q30 或 Studio Mic 后，点设备行切换输入，按 → 或点齿轮调整该设备的增益，不改变当前输入。
启动模拟器前设置 `PGS_ESCREEN_MODEL=229` 可预览支持内置麦克风的机型。内置设备的子页还提供 AEC、ANS、AGC；开启 AGC 后手动增益不可调。修改型号或配置后需要重启设置应用。模拟器不访问真实麦克风。
电池默认是只读的共享版，模拟上报 78% 时显示「约 80%」。在[硬件配置](../apps/setting/resources/config.json)里把 `battery.type` 明确设为 `internal` 并重启，才会出现低电量提醒和省电开关。可用 `battery.models` 限定机型，单独设置 `PGS_ESCREEN_MODEL=229` 不会自动开启内置版。模拟读数和实板功耗无关，两个偏好会写入模拟器私有配置。见[电池说明](../docs/setting-architecture.md#电池共享与内置)。
应用页 ↑↓ 选行或滑动列表，左侧同步显示应用图标、名称和版本。只有可更新的行带「有更新」标记。点行或按 Enter 查看存储分项，←→ 选择更新、回滚、卸载或清除数据。只有本地保留了较旧的上一版时才显示[回滚](../docs/packages.md#回滚刚更新的应用)，无需联网。确认框默认选中取消；下载时可按 Esc 取消，安装和回滚切换目录时不能取消。使用 [PGS_PKG_ROOT 包管理测试根](../docs/packages.md#6-清单契约与测试)后，可按 R 管理官方 GitHub 源、添加 自定义 GitHub 仓库和刷新清单，按 L 扫描测试根下 `userdata/pgs/inbox/` 的本地 ARM 包。没有包管理测试根时，更新和回滚只在内存中演示；卸载仍为模拟。**清除数据会实际删除指定应用在模拟数据目录下的用户配置**，保留模板、存档、导入内容和日志。查看应用列表不会重建配置，重新启动该应用后才会按照出厂模板初始化。磁盘占用按实际文件统计。
首页按 Esc 后选 BACK 继续，选 MENU 退出独立
模拟进程（不会拉起桌面）。PC 模拟器不执行实板的 D-Bus 前后台交接。

本地安装测试请把 `.pgsapp` 和缺失的 `.pgslib` 放入测试根的 `userdata/pgs/inbox/`。在「应用」按 L 进入，按 R 重新扫描。软件源和签名说明见[软件源指南](../docs/packages.md)。

## 环境变量覆盖

| 变量 | 默认 | 说明 |
|---|---|---|
| `PGS_APPS` | `menu` | 启动构建列表中的第一个应用，如 `setting` |
| `PGS_ESCREEN_MODEL` | `191` | 模拟设备树型号：`191`、`229` 或完整型号名，供设置应用的硬件规则匹配 |
| `PGS_SIM_UART_HID_SYSFS` | 内置示例 | 可选的 sysfs 根目录，需包含 `bus/serial/devices`，可提供 HID 子设备的二进制 `report_descriptor` 和串口下的 `uart_hid/` 统计属性。测试目录里的 `uart_hid/escreen_version` 可代替实板版本应答；指定测试目录后不回退示例 |
| `PGS_SIM_BATTERY_LEVEL` | `78` | 启动时模拟 0–100 的整数电量，`unknown` 模拟没有读数 |
| `PGS_SIM_BATTERY_STATUS` | `charging` | 充电状态：`charging`、`idle`、`full`（仅内置版显示充满）或 `unknown` |
| `PGS_SIM_DISPLAY` | `:99` | Xvfb 显示号 |
| `PGS_SIM_VNC_PORT` | `5900` | VNC 端口 |
| `PGS_SIM_WEB_PORT` | `6080` | 网页端口 |
| `PGS_SIM_VNC_PASSWORD` | 空(无密码) | VNC 连接密码 |
| `PGS_SHARE_DIR` | 设置默认读取源码，其他应用优先用 Buildroot target 的 `usr/lib/pgs`，缺少对应包则回退源码 | 手动指定包根后按该目录加载 |
| `PGS_PKG_ROOT` | 存在 SDK 安装树时默认首次复制应用和库到 `.sim-run/pgs-root`，以后复用 | 有效时使用该根下的已安装清单与用户数据，绝不指向 SDK target |
| `PGS_CATALOG_DIR` | 网页设置预览默认优先使用已安装的 ARM 包目录；没有安装树时用源码 | 仅覆盖设置中应用清单的根目录，与 `PGS_SHARE_DIR` 同层级 |
| `PGS_DATA_DIR` | `.sim-run/data` | 私有配置、日志和存档在 `apps/<id>/` 下，与设备分区和安装包隔离 |
| `PGS_FONT_PATH` | 安装树的 `fonts/OPPOSans-M.ttf` 或源码的 `apps/menu/resources/OPPOSans-M.ttf` | 覆盖字体位置 |
| `NO_VNC` | `0` | 设 `1` 只开 VNC(用本地 VNC 客户端看) |

## 安全提示

默认 VNC 无密码、web 端口无认证——**仅限可信局域网**。公网/不可信网络务必:

- `PGS_SIM_VNC_PASSWORD=你的密码 ./sim-web.sh`
- 或在防火墙限制 5900/6080 的来源地址

## 故障排查

- 日志在 `escreen/.sim-run/logs/`(xvfb.log / x11vnc.log / web.log / pgs_setting.log 或 pgs_menu.log)。
- `x11vnc did not come up` → 看 x11vnc.log,常见是 :99 已有残留 Xvfb。
- 浏览器黑屏/连不上 → `make sim-status` 看 web 是否在跑;`ss -ltn | grep 6080`。
- 端口被占 → `PGS_SIM_WEB_PORT=6081 ./sim-web.sh`。
