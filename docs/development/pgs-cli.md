# 编译端 PGS CLI：从构建到核对接板设备

[命令入口](../../tools/escreen) · [交叉环境](../../env.sh) · [构建](../build.md) · [应用包](../packages.md)

这是 Linux 编译端的开发工具，不是板端安装程序。使用 Python 3.10+。在 EScreen 工程目录直接运行 `tools/escreen`；已执行 `source env.sh` 时，可把下文的 `tools/escreen` 换成 `pgs`。原有 `pgs <应用>`、`pgs clean <应用>` 和 `pgs install DESTDIR=…` 仍走 Make。**本机的 install 不是向远端屏幕安装应用。**

## 校验和格式化应用（CLI 0.6.0）

无需 SDK、设备或签名。Linux 直接使用 `tools/escreen`；已加载交叉环境时可改用 `pgs`。图标校验需要系统 Python 的 Pillow（Ubuntu 包 `python3-pil`）；格式化使用 clang-format 14，可用 `CLANG_FORMAT` 指定路径。

```bash
tools/escreen check                        # 默认所有应用，含示例和模板
tools/escreen check keyboard template --json
tools/escreen check --all                  # 检查跨应用排序冲突
tools/escreen format --check               # 默认只读，CI 使用此模式
tools/escreen format keyboard --write      # 只格式化指定应用
tools/escreen check keyboard --root "$STAGE" # 额外对照该应用的干净 ARM DESTDIR
```

`check` 不执行应用或构建脚本。它检查目录、双语元数据、运行库版本、图标解码、JSON、配置模板、已知资源引用和所选应用间的序号。源码不手填 soname。使用归档 core 时以 `--root` 核实已构建的依赖。只传目标应用 ID；不传 ID 时，安装树也需包含所有源码应用。对于只打包应用、不含库和共享字体的精简目录，请先准备完整暂存树。

JSON 输出保留 `status/errors/result/artifacts`；失败返回 2，文件问题报告 `code/app/path/hint`。例如 `APP-06` 指向不会安装的文件，`APP-09` 和 `APP-10` 是排版差异。完整编号、自动检查边界和手工验收见[应用规则](../../apps/AGENTS.md)。不要把 `assets/` 里的文件当作已安装资源。

## 先分清三种检查

```bash
tools/escreen --version
tools/escreen capabilities --json
tools/escreen doctor --device --json
```

- `capabilities` 是离线接口声明，版本独立于应用和 core。只运行设备诊断不需要本地 USB，也不需要构建完整 SDK。
- `doctor --device` 只检查编译主机：相邻 Buildroot SDK、ARM hard-float 编译器、sysroot、CMake 及项目依赖。它不安装依赖、不探测实板。没有 SDK 时返回 `SDK_MISSING`，不影响使用已有客户端核对设备。
- `device status` 验证一次已批准的设备入口、接板电脑和 ADB 绑定。不会取文件、打开 Shell 或消耗内核版本查询。型号是预期档案，不是对实物的鉴定。

## 使用本机或 Windows 的键盘

**推荐：只在接键盘的电脑上安装 BoardDuet。** 选择直连 Linux 编译机并核对账户，批准后从工作台复制本次临时入口。VS Code 内置 Copilot 在该账户的可信工程根目录使用 `python3 -I -B "$ENTRY" device status --json`。入口已绑定站点、授权、板卡和会话，不必再传这些参数。断线、过期、换绑后请重新核对并复制。下面保留双工作台和显式参数的用法。

**CLI 0.4.0 起支持 BoardDuet 组合授权。** 新申请默认选中 `full`（完全接管），须先由接板人批准。`full` 和 `ask`（每次询问）可用同一 `TARGET` 查询版本、收发文件、截图、部署应用，不必重复申请或更换账户。前者对已请求的操作直接执行，后者对每条设备命令、每笔传输、截图和部署逐次确认。设备状态、部署列表、预检和回执可直接查询。授权可在接板端切换，以本次 `device status` 的 `scope`、`can_*` 和客户端能力为准；旧单项授权不升级。

