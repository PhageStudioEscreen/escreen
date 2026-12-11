# 构建指南

本文档描述 escreen 的构建系统:构建框架的组成、常用命令、交叉编译以及与
Buildroot 的集成方式。

## 构建框架组成

构建系统是 CMake(经 n32h4_sdk 风格的封装),由三个部分组成:

| 文件 | 职责 |
|---|---|
| `Makefile`(顶层) | 薄封装:把 `CC` / `STAGING_DIR` / `PREFIX` 等变量转发给 CMake |
| `cmake/cmake-ext.cmake` | 细粒度声明函数:`pgs_app_src()` / `pgs_app_inc()` / `pgs_core_src()` … 及 `*_glob`、`*_ifdef`/`*_ifndef` 功能开关变体 |
| `cmake/pgs-config.cmake` | 工程配置:staging 头文件路径、编译选项、外部库清单、`pgs_app()` 与 `pgs_core_create()` 入口 |

源码归属遵循"谁使用谁声明":

- `modules/`、`utils/` 每个目录有自己的 `CMakeLists.txt`,用 `pgs_core_*()` 把自己
  的文件登记进全局注册表,最终汇入共享 core 库;
- `apps/<app>/CMakeLists.txt` 用 `pgs_app(<name>)` 声明应用目标,随后**显式**列出
  `main.c`、源码与 include 路径;
- LVGL 是 git submodule,其源码由 `pgs-config.cmake` 统一登记,子模块内部不改。

一个典型的应用 `CMakeLists.txt`(`apps/nes/CMakeLists.txt` 摘要):

```cmake
cmake_minimum_required(VERSION 3.13)
if(NOT DEFINED PGS_CORE_LIB_FOR_APP)      # 独立构建时的引导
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
make menu helloworld        # 多目标同 make 语义,按 PGS_APPS 子集构建
PGS_APPS="nes benchmark" make   # 环境变量方式指定子集
make install DESTDIR=/tmp/rootfs PREFIX=/usr   # 安装
make clean && make rebuild  # 清空重建
```

直接用 CMake 也可以:

```sh
cmake -B build -DPGS_APPS="nes benchmark"
cmake --build build -j$(nproc)
cmake --build build --target pgs_nes     # 单应用目标
```

## 交叉编译

交叉编译时 `STAGING_DIR` 指向目标 sysroot(Buildroot 的 staging 目录,内含全部
第三方头文件与 `.so`)。给定 `STAGING_DIR` 后封装自动进入交叉模式:

```sh
O=/path/to/buildroot/output/<config>
make \
    CMAKE=$O/host/bin/cmake \
    CC=$O/host/bin/arm-buildroot-linux-gnueabihf-gcc \
    STAGING_DIR=$O/staging \
    PREFIX=/usr
make install DESTDIR=$O/target
```

产物布局:

| 安装路径 | 内容 |
|---|---|
| `/usr/bin/pgs_<app>` | 各应用可执行文件 |
| `/usr/lib/libpgs_core_<组>.so` | 共享 core 库(见 [architecture.md](architecture.md)) |
| `/usr/share/dbus-1/services/com.pgsapp.<app>.service` | D-Bus 服务描述 |
| `/usr/share/pgs/menu/`、`/usr/share/pgs/apps/<app>/` | 图标、`info.json`、resources |
| `/usr/share/X11` | xkb 键盘布局数据 |

## 独立目录构建(单应用)

每个应用可以完全脱离顶层树独立编译——适合只改一个应用、不想动整树的场景:

```sh
cd apps/keyboard
cmake -B build \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=arm \
    -DCMAKE_C_COMPILER=<cross-gcc> -DSTAGING_DIR=<sysroot>
cmake --build build
```

原理:各应用 `CMakeLists.txt` 开头有 standalone 引导块——当未被顶层 include 时
自行 `project()` + `include(pgs-config)`,并即时创建本应用的 core 库。

## Buildroot 集成

包定义在 SDK 内:`sdk/buildroot/package/pgs-escreen/pgs-escreen.mk`(generic-package)。
它把交叉工具链参数传给上面的封装 Makefile:

```
PGS_ESCREEN_MAKE_ARGS = CMAKE="$(HOST_DIR)/bin/cmake" CC="$(TARGET_CC)" \
                       STAGING_DIR="$(STAGING_DIR)" PREFIX="/usr"
```

重建:

```sh
cd sdk/buildroot
make O=output/rockchip_rk3506_pgs ARCH=arm pgs-escreen-rebuild
```

依赖的外部库由 `.mk` 的 `PGS_ESCREEN_DEPENDENCIES` 声明(host-cmake libdrm libpng
libinput libxkbcommon cjson ffmpeg dbus jpeg),链接采用 `-Wl,--as-needed`,只有
真正被引用的库会进入可执行文件的 `DT_NEEDED`。

## 新增/调整构建声明

- 应用增删源文件:改 `apps/<app>/CMakeLists.txt` 的 `pgs_app_src*()` 列表
 (**不使用 glob 自动收录**,新文件必须显式加,或对该目录改用 `pgs_app_src_glob`)
- 需要 LVGL demos(如调用 `lv_demo_widgets()`):在应用 CMakeLists 里
  `set(PGS_DEMOS_NEEDED 1)` 后再调 `pgs_app()`
- 应用级 LVGL 配置差异:写在 `apps/<app>/src/lv_conf_self.h`(叠加在
  `apps/lv_conf.h` 基础配置之上);内容不同会自动分组到不同 core 库