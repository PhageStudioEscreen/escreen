# EScreen 文档

[项目首页](../README.md) · [实板设置后端总计划](setting-device/README.md) · [设置使用指南](settings.md)

## 开发与交付

| 任务 | 入口 |
| --- | --- |
| 编译、预览和联调 | [构建指南](build.md) · [PC 模拟器](../sim/README.md) · [内核改动边界与桌面调试](dev-handoff.md) |
| 了解进程、运行库和应用 | [系统架构](architecture.md) · [内置应用](apps.md) · [新应用开发](new-app.md) · [应用编号规则](../apps/AGENTS.md) · [PGS CLI](development/pgs-cli.md) |
| 调整设置界面、核对实板 | [设置应用架构](setting-architecture.md) · [联调与实板验收](setting-handoff.md) |
| 打包、更新和回滚 | [软件包与软件源](packages.md) · [CI 与发布](ci.md) |

## 开源路线图

| 我想了解 | 入口 |
| --- | --- |
| 专业开发者和零基础智能体用户分别要能做到什么 | [目标与验收场景](roadmap/goals.md) |
| 哪些能力已实现，哪些只在特定环境验证过 | [已完成与证据](roadmap/done.md) |
| 下一步做什么、如何交接 | [待办与交接](roadmap/todo.md) |
| 如何选择 Copilot 角色、创建同级工作树和隔离模拟器 | [多智能体协作操作指南](development/agents.md) |

## 实板设置后端

每个阶段的 README 是本阶段入口，正文按主题拆分。跨阶段设计见 [SDK 与配置归属](setting-device/platform.md)和[模块接口与联调约定](setting-device/contracts.md)。

| 阶段 | 开发文档 | 验收与回退 |
| --- | --- | --- |
| 1 | [系统服务与配置](setting-device/phase1/README.md) | 1.91 [偏好链路验证](setting-device/phase1/verification.md#验收记录) |
| 2 | [显示与本机信息](setting-device/phase2/README.md) | 1.91 [原版内核验收](setting-device/phase2/evidence.md#第二阶段验收复核) · [验证与回退](setting-device/phase2/verification.md) |
| 3 | [键盘与共享电池](setting-device/phase3/README.md) | 1.91 [增量部署记录](setting-device/phase3/verification.md#实板记录) · [现场补测](setting-device/phase3/README.md#现场补测清单) |
| 4 | [WLAN](setting-device/phase4/README.md) | [验收方案](setting-device/phase4/verification.md) |
| 5 | [USB 设备模式与共享网络](setting-device/phase5/README.md) | [验收方案](setting-device/phase5/verification.md) |
| 6 | [蓝牙中心设备](setting-device/phase6/README.md) | [验收方案](setting-device/phase6/verification.md) |
| 7 | [音频与麦克风](setting-device/phase7/README.md) | [验收方案](setting-device/phase7/verification.md) |
| 8 | [语言、时间与电源](setting-device/phase8/README.md) | [验收方案](setting-device/phase8/verification.md) |

第 4–8 阶段为开发设计，SDK 中有组件或模拟器中有页面不代表实板已接通。实际进度以[总计划](setting-device/README.md)和对应阶段的验证记录为准。
