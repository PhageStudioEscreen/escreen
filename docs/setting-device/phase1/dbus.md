# 系统总线与客户端

[八阶段计划](../README.md) · [第一阶段：系统服务与配置](README.md) · [上一节：迁移、保存与重置](storage.md) · [下一节：固件接入与回退](deployment.md)

## 总线接口与权限

只使用 **System D-Bus**；现有 [Session D-Bus 前后台协议](../../architecture.md#d-bus-协调协议)不变。总线名与接口名为 `com.pgs.Settings1`，对象路径 `/com/pgs/Settings1`。接口版本、磁盘格式和用户修订号各自独立。

### 调用约定

| 调用 | 结果与约束 |
| --- | --- |
| `GetSnapshot()` | 返回偏好、来源、存储状态、能力与本次调用方权限。显示和键盘由各自线程分别复制，不保证两项来自同一采样时刻；各自检查代次和序号。只读调用方的可写键为空、重置权限为假。 |
| `Apply(epoch, expected_revision, changes)` | 原子提交点分键补丁，返回提交后的修订号。服务端自己检查字段权限，不信任客户端的可写键缓存。 |
| `Reset(epoch, expected_revision)` | 单独授权。必须沿用弹窗打开时的版本，不得自动换成最新版本。没有文件路径、任意命令或重启参数。 |
| `Changed(epoch, revision, keys)` | 键名只列实际变化项，不含值。存储、显示和键盘状态可合并成一次通知；空列表也是刷新提示，信号不是提交回执。 |
| `RequestKeyboardRefresh(epoch, generation, scope)`（第三阶段新增） | [刷新提示](../phase3/dbus.md#请求一次刷新)使用键盘绑定代次，不用偏好修订号。单独授权；返回成功不表示键盘已应答。 |

`epoch` 是不持久化的服务代次标识，不是授权凭据。每次启动、重新接管总线或重新装载存储时生成新值。只在同一代内比较修订号。这样服务从修订号 7 的备份恢复后，旧进程里基于另一个 7 的确认也无效。

[内省 XML](../../../modules/settings_client/com.pgs.Settings1.xml) 是参数顺序与类型的唯一内省文件。[构建规则](../../../services/settingsd/CMakeLists.txt)将其嵌入服务；[客户端](../../../modules/settings_client/client.c)检查返回签名、版本、完整字段和能力，双端通过私有总线联测。

- `state` 取 `Ready / Recovered / NeedsReset / ReadOnly / Uncertain`，`source` 取 `main / backup / defaults / none`。无可信值时字典为空，不用全零值冒充读数。没有有效持久化版本时修订号为 0；仅允许在 `NeedsReset` 且有重置权限时用 0 重建。
- `reason` 返回稳定原因码而非自由文本或文件内容，例如 `NoMount`、`InvalidDefaults`、`UnsupportedSchema`，正常时为空。`capabilities` 至少提供 `battery.internal` 和 `microphone.policy_valid` 两个布尔值，以及按本机型号筛选后的 `microphone.excluded_inputs`（`a(si)`，声卡名和设备号，−1 表示整张卡）。规则无效时不开放本地采集。
- `values` 与 `changes` 使用[字段表](preferences.md#字段和界面转换)的类型。先遍历并检查键，再构造映射；[D-Bus 规范](https://dbus.freedesktop.org/doc/dbus-specification.html)不保证实现代为拒绝重复字典键。

### 错误与并发

`GetSnapshot` 在启动判定完成前返回 `NotReady`。`ReadOnly` 和 `Uncertain` 均返回空的可写键列表且禁止重置；`NeedsReset` 只允许有权限的用户重建。`Ready` 和 `Recovered` 时，权限和硬件规则共同决定可写键。

自定义错误统一使用 `com.pgs.Settings1.Error.` 前缀；客户端还要处理总线自身的拒绝访问、服务缺失、断开和超时。

| 错误 | 客户端动作 |
| --- | --- |
| `InvalidChange` | 整批未发布。服务只返回错误码，不返回具体字段；用本地校验定位问题并保留可修正的草稿。 |
| `InvalidArgs`（键盘刷新） | 检查 `scope` 是否为 `details`、`battery` 或 `theme`。不要改用偏好写接口重试。 |
| `Conflict` | 代次或修订号过期；刷新快照，废弃旧确认，不自动覆盖他人修改。 |
| `AccessDenied` / `ReadOnly` | 更新可用操作并解释原因；不切换到另一条写入路径。 |
| `NotReady` / 服务离线 | 启动中、排队超时或刷新限流也可返回 `NotReady`。普通客户端会将它映射为离线，不足以证明进程已退出。先等重新查询，不能重放旧写入。 |
| `HardwareFailed`（第二阶段新增） | [显示预调](../phase2/brightness.md#结果与故障)失败，整批未发布；重读偏好和显示状态，不能推断面板已经恢复。 |
| `WriteFailed` | 表示发布前失败。展示上次已保存值，允许用户处理存储问题后重试。 |
| `CommitUncertain` / 请求超时 | 先重读并核对存储状态，不能自动重放修改或重置。 |

**并发样例**：这次使用两个可写的测试客户端 A、C，都读取到代次 E、修订号 7。A 提交 `{"display.brightness":50,"display.dim_brightness":15}` 后得到 8。C 用 E/7 提交音量应得到 `Conflict`，文件仍是 8。C 重新核对后仅提交音量，结果为 9，亮度仍是 50/15。此时服务重新启动，即使再次读到 9，旧的 E/9 重置确认也不能生效。

### 授权边界

- 总线策略限制谁能拥有服务名、调用哪些方法；服务按总线提供的调用者身份再次校验。只读观察端不能修改或重置。不要把客户端自报的应用 ID、PID、进程名或 `epoch` 当作身份凭据。
- 当前 SDK 的 `S32escreen` 没有给设置应用分配独立身份。同一 UID 下的进程不能仅靠名称区分，文件权限也不能隔离同权限进程。开发镜像可验证受信任进程间的功能，产品若要求按应用授权，需有独立系统身份或可信代理，并验证不能绕过服务直接写文件。
- 测试时分开记录「模拟身份策略单测」与「真实系统总线不同身份的拒绝结果」。不要用同 UID 的两个进程证明权限隔离。日志只记录操作、键名、版本、结果及错误码，不打印原始配置、凭据或设备标识。

### 跨阶段兼容检查

1. 对照[服务端](../../../services/settingsd/dbus/server.c)、[总线授权](../../../services/settingsd/dbus/com.pgs.Settings1.conf)和[客户端](../../../modules/settings_client/client.c)。当前开发镜像普通身份可读；主动刷新键盘、修改和重置分别检查权限。服务可读不等于可写，能写偏好也不能提交原始硬件命令。
2. 分开看四个量：`epoch` 决定服务代次，`revision` 决定偏好是否变化，模块的 `sequence` 决定运行态是否更新，键盘的 `generation` 决定旧目标是否仍有效。换代后先重新取快照；同一代内不能因运行态刷新丢失草稿或解除等待中的重置。
3. 旧端应能忽略新的可选能力；新端遇到旧服务只降级缺少的能力。缺一个扩展、扩展损坏与根偏好本身无效是三类不同故障。不要将扫描结果、键盘样本、显示 raw 值或网络配置追加到旧版严格校验的偏好字典。
4. 后续模块的单独存储和接口仍是[设计建议](../contracts.md#6-后续阶段共用契约)，不是本次 `Reset` 的新范围。验证升级时记录主备、标记的摘要和服务版本；结果不一致时先分辨迁移、用户操作与异常覆盖。

## 客户端接入

[现有同步写入契约](../../../apps/setting/src/backend/settings_backend.h)中，`write` 成功表示快照已更新。**发送请求不等于保存成功。** 为设备端增加异步提交与结果处理，保留模拟后端及替换后端的同步路径。

1. **连接**：GDBus 回调运行在有事件循环的独立上下文中，不假定 LVGL 会驱动 GLib。先监听[服务所有者和信号](https://docs.gtk.org/gio/method.DBusConnection.signal_subscribe.html)，再取初始快照。过滤旧所有者的信号和旧连接的回调；读取过程中如又收到变化，再取一次。较旧修订号不得覆盖新值。重新进入前台也核对快照。
2. **编辑**：分别保存已提交快照、当前草稿和在途补丁。开关点击即提交；[滑杆](../../../apps/setting/src/menus/display/view.c)拖动只预览，松手提交一次，触控丢失则撤销预览；连续按键合并 500 ms。同一客户端一次只发一批，期间的新编辑另存。收到本次成功回执后只消除本批草稿，不能丢掉后来输入。
3. **回执**：总线和磁盘等待不在 LVGL 回调里执行。工作线程交付自有数据副本，主线程经 [`poll` 与模型更新](../../../apps/setting/src/settings_model.c)处理。模型在执行页面 `tick` 前轮询设备事件；仅对首页、相关偏好页和未确认中的系统页请求刷新。滑动期间延后消费事件，确认窗口不被后台更新重建。回复和信号可能乱序；以新快照核对结果。外部变更与未提交草稿冲突时暂停发送，让用户核对，不自动用新修订号重放。
4. **离页与退出**：离页立即提交待合并的修改，跨页保留结果。默认 [MENU 回调](../../../modules/backlist/pgs_backlist.c)会直接淡出并清理；[设置应用](../../../apps/setting/main.c)使用[自定义返回菜单入口](../../../modules/backlist/pgs_backlist.h)让设置端先处理未完成请求，再正常退出。等候期间保持响应，3 秒仍无回执则提示「结果待确认」，允许返回核对或退出。断电或强杀前没有提交的草稿不保证恢复。
5. **重置与重启**：先处理待提交修改，再打开确认框。重置复用[系统管理任务状态](../../../apps/setting/src/menus/more/system/page.c)，以任务号查询结果，不能每个 tick 再发一次。为[等待视图](../../../apps/setting/src/menus/more/system/view.c)单独提供「正在重置设置」，不要沿用「正在发送重启请求」。取消不发请求；重置成功后丢弃旧草稿和合并定时器，仅更新这 10 项及相关页面，不用模拟初始化逻辑覆盖实时读数或干扰独立 USB 任务。重新启动和 Loader 继续走原有二次确认，不作为配置字段。
6. **降级**：设备端只读时禁用相关编辑，仍能查看、返回和使用独立功能。不得加载模拟设备值或写回旧私有配置。[现有硬件规则加载](../../../apps/setting/src/pgs_app_setting.c)不能在服务快照到达后再次用包内规则覆盖它。PC 默认仍使用模拟后端和隔离资源。
