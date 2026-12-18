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
USB 图标下方是总开关，按 ←、Enter 切换，→ 回到原列表项。关闭后保留各子项和网络配置，暂不控制时钟。进入「网络配置」，选择 Windows（RNDIS）或 macOS / Linux（ECM），填写静态 IPv4 地址、网关、掩码和 DNS。Enter 只确认单项；有未保存的修改时，Esc 返回会询问是否放弃。
选「保存」才提交。网络已开启且模式有变化时，先演示停止 USB、重新枚举、连接，再配置 IP 和测试联网。测试结果显示在右上角，不影响保存。仅复测时选「测试」或按 R，需要先保存更改并开启「使用电脑网络」。
USB 和 WLAN 右上角分别显示「已连接」或「未连接到互联网」。模拟器通过宿主机当前网络异步执行 ping，不验证实板链路，也不修改宿主机网络。
首页按 Esc 后选 BACK 继续，选 MENU 退出独立
模拟进程（不会拉起桌面）。PC 模拟器不执行实板的 D-Bus 前后台交接。

## 环境变量覆盖

| 变量 | 默认 | 说明 |
|---|---|---|
| `PGS_APPS` | `menu` | 启动构建列表中的第一个应用，如 `setting` |
| `PGS_SIM_DISPLAY` | `:99` | Xvfb 显示号 |
| `PGS_SIM_VNC_PORT` | `5900` | VNC 端口 |
| `PGS_SIM_WEB_PORT` | `6080` | 网页端口 |
| `PGS_SIM_VNC_PASSWORD` | 空(无密码) | VNC 连接密码 |
| `PGS_SHARE_DIR` | 设置用源码根目录，其他用 Buildroot target 的 `usr/share/pgs` | 可指定已安装的资源根 |
| `PGS_FONT_PATH` | 设置默认用 `apps/menu/resources/OPPOSans-M.ttf`，指定资源根后用其下的 `menu/resources/OPPOSans-M.ttf` | 字体 |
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
