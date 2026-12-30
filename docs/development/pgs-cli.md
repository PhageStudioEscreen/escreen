# 编译端 PGS CLI：从构建到核对接板设备

[命令入口](../../tools/escreen) · [交叉环境](../../env.sh) · [构建](../build.md) · [应用包](../packages.md)

这是 Linux 编译端的开发工具，不是板端安装程序。使用 Python 3.10+。在 EScreen 工程目录直接运行 `tools/escreen`；已执行 `source env.sh` 时，可把下文的 `tools/escreen` 换成 `pgs`。原有 `pgs <应用>`、`pgs clean <应用>` 和 `pgs install DESTDIR=…` 仍走 Make。**本机的 install 不是向远端屏幕安装应用。**

## 校验应用

无需 SDK、设备或签名。Linux 直接使用 `tools/escreen`；已加载交叉环境时可改用 `pgs`。图标校验需要系统 Python 的 Pillow（Ubuntu 包 `python3-pil`）。校验不需要 clang-format、Node.js 或 Prettier，不会重写文件。

```bash
tools/escreen check                        # 默认所有应用，含示例和模板
tools/escreen check keyboard template --json
tools/escreen check --all                  # 检查跨应用排序冲突
tools/escreen check keyboard --root "$STAGE" # 额外对照该应用的干净 ARM DESTDIR
```

`check` 不执行应用或构建脚本。它检查目录、双语元数据、运行库版本、图标解码、JSON、配置模板、已知资源引用和所选应用间的序号。源码不手填 soname。使用归档 core 时以 `--root` 核实已构建的依赖。只传目标应用 ID；不传 ID 时，安装树也需包含所有源码应用。对于只打包应用、不含库和共享字体的精简目录，请先准备完整暂存树。

