# 创建新应用

从 `apps/template` 出发,三步添加一个新应用:**复制目录 → 改声明 → 注册元数据**。

## 1. 复制模板

```sh
cd apps
cp -r template myapp
```

模板目录结构:

```
apps/myapp/
├── CMakeLists.txt      # 构建声明(见下)
├── main.c              # 进程入口:pgs_lvgl_init() + 事件循环
├── src/
│   ├── lv_conf_self.h  # 本应用的 LVGL 配置覆盖层
│   ├── pgs_app_myapp.c # UI 构建代码(pgs_app_myapp_init)
│   └── pgs_app_myapp.h
├── base/
│   ├── com.pgsapp.myapp.service   # D-Bus 服务描述
│   ├── icon.png                    # 桌面列表图标
│   └── info.json                   # 应用元数据
├── assets/             # LVGL 图片资源(*.c 由 LVGL 图片转换工具生成)
└── resources/          # 运行时文件(字体/配置等,原样安装)
```

## 2. 修改构建声明

编辑 `apps/myapp/CMakeLists.txt`——所有规则显式声明:

```cmake
cmake_minimum_required(VERSION 3.13)
if(NOT DEFINED PGS_CORE_LIB_FOR_APP)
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

`base/` 下三个文件把改名后的标识替换掉:

```ini
# base/com.pgsapp.myapp.service
[D-BUS Service]
Name=com.pgsapp.myapp
Exec=/usr/bin/pgs_myapp
```

```json
// base/info.json
{
  "name": { "en": "myapp", "zh-cn": "我的应用" },
  "index": 10,
  "author": "you",
  "version": "0.1.0",
  "package": "com.pgsapp.myapp.service",
  "paths": ["/usr/bin/pgs_myapp", "/usr/share/pgs/apps/myapp"]
}
```

同时把 `src/pgs_app_myapp.c` 里的初始化函数改名为 `pgs_app_myapp_init()`
并在 `main.c` 中调用(模板已按此命名组织,复制后全局替换 `template` → `myapp`
即可)。

`main.c` 骨架已处理好消息:非桌面应用以背景态启动,等待桌面指派前台后才开始
渲染;ESC 键经 backlist 面板回桌面。

## 4. 加入构建集并验证

应用默认**不在** `PGS_APPS` 里,构建时需显式选择:

```sh
# 整树子集构建
make PGS_APPS="menu myapp"

# 或只构建它(会自动带上它所在配置组的 core)
make myapp

# 或独立目录构建
cd apps/myapp && cmake -B build . && cmake --build build
```

要让 `make`(默认)或 Buildroot 镜像包含它,把应用名加进顶层
`CMakeLists.txt` 的 `PGS_APPS` 默认值,并在 Buildroot 包的安装列表里补充
(见 `sdk/buildroot/package/pgs-escreen/pgs-escreen.mk`)。

## LVGL 配置说明

- 基础配置在 `apps/lv_conf.h`(全体应用共享:色深、字体、解码器等);
- `src/lv_conf_self.h` 是应用级覆盖层,经 `apps/lv_conf.h` 末尾的
  `#include "lv_conf_self.h"` 生效;
- 若你的应用与其它应用 `lv_conf_self.h` 内容不同,构建设统会自动为它单独分组
  一个 core 库(SHARED 或单应用 STATIC),无需干预;
- 尽量**不要**改动 `lv_conf_self.h`——与其他应用保持一致可共用同一个
  `libpgs_core_*.so`(见 [architecture.md](architecture.md))。