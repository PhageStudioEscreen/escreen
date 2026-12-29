# PC 模拟器：用浏览器远程预览

在无显示屏的 Linux 主机上用 Xvfb 运行 SDL2 窗口，通过 noVNC 预览。使用 macOS 远程开发时，在 Linux 终端运行下面的命令，在 Mac 浏览器打开输出的链接。

## 链路

```
pgs_menu 或 pgs_setting (SDL2, DISPLAY=:99)
   └─> Xvfb(虚拟 X 服务器,:99)
         └─> x11vnc(VNC 服务,:5900,可选密码)
               └─> websockify/noVNC(HTTP+WS,:6080)
                     └─> 浏览器 http://<host>:6080/vnc.html
```

按键和鼠标操作沿上图反向传回应用。若方向键滚动网页，先点击模拟器画面获得焦点。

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

首页按 Esc 后选 BACK 继续，选 MENU 退出独立模拟进程（不会拉起桌面）。PC 模拟器不执行实板的 D-Bus 前后台交接。

## 先选择测试数据目录

**模拟器不会重启主机，但会实际写文件。** 内置电池偏好、重置设置和清除应用配置会改写当前数据目录。测试安装和回滚也会替换测试根中的应用文件。

- **只看界面**：显式设置新的 `PGS_DATA_DIR`，并保持 `PGS_PKG_ROOT` 未设置。这样不会自动加载之前的包管理测试根。以下示例模拟电量和充电状态均不可用：

  ```sh
  preview_data="$(mktemp -d)"
  env -u PGS_PKG_ROOT PGS_DATA_DIR="$preview_data" \
    PGS_SIM_BATTERY_LEVEL=unknown PGS_SIM_BATTERY_STATUS=unknown \
    make sim-web-detach PGS_APPS=setting
  ```

