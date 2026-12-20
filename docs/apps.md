# 内置应用一览

| 应用 | 说明 | 默认构建 | 备注 |
|---|---|---|---|
| **menu** | 桌面启动器 | ✅ | 扫描 `info.json` 生成应用列表;唯一常驻前台的应用 |
| **setting** | 系统设置 UI 预览 | ✅ | 5×2 图标、WLAN 连接、蓝牙中心设备配对、开关和数值编辑；尚未接入设备后端 |
| **keyboard** | 屏幕键盘 | ✅ | HID 方式向主机发送按键;含按键主题/配色配置 |
| **helloworld** | 音频播放 + 实时频谱 | ✅ | 播放 PCM、2048 点 FFT，不采集麦克风 |
| **flappybird** | Flappy Bird 复刻 | ✅ | 触屏/按键小游戏 |
| **sushi** | Magic Sushi | ✅ | 移植自 [Magic-Sushi](https://github.com/OneLab/Magic-Sushi) LVGL 示例,屏幕方向宏 `_536x240` |
| **nes** | NES 模拟器 | ✅ | [InfoNES](https://github.com/0opec100ask/InfoNES_LVgl) 内核 + 100ASK LVGL 前端(`LV_USE_100ASK_NES`),`nes_lib/mapper/` 为各卡带 Mapper 实现 |
| **benchmark** | LVGL 性能测试 | ❌ | 调用 `lv_demo_widgets()`,需 LVGL demos(`PGS_DEMOS_NEEDED`) |
| **template** | 新应用模板 | ❌ | 复制它开始新应用,见 [new-app.md](new-app.md) |

## 应用间差异

构建系统按 `apps/<app>/src/lv_conf_self.h` 自动分组(当前所有应用配置已统一,
默认七个应用共用一个 1.0.0 版本的 core，benchmark 因启用 demos 单独分组)。各应用间的差异全部体现在自身
代码与私有宏上:

- **nes**:`pgs_app_def(LV_USE_100ASK_NES=1 LV_100ASK_NES_PLATFORM_POSIX=1
  LV_COLOR_DEPTH=32)`,私有目录 `nes_lib/`(模拟器内核)与 `assets/`(卡带/字体);
- **sushi**:`pgs_app_def(_536x240)` 适配屏幕方向,私有目录 `src/Magic-Sushi/`;
- **keyboard**:`pgs_app_inc(src/widgets)` 私有控件目录;
- **setting**：菜单与选项按目录独立维护，见[设置应用架构与修改指南](setting-architecture.md)。
  191 横屏使用 [Figma 导出的图标](https://www.figma.com/design/rsOQ9SOvLCLuFn0xStbX6v/Escreen?node-id=4073-568)，资源在
  `apps/setting/resources/icons/`。方向键选择，Enter 进入、切换或确认；编辑中 Esc 撤销，其他页面 Esc 逐级返回，首页 Esc 打开 BACK / MENU。
  WLAN 左键选开关、右键返回列表，上下选网络，Enter 查看详情，按 R 或选右上角「刷新」启动模拟扫描。
  列表显示各网络的频段。已连接网络的详情中，按 ↑ → Enter 进入「IP 设置」，可选 DHCP 或编辑静态 IPv4 配置。如有未保存的修改，返回前会询问是否放弃。
  新加密网络需用实体键盘输入 8 至 63 位测试密码，已保存及开放网络免输入。断开和连接分阶段显示进度，取得 IP 前按 Esc 取消，之后只跳过互联网测试。测试不通过仍保持 WLAN 连接。
  蓝牙开关右侧的齿轮进入本机设置，可改名或切换可被发现；键盘、鼠标、耳机优先，其他低频类型从列表末尾的“不常见设备”进入独立列表。按 R 扫描，Enter 进入详情并操作。
  蓝牙设备详情和配对页使用 [Figma 设备图标](https://www.figma.com/design/rsOQ9SOvLCLuFn0xStbX6v/Escreen?node-id=4082-568)，未知类型回退蓝牙标志。
  USB 左侧总开关关闭后保留子项和网络配置，当前不控制硬件时钟。右侧可独立切换「USB 调试」「文件传输 (MTP)」和「USB共享网络」。开启共享后才可进入「网络配置」，关闭时该行置灰并保留原值。可选 Windows（RNDIS）或 macOS / Linux（ECM），静态配置屏幕 IP、网关、掩码和 DNS。保存时显示分步进度，联网测试结果单独显示，亦可手动复测。USB 与 WLAN 的联网结果在右上角显示，USB 列表同时显示线缆状态。PC 模拟器通过宿主机当前网络执行 ping，不代表实板联网。
  显示页上下选行、左右直接调整，Esc 返回。屏幕亮度变化时，变暗亮度按比例联动，最大为屏幕亮度的 60%。息屏和变暗都从最后一次操作开始计时，可分别设为「永不」。
  声音页图标下方是静音开关。左右调整媒体音量，按键音和系统提示音独立开关。「输出设备」仅列系统声卡和已连接的蓝牙耳机、耳麦、音箱。选中后直接切换，不改变蓝牙连接。
  麦克风页按[配置](../apps/setting/resources/config.json)过滤回环和 191 不可用的 ACODEC 输入。点设备切换输入，点齿轮调整该设备。蓝牙和外接麦克风仅调增益；内置麦克风另支持回声消除、噪声抑制和自动增益。设置只在进程内模拟，不实际录音。
  应用主页提供已安装、未安装、下载缓存三个入口和本地安装、软件源两个按钮。支持选择发布者和精确版本，安装非官方应用和降级需确认。见[软件源与升级](packages.md)。卸载仍为预览；清除数据只删除用户配置。
  亮度、音量等初值可从私有配置读取，界面调整仍只在进程内模拟。USB 调试、无线网络、音量、亮度和重启等选项都不会操作系统。
- **helloworld**:对 FFmpeg 解码、重采样后实际写入 ALSA 的 48 kHz 双声道 PCM
  做 2048 点 FFT，合并左右声道功率，显示 60 个频带和 RMS 电平（dBFS）。
  单曲循环和播放列表使用同一条分析路径，不打开麦克风，也不保存音频。
  左右方向键循环切换经典柱状、镜像脉冲、实时波形、复古点阵和瀑布频谱，Enter 换色、Esc 返回。
  实时波形将播放 PCM 左右声道混合为一条曲线，每 100 帧保留正负峰谷。横轴为 −1000 至 0 ms，
  最新数据从右端进入，历史波形按播放速率向左滚动，不使用 FFT 频带绘图。
  选择 MENU 退出时，音乐随画面一起淡出 300 ms，待播放缓冲区排空后返回桌面。
  打开返回列表或选择 BACK 不影响播放，也不改变系统音量。

## 资源约定

每个应用的 `assets/` 存放 LVGL 图片转换工具生成的 `*.c`(构建时显式或按通配
收编);`resources/` 存放运行时原样读取的文件(随应用安装到
`/usr/lib/pgs/apps/<id>/resources`)。`base/` 中的图标和清单与可执行文件位于包根，D-Bus 服务描述由构建系统生成。应用的配置、日志和存档统一写到独立的 `/userdata/pgs/apps/<id>/`，不写入资源目录。见[安装与迁移](build.md#单应用升级与旧数据迁移)。
