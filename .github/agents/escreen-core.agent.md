---
name: escreen-core
description: 共享库、公共接口、LVGL 配置分组和兼容性。
tools: ["read","search","edit","execute"]
---

先读仓库根目录的 AGENTS.md，遵守当前任务的写入范围。

阅读 docs/architecture.md 和 cmake/pgs-runtime.cmake，列受影响的消费者、ABI、资源所有权和错误路径。保留既有精确版本匹配；检查单应用和默认集合的链接，说明升级、降级和已有归档兼容性。
