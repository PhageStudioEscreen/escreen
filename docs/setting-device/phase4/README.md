# 实板设置后端 · 第四阶段：WLAN

[八阶段总计划](../README.md) · [上一阶段：键盘与共享电池](../phase3/README.md) · [共用任务契约](../contracts.md#6-后续阶段共用契约) · [下一阶段：USB](../phase5/README.md)

**状态：开发设计，尚未实现实板 WLAN 管理。** 2026-12-23 核对：SDK 能运行无线组件，桌面能显示网卡信息，但[设备后端](../../../apps/setting/src/backend/device/device.c)没有注册 `wifi`。以下接口、存储和验收均为拟议方案，不是当前固件已有命令。先在 1.91 上验证，2.29 独立记录。遵守[内核改动限制](../../dev-handoff.md#内核改动硬性限制)。

**首个完整连接场景**：无已存网络的机器开机，打开 WLAN 能扫描。选择一台受控热点，输错密码后可以重试；正确连接并获得地址后退出设置，桌面仍在线。正常重启后无需打开设置即可自动连接。关闭自动加入，手动断开，不应马上被后台重新连上。忘记该网络后重启不能再自动恢复凭据。

## 本阶段目录

| 阅读入口 | 主要内容 |
| --- | --- |
| [网络发现与连接接口](connection.md) | [2. 从可见网络到已保存网络](connection.md#2-从可见网络到已保存网络) · [3. 接口草案](connection.md#3-接口草案) |
| [网络档案、路由与 DNS](network.md) | [4. 网络档案与断电恢复](network.md#4-网络档案与断电恢复) · [5. WLAN 与 USB 共享的路由规则](network.md#5-wlan-与-usb-共享的路由规则) |
| [实施与验收](verification.md) | W1–W6 场景、真机证据与网络回退 |

## 1. 接手前先查谁在管网卡

| 项目 | 核对结果 | 实施决定 |
| --- | --- | --- |
| 设置页面 | [列表](../../../apps/setting/src/menus/wlan/list/controller.c)、[密码输入](../../../apps/setting/src/menus/wlan/password/controller.c)、[静态 IP](../../../apps/setting/src/menus/wlan/details/ip/controller.c)和[进度视图](../../../apps/setting/src/menus/wlan/progress/view.c)已存在 | 保留按键、触控、分组和返回规则；替换状态来源，不照搬[模拟计时](../../../apps/setting/src/backend/mock/wifi.c)。 |
| 无线控制 | 本地 Buildroot 含 wpa_supplicant 2.10、`libwpa_client`、CLI、nl80211、libnl、iproute2 和 udhcpc | 优先使用 [wpa_supplicant 控制接口](https://w1.fi/wpa_supplicant/devel/ctrl_iface_page.html)，命令连接和事件订阅分开。不要解析面向人的终端输出驱动 UI，也不引入第二套网络管理器。 |
| 首次启动 | 同级 SDK 的 `buildroot/board/rockchip/rk3506/pgs-overlay/etc/init.d/S99wpa-supplicant` 在没有网络块时跳过启动；停止时全局结束 supplicant 和 udhcpc | 改成允许空配置启动。按接口、PID 和启动身份管理自己的实例。不要结束 USB 或以太网的租约进程。 |
| 系统网络 | `S40network` 执行 ifup；`S60netdevice` 还可能配置其他接口；`/etc/resolv.conf` 在本地镜像指向临时文件。检查 udhcpc 默认脚本和 `S80dnsmasq` 的实际配置 | 在切换控制权之前记录启动后谁创建地址、默认路由和 DNS。一个接口一个管理者；DNS 只由[网络协调模块](network.md#5-wlan-与-usb-共享的路由规则)汇总。 |
| 射频与电源 | `S35wifibt-poweron.sh` 按固定 rfkill 序号操作；RTL8723DU 同时涉及蓝牙 | 根据实际接口与 rfkill 类型绑定，不把序号当身份。关闭 WLAN 只关本站连接、扫描和所属资源，不断开蓝牙所在的共享供电。 |

**建议接入位置**：在 `services/settingsd/network/` 放共享链路与路由管理，在 `services/settingsd/wlan/` 放 supplicant、扫描、连接和网络档案。补齐 [C 客户端](../../../modules/settings_client/)、[WLAN 后端契约](../../../apps/setting/src/backend/wifi_backend.h)与设备提供方。S31 先提供状态，不等待晚启动的无线进程；控制 socket 未就绪时显示「正在初始化」，不启动第二个实例。

### 可复核的 SDK 盘点

本地检查还发现 input-event-daemon 有 `RADIO:0` 直接关闭 WLAN 的规则。接管时要把该事件纳入同一电源策略，避免后台自动连接反复对抗物理关闭。`S80dnsmasq` 在缺少配置时会退出，不能因脚本存在就断言它拥有 DNS。下面不输出网络列表或口令。

```sh
# EScreen 仓库根目录，读取构建结果；不访问真实无线网络
set -eu
br=../sdk/buildroot/output/rockchip_rk3506_pgs
root=../sdk/output/buildroot/target
for option in CTRL_IFACE WPA_CLIENT_SO NL80211; do
    key="BR2_PACKAGE_WPA_SUPPLICANT_$option"
    grep -Fx "$key=y" "$br/.config" || { printf 'missing: %s\n' "$key" >&2; exit 1; }
done
# 可选能力单列，未启用不得误报为支持。
grep -Fx 'BR2_PACKAGE_WPA_SUPPLICANT_WPA3=y' "$br/.config" || printf 'WPA3: not confirmed\n'
for name in wpa_supplicant wpa_cli udhcpc ip; do
    test -x "$root/usr/sbin/$name"
    printf '%s: installed\n' "$name"
done
test -f "$br/staging/usr/include/wpa_ctrl.h"
test -f "$root/usr/lib/libwpa_client.so"
grep -nE 'has_saved_network|killall|udhcpc -i' "$root/etc/init.d/S99wpa-supplicant"
grep -n '^RADIO:' "$root/etc/input-event-daemon.conf" || :
```

### 最小改动与启动交接

1. **先只读**：在 [设置模型](../../../apps/setting/src/settings_model.c)为 WLAN 增加能力分支。已有控制端就绪时订阅状态；未启动时准确区分“无线硬件不存在”和“管理进程未运行”。此时不修改脚本，也不擅自重启正在工作的无线网络。
2. **再扫描**：只在受支持、已有管理者允许时发扫描请求，绑定接口及本次扫描序号。用假服务覆盖空配置首扫。实机原脚本在无网络时不启动，验证该路径需要下一步的启动切换，不能把已有网络的扫描结果作为首次引导证据。
3. **切换控制权**：在测试镜像让启动入口只维护一个可空配置启动的 supplicant。服务连接它并独占本接口的网络选择、地址及自动重连策略。清点旧 ifup、DHCP hook、射频和服务重启入口，确认不会复写新状态。上游重启后先核对已关联网络，避免重复断开。
4. **最后开放写入**：依次接入连接、保存、自动加入和忘记。保留[模型的异步轮询](../../../apps/setting/src/menus/wlan/page.c)，对现有返回 `void` 的命令新增任务结果；错误时不丢失用户仍可修正的 IP 草稿。
