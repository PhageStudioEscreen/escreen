# 创建新应用

先读 [apps/AGENTS.md](../apps/AGENTS.md)。只把运行时文件放在 `resources/`，`assets/` 下的 SVG、制作脚本、未编译素材不会随包安装。

从 `apps/template` 出发,三步添加一个新应用:**复制目录 → 改声明 → 注册元数据**。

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

第一步的脚本已经同步修改入口与初始化函数，清单仍需填写名称、作者和未占用的排序号。

`main.c` 骨架已处理好消息:非桌面应用以背景态启动,等待桌面指派前台后才开始
渲染;ESC 键经 backlist 面板回桌面。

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

应用默认**不在** `PGS_APPS` 里,构建时需显式选择:

```sh
# 整树子集构建
make PGS_APPS="menu myapp"

# 或只构建它(会自动带上它所在配置组的 core)
make PGS_APPS=myapp

# 或独立目录构建
cd apps/myapp && cmake -B build . && cmake --build build
```

要让 `make`(默认)或 Buildroot 镜像包含它,把应用名加进顶层
`CMakeLists.txt` 的 `PGS_APPS` 默认值。需要 `make myapp` 快捷目标时也在顶层 `Makefile` 的 `APPS` 中登记。Buildroot 自动同步所选应用，无需另列安装文件。

## 5. 发布应用

`id` 必须与目录名一致，使用字母或下划线开头，后续可含数字。升级应增加数字三段 `version`。请从已安装的 ARM 树打包，不要直接打包此源码目录。见[签名发布和软件源指南](packages.md)。

## LVGL 配置说明

- 基础配置在 `apps/lv_conf.h`(全体应用共享:色深、字体、解码器等);
- `src/lv_conf_self.h` 是应用级覆盖层,经 `apps/lv_conf.h` 末尾的
  `#include "lv_conf_self.h"` 生效;
- 若你的应用与其它应用 `lv_conf_self.h` 内容不同,构建设统会自动为它单独分组
  一个共享 core 库，无需干预；
- 尽量**不要**改动 `lv_conf_self.h`——与其他应用保持一致可共用同一个
  `libpgs_core_<配置标识>.so.<版本>`。清单中的精确依赖版本应与选用的源码或归档库匹配，详见[库分组机制](architecture.md#core-库分组机制)。