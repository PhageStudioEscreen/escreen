# 浏览器查看模拟器(路线 A:Xvfb + x11vnc + noVNC)

主机没有图形界面时,把 PC 模拟器(`make sim` 产物)的 SDL 窗口画进虚拟 X
显示,经 VNC 转发到网页,局域网任意设备用浏览器即可查看和键盘操作。

## 链路

```
pgs_menu (SDL2, DISPLAY=:99)
   └─> Xvfb(虚拟 X 服务器,:99)
         └─> x11vnc(VNC 服务,:5900,可选密码)
               └─> websockify/noVNC(HTTP+WS,:6080)
                     └─> 浏览器 http://<host>:6080/vnc.html
```

按键/鼠标:浏览器 → websockify → VNC → x11vnc → Xvfb(:99)→ SDL → LVGL,
全链路现成,无需本工程任何代码改动。

## 使用

```sh
# 1. 一次性安装依赖(需要 root,交互输密码)
sudo ./install-sim-deps.sh

# 2. 启动(escreen/ 目录下,或 make sim-web)
./sim-web.sh            # = make sim-web:构建(如需)+ 启动全部组件,
                        # 然后前台实时打印日志,Ctrl+C 全部停止
./sim-web.sh detach     # 同上但启动后立即返回(后台运行)

# 3. 浏览器打开打印出的地址
#    http://192.168.110.13:6080/vnc.html  → 点 Connect

# 其他
./sim-web.sh status     # 各组件运行状态
./sim-web.sh stop       # 停止全部
./sim-web.sh restart    # 重启(后台,不打印日志)
```

## 环境变量覆盖

| 变量 | 默认 | 说明 |
|---|---|---|
| `PGS_SIM_DISPLAY` | `:99` | Xvfb 显示号 |
| `PGS_SIM_VNC_PORT` | `5900` | VNC 端口 |
| `PGS_SIM_WEB_PORT` | `6080` | 网页端口 |
| `PGS_SIM_VNC_PASSWORD` | 空(无密码) | VNC 连接密码 |
| `PGS_SHARE_DIR` | Buildroot target 的 `usr/share/pgs` | 资源根 |
| `PGS_FONT_PATH` | `$PGS_SHARE_DIR/menu/resources/OPPOSans-M.ttf` | 字体 |
| `NO_VNC` | `0` | 设 `1` 只开 VNC(用本地 VNC 客户端看) |

## 安全提示

默认 VNC 无密码、web 端口无认证——**仅限可信局域网**。公网/不可信网络务必:

- `PGS_SIM_VNC_PASSWORD=你的密码 ./sim-web.sh`
- 或在防火墙限制 5900/6080 的来源地址

## 故障排查

- 日志在 `escreen/.sim-run/logs/`(xvfb.log / x11vnc.log / web.log / pgs_menu.log)。
- `x11vnc did not come up` → 看 x11vnc.log,常见是 :99 已有残留 Xvfb。
- 浏览器黑屏/连不上 → `make sim-status` 看 web 是否在跑;`ss -ltn | grep 6080`。
- 端口被占 → `PGS_SIM_WEB_PORT=6081 ./sim-web.sh`。