# 内置应用一览

| 应用 | 说明 | 默认构建 | 备注 |
|---|---|---|---|
| **menu** | 桌面启动器 | ✅ | 扫描 `info.json` 生成应用列表;唯一常驻前台的应用 |
| **setting** | 系统设置 | ✅ | 显示/声音/网络等配置项 |
| **keyboard** | 屏幕键盘 | ✅ | HID 方式向主机发送按键;含按键主题/配色配置 |
| **helloworld** | 音频播放 + 实时频谱 | ✅ | 播放 PCM、2048 点 FFT，不采集麦克风 |
| **flappybird** | Flappy Bird 复刻 | ✅ | 触屏/按键小游戏 |
| **sushi** | Magic Sushi | ✅ | 移植自 [Magic-Sushi](https://github.com/OneLab/Magic-Sushi) LVGL 示例,屏幕方向宏 `_536x240` |
| **nes** | NES 模拟器 | ✅ | [InfoNES](https://github.com/0opec100ask/InfoNES_LVgl) 内核 + 100ASK LVGL 前端(`LV_USE_100ASK_NES`),`nes_lib/mapper/` 为各卡带 Mapper 实现 |
| **benchmark** | LVGL 性能测试 | ❌ | 调用 `lv_demo_widgets()`,需 LVGL demos(`PGS_DEMOS_NEEDED`) |
| **template** | 新应用模板 | ❌ | 复制它开始新应用,见 [new-app.md](new-app.md) |

## 应用间差异

构建系统按 `apps/<app>/src/lv_conf_self.h` 自动分组(当前所有应用配置已统一,
只产生一个共享 core 库 `libpgs_core_menu.so`)。各应用间的差异全部体现在自身
代码与私有宏上:

- **nes**:`pgs_app_def(LV_USE_100ASK_NES=1 LV_100ASK_NES_PLATFORM_POSIX=1
  LV_COLOR_DEPTH=32)`,私有目录 `nes_lib/`(模拟器内核)与 `assets/`(卡带/字体);
- **sushi**:`pgs_app_def(_536x240)` 适配屏幕方向,私有目录 `src/Magic-Sushi/`;
- **keyboard**:`pgs_app_inc(src/widgets)` 私有控件目录;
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
`/usr/share/pgs/apps/<id>/resources`)。`base/` 是桌面集成元数据(D-Bus 服务、
图标、info.json),安装位置见 [build.md](build.md)。
