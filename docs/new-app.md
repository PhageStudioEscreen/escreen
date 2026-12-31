# 创建新应用

先读 [apps/AGENTS.md](../apps/AGENTS.md)。只把运行时文件放在 `resources/`，`assets/` 下的 SVG、制作脚本、未编译素材不会随包安装。

从 [template](../apps/template/) 复制一个仓内应用。模板只创建空容器，首次看到黑底是预期行为；它不是已完成的交互示例。

## 1. 复制模板

```sh
# 在仓库根目录执行，目标重名时不要覆盖
(
  set -e
  mkdir apps/myapp
  cp -R apps/template/. apps/myapp/
  cd apps/myapp
  mv src/pgs_app_template.c src/pgs_app_myapp.c
  mv src/pgs_app_template.h src/pgs_app_myapp.h
  sed -i 's/template/myapp/g; s/TEMPLATE/MYAPP/g' CMakeLists.txt main.c src/pgs_app_myapp.c src/pgs_app_myapp.h base/info.json
)
```

模板目录结构:

```
apps/myapp/
├── CMakeLists.txt      # 构建声明(见下)
├── main.c              # 进程入口:pgs_startup_begin() → 首屏 → pgs_startup_ready() → 事件循环
├── src/
│   ├── lv_conf_self.h  # 本应用的 LVGL 配置覆盖层
│   ├── pgs_app_myapp.c # UI 构建代码(pgs_app_myapp_init)
│   └── pgs_app_myapp.h
├── base/
│   ├── icon.png                    # 桌面列表图标
│   └── info.json                   # 应用元数据
├── assets/             # 可选：制作素材、生成脚本或显式编译的 C 数组，不复制到设备
└── resources/          # 运行时文件(字体/配置等,原样安装)
```

### 必填：登记发布和预装清单

新应用必须在仓库根目录的两份清单中**各有一个同名条目**，与目录名和 `base/info.json` 的 `id` 一致，和应用一起提交。以 `myapp` 为例，把以下条目加入各自现有的 JSON 对象，不要替换其他应用：

| 文件 | 新应用默认写入 | 含义 |
| --- | --- | --- |
| [release.json](../release.json) | `"myapp": true` | 默认进入官方应用发布候选 |
| [preinstall.json](../preinstall.json) | `"myapp": false` | 默认不随固件预装 |

**默认值是新建时要显式填写的值，不是缺省回退。** 预装必须是发布的子集。需要预装时两处均写 `true`；暂不发布时两处均写 `false`。不得省略条目、使用字符串、填数字或重复键。改名或删除应用时同步修改两份清单。桌面 `menu` 是固件固定入口，不参与这两个开关。

执行 `python3 -B tools/ci/release_manifest.py --lint` 检查两份清单。开发期间保留 `-dev`；进入候选不等于已经发布，正式签名前应用和依赖的核心库都必须使用正式版本。

## 2. 修改构建声明

编辑 `apps/myapp/CMakeLists.txt`——所有规则显式声明:

```cmake
cmake_minimum_required(VERSION 3.19)
if(NOT DEFINED PGS_CONFIG_INCLUDED)
    project(pgs_myapp C)
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
    include(pgs-config)
endif()

pgs_app(myapp)

pgs_app_inc(src)
pgs_app_src(main.c)
pgs_app_src(src/pgs_app_myapp.c)
```

要点:

- **新增 .c 文件必须显式加入** `pgs_app_src()`(或对该目录改用
  `pgs_app_src_glob("dir/*.c")`),不存在隐式收录;
- 应用私有的头文件目录用 `pgs_app_inc(dir)`;私有宏用 `pgs_app_def(NAME=1)`;
- 需要 LVGL demos 时,在 `pgs_app()` 之前加 `set(PGS_DEMOS_NEEDED 1)`。

## 3. 注册元数据

修改 `base/info.json` 和 `base/icon.png`。D-Bus 服务文件由[公共模板](../cmake/pgs-app.service.in)按应用名和安装前缀生成，不再手写绝对路径。

```json
{
  "id": "myapp",
  "name": { "en": "myapp", "zh-cn": "我的应用" },
  "description": { "en": "Example application", "zh-cn": "示例应用" },
  "index": 10,
  "author": "you",
  "version": "0.1.0",
  "package": "com.pgsapp.myapp.service",
  "dependencies": { "pgs_core": { "version": "0.1.1" } },
  "paths": { "executable": "pgs_myapp", "config": "config.json", "defaults": "resources/defaults.json" }
}
```