1. 在接键盘的电脑开启 VIA 的 USB HUB，检测并绑定 ESCREEN 1.91‘。Windows 接板时，先连 Linux 工作台，再在「本机程序授权」开启受限通道；不要为这一步开放高权限工作台共享。Linux 同时接板和编译时无需 SSH。
2. 在接板端批准独立 Linux 程序账户的申请。使用「复制给 AI」提供的站点、入口和板卡别名。程序账户不能读取工作台管理凭据，也不应直接访问 USB、串口或 ADB 服务。仅切换系统账户不会隔离本机回环网络。
3. 在该账户使用新版 BoardDuet 单文件客户端。默认依次查找 PATH 和 `~/.local/bin/rkctl-remote`。若版本不兼容，可从授权窗口下载新版脚本，设置 `PGS_RKCTL_REMOTE` 为可信 Python 文件的绝对路径，不覆盖原配对。

```bash
read -r -p '编译端看到的完整站点 ID：' STATION
read -r -p '程序入口 UID:ID：' HANDLE
read -r -p '接板端的板卡别名：' BOARD
TARGET=(--station "$STATION" --program "$HANDLE" --board "$BOARD" --session build-a)
tools/escreen device status "${TARGET[@]}" --json
```

`--station` 是核对条件，不是转发指令。在编译端，`local` 表示 Linux 自己；Windows 上的「本机」对应 Linux 看到的完整 `program-…`，已开放工作台共享时也可能为 `shared-…`。不要用电脑名或相同的板卡别名推断目标。编译端管理员可运行 BoardDuet 的 `program targets` 核对。**不要给 rkctl-remote 传 --station。**

成功时检查 `result.station`、`system`、`board`、`program_id`、`scope` 与 `adb=online`。仅在确实需要且 `can_query_version=true` 时运行 `tools/escreen device version "${TARGET[@]}" --json`。`version` 单项权限只用一次；`full` 和 `ask` 可重复查询，后者每次最多等 40 秒确认。拒绝或超时不要自动重试。

## 键盘屏幕单次截图

使用 `full` 直接取图，或使用 `ask`、`screen` 每张确认。前面的 `TARGET` 必须来自这条授权，`device status` 需返回 `can_request_screen=true`。已有 `read`、`version` 或 `files` 授权都不能截图。缺少交叉编译 SDK 不影响运行截图命令。

- **只在 BoardDuet 网页预览**：独立账户在本工程保持运行 `rkctl-remote web serve --program "$HANDLE" --board="$BOARD" --project EScreen`。网页检查设备后再申请一张，逐次模式下接板人确认图片去向。网页保留会话使用 `--inline`，不自动写文件或发送给 AI。
- **明确授权编译程序 / Agent 保存**：在编译账户下执行以下命令，请接板人核对请求号。最长等待 120 秒。不要打印像素数据、改用通用 Shell 或复用旧图。

```bash
REQUEST_ID=$(python3 -c 'import uuid; print(uuid.uuid4().hex)')
tools/escreen device screenshot "${TARGET[@]}" --request-id "$REQUEST_ID" \
  --out "./screen-$REQUEST_ID.png" --json
```

两种方式都由同一编译账户处理原始像素。接板端用固定 ADB 操作读取当前活动 DRM 单层全屏帧，需要板上已有 Python 3 和读取该帧的权限。CLI 核对申请、接收方、长度、摘要、像素格式及行跨度。[显示初始化](../../utils/pgs_lvgl_base.c)使用 `LV_DISPLAY_ROTATION_270`，实际扫描坐标为 `(239 - y, x)`。[截图转换](../../tools/escreen_cli/screenshot.py)从 240 × 536 线性 XR24 或 RG16 生成正向 536 × 240 RGB PNG。命令行仅在全部检查成功后创建新文件，不覆盖；结果见 `result.screenshot` 和 `artifacts`。不代表面板亮度或光学输出正常。

## 单应用构建与暂存

### 开发测试：番茄钟

[番茄钟](../../apps/pomodoro/README.md)是独立示例，不在默认固件中。在 BoardDuet 首页选择本工程，再选「番茄钟」启动模拟。左右选模式、↑ 设置、↓ 重置、确认键开始或暂停，Esc 打开返回面板。模拟图不能代替实机截图。

PGS CLI 0.5.0 支持按应用分开的开发签名：

```bash
tools/escreen dev-package pomodoro --out out-pomodoro-01 --json
```

也可通过支持 `build.progress` 的直连入口执行 `python3 -I -B "$ENTRY" build pomodoro --out out-pomodoro-01`，工作台会显示编译端报告。二选一，不重复打包。仅在首次构建时生成 Ed25519 私钥，保存在当前账户的 `~/.config/escreen/development/`，不要提交或发送。输出只包含带签名的应用、对应运行库、索引和公钥，返回完整公钥指纹。升级时提高应用版本并使用新的空目录，不切换该应用的密钥。

