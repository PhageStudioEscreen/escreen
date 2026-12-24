# 首批配置

[八阶段计划](../README.md) · [第一阶段：系统服务与配置](README.md) · [下一节：迁移、保存与重置](storage.md)

## 文件与所有权

以下是**设备路径**，不是开发机上的写入位置。服务不接受客户端指定的目录、文件名或 shell 命令。

| 路径 | 来源与用途 |
| --- | --- |
| `/etc/pgs/defaults.json` | 固件只读模板。包含 `schema_version` 和下面的三组偏好，**没有** `revision`。基于[现有模板](../../../apps/setting/resources/defaults.json)补齐两个定时字段，由构建生成并验证，不维护两份手抄默认值。 |
| `/etc/pgs/hardware.json` | 固件只读规则，来源为[硬件配置](../../../apps/setting/resources/config.json)。配合设备树机型决定电池类型及麦克风排除项，不能通过偏好更新。 |
| `/userdata/pgs/system/settings.json` | 系统偏好主文件。只由 `pgs-settingsd` 管理；客户端读快照，不直接读写文件。 |
| `/userdata/pgs/system/settings.bak` | 上一次普通保存前的有效主文件，格式相同。首次初始化及重置后允许不存在。 |
| `/userdata/pgs/system/initialized` | 首次初始化标记。用内容为 `1` 的普通文件表示已完成初始化，不存偏好；用来区分新设备与主备丢失，避免重新导入旧值。 |
| `/userdata/pgs/apps/setting/config.json` | [现有清单](../../../apps/setting/base/info.json)对应的私有配置。服务只在首次导入时读，不负责创建或删除。PC 模拟器仍用自己的测试目录。 |

应用、运行库和固件版本不决定配置版本。服务在无旧偏好的新设备上生成的主文件如下：

```json
{
  "schema_version": 1,
  "revision": 1,
  "display": {
    "brightness": 65,
    "dim_brightness": 20,
    "dim_timeout": 30,
    "off_timeout": 300
  },
  "sound": {
    "volume": 45,
    "muted": false,
    "key_tones": false,
    "prompt_tones": true
  },
  "battery": {
    "warning_percent": 20,
    "saver": false
  }
}
```

## 字段和界面转换

磁盘用嵌套对象，总线用下表的点分键。数值为无符号整数（D-Bus `u`），布尔值为 `b`。第二列对应[当前后端键](../../../apps/setting/src/backend/settings_backend.h)，枚举编号不是协议的一部分。

| 键 | 模型键 | 类型与规则 |
| --- | --- | --- |
| `display.brightness` | `KEY_DISPLAY_BRIGHTNESS` | `u`，5–100%，步长 5。变更主亮度时同时提交变暗亮度。 |
| `display.dim_brightness` | `KEY_DISPLAY_DIM_LEVEL` | `u`，1 至 `floor(brightness × 0.6)`，步长 1。可单独调整。 |
| `display.dim_timeout` | `KEY_DISPLAY_DIM` | `u`，[变暗时间](../../../apps/setting/src/menus/display/dim/option.h)：0、15、20、25、30、45、60、120、180 秒。 |
| `display.off_timeout` | `KEY_DISPLAY_TIMEOUT` | `u`，[息屏时间](../../../apps/setting/src/menus/display/timeout/option.h)：0、180、300、600、900、1800 秒。 |
| `sound.volume` | `KEY_SOUND_VOLUME` | `u`，0–100%，步长 5。音量为 0 不自动静音。 |
| `sound.muted` | `KEY_SOUND_MUTE` | `b`，静音不清空音量。 |
| `sound.key_tones` | `KEY_SOUND_KEYS` | `b`，按键音。 |
| `sound.prompt_tones` | `KEY_SOUND_SYSTEM` | `b`，系统提示音，与按键音独立。 |
| `battery.warning_percent` | `KEY_BATTERY_WARNING` | `u`，0、10、20、30，0 关闭。界面档位 0–3 对应百分比，不直接存档位。 |
| `battery.saver` | `KEY_BATTERY_SAVER` | `b`，只保存省电偏好。共享版两项保留但禁止通过 `Apply` 修改。 |

**三个容易出错的边界：**

- **时间**：界面的 `number` 只有 8 位。客户端查表双向转换，下标 1 的息屏时间是 300 秒，不能把 300 或 1800 强转为 8 位。两项均非零时变暗必须早于息屏；0 表示永不。按补丁合并后的结果校验，不依赖键的排列顺序。
- **亮度**：沿用[比例算法](../../../apps/setting/src/backend/display_config.h)。连续调节以最近一次明确设置的比例为基准，同一会话内 65/20 → 5/2 → 65/20，不能用每次回执的舍入值重算。重新加载或其他客户端改变亮度对时，以读回的两值建立新基准。
- **版本**：`schema_version = 1`；`revision` 从 1 开始，每次有效提交加 1，0 只表示没有有效持久化版本。按 `uint32_t` 校验，不能用 cJSON 的有符号 `valueint` 截断；达到上限转为只读，不回绕。固件模板不接受运行时修订号。版本、能力、实时读数和凭据均不允许出现在修改补丁中。
