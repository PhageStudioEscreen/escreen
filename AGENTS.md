# EScreen 协作约定

本仓库是 RK3506 上的 LVGL 多进程桌面，不是同级 SDK 或其他工具项目。先读本次任务对应的入口，无需重读全部历史。与用户沟通优先用中文，沿用所在模块的代码风格。

## 开始一项任务

1. 核对 `git rev-parse --show-toplevel`、`git status -sb`、`git rev-parse --short HEAD` 和子模块状态。辨认用户及其他会话的工作，保留已有修改。分支、任务和基线不符时先核实。
2. 确定一个可验收结果、写入范围、共享接口、成功和失败样例。开源任务见[待办](docs/roadmap/todo.md)，实板任务见[阶段索引](docs/setting-device/README.md)。用户临时任务无需先建立工单。
3. 同目录的子智能体优先只读。并行写入用独立 worktree，或明确互不重叠的文件；共享入口、CI、根构建声明和进度记录由一个集成者维护。不要把其他会话的未提交内容当作新工作树已有的文件。

## 按任务选入口

| 任务 | 先读 | 约束 |
| --- | --- | --- |
| 应用 / UI | [应用开发编号规则](apps/AGENTS.md)、[新应用](docs/new-app.md)、[架构](docs/architecture.md)、对应应用清单与源码 | 比对实际模板和运行库版本，应用版本与 core 分开；新增应用必须显式登记 release.json（默认 true）与 preinstall.json（默认 false）；未发布不得预装 |
| PC 预览 | [模拟器](sim/README.md)、[并行操作](docs/development/agents.md) | 无需 SDK；先用独立测试数据。不要停止用户的 VNC、复用其端口或向其注入按键 |
| 实板 / 系统服务 | [模块契约](docs/setting-device/contracts.md)、[交接](docs/dev-handoff.md) | 区分模拟、ARM 构建和真机证据；内核、设备树和内核配置改动须先证明必要性，单独告知改动和复测结果 |
| 构建 / 发布 | [构建](docs/build.md)、[CI](docs/ci.md)、[包管理](docs/packages.md) | 完整 SDK 与项目同级。不得并发写同一 Buildroot 输出；应用包不发布系统服务。推标签会真实发布 |

## 交付

- 使用最小相关测试，先复现问题，再修改、复测和检查差异。UI 至少核对首屏、输入和退出。未运行的测试注明原因；不得将配置存在、模拟结果或旧 CI 当作新版本实测。
- 按任务限制处理外部操作。预览不等于安装、刷机、推送或发布；测试不使用官方私钥。不在日志、示例和提交中写令牌、私人主机路径、邮箱或按键内容。worktree 隔离修改，不隔离系统权限。
- 提交前核对关键文件和 `git diff --check`（已暂存时也检查 `--cached`）。按授权范围提交。交接给出基线、改动路径、证据、未测项和恢复办法。路线图按[成果登记规则](docs/roadmap/done.md)更新。