- **测试安装和回滚**：参照[包管理测试根](../docs/packages.md#6-清单契约与测试)准备隔离的 `PGS_PKG_ROOT`。此时测试数据位于该根的 `userdata/pgs/`，优先于 `PGS_DATA_DIR`。不要指向 SDK target、主机根目录或真实用户分区。
- **未指定目录时**：若已有配套 ARM 安装树，网页启动脚本首次将应用和库复制到 `.sim-run/pgs-root`，以后复用。重启模拟器不会同步覆盖这里的旧包。没有包管理根时默认使用 `.sim-run/data`。

## 设置操作

[设置使用指南](../docs/settings.md)包含键盘、电池、分区与升级模式的截图。更改环境变量后重新执行启动命令才会生效。

### WLAN、蓝牙与 USB

WLAN 中按 R 启动模拟扫描。选 Pixel Hotspot → 连接，用实体键盘输入 8 至 63 位
测试密码后按 Enter，可查看切换网络的各阶段。获得 IP 前按 Esc 取消切换，之后只跳过互联网测试，不会断开新网络。模拟器不验证
真实密码，默认网页连接未加密，**请勿输入真实密码**。已连接网络的「IP 设置」有更改时，按 Esc 返回会先询问是否放弃。

蓝牙页点击齿轮进入本机设置，或从列表按 ←、→、Enter。Esc 返回齿轮，→ 回设备列表。选 K380 蓝牙键盘 → 配对并连接，看到配对码后按 Enter 模拟外设确认。R 刷新；列表末尾可进入“不常见设备”子页面。

USB 图标下方是总开关，按 ←、Enter 切换，→ 回到原列表项。关闭后保留各子项和网络配置，暂不控制时钟。右上角显示 USB 线缆状态。开启「USB共享网络」后才能进入「网络配置」；关闭共享时配置行置灰，方向键跳过，点击无效。配置时选择 Windows（RNDIS）或 macOS / Linux（ECM），填写静态 IPv4 地址、网关、掩码和 DNS。Enter 只确认单项；有未保存的修改时，Esc 返回会询问是否放弃。
选「保存」才提交。模式有变化时，先演示停止 USB、重新枚举、连接，再配置 IP 和测试联网。测试结果显示在右上角，不影响保存。仅复测时选「测试」或按 R，需要先保存更改。
USB 和 WLAN 在右上角显示联网测试结果。USB 主列表中，联网结果与线缆状态并列显示。模拟器通过宿主机当前网络异步执行 ping，不验证实板链路，也不修改宿主机网络。

### 键盘、显示与音频

在[键盘页](../docs/setting-architecture.md#键盘uart-hid-枚举信息)点击「详细信息」或按 Enter 进入，再用 ←→、横向滑动或下方圆点切换设备信息、接口信息、功能支持和通信统计。默认显示标有「模拟」的样例，不访问宿主机键盘。每秒复查，Enter 或 R 手动刷新，Esc 或点击左侧图标返回。第四页速率为满帧估算，非实际流量。

显示页 ↑↓ 选行、←→ 直接调整，或拖动滑杆、点击时间两侧的箭头。无需 Enter 确认，Esc 直接返回。默认屏幕亮度 65%，变暗亮度 20%（上限 39%），空闲 30 秒后变暗、5 分钟后息屏。变暗须早于息屏，一项设为 3 分钟时，另一项跳过 3 分钟。均支持「永不」。模拟器不预演变暗或实际息屏。

声音页 ↑↓ 选项，音量行 ←→ 调节，按 ↑ 可选图标下的静音开关。Enter 切换静音、按键音或系统提示音。「输出设备」默认只有系统声卡。先在蓝牙页连接 Soundcore Q30 或 Desk Speaker，再回到声音页，点按设备或用 ↑↓ 和 Enter 直接切换输出，不断开已连接的设备。静音、音量和输出只作用于模拟状态。

麦克风在声音右侧。默认模拟 191，[配置](../apps/setting/resources/config.json)会排除 ES8311 回环和该机型不可用的 ACODEC 麦克风。未连接其他输入时显示「暂无可用麦克风」。在蓝牙页连接 Soundcore Q30 或 Studio Mic 后，点设备行切换输入，按 → 或点齿轮调整该设备的增益，不改变当前输入。
启动模拟器前设置 `PGS_ESCREEN_MODEL=229` 可预览支持内置麦克风的机型。内置设备的子页还提供 AEC、ANS、AGC；开启 AGC 后手动增益不可调。修改型号或配置后需要重启设置应用。模拟器不访问真实麦克风。

### 电池、存储空间与系统管理

电池默认是只读的共享版，模拟上报 78% 时显示「约 80%」。在[硬件配置](../apps/setting/resources/config.json)里把 `battery.type` 明确设为 `internal` 并重启，才会出现低电量提醒和省电开关。可用 `battery.models` 限定机型，单独设置 `PGS_ESCREEN_MODEL=229` 不会自动开启内置版。模拟读数和实板功耗无关，两个偏好会写入模拟器私有配置。见[电池说明](../docs/setting-architecture.md#电池共享与内置)。

「更多设置 → 存储空间」使用示例容量，不读取主机磁盘。两行分别显示系统和用户分区的已用容量、总容量和使用率。

「更多设置 → 系统管理」的三个操作都要二次确认，默认选中取消，Esc 关闭弹窗。**重置设置会实际恢复模拟器中设置应用的默认偏好**，不影响其他应用和存档。重新启动、升级模式只显示模拟结果，不会重启主机。

### 应用、软件源与回滚

- 进入「应用 → 已安装应用」，↑↓ 选行或滑动列表，按 Enter 或点击查看详情。←→ 选择操作。只有可更新的行带「有更新」标记。确认框默认选中取消。
- 有包管理测试根时，按 R 管理软件源，按 L 扫描本地包。将 `.pgsapp` 和缺失的 `.pgslib` 放入测试根的 `userdata/pgs/inbox/`，进入本地安装后按 R 重新扫描。安装的是测试目录中的 ARM 包，不会将当前 PC 进程替换成 ARM 程序。
- 本机留有可用的较旧版本时才显示[回滚](../docs/packages.md#回滚刚更新的应用)，不需联网。下载可以用 Esc 取消，安装和回滚切换目录时不能取消。没有包管理根时，更新和回滚只在内存中演示；卸载仍为模拟。
- **清除数据会实际删除指定应用在测试数据目录下的用户配置**，保留模板、存档、导入内容和日志。查看列表不会重建配置，再次启动该应用时才按出厂模板初始化。这里的应用占用按实际文件统计，与「存储空间」中的模拟分区容量无关。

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
| `PGS_DATA_DIR` | `.sim-run/data` | 私有配置、日志和存档在 `apps/<id>/` 下；启用包管理测试根时改用其 `userdata/pgs/` |
| `PGS_FONT_PATH` | 安装树的 `fonts/OPPOSans-M.ttf` 或源码的 `apps/menu/resources/OPPOSans-M.ttf` | 覆盖字体位置 |
| `NO_VNC` | `0` | 设 `1` 只开 VNC(用本地 VNC 客户端看) |

## 安全提示

默认 VNC 无密码、web 端口无认证——**仅限可信局域网**。公网/不可信网络务必:

- `PGS_SIM_VNC_PASSWORD=你的密码 make sim-web-detach PGS_APPS=setting`
- 或在防火墙限制 5900/6080 的来源地址

## 故障排查

- 日志在 `escreen/.sim-run/logs/`(xvfb.log / x11vnc.log / web.log / pgs_setting.log 或 pgs_menu.log)。
- `x11vnc did not come up` → 看 x11vnc.log,常见是 :99 已有残留 Xvfb。
- 浏览器黑屏/连不上 → `make sim-status` 看 web 是否在跑;`ss -ltn | grep 6080`。
- 端口被占 → `PGS_SIM_WEB_PORT=6081 make sim-web-detach PGS_APPS=setting`。
