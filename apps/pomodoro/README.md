# 番茄钟 · ESCREEN 1.91

独立应用 `pomodoro`，不加入默认固件。保持应用打开才能计时。退出会结束当前计时，保留时长、长休间隔、铃声、响铃开关和当天已完成的专注轮数。

**长休按完成的专注轮数计算，不按短休次数计算。** 默认每 4 轮长休一次，即短休、短休、短休、长休。按 ↑ 打开设置，选「长休间隔」，左右可调为每 1–8 轮，按回车保存。1 表示每轮都长休。修改不会清零今日记录，下一次专注结束时按新间隔计算。旧版配置未设置间隔时沿用 4 轮。

专注用珊瑚红、短休用薄荷绿、长休用蓝色。手动切换和计时结束自动切换都会更新番茄图标、表盘、轮次指示、按钮、设置和铃声试听页。亮点表示本组已完成的轮次，暗点表示剩余轮次。桌面和启动页共用[带框图标](base/icon.png)，应用内的 [红](resources/focus.png)、[绿](resources/short.png)、[蓝](resources/long.png) 三色标志则不带框。

## 图标维护

[生成脚本](assets/render-logos.sh)只读取 [icon.png](../icon.png)，保留原框、留白和透明边缘。在 96×96 画布中央叠加来自[矢量稿](assets/icon.svg)的[独立透明前景](assets/foreground.png)。修改矢量稿后从工程根目录执行：

```sh
apps/pomodoro/assets/render-logos.sh
python3 -B apps/pomodoro/tests/test_icon.py
```

生成需要 FFmpeg（含 librsvg）和 ffprobe，测试另需 Pillow。测试只读对照原始图像，在临时目录验证小写文件名、重复渲染、母版缺失和损坏。母版不随应用安装。[目标](docs/GOAL.md) · [计划](docs/TODO.md) · [验收记录](docs/DONE.md)。

## 怎么试

| 每次做一个动作 | 应看到或听到 |
| --- | --- |
| 点「开始专注」或按回车 | 从 25:00 开始倒数，按钮变为「暂停专注」 |
| 再按回车 | 显示「已暂停」，等几秒数字也不变 |
| 再按回车 | 从剩余时间继续，不从头开始 |
| 按 ↓ | 重置当前计时，不增加轮数 |
| 按 ↑ | 打开设置。上下选项目，左右调节，点「完成」或按 Esc 保存返回。三段均可设为 1–90 分钟；已开始的计时不受影响 |
| 点「响铃」一行的铃声名 | 打开试听页，勾号表示正在使用的铃声。试听不改变当前选择或静音状态 |
| 让一轮专注自然到点（可先调至 1 分钟） | 显示 00:00 和「专注完成」，今日轮数只加一。上方自动选中短休或长休，与开始按钮一致。开启响铃时播放选定的铃声，等待确认 |
| 点「开始短休」 | 倒数 5 分钟，结束后选中专注，按钮显示「开始专注」，休息不计轮数 |
| 把长休间隔调成每 2 轮 | 当天第 2、4、6…轮专注完成后自动选中「长休」，按回车才开始倒数 15 分钟。按本地日期重计 |

右上角铃铛可静音。待机或完成时按左右键可以改选模式。Esc 打开返回面板，BACK 继续，MENU 退出。

## 试听和替换铃声

- 从首页按 ↑ 进入设置，选到「响铃」一行，按回车或点铃声名。左右键在设置里开关响铃；开关与选曲独立。
- 试听页每页 5 款。上下键或点列表试听，左右翻页，空格播放或停止。点「全部连播」或按 A 从头播放一遍，每款至少占 3 秒。波形取自实际音频。
- 按回车或点「设为铃声」保存当前文件名。按 Esc 或点左上角返回只取消试听。试听期间继续计时，到点会停止试听，按已保存的铃声和响铃开关提醒。
- 开发时可替换 [resources/ringtones](resources/ringtones/) 中的 WAV。应用包在设备上只读；自定义文件放在应用私有数据的 `ringtones/`（设备默认 `/userdata/pgs/apps/pomodoro/ringtones/`）。同名有效文件覆盖内置音效，新文件名增加选项。重新打开应用时扫描，不用改代码。移走同名自定义文件即可恢复内置版本。
- 文件用 UTF-8 命名。界面省略扩展名和可选的两位数字排序前缀，例如 `03-清脆气泡.wav` 显示「清脆气泡」。支持 16 位 PCM WAV、单声道或双声道、8–48 kHz、最长 12 秒，建议使用 48 kHz。最多收录 32 款。跳过损坏文件、静音文件和符号链接；原选择不存在时使用列表第一项，列表为空时保留内置双声提示。

## 开发复测

在工程根目录选一个空闲槽位，使用独立数据。以下示例只运行 [PC 模拟器](../../docs/development/agents.md#3-隔离预览)：

```bash
out="$(mktemp -d)"
cc -std=c99 -Wall -Wextra -Werror -Iapps/pomodoro/src \
  apps/pomodoro/tests/test_timer.c apps/pomodoro/src/pomodoro.c -o "$out/test_timer"
"$out/test_timer"
cc -std=gnu99 -Wall -Wextra -Werror -DPC_SIM=1 -Iapps/pomodoro/src -Iutils -Imodules/cjson \
  apps/pomodoro/tests/test_tones.c apps/pomodoro/src/{pomodoro,tones,preferences}.c \
  utils/pgs_paths.c modules/cjson/cJSON.c $(pkg-config --cflags --libs dbus-1) -lm -o "$out/test_tones"
PGS_SHARE_DIR="$PWD" "$out/test_tones"
make sim PGS_APPS=pomodoro SIM_BUILD_DIR="$out/build"
tools/agent-sim pomodoro --slot 37 --build-dir "$out/build" --web
```

标准 noVNC 只传画面和操作，不传声音。试听和到点提醒共用 ALSA 默认播放端或 `PGS_SND_CARD` 指定的输出；不调整系统音量。隔离模拟器默认使用空音频输出。模拟音频不代表实机扬声器已经通过验收。
