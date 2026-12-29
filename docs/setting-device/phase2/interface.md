# 接口与界面

[八阶段计划](../README.md) · [第二阶段：显示与本机信息](README.md) · [上一节：空闲、息屏与唤醒](wake.md) · [下一节：本机信息与分区](system.md)

## 沿用 Settings1

第二阶段保留第一阶段的三个方法和一个信号的签名、schema 1、原有 10 个键及权限。当前[内省 XML](../../../modules/settings_client/com.pgs.Settings1.xml)还包括第三阶段新增的 `RequestKeyboardRefresh`，不是调光接口。数值和时长仍按[原字段表](../phase1/preferences.md#字段和界面转换)，UI 下标不跨总线。为 `GetSnapshot.capabilities` 增加一个可选的 `display` 字典（`a{sv}`）；**不**向 `values` 或 `writable_keys` 塞运行时字段，旧客户端对这些键做严格校验。

| 字典项 | D-Bus 类型 | 语义 |
| --- | --- | --- |
| `version` / `sequence` | `u` / `t` | 显示扩展版本 1；同一 epoch 内的运行态序号，只有可见状态改变才递增 |
| `driver` | `s` | `none / dcs / pwm`，不返回原始设备路径 |
| `can_set / can_dim / can_off` | 各 `b` | 当下可执行的能力，不是调用者是否可写偏好 |
| `mode` | `s` | 策略目标 `Active / Dimmed / Off`，不是实际发光证明 |
| `status` | `s` | `PreferencesOnly / Waiting / Applying / Accepted / Verified / Failed`。`Applying` 是客户端允许的枚举，当前服务不保证发出该中间态，不能等待它才接受终态。 |
| `readback` | `s` | `none / cached / hardware`；仅通过验证的独立硬件读回可以标为 hardware |
| `max_raw / min_visible_raw / requested_raw / observed_raw` | 各 `u`，可缺省 | 上限、安全非零下限、本次目标、当次读取值；未获得则不发该项。0 是合法数值，不能用作未知 |
| `reason` | `s` | 正常为空，异常用稳定码，例如 `UnsupportedPanel / AmbiguousDevice / NotPrepared / NoWakeSource / WriteError / ReadbackMismatch / RestoreFailed`，不覆盖顶层存储原因 |

- `Accepted` 表示驱动接受写入；非零档通过独立硬件读回后才可为 `Verified`。零档不标记为 `Verified`，两者都不能替代实板光学观察。旧读数在目标或设备变化时失效。失败时展示可核实的读数和原因，不沿用过期的 Verified。
- 仅显示状态变化时发 `Changed(epoch, revision, [])`，偏好修订号不变；有效提交按原规则只发一次实际变更键列表，能同时发布的状态合并。不要广播按键、每秒倒计时或无变化轮询。重启、换代后丢弃旧序号；同代较旧修订号或同修订号较旧运行态不能覆盖新状态。
- [客户端](../../../modules/settings_client/client.c)在工作线程解析扩展并复制到自有快照。同修订号也需处理新状态；同时检查快照去重、[设备回执](../../../apps/setting/src/backend/device/device.c)在途过滤和[页面轮询](../../../apps/setting/src/settings_model.c)。没有扩展、未知版本或扩展格式错误时只降级显示执行信息，不丢掉合法偏好；任何扩展都不能放宽调用权限。
- 新增错误 `com.pgs.Settings1.Error.HardwareFailed` 表示本批未发布；在[客户端结果枚举](../../../modules/settings_client/pgs_settings.h)和设备提示里单独映射，旧客户端对未知写错误保守重查。若发布结果不确定必须使用原有 `CommitUncertain`。操作失败时即便补偿成功，也要让发起方看到本次失败；不能把随后的普通状态通知当作请求回执。

**区分四种证据**：`values` 是偏好或参考值，是否已保存看顶层 state/source/revision；`requested_raw` 是当前执行目标；`observed_raw` 是本次可说明来源的读数；实际光强只在实板报告里记录。无读回时省略 observed_raw，不用 0 占位。Verified 必须同时有上下限、请求值和同一设备代次的独立读数。对不可区分“未准备”与“真零”的 DCS 返回值，不允许由一次 0 报告 Verified。

**两个版本轴的例子。** E/7、显示序号 20 为 Active；进入 Dimmed 发 `Changed(E,7,[])`，快照变为 E/7/21。此时 E/7 的重置确认仍有效。其他客户端成功修改偏好后变为 E/8，即使量化到同档、显示序号仍为 21，E/7 的确认也必须冲突。服务重启 E′/8 时再次废弃旧确认，不能跨 epoch 比较序号。

显示扩展不是新的写接口。v1 要求除可缺省 raw 项外的全部字段，重复键、非法类型、越界 raw 或矛盾状态（例如 cached + Verified）均按扩展无效处理。读取未知新增项时忽略不认识的键。客户端在 `pgs_snapshot_t` 中存放自有副本，显式比较显示字段，不依赖结构填充字节。响应和信号交错时，用在途任务的 job 匹配回执，不依据序号猜测写入成功；信号到达回读期间应再读一次。

## 页面反馈

- [显示页](../../../apps/setting/src/menus/display/view.c)的滑杆始终表示目标百分比，拖动只在本地预览及联动，丢失触控撤销，松手一次提交。连按沿用约 500 ms 合并，离页立即提交。现阶段不增加可被遗留的临时背光预览写入。
- 改掉[统一刷新路径](../../../apps/setting/src/pgs_app_setting.c)里设备端固定覆盖显示页的“仅保存偏好 · 未控制屏幕”，**保留声音页原行为**。显示页优先级：保存失败/待确认、只读或离线、执行故障、正在保存、执行能力与时间摘要。例：“已保存 · 等待屏幕就绪”“已保存 · 暂不能自动息屏”“驱动已接受 · 无硬件读回”。不得把“偏好已保存”写成“面板已生效”。
- 非偏好事件不得改变编辑基准、亮度比例、草稿、重置确认版本或触发 USB 任务。拖动中不销毁控件；后台状态可合并，松手要核对提交时的 epoch/revision。确认框打开时保持默认取消，不允许一枚唤醒键同时确认重置或重启。
- 第一阶段客户端 + 新服务仍按原契约提交；早于第一阶段的应用只操作原有私有数据。新应用 + 第一阶段服务保留偏好并显示“仅保存偏好”；无服务时不通过私有文件保存修改。本机信息、分区、返回桌面等独立能力仍可用。应用更新或回滚不修改固件硬件规则。
