# 语言与时间配置

[八阶段计划](../README.md) · [第八阶段：语言、时间与电源](README.md) · [下一节：网络校时与 RTC](time.md)

> [时区与时制接口](clock.md)已独立实现并上板。下文的统一语言及校时方案仍是设计，不是当前调用接口或存储格式。

建议服务在 `services/settingsd/locale/` 管理 `Locale1`，客户端通过[共用契约](../contracts.md#任务与快照)收取已提交的完整偏好。以下是 `/userdata/pgs/system/locale.json` **示例**，不是当前出厂时区声明。

```json
{
  "schema_version": 1,
  "revision": 2,
  "language": "zh-cn",
  "timezone": "Asia/Shanghai",
  "hour_24": true,
  "auto_time": true
}
```

| 现有入口 | 存储值 | 执行与校验 |
| --- | --- | --- |
| [语言](../../../apps/setting/src/menus/more/language/locale/option.h) | `zh-cn`、`en` | 与应用清单名称键一致，选项序号仅用于 UI。无对应资源或字体无法装载时保留上一个有效语言并说明原因。 |
| [时区](../../../apps/setting/src/menus/more/language/timezone/option.h) | `Asia/Shanghai`、`Asia/Tokyo`、`Etc/UTC` | 以白名单和实际安装的时区数据双重校验。不得接受任意文件路径、shell 参数或将“UTC+8”当作长期区域标识。 |
| [24 小时制](../../../apps/setting/src/menus/more/language/format/option.h) | 布尔值 | 仅改变显示。12 小时制需要上午/下午标识，分别测试午夜与正午。 |
| [自动校时](../../../apps/setting/src/menus/more/language/auto_time/option.h) | 布尔值 | 保存的是自动校时意图，不是“时钟已正确”。关闭后应停止本模块管理的校时，不回拨时钟。 |

**迁移规则**：新域已有有效文件就不再导入。首次初始化只读[桌面代码](../../../apps/menu/src/menu.c)使用的 `/userdata/pgs/apps/menu/config.json` 中的 `language`，不覆盖 `current`、主题或其他应用。合法旧值优先于产品默认语言；非法语言回退到明确的支持项并提示。时区优先采用能核实的受支持配置，无法识别时显示未匹配并请求选择，不擅自改系统链接。校时初值取实际管理策略，不从联网状态推断。

## 接入顺序与失败处理

| 里程碑 | 代码接入与执行 | 失败时 |
| --- | --- | --- |
| L0 只读 | 在[现有设备提供方](../../../apps/setting/src/backend/device/device.c)接入模块能力、已选语言、时区、时制及同步状态，按[原页面](../../setting-architecture.md#更多设置)恢复焦点。 | 缺接口时仍可返回；不能只删 `PAGE_LANGUAGE` 的禁用判断，或用模拟下标冒充当前配置。 |
| L1 语言 | 先接桌面和设置的完整资源，标明其他应用是否支持。按 Enter 提交，Esc 只放弃本次草稿。 | 资源校验失败不发布；旧客户端没有翻译时用明确的后备语言。 |
| L2 时区与格式 | 在模块内以一份补丁更新时区和时制，刷新跨日日期、时钟和页面摘要。 | 写入失败不修改已提交时区；应用侧刷新失败应标为待重新加载，不反复写盘。 |
| L3 自动校时 | 先观察 ntpd 和网络的就绪情况，再接入开关。设备开机和联网恢复分别验收。 | 同步失败保留开启意图和最后可信状态；未取得有效时间不写 RTC。 |
| P1–P3 内置电池 | 只读枚举 → 单位及有效位 → 状态提醒 → 可撤销的省电策略。 | 缺硬件时保留共享版现有路径；明确内置却缺读数时报告未知，不自动改成共享版。 |

## 跨进程应用

1. 将菜单、页面、提示、确认、错误、单位和时间格式拆成可翻译资源。应用名称先找当前语言，再找明确的后备语言，再用应用 ID；不得把 SSID、设备名或用户文字当作翻译键。
2. `Start(SetLocale)` 校验本次语言、时区、时制补丁，完整发布后发模块通知。当前前台在主线程安全点更新，下次获得焦点的应用先重读。数字、字符串 ID 和时间戳是原始数据，不以翻译后的内容作为状态或文件索引。
3. 桌面以后只消费系统语言。检查[应用返回桌面时的选择清理](../../../utils/pgs_lvgl_base.c)，避免用陈旧的整份菜单 JSON 覆盖新语言。旧应用继续读自己的私有值；不通过反复双写来假装完全兼容。
4. 切换时保留焦点、滚动位置和未提交草稿；输入密码或危险确认中暂缓重新布局，不能重建控件触发提交。检查 536×240 的中英文长文案、缺字、宽度和截断，尤其是重置、忘记、配对和升级模式的默认取消按钮。
5. 首版建议先让受管应用使用显式时区对象，不在多线程进程中反复改全局时区环境；可参考 [GTimeZone](https://docs.gtk.org/glib/ctor.TimeZone.new_identifier.html) 与 [GDateTime 时区转换](https://docs.gtk.org/glib/method.DateTime.to_timezone.html)。如需全系统本地时间一致，另核对根文件系统可写性、`/etc/localtime`、`/etc/timezone`、[进程时区缓存](https://man7.org/linux/man-pages/man3/tzset.3.html)与重启恢复；未验证时不宣称系统范围切换成功。

## 固定时刻验算

以 UTC `2026-12-31 15:30:00` 为同一时刻，以下只校验转换和格式，不需要在主机或板子上修改时钟。

| 时区 | 24 小时制 | 英文 12 小时制 |
| --- | --- | --- |
| Etc/UTC | 2026-12-31 15:30 | 03:30 PM |
| Asia/Shanghai | 2026-12-31 23:30 | 11:30 PM |
| Asia/Tokyo | 2027-01-01 00:30 | 12:30 AM |

## 用目标时区文件复核

以下仅依赖主机 Python 3.9+ 和配套 SDK 目标树。逐项核对表中的两种时制，并加测午夜与正午；显式检查结果，不依赖可能被 Python 优化模式关闭的断言。它不验证 RTC、网络校时、界面翻译或应用热更新。

```sh
# EScreen 仓库根目录；使用 SDK 的时区数据，不调用设置系统时间的接口
python3 - <<'PY'
from datetime import datetime, timezone
from pathlib import Path
from zoneinfo import ZoneInfo
root = Path("../sdk/output/buildroot/target/usr/share/zoneinfo")
at = datetime(2026, 12, 31, 15, 30, tzinfo=timezone.utc)

def check(key, instant, expected, expected_12h):
    with (root / key).open("rb") as f:
        local = instant.astimezone(ZoneInfo.from_file(f, key))
    suffix = "AM" if local.hour < 12 else "PM"
    clock = f"{local.hour % 12 or 12:02d}:{local.minute:02d} {suffix}"
    if (local.strftime("%Y-%m-%d %H:%M"), clock) != (expected, expected_12h):
        raise SystemExit(f"Mismatch: {key} {local.isoformat()} {clock}")
    print(key, local.isoformat(), clock)

check("Etc/UTC", at, "2026-12-31 15:30", "03:30 PM")
check("Asia/Shanghai", at, "2026-12-31 23:30", "11:30 PM")
check("Asia/Tokyo", at, "2027-01-01 00:30", "12:30 AM")
check("Etc/UTC", at.replace(hour=0, minute=0), "2026-12-31 00:00", "12:00 AM")
check("Etc/UTC", at.replace(hour=12, minute=0), "2026-12-31 12:00", "12:00 PM")
PY
```
