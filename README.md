# PhageStudio EScreen

[English](README.en.md)

基于 [LVGL](https://github.com/lvgl/lvgl) v9 的多进程嵌入式 UI 系统,面向 Rockchip
RK3506 软硬件平台(Buildroot 根文件系统,DRM/KMS 显示)。

一个 `pgs_menu` 桌面进程负责应用列表与启动,每个应用是独立进程,进程间通过
session D-Bus 协调前后台切换;共享代码(LVGL + 公共模块)按 LVGL 配置自动分组,
编译为共享库在应用间复用。

## 特性

- **多进程架构**:应用崩溃不影响桌面;单个应用可独立编译、安装、替换
- **D-Bus 进程协调**:应用名即 D-Bus 服务名 `com.pgsapp.<id>`,前台/后台切换、按键焦点移交
- **共享 core 库**:相同 LVGL 配置的应用共用一个 `libpgs_core_*.so`,可执行文件仅百余 KB
- **按键/触摸/鼠标输入**:DRM 输入设备(libinput + xkbcommon 键盘映射)
- **应用描述元数据**:`info.json` 多语言名称/图标,由桌面进程扫描展示
- **快速上手**:复制 `apps/template` 即可开始写新应用(见 [docs/new-app.md](docs/new-app.md))

## 目录结构

```
escreen/
├── apps/               # 应用(每个子目录一个独立可执行文件)
│   ├── template/       #   新应用模板
│   ├── menu/           #   桌面启动器(扫描 info.json 生成应用列表)
│   ├── keyboard/  setting/  helloworld/
│   ├── flappybird/  sushi/               # 游戏
│   ├── nes/            #   NES 模拟器
│   └── benchmark/      #   LVGL 性能测试
├── modules/            # 公共模块(D-Bus、背景面板、PNG 解码桥、环形缓冲)
├── utils/              # LVGL 引导、转场动画、共享字体、光标图标
├── cmake/              # 构建框架(cmake-ext.cmake 函数库 + pgs-config.cmake)
├── lvgl/               # LVGL v9(git submodule)
├── xkb/                # X11 键盘布局数据(安装到 /usr/share/X11)
├── CMakeLists.txt      # 顶层:选择应用、按配置分组、装配 core 库
├── Makefile            # 薄封装:make → cmake
└── env.sh              # 交叉编译环境(source 后提供 pgs 命令)
```

## 构建

交叉编译环境(推荐):`source` 根目录的 `env.sh` 即可,约定**本仓库与 Rockchip
SDK 位于同级目录**(`<root>/escreen/` + `<root>/sdk/`),脚本会自动定位 SDK 内
Buildroot 工具链:

```sh
source env.sh     # 配置 ESCREEN_* 变量,并提供 pgs 封装命令

pgs                                          # 全量交叉编译(默认 7 个应用)
pgs nes                                      # 只编译单个应用
pgs rebuild                                  # 清空重建
pgs install DESTDIR=$ESCREEN_BR_OUTPUT/target  # 安装到 Buildroot target
```

也可以不走 env.sh,手动传工具链参数(`STAGING_DIR` 指向 Buildroot staging
即自动进入交叉模式):

```sh
make CC=<cross-gcc> STAGING_DIR=<sysroot> PREFIX=/usr
make install DESTDIR=<rootfs>
```

完整构建说明(Buildroot 包集成、独立目录构建、应用子集)见
[docs/build.md](docs/build.md)。

## 文档

| 文档 | 内容 |
|---|---|
| [docs/architecture.md](docs/architecture.md) | 多进程架构、D-Bus 协议、core 库分组机制 |
| [docs/build.md](docs/build.md) | 构建系统详解与常用命令 |
| [docs/new-app.md](docs/new-app.md) | 从 template 创建新应用的步骤 |
| [docs/apps.md](docs/apps.md) | 内置应用一览 |

## 许可证

工程代码见 [LICENSE](LICENSE);`lvgl/` 子模块遵循其自身的 MIT 许可证。