# EScreen 开源路线图 · 已完成与证据

[文档目录](../README.md) · [目标](goals.md) · **已完成** · [待办与并行分工](todo.md)

**首次盘点：2026-12-24。** 公开基线为 [master · 5df418a](https://github.com/PhageStudioEscreen/escreen/tree/5df418afd6daa32733ebb5c75069753fc75784b3)，本地开发分支为 `feat/setting-device-management`，HEAD 为 `0dc6853`，另有未提交改动。这里记录已存在的成果及其验证范围，不表示一次完整发布。下列相对链接随当前检出变化，历史结论以所列快照和记录为准。

## 1. 公开源码中已有的能力

| 编号 | 已有成果 | 证据与边界 |
| --- | --- | --- |
| D01 | 桌面通过会话 D-Bus 协调独立应用进程，清单描述名称、图标、版本和依赖 | [架构](../architecture.md) · [内置应用](../apps.md)。进程分离不等于权限隔离 |
| D02 | 完整 SDK 同级构建、按应用选择目标、按 LVGL 配置分组核心库 | [构建指南](../build.md) · [构建入口](../../CMakeLists.txt)。默认七项为 menu、helloworld、keyboard、setting、flappybird、sushi、nes；不含 template 和 benchmark |
| D03 | Linux SDL2 模拟、Xvfb + noVNC 无屏预览、单应用启动与测试数据目录 | [模拟器指南](../../sim/README.md) · [输入与截图工具](../../sim/tools/vncio.py)。可不装 SDK；现有脚本不是并发会话管理器或安全沙箱 |
| D04 | 有可复制的模板、构建声明、元数据和配置路径约定 | [应用模板](../../apps/template/) · [创建指南](../new-app.md)。现有模板只创建空容器，没有自动生成器；版本及操作步骤待 A3.1 修订 |
| D05 | 应用包、精确版本库包、签名清单、软件源、缓存、离线安装与应用回滚 | [软件包指南](../packages.md) · [安装实现](../../tools/pgs_pkg/install.py)。回滚保留上一次替换的应用，不恢复用户数据；运行中应用需重开 |
| D06 | 分支推送和 PR 触发 ARM 构建，按默认集合逐个检查库、应用与安装结果 | [构建脚本](../../tools/ci/build.py) · [公开基线 CI 成功记录](https://github.com/PhageStudioEscreen/escreen/actions/runs/50644102576)。不证明 Fork 可独立运行，也不覆盖本地新代码 |
| D07 | 已实现标签发布流程、手动演练、产物校验和提交摘要 | [发布工作流](../../.github/workflows/release.yml) · [手动演练记录](https://github.com/PhageStudioEscreen/escreen/actions/runs/50600899692)。演练用临时密钥，不创建正式版本 |
| D08 | 有中英文首页、构建、架构、包管理和维护说明 | [中文](../../README.md) · [English](../../README.en.md) · [CI 与发布](../ci.md)。已有工程文档不等于两类用户都已通过首次上手验收 |

仓库侧已启用密钥扫描和推送保护；自托管 Runner 已有单任务注册、隔离命名空间和只读工具链方案，见[维护说明](../ci.md#维护工具链与-runner)。它们仍共享宿主机内核，不能据此向任意外部代码开放开发主机。

## 2. 开发分支和工作树中的成果

| 编号 | 已完成的部分 | 验证范围 |
| --- | --- | --- |
| D09 | `6d45d2a`：设置服务、偏好持久化、通知和异步重置 | [第一阶段验收](../setting-device/phase1/verification.md)。已有主机、ARM 和 1.91 偏好链路记录 |
| D10 | `0dc6853`：显示调光、息屏唤醒和本机信息 | [第二阶段实测](../setting-device/phase2/evidence.md)。1.91 原版内核已验收，不外推到 2.29 |
| D11 | 工作树：键盘查询、共享电池缓存、设置和键盘应用接入，完成 1.91 增量部署及部分验证 | [第三阶段记录](../setting-device/phase3/verification.md)。仅登记已实现部分；B3、B4、B5 仍待现场复测 |
| D12 | 工作树：增加设置静态分析、无屏测试、私有总线与 sanitizer 检查配置 | [CI 配置](../../.github/workflows/cibuild.yml) · [服务测试](../../services/settingsd/tests/)。配置存在不代表本次工作树已通过远端 CI |
| D13 | 工作树：八阶段实板文档已按主题和阶段整理 | [阶段索引](../setting-device/README.md) · [模块契约](../setting-device/contracts.md)。第四至第八阶段完成的是设计，不是实板功能 |

## 3. 尚不能宣称的结果

- **正式发布**：盘点时公开标签及 [Release](https://github.com/PhageStudioEscreen/escreen/releases) 均为零。不能用演练替代真实设备从官方源发现、下载、更新和回滚的证据。
- **配套 SDK 可复现**：盘点时[公开清单](https://github.com/PhageStudioEscreen/manifest/blob/HEAD/default.xml)指向 Buildroot `6a33be9f`，而[第三阶段工作基线](../setting-device/phase3/README.md)为 `ecbf9bf2`。差异需要解释和复建，不直接判定二者不兼容。
- **模板版本一致**：公开基线模板的应用与 core 均为 `0.1.0`；[工作树模板](../../apps/template/base/info.json)为应用 `0.1.0`、core `0.1.1`，[开发示例](../new-app.md)仍写 core `0.1.0`。按实际检出核对，不能全仓统一替换版本。
- **全机型支持**：按[第三阶段补测清单](../setting-device/phase3/README.md#现场补测清单)分别核对充电切换、实体重插和实体 Monitor 唤醒；WLAN、USB、蓝牙、音频、语言时间与电源仍按各阶段验收。

## 4. 后续如何登记

本页是成果记录，不是每日聊天纪要。集成者在验收通过后追加一行，保留待办编号。后续从本地变为公开、从模拟变为实测时，补充对应证据，不追溯改写历史结论。

| 任务 ID | 日期和基线 | 可复现的交付结果 | 证据与测试环境 | 不覆盖的范围 / 后续 ID |
| --- | --- | --- | --- | --- |
| 协作基线 | 2026-12-24 · 本地 `e5532f7` | 第三阶段代码和阶段文档已纳入共同检出；D11–D13 不再依赖未提交文件 | 主仓库检查及两个子模块锁定版本核对 | 不代表已推送、真机补测或通过远端 CI |
| A4.1 / A4.2 部分 | 2026-12-24 · 本地 `c04a6d4` 及后续隔离修正 | [协作指南](../development/agents.md)、九个项目角色、全局指令、同级工作树和独立模拟入口 | Linux Copilot CLI 1.0.129 会话识别九个角色；[双工作树测试](../../tools/tests/test_agent_sessions.py)使用已有 core 0.1.1 PC 产物通过 | 未验证 Mac 客户端 UI、模型实际执行和新手全流程；通用 CLI、自动预览与业务开发仍按待办推进 |
| A2.3 部分 / BoardDuet B1 | 2026-12-27 · `e10bbb5` | [编译端 PGS CLI](../development/pgs-cli.md)：复用原交叉构建和打包工具，按授权核对接板站点、版本、应用包暂存和文件回执 | [主机测试](../../tools/tests/test_escreen_cli.py)、ARM template 临时密钥打包及隔离根安装、双账户虚拟机 SSH/TLS 与模拟设备文件往返 | 不代表完整 A2.1/A2.3、实板安装、截图或网页业务调度已完成 |
| A5.1 / A5.4 部分 · 预览负载和触控 | 2026-12-28 · 基线 `b79d3ba` | [复用 JPEG 编码器并跳过相同重绘](../../utils/pgs_preview.c)；接板端默认流畅 30 FPS，按前台身份匹配精准输入 | PC、ARM 各 10 个目标，主机 26 项；1.91 测试板已备份并更新 7 个程序和同 SONAME 运行库，独立离屏验证按下、拖动、释放及三档 JPEG | 未强制中断当前前台，不代表 60 FPS 持续实机游戏帧率或正式整包发布 |
| A5.1 / A5.4 部分 · 实时预览 | 2026-12-28 · 基线 `1aaad69` | [LVGL 取帧和后台 JPEG](../../utils/pgs_preview.c)，静止重编码、连接释放与前台交接 | PC / ARM 各 10 个目标；主机 26 项、[离屏回归](../../sim/tools/test_preview.c)在主机和 ARM 实板通过。1.91 测试板备份并替换桌面及 6 个应用；Windows Edge 实测 Flappy Bird 三档约 30 FPS，测试后恢复 HelloWorld | 预览是应用渲染结果，不证明面板实际显示；未更换共享库或刷写系统 |
| A5.1 / A5.4 部分 · 启动页缩短为 1 秒 | 2026-12-28 · 基线 `b53ce6f` | [图标首帧起至少 1 秒](../../utils/pgs_startup.c)，包含准备时间，保留全黑交接与原淡入，桌面仍排除 | PC、ARM 各 10 个目标；主机 26 项及 BoardDuet 21 项通过；独立 Xvfb 验证首屏、按键和退出。1.91 实机已备份并替换 6 个普通应用，核对程序、桌面和 261 个配套文件 | 未切换正在使用的前台，实机新时长自下次启动生效，不计作 6 个应用逐一重启验证 |
| A5.1 / A5.4 部分 · 启动页时长 | 2026-12-28 · 基线 `76ef67b` | [普通应用](../../utils/pgs_startup.c)从图标首帧起至少显示 2 秒，准备时间计入；桌面启动和恢复不等待 | PC、ARM 各 10 个目标，主机 26 项；[快慢启动回归](../../sim/tools/test_startup.c)。1.91 测试板备份并替换 6 个内置普通应用，逐个确认运行文件、图标帧及返回桌面；桌面及配套文件校验不变 | 临时程序替换，不是整包发布；动态页面的采集可能漏帧，不以预览帧数判定面板刷新率 |
| A5.1 / A5.4 部分 · 启动页主题 | 2026-12-28 · 基线 `7ffda54` | [沿用系统桌面视觉](../../utils/pgs_desktop_style.h)，图标轻抬、呼吸和位置点明暗交替；保留淡到全黑 | PC、ARM 各 10 个目标；主机测试 26 项，独立 Xvfb 录制核对黑场、图标、点阵和首页输入 | 模拟器延迟用于演示，未替换实机程序 |
| A5.1 / A5.4 部分 · 应用启动 | 2026-12-28 · 基线 `a2bafce` | [公共启动页](../utils/pgs_startup.h)、桌面交接保留淡到全黑、设置按需构建二级控件和读取应用目录 | PC、ARM 各 10 个目标；[启动回归](../../tools/tests/test_startup.py)覆盖延迟准备、图标降级、焦点交接和黑场；独立 Xvfb 验证设置首屏、分类、返回；默认 ARM 安装及包检查通过 | 不把模拟等待时长当作实机指标，未更换实机应用 |
| A2.3 部分 / BoardDuet 开发验证 | 2026-12-28 · 基线 `716b0cc` | [PGS CLI 0.5.0](../development/pgs-cli.md) 分应用开发签名、独立专注时钟、前台精准指针与失焦保护 | 主机回归 25 项；Windows 经 SSH 的 noVNC 实际操作、ADB 只读核对；板端隔离根两版 ARM 安装、升级与回滚 | 未更换实机运行库，未在正式应用槽验证启动或精准输入 |
| A2.3 部分 / BoardDuet 授权模式 | 2026-12-28 · 本地 `6ca8225` | [PGS CLI 0.4.0](../development/pgs-cli.md) 识别完全接管和每次询问，版本、文件、截图与部署可共用同一程序入口 | Linux 主机 CLI、截图、部署 20 项；跨仓 SSH/TLS 与真实 CLI 7 项通过，设备为模拟或临时根目录 | 未验证 Windows 实板，不代表固件已升级 |
| A2.3 / A4.1 / A6.3 部分 · 应用规范 | 2026-12-28 · 基线 `9da7965`，验证至 `3db9d92` | [PGS CLI 0.6.0](../development/pgs-cli.md)、[应用规则](../../apps/AGENTS.md)、[CI 检查](../ci.md)。修正键盘主题解析、无效引用和应用排序；旧示例与新番茄钟分别提交 | 干净导出核对 10 应用、291 个格式文件，CLI 等 33 测试通过；10 应用 PC 与 ARM 构建、ARM 暂存树核对通过；两主题模拟首屏/退出、解析 ASan/UBSan、设置 10+3 测试、默认 ARM 安装及包回归通过 | 本地验证，未推送、未在 GitHub Actions 上运行，未操作真机。未改变默认 7 应用发布集 |
| A2.3 / A6.3 · 校验与排版分离 | 2026-12-28 · `c11cc53` | PGS 只核对工程内容；单独的 [app-format](../../tools/ci/check-format.sh) 用 clang-format 和 jq 做只读排版检查 | 本地 10 个应用、270 个 C/H 和 21 份 JSON 通过；故意改动排版时 PGS 通过、排版检查失败，文件未改写；CLI 等 32 项回归通过 | 未运行远端 Actions |
| A6.3 · JSON 排版 | 2026-12-28 · `c6c035f`、`acfe2fc` | VS Code 与 [CI](../ci.md) 共用锁定的 Prettier，C/H 保留 clang-format，PGS 只校验内容 | 干净导出安装依赖并通过全量检查；21 份 JSON 的值、类型、键顺序不变；排版反例按语言被拦截 | 本地复测，未触发远端 Actions |

只有方案、没有实现，或只有实现、没有达到该任务验收条件时，保留在[待办](todo.md)。文档任务按文档范围验收，不把文档中描述的功能计为完成。
