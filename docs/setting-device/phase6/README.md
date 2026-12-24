# 实板设置后端 · 第六阶段：蓝牙中心设备

[八阶段总计划](../README.md) · [上一阶段：USB](../phase5/README.md) · [共用任务契约](../contracts.md#任务与快照) · [下一阶段：音频](../phase7/README.md)

**状态：开发设计，未接入真实 BlueZ 控制。** 现有[蓝牙页面](../../../apps/setting/src/menus/bluetooth/)和[模拟设备](../../../apps/setting/src/backend/mock/bluetooth.c)可以演示配对与路由，但设备端没有注册蓝牙提供方。本文中的任务、策略和数据文件尚未交付。

**首个可交付场景**：屏幕作为中心设备，发现一把真实蓝牙键盘，在键盘端输入屏幕显示的配对码，确认能操作桌面。再连接鼠标，断开其中一个不影响另一个。退出设置、重启服务后仍可从 BlueZ 还原状态；明确忘记后不再自动重连。连接耳机只证明连接层工作，能否播放或采集由第七阶段验证。

## 本阶段目录

| 阅读入口 | 主要内容 |
| --- | --- |
| [设备发现与身份](discovery.md) | [枚举顺序](discovery.md#枚举顺序) · [稳定标识与容量](discovery.md#稳定标识与容量) · [配对成功之后还要接通输入](discovery.md#配对成功之后还要接通输入) |
| [配对与用户确认](pairing.md) | Agent 请求、一次性挑战、取消与过期确认 |
| [控制接口与持久化](control.md) | 本机设置、连接策略与配对记录归属 |
| [开发顺序与验收](verification.md) | BT1–BT6 场景、实机配对与服务回退 |

## 三种容易混淆的角色

| 对象 | 谁管理 | 允许做什么 |
| --- | --- | --- |
| 屏幕自己的蓝牙控制器 | BlueZ 管理协议栈，设置服务适配器协调开关、发现、配对和策略 | 本阶段负责。不能把 `hci0`、`rfkill0` 或某个 MAC 地址写死。 |
| 板载 UART-HID 键盘及它到电脑的蓝牙输出 | [第三阶段键盘服务](../phase3/lifecycle.md#所有权和设备生命周期)和键盘固件 | 读取键盘状态不是切换屏幕蓝牙；关闭屏幕蓝牙不得改键盘的输出目标、配对槽或 Monitor 规则。 |
| 蓝牙耳机、音箱及麦克风的音频流 | BlueZ 提供连接和服务信息；[第七阶段](../phase7/routing.md#蓝牙与音频的交接)负责可用 PCM 与实际路由 | 本阶段不以设备类型、已配对或连接成功伪造播放、采集和媒体音频状态。 |

## 现有基础与接入点

- 2026-12-23 核对本地构建：Buildroot 安装 BlueZ 5.77，包含 `bluetoothd`、`bluetoothctl`、音频、HID 和 HOG 插件。SDK 有 RTL8723DU、蓝牙 USB 驱动和固件。不能据此断言某台板已经加载驱动、存在可用适配器或支持所有 Profile。
- `S31pgs-settingsd` 早于 `S35wifibt-poweron.sh` 和 `S40bluetoothd`。新模块先观察总线 owner 与设备，允许服务晚到或重启。BlueZ 仍由系统启动，设置服务不再拉起第二份。开关优先控制 Adapter；不能直接切断与 WLAN 共用的无线模块供电。
- [现有后端](../../../apps/setting/src/backend/bluetooth_backend.h)是 32 个稳定槽位，状态含设备、连接、配对进度和单一音频输出。新增 `services/settingsd/bluetooth/` 负责上游状态，在[设备适配器](../../../apps/setting/src/backend/device/device.c)中投影给 UI，不将 GDBus 对象或借用字符串穿过线程边界。
- 按[列表控制器](../../../apps/setting/src/menus/bluetooth/list/controller.c)保留已连接、已保存、附近设备及“不常见设备”入口。读回时重建有序视图，不把排序号当目标。按现有[设备分类](../../../apps/setting/src/menus/bluetooth/devices/controller.c)选图标；信息不足时使用通用蓝牙标志。

### 只读确认 SDK 配置

检查生成的 BlueZ 存储宏和最终树的链接是否对应。当前结果为 `/data/lib/bluetooth` 与 `data → userdata`；还要在实机确认挂载早于 bluetoothd。编译插件和可执行文件存在不等于 HCI 已就绪，不能把这里的检查当作 BT1 通过。

```sh
# EScreen 仓库根目录；不启动蓝牙、不开始扫描、不读取配对文件
set -eu
br=../sdk/buildroot/output/rockchip_rk3506_pgs
root=../sdk/output/buildroot/target
test -x "$root/usr/libexec/bluetooth/bluetoothd"
test -x "$root/usr/bin/bluetoothctl"
for plugin in HID HOG AUDIO; do
    key="BR2_PACKAGE_BLUEZ5_UTILS_PLUGINS_$plugin"
    grep -Fx "$key=y" "$br/.config" || { printf 'missing: %s\n' "$key" >&2; exit 1; }
done
version=$(awk '$1 == "BLUEZ5_UTILS_VERSION" {print $3; exit}' ../sdk/buildroot/package/bluez5_utils/bluez5_utils.mk)
test -n "$version"
grep '^#define STORAGEDIR ' "$br/build/bluez5_utils-$version/config.h"
readlink "$root/data"
grep -n 'rfkill' "$root/etc/init.d/S35wifibt-poweron.sh" || :
```

## 先把页面接通，再开放配对

1. 在[能力判定](../../../apps/setting/src/settings_model.c)和设备后端同时接入只读快照。旧服务或控制器缺失时，明确区分「服务不可用」「蓝牙适配器未就绪」与「已关闭」。不得把没有后端的零值解释为用户主动关闭。
2. 把[本机命名](../../../apps/setting/src/menus/bluetooth/local/name/controller.c)的同步成功返回和[音频开关](../../../apps/setting/src/menus/bluetooth/details/audio/controller.c)的即时读回改成有回执的交互。提交失败保留原名称和草稿，不提前将焦点切回列表。关闭蓝牙时仍可编辑本机名称。
3. 扫描、配对和输出选择使用不同任务。扫描完成不结束配对；配对完成不自动显示正在播放。连接状态变化可立即更新标记，但不应重建正在输入的名称框或数字核对弹窗。
4. 先用只读设备列表与系统对象树对照，验证名称、分类、消失和新增，再开放本机设置、发现、配对、忘记与自动重连。最后交接可用端点给声音和麦克风页面。
