# EScreen 应用打包、软件源与升级

仓库根目录运行主机命令。目标为 RK3506 Linux ARM hard-float，产品标识 `rk3506-linux-armhf`。PC 模拟器二进制不能作为设备应用发布。系统已预装桌面、字体、D-Bus、系统第三方库和 `pgs-pkg` 时，才使用应用级更新。首次从旧布局迁移请先看[系统安装与迁移](build.md#单应用升级与旧数据迁移)。

## 1. 三种文件

| 文件 | 内容 |
| --- | --- |
| `<id>-<version>-rk3506-linux-armhf.pgsapp` | ZIP/Deflate，包根为已安装的单个应用目录。包含 ELF 程序、`info.json`、`icon.png`、D-Bus 描述、资源和只读出厂模板。没有用户配置、存档、共享库、安装脚本或服务符号链接。 |
| `<soname>-rk3506-linux-armhf.pgslib` | ZIP/Deflate，只包含指定 SONAME 的共享库。同版本不同 LVGL 配置是不同的包。 |
| `index.json` | 单个软件源的完整、已签名快照，记录所有应用、所需库及下载文件的 SHA-256、大小与地址。 |

[应用清单示例](../apps/setting/base/info.json)在源码中声明稳定的 `id`、中英文 `name` 与 `description`、`author`、`index`、`version`、D-Bus `package`、`paths` 和 `dependencies.pgs_core.version`。构建过程将实际链接的 `soname` 写到安装清单，不能直接压缩源码目录。应用与 core 分开使用数字三段版本号，例如 `0.1.10` 高于 `0.1.2`。应用内容变更应增加应用版本，库内容变更应增加库版本，不能复用旧的发布文件名。已安装目录中的 `.pgs-origin.json` 是设备记录的来源与安装摘要，回滚时跟随应用版本切换，不参与再打包。

## 2. 使用发布密钥打包

主机需要 Python 3.10+、OpenSSL 3 和相邻 SDK。**同一软件源只生成一次密钥**，后续沿用。私钥放到仓库、打包输入和上传目录之外，备份到安全位置。下文的 `apps-20261219`、`apps-20261220` 只是示例名，不表示已有标签或可下载的版本。官方仓库推标签会真实发布；普通开发请跳过官方签名示例，使用下方的 `lab` 测试源。

```bash
KEY="$HOME/.config/escreen/official.key"
openssl pkey -in "$KEY" -pubout | cmp - tools/pgs_pkg/official.pub || exit 1
REPO=PhageStudioEscreen/escreen
TAG=apps-20261219
OUT="dist/$TAG"
tools/package-release.sh --key "$KEY" --source official --repo "$REPO" --tag "$TAG" --out "$OUT"
```

**Egahp 是官方发布者。** 设备以固件中固定的公钥验证 `official` 来源，不能凭作者名、登录名或软件源别名认定官方。Egahp 的日常开发包仍用独立开发身份。官方签名私钥路径约定为 `~/.config/escreen/official.key`，固件只安装[公钥](../tools/pgs_pkg/official.pub)。官方仓库用 `official` 源打包会校验密钥是否匹配。**不要为了打包而重建官方私钥**；换机时从安全备份恢复。若要轮换官方公钥，需要通过可信固件更新，同时考虑旧版设备仍需验证的历史包。

[一键打包脚本](../tools/package-release.sh)使用项目的 ARM 构建封装，安装、精简到新的暂存目录，再调用[发布工具](../tools/pgs_pack.py)。不访问 GitHub，不刷机，不把密钥写入包。输出必须是新目录或空目录。官方渠道默认按 [release.json](../release.json) 打包；可重复传 `--app setting` 等选项筛选。默认清单修订号使用 Unix 时间秒，也可传入严格递增的整数 `--revision`。相同输入和修订号可复现相同包和清单。

已有 ARM 安装树时，无需重新编译。省略 `--repo` 与 `--tag` 生成相对文件名，适合本地目录或静态 HTTPS 服务器：

```bash
source env.sh
LAB_KEY="$HOME/.config/escreen/lab.key"
mkdir -p "$(dirname "$LAB_KEY")"
(umask 077; test -e "$LAB_KEY" || openssl genpkey -algorithm Ed25519 -out "$LAB_KEY")
python3 tools/pgs_pack.py --root "$ESCREEN_BR_OUTPUT/target" --app setting \
  --key "$LAB_KEY" --source lab --out dist/lab
```

若 `--root` 为独立的应用暂存目录，使用 `--runtime-root <共享库暂存根>` 指向包含 `usr/lib/pgs/libs` 的另一棵树。运行库分组与旧版本归档见[构建指南](build.md)。

### 个人应用：离线包与可订阅目录

[个人发布工具](../tools/pgs_publish.py)调用现有打包器，不修改源码、Git 或软件源配置，不创建 GitHub Release。默认使用当前 Linux 账户已存在的个人开发身份；可用 `--key` 明确指定工程外仅本人可读的个人密钥。拒绝官方密钥、官方仓库、桌面和任何开发版本。先在源清单中确定并测试正式版本。仅有构建目录时，用 `--root` 指定已安装应用和共享库的 ARM 暂存树。

```bash
# 二选一：分别在新的目录中生成，不覆盖旧产物
python3 tools/pgs_publish.py --app pomodoro --out dist/pomodoro-offline
python3 tools/pgs_publish.py --app pomodoro --repo YOUR_LOGIN/escreen-pomodoro --out dist/pomodoro-first
# 提高应用版本并验证后，用来自同一个仓库上次正式 Release 的已签名清单续发
python3 tools/pgs_publish.py --app pomodoro --repo YOUR_LOGIN/escreen-pomodoro \
    --previous dist/pomodoro-first/index.json --out dist/pomodoro-next
```

一个个人发布仓库对应一个应用。源 ID 由应用 ID 和签名公钥指纹共同确定，独立于开发授权。在线模式的文件地址指向 `v<应用版本>`，需按返回的 tag 创建 Release 并上传整个输出目录中的五个文件，设为 Latest。必须保留历史 Release。离线模式使用相对文件名，直接分享这组文件；接收者仍须独立核对公钥和信任范围。两者都不会自动请求设备信任。BoardDuet 可代办个人仓库准备、上传、回读和分享，不需要提交应用源码；这与向官方主线提 PR 分开。

## 3. GitHub Releases

官方仓库推送标签时由 [GitHub Actions](ci.md) 自动全量发布，不用再手工创建同一 Release。下列命令用于了解底层流程或维护独立软件源。

建议每个软件源使用独立发布仓库，或确保仓库中每一个标为 Latest 的正式 Release 都附有完整的 `index.json`。设备只需记住[固定的最新清单地址](https://docs.github.com/en/repositories/releasing-projects-on-github/linking-to-releases)，包地址固定到具体标签，不能全用 latest。以下命令**会上传并发布**，应由发布者核对仓库、现有标签、发布授权和包内容后执行。尤其要检查包含的游戏、音乐、字体和 ROM 是否允许再分发。

```bash
gh release create "$TAG" --repo "$REPO" --verify-tag --draft --title "$TAG" "$OUT"/*
# 确认资产齐全、清单和签名一致后再公开
gh release edit "$TAG" --repo "$REPO" --draft=false --latest
```

参考 GitHub CLI 的 [release create](https://cli.github.com/manual/gh_release_create) 和 [release edit](https://cli.github.com/manual/gh_release_edit)。单独更新某个应用时先改它的版本，再传上次发布的签名清单：

```bash
tools/package-release.sh --app pomodoro --key "$KEY" --source official --repo "$REPO" \
  --tag apps-20261220 --previous "$OUT/index.json" --out dist/apps-20261220
```

`--previous` 会验签并沿用其余应用和未变化运行库的旧标签 URL，只输出改动的包、新清单与公钥。最新版本在 `apps`，旧版本进入签名的 `history` 数组；对应库和旧标签的下载地址同时保留。不要删除仍被引用的旧 Release。若未传 `--previous`，软件源只包含这次选中的应用。若要下架应用，重新生成完整的筛选后清单。不要把示例签名或测试私钥作为产品信任根。

## 4. 官方源和自定义软件源

### 官方源

新增应用必须[显式登记两份清单](new-app.md#必填登记发布和预装清单)。新应用默认发布、不预装，预装必须是发布的子集。桌面属于固件，不进入应用软件源。

新系统默认只有 `official`，优先级 200，启用。清单固定为 [PhageStudioEscreen/escreen 最新 Release 的 index.json](https://github.com/PhageStudioEscreen/escreen/releases/latest/download/index.json)。发布前可能返回 404，不会自动信任网上下载的公钥。官方源可以关闭、重新开启，不能被同名自定义源覆盖或删除。升级保留已有自定义源。用户配置在 `/etc/pgs/sources.json`，只保存官方开关和自定义源；应用的「清除数据」不会删除它。

### 开发者身份与软件源信任

进入「设置 → 应用 → 软件源」，选中一项查看开发者身份。新增软件源和安装应用时也会显示身份；软件源与本地包的安装确认依据包管理器预检返回的完整签名公钥指纹，不以作者名、GitHub 仓库名、软件源别名或包的 SHA-256 代替。未收录的签名显示第三方警告，默认仍选取消。官方开发者的个人包不等于官方渠道发布。认证不会自动信任公钥、跳过验签或放宽应用权限。

「设置 → 应用 → 已安装应用 → 详情」使用设备端 `.pgs-origin.json` 中的 `publisher`（安装时实际验签公钥的 DER SHA-256），不是 `sha256`（安装包摘要）。软件源、离线包和 BoardDuet 部署均在写入版本槽时记录该值，备份、恢复和回滚跟随对应版本。已有历史回执不补写、不从当前软件源反推；没有指纹时显示无法核对。系统内置应用和源码预览保留原提示。

[开发者名录与审核流程](../developers/README.md)由维护者通过 PR 更新。Setting 使用随应用构建的本地快照，可离线查询。新增、改级或撤销不会即时推送到旧设备，需安装带有新名录的 Setting。

### 添加自定义软件源

1. 进入「设置 → 应用 → 软件源 → 添加自定义软件源」，输入公开 GitHub 仓库的 `owner/repo` 或 `https://github.com/owner/repo` 地址，也支持 .git 克隆地址。不是任意有源码的仓库都可以作软件源：最新正式 Release 需包含签名的 `index.json`、`<源 ID>.pub` 和对应的发布资产。
2. 点击「检查软件源」。设备验证签名并显示仓库、签名源 ID 和公钥指纹。通过独立可信渠道核对完整 SHA-256 指纹，确认后选择「信任并添加」。提交时会再次验证密钥与源 ID。第三方应用是可在设备上执行的原生代码，签名只证明来源，不代表内容安全。
3. 点开关可启停。点自定义源名称进入管理，可重命名、修改仓库或删除。重命名只改显示名称；更换地址要重新核验，失败保留原源。删除仅移除信任配置及相应清单，保留已安装应用和下载缓存。官方源只能开关。
4. 「刷新应用清单」会逐源验证。失败时保留上次有效清单；其他源仍可刷新。只支持 HTTPS 远程访问，设备时钟与 CA 根证书需正确。系统不预置任何测试源。

发布示例（使用独立密钥和唯一源 ID，不能占用 `official`）：

```bash
tools/package-release.sh --source studio --key "$LAB_KEY" --repo owner/repo \
  --tag v1.0.0 --out dist/studio-v1
openssl pkey -pubin -in dist/studio-v1/studio.pub -outform DER | sha256sum
```

命令行导入时可用独立核对的公钥。以下两种方式二选一：

```sh
pgs-pkg source add-github owner/repo --key /tmp/studio.pub --name Studio
# 或指定源 ID、优先级和应用范围，稍后再联网
pgs-pkg source add studio owner/repo --github --key /tmp/studio.pub --priority 100 --app myapp
```

```sh
pgs-pkg source list
pgs-pkg source rename studio "工作室"
pgs-pkg source priority studio 120
pgs-pkg source add-github owner/new-repo --replace studio --key /tmp/studio.pub
pgs-pkg source disable studio
pgs-pkg source enable studio
pgs-pkg refresh
pgs-pkg list --all-versions
# 不再使用时：pgs-pkg source remove studio
```

最多管理 16 个源（含官方），每个源使用独立签名 ID。优先级越大越靠前，同优先级按版本降序排列，不再丢弃低优先级源的版本。命令行仍可用 `source add <ID> <清单地址> --key <公钥>` 导入静态 HTTPS 或本地测试目录，设备不会自动信任它们。

### 实机应用列表

本机工作台可直接通过 ADB 调用 `pgs-pkg deploy`，标准输入传入 `{"action":"inventory"}`。这是只读的本地安装清单，不依赖编译机、项目目录或在线软件源。返回名称、英文名称、版本、作者、简介、安装来源、系统属性及卸载选项。系统桌面、隐藏目录、回滚副本和未安装的暂存包不计入列表；损坏的安装项单独计入 `skipped`。即便交换目录里有很多暂存包，也可以查看已安装的应用。

### 保留开发前的原版

同一应用以 ID 匹配。是否为开发版取决于版本号的 `-dev` 后缀，而不是签名账户、作者名称或在线来源。出厂、官方和本地安装的非开发版均可保留。不要求官方源可用，也不依赖缓存中的安装包。

1. 首次用开发版替换非开发版时，原应用完整目录通过同盘原子交换保存在 `apps/.previous-<id>`，记录来源、版本、目录摘要和精确运行库摘要。不会改写应用自己的用户数据。
2. 后续开发迭代要复用回滚槽时，先将原版移到 `apps/.original-<id>`。后面的开发包仅滚动更新普通回滚槽。旧设备的上一版本若仍是有效原版，可直接识别；从未安装过原版的应用不会伪造备份。
3. 同一 ID 的开发版已安装时，安装正式包只创建或更新本机的**一份正式版备份**。原有备份被替换，不切换当前开发版，不退出前台，不覆盖上一轮开发迭代。包、签名、范围和精确运行库照常核验；是否降级与原有正式版比较，不与开发版比较。新备份自带内容与运行库校验记录，不改动正在使用的开发版目录。设备部署、离线安装和已配软件源安装遵循同一规则。其他应用正常安装。
4. 「恢复正式版」核对当前备份、运行库及前台状态后，切换到最近保存的正式版，而不一定是开发刚开始时的版本。离开的开发版成为普通回滚副本。新一轮开发保护当时实际安装的正式版。
5. 原版受保护时不执行卸载。备份或依赖损坏时停止切换，不会退而安装其他来源。普通回滚与原版恢复均不回退用户配置，也不保证旧程序能读新版存档。这些本机槽位不是刷机或重置后的外部备份。

### 工作区卸载

BoardDuet 从已安装应用的设备列表读取卸载选项。确认后，包管理器在排他锁内重新预检，只移除选中应用、上个版本及匹配的 D-Bus 注册链接；不删除工程、个人配置和共享库。卸载系统应用时保留受保护 ID，普通开发者的新应用许可不能借此接管该 ID。系统桌面不提供卸载入口。细节见[设备操作](development/pgs-cli.md#单应用部署)。

### 开发者授权与迁移

[开发打包](development/pgs-cli.md#开发测试番茄钟)按开发账户复用密钥。源 ID 为 `dev-` 加公钥 SHA-256 前 24 位，**首次信任必须核对完整 64 位指纹**，不能只看前缀。开发包继续逐个签名，不需要将多个应用合成一个包。一次打包、传输或授权连接都不会自动在设备增加信任。

**先配好签名，再开发**：BoardDuet 第一次检查可信工程后，可在没有任何应用包时通过 [账户核对](../tools/pgs_pkg/enrollment.py) 配置开发者。编译账户对一次性挑战签名，本机核对公钥和设备返回的范围；仅经确认的请求才能写入。该离线源不参与在线目录刷新。允许新应用不表示允许接管其他来源或系统应用，已装应用按名称单独勾选。原有的单应用来源及停用状态不会自动改变。设备授权和开发签名独立撤销。

设备所有者通过 `pgs-pkg source trust-dev APP INDEX --fingerprint PIN` 核对单应用签名索引、同目录公钥及应用 ID。下面是可组合的授权选项：

| 授权范围 | 操作 | 边界 |
| --- | --- | --- |
| 指定应用 | 默认只包含 APP；可重复加 `--app ID` | 可显式授权接管另一来源的普通应用，例如从旧的单应用开发签名迁移。 |
| 开发者的新应用 | 加 `--allow-new` | 允许新安装及同一签名来源的后续更新，不接管未列名的其他来源应用。 |
| 指定系统应用 | 每个 ID 加一次 `--system-app ID` | 仅指定的内置或官方应用可被该开发者更新；系统属性随安装槽保留。开发签名永远不能替换桌面。 |

同一个开发者只占一个软件源名额，再次用同一公钥批准不同应用时合并权限。用 `source list` 核对，`--replace-grants` 改为仅保留本次列出的权限和配套库摘要。禁用的来源不会因调整授权自动启用。用 `source disable` 暂停或 `source remove` 撤销；不卸载已安装的应用。旧版单应用信任保持原范围，显式替换前不扩大。

例如，在隔离测试根中，一次授权番茄钟、该开发者后续的新应用及内置设置，不授权键盘：

```bash
TEST_ROOT="$(mktemp -d)"
mkdir -p "$TEST_ROOT/usr/lib/pgs/apps"
read -r -p '输入已独立核对的开发公钥完整指纹：' PIN
tools/pgs-pkg --root "$TEST_ROOT" source trust-dev pomodoro out-pomodoro-01/index.json \
  --fingerprint "$PIN" --allow-new --system-app setting
tools/pgs-pkg --root "$TEST_ROOT" source list
```

授权只决定哪些包可以安装，不会合并各次打包的单应用索引。后续可直接暂存带内嵌签名的应用包。已安装的精确运行库可以复用，新增共享库槽只允许已确认索引中该应用绑定的库摘要；不覆盖已有同名库。开发来源不能用普通 `source add`、替换 GitHub 源或单次 `--key` 绕过授权。签名范围不是运行时沙箱：获准的原生应用仍能以其进程权限运行。

## 5. 下载、安装与回滚

### 安装确认与并发写入

带确认页的客户端先对**选定的一项**调用 `install`、`upgrade` 或 `install-local` 的 `--plan --expect <包摘要>`。检查 JSON 并展示当前版本、来源、目标与风险，默认取消。确认后将 `--plan` 改为 `--expect-state <原 state_token>`，保留原选择和包摘要。下载、校验和读取清单不替换令牌；写入时在包锁内重新核对。另一端已改变相关状态时，丢弃方案，重新读取并由用户重新确认。回执无法确认只查状态，禁止重发。见[参数、完整示例、错误码和 Setting 交接](development/install-confirmation.md)。

下文不带上述新参数的命令是直接执行的手工步骤，不适合有确认间隔的客户端。单独 `--expect` 只固定包，不约束设备原状态。新 Setting 遇到不支持该接口的固件会提示升级，不会改用旧写入命令。

### 本地安装（完全离线）

把 `.pgsapp` 放到 `/userdata/pgs/inbox/`。若精确版本的共享库尚未安装或未缓存，将对应的 `.pgslib` 也放入该目录，保持库文件名不变。进入「设置 → 应用 → 本地安装」，按 R 重新扫描。选中安装包可查看名称、版本、文件名和发布者；确认后重新验包并安装，保留用户配置。相同文件不重复安装；同版本不同来源可以换源，安装旧版需要确认降级风险。

```sh
pgs-pkg scan-local
pgs-pkg install-local /userdata/pgs/inbox/myapp-0.1.0-rk3506-linux-armhf.pgsapp
# 也可直接指定文件和独立验证过的公钥，仅用于本次安装，不会添加新源
pgs-pkg install /mnt/usb/myapp.pgsapp --key /mnt/trusted/lab.pub --allow-unofficial
```

新包在 ZIP 注释中携带 `pgs.offline.v1`。签名同时绑定源 ID、目标平台、应用清单、未压缩大小、空注释 ZIP 的 SHA-256、配套运行库文件名和摘要。设备用已启用软件源的固定公钥验证，离线过程不联网。旧版包没有内嵌签名，需配套已签名的 `index.json` 或匹配的已验证清单缓存，不能凭文件名安装。外部文件在确认后若被替换，安装将被拒绝。

### 软件源下载安装

应用主页按已安装和未安装分组，一个应用 ID 只显示一行。内置应用显示「系统内置」；后续安装或更新保存发布源，离线安装另行标记。已安装应用进入详情后选「选择版本」或「更新 / 版本」；未安装应用点行直接选择来源和版本。同一版本有多个发布源时每个源各占一行。可只下载，也可直接安装。确认框默认取消，非官方包与降级操作有醒目提示。签名、来源、版本及文件摘要在提交时再次核对。回滚只还原应用包，不回退用户配置。

列出完整候选并指定版本。以下 `studio`、`myapp` 和版本号为示例，使用时以实际清单为准：

```sh
pgs-pkg list --all-versions
pgs-pkg download myapp --source studio --version 1.2.0
pgs-pkg install myapp --source studio --version 1.2.0 --allow-unofficial --offline
pgs-pkg upgrade myapp --source studio --version 1.1.0 --allow-unofficial --allow-downgrade
```

非官方源必须显式传入 `--allow-unofficial` 才能安装。在线换源或降级需同时传入 `--source` 和 `--version`，降级还需 `--allow-downgrade`。不指定候选时命令行按优先级选择，不自动降级。

```sh
pgs-pkg download setting
pgs-pkg upgrade setting --offline
pgs-pkg install myapp
pgs-pkg rollback setting
pgs-pkg clean
```

- `download` 只将应用和缺失的精确版本共享库保存到 `/userdata/pgs/cache/packages`。缓存按 SHA-256 寻址；临时文件不是有效缓存。安装可直接按需下载，`--offline` 缺包或损坏即失败。清理缓存不删除已安装应用、回滚包、用户数据和软件源。
- 键盘直接下载 HTTPS 应用包和运行库时，短暂断网可在同一次任务内重试。仅在强 ETag、范围和长度匹配时追加；服务器改为完整响应时从头接收。下载结束仍按已签名目录核对摘要。不会重复执行安装或卸载，跨进程也不复用未校验的临时文件。
- 安装器不执行包内脚本，不跟随包内链接。安装前校验签名、字节数、SHA-256、目标 ABI、程序依赖、库 SONAME、服务入口、路径和模板。解压限制为每个包 4096 个常规文件、压缩后 128 MiB、解压后 256 MiB。板上需有可写的系统分区和已挂载的用户分区。
- 共享库装入独立版本槽，不替换已有槽。安装在应用目录的同一文件系统暂存，通过 Linux `renameat2(RENAME_EXCHANGE)` 切换，上一版本留在 `apps/.previous-<id>`。回滚交换两个版本，不回滚用户数据。运行中的进程不会被强制结束，新代码在下次启动后生效。首次安装缺少的应用会补齐 D-Bus 注册链接。
- 设备端工具为 [pgs-pkg](../tools/pgs-pkg)，实现见 [pgs_pkg/](../tools/pgs_pkg/)。`cache/indexes/` 保存已验证快照；`cache/updates.json` 只是 UI 摘要，不能授权安装。确认的包摘要、来源和签名会在安装前复核。

### 回滚刚更新的应用

进入 **设置 → 应用 → 已安装应用 → 应用详情 → 回滚**。确认框默认选「取消」，核对当前版本和目标版本后再选「确认回滚」。无需联网或保留下载缓存；回滚设置应用自身后，请退出设置并重新打开。

普通安装使用一个上次版本槽，开发期间另有[原版保护](#保留开发前的原版)。设置通过 deploy 的 inventory、list 和 plan 核对实际候选，支持同号但内容不同的开发版回滚。开发期间保留的正式版只由「恢复正式版」切换，不当作普通回滚。

回滚和恢复均校验旧包、来源、前台与精确运行库。确认后携带原 pick、token 和 risks 对应的 accept，设备在同一排他锁内复核并执行。回滚成功核对 installed，恢复成功核对 restored，之后重新读取设备状态。不通过版本号或英文日志判定成功。

如果确认期间另一个安装任务改变了版本，设置会刷新应用列表。重新打开目标应用的详情，核对新版本再操作，不能沿用旧确认。回滚不还原配置、存档和其他用户数据，旧版不一定能读取新版写入的数据。

注意区分[系统管理](settings.md#查看空间重置或重启)中的两项操作：「重置设置」只恢复设置应用的偏好；「升级模式」让实板重启到 USB Loader。两者都不会执行应用回滚。

### 分类清理下载缓存

「设置 → 应用 → 下载缓存」会统计可清理文件数和大小，选择分类或全部清理后需确认。命令行用 `pgs-pkg cache` 查看，`pgs-pkg clean --category old` 按分类清理。

| 分类 | 范围 |
| --- | --- |
| `installed` | 与已安装版本和来源摘要一致的下载包，以及已部署的共享库缓存 |
| `pending` | 尚未安装的包、待更新包或同版本其他来源的候选 |
| `old` | 低于已安装版或可用最新版的旧包，已安装的精确副本优先归入 installed |
| `unused` | 失效文件、下载残片和无引用的库缓存 |
| `all` | 全部下载缓存，包括多类共用的依赖；不指定分类也为全部 |

分类清理不删除其他待安装包需要的共享库文件。因此各项之和可能小于全部缓存。安装目录、回滚副本、用户配置、收件箱和已验证清单均不在清理范围。

## 6. 清单契约与测试

`index.json` 的 `format` 为 `pgs.index.v1`，顶层包含 `source`、`revision`、`target`、`apps`、`libraries`、`signature`。每个应用条目为 `{manifest, asset}`，其中 `manifest` 是安装后的完整 `info.json`；每个库条目为 `{id, version, soname, asset}`。每个资产描述包含 `file`、`url`、`bytes`、`unpacked_bytes` 和 `sha256`。签名为 Ed25519 原始签名的 Base64；签名输入为去掉顶层 `signature` 后，按键排序、紧凑格式、非 ASCII 不转义的 UTF-8 JSON，具体以[格式实现](../tools/pgs_pkg/formats.py)为准。

在开发机使用一次性的模拟根目录验证，无需向 GitHub 上传或操作实板：

```bash
ROOT=$(mktemp -d)
tools/pgs-pkg --root "$ROOT" source disable official  # 本地回归时不访问 GitHub
tools/pgs-pkg --root "$ROOT" source add lab "$PWD/dist/lab/index.json" --key "$PWD/dist/lab/lab.pub"
tools/pgs-pkg --root "$ROOT" refresh
tools/pgs-pkg --root "$ROOT" install setting --allow-unofficial
PGS_PKG_ROOT="$ROOT" pgs sim-web-detach PGS_APPS=setting
python3 sim/tools/test_pgs_packages.py "$ESCREEN_BR_OUTPUT/target"
python3 sim/tools/test_pgs_local.py "$ESCREEN_BR_OUTPUT/target"
python3 sim/tools/test_pgs_versions.py "$ESCREEN_BR_OUTPUT/target"
```

未显式指定路径且存在 ARM 安装树时，网页设置模拟器会在首次启动时复制应用和库到 `.sim-run/pgs-root`，以后复用，不覆盖已有配置或添加默认测试源。本地包放入 `.sim-run/pgs-root/userdata/pgs/inbox/`。该目录只用于测试包，不运行 ARM 程序。不要把 SDK target、开发机根目录或设备的实际用户分区用作模拟沙盒。

### 接板端的官方应用目录

接板端使用 `pgs-pkg deploy`，三个操作均由设备持锁，调用方不能指定 URL、文件路径、密钥或自行添加软件源。

1. `official-list`：仅刷新固件内置且已启用的官方源。检查签名、清单修订号、平台和依赖，返回发布者公钥指纹和每个应用的最新正式版；不列出桌面、开发包和其他发布者。没有清单、联网失败或签名错误不作为空目录成功处理。
2. `official-prepare`：传入选中的 `pick=install:<sha256>`。从签名目录解析并下载应用和缺少的精确运行库到缓存，校验摘要、内嵌签名、清单与 ELF，再生成部署方案。此时尚未切换应用。当前为开发版时，按正式版备份比较版本。
3. `official-apply`：用户核对后传回同一 pick、token 和完整 accept。重新验证目录与缓存并重算方案；不联网补包，不自动重发。核对 `installed` 或 `backed_up` 后再显示结果。后者不应显示“已安装”，也不应启动应用。

[隔离测试](../tools/tests/test_deployment.py)使用临时签名清单与私有设备根，不使用生产密钥。另在备份目录交换前、后强制退出测试写进程，重新打开包管理器核对开发版、回滚副本、正式版及离线恢复。进程退出不是存储介质断电测试。
