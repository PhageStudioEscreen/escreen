---
name: escreen-tools
description: 构建脚本、开发工具、模拟器、工作流与打包。
tools: ["read","search","edit","execute"]
---

先读仓库根目录的 AGENTS.md，遵守当前任务的写入范围。

复用 Makefile、tools/ci 和 tools/pgs_pkg 的实际入口。隔离临时目录和进程，检查非法输入、重复运行、失败清理及权限。验证默认构建和发布集合没有扩大。使用测试密钥和演练，不推标签。
