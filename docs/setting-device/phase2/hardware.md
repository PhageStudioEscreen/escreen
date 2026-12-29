# 内核边界与面板核对

[八阶段计划](../README.md) · [第二阶段：显示与本机信息](README.md) · [下一节：亮度映射与提交事务](brightness.md)

## 内核改动复核

**第一阶段 0 项；第二阶段误改 3 个文件（合计 +93/−3），已全部撤回，保留的内核改动为 0。** 根据两阶段提交、SDK 内核历史、改动前后的工作区差异和镜像摘要区分归属。以下路径相对同级 SDK 的 `kernel-6.1/`。表内私有属性仅为撤回记录，不是开发接口。

| 阶段与文件 | 实际做过什么 | 复核与处理 |
| --- | --- | --- |
| 第一阶段 | EScreen `6d45d2a` 接入系统偏好服务，Buildroot `ecbf9bf2` 声明依赖和安装规则；按原配置构建模块，ADB 增量部署用户态 | 没改 Linux 源码、设备树、内核配置或模块代码，没刷 boot。65/20 → 50/15 只验证保存 |
| 第二阶段 · `drivers/gpu/drm/panel/panel-simple.c`（+89/−1） | 新增专用 8 位分支、互斥锁和设备树冲突检查；改成单参数 0x51、单字节 0x52、保留 LP 模式；按消隐状态取亮度；新增 `pgs_dcs_ready`，要求 prepared 与 enabled 并在未就绪时返回 `-EAGAIN`；把初值 255 改为 0x90，重准备时用缓存替换非零 0x51 初始化参数 | 同时改变传输格式、状态语义和启动时序，不能据此定位故障。原版实测正常，无必要，全部撤回 |
| 第二阶段 · `arch/arm/boot/dts/rk3506g-pgs-escreen-191.dts`（+2） | 加注释和 `pgs,dcs-brightness-8bit`，启用上述专用分支 | 初始化命令格式不能证明运行时必须改成单参数。已移除 |
| 第二阶段 · `arch/arm/boot/dts/rk3506-pgs-escreen-229.dtsi`（+2/−2） | 加注释和 `pgs,pwm-backlight-only`，删除原占位初始化中的 `15 00 02 51 00` 与 `15 02 02 51 90` | 没有 2.29 实测支持改表。已删除标志并恢复两条原命令；运行时只接受 PWM，绝不回退 DCS |

- **未改的路径**：`drm_mipi_dsi.c`、`drm_panel.c`、`backlight.c`、`pwm_bl.c`、UART-HID、内核配置及 U-Boot。内核分支相对远端已有 18 个本地提交，最近的 `9d94cdf4d`（UART-HID 分片同步）和 `98692fa01`（诊断与报告上限）均早于第一阶段；两阶段没有新增内核提交。
- **保留的既有差异**：`arch/arm/boot/dts/rk3506-pgs-escreen-191.dtsi` 的 ACODEC 主麦克风声卡、启用 audio_codec 和 SAI4、BT/Wi-Fi 使能默认开，以及根目录 `logo.bmp`、`logo_error.bmp`、`logo_fastboot.bmp`、`logo_kernel.bmp`、`logo_loader.bmp`、`logo_uboot.bmp`。此处是 1.91 的 **DTSI**，不是本次还原的顶层 **DTS**。剩余完整 diff、这七个文件和内核 .config 与回退前逐字节核对一致。
- **产物与部署**：实验启动镜像（摘要前缀 `fa054a7e38df`）曾在本地生成，未刷入板端，已从默认启动镜像位置撤下。复核默认 FIT、资源镜像、重编的面板对象及两套 DTB；重建 rootfs 前后 boot、U-Boot、update 和 userdata 镜像摘要均未改变。SDK 的 `device/rockchip/common/overlays/rootfs/input-event-daemon/install.sh` 只移除根文件系统旧 Idle 命令，不是内核修改。

## 硬件核对

### 已知事实和不能推断的结论

以下 SDK 路径相对于同级 `sdk/`，便于从独立检出的 EScreen 仓库查找。以下记录原版源码与镜像事实，疑点不等于已复现的故障。