JSON 输出保留 `status/errors/result/artifacts`；失败返回 2，文件问题报告 `code/app/path/hint`。例如 `APP-06` 指向不会安装的文件。缩进、空格、换行等排版交给[独立的 CI 作业](../ci.md#本地复测)，不影响 PGS 校验结果。完整编号、自动检查边界和手工验收见[应用规则](../../apps/AGENTS.md)。不要把 `assets/` 里的文件当作已安装资源。

## 先分清三种检查

```bash
tools/escreen --version
tools/escreen capabilities --json
tools/escreen doctor --device --json
```

- `capabilities` 是离线接口声明，版本独立于应用和 core。只运行设备诊断不需要本地 USB，也不需要构建完整 SDK。
- `doctor --device` 只检查编译主机：相邻 Buildroot SDK、ARM hard-float 编译器、sysroot、CMake 及项目依赖。它不安装依赖、不探测实板。没有 SDK 时返回 `SDK_MISSING`，不影响使用已有客户端核对设备。
- `device status` 验证一次已批准的设备入口、接板电脑和 ADB 绑定。不会取文件、打开 Shell 或消耗内核版本查询。型号是预期档案，不是对实物的鉴定。

## 连接 BoardDuet

在接键盘的电脑上确认设备和授权，再从工作台复制本次直连入口。在可信工程根目录的 Linux 终端核对账户。将 `ENTRY` 设为工作台给出的本次临时脚本路径，或直接使用工作台提供的完整命令。

```bash
id -un
python3 -I -B "$ENTRY" hardware doctor --json
python3 -I -B "$ENTRY" device status --json
```

先看 `hardware doctor` 的连接、授权和目标，再看 `device status` 的 `scope`、`can_*` 与 `adb` 状态。入口已绑定站点、授权、板卡和会话，不要补传参数。断线、过期或目标变化时停止，不回退到原配对或本机 ADB。

- `full`（完全接管）：在授权范围内直接执行。只想看安装方案时用 `deploy-plan`，不要提交 `deploy`。
- `ask`（每次询问）：由接板人逐次确认命令、传输、截图和部署。设备状态、部署列表、预检和回执可直接查询。
- 单项授权只允许对应操作。拒绝、权限不足或结果未知时不要换入口重试。

### 显式参数模式

仅适用于已配置独立程序账户和客户端、**没有使用直连临时入口**的环境。使用编译端看到的完整站点 ID、已批准的程序入口和板卡别名。`--station` 用于核对目标，不是转发指令；不要传给 `rkctl-remote`。客户端可通过 `PGS_RKCTL_REMOTE` 指定可信脚本，不覆盖原配对。

```bash
TARGET=(--station "$STATION" --program "$HANDLE" --board "$BOARD" --session build-a)
tools/escreen device status "${TARGET[@]}" --json
```

下文设备示例均用直连入口。显式模式将 `python3 -I -B "$ENTRY" device <操作>` 换成 `tools/escreen device <操作> "${TARGET[@]}"`，沿用同一授权与会话。核对 `result.station`、`system`、`board`、`program_id` 和权限。只在确有需要并允许时查询 `device version`；单项版本授权只能使用一次。

## 键盘屏幕单次截图

使用 `full` 直接取图，或在 `ask`、`screen` 下逐张确认。`device status` 需返回 `can_request_screen=true`。已有 `read`、`version` 或 `files` 授权都不能截图。缺少交叉编译 SDK 不影响运行截图命令。

- **只在 BoardDuet 网页预览**：通过当前会话申请截图；逐次模式下由接板人确认图片去向。网页预览不等于允许另存或发送给 AI。
- **明确授权编译程序 / Agent 保存**：在编译账户下执行以下命令，请接板人核对请求号。最长等待 120 秒。不要打印像素数据、改用通用 Shell 或复用旧图。

```bash
REQUEST_ID=$(python3 -c 'import uuid; print(uuid.uuid4().hex)')
python3 -I -B "$ENTRY" device screenshot --request-id "$REQUEST_ID" \
  --out "./screen-$REQUEST_ID.png" --json
```

两种方式都由同一编译账户处理原始像素。接板端用固定 ADB 操作读取当前活动 DRM 单层全屏帧，需要板上已有 Python 3 和读取该帧的权限。CLI 核对申请、接收方、长度、摘要、像素格式及行跨度。[显示初始化](../../utils/pgs_lvgl_base.c)使用 `LV_DISPLAY_ROTATION_270`，实际扫描坐标为 `(239 - y, x)`。[截图转换](../../tools/escreen_cli/screenshot.py)从 240 × 536 线性 XR24 或 RG16 生成正向 536 × 240 RGB PNG。命令行仅在全部检查成功后创建新文件，不覆盖；结果见 `result.screenshot` 和 `artifacts`。不代表面板亮度或光学输出正常。

## 单应用构建与暂存

### 开发测试：番茄钟

[番茄钟](../../apps/pomodoro/README.md)是独立示例，不在默认固件中。在 BoardDuet 首页选择本工程，再选「番茄钟」启动模拟。左右选模式、↑ 设置、↓ 重置、确认键开始或暂停，Esc 打开返回面板。模拟图不能代替实机截图。

使用当前开发账户的签名，输出目录必须是新目录或空目录：

```bash
tools/escreen dev-package pomodoro --out out-pomodoro-01 --json
```

也可通过支持 `build.progress` 的直连入口执行 `python3 -I -B "$ENTRY" build pomodoro --out out-pomodoro-01`，工作台会显示编译端报告。二选一，不重复打包。BoardDuet 首次配置可在打包之前调用 `tools/escreen developer-key --challenge <32位随机十六进制码> --prepare --json` 获取公钥和本次签名证明，核对后由接板人确认[开发者授权](../packages.md#开发者授权与迁移)。省略 `--prepare` 只核对已有密钥，不会在丢失时创建替代密钥。默认首次准备或打包在 `~/.config/escreen/development/developer-v1.key` 创建 Ed25519 私钥（目录 0700、文件 0600），同一 Linux 开发账户的不同应用复用它。不同开发者应使用不同账户；换机时安全迁移自己的开发身份，不要提交或发送私钥。不使用官方发布密钥，也不根据清单作者选密钥。输出为带签名的应用、对应运行库、索引和公钥。JSON 的 `identity` 表示所选身份，`scope` 只表示本次包包含的应用，不是设备授权范围。升级时提高应用版本并使用新的空目录。

**旧包迁移**：旧版 `~/.config/escreen/development/<应用 ID>.key` 不会删除、覆盖或自动升为共享身份。需要沿用原签名时，在主机 `dev-package` 命令加 `--legacy-app-key`，缺失会报错。默认模式切换后首次签名会改变，设备要重新核对新指纹；已签名的旧包不会随之改变。旧版板端只识别单应用授权，多应用授权需先更新板端包管理器，不是安装 setting 即可获得。

**打包不意味着信任。** 先通过独立可信来源核对完整指纹。可在独立的包管理测试根中验证，以下操作不触碰正式设备：

```bash
TEST_ROOT="$(mktemp -d)"
mkdir -p "$TEST_ROOT/usr/lib/pgs/apps"
read -r -p '输入已独立核对的完整公钥指纹：' PIN
tools/pgs-pkg --root "$TEST_ROOT" source trust-dev pomodoro out-pomodoro-01/index.json --fingerprint "$PIN"
```

默认只授权指定的非系统应用。若要一次授权该开发者的后续新应用，可加 `--allow-new`；允许更新指定内置应用须另加 `--system-app setting` 等明确 ID。参见[开发者授权与迁移](../packages.md#开发者授权与迁移)。真实设备需要所有者单独确认来源及原生代码风险；不要自行省略测试根参数。

### 已有签名来源

在**可信构建环境**中，用已有的独立测试源密钥签名。不要使用正式密钥做测试，也不要把签名私钥交给受限程序账户。

```bash
tools/escreen package template --source lab --key "$LAB_KEY" --out dist/template-test --json
```

默认复用[单应用构建和打包脚本](../../tools/package-release.sh)，使用临时构建和安装目录，不写 SDK 的 target 或现有增量构建目录。已有 ARM 安装树时加 `--root "$STAGE"`，直接复用 [pgs_pack.py](../../tools/pgs_pack.py)。只接受新目录或空目录，返回单应用、对应运行库、索引和公钥的文件名、长度与摘要。此命令不发布、不安装。

### 暂存与文件回执

只在有 `full`、`ask` 或 `files` 授权时使用。`APP_FILE` 是本次应用包，`TRUSTED_PUB` 是**独立核对过**的公钥，不自动信任随包附带的文件。每笔操作使用唯一请求号，并保留原号用于查询。

```bash
STAGE_ID=$(python3 -c 'import uuid; print(uuid.uuid4().hex)')
python3 -I -B "$ENTRY" device stage "$APP_FILE" --public-key "$TRUSTED_PUB" \
  --request-id "$STAGE_ID" --json
```

需要确认传输结果时，只查 `python3 -I -B "$ENTRY" device receipt --request-id "$STAGE_ID" --json`。不要重新生成请求号或重发应用包。

- `stage` 使用[板端包管理器的离线检查逻辑](../../tools/pgs_pkg/local.py)，只对私有快照验签并发送同一份字节。只暂存一个带内嵌签名的应用包到设备交换目录，文件名为 `<sha256>.pgsapp`。不传运行库、不改变信任根、不调用设备安装；运行库可用性及设备侧策略仍须由真正的 `pgs-pkg` 核对。
- `fetch` 只取回 `/tmp/boardduet/` 中已有的单个文件，不采集屏幕。只填写文件名。结果经过长度和 SHA-256 校验才发布到新的本机文件。文件交换不覆盖已有目标。
- `full` 直接执行，`ask` 和 `files` 由接板人逐笔确认。默认等待 120 秒，可用 `--timeout 1…300` 调整。只提交申请加 `--submit-only`；状态为 `approved` 后，使用完全相同的参数及请求号去掉此选项开始传输。未收到写入结果时，只查 `receipt`，不要更换请求号或重发。授权失效后由接板人按原号查询。

## 单应用部署

以下是工作台的 deploy 接口。Setting 在设备端从软件源或收件箱安装时，使用[单个安装候选的锁内确认](install-confirmation.md)。两者共享设备包锁与安装器，但令牌、入口和回执不能互换。

需要支持 `deploy=1` 的 BoardDuet 客户端和提供 `pgs-pkg deploy` 的设备固件。启动还需配套菜单。仅更新工作台并不会升级固件。安装时请先用 `full`、`ask` 或 `files` 暂存应用；设备需要但尚未安装或缓存的配套运行库也应单独获准传输，文件名要与签名清单一致。不要让接板人自动信任随包附带的公钥。

先列出候选，再把 `result.deployment.items` 中目标操作的完整 `pick` 原样赋给 `PICK`。以下两条命令只读，不安装：

```bash
python3 -I -B "$ENTRY" device deploy-list --json
python3 -I -B "$ENTRY" device deploy-plan --pick "$PICK" --json
```

**提交会执行操作。** 核对目标、来源、版本、依赖和回滚位，确认有相应授权后再提交。新增信任、降级或覆盖备份须先说明风险并确认。网页已提交时不能再从终端提交同一操作。

```bash
REQUEST_ID=$(python3 -c 'import uuid; print(uuid.uuid4().hex)')
python3 -I -B "$ENTRY" device deploy --pick "$PICK" --request-id "$REQUEST_ID" --json
```

查询结果使用 `python3 -I -B "$ENTRY" device deploy-receipt --request-id "$REQUEST_ID" --json`。安装和启动是两笔独立操作，分别选取候选、预检、生成请求号并核对回执。

- `restore:<应用 ID>` 只恢复该应用[最近保存的本机正式版](../packages.md#保留开发前的原版)。从 `deploy-list` 中核对已安装项的 `restore` 和 `original`，预检核对目标版本、来源和风险。恢复无需下载，若目标应用在前台会列出 `exit_app`。成功只认 `verified=restored`，不回退个人数据。没有原版备份时没有此操作。
- `uninstall:<应用 ID>` 仅使用已安装项的 `uninstall` 字段，不从暂存包或回滚项推断。预检标出 `remove_app` 或 `remove_system`，若需退出目标前台，还会标出 `exit_app`。核对两个槽位、服务注册、应用身份和前台进程后移除安装与回滚副本；保留用户数据、共享库及系统 ID 保护。桌面不能卸载。成功回执为 `verified=removed`，其中版本是已移除的版本。
- `install:<sha256>` 只处理设备交换目录内同摘要的内嵌签名包。使用设备已启用的软件源和应用范围，检查平台、精确运行库、空间及版本。正式版相同版本不同内容拒绝覆盖。同一开发者签名允许同号 `-dev` 应用迭代，仍需通过设备信任和安装预检。设备锁内重新核对方案，复用现有[安装器](../../tools/pgs_pkg/install.py)进行解包、ELF 校验、原子切换与备份，安装后不自动启动。
- 实机已是 `-dev` 时，同一应用的正式包方案应有 `backup_only=true`。此时 `current` 是实机开发版，`backup_current` 是将被替换的正式版（空串表示首次备份），`version` 是备份目标。替换已有备份会列出 `replace_release`，降级按备份版本判断。操作不退出应用，也不替换开发版回滚副本。核验 `verified=backed_up` 后结束，不要再启动或重试安装；只有主动恢复才切换版本。
- `rollback:<应用 ID>` 仅切换回设备上的上一个版本。核对回滚目录、当前目录和运行库。降级或覆盖回滚备份属于风险操作；不会回滚用户数据。
- `launch:<应用 ID>` 只对已安装的应用发起前台交接，不支持菜单自身。如果另一个应用持有屏幕，预检会将前台实例纳入本次方案摘要并列出 `switch_app` 风险。预检不会退出应用。执行时，设备重新核对前台实例，以 pidfd 向该应用发送一次 SIGTERM，让公共退出流程交还显示；未保存的进度可能丢失。等桌面真正接管显示后，再由[设备菜单](../../apps/menu/src/launch.c)的本机 Unix 套接字接收限时请求，核对本机身份和已安装的可执行文件，再通过已有会话 D-Bus 激活应用。没有配套菜单时停止，不直接在 ADB 会话执行应用。[设备端](../../tools/pgs_pkg/launch.py)核对进程可执行文件与显示设备，`running` 不是像素、亮度或长期稳定性证明。

### 开发版本和工作区对比

从源码执行 `dev-package`、BoardDuet 的 `build` 或 `device build-stage` 时，打包器在签名前给临时应用清单统一加一次 `-dev`，不会反写源码。显式传入 `--root` 时默认照原暂存树打包，若是测试包可同时指定 `--dev-version`。安装方案中的 `original` 是设备保留的非开发版，显式为空代表此前没有原版。不能仅凭发布者签名判断是否为开发版本。

新建或开始修改应用时，只在当前应用版本后加一次 `-dev`，例如 `0.1.1-dev`。不因读取、运行或排查改号。仅实际修改 pgs_core 时，才将 `cmake/pgs-runtime.cmake` 的 `PGS_CORE_VERSION` 和目标应用清单中的精确依赖同步为核心当前版本加 `-dev`。检查目标应用，其他固定版本仍需要对应的归档库。开发版不能代替正式运行库；新的核心槽仍需单独核对、授权和提供匹配的库。

版本号最多 32 个字符，三段十进制数各不超过 9 位，除 0 外不带前导零。只接受可选的单个小写 `-dev` 后缀。版本高低按数字基线比较，标签用于区分构建通道。对同一开发者的同号开发应用，包内容改变后可重新预检安装；相同摘要仍返回 `ALREADY_INSTALLED`。不允许同号正式包覆盖，也不把开发版作为官方发布包。BoardDuet 可按相同应用 ID 对照工程清单和实机清单，不需要版本相同。

### 工作区清单与编译安装

`tools/escreen app-info APP --json` 读取工程内指定应用的版本、作者、中英文名称和简介。更新时使用 `app-info APP --update --json`，通过标准输入传入原 `result` 去掉 `app` 后的字段及修改值，保留 `revision`。目录、ID、依赖、服务与其他字段不允许修改。遇到 `MANIFEST_CHANGED` 应重新读取，不用旧值覆盖。

`device build-stage APP --manifest REVISION --fingerprint PIN --request-id ID` 使用通常的设备目标参数，在临时目录编译、签名和暂存。指纹必须匹配已存在的账户密钥，不自动创建、替换密钥或在设备上添加信任。编译后再次核对清单、权限和设备。BoardDuet 对照实机的传输回执，单独提交匹配本应用的安装方案。成功后只清理本次新上传的同摘要副本，手动暂存不受影响。

列表和预检不提交申请。设备在预检时直接读取已验签的 ZIP，不解压到安装目录；检查包内清单、启动入口、模板、ARM ELF 依赖和待安装运行库的 SONAME。签名有效但内容不符的候选不会进入审批。

`device deploy` 在 `full` 下预检通过即执行，包含降级、覆盖备份和设备已信任的非官方来源。`ask` 和 `deploy` 单项授权由接板人逐次确认；`result.deployment.state` 为 `pending` 时不能判断成功。只有 `succeeded` 才可核对 `verified=installed`、`backed_up`、`running`、`restored` 或 `removed`。CLI 对缺失字段、应用不匹配或互相矛盾的执行结果返回 `BAD_REPLY`。查询仍使用原授权和会话；中断、超时或 `unknown` 只查原请求，不换号重发。不要用文件回执推断安装结果。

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
| `PKG_UNAVAILABLE` / `MENU_REQUIRED` | 设备未就绪或不能安全交接前台。核对设备包管理器、桌面、前台应用的退出支持与 pidfd 能力 |
| `UNTRUSTED_SOURCE` / `MISSING_RUNTIME` | 核对设备已有来源及签名绑定的精确运行库，不传新密钥 |
| `VERSION_CONFLICT` / `PLAN_CHANGED` | 核对应用版本、实际目录及当前前台，重新预检，不用旧批准 |
| `RESULT_UNKNOWN` / `TIMEOUT` | 保留原请求号，查回执和实物，不自动重放 |

本仓库离线测试：`python3 -B -m unittest -v tools.tests.test_escreen_cli tools.tests.test_screenshot tools.tests.test_deployment tools.tests.test_development`。跨仓联调见配套 BoardDuet 的贡献指南。单次截图与单应用部署已用合成帧和隔离目录测试，仍需配套固件和实板验收。
