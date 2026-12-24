# PhageStudio EScreen

[![CI Build](https://github.com/PhageStudioEscreen/escreen/actions/workflows/cibuild.yml/badge.svg?branch=master)](https://github.com/PhageStudioEscreen/escreen/actions/workflows/cibuild.yml)

[English](README.en.md) · [内置应用](docs/apps.md) · [开发新应用](docs/new-app.md) · [软件包与升级](docs/packages.md) · [CI 与发布](docs/ci.md)

EScreen 是面向 **Rockchip RK3506** 的多进程嵌入式桌面，基于 Buildroot Linux 和 [LVGL](https://github.com/lvgl/lvgl) v9。桌面 `pgs_menu` 读取各应用的 `info.json`，显示图标和多语言名称，通过会话 D-Bus 启动应用、切换前后台。应用各自运行在独立进程中，可以单独编译、安装和回滚。

| 我想做什么 | 从哪里开始 |
| --- | --- |
| 为 RK3506 编译应用或固件 | [RK3506 开发](#rk3506-开发)：将完整的配套 SDK 与本仓库放在同一级目录 |
| 先看界面、调试交互 | [PC 模拟器](#pc-模拟器)：用 Linux 主机运行 SDL2 窗口，不需要 SDK 或开发板 |
| 诊断键盘、查看电池或重启设备 | [设置使用指南](docs/settings.md)：对照截图操作，区分实板和模拟器行为 |
| 给已有设备安装应用 | [安装与发布](#安装与发布)：使用签名软件源或离线安装包，不需要编译器 |

## 获取源码

在 Linux 开发机的工作区目录中执行。使用 macOS 远程开发时，以下命令都在 SSH 连接的 **Linux 终端**里运行。

```bash
git clone --recurse-submodules https://github.com/PhageStudioEscreen/escreen.git escreen
cd escreen
```

已有仓库在切换分支或更新后，执行 `git submodule update --init --recursive`。请使用 [.gitmodules](.gitmodules) 中的 [EScreen 版 LVGL](https://github.com/PhageStudioEscreen/lvgl) 和 [CherryRB](https://github.com/cherry-embedded/CherryRB)，按主仓库记录的提交检出；通用 LVGL 发行版不包含本项目的 DRM 和视频播放修改。

## RK3506 开发

> **[内核改动硬性限制](docs/dev-handoff.md#内核改动硬性限制)**：修改内核（含设备树和内核配置）前，必须有明确的验证结论并证明必要性；改动内容和复测结果必须单独向用户强调。

### 1. 放置完整 SDK

使用随 EScreen 板卡配套的 **完整 Rockchip Linux SDK**，其中应包含 EScreen 板级配置、`rockchip_rk3506_pgs_defconfig` 和 `pgs-escreen` 软件包。SDK 单独提供，不随上述 Git 克隆下载。两个目录的父目录可自选，建议使用无空格的路径。

```text
workspace/
├── escreen/                     # 本仓库
│   ├── env.sh
│   └── apps/
└── sdk/                         # 与 escreen 同级，不是它的子目录
    ├── build.sh
    └── buildroot/
        ├── configs/rockchip_rk3506_pgs_defconfig
        ├── package/pgs-escreen/
        └── output/rockchip_rk3506_pgs/   # 首次构建后生成
            ├── host/            # 交叉编译器和构建工具
            ├── staging/         # 目标平台头文件与库（sysroot）
            └── target/          # 系统镜像的安装树
```

已验证的开发主机为 Ubuntu 22.04 x86_64。使用 Bash、Git、GNU Make 4+ 和 CMake 3.19+。首次编译完整 SDK 前，按 SDK 内 `docs/cn/Socs/Quick-start/Rockchip_RK3506_Quick_Start_Linux_CN.pdf` 的开发环境章节安装主机依赖。建议在 Linux 本地文件系统上以源码所属用户构建，保留软链接和执行权限。

### 2. 首次构建 SDK

先把 escreen 和子模块准备好，Buildroot 会从同级仓库读取应用源码。在未加载交叉编译环境的新终端里，从 `escreen/` 进入 SDK：

```bash
cd ../sdk
./build.sh lunch    # 按下表选择实际硬件
./build.sh          # 构建工具链、根文件系统和固件
cd ../escreen
```

| 机型 | 启动介质 | SDK 板级配置 |
| --- | --- | --- |
| EScreen 1.91 | eMMC | `pgs_escreen_191_buildroot_emmc_defconfig` |
| EScreen 2.29 | SD 卡 | `pgs_escreen_229_buildroot_sdmmc_defconfig` |

两款板使用同一套 `rockchip_rk3506_pgs` Buildroot 配置，但板级固件不可混用。如果菜单中没有这两个选项，先核对 SDK 版本。不要直接复用另一台机器的 `output/`：其中的工具路径和软链接可能仍指向原工作区。

### 3. 日常交叉编译

SDK 构建成功后，修改应用通常无需重编固件。每个新 Bash 会话在仓库根目录加载一次 [env.sh](env.sh)：

```bash
source ./env.sh
"$ESCREEN_CC" -dumpmachine    # 预期：arm-buildroot-linux-gnueabihf
pgs                          # 编译默认应用及其共享库
file build/bin/pgs_menu      # 预期：ELF 32-bit、ARM
```

`source` 在当前 Shell 中定义 `pgs` 并设置 `ESCREEN_*` 变量，直接执行 `bash env.sh` 不会保留这些设置。脚本优先选择 `sdk/buildroot/output/latest`，找不到有效目录时再扫描有交叉编译器的输出目录。

如果找不到头文件或库，先确认 `ESCREEN_BR_OUTPUT` 指向 `rockchip_rk3506_pgs`，再检查 `realpath "$ESCREEN_STAGING"` 和 `"$ESCREEN_CC" -print-sysroot` 是否指向同一目录。给主机安装 x86 库不能补齐 ARM 依赖。

| 命令 | 用途 |
| --- | --- |
| `pgs setting` | 只编译设置应用及其依赖 |
| `pgs PGS_APPS="menu setting" build` | 一次配置并构建指定应用 |
| `pgs PGS_JOBS=2` | 限制并行编译任务数 |
| `pgs bundle-setting` / `pgs bundle-libs` | 分别暂存设置应用和共享库，输出暂存目录，不生成签名包 |
| `pgs rebuild` | 清空本地 ARM 构建目录后重建，适用于切换工具链后 |

需要检查安装布局时，用新的临时目录，不修改 SDK 的 `target/` 或设备：

```bash
stage="$(mktemp -d)" &&
pgs install/strip DESTDIR="$stage" &&
python3 sim/tools/test_pgs_install.py "$stage"
```

检查脚本使用 `readelf`（binutils）核对运行库依赖，还会检查应用入口和 D-Bus 服务。应用构建不会自动更新固件；要将变更写入镜像，请看 [Buildroot 集成](docs/build.md#buildroot-集成)。

## PC 模拟器

在仓库根目录使用新的 Linux 终端，**不需要加载 `env.sh`**。模拟器使用主机 GCC、SDL2 和独立的 `build-sim/`，不生成 ARM 安装包。Ubuntu 22.04 上可安装以下依赖：

```bash
sudo apt update
sudo apt install -y build-essential cmake pkg-config libsdl2-dev libdbus-1-dev \
    libfreetype6-dev libpng-dev libjpeg-dev zlib1g-dev libasound2-dev \
    libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev
```

**有图形桌面**：运行 `make sim-run PGS_APPS=setting PGS_SHARE_DIR="$PWD"` 从源码预览设置页。省略 `PGS_APPS` 默认打开桌面；`make sim` 只编译，不启动。

**远程无显示器**：在上述依赖之外，首次安装网页预览组件，再启动后台模拟器。安装脚本只安装 Xvfb、x11vnc、noVNC 和 websockify，不代替上面的编译依赖。

```bash
sudo bash sim/install-sim-deps.sh
make sim-web-detach PGS_APPS=setting
make sim-status
```

用本机浏览器打开输出的 noVNC 地址（默认 `http://<开发机地址>:6080/vnc.html`），用方向键、Enter 和 Esc 操作。修改代码后重新执行启动命令；结束时运行 `make sim-stop`。模拟器不会重启主机，但重置设置、清除数据和包管理操作可实际改写测试目录。

> **安全提示**：默认 VNC 无密码，网页连接未加密。仅在可信网络中使用，不要输入真实密码。端口、资源目录、键盘焦点和包管理测试环境见 [模拟器指南](sim/README.md)。

## 应用与运行库

[顶层构建配置](CMakeLists.txt) 的 `PGS_APPS` 决定默认应用集。当前 7 个应用为 `menu`、`helloworld`、`keyboard`、`setting`、`flappybird`、`sushi` 和 `nes`。`benchmark` 和 [template](apps/template/) 仅在显式选择时构建，不进入默认 CI 和发布。新增应用请从 [开发指南](docs/new-app.md) 开始。

- **设备端**：DRM/KMS 负责显示，libinput 和 xkbcommon 处理输入和键盘映射。ARM 依赖由 Buildroot 提供，包括 D-Bus、FreeType、PNG、JPEG、cJSON、ALSA 和 FFmpeg。新增系统库时，既要更新编译用的 `staging/`，也要让设备固件提供运行库。
- **共享库**：应用在 [info.json](apps/setting/base/info.json) 中指定 `dependencies.pgs_core.version`。当前默认应用共用 `pgs_core 0.1.1`。版本与 LVGL 配置都相同才复用同一个库；不同版本可并存。应用版本和核心库版本独立维护。
- **安装布局**：应用位于 `/usr/lib/pgs/apps/<id>/`，核心库位于 `/usr/lib/pgs/libs/pgs_core/<版本>/`，配置和存档位于 `/userdata/pgs/apps/<id>/`。旧版设备首次升级请先阅读[迁移说明](docs/build.md#单应用升级与旧数据迁移)。

## 安装与发布

已预装 `pgs-pkg` 的设备可在「设置 → 应用」刷新官方源或添加自定义 GitHub 软件源。离线安装时，把应用包 `.pgsapp` 和设备缺少的配套运行库包 `.pgslib` 放入 `/userdata/pgs/inbox/`，再从设置页扫描。签名清单 `index.json` 记录版本、依赖、下载地址和摘要。详见[软件源、离线安装与回滚](docs/packages.md)。

本地打包需要 Python 3.10+ 和 OpenSSL 3。使用自己的测试密钥，将上面通过检查的 ARM 暂存目录作为 [pgs_pack.py](tools/pgs_pack.py) 的 `--root`，不要直接压缩应用源码。签名示例见[打包指南](docs/packages.md#2-使用发布密钥打包)。

| 官方仓库触发方式 | 执行内容 |
| --- | --- |
| 分支推送、PR 或手动运行 [CI Build](.github/workflows/cibuild.yml) | 自建 Runner 逐个交叉编译默认库和应用，检查安装树及包管理；GitHub 托管 Runner 并行执行设置模块静态分析和无屏测试 |
| 手动运行 [Release](https://github.com/PhageStudioEscreen/escreen/actions/workflows/release.yml) | 重新编译，用临时密钥打包和验签，不创建标签，不发布 |
| 管理员推送发布标签 | 自建 Runner 重编 ARM 产物，GitHub 托管任务使用官方密钥签名，生成安装包、清单、校验文件和近期提交说明。下载并验证草稿中的文件后才正式[发布](https://github.com/PhageStudioEscreen/escreen/releases) |

普通开发和测试不需要官方私钥。**不要推送测试标签**，请用手动 Release 演练。官方 Runner 不会自动提供给 Fork。发布前检查应用、核心库版本和素材分发权限，见 [CI 与发布指南](docs/ci.md)。

## 代码与文档

[文档目录](docs/README.md) · [实板设置八阶段索引](docs/setting-device/README.md#2-八个阶段与验收目标)

| 位置 | 内容 |
| --- | --- |
| [apps/](apps/) · [内置应用](docs/apps.md) | 应用入口、清单、图标和资源；[设置应用架构](docs/setting-architecture.md) |
| [实板设置后端开发计划](docs/setting-device/README.md) | [1 服务与偏好](docs/setting-device/phase1/README.md) · [2 显示与本机信息](docs/setting-device/phase2/README.md) · [3 键盘与共享电池](docs/setting-device/phase3/README.md)（[待补实测](docs/setting-device/phase3/README.md#现场补测清单)） |
| 后续实板设计（尚未接通） | [4 WLAN](docs/setting-device/phase4/README.md) · [5 USB](docs/setting-device/phase5/README.md) · [6 蓝牙](docs/setting-device/phase6/README.md) · [7 音频与麦克风](docs/setting-device/phase7/README.md) · [8 语言、时间与电源](docs/setting-device/phase8/README.md) |
| [modules/](modules/) · [utils/](utils/) | D-Bus、返回面板、图片解码、路径和转场；[进程与运行库架构](docs/architecture.md) |
| [cmake/](cmake/) · [Makefile](Makefile) | 构建声明、运行库分组和安装规则；[构建指南](docs/build.md) |
| [sim/](sim/) · [tools/](tools/) | 模拟器、测试、打包和发布工具；[开发交接备忘](docs/dev-handoff.md) |

## 许可证

项目代码采用 [MIT 许可证](LICENSE)。LVGL（MIT）、CherryRB（Apache-2.0）及其他第三方代码和素材遵循各自的许可条款。
