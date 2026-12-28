# 消除重复控制

[八阶段计划](../README.md) · [第五阶段：USB 设备模式与共享网络](README.md) · [下一节：功能组合与网络配置](configuration.md)

> 开发设计，尚未接入实板。

**适用范围**：下表记录[第三阶段 1.91 镜像](../platform.md#3-现有能力与需要补齐的组件)的风险。Buildroot `3fdd7ee4` 已调整默认配置、功能选择和 UDC 绑定。联调新镜像时重新核对安装树、启动脚本和实际绑定；既不沿用旧镜像的缺项结论，也不以源码变更代替实测。

| 同级 SDK 入口 | 基线镜像风险 | 目标职责 |
| --- | --- | --- |
| `buildroot/board/rockchip/rk3506/pgs-overlay/etc/init.d/S45usbconfig` | 预设 ADB/RNDIS，读取 `/etc/.usb_config` 时主要把选项设为开启；省略一行不一定关闭。固定组合、旧 MTP 实现及进程清理不能照搬 | 迁移时只作为旧基线来源。先核对实际绑定，再停止旧写入；不再和新管理者同时配置。 |
| `external/rkscript/S50usbdevice.sh`、`usbdevice` 与 `61-usbdevice.rules` | 同样使用 `rockchip` Gadget；启动、热插拔、运行态缓存与 SDK 生成的环境变量都可能再次写入 | 选择一个执行者。建议设置服务持有事务，受控适配器执行固定操作；若复用 rkscript，则所有入口都走同一串行路径，禁用平行启动和重复热插拔操作。 |
| `S60netdevice` | 启动时另行设置 USB 地址和 MAC，可能覆盖刚保存的值 | 保留与其他网口有关的独立逻辑。只把 USB 网口交给[网络协调者](../phase4/network.md#5-wlan-与-usb-共享的路由规则)。 |
| `S91smb` 和板级 Samba 配置 | 开发镜像的可写共享范围包含根目录，启用 USB 网络可能同时暴露其他服务 | 联调前列清实际对外服务。产品只导出明确的交换目录，禁止共享系统配置、密钥、固件和应用私有目录。 |

过渡期先以**只读观察**运行：记录当前组合、归属、启动顺序和冲突写入者。不要先删旧脚本再试能否连回。切换时保留不依赖本次 USB Gadget 的串口或其他恢复通道；唯一通道是 ADB 时，只做不会中断它的检查。

## 安装树和最终镜像不一致时

在 2026-12-23 本地 `rootfs.img`（SHA-256 前缀 `dd91d6e81e9bd444`）上，只读检查发现：板级 overlay 和 Buildroot 包暂存树均有 `/etc/.usb_config`，最终 ext4 却未见该文件；两个 USB 启动脚本同时存在，通用环境声明 `USB_FUNCS="adb"`。S45 在尝试读文件之后才生成缺省配置，首次开机与后续重启可能不同。这是镜像事实和待验证风险，不代表实板已发生竞争。应分别记录首次开机、第二次开机和热插拔后的实际组合。

```sh
# EScreen 仓库根目录；debugfs 默认只读，不挂载镜像
set -eu
img=../sdk/rockdev/rootfs.img
test -r "$img"
export LC_ALL=C
debugfs -R 'stat /etc/init.d/S45usbconfig' "$img" 2>/dev/null | grep '^Inode:'
debugfs -R 'cat /etc/profile.d/usbdevice.sh' "$img" 2>/dev/null | grep '^export USB_FUNCS='
for f in /etc/.usb_config /etc/init.d/S50usbdevice.sh /usr/bin/adbd /usr/bin/mtp-server /usr/bin/umtprd; do
    if debugfs -R "stat $f" "$img" 2>/dev/null | grep -q '^Inode:'; then
        printf '%s: present\n' "$f"
    else
        printf '%s: not confirmed\n' "$f"
    fi
done
```
