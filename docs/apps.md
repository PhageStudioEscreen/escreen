# 内置应用一览

| 应用 | 说明 | 默认构建 | 备注 |
|---|---|---|---|
| **menu** | 桌面启动器 | ✅ | 扫描 `info.json` 生成应用列表;唯一常驻前台的应用 |
| **setting** | 系统设置 | ✅ | 显示/声音/网络等配置项 |
| **keyboard** | 屏幕键盘 | ✅ | HID 方式向主机发送按键;含按键主题/配色配置 |
| **helloworld** | 示例 + 音频播放 | ✅ | `audio_player.c` 演示 ALSA 播放(alsa-lib) |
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
- **helloworld**:`src/audio_player.c` 是 ALSA 播放示例。

## 资源约定

每个应用的 `assets/` 存放 LVGL 图片转换工具生成的 `*.c`(构建时显式或按通配
收编);`resources/` 存放运行时原样读取的文件(随应用安装到
`/usr/share/pgs/apps/<id>/resources`)。`base/` 是桌面集成元数据(D-Bus 服务、
图标、info.json),安装位置见 [build.md](build.md)。