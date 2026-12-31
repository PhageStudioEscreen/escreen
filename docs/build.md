# 构建指南

本文档描述 escreen 的构建系统:构建框架的组成、常用命令、交叉编译以及与
Buildroot 的集成方式。

> **[内核改动硬性限制](dev-handoff.md#内核改动硬性限制)**：含设备树、内核配置及构建时注入的补丁。必须先验证原版并证明改动必要，向用户单列改动和验证结论。重建根文件系统不等于需要换内核或刷机。

## 构建框架组成

构建需要 CMake 3.19 或更高版本，以便直接解析和校验 JSON 清单。主要文件：

| 文件 | 职责 |
|---|---|
| `Makefile`(顶层) | 薄封装:把 `CC` / `STAGING_DIR` / `PREFIX` 等变量转发给 CMake |
| `cmake/cmake-ext.cmake` | 细粒度声明函数:`pgs_app_src()` / `pgs_app_inc()` / `pgs_core_src()` … 及 `*_glob`、`*_ifdef`/`*_ifndef` 功能开关变体 |
| `cmake/pgs-config.cmake` | 工程配置:staging 头文件路径、编译选项、外部库清单、`pgs_app()` 与安装清单 |
| [pgs-runtime.cmake](../cmake/pgs-runtime.cmake) | 共享库版本、配置分组、归档库校验及运行时搜索路径 |

源码归属遵循"谁使用谁声明":

- `modules/`、`utils/` 每个目录有自己的 `CMakeLists.txt`,用 `pgs_core_*()` 把自己
  的文件登记进全局注册表,最终汇入共享 core 库;
- `apps/<app>/CMakeLists.txt` 用 `pgs_app(<name>)` 声明应用目标,随后**显式**列出
  `main.c`、源码与 include 路径;
- LVGL 是 git submodule,其源码由 `pgs-config.cmake` 统一登记,子模块内部不改。

一个典型的应用 `CMakeLists.txt`(`apps/nes/CMakeLists.txt` 摘要):

```cmake
cmake_minimum_required(VERSION 3.19)
if(NOT DEFINED PGS_CONFIG_INCLUDED)      # 独立构建时的引导
    project(pgs_nes C)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
    include(pgs-config)
endif()

pgs_app(nes)                # 创建空目标 pgs_nes

pgs_app_inc(src)            # include 路径,显式声明
pgs_app_src(main.c)         # 入口,显式声明

pgs_app_inc(nes_lib assets)
pgs_app_def(LV_USE_100ASK_NES=1)
pgs_app_src(src/nes_app.c)
pgs_app_src_glob("nes_lib/*.c")
```

## 常用命令

以下均在 `escreen/` 目录执行。

```sh
make                        # 配置 + 构建默认 7 个应用(build/ 目录)
make nes                    # 只构建 nes(等价于 -DPGS_APPS="nes" 重新配置)
make PGS_APPS="menu helloworld"  # 一次配置两个应用；make menu helloworld 会分别配置
PGS_APPS="nes benchmark" make   # 环境变量方式指定子集
stage="$(mktemp -d)" && make install DESTDIR="$stage" PREFIX=/usr  # 仅暂存到新目录
make rebuild                # 清空本地构建目录后重建
```

直接用 CMake 也可以:

```sh
cmake -B build -DPGS_APPS="nes benchmark"
cmake --build build -j$(nproc)
cmake --build build --target pgs_nes     # 单应用目标
```

## 交叉编译

在仓库根目录用 Bash 加载 [env.sh](../env.sh)。`pgs` 会把同级 SDK 的 CMake、ARM 编译器和 sysroot 一起传给 Make。下面只安装到新的临时目录，不改 SDK 的 `target/` 或设备：

```bash
source ./env.sh &&
stage="$(mktemp -d)" &&
pgs install DESTDIR="$stage"
```

需要限定应用时，在同一条命令中指定，例如 `pgs install PGS_APPS=keyboard DESTDIR="$stage"`。用全新目录核对安装结果，避免混入其他构建的文件。普通应用构建不含独立设置服务；需要时追加 `PGS_BUILD_SETTINGSD=ON`。

直接调用 Make 时也须在安装命令中传入交叉编译参数。单独执行没有这些参数的 `make install` 会按主机环境重新配置。

```sh
O="$(realpath ../sdk/buildroot/output/rockchip_rk3506_pgs)" &&
stage="$(mktemp -d)" &&
make install CMAKE="$O/host/bin/cmake" \
    CC="$O/host/bin/arm-buildroot-linux-gnueabihf-gcc" \
    STAGING_DIR="$O/staging" PREFIX=/usr DESTDIR="$stage"
```

产物布局:

| 安装路径 | 内容 |
|---|---|
| `/usr/lib/pgs/apps/<id>/` | 独立应用包：`pgs_<id>`、`info.json`、`icon.png`、`resources/` 和 `com.pgsapp.<id>.service` |
| `/usr/lib/pgs/fonts/` | 所有应用共用的 OPPOSans 字体 |
| `/usr/lib/pgs/libs/pgs_core/<版本>/` | 对应版本的共享 core，按 LVGL 配置区分 SONAME，详见[运行库](architecture.md#core-库分组机制) |
| `/usr/share/dbus-1/services/com.pgsapp.<id>.service` | 指向包内服务文件的相对符号链接 |
| `/userdata/pgs/apps/<id>/` | 运行时创建的用户配置、存档和日志，不属于安装包 |
| `/usr/share/X11` | xkb 键盘布局数据 |

组件暂存目录用于开发与镜像集成。要生成可发布的 `.pgsapp`、`.pgslib` 和签名清单，使用[软件源发布工具](packages.md)。

### 系统设置服务

SDK 包和 ARM CI 传入 `PGS_BUILD_SETTINGSD=ON`，也可在有交叉工具链的环境用 `pgs PGS_BUILD_SETTINGSD=ON` 构建。普通 Make 默认不启用该独立目标。设备设置应用只链接静态客户端与目标 sysroot 的 GIO，不需要先构建服务。固件安装额外包含 `/usr/sbin/pgs-settingsd`、`/etc/init.d/S31pgs-settingsd`、`/etc/dbus-1/system.d/com.pgs.Settings1.conf` 和 `/etc/pgs/{defaults,hardware}.json`。这些文件不进入应用包。详见[安装和验收](setting-device/phase1/deployment.md#固件接入与回退)。

## 单应用升级与旧数据迁移

在 `escreen/` 根目录执行：

```sh
source env.sh
pgs bundle-setting   # 仅设置应用包与 D-Bus 注册链接
pgs bundle-libs      # 仅当前构建选中的共享运行库
```

每个命令分别打印独立暂存目录，也可指定空的 `DESTDIR`。应用包不会携带其他应用、字体或共享库。首次安装或升级库时先部署所需的版本目录，再替换应用包；不要删除仍被旧应用依赖的版本。安装前缀在配置时确定，`DESTDIR` 仅用于暂存。

所有应用在 `base/info.json` 的 `dependencies.pgs_core.version` 指定完整版本。若某个应用依赖的版本不是本份源码的版本，可用 `pgs PGS_CORE_ARCHIVE=/path/to/archive bundle-setting`。归档目录应包含 `pgs_core/<版本>/<精确 SONAME>`，可直接使用之前暂存的 `usr/lib/pgs/libs` 目录。缺件、错误 SONAME 或配置不匹配将阻止构建，不回退到别的版本。构建新镜像时应一起提供旧应用仍需要的归档。增量同步不会删除旧版库目录。

**从旧版首次迁移**：先备份原数据，在旧系统仍可访问且 `/userdata` 已挂载时运行 [migrate-pgs-data.sh](../tools/migrate-pgs-data.sh)（例如将脚本复制到板端临时目录后用 `sh` 执行）。也可传入包含旧 `usr/` 与已挂载 `userdata/` 的绝对根目录在主机上迁移。脚本只复制桌面配置、主题选择、最高分、当前 ROM 和 SRAM 存档，转换旧选择路径，不删除原文件，也不覆盖已有新数据。刷写时保留用户分区或从备份恢复。仅重建 SDK 不能迁移实板数据。

从未版本化的旧布局首次迁移时，需要同时更新桌面、全部应用、公共库、字体、D-Bus 注册链接和 `S32escreen`。随后升级时先确认目标库就绪，停止目标应用，将新目录放在同一文件系统的隐藏暂存目录，核对清单与入口后整体替换并保留旧包以便回滚。不要把用户目录放进应用包，也不要把新资源直接叠加到旧包。标准 D-Bus 链接目标不随版本变化。检查单独的应用包时，可给下方安装检查脚本传入 `--runtime-root <包含共享库的根文件系统>`。详见[路径字段和数据归属](architecture.md#应用元数据)。

## 单应用构建

只改一个应用时，在仓库根目录指定应用 ID 即可。`PGS_APPS` 不要求应用已注册 Make 快捷目标，也不会修改默认构建集。

```bash
# PC 模拟器：只编译，不启动
make sim PGS_APPS=keyboard
```

```bash
# ARM：先完成同级 SDK 构建
source ./env.sh
pgs PGS_APPS=keyboard build
```

也可以用 `cmake -S apps/keyboard -B build-sim/keyboard` 单独配置主机目标。各应用仍引用仓内的 `cmake/`、共享模块和子模块，不能把应用目录移出仓库独立编译。新增应用见[模板指南](new-app.md)。

## Buildroot 集成

先核对同级 SDK。`device/rockchip/.chips/rk3506/` 下应有[对应机型的板级配置](../README.md#2-首次构建-sdk)，Buildroot 还需提供 `configs/rockchip_rk3506_pgs_defconfig` 和下面的包。若缺失，请核对 SDK 版本及配套补丁，不要用另一机型的配置替代。

### 固件预装应用

在 EScreen 根目录的 [preinstall.json](../preinstall.json) 中按应用 ID 设置 JSON 布尔值。
例如 `"pomodoro": true` 预装番茄钟，改为 `false` 后下一版固件不再预装。不要把
`true`、`false` 写成字符串。每个普通应用都必须显式登记，新应用默认在 [release.json](../release.json) 写 `true`、在预装清单写 `false`，预装不得超出发布范围。
`menu` 是固定系统入口，构建时自动排在第一位，不列入两份应用清单。启动设置服务不依赖是否预装设置界面。

从同级 SDK 根目录运行（首次先用 `./build.sh lunch` 选板）：

```sh
./build.sh rootfs    # 更新系统盘，输出 rockdev/rootfs.img
# 或
./build.sh           # 构建整套板级固件，含出厂 userdata 镜像
```

`pgs-escreen` 每次检查同级 EScreen 工作区的构建输入，包含未提交的源码、资源和清单。
只同步发生变化的文件，CMake 复用已有对象。新安装树在临时目录生成，再更新 Buildroot
的 `target/`；取消预装时一并移除旧包和对应 D-Bus 链接。无需先手动执行
`pgs-escreen-rebuild`。这不会操作实机，也不会清除用户分区。只重打应用包、执行
`./build.sh firmware` 或更改设备上的文件都不能代替重新构建 rootfs。

在 EScreen 根目录可用 `pgs PGS_PREINSTALL=ON PGS_BUILD_SETTINGSD=ON build` 单独复核
固件选择。普通 `make`、显式 `PGS_APPS` 和模拟器仍单独选择应用，
预装开关不代表上传或发布。新增构建依赖应同时更新 SDK 的
`buildroot/package/pgs-escreen/{Config.in,pgs-escreen.mk}`。不要并发写同一个 Buildroot 输出。

在 `escreen/` 根目录可用[安装检查](../sim/tools/test_pgs_install.py)核对生成的目录、清单、可执行权限、服务链接和启动入口。迁移回归只使用临时目录，不改动指定的安装树：

```sh
python3 sim/tools/test_pgs_install.py ../sdk/buildroot/output/rockchip_rk3506_pgs/target
python3 -B -m unittest tools.tests.test_preinstall
```

依赖由 `.mk` 的 `PGS_ESCREEN_DEPENDENCIES` 声明，除原有图形、输入与多媒体库外，还包括设置服务所需的 libglib2、D-Bus、cJSON 和包管理所需的 Python 3、OpenSSL、CA 证书。链接采用 `-Wl,--as-needed`，只有
真正被引用的库会进入可执行文件的 `DT_NEEDED`。

## 新增/调整构建声明

- 应用增删源文件:改 `apps/<app>/CMakeLists.txt` 的 `pgs_app_src*()` 列表
 (**不使用 glob 自动收录**,新文件必须显式加,或对该目录改用 `pgs_app_src_glob`)
- 需要 LVGL demos(如调用 `lv_demo_widgets()`):在应用 CMakeLists 里
  `set(PGS_DEMOS_NEEDED 1)` 后再调 `pgs_app()`
- 应用级 LVGL 配置差异:写在 `apps/<app>/src/lv_conf_self.h`(叠加在
  `apps/lv_conf.h` 基础配置之上);内容不同会自动分组到不同 core 库
