# 本机信息与分区

[八阶段计划](../README.md) · [第二阶段：显示与本机信息](README.md) · [上一节：总线接口与页面反馈](interface.md) · [下一节：验证与回退](verification.md)

这两组是只读信息，继续走设备端本地平台适配，不要求系统偏好服务在线，不复制到偏好或 D-Bus。复用[四个信息项](../../../apps/setting/src/menus/more/about/page.c)和[两行分区布局](../../../apps/setting/src/menus/more/storage/page.c)，不新增设备标识符。

| UI 项 | 来源及处理 | 缺失或异常 |
| --- | --- | --- |
| `KEY_ABOUT_MODEL`、`KEY_MORE_ABOUT`、`KEY_DEVICE_LABEL` | 读取 DT `model`，同一快照生成完整型号和短摘要。仅对明确已知型号缩写，保留 1.91/2.29 区别 | 不把未知机型猜成 1.91；拒绝截断、控制字符和无效 UTF-8 |
| `KEY_ABOUT_PROCESSOR` | 按 NUL 分隔读取根节点 `compatible` 的完整条目，已知 `rockchip,rk3506` 映射到 RK3506；有可核实依据才细分 SKU | 不能用 `armv7l`、CPU 核心名或屏幕型号冒充 SoC |
| `KEY_ABOUT_MEMORY` | 将[“物理内存”](../../../apps/setting/src/menus/more/about/memory/option.h)改为“系统内存”，取 `/proc/meminfo` 的 `MemTotal`（kB 按 1024 字节），四舍五入至整数 MiB，明确为 Linux 管理的总量 | 不用 MemAvailable、swap、CMA 加总或 128 MB 样例倒推焊接容量；缺单位、数值溢出时未知 |
| `KEY_ABOUT_KERNEL` | `uname().release`，保留厂商后缀 | 缺失显示“暂无数据”；有界存储，使用现有长文字滚动 |

DT 字符串按二进制有界读到 EOF，不能假设伪文件的 stat 大小等于内容。model 去掉终止 NUL，compatible 按完整列表匹配，不能只取首项；不要把包含多字符串的 DT 属性送进 JSON 文本读取器。第一阶段 1.91 板采样 `MemTotal: 89444 kB` 对应约 87 MiB，只是换算例，不是该机型的固定规格。

启动时异步获取稳定信息；进入“更多设置 / 本机信息”时补查失败项。字段独立有效，单项失败不清空其余项。字符串由模型实例或后端持有，不能返回栈地址；在 `poll` 交付整份副本后同时更新摘要和详情。[模型](../../../apps/setting/src/settings_model.c)进入页面时请求刷新并先显示缓存或占位；设备端区分偏好、显示状态、本机与分区三组变更，信息页在前台每 3 秒重查。只刷新受影响的首页摘要、更多、详情，不在无关信号到达时重建列表。PC 和无屏测试使用固定样本，不读取开发机型号。

**分区复核**：[分区实现](../../../apps/setting/src/backend/common/storage.c)已替换原来的先 stat 再按路径 statvfs，避免检查与读取之间发生挂载切换；仅凭“不同设备”不证明挂对了分区。只修改分区读取，不改变包体积统计和清除数据逻辑。

1. 根和用户目录分别开 fd，对 `/userdata` 禁止跟随符号链接。复用[存储层挂载身份检查](../../../services/settingsd/config/store.c)的只读部分，抽成无写入副作用的共用函数，不链接服务可执行程序。按 fd 的 mount ID、mountinfo 挂载点和根、文件系统、设备号及固件分区约定核对；支持 eMMC 和 SD，不写死 mmc 编号。缺失、根目录回落、子目录绑定、错误卷或切换中显示不可用。独立只读卷仍可显示用量。两板的 `parameter-escreen-*.txt` 都将用户卷命名为 userdata；用 mountinfo 的 major:minor 定位块设备，核对分区名和启动盘归属，不只比对目录名。第一阶段只验证独立 ext4 整卷；新校验同时覆盖服务写入与页面统计，身份无法证实时不得创建目录或写入。
2. 使用同一 fd 的 `fstatvfs`，发布前复核身份；发生变化时废弃该项，下一次重新打开。不要缓存跨卸载的容量，也不要为了统计创建目录、挂载分区或启动服务。系统项和用户项互不连带。
3. 先检查 `f_frsize > 0`、`0 ≤ f_bfree ≤ f_blocks`、总量非零及乘法溢出。字节总量为 `f_blocks × f_frsize`，已用为 `(f_blocks − f_bfree) × f_frsize`，不用 `f_bavail`；预留空闲块不算已用。使用 64 位计算，保留[现有 MiB 接口与百分比舍入](../../../apps/setting/src/menus/more/storage/page.c)，不能表示的容量按未知处理。界面统一标 MiB/GiB/TiB，同步修改[现有 MB/GB 断言](../../../sim/tools/test_setting.c)，不改应用包大小文案。
4. “更多设置”入口和详情使用同一代样本。进入两页都刷新，在页期间低频刷新并响应挂载改变，离页停刷。比较同一时刻的块数，不以 `df` 的 Use% 作为唯一标准。未知为“暂无数据”或摘要 `--`，不得伪造 0% 或沿用上一块盘的值。

**验算样本**：块大小 4096，块数 262144，空闲 65536，可供非特权用户使用 60000。应为已用 768 MiB、总量 1.0 GiB、75%。总量取整后为零、已用大于总量均显示未知。核对[详情页](../../../apps/setting/src/menus/more/view.c)的标签宽度、长值滚动和进度条；用户卷不可用时，入口不能仍展示上次的有效总量。
