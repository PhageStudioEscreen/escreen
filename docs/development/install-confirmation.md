# Setting 交接：只提交用户刚确认的安装方案

适用设备端 [pgs-pkg](../../tools/pgs-pkg) 的 `install`、`upgrade`、`install-local`。Setting 两条路径已接入。不改变 BoardDuet 的 deploy 协议，不新增信任，不要求常驻服务。

## 1. 调用顺序

1. 先取软件源的 `updates.json → offers` 或 `scan-local` 的候选。它们是显示提示，**不是用户已确认的方案**。列表不计算每个候选的目录摘要。
2. 用户点选一个候选后，在后台向同一安装命令传 `--plan --expect 包摘要`。软件源必须明确 ID、`--source`、`--version`；本地用 `--inbox -- 文件名`。此次不安装、不下载。预检和写入都使用原包锁；首次可能创建缓存目录和锁文件。
3. 只接受成功进程的单个 JSON 对象，要求 `v=1`、`ok=true`、`result.state_token` 有效，且目标、现状、操作类型和风险与选择相符。**用这个结果显示确认页，默认取消。** 不要在用户确认后生成新令牌。旧工具、不识别的风险、缺字段或无法确认当前槽位时禁止写入。
4. 确认后用原命令、原目标和原 `--expect`，把 `--plan` 换成 `--expect-state 原令牌`。非官方或降级仍须相应确认参数。软件源允许先 download，写入时使用 `--offline`；本地始终离线。不允许失败后去掉参数重发。
5. 提交一次即消费 UI 中的方案。校验写入回执后重新读取 inventory 和安装来源记录。失败、超时、输出损坏也要重新读取，不能靠日志、版本字符串或缓存推断成功。离页、取消、切换目标、仅下载均丢弃方案。令牌是状态摘要，不是凭据、签名、一次性随机数或有期限的服务端会话。

## 2. 两条调用示例

以下是主机 Bash + jq 的隔离测试示例。先将 ROOT 指向**已准备好的临时设备根**，其中只启用临时签名 lab 源，已有 clock 0.9.0-dev、配套库、lab 0.1.3 和收件箱中的 0.1.4。示例只演示正常路径；真实客户端按第 4 节处理失败。Setting 使用独立 argv 及 cJSON，不依赖 shell 或 jq。

```bash
set -euo pipefail
: "${ROOT:?请指定临时设备根}"
ROOT=$(realpath -e "$ROOT")
[[ "$ROOT" != / && -d "$ROOT/usr/lib/pgs/apps" ]]
pkg=(tools/pgs-pkg --root "$ROOT")

# 只显示待确认内容，不记录令牌。仅在展示并确认本次风险后才允许继续。
review_install() {
    jq -e '.v == 1 and .ok == true and (.result.state_token | test("^[0-9a-f]{64}$"))' <<<"$1" >/dev/null
    jq '.result | del(.state_token)' <<<"$1"
    read -r -p '核对目标、来源和覆盖风险，确认请输入 yes：' answer
    [[ "$answer" == yes ]]
}
```

### 软件源

```bash
"${pkg[@]}" refresh
digest=$(jq -er '.offers[] | select(.id=="clock" and .source=="lab" and .version=="0.1.3") | .sha256' \
    "$ROOT/userdata/pgs/cache/updates.json")
selection=(clock --source lab --version 0.1.3 --expect "$digest")
cmd=upgrade   # 没有活动应用时改用 install，预检与执行必须用同一个命令
plan=$("${pkg[@]}" "$cmd" "${selection[@]}" --offline --plan)
review_install "$plan"
token=$(jq -er '.result.state_token' <<<"$plan")
"${pkg[@]}" download "${selection[@]}"
printf '%s\n' '{"action":"inventory"}' | "${pkg[@]}" deploy
"${pkg[@]}" "$cmd" "${selection[@]}" --offline --allow-unofficial --expect-state "$token"
printf '%s\n' '{"action":"inventory"}' | "${pkg[@]}" deploy
```

只下载时在 download 后结束；再次选择安装要重新预检。预检只核对已签名目录与设备状态，不代表包已下载或 ELF 已通过检查。受约束的命令行写入也支持省略 `--offline` 按需下载；Setting 不这样做。

### 本地包

```bash
file='Clock package.pgsapp'
digest=$("${pkg[@]}" scan-local | jq -er --arg file "$file" '.[] | select(.file==$file and .status=="ready") | .sha256')
selection=(install-local --inbox --expect "$digest")
plan=$("${pkg[@]}" "${selection[@]}" --plan -- "$file")
review_install "$plan"
token=$(jq -er '.result.state_token' <<<"$plan")
printf '%s\n' '{"action":"inventory"}' | "${pkg[@]}" deploy
"${pkg[@]}" "${selection[@]}" --allow-unofficial --expect-state "$token" -- "$file"
printf '%s\n' '{"action":"inventory"}' | "${pkg[@]}" deploy
```

文件名保持为单个参数；不拼接 shell。两例中若 `older=true`，必须单独核对降级，确认后在提交时加 `--allow-downgrade`，本地参数放在 `--` 之前。官方包无需 `--allow-unofficial`。

## 3. JSON 契约与锁内边界

新增两项互斥参数自动启用 JSON，stdout 只有一份结果。退出 0 为 `{"v":1,"ok":true,"result":{...}}`。预检没有 verified；成功写入返回同一份预检字段及 verified。