程序及其资源统一安装在 `/usr/lib/pgs/apps/myapp/`，上面的配置文件对应 `/userdata/pgs/apps/myapp/config.json`。在 `resources/defaults.json` 中提供只读出厂模板（无偏好时可用 `{}`）。只把可重置的偏好写入用户配置，存档和日志另存。首次启动或用户清除配置后，下次启动自动初始化。调用 `pgs_startup_begin("myapp")` 后，用 [pgs_paths()](../utils/pgs_paths.h) 获取目录，`pgs_read_config` / `pgs_write_config` 读写私有配置。包内资源只读，其他私有文件使用 `pgs_write_data`。详见[路径约定](architecture.md#应用元数据)。

复制脚本会同步改名入口、头文件保护宏和初始化函数。填写新应用的名称和作者，保留[模板清单](../apps/template/base/info.json)的 core 依赖；应用版本单独维护，不能用它代替运行库版本。

实板应用由桌面指派前台，PC 模拟器可直接启动。按 Esc 后选择 MENU，实板返回桌面，独立模拟进程则退出。

### 应用启动：先显示图标，首页就绪后再接收输入

**旧页面淡到全黑 → 交接显示设备 → 新应用显示桌面风格的启动页 → 图标已显示至少 1 秒且首屏就绪后淡入。** 黑屏交接不能省略。图标直接使用应用的 `base/icon.png`（96 × 96），无需制作第二份资源。图标缺失或无法解码时显示应用 ID。图标从桌面选中位置轻抬，随后按桌面节奏呼吸；下方的小圆点往返点亮，只表示正在准备，不代表完成百分比。启动页使用[桌面卡片、遮罩和动效参数](../utils/pgs_desktop_style.h)，用静态渐变还原极光底色，复用桌面的上下分割线，不额外启动视频解码器。

![设置启动页，536 × 240，PC 模拟器](images/setting-startup.png)

使用[模板](../apps/template/main.c)和[公共启动接口](../utils/pgs_startup.h)。`pgs_app()` 会把实现编入普通应用，无需另换共享库。

1. `pgs_startup_begin("myapp")` 代替单独调用 `pgs_lvgl_init`。等到前台并初始化显示后先提交图标帧，再创建应用页面。它不能覆盖进程启动前、等待前台或显示设备尚不可用的时间。
2. 若有耗时的数据准备，在建立页面前调用 `pgs_startup_prepare(work, context)`。回调在工作线程运行，主线程维护动画；回调不能调用 LVGL，外部 I/O 应有超时和错误处理。返回后再使用结果。对于必须在主线程执行的长循环，在各批次之间调用 `pgs_startup_step()`，例如[分批解码首页图标](../apps/setting/src/ui/home.c)。不要在构造控件的中途重入整个事件循环。
3. 创建首屏和焦点组，隐藏返回面板后调用一次 `pgs_startup_ready(gmain, PGS_TRANSITION_MS)`。从图标首帧提交后开始计时，准备数据和构建首屏的时间计入这 1 秒。若已用时 1 秒或更久，直接开始淡入；否则继续播放动画补足余下时间。淡入时长另计，之后才交给应用处理按键。桌面 `menu` 不接入此流程，启动和恢复均不等待。非首屏的目录扫描和控件可在首次需要时再初始化。
4. 自定义退出流程仍须在交出屏幕之前执行 `pgs_transition_fade_out(PGS_TRANSITION_MS)`。内置返回面板已处理此步骤，不要重复淡出。

## 4. 加入构建集并验证

请改掉模板的 `index`，选择未占用的序号。按 [APP-04](../apps/AGENTS.md) 用母版生成自己的 96×96 透明图标。用 CLI 先查单应用再查全局（示例中的 `myapp` 换成实际 ID）：

```sh
tools/escreen check myapp
tools/escreen check --all
npm ci --include=dev --ignore-scripts  # 首次准备排版工具
tools/ci/check-format.sh
```

PGS 只校验内容，无需 SDK。排版由独立的 clang-format（C/H）和 Prettier（JSON）检查，按[应用规则](../apps/AGENTS.md)调整后复查差异。

新应用不会自动加入默认构建。无需登记 Make 快捷目标，在仓库根目录显式指定 ID 即可：

```bash
# PC：使用源码资源和独立数据启动；只编译时将 sim-run 换成 sim
env -u PGS_PKG_ROOT make sim-run PGS_APPS=myapp PGS_SHARE_DIR="$PWD" PGS_DATA_DIR="$(mktemp -d)"
```

```bash
# ARM：使用已构建的同级 SDK，在另一个 Bash 终端中执行
source ./env.sh
pgs PGS_APPS=myapp build
```

[Makefile](../Makefile) 的 `APPS` 只提供已登记的简写。不要为了测试改动[默认构建集](../CMakeLists.txt)。普通构建的 `PGS_APPS` 不代替发布与预装清单。

## 5. 发布应用

`id` 必须与目录名一致，使用字母或下划线开头，后续可含数字。升级应增加数字三段 `version`。请从已安装的 ARM 树打包，不要直接打包此源码目录。见[签名发布和软件源指南](packages.md)。

## LVGL 配置说明

- 基础配置在 `apps/lv_conf.h`(全体应用共享:色深、字体、解码器等);
- `src/lv_conf_self.h` 是应用级覆盖层,经 `apps/lv_conf.h` 末尾的
  `#include "lv_conf_self.h"` 生效;
- 若你的应用与其它应用 `lv_conf_self.h` 内容不同,构建系统会自动为它单独分组
  一个共享 core 库，无需干预；
- 尽量**不要**改动 `lv_conf_self.h`——与其他应用保持一致可共用同一个
  `libpgs_core_<配置标识>.so.<版本>`。开发时按 [APP-03 和 AI-02](../apps/AGENTS.md) 为应用当前版本追加一次 `-dev`。只改应用不要更改核心依赖，改动核心时才同步标记核心版本及目标应用的依赖。清单中的精确依赖版本应与选用的源码或归档库匹配，详见[库分组机制](architecture.md#core-库分组机制)。
