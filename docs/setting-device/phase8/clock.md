# 时区与时制：设置应用接入

系统侧已实现 [Clock1](../../../modules/settings_client/com.pgs.Settings1.Clock1.xml)。
管理的是本地显示规则，不设置系统时间、不控制 RTC 或 ntpd。此接口不改变语言、代理和原有十项偏好。

## 接入

设备后端链接 `pgs_settings`，在已有的后台工作线程调用 [pgs_clock.h](../../../modules/settings_client/pgs_clock.h)。
**不要在 LVGL 线程同步等待。** PC 模拟器用自己的隔离数据，不连接系统总线，不改宿主时区。

1. 进入时用 `pgs_clock_read(&base)` 读取。返回字符串 `"OK"` 才消费快照；服务不可用或旧服务不支持时，保留原有只读观察，不假装保存成功。
2. 按字符串匹配时区，不能使用菜单序号当作系统 ID：北京 / 上海 = `Asia/Shanghai`，东京 = `Asia/Tokyo`，UTC = `Etc/UTC`。设备上还必须安装对应时区数据。使用 `twelve = !base.hour_24`；24 小时制是显示偏好，不是每个进程强制生效的系统格式。
3. 编辑时保留原快照和单独草稿。若 `base.writable` 且用户确认，在后台调用 `pgs_clock_save(&base, id, hour_24, &updated)`。成功后用新快照替换旧值，按同一 UTC 时间戳刷新本地日期、时刻和时制。取消不写盘。
4. `applied=false` 表示已保存的规则和系统实况不一致，不能显示为已生效。重读并提示检查时区数据；确认后可用当前版本重新应用。时区或配置变化时，其他应用需重读；缓存本地时区的进程可能需要重开。
5. `Conflict`（其他编辑或服务重启）或 `CommitUncertain`（提交结果不确定）先重读核实，保留草稿，不自动覆盖或重试。区分 `ZoneUnavailable`、`ReadOnly`、`WriteFailed`、`StorageError`、`UnsupportedSchema` 及总线错误。

## 系统约定

系统总线服务 `com.pgs.Settings1`，路径 `/com/pgs/Settings1/Clock`，接口 `com.pgs.Settings1.Clock1`。
`GetClock()` 与 `SetClock(epoch, revision, timezone, hour_24)` 返回相同的快照（签名 `susbbb`）。
`Changed(epoch, revision)` 仅提示重新读取。开发镜像仅允许 root 调用，不意味着同 UID 应用互相隔离。

- [服务](../../../services/settingsd/clock/clock.c)仅接受三项受支持的时区。未保存时沿用系统已识别的时区，时制默认 24 小时；配套 PGS 固件的出厂时区是北京 / 上海。未识别的管理员配置不会被静默替换。
- 在受信任的用户分区单独提交 `/userdata/pgs/system/clock.json`，包括格式版本、修订号、时区 ID 和 `hour_24`。先准备好要更新的文件，再原子替换偏好、回读校验，随后分别更新 `/etc/timezone` 和 `/etc/localtime`。这不是跨分区原子事务。服务重启或重新挂载时从有效偏好恢复。只切换时制不重写有效的时区链接。
- 回退前记录偏好，按需先切回出厂选项。配套恢复设置服务和 D-Bus 策略；保留用户数据。仅安装设置应用无法提供此接口。

## 验证边界

私有总线及 [C 客户端](../../../services/settingsd/tests/test_clock.c)覆盖上海 24 小时、东京 12 小时、UTC、单独切换时制、服务重启和模拟更换根文件系统后的恢复。另有权限、旧版本、错误路径、缺失数据、磁盘错误和不确定提交测试。ARM 交叉构建通过。

EScreen 1.91 实板仅增量更新系统组件：回读上海、24 小时、可写和已应用；错误版本写入被拒绝且未创建个人偏好。核对 UTC 与本地相差 8 小时、原偏好及代理未变。**未**在用户设备上切换到其他时区、断电测试或替换设置应用。页面保存交互须单独接入验收。
