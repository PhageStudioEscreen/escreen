# EScreen 开源路线图 · 已完成与证据

[文档目录](../README.md) · [目标与验收场景](goals.md) · [待办与交接](todo.md)

本页区分仓库能力、构建验证和设备验收。某项工具可用，不代表整条开发路径或正式发行已经验收。

## 工程能力

| 编号 | 已实现 | 入口与边界 |
| --- | --- | --- |
| D01 | 桌面读取应用清单，通过会话 D-Bus 交接前台 | [进程与运行库](../architecture.md) · [应用列表](../apps.md)。独立进程不等于权限隔离。 |
| D02 | 按应用选择构建目标，按版本和 LVGL 配置分组运行库 | [构建指南](../build.md) · [默认集合](../../CMakeLists.txt)。番茄钟、性能测试和模板需显式选择。 |
| D03 | Linux SDL2 单应用模拟、无屏网页预览、隔离数据和输入 | [模拟器](../../sim/README.md) · [独立会话](../development/agents.md#3-隔离预览)。PC 不需要 SDK。 |
| D04 | 仓内手工复制模板、改名和显式构建 | [新应用指南](../new-app.md)。模板是空容器，不是生成器或可交互示例。 |
| D05 | 签名软件源、离线安装、升级与应用回滚 | [包管理](../packages.md) · [安装实现](../../tools/pgs_pkg/install.py)。回滚应用不恢复用户数据，也不更新系统服务。 |
| D06 | 应用结构、排版、键盘主题、设置回归和默认 ARM 安装树检查 | [CI 作业](../ci.md) · [ARM 构建](../../tools/ci/build.py)。源码检查包含可选应用，默认发布集未扩展。 |
| D07 | 临时密钥演练、标签发布与下载校验 | [发布工作流](../../.github/workflows/release.yml)。手动演练不发布，推标签会真实发布。 |
| D08 | 中英文入门、开发和维护说明 | [中文](../../README.md) · [English](../../README.en.md) · [开发文档](../README.md)。两类用户的独立上手验收仍见 A4.3。 |

## 设置与实板

| 编号 | 已验证范围 | 证据和限制 |
| --- | --- | --- |
| D09 | 服务、偏好持久化、通知及异步重置 | [第一阶段](../setting-device/phase1/verification.md#验收记录)：含 1.91 偏好链路。 |
| D10 | 亮度、自动变暗、息屏唤醒与本机信息 | [第二阶段](../setting-device/phase2/evidence.md#第二阶段验收复核)：1.91 原版内核通过，不外推到 2.29。 |
| D11 | 键盘查询、共享电池缓存及应用接入 | [第三阶段实测](../setting-device/phase3/verification.md#实板记录)：1.91 增量部署；充电切换、实体重插和 Monitor 唤醒与收键[仍待补测](../setting-device/phase3/README.md#现场补测清单)。 |
| D12 | 设置静态分析、无屏测试、私有总线及 sanitizer 回归 | [工作流](../../.github/workflows/cibuild.yml) · [服务测试](../../services/settingsd/tests/)。不替代真实外设验证。 |
| D13 | 实板分阶段设计、验证方法与回退顺序 | [阶段索引](../setting-device/README.md) · [模块契约](../setting-device/contracts.md)。第 4–8 阶段为设计，未接通实板控制。 |
| D14 | [应用网络代理后端](../setting-device/proxy.md) | HTTP、SOCKS5、Mixed 与桌面环境同步。1.91 实板已验证已保存的 Mixed 代理和 Google 统一延迟；USB ICS 切换和完整固件待验收。 |
| D15 | [时区与时制后端](../setting-device/phase8/clock.md) | 独立偏好、恢复及失败处理；1.91 实板回读北京 / 上海、24 小时。设置页保存、实板切换及断电恢复待验收。 |
| D16 | [独立发布清单与预检](../ci.md#发布清单与首发演练)及[个人发布工具](../../tools/pgs_publish.py) | 五项稳定应用和一个 ARM 运行库本地演练；[回环 HTTPS 测试](../../sim/tools/test_pgs_publish.py)覆盖首次安装、更新与离线回滚。未发布线上应用。 |

## 开发工具与应用验证

下表按能力保留有效证据。日期对应测试记录，不表示当前分支已通过远端 CI 或已发布。

| 任务 | 交付和验证 | 未覆盖范围 |
| --- | --- | --- |
| A2.3 | 2026-12-31：[安装确认接口](../development/install-confirmation.md)与[设置验证](../../apps/setting/docs/DONE.md)。软件源和本地安装按选中目标持锁复核；临时签名根交叉写入拒绝过期方案，独立模拟器及 ARM 暂存树验证通过。 | 未上板、未测断电和真实官方源；旧命令单独指定包摘要不绑定原状态。 |
| A4.1 / A4.2 | 2026-12-24：[项目角色和隔离预览](../development/agents.md)在 Linux 识别九个角色，使用已有 PC 产物完成[双工作树测试](../../tools/tests/test_agent_sessions.py)。 | 未验证零基础用户独立完成全流程。 |
| A3.1 | 2026-12-27：[复制模板](../new-app.md)验证了重名拒绝、PC 编译、私有 Xvfb 启动和 ARM ELF。 | 未生成可交互首屏，未上板。 |
| A2.3 | 2026-12-28：[PGS CLI](../development/pgs-cli.md)支持交叉环境诊断、应用检查、签名打包和授权设备操作。[账户签名测试](../../tools/tests/test_enrollment.py)覆盖打包前授权、两应用复用、范围与停用；Windows 接板机经 SSH 核对账户公钥，ESCREEN 1.91 实机通过模板 0.1.0 新装及番茄钟 0.1.4 更新预检。 | 本轮实机未安装或回滚；安装与回滚证据来自隔离测试根。 |
| A2.3 | 2026-12-29：[工作区清单](../../tools/tests/test_workspace.py)与[卸载测试](../../tools/tests/test_deployment.py)覆盖并发修改、服务链接和历史槽。Windows 经 Linux PGS CLI 0.8.0 向 ESCREEN 1.91 编译安装示例 0.1.0，核对安装后卸载本次新增副本，原有七个应用及桌面保留。 | 未在用户实机上卸载内置应用或正在运行的应用。 |
| A2.3 | 2026-12-29：[实机清单](../../tools/pgs_pkg/deployment.py)独立列出已安装槽，不扫描暂存包和回滚副本。[回归](../../tools/tests/test_deployment.py)覆盖无效候选。Windows 未连接编译机时读出 ESCREEN 1.91 七个应用，核对卸载预检。 | 板上仅在隔离根中执行卸载；未删除用户应用，未接入在线目录。 |
| A2.3 | 2026-12-29：[开发版本](../development/pgs-cli.md#开发版本和工作区对比)与[迭代测试](../../tools/tests/test_development.py)。真实 SDK 构建模板 0.1.0-dev，分别使用 0.1.1 和 0.1.1-dev 核心。ESCREEN 1.91 临时根中验证同一开发签名、同号不同内容安装和回滚预检。 | 未替换正式应用和运行库；实际新运行库仍需核对授权及精确槽位。 |
| A2.3 | 2026-12-29：[开发前原版保护](../packages.md#保留开发前的原版)和[恢复测试](../../tools/tests/test_deployment.py)。ESCREEN 1.91 隔离根验证真实 ARM 模板 0.1.0、三次不同内容的 0.1.0-dev 和离线恢复，原版目录摘要一致且个人数据保留。另以 0.9.0-dev 迭代两次，正式版备份 0.1.0 → 0.1.2 → 0.1.3，全程未替换开发版目录及服务入口；开发版回滚后可离线恢复 0.1.3。[本地包和签名目录测试](../../tools/tests/test_development.py)及[回执检查](../../tools/tests/test_escreen_cli.py)通过。实机包管理器已更新，七项已有应用通过只读检查。 | 未替换实机用户应用，未对接真实官方源，未做断电注入。 |
| A2.3 / A5.4 | 2026-12-28：[应用自动切换](../../tools/pgs_pkg/launch.py)通过[预检与前台变化测试](../../tools/tests/test_deployment.py)。ESCREEN 1.91 上经 Windows BoardDuet 和 ADB 执行番茄钟 0.1.3 → 你好世界 0.1.0 → 番茄钟，两次均收到 `running` 且已核对画面，无需手动回桌面。 | 完全接管实测；逐次确认和拒绝在隔离测试中验证。需配套桌面、支持退出交接的应用和 pidfd；不保留未保存的运行进度。 |
| A5.1 / A5.4 | 2026-12-28：[启动页](../../utils/pgs_startup.c)自图标首帧起至少 1 秒，准备时间计入；[启动回归](../../sim/tools/test_startup.c)和独立模拟通过。1.91 测试板已更新六个普通应用并校验文件。 | 未逐一重启验证最终时长；桌面不等待。 |
| A5.1 / A5.4 | 2026-12-28：[实时预览](../../utils/pgs_preview.c)复用 JPEG 编码器、跳过重复重绘。主机及 ARM [离屏测试](../../sim/tools/test_preview.c)验证图像和前台交接；另测按下、拖动、释放。1.91 经浏览器预览游戏约 30 FPS。 | 应用取帧不等于面板刷新率。 |
| A2.3 / A4.1 / A6.3 | 2026-12-28：按[应用规则](../../apps/AGENTS.md)核对 10 个应用的 PC、ARM 构建和暂存树，键盘主题及设置回归、默认 ARM 安装和包测试通过。PGS 只校验内容，[独立排版检查](../../tools/ci/check-format.sh)用 clang-format 和 Prettier，排版反例可被拦截。 | 本地验证；[番茄钟](../../apps/pomodoro/docs/DONE.md)的模拟与实机状态单独记录。 |
| A2.3 / A4.1 | 2026-12-31：[双清单](../new-app.md#必填登记发布和预装清单)要求所有普通应用显式登记，预装是发布的子集。[校验与测试](../../tools/tests/test_preinstall.py)覆盖漏项、越界和增量构建。隔离 ARM 暂存树核对八个应用包、一份运行库、六个预装应用及固定桌面。 | 本地演练使用临时签名，未刷机；预装变更须重新构建固件才会生效。 |
| A2.3 | 2026-12-31：[开发者认证名录](../../developers/README.md)按完整公钥识别软件源与应用安装回执。[设置测试记录](../../apps/setting/docs/DONE.md)包含无屏、536×240 和 ARM 验证。 | 未公开提交真实申请，未在实板更新名录或更改任何信任。 |
| A2.3 | 2026-12-31：[认证申请工作流](../../.github/workflows/developer-application.yml)与[隔离回归](../../tools/tests/test_developer_application.py)覆盖自动标签、草稿去重、管理员可自批、Maintain 仅能审批他人、Ready 状态补审和失败回复。使用临时密钥、本地 Git 对象与模拟 GitHub API。 | 未在 GitHub 上创建真实申请或合并名录，启用条件见 [CI 文档](../ci.md#开发者认证工作流)。 |

## 登记规则

按任务编号记录可复现的结果、验证日期或版本、证据位置和未测范围。同一能力只保留有效结论；需要复现的机型、镜像、失败样例和回退条件留在对应专题。未通过的部分继续列在[待办](todo.md)，不把计划、旧构建或发布演练计为验收。
