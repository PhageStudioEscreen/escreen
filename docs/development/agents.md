# EScreen 多智能体协作

[文档目录](../README.md) · [任务与交接格式](../roadmap/todo.md) · [全局规则](../../AGENTS.md) · [模拟器](../../sim/README.md)

目标是让不同任务能独立修改、验证和撤销，而不是让所有智能体共享同一个工作目录。以下命令在远程 Linux 的 EScreen 根目录运行。macOS 只需 VS Code 和浏览器。

## 1. 选择会话和角色

- **查看、分析、审查**：在当前会话请协调者按需调用只读子智能体。分开上下文不能隔离文件。一个会话中的 `/fleet` 也不替代独立工作树。
- **多个任务同时改代码**：在 Mac 按 ⇧⌘P → `Chat: Open Agents window` → `New Session` → `SSH`，选主机和 EScreen 仓库本身。每个任务选 `New Worktree` 和同一已提交基线；如果使用下节脚本预建过目录，直接选该目录，不重复创建。自动分配的目录可能与 SDK 不同级，做实板任务时优先用同级工作树。
- **终端**：先确认 `copilot --version`，在仓库根目录启动 `copilot`，用 `/user` 确认身份、`/agent` 列出项目角色。未登录时可用 `copilot login --device-code` 在 Mac 浏览器授权，验证码不发进聊天。不要把令牌写进仓库、脚本或提示词。仅对可信检出授权。
- **找不到角色**：检查会话打开的是 EScreen 而非包含多个项目的父目录，当前分支含 [.github/agents](../../.github/agents/)，重开可信会话并检查登录、组织策略和工具可用性。前端和 CLI 的发现、可用工具可能不同。

| 角色 | 分配什么 | 交付什么 |
| --- | --- | --- |
| [escreen-manager](../../.github/agents/escreen-manager.agent.md) | 主动选择；分配接口、文件和验证 | 集成结果和未测项 |
| [escreen-app](../../.github/agents/escreen-app.agent.md) | 应用生命周期、配置与资源 | 单应用与配置验证 |
| [escreen-ui](../../.github/agents/escreen-ui.agent.md) | 页面布局、控件和交互 | 截图和按键路径 |
| [escreen-core](../../.github/agents/escreen-core.agent.md) | 公共接口与运行库 | 兼容性及消费者影响 |
| [escreen-device](../../.github/agents/escreen-device.agent.md) | 系统服务与实板 | 区分机型的验证及回退 |
| [escreen-tools](../../.github/agents/escreen-tools.agent.md) | 构建、工具链和打包 | 正反例、失败清理 |
| [escreen-test](../../.github/agents/escreen-test.agent.md) | 独立复测、补回归 | 复现步骤和结果 |
| [escreen-review](../../.github/agents/escreen-review.agent.md) | 只读审查，不授权终端 | 位置、触发条件和影响；必要时由主会话提供补丁 |
| [escreen-docs](../../.github/agents/escreen-docs.agent.md) | 文档及证据整理 | 可追踪的导航、示例和状态 |

例如 `copilot --agent escreen-manager`，输入：“只读检查 A2.1 和 A3.1 能否并行，列出共同输入、独占文件及验收条件，不实施。”角色配置不是操作系统安全沙箱。不要给不可信项目开放自动批准。

## 2. 建立同级工作树

~~~bash
git status -sb
base=$(git rev-parse HEAD)
tools/agent-worktree new doctor "$base"
tools/agent-worktree new scaffold "$base"
tools/agent-worktree list
~~~

示例产生同级 `escreen-agent-doctor` 和 `escreen-agent-scaffold`，分支为 `agent/doctor` 和 `agent/scaffold`。名称使用小写字母、数字、短横或下划线。重名拒绝覆盖。脚本优先从本机已有子模块取锁定的提交，缺失时按 Git 配置检出；不会带入用户未提交的修改、构建树或凭据。若子模块失败，保留现场，在对应目录核对来源后重试 `git submodule update --init --recursive`。工作树共享 Git 对象和部分配置，不同时改共享配置。

每个会话只负责自己的文件。开发者的原目录保留不动。应用构建只读复用 SDK 工具链，不能同时改同一棵 Buildroot 输出树。工作树不是系统隔离，不在宿主机直接执行不可信第三方代码。

## 3. 隔离预览