**打包不意味着信任。** 先通过独立可信来源核对完整指纹。新版包管理器可在单独的测试根中验证，以下操作不触碰正式设备：

```bash
TEST_ROOT="$(mktemp -d)"
mkdir -p "$TEST_ROOT/usr/lib/pgs/apps"
read -r -p '输入已独立核对的完整公钥指纹：' PIN
tools/pgs-pkg --root "$TEST_ROOT" source trust-dev pomodoro out-pomodoro-01/index.json --fingerprint "$PIN"
```

仅接受签名有效、只含指定应用的开发索引，不允许替换桌面。真实设备需要所有者单独确认来源及原生代码风险；不要自行省略测试根参数。精确指针需配套运行库；普通安装不会替换已有同名 core。

### 已有签名来源

在**可信构建环境**中，用已有的独立测试源密钥签名。不要使用正式密钥做测试，也不要把签名私钥交给受限程序账户。

```bash
tools/escreen package template --source lab --key "$LAB_KEY" --out dist/template-test --json
```

默认复用[单应用构建和打包脚本](../../tools/package-release.sh)，使用临时构建和安装目录，不写 SDK 的 target 或现有增量构建目录。已有 ARM 安装树时加 `--root "$STAGE"`，直接复用 [pgs_pack.py](../../tools/pgs_pack.py)。只接受新目录或空目录，返回单应用、对应运行库、索引和公钥的文件名、长度与摘要。此命令不发布、不安装。

在**独立程序账户**中，使用 `full`、`ask` 或 `files` 授权和**独立核对过**的公钥。不要自动信任随包附带的公钥。示例请求号仅供演示，每笔新操作都要换成新的唯一值，并保留原值用于查询：

```bash
tools/escreen device stage "$APP_FILE" --public-key "$TRUSTED_PUB" "${TARGET[@]}" \
  --request-id test-stage-01 --json
tools/escreen device receipt "${TARGET[@]}" --request-id test-stage-01 --json
tools/escreen device fetch result.bin --out ./received.bin "${TARGET[@]}" \
  --request-id test-read-01 --max-bytes 2097152 --json
```

- `stage` 使用[板端包管理器的离线检查逻辑](../../tools/pgs_pkg/local.py)，只对私有快照验签并发送同一份字节。只暂存一个带内嵌签名的应用包到设备交换目录，文件名为 `<sha256>.pgsapp`。不传运行库、不改变信任根、不调用设备安装；运行库可用性及设备侧策略仍须由真正的 `pgs-pkg` 核对。
- `fetch` 只取回 `/tmp/boardduet/` 中已有的单个文件，不采集屏幕。只填写文件名。结果经过长度和 SHA-256 校验才发布到新的本机文件。文件交换不覆盖已有目标。
- `full` 自动批准，两种逐次授权由接板人逐笔确认。默认等待 120 秒，可用 `--timeout 1…300` 调整。只提交申请加 `--submit-only`；状态为 `approved` 后，使用完全相同的参数及请求号去掉此选项开始传输。未收到写入结果时，只查 `receipt`，不要更换请求号或重发。授权失效后由接板人按原号查询。

## 单应用部署

需要支持 `deploy=1` 的独立程序客户端、两端新版工作台、提供 `pgs-pkg deploy` 的设备固件。启动还需配套菜单。仅更新工作台并不会升级固件。安装时请先用 `full`、`ask` 或 `files` 暂存应用；设备需要但尚未安装或缓存的配套运行库也应单独获准传输，文件名要与签名清单一致。不要让接板人自动信任随包附带的公钥。

`full` 和 `ask` 沿用现有 `TARGET`。如果只有文件单项权限，换用 `deploy` 授权重设 `TARGET`。用户只在网页操作时保持项目接入，由网页提交；用户要求程序代为提交时，按下面的顺序执行。

```bash
TARGET=(--station "$STATION" --program "$HANDLE" --board "$BOARD" --session build-a)
tools/escreen device deploy-list "${TARGET[@]}" --json
# 选择 result.deployment.items 中的一项，把完整 pick 原样保存在 PICK
tools/escreen device deploy-plan "${TARGET[@]}" --pick "$PICK" --json
REQUEST_ID=$(python3 -c 'import uuid; print(uuid.uuid4().hex)')
tools/escreen device deploy "${TARGET[@]}" --pick "$PICK" --request-id "$REQUEST_ID" --json
tools/escreen device deploy-receipt "${TARGET[@]}" --request-id "$REQUEST_ID" --json
```

