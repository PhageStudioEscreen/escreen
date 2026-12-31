# EScreen / Copilot

以 [AGENTS.md](../AGENTS.md) 为跨工具协作约定。从 EScreen 仓库根目录启动；按任务读取[文档导航](../docs/README.md)，不要猜测还在路线图中的命令已经存在。

- 先核对任务编号、基线及写入范围。需要分工时按[协作指南](../docs/development/agents.md)选择角色，只传本次任务的接口和验收条件，不让多个会话改同一个入口。
- 开发应用先读[编号规则](../apps/AGENTS.md)。用 `tools/escreen check --all` 校验工程；排版另用 `tools/ci/check-format.sh`（clang-format 和 Prettier）检查。
- 新建或开始修改应用时，将目标应用 `base/info.json` 的当前 `version` 标成开发版，如 `0.1.1 → 0.1.1-dev`。后缀只加一次，后续迭代保留，纯查看、运行和诊断不改号。仅当实际修改 pgs_core 时，同时给 `cmake/pgs-runtime.cmake` 的 `PGS_CORE_VERSION` 加一次 `-dev`，并同步目标应用的 `dependencies.pgs_core.version`。
- PC 模拟用独立数据，不依赖 SDK；不要碰正在使用的 noVNC、真实设备、用户分区或主机系统总线。实板改动遵循[实板约束](../docs/dev-handoff.md#内核改动硬性限制)。
- 新增普通应用时，在 [release.json](../release.json) 中显式写入 `true`，在 [preinstall.json](../preinstall.json) 中显式写入 `false`。新应用默认发布、不预装；若明确不发布，两处都写 `false`。预装必须是发布的子集。改名、删除同步更新两份清单，运行 `python3 -B tools/ci/release_manifest.py --lint`。普通构建 `PGS_APPS` 不决定发布，桌面 `menu` 是固定系统组件。
- 回复给出已验证和未验证的结论，涉及本地与公开版本时标明各自证据。审查给出文件位置、影响和复现方法。
