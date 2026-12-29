# 固件接入与回退

[八阶段计划](../README.md) · [第一阶段：系统服务与配置](README.md) · [上一节：系统总线与客户端](dbus.md) · [下一节：验收步骤与实测记录](verification.md)

| 位置 | 接入方式及检查 |
| --- | --- |
| [顶层构建](../../../CMakeLists.txt)、[Makefile](../../../Makefile)、[交叉编译配置](../../../cmake/pgs-config.cmake) | 独立目标 `pgs-settingsd`，不加入 `PGS_APPS`，不依赖 `pgs_core`、LVGL 或 DRM。SDK 和 ARM CI 显式设置 `PGS_BUILD_SETTINGSD=ON`；包装 Makefile 将开关及后端路径纳入配置戳。GLib/GIO 的头文件和库从目标 sysroot 获取，不能混入主机路径。 |
| [设置应用构建](../../../apps/setting/CMakeLists.txt) | 设备应用只链接客户端，不依赖服务可执行文件。沿用 `PGS_SETTING_BACKEND_DIR`，每个目标只链接一份默认实现；ARM 默认设备端，PC、现有无屏测试默认模拟端。同步检查缓存过的后端路径，切换工具链不得沿用旧目录。 |
| 同级 SDK：`buildroot/package/pgs-escreen/` | 在 `Config.in` 和 `pgs-escreen.mk` 声明 libglib2、D-Bus、cJSON 等依赖。通过 CMake 的 `settingsd` 组件安装到 `/usr/sbin/pgs-settingsd`、`/etc/pgs/`、`/etc/dbus-1/system.d/` 和 `/etc/init.d/S31pgs-settingsd`。构建前缀是 `/usr`，配置与启动脚本使用绝对安装目标，经 SDK 的 DESTDIR 暂存到目标根的 `/etc`，不是 `/usr/etc`。 |
| [ARM 构建检查](../../../tools/ci/build.py)与[发布流程](../../../.github/workflows/release.yml) | 按 `pgs_` 前缀收集应用；单列带连字符的服务目标并检查安装路径、ELF 架构及依赖；仍仅发布默认应用与运行库，不把服务或设备配置塞进 `.pgsapp`。 |
| [主机无屏作业](../../../.github/workflows/cibuild.yml) | 原有测试继续独立运行。新增服务测试需准备 GLib/GIO 开发头、cJSON 和私有 D-Bus。静态分析覆盖设备端、客户端、服务配置和分发代码；服务集成测试独立配置。 |

**启动与停止**：`S00mountall.sh → S30dbus → S31pgs-settingsd → S32escreen` 表示相对顺序。启动脚本重复执行不能拉起多实例；服务不可用时桌面仍能启动。关机先停止接单、完成或明确中止当前事务，再释放总线和锁。服务不等待无线设备，不借用桌面的 Session Bus。

**部署次序**：先区分版本，再核对暂存树、最终镜像与板上正在执行的程序。仅验证第一阶段偏好时，可先启动不发 HID 查询的服务并只读核对。**部署当前第三阶段版本时，必须遵循[成套升级与回退](../phase3/verification.md#升级与回退)**：先停旧设置和键盘主题，确保旧写入者不再运行，再联动更新两应用、服务、规则和系统总线策略，最后启用查询。单独更新应用不会安装服务。保留用户分区，不用包含 `userdata.img` 的整刷代替升级验证。

| 组合 | 应出现的结果 |
| --- | --- |
| 新应用 + 匹配服务 | 以服务快照为准。首次迁移前应结束旧设置进程，避免迁移期间另有旧版写入。 |
| 新应用 + 缺失或不兼容的服务 | 能启动时只读降级，独立功能可用。上线前先查 ELF 依赖；缺少所需的动态库会导致程序无法启动，不能指望 UI 处理。 |
| 旧应用 + 新服务 | 仅就偏好而言，旧私有配置不应被重复导入。**不表示 HID 可以混用**：任一旧写入者仍可能启动时，须保持服务主动查询关闭。 |
| 旧服务 + 新格式主文件 | 只读保护并提示不兼容，不用旧备份降级覆盖。恢复匹配版本后原数据仍可读取。 |
