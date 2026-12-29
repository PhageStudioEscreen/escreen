# 内置应用一览

| 应用 | 说明 | 默认构建 | 备注 |
|---|---|---|---|
| **menu** | 桌面启动器 | ✅ | 扫描清单并检查运行库；[交接前台](architecture.md#d-bus-协调协议)时释放显示，不保证常驻 |
| **setting** | [系统设置](settings.md) | ✅ | UART-HID 诊断、应用更新与回滚、电池偏好、分区和系统管理；部分硬件设置仍为模拟 |
| **keyboard** | 键盘主题 | ✅ | [只读监听键盘报告](../apps/keyboard/src/keyboard_hidraw.c)，展示按键、状态和主题；主动查询由设置服务负责 |
| **helloworld** | 音频播放 + 实时频谱 | ✅ | 播放 PCM、2048 点 FFT，不采集麦克风 |
| **flappybird** | Flappy Bird 复刻 | ✅ | 触屏/按键小游戏 |
| **sushi** | Magic Sushi | ✅ | 移植自 [Magic-Sushi](https://github.com/OneLab/Magic-Sushi) LVGL 示例,屏幕方向宏 `_536x240` |
| **nes** | NES 模拟器 | ✅ | [InfoNES](https://github.com/0opec100ask/InfoNES_LVgl) 内核 + 100ASK LVGL 前端(`LV_USE_100ASK_NES`),`nes_lib/mapper/` 为各卡带 Mapper 实现 |
| **benchmark** | LVGL 性能测试 | ❌ | 调用 `lv_demo_widgets()`,需 LVGL demos(`PGS_DEMOS_NEEDED`) |
| **pomodoro** | [番茄钟](../apps/pomodoro/README.md) | ❌ | 专注和休息、可选铃声、每日轮次；单独选择构建 |
| **template** | 新应用模板 | ❌ | 复制它开始新应用,见 [new-app.md](new-app.md) |

## 应用间差异

[运行库规则](../cmake/pgs-runtime.cmake)按精确版本、LVGL 配置和 demos 开关分组。默认七个应用共用 core 0.1.1；应用版本以各自清单为准，benchmark 因启用 demos 单独分组。其余应用按 ID 显式构建，不随默认固件发布。

- **nes**:`pgs_app_def(LV_USE_100ASK_NES=1 LV_100ASK_NES_PLATFORM_POSIX=1
  LV_COLOR_DEPTH=32)`,私有目录 `nes_lib/`(模拟器内核)与 `assets/`（编译进程序的图标等），卡带在 `resources/roms/`;
- **sushi**:`pgs_app_def(_536x240)` 适配屏幕方向,私有目录 `src/Magic-Sushi/`;
- **keyboard**:`pgs_app_inc(src/widgets)` 私有控件目录;
- **setting**：横屏首页为两行五列。键盘诊断从「键盘 → 详细信息」进入，与独立的键盘主题应用不同。
  「应用」用于[安装、更新和回滚](packages.md#回滚刚更新的应用)；「更多设置 → 系统管理 → 升级模式」则让实板重启至 USB Loader。
  查看[设置使用指南](settings.md)了解操作和数据影响，[模拟器指南](../sim/README.md)了解 WLAN、蓝牙、USB、显示和音频等交互，
  [架构指南](setting-architecture.md)说明页面、后端与硬件配置如何对应。
- **helloworld**:对 FFmpeg 解码、重采样后实际写入 ALSA 的 48 kHz 双声道 PCM
  做 2048 点 FFT，合并左右声道功率，显示 60 个频带和 RMS 电平（dBFS）。
  单曲循环和播放列表使用同一条分析路径，不打开麦克风，也不保存音频。
  左右方向键循环切换经典柱状、镜像脉冲、实时波形、复古点阵和瀑布频谱，Enter 换色、Esc 返回。
  实时波形将播放 PCM 左右声道混合为一条曲线，每 100 帧保留正负峰谷。横轴为 −1000 至 0 ms，
  最新数据从右端进入，历史波形按播放速率向左滚动，不使用 FFT 频带绘图。
  选择 MENU 退出时，音乐随画面一起淡出 300 ms，待播放缓冲区排空后返回桌面。
  打开返回列表或选择 BACK 不影响播放，也不改变系统音量。

## 资源约定

**应用的附加运行时文件只从 `resources/` 递归安装。** `assets/` 是可选的制作目录，不会复制到设备。显式编译的 C 数组可以留在这里；运行时要打开的音频、主题和图片请放入 `resources/`。例如 `resources/assets/bird.png` 可以安装，`assets/bird.png` 不可以。详情见 [APP-06 与安装对照表](../apps/AGENTS.md)。

`base/` 中的图标和清单与可执行文件位于包根，D-Bus 服务描述由构建系统生成。应用的配置、日志和存档统一写到独立的 `/userdata/pgs/apps/<id>/`，不写入资源目录。见[安装与迁移](build.md#单应用升级与旧数据迁移)。