| 证据 | 能确认什么 | 不能直接当作结论 |
| --- | --- | --- |
| `kernel-6.1/arch/arm/boot/dts/rk3506g-pgs-escreen-191.dts` 及 `rk3506-pgs-escreen-191.dtsi` | 机型为 `PhageStudio EScreen 1.91`；单通道 DSI，`simple-panel-dsi`，面板无外置 `backlight` 引用；顶层将供电覆盖为 `vcc_3v3`。原生 240×536，[桌面渲染](../../../utils/pgs_lvgl_base.c)旋转为 536×240 | 有 PWM 节点不等于它控制这块屏；不能按尺寸或 PWM 编号选设备 |
| 本地 `rockdev/boot.img` 的 FIT 默认配置 `conf` | 提取的 FDT 与本地 1.91 DTB 一致，`/dsi@ff640000/panel@0` 的初始化含 `51 00` 和 `51 90` | `0x90` 是初始化命令参数，不是出厂百分比或运行时读数；本地镜像不能证明板上已刷同版 |
| `kernel-6.1/drivers/gpu/drm/panel/panel-simple.c` 的 `panel_simple_dsi_probe`、`dcs_bl_update_status`、`dcs_bl_get_brightness` | 无外置背光时按设备名注册 RAW，默认值和上限均 255；未 prepared 时写可返回成功但不发命令，读可返回 0；读值只取低 8 位 | 未准备好、面板确实熄灭和读取失败是不同情况。不能硬编码 `panel-backlight`，也不能把 0 自动判成息屏 |
| `kernel-6.1/drivers/gpu/drm/drm_mipi_dsi.c` 与面板初始化序列 | 初始化的 `15 .. 02 51 xx` 只有一个参数；运行时普通 setter 发两个参数（低字节在前），getter 请求两个字节，正长度返回并不保证读满。当前面板回调在传输前清除 LPM，错误路径直接返回 | 原版已实测可调。两条路径的格式差异不是故障证据；未验证硬件读回和错误恢复，不改通用 helper，不从用户态直发 DSI |
| `kernel-6.1/arch/arm/boot/dts/rk3506-pgs-escreen-229.dtsi`、`drivers/video/backlight/pwm_bl.c` | `PhageStudio EScreen 2.29`，双通道 DSI，外置 PWM。表为 `0 4 8 16 32 64 128 192 255`，默认索引 8，DT 未设 `num-interpolated-steps` 时 sysfs 上限预期为 8。用户写索引，驱动换算占空比 | 初始化序列和时序仍标明借用 1.91 的占位数据，触控节点禁用。编译成功不是面板通过；未确认新屏资料前不拿占位时序点屏，不把触控算作必有唤醒源 |
| `kernel-6.1/drivers/video/backlight/backlight.c` 的 `backlight_device_set_brightness` 和 `actual_brightness_show` | 先写属性再调驱动，失败也可能看到新属性；没有 getter 时 `actual_brightness` 返回属性。此版 PWM 没有 getter，更新路径还未逐项传递 PWM/供电错误 | `brightness`、`actual_brightness` 一致也可能只是同一份缓存；PWM 场景要看实际输出及面板 |
| `kernel-6.1/drivers/gpu/drm/drm_panel.c` | enable/disable 会联动 backlight，部分错误只记日志；前台切换可能重新准备面板 | 桌面切换成功不证明亮度保持。DCS 回调直接使用 `props.brightness`，不能假设写 `bl_power` 就能灭光 |

**镜像复核方法。** 第一阶段本地 boot SHA-256 为 `4dcc3b9604489e6841d7cd5da0ecaeda8c1f753db4e5f6d26c7361a0517b6cdc`，提取出的 FDT 为 `2f281dddfc44ac7ec8a3c58294d21814b8a4b5522938e5a4ec5089a403205ed6`。以下在 EScreen 仓库根运行，适用于当前采用 `data-position` 且 FDT 未压缩的 FIT。镜像格式不符时停止，不能照抄本次偏移。若引导器选择其他配置、resource 或运行时补丁，必须以板上运行树重新确认。

