# 实板设置后端 · 第七阶段：声音、音频路由与麦克风

[八阶段总计划](../README.md) · [上一阶段：蓝牙](../phase6/README.md) · [首批偏好](../phase1/preferences.md#字段和界面转换) · [下一阶段：语言、时间与电源](../phase8/README.md)

**状态：开发设计。** 实板目前能保存音量、静音、按键音和提示音偏好，部分应用可以自行播放；这两件事不能证明存在全局音量与音频路由。麦克风页面及 3A 交互主要由模拟器提供。本阶段分为 A：真实播放与路由，B：输入设备与静音，C：采集处理。三项分别验收，不让算法适配阻塞基础播放。

**首个可交付场景**：用固定测试信号通过 1.91 的可用播放端输出。调节音量后实际输出随之改变，打开静音后调节音量仍保持静音。退出设置、启动另一个应用、正常重启后，第一段声音就遵守上次设置。未接通真实输出时显示“已保存，等待设备”，不能显示“已切换”。

## 本阶段目录

| 阅读入口 | 主要内容 |
| --- | --- |
| [播放链路与蓝牙路由](routing.md) | [控制和数据分开](routing.md#控制和数据分开) · [蓝牙与音频的交接](routing.md#蓝牙与音频的交接) |
| [配置、执行与失败处理](preferences.md) | [哪个文件负责哪个值](preferences.md#哪个文件负责哪个值) · [两个版本号如何核对](preferences.md#两个版本号如何核对) · [应用事务](preferences.md#应用事务) |
| [输入控制与 3A](microphone.md) | 输入静音、增益、回声消除、降噪与自动增益 |
| [测试与回退](verification.md) | A1–A6 场景、音频信号验证与恢复 |

## 设备和软件基础

| 核对项 | 当前证据 | 不应推断 |
| --- | --- | --- |
| 1.91 | 设备树声明 ES8311 和 ACODEC 路径。[硬件规则](../../../apps/setting/resources/config.json)排除 ES8311 回环、Loopback 和本机不可用的 ACODEC 输入。 | 不能因为出现 capture PCM 就解除排除，也不能把回环当作用户麦克风。没有其他输入时应显示暂无可用麦克风。 |
| 2.29 | 同级 SDK 的 `rk3506-pgs-escreen-229.dtsi` 描述 ACODEC 麦克风、无本地扬声器的设计。 | 需要独立验板，不能复用 1.91 的声卡序号、增益范围或播放能力。 |
| ALSA | 本地镜像含 libasound、amixer、alsactl、aplay、arecord；`S11alsa-utils` 执行初始化。`/etc/asound.conf` 的默认播放和采集通过 softvol，底层写死 `hw:0,0`。 | 有音量控件不代表目标程序走过该控件；softvol 的最小衰减不能单独证明静音。 |
| 蓝牙 | SDK 含 BlueZ、BlueALSA 4.1.1、SBC、ALSA 的 PCM 和控制插件；启动目录有 bluetoothd，不能只凭二进制存在认定 BlueALSA 已就绪。 | 已连接、能播放、能录音是三个状态。仅有 A2DP 播放能力不等于有通话输入。 |
| 处理算法 | 本地 staging 有 `rkaudio_preprocess.h`，目标树含 `librkaudio.so`、`librkaudio_common.so`、`librkaudio_vqe.so`。 | 有 AEC、ANR、AGC 枚举不保证对应通道、授权、格式和实时预算满足要求。 |

首先记录运行镜像的声卡 ID、驱动名称、PCM 方向、可用格式与通道、混音器范围、是否有独立开关、设备占用和路由。只读盘点不打开麦克风，不留存环境录音。排除规则由服务读取固件 `/etc/pgs/hardware.json` 后发布，[模拟器](../../../sim/README.md)才使用包内副本。遵守[内核改动限制](../../dev-handoff.md#内核改动硬性限制)。

### 只读确认音频路径

本地构建可复核软音量的播放、采集路径和 MUTE 规则。实机仍要确认正在运行的应用实际打开哪个 PCM、控件是硬件还是插件创建、哪个进程最后写入。不要用改变开发机 Mixer 的方式测试。

```sh
# EScreen 仓库根目录；只看文件和控制定义，不打开音频设备
set -eu
root=../sdk/output/buildroot/target
for app in bluealsa amixer aplay arecord; do
    test -x "$root/usr/bin/$app"
    printf '%s: installed\n' "$app"
done
for f in libasound.so.2 alsa-lib/libasound_module_pcm_bluealsa.so alsa-lib/libasound_module_ctl_bluealsa.so librkaudio.so librkaudio_common.so librkaudio_vqe.so; do
    test -e "$root/usr/lib/$f"
    printf '%s: present\n' "$f"
done
grep -E 'hw:|softvol|Master (Playback|Capture) Volume' "$root/etc/asound.conf"
grep '^MUTE' "$root/etc/input-event-daemon.conf" || :
```