| result 字段 | 解释 |
|---|---|
| command、id、version、source、sha256、publisher | 原命令、应用、目标版本、签名源 ID、包 SHA-256、已信任发布者公钥完整指纹 |
| installed、installed_source | 当前活动版本和来源；均为空串表示未安装。不是 offers 的 current 布尔值 |
| backup_only、backup_current | 前者为布尔值。仅备份时才有后者，空串表示首次保存，否则将替换此正式版 |
| original | 受保护或即将保护的正式版 {version,source}，没有则 null。原版可能仍在普通回滚位置 |
| core、install_runtime | 精确 SONAME、是否需要安装共享库，不是下载缓存命中标志 |
| older、risks | 备份按原备份比较。风险为 unofficial、downgrade、replace_release、replace_previous 的适用子集。未知或重复风险不接受 |
| state_token | 64 位小写十六进制不透明值，调用方原样带回。不能用 sha256 或 deploy.token 替代 |
| verified | installed：已安装活动包。backed_up：只写正式备份，活动开发版不变，不能自动启动 |

[实现](../../tools/pgs_pkg/install_plan.py)在 [Client.locked](../../tools/pgs_pkg/client.py) 内重新验签、检查来源启用及授权范围、解析同一目标，复用 [安装目标、目录摘要和安装器](../../tools/pgs_pkg/install.py) 与 [原版验证](../../tools/pgs_pkg/deployment.py)。绑定选中的条目、摘要、公钥、来源、文件位置、活动树、系统属性、服务链接、原版位置及内容、会被覆盖的回滚槽、相关运行库和风险。已安装与未安装、同版本不同内容、首次保存与替换均可区分。锁覆盖最终比较、包预检、安装和回读；其他合作写入者无法插入。

不绑定目录中其他候选、缓存命中、剩余空间数值和仅备份时不使用的开发回滚副本。空间、包字节、运行库和签名仍须实际可用。下载或校验不会让令牌失效；另一应用若改变了本次所需的共享库槽，则属于相关变化。令牌只比较实际状态，不防绕过包锁直接修改文件的外部进程。

## 4. 失败、安全降级与兼容

业务拒绝退出 2，示例：`{"v":1,"ok":false,"code":"PLAN_CHANGED"}`。参数语法错误、旧版本、进程崩溃或通信断开可能没有 JSON。

| code | 客户端动作 |
|---|---|
| PLAN_CHANGED、ALREADY_INSTALLED、NOT_INSTALLED、VERSION_CONFLICT | 丢弃确认，重新读清单或扫描，向用户展示新状态，不自动重试 |
| DEVICE_BUSY | 未取得锁，提示稍后刷新 |
| RESULT_UNKNOWN | 已进入写入但不能证实结果。只查状态，不重发；写入阶段无回执、回执矛盾或超时也按此处理 |
| BAD_PACKAGE、BAD_SERVICE | 包内容、缓存或服务入口异常，停止安装 |
| BAD_ORIGINAL | 正式版备份或其校验记录异常，保留现场，不覆盖或清理 |
| MISSING_RUNTIME | 补齐匹配的库或核对现有库，重新预检 |
| NO_SPACE | 空间不足，用户处理空间后重新预检 |
| UNTRUSTED_SOURCE | 来源停用、签名验证或范围不通过；不得自动信任 |
| CONFIRM_REQUIRED、BAD_SELECTION | 风险确认不完整或参数不合法，检查调用和选择，不补参数重发 |
| DOWNLOAD_FAILED | 按需下载失败，核对网络；下载完成不等于安装成功 |

旧消费者不加新参数仍使用传统文字输出，单独 `--expect` **只固定目标包，不保护原状态**。临时 `--key` 仅供传统手工操作；受约束安装只用设备已启用的信任。新 Setting 以预检成功的完整响应探测能力，不用版本号猜测。旧固件不能预检时禁用安装并提示更新包管理器，不用去掉约束的旧命令。要同步部署设备命令和整个 Python 模块目录，不能只换 Setting。回退时保留新 Setting 的拒绝策略，不能依靠旧版界面防止并发写入。

原 deploy 接口的 pick、token、accept 和 installed / backed_up / restored / removed / running 不变。传统命令的新模式没有工作台请求号或持久回执，不用于回滚、卸载、恢复、启动。

## 5. Setting 接入与验收

- [选择与确认](../../apps/setting/src/menus/apps/page.c) → [参数与回执](../../apps/setting/src/backend/common/install_confirm.c) → [后台进程](../../apps/setting/src/backend/common/package_run.c) → [结果回读](../../apps/setting/src/menus/apps/transaction/controller.c)。保留下载前后的原令牌，inventory 不发新令牌。普通安装核对活动包来源和摘要；备份核对活动版本、来源和摘要不变，original 的来源、版本与已验包的回执匹配。
- 分支 `feat/setting-package-management` 基于 [#24](https://github.com/PhageStudioEscreen/escreen/pull/24) 合并后的 `399d370`：`8c9a359` 接口、`6d4273d` 测试、`3b80fc4` 应用管理、`7027281` 确认页与回读联调。
- 在工程根运行 `python3 -B -m unittest -v tools.tests.test_install_plan tools.tests.test_deployment tools.tests.test_development tools.tests.test_escreen_cli`。主线加修复的隔离工作树通过 68 项，其中[确认专项](../../tools/tests/test_install_plan.py) 16 项。独立 PR 分支主机测试 92 项（含另行启用的 2 项模拟测试）、Setting 无屏 ASan/UBSan 21 项、三组 ARM 包回归和 ARM 暂存树检查通过。536×240 模拟交互在原集成工作区验证。详见 [Setting 验证记录](../../apps/setting/docs/DONE.md)。
- 使用临时签名、临时源和隔离设备根。未测真实设备、真实官方在线源、断电及实机升级。未改官方密钥或签名策略。