- `install:<sha256>` 只处理设备交换目录内同摘要的内嵌签名包。使用设备已启用的软件源和应用范围，检查平台、精确运行库、空间及版本。相同版本不同内容拒绝覆盖。设备锁内重新核对方案，复用现有[安装器](../../tools/pgs_pkg/install.py)进行解包、ELF 校验、原子切换与备份，安装后不自动启动。
- `rollback:<应用 ID>` 仅切换回设备上的上一个版本。核对回滚目录、当前目录和运行库。降级或覆盖回滚备份属于风险操作；不会回滚用户数据。
- `launch:<应用 ID>` 只对已安装的应用发起前台交接，不支持菜单自身。由[设备菜单](../../apps/menu/src/launch.c)的本机 Unix 套接字接收限时请求，核对本机身份和已安装的可执行文件，再通过已有会话 D-Bus 激活应用。没有配套菜单时停止，不直接在 ADB 会话执行应用。[设备端](../../tools/pgs_pkg/launch.py)核对进程可执行文件与显示设备，`running` 不是像素、亮度或长期稳定性证明。

列表和预检不提交申请。设备在预检时直接读取已验签的 ZIP，不解压到安装目录；检查包内清单、启动入口、模板、ARM ELF 依赖和待安装运行库的 SONAME。签名有效但内容不符的候选不会进入审批。

`device deploy` 在 `full` 下预检通过即执行，包含降级、覆盖备份和设备已信任的非官方来源。只查看方案用 `device deploy-plan`。`ask` 和 `deploy` 单项授权由接板人逐次确认；`result.deployment.state` 为 `pending` 时不能判断成功。只有 `succeeded` 才可核对 `verified=installed` 或 `running`。CLI 对缺失字段、应用不匹配或互相矛盾的执行结果返回 `BAD_REPLY`。查询仍使用原授权和会话；中断、超时或 `unknown` 只查原请求，不换号重发。不要用文件回执推断安装结果。

## 机器接口与错误

加 `--json` 时标准输出为单个对象，包含 `v=1`、`cli=escreen`、`version`、`status`、`errors`、`result`、`artifacts`。成功退出 0，输入、环境、授权或协议错误退出 2，用户中断退出 130。失败时查看 `errors[0].code` 和 `hint`。查询或提交成功不等于传输成功，须核对 `result.transfer.state`；`succeeded` 也不代表应用已安装。

| 情况 | 下一步 |
| --- | --- |
| `CLIENT_MISSING` / `CLIENT_INCOMPATIBLE` | 检查指定的单文件脚本及离线能力，不重配 |
| `WORKSTATION_INCOMPATIBLE` / `BAD_REPLY` | 核对两端版本及回执，不降级到其他入口 |
| `WRONG_STATION` / `WRONG_BOARD` / `WRONG_GRANT` | 核对原申请的站点、别名和接收账户 |
| `ADB_OFFLINE` / `NOT_BOUND` | 在接板端检查键盘连接、USB HUB 与绑定 |
| `SCREEN_REJECTED` / `SCREEN_EXPIRED` | 本次请求结束，不自动重试 |
| `FRAME_BUSY` / `FRAME_LAYERS` | 等待显示切换结束，确认仅有一个全屏图层 |
| `FRAME_PERMISSION` / `FRAME_UNAVAILABLE` | 核对固件、显示状态和设备读取权限，不提权 |
| `BAD_PACKAGE` / `OUTPUT_EXISTS` | 核对签名来源或另选新输出，不覆盖原文件 |
| `PKG_UNAVAILABLE` / `MENU_REQUIRED` | 核对设备包管理器及桌面版本，启动前返回桌面 |
| `UNTRUSTED_SOURCE` / `MISSING_RUNTIME` | 核对设备已有来源及签名绑定的精确运行库，不传新密钥 |
| `VERSION_CONFLICT` / `PLAN_CHANGED` | 核对版本及实际目录，重新预检，不用旧批准 |
| `RESULT_UNKNOWN` / `TIMEOUT` | 保留原请求号，查回执和实物，不自动重放 |

本仓库离线测试：`python3 -B -m unittest -v tools.tests.test_escreen_cli tools.tests.test_screenshot tools.tests.test_deployment`。跨仓联调见配套 BoardDuet 的贡献指南。单次截图与单应用部署已用合成帧和隔离目录测试，仍需配套固件和实板验收。
