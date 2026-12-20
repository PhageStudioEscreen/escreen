# PhageStudio EScreen

[![CI Build](https://github.com/PhageStudioEscreen/escreen/actions/workflows/cibuild.yml/badge.svg?branch=master)](https://github.com/PhageStudioEscreen/escreen/actions/workflows/cibuild.yml) · [CI 与自动发布](docs/ci.md)

[English](README.en.md)

基于 [LVGL](https://github.com/lvgl/lvgl) v9 的多进程嵌入式 UI 系统,面向 Rockchip
RK3506 软硬件平台(Buildroot 根文件系统,DRM/KMS 显示)。

一个 `pgs_menu` 桌面进程负责应用列表与启动,每个应用是独立进程,进程间通过
session D-Bus 协调前后台切换;共享代码(LVGL + 公共模块)按 LVGL 配置自动分组,
编译为共享库在应用间复用。

每个应用（含桌面）独立安装在 `/usr/lib/pgs/apps/<id>/`，配置、存档等位于
`/userdata/pgs/apps/<id>/`。安装包不写用户分区。旧设备升级前请先看
[目录布局、单应用打包和旧数据迁移](docs/build.md#单应用升级与旧数据迁移)。

默认启用官方 GitHub 软件源，可在设置页添加自定义软件源（GitHub 仓库）或离线安装本地包。应用发布采用签名软件源：`.pgsapp` 为应用包，`.pgslib` 为共享库包。见[打包、GitHub Releases、软件源、离线安装与回滚](docs/packages.md)。

## 特性

- **多进程架构**:应用崩溃不影响桌面;单个应用可独立编译、安装、替换
- **D-Bus 进程协调**:应用名即 D-Bus 服务名 `com.pgsapp.<id>`,前台/后台切换、按键焦点移交
- **共享 core 库**:同版本、同 LVGL 配置的应用共用一个运行库。不同版本在 `/usr/lib/pgs/libs/pgs_core/<版本>/` 并存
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

## 本机模拟器(无开发板的 UI 预览)

`PC_SIM` 构建分支用 SDL2 窗口替代 DRM/libinput,在 PC 上原生运行 menu 等应用,
资源路径可通过环境变量覆盖(`PGS_SHARE_DIR` 指向 Buildroot target 的
`usr/lib/pgs` 即可显示真实应用列表和字体；`PGS_DATA_DIR` 单独指定可写根目录)。

```sh
make sim                                  # 主机构建 menu(默认 build-sim/)
make sim-run                              # 本机启动(需图形会话)
```

### 浏览器查看(主机无显示器时)

主机没有图形界面时,可用 Xvfb(虚拟显示)+ x11vnc + noVNC 把 SDL 窗口暴露到
网页,局域网内任意设备用浏览器查看并操作(键盘鼠标双向):

```sh
sudo ./sim/install-sim-deps.sh            # 一次性安装依赖(需要 root)
make sim-web                              # 启动:构建 + 虚拟显示 + VNC + 网页,
                                          # 前台实时打印日志,Ctrl+C 全部停止
make sim-web-detach                       # 启动后立刻返回(后台运行)
make sim-status                           # 查看各组件状态
make sim-stop                             # 停止全部
```

> 安全提示:默认 VNC 无密码、网页端口无认证,只应在可信局域网使用;需要认证时
> `PGS_SIM_VNC_PASSWORD=xxx make sim-web`。

> 交互说明:`make sim-web` 启动后会自动编译一个小工具把 X 焦点设到 SDL 窗口
> (虚拟显示没有窗口管理器,不设焦点则按键/鼠标到不了窗口)。浏览器里直接点
> 画面、按键盘即可操作;若按键失灵,手动执行
> `.sim-run/xfocus :99 LVGL --wait 10` 重新聚焦。

## 文档

| 文档 | 内容 |
|---|---|
| [docs/architecture.md](docs/architecture.md) | 多进程架构、D-Bus 协议、core 库分组机制 |
| [docs/build.md](docs/build.md) | 构建系统详解与常用命令 |
| [docs/new-app.md](docs/new-app.md) | 从 template 创建新应用的步骤 |
| [docs/apps.md](docs/apps.md) | 内置应用一览 |
| [docs/setting-architecture.md](docs/setting-architecture.md) | 设置应用：独立选项目录、前后端契约、替换模拟后端及无界面测试 |
| [docs/dev-handoff.md](docs/dev-handoff.md) | **开发交接备忘**:构建陷阱、LVGL 坑、验证方法论、菜单角标现状 |

## 许可证

工程代码见 [LICENSE](LICENSE);`lvgl/` 子模块遵循其自身的 MIT 许可证。