```sh
set -eu
img=../sdk/rockdev/boot.img
conf=$(fdtget "$img" /configurations default)
fdt=$(fdtget "$img" "/configurations/$conf" fdt)
node="/images/$fdt"
test "$(fdtget "$img" "$node" compression)" = none
pos=$(fdtget -t u "$img" "$node" data-position)
size=$(fdtget -t u "$img" "$node" data-size)
dt=$(mktemp)
trap 'rm -f "$dt"' EXIT
dd if="$img" of="$dt" bs=1 skip="$pos" count="$size" status=none
test "$(wc -c < "$dt")" -eq "$size"
sha256sum "$img" "$dt"
fdtget "$dt" / model
panel=/dsi@ff640000/panel@0
fdtget -p "$dt" "$panel"
fdtget -t bx "$dt" "$panel" panel-init-sequence
```

两套 DTS 另用 SDK 的 dtc 在临时目录编译核对过，存在上游时钟与 graph 等警告；1.91 面板无 `backlight` 属性，2.29 面板的 phandle 指向 `/backlight`，后者有 9 个表项。**两种驱动都可报告 RAW**，不能按 type 区分机型。2.29 的结果来自源码编译，不是第二块板的启动记录。

**初始化和运行时是两条调用链。** 初始化表由 `panel_simple_prepare` → `panel_simple_xfer_dsi_cmd_seq` → `mipi_dsi_dcs_write_buffer` 按原始字节发送，不调用亮度 setter。随后 `drm_panel_enable` 可经 `backlight_enable` 触发运行时回调；正常 sysfs 写入也走 `dcs_bl_update_status` → `mipi_dsi_dcs_set_display_brightness`。因此，启动期间可能调用 setter，但不是它在解析初始化表。未 prepared 时跳过传输、随后使能背光的行为本身不是故障；当前没有必须改变其返回值、重写初始化亮度或引入私有接口的证据。

### 先排除其他控制者

1. [键盘应用](../../../apps/keyboard/src/pgs_app_keyboard.c)处理 `id_scr_get_sleep` 时原先通过 shell 向固定节点写 0/1；[查询入口](../../../apps/keyboard/src/keyboard_hidraw.c)会请求该状态。**现已移除这两处写入分支的副作用**，保留其他 HID 功能。两条命令字符串也在第一阶段目标树的 `pgs_keyboard` ELF 中，不能仅凭固定路径可能不存在就忽略。0x26 表示键盘电源状态，不等同于屏幕用户活动；不据此关屏，串行查询由[设置服务](../phase3/lifecycle.md)负责。键盘应用单独回滚也要复查这一行为：若旧包会命中实际节点，先关闭显示执行或一并更新键盘包；不能让两个进程反复覆盖。
2. 第一阶段最终根镜像（SHA-256 前缀 `6bb88bf6aa28`）含 `S99input-event-daemon` 和 `/etc/input-event-daemon.conf` 的 90 分钟 `vbetool dpms` 规则，但 `/usr/bin` 和 `/usr/sbin` 未见对应工具。本次在 Rockchip 的后置 overlay 安装时，仅对已装 settingsd 的目标移除对应两条命令，保留电源键等独立处理。重点核对 `buildroot/package/input-event-daemon/` 与 `device/rockchip/common/overlays/rootfs/input-event-daemon/` 的安装次序。不能只改暂存树，不能把 MUTE、POWER 短长按或关机改成普通唤醒。
3. 固件只允许设置服务作**常规用户态写入者**。内核在面板 enable/disable 时仍可改变输出。应用不自行写 sysfs，不新增任意路径、命令、原始输入或帧缓冲控制接口。开发镜像同 UID 的进程仍可能绕过约定，这不是安全隔离。

### 上板先做只读盘点

先在 [BoardDuet](../../development/pgs-cli.md#连接-boardduet) 核对目标绑定与授权。获准传输测试工具后，将 [inspect-display.sh](../../../tools/inspect-display.sh) 放到测试板临时目录，**板端**用 `sh /tmp/inspect-display.sh` 运行。脚本只读机型、挂载、背光属性和旧规则，不改偏好或触发 D-Bus 设备操作。退出码 0 只表示有一个符合初筛条件的候选，1 表示节点、路由、电源属性或旧规则仍需排查，2 表示机型不可用。按具体诊断区分内核节点和用户态冲突；脚本不要求私有 DT 标志或额外就绪属性。

需要逐项排查时使用下列板端只读命令。这里故意不读取 `actual_brightness`：在 1.91 上读它也可能发起 DSI 传输。先证实驱动读路径可靠，再将其纳入例行采样。

```sh
uname -r
tr '\000' '\n' </proc/device-tree/model
tr '\000' '\n' </proc/device-tree/compatible
grep '^MemTotal:' /proc/meminfo
awk '$5 == "/" || $5 == "/userdata"' /proc/self/mountinfo
for b in /sys/class/backlight/*; do
    [ -d "$b" ] || continue
    echo "node: $(readlink -f "$b")"
    readlink -f "$b/device" || :
    readlink -f "$b/device/of_node" || :
    for f in type max_brightness brightness bl_power; do
        if [ -r "$b/$f" ]; then printf '%s: ' "$f"; cat "$b/$f"; fi
    done
done
grep -E '^[NH]:' /proc/bus/input/devices
```

留存脱敏结果、内核与镜像版本、活动连接器、面板型号和恢复方法。若节点为零、存在多个候选、无法对应内屏，或驱动报传输错误，先排查运行 DT、驱动绑定和供电，不能试写全部节点。首次写入测试需有可用的独立串口或 ADB、原值与已知可见的救援档；用固定画面，先做中间非零档，自动限时恢复，观察可靠后再测试最低档和灭光。

### 工程机标定

在 EScreen 根目录构建 ARM 诊断工具（不加入 `PGS_APPS`）：

```sh
set -eu
br=$(realpath ../sdk/buildroot/output/rockchip_rk3506_pgs)
work=$(mktemp -d)
"$br/host/bin/cmake" -S services/settingsd -B "$work" -DCMAKE_SYSTEM_NAME=Linux \
    -DCMAKE_C_COMPILER="$br/host/bin/arm-linux-gcc" -DSTAGING_DIR="$br/staging"
"$br/host/bin/cmake" --build "$work" --target settings-panel-check settings-probe -j4
```

将工具传到受控测试板临时目录并加可执行权限。无参运行 [settings-panel-check](../../../services/settingsd/tests/panel_check.c) 只读机型、节点和缓存；无参 [settings-probe](../../../services/settingsd/tests/probe.c) 读取服务快照。**以下写入模式仅限 1.91，不能传入任意路径或数值**。先确认固定可见画面、原档与缓存相符、独立恢复通道可用，再停止 S31；每次只选一个模式，结束后恢复 S31。控制锁冲突、身份不明、原档为 0 都拒绝操作。每档保持 2 秒，独立子进程在结束、父进程退出或超时时恢复原档。退出码和缓存匹配不等于光学通过。

| 参数 | 固定顺序 | 用途 |
| --- | --- | --- |
| `--exercise-191` | 166 → 128 → 166 → 原值 | 中亮度往返 |
| `--low-191` | 64 → 38 → 13 → 3 → 1 → 13 → 64 → 原值 | 需原档 ≥64，逐档记录是否可见 |
| `--blank-191` | 128 → 0 → 128 → 原值 | 需原档 ≥64，单独确认零档是否实际灭光，再评估自动息屏 |

本次低档与单独零档测试均从 255 开始并恢复至 255，主备和标记不变。第一轮原版实测已有现场确认的范围为 64、128、192、255，不能把后续仅有的缓存记录扩展为肉眼确认。

验证后仅在目标机型的固件规则中登记实测值，先设置 `allow_dim=false`、`allow_off=false`；按 D3、D4 逐步开放。首次使用 `readback="cached"`，此时不访问 `actual_brightness`，只有独立读回通过的 1.91 才可选 `hardware`。退出测试或更换面板批次后撤回未经确认的配置。2.29 暂不提供写入测试模式。