在各自工作树先按[构建指南](../build.md)生成该工作树的 PC 模拟器。启动器只运行已有二进制，不修改构建配置；若提示清单或 core 不匹配，重新构建对应版本，不要降低清单版本绕过检查。除了模拟器依赖，还需要 Python 3、Xvfb、xauth、宿主 cc 和 X11 开发库。浏览器模式另需 x11vnc、websockify 和 noVNC。

~~~bash
# 会话甲：只在私有 X 屏幕运行，就绪 5 秒后退出，不对外监听
tools/agent-sim setting --slot 1 --seconds 5

# 会话乙：另一个槽位，按 Ctrl+C 结束；自定义构建树可加 --build-dir 路径
tools/agent-sim setting --slot 2 --web
~~~

槽号 1–99，显示号为 200 + 槽号。`--web` 才开启本机回环 VNC（15900 + 槽号）和网页（16000 + 槽号）。例如槽 2 在 VS Code 的 Ports 面板仅私有转发远端 16002，Mac 打开本地转发地址的 `/vnc.html?autoconnect=true&resize=scale`。没有 VNC 密码，同机其他用户仍可能连接，不公开转发。使用不同槽号，不复用原会话的 :99、5900、6080。

每次创建新的 `.sim-run/agents/<槽号>-<随机串>/`，输出路径见 `session=`。独立数据、日志和临时文件留作排查；不读取原模拟器的包管理根。启动器前台管理自己的子进程，不使用 `make sim-stop`。退出后按需清理自己已结束的会话目录。Web 客户端测试**必须显式指定该槽位的 VNC 端口**。关联工作树未指定时会拒绝操作，主检出为兼容旧流程仍默认连接 5900：

~~~bash
# 在槽 2 所在工作树的另一终端，先确认打印的端口和目录
capture=$(mktemp -d .sim-run/agents/capture-XXXXXXXX)
PGS_SIM_VNC_PORT=15902 python3 sim/tools/vncio.py grab "$capture/before.ppm"
PGS_SIM_VNC_PORT=15902 PGS_SIM_CAPTURE_DIR="$capture" python3 sim/tools/ab_test.py
~~~

A/B 脚本会注入按键，其裁剪区域只适用于对应布局，不能用图像变化代替功能断言。先确认被测会话和页面，勿对用户会话执行。

### 复测隔离

使用包含当前协作工具的提交、已初始化的子模块和与清单匹配的 PC 设置应用。确保槽 81、82 空闲，在主仓库根目录执行：

~~~bash
PGS_TEST_SIM_BUILD="$PWD/build-sim" python3 tools/tests/test_agent_sessions.py -v
~~~

[集成测试](../../tools/tests/test_agent_sessions.py)在临时本地克隆创建两个工作树，使用同一只读 PC 产物，检查子模块、重名与非法名称、默认端口保护、并行截图、数据目录、槽位冲突和停止一个会话后的另一个会话。测试不编译应用、不修改原工作树或原 VNC。未设置环境变量时会跳过，跳过不算通过。

## 4. 集成、交接和回收

1. 执行者自查差异和测试，只交付自己的改动。主会话核对任务、来源分支、基线和[交接证据](../roadmap/todo.md#可直接复制的派工和交接格式)，按依赖顺序集成。不同会话不会自动共享所有上下文。
2. 新会话复查合并后的差异并重走一条完整用户路径；集成者登记已完成和未覆盖项。没有真实发布权限或任务时不推标签。
3. 停止本槽，确认提交已保留。Git 2.34 会拒绝直接移除含已初始化子模块的工作树。优先复用同一任务的工作树；要回收时，检查 `git status --short --ignored`、`git submodule status` 及子模块内的工作、独有提交和分支，另存仍需的构建产物和截图。确认整个目录可丢弃后，才由创建者从主工作树运行 `git worktree remove --force ../escreen-agent-doctor`。这会删除目录中包括忽略文件在内的内容，保留主仓库任务分支。工具不会自动强删，也不要在共享配置里批量反初始化子模块。

参考：[VS Code 并行任务](https://code.visualstudio.com/docs/agents/guides/parallel-agent-tasks) · [SSH 远程会话](https://code.visualstudio.com/docs/agents/run/remote-agent-sessions) · [Copilot CLI 身份验证](https://docs.github.com/en/copilot/how-tos/copilot-cli/set-up-copilot-cli/authenticate-copilot-cli)。
