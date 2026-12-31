# PhageStudio EScreen

[English](README.en.md) · [文档目录](docs/README.md) · [设置使用指南](docs/settings.md) · [应用安装与回滚](docs/packages.md)

EScreen 是面向 **Rockchip RK3506** 的多进程桌面，基于 Buildroot Linux 和 LVGL 9。桌面读取各应用的清单，显示图标和多语言名称，通过会话 D-Bus 交接前台。设备偏好由独立的设置服务通过系统 D-Bus 管理。

- **先看效果**：[PC 模拟器](#pc-模拟器)可单独运行应用，不需要 SDK 或开发板。
- **开发应用**：从[应用规则](apps/AGENTS.md)和[复制模板](docs/new-app.md)开始，用 [PGS CLI](docs/development/pgs-cli.md)检查工程。
- **构建设备版本**：按[机型选择 SDK](#rk3506-开发)。[实板验证范围](docs/setting-device/README.md)按机型记录，不能用模拟结果代替。

## 获取源码

在 Linux 开发机的工作区目录中执行。使用 macOS 远程开发时，以下命令都在 SSH 连接的 **Linux 终端**里运行。

```bash
git clone --recurse-submodules https://github.com/PhageStudioEscreen/escreen.git escreen
cd escreen
```

已有仓库在切换分支或更新后，执行 `git submodule update --init --recursive`。请使用 [.gitmodules](.gitmodules) 中的 [EScreen 版 LVGL](https://github.com/PhageStudioEscreen/lvgl) 和 [CherryRB](https://github.com/cherry-embedded/CherryRB)，按主仓库记录的提交检出；通用 LVGL 发行版不包含本项目的 DRM 和视频播放修改。

## PC 模拟器

在仓库根目录使用新的 Linux 终端，**不需要加载 `env.sh`**。模拟器使用主机 GCC、SDL2 和独立的 `build-sim/`，不生成 ARM 安装包。Ubuntu 22.04 上可安装以下依赖：

```bash
sudo apt update
sudo apt install -y build-essential cmake pkg-config libsdl2-dev libdbus-1-dev \
    libfreetype6-dev libpng-dev libjpeg-dev zlib1g-dev libasound2-dev \
    libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev
```

`make sim` 只编译，`make sim-run` 编译并启动；省略 `PGS_APPS` 时默认打开桌面。

```bash
# 有图形桌面：从源码预览设置，使用独立的测试数据
env -u PGS_PKG_ROOT make sim-run PGS_APPS=setting PGS_SHARE_DIR="$PWD" PGS_DATA_DIR="$(mktemp -d)"
```

远程开发见[无屏预览](sim/README.md)；共享主机用[独立会话](docs/development/agents.md#3-隔离预览)，只转发自己的端口。预览时用方向键、Enter 和 Esc 操作。不要在未加密的 VNC 连接中输入真实密码。重置、清除数据和包管理操作会实际改写测试目录。

## 检查应用

```bash
tools/escreen check --all
```

检查需要 Python 3.10+ 和 Pillow（Ubuntu 包 `python3-pil`），不需要 SDK。PGS 校验应用结构、清单、图标、JSON 和资源引用，不改写文件。C/H 和 JSON 的排版由独立的 [clang-format 和 Prettier 检查](docs/ci.md#本地复测)负责。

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

两款板使用同一套 `rockchip_rk3506_pgs` Buildroot 配置，但板级固件不可混用。如果缺少对应选项，先核对[板级配置和包定义](docs/build.md#buildroot-集成)。不要直接复用另一台机器的 `output/`：其中的工具路径和软链接可能仍指向原工作区。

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

## 应用与运行库

固件预装由 [preinstall.json](preinstall.json) 控制。设置 `true` 或 `false`，在同级 SDK 执行 `./build.sh rootfs` 或 `./build.sh` 生效。[预装说明](docs/build.md#固件预装应用)

[普通构建](CMakeLists.txt)的 `PGS_APPS` 不控制软件源。每个普通应用必须同时登记到 [release.json](release.json) 和 [preinstall.json](preinstall.json)，新应用默认发布、不预装。预装必须是发布的子集。桌面固定随固件提供，`benchmark` 和 `template` 不发布，`nes` 和 `sushi` 发布但不预装。见[新应用](docs/new-app.md)。

- 应用版本与核心库版本独立维护。[清单](apps/setting/base/info.json)指定精确的 `pgs_core` 版本，运行库按版本和 LVGL 配置分组，详见[架构](docs/architecture.md)。
- 应用安装在 `/usr/lib/pgs/apps/<id>/`，运行时资源放入 `resources/`，不会复制 `assets/` 目录。配置和存档在 `/userdata/pgs/apps/<id>/`。旧版设备升级前先看[迁移说明](docs/build.md#单应用升级与旧数据迁移)。
- 应用包不更新系统服务或内核。共享库和系统依赖见[构建指南](docs/build.md)，各应用说明见[内置应用](docs/apps.md)。

## 安装与发布

已预装 `pgs-pkg` 的设备可在「设置 → 应用」刷新官方源或添加自定义 GitHub 软件源。离线安装时，把应用包 `.pgsapp` 和设备缺少的配套运行库包 `.pgslib` 放入 `/userdata/pgs/inbox/`，再从设置页扫描。签名清单 `index.json` 记录版本、依赖、下载地址和摘要。详见[软件源、离线安装与回滚](docs/packages.md)。

本地打包需要 Python 3.10+ 和 OpenSSL 3。使用自己的测试密钥，将上面通过检查的 ARM 暂存目录作为 [pgs_pack.py](tools/pgs_pack.py) 的 `--root`，不要直接压缩应用源码。签名示例见[打包指南](docs/packages.md#2-使用发布密钥打包)。

[CI](docs/ci.md)分别检查应用内容、排版、键盘主题、设置模块和 ARM 安装树。手动运行 Release 使用临时密钥演练；**推送标签会触发正式发布**，不要推测试标签。普通开发不需要官方私钥。

## 许可证

项目代码采用 [MIT 许可证](LICENSE)。LVGL（MIT）、CherryRB（Apache-2.0）及其他第三方代码和素材遵循各自的许可条款。
