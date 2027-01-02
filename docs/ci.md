# EScreen CI 与发布

| 入口 | 行为 |
| --- | --- |
| [Developer application](../.github/workflows/developer-application.yml) | [申请 Issue 与维护者 PR 评论](../developers/README.md#通过-github-actions-审核)驱动认证草稿和名录更新，不合并、不发版。 |
| [CI Build](../.github/workflows/cibuild.yml) | 分支 push、PR 和手动运行：并行执行应用结构与格式检查、键盘主题解析回归、ARM 构建与安装检查、设置模块静态分析与无屏测试。外部贡献者的 PR 需要维护者批准运行。 |
| [Release](../.github/workflows/release.yml) → Run workflow | 只演练。构建后在 GitHub 托管环境中使用临时密钥打包、验签及检查 SHA-256，不使用官方私钥，不创建标签或发布。 |
| 推送新标签 | 自动重建、签名、上传草稿，回读并校验所有下载文件后发布为 Latest。标签不是普通分支 push，不重复执行 CI Build。 |

## 开发者认证工作流

工作流及名录工具需进入官方仓库的默认分支 `master`。仓库预设标签为 `开发者认证申请`。在组织允许的前提下，在仓库 Settings → Actions → General → Workflow permissions 启用 [Allow GitHub Actions to create and approve pull requests](https://docs.github.com/en/repositories/managing-your-repositorys-settings-and-features/enabling-features-for-your-repository/managing-github-actions-settings-for-a-repository#preventing-github-actions-from-creating-or-approving-pull-requests)。保留默认只读，只有这个作业声明 contents、issues 和 pull-requests 的写权限。若组织策略阻止，联系组织管理员，不要把个人令牌写进工作流。

作业仅使用 GitHub 托管机和本次运行的内置令牌，只检出可信主线，不运行申请分支代码。未分类的待审文件会使名录检查失败。建议把名录检查和人工评审设为合并条件。由内置令牌创建或更新 PR 时，[后续检查可能需要人工允许](https://docs.github.com/en/actions/how-tos/write-workflows/choose-when-workflows-run/trigger-a-workflow#triggering-a-workflow-from-a-workflow)。批准运行检查、决定级别、合并名录是三项不同操作。

## 怎样看 PR 检查结果

[CI Build](../.github/workflows/cibuild.yml) 包含五个独立作业，均只有仓库内容读取权限，不使用发布密钥。

| 作业 | 执行环境 | 检查内容 |
| --- | --- | --- |
| `app-checks` | GitHub 托管 Ubuntu 24.04，无 SDK、无子模块 | 所有应用（含可选应用和模板）执行 [APP-01 至 APP-08](../apps/AGENTS.md)，检查结构、配置内容、CLI 输出和错误样例，不要求安装格式化工具 |
| `app-format` | GitHub 托管 Ubuntu 24.04，无 SDK、无子模块 | [独立检查](../tools/ci/check-format.sh) APP-09、APP-10，直接使用 Prettier 和 clang-format，不调用 PGS，不改文件 |
| `keyboard-tests` | GitHub 托管 Ubuntu 24.04，检出锁定子模块 | ASan/UBSan 编译运行 `test_keyboard_params`，读取随包主题、非法 JSON、空或超长视频列表；不访问真实输入设备 |
| `arm` | 自建 Linux x64 Runner，挂载只读 Buildroot 工具链 | 检出固定版本子模块，逐个构建默认应用、库和独立设置服务，按 APP-11 比对 ARM 暂存树和源码的清单、图标、资源与动态库，并检查迁移、签名安装、更新及回滚 |
| `Settings · static analysis and headless tests` | GitHub 托管 Ubuntu 24.04，不需要 SDK、显示器或硬件 | 对不依赖 LVGL 的设置模型和后端运行 GCC `-fanalyzer`，将告警视为错误；再用 AddressSanitizer 和 UBSan 运行原有 10 项[无屏测试](setting-architecture.md#回归验证)、[私有总线集成测试](setting-device/phase1/verification.md#验收记录)、[显示契约测试](setting-device/phase2/verification.md#分层验证)和[键盘契约测试](../services/settingsd/tests/test_keyboard.c) |

静态分析包含设备电源命令分支，但不执行它。无屏测试只走预览分支，不能重启 Runner。显示测试覆盖原版 DCS/PWM 路由、显示状态和偏好事务、前台锁、输入丢失、监护恢复及独立总线断线；ARM 产物检查还须验证 core 0.1.1 及唤醒过滤包装确实链接。第三阶段增加[键盘工作线程](../services/settingsd/keyboard/)、主题收包与只读监听分析；私有总线使用独立临时目录、包边界保真的模拟设备和测试时钟，不访问真实 HID。ARM 安装检查核对两应用和服务的 GIO 依赖、硬件规则、总线策略及测试开关。上述作业不创建 Release，也不代替实板验收或 PR 代码评审。

### 本地复测

在根目录执行。PGS 内容校验需要 Python 3.10+ 和 python3-pil；独立排版检查使用 Node.js 24、npm 和 clang-format 14（默认命令 `clang-format`）；键盘回归另需 [PC 构建依赖](../sim/README.md)和锁定的子模块。托管任务固定 Linux x86-64 [clang-format 14.0.6 的轮子及哈希](../tools/ci/format-requirements.txt)，本地也可通过 `CLANG_FORMAT` 指定对应二进制。

```bash
tools/escreen check --all
npm ci --include=dev --ignore-scripts      # 使用项目锁文件，不安装全局工具
npm run check:json                         # 仅检查应用 JSON
tools/ci/check-format.sh
/usr/bin/python3 -B -m unittest -v tools.tests.test_appcheck tools.tests.test_escreen_cli
out="$(mktemp -d)"
cmake -S . -B "$out" -DPGS_APPS=keyboard -DPGS_SIM_FFMPEG=OFF \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-no-pie"
cmake --build "$out" --target test_keyboard_params --parallel 4
"$out/bin/test_keyboard_params" "$PWD"/apps/keyboard/resources/themes/*/config.json
```

排版检查按[应用规则](../apps/AGENTS.md)选择文件，C/H 用 `clang-format --dry-run --Werror` 读取仓库样式，JSON 用 [package.json](../package.json) 中的 `prettier --check` 检查各应用 `base/`、`resources/`、`src/` 和 `tests/` 下的 JSON（含子目录）。合法但排版不同的 JSON 仅影响 `app-format`；重复键、错误类型、缺失资源等由 `app-checks` 负责。

**VS Code**：在受信任的 EScreen 工程安装[推荐扩展](../.vscode/extensions.json) Prettier（`esbenp.prettier-vscode`），远程开发时安装到对应的 SSH 主机。执行上述 `npm ci` 后，扩展和 CI 使用[锁定版本](../package-lock.json)与[共享配置](../.prettierrc.json)。[工作区设置](../.vscode/settings.json)只为 JSON 启用保存格式化，不接管 C/H、JSONC 或其他文件。批量修改用 `npm run format:json`，提交前核对差异。Node.js 和 Prettier 不进入设备镜像。

普通 CI 继续构建默认应用；发布任务使用独立的[正式应用清单](../release.json)。两者共用 [build.py](../tools/ci/build.py)，在临时 DESTDIR 核对实际安装内容，不把 `assets/` 当运行时资源。新托管作业不需要自建 Runner、设备、发布权限或生产签名。

## ARM 构建范围

修改顶层 [CMakeLists.txt](../CMakeLists.txt) 中的默认 `PGS_APPS` 即可改变 CI 和 Release 的 ARM 构建范围；设置无屏测试是独立的 CI 作业。不要在工作流里维护第二份名单。
[构建脚本](../tools/ci/build.py) 读取干净配置的 CMake File API，先逐个构建共享库，再逐个构建应用，并单列 `pgs-settingsd`。发布工作流只上传 apps 和 libs，不发布系统服务、策略或固件模板。某个目标失败会继续检查其他目标，最终返回失败。
每次都使用新的暂存根目录，核对默认清单、ELF 动态链接和 D-Bus 文件；不打包开发机的 Buildroot target。包管理回归用 setting 作样本，仅在选中它时执行。
检查每个目标的结果、耗时和大小请打开 Actions 的运行摘要。交叉编译和安装检查不能替代实板测试。

## 维护工具链与 Runner

两个仓库级 Linux x64 Runner 的自定义标签为 `escreen`、`rk3506`。它们在同一台开发机上，与其他组织的 Runner 分开注册。
主机端用户服务每次申请单任务 JIT 注册，在独立的 bubblewrap 文件系统、PID 和网络命名空间里运行，任务结束后重建。仅提供 GitHub 相关 HTTPS 代理和只读工具链，不映射开发者主目录。容器仍与主机共享内核，批准外部 PR 前要检查工作流、构建输入及脚本。
主机的注册程序依赖维护者已授权的 GitHub CLI；不要将它的配置或注册信息放入代码仓库。Runner 版本升级在主机端进行。

- 服务状态：`systemctl --user status gh-escreen-ci-@{01,02}.service`。处理任务后需要十几秒重新注册，ID 会变化。
- 日志：`journalctl --user -u gh-escreen-ci-@01.service -n 50`。
- 主机配置：`~/github-runner/escreen/host.conf` 中的 `ESCREEN_BR_OUTPUT` 指向固定的 Buildroot 输出目录，而不是易变的 latest。服务映射 host 及其 staging 到任务内的 `/opt/buildroot`。工作流不会在主机安装软件或修改 SDK。
- 两个公开子模块可使用只读 Git 快照加速检出。快照按已发布的完整提交 SHA 匹配；没有对应快照就从上游获取，并对网络中断退避重试。更新子模块时，先将提交推到其远端，再推送主仓库指针，不需要更新 Runner。
- 新增依赖：在对应 Buildroot 配置中启用包并更新 SDK 的 staging，必要时同步项目链接选项和 Buildroot 包依赖。不要在构建期间替换 sysroot。原路径下更新的头文件和库会对下一次构建生效；切换路径时在两个实例空闲时更新主机配置并重启它们。摘要中的配置摘要值不代表所有库的二进制指纹。
- 需要可复现的旧工具链时，保留独立版本的 Buildroot 输出，切换主机配置即可，无需把 SDK 上传至 GitHub。

## 发布清单与首发演练

日常构建的 [CMake 默认集合](../CMakeLists.txt) 独立于发版。[出厂预装](../preinstall.json)只能选取[官方发布](../release.json)中启用的应用。每个普通应用在两份清单中必须显式存在且值为 JSON 布尔值；新应用默认发布、不预装。缺项、失效 ID、重复键、类型错误和越界预装会中止检查。桌面 menu 固定随固件构建，不从应用目录升级。正式发布要求应用和依赖核心均使用正式版本，不为通过检查自动去掉 -dev。

普通分支检查清单结构和测试，允许开发中的版本。Release 在构建前执行严格检查，在暂存安装和托管签名前分别复核实际应用集合、版本和核心版本。发布分支还用临时身份和回环 HTTPS 验证个人源的首次安装、升级与离线回滚。系统服务不作为应用上传。

在仓库根目录进行本地演练，使用独立临时目录，不使用正式密钥、推送标签或访问外部应用源：

```bash
set -e
source ./env.sh >/dev/null
export RUNNER_TEMP="$(mktemp -d)"
export GITHUB_STEP_SUMMARY="$RUNNER_TEMP/summary.md"
python3 tools/ci/release_manifest.py
python3 tools/ci/build.py --release
python3 tools/ci/release.py "$RUNNER_TEMP/escreen/stage" "$RUNNER_TEMP/preview" --tag preview-local
(cd "$RUNNER_TEMP/preview" && sha256sum --check --strict SHA256SUMS)
```

[应用构建脚本](../tools/ci/build.py)在 Linux 下为每次发布构建使用独立的定长临时目录，结束即清除，安装树仍写入 RUNNER_TEMP。原因是 CMake 替换 RPATH 后动态字符串表仍受链接目录长度影响；改变长度会让未修改的 ARM 可执行文件产生不同字节。不要仅为构建路径差异给所有应用升版。

有正式版后，手动演练会自动下载 Latest 的签名目录和应用包。本地可在上述打包命令后添加 `--compare <上一版目录>`。[核对工具](../tools/ci/rehearsal.py)先验证正式与演练目录，检查版本不得倒退、同名运行库不可变；同版本应用核对各自签名、完整包摘要以及签名记录中的 ZIP 内容摘要和运行库，只忽略两种发布身份及签名本身。正式发布仍按完整包摘要校验，不允许绕过。

预览包由临时发布者签名，清单指向示例标签，不能作为线上可用或 GitHub 写入成功的证据。正式发版前核对授权分发的应用和资源、历史清单、签名环境以及目标设备版本。

## 发布检查

1. 先推送子模块和主仓库提交，确认 CI 通过，核对可分发资源。对照[包规范](packages.md)分别更新发生变化的应用和 core 版本；标签不会替它们改版本。
2. 管理员检查标签目标提交，尤其是发布脚本。仓库规则限制发布标签的创建、修改和删除；环境 `release` 只允许标签，环境 Secret `PGS_OFFICIAL_PRIVATE_KEY` 使用与固件公钥匹配的原 Ed25519 PEM。不要创建同名仓库级 Secret。只有 GitHub 托管的 publish 作业使用官方签名和写入权限。
3. 需要演练时在 [Release](https://github.com/PhageStudioEscreen/escreen/actions/workflows/release.yml) 上选择 Run workflow。正式发布才推送新标签，例如 `v1.0.0` 或 `apps-20261220`，必须以字母或数字开头且仅含字母、数字、点、下划线和连字符。**所有符合要求的标签都发布为正式版**，不要推送测试标签。
4. 检查 [Latest 清单](https://github.com/PhageStudioEscreen/escreen/releases/latest/download/index.json)。发布说明列出安装包、依赖库和上次正式版以来最近 50 条提交（首次 20 条），附完整差异链接。

`--full --previous` 在验证旧清单后重新附上发布清单选中的全部当前包，保留仍在发布的应用的历史版本和依赖，不把已移出默认列表的应用带回。相同版本的内容发生变化会失败。请保留历史 Release。
如果草稿上传或回读失败，先检查同标签的未发布草稿，处理残留草稿后再重跑；不要直接改动已公开的同名资产。无效签名、缺失旧清单和降版都不应以“首次发布”绕过。
