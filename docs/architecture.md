# 架构说明

本文档描述 escreen 的运行时架构:进程模型、D-Bus 协调协议,以及构建侧的 core
库分组机制。

## 进程模型

```
 ┌─────────────────────┐        session D-Bus         ┌─────────────────────┐
 │  pgs_menu (桌面)     │◄───────────────────────────►│  pgs_<app> (应用)    │
 │  com.pgsapp.menu    │                              │  com.pgsapp.<id>    │
 └─────────┬───────────┘                              └─────────┬───────────┘
           │  扫描 /usr/share/pgs/{menu,apps/*}/info.json        │
           │  展示应用列表(图标 + 本地化名称)                    │
           └── pgs_dbus_method_call() 通知目标应用前台/后台 ──────┘
```

- **桌面进程** `pgs_menu`:扫描 `/usr/share/pgs/menu` 与 `/usr/share/pgs/apps/<id>/`
  下的 `info.json`,`index` 字段排序、`name` 字段按语言显示;用户选中某应用后,
  通过 D-Bus 方法调用通知该应用的进程。
- **应用进程**:每个应用是一个独立可执行文件 `pgs_<app>`,启动后调用
  `pgs_lvgl_init("<id>")` 完成 LVGL/DRM/输入设备初始化,并注册自己的 D-Bus 服务
  (`/usr/share/dbus-1/services/com.pgsapp.<id>.service`)。

### D-Bus 协调协议

| 常量 | 值 |
|---|---|
| 服务名前缀 | `com.pgsapp.`(`PGS_DBUS_NAME_PREFIX`) |
| 对象路径前缀 | `/com/pgsapp/`(`PGS_DBUS_PATH_PREFIX`) |
| 方法参数 | `(state, pid)`;`state=1` resume(前台),`0` suspend(后台) |

流程:

1. 应用进程内的 `pgs_dbus_handler` 监听收到的方法调用;收到 `resume`/`suspend`
   时分别触发 `pgs_lvgl_resume()` / `pgs_lvgl_suspend()`(恢复/暂停 LVGL 渲染
   循环,并同步 DRM 显示)。
2. 非 menu 应用**以背景态启动**:`pgs_lvgl_init()` 内通过
   `pgs_wait_become_foreground()` 同步等待桌面的前台指派,避免与既有前台应用
   争抢 DRM master。
3. 前台状态由 `dbus_dispatch` 模块维护(`PGS_LVGL_FOREGROUND/BACKGROUND`,
   `pgs_get_lvgl_foreground()`),用于 UI 层决定何时真正刷屏。

一个应用崩溃只影响它自己的进程;桌面与其它应用不受影响,随时可以重新拉起。

## 应用元数据

每个应用 `base/` 目录下有三个描述文件,安装后进入 `/usr/share/pgs/apps/<id>/`:

```jsonc
// info.json - 桌面列表展示用
{
  "name": { "en": "keyboard", "zh-cn": "键盘主题" },  // 本地化名称
  "index": 1,                                        // 排序
  "author": "egahp",
  "version": "0.1.0",
  "package": "com.pgsapp.keyboard.service",
  "paths": ["/usr/bin/pgs_keyboard", "/usr/share/pgs/apps/keyboard"]
}
```

加上 `icon.png`(列表图标)与 `com.pgsapp.<id>.service`(D-Bus 激活描述)。

## 运行时公共设施

- `utils/pgs_utils.*`:`pgs_lvgl_init()`(DRM 设备默认 `/dev/dri/card0`,可用
  环境变量 `PGS_DRM_CARD` 覆盖)、display/keyboard/mouse indev 句柄访问、
  `pgs_cleanup()` 等;`base_font_*` 共享字体指针。
- `utils/pgs_transition.*`:应用切换的淡入淡出转场。
- `modules/backlist`:屏幕顶层的返回/操作面板(`pgs_backlist_init()` /
  `pgs_backlist_add_item()` / `pgs_backlist_hidden()`),ESC 键回桌面的统一实现。
- `modules/libpng`:PNG 软解码桥(`LV_USE_LIBPNG=1`,禁用 LVGL 内置 lodepng)。
- `modules/cherryrb`:无锁环形缓冲(音频等流式数据用)。

## core 库分组机制

LVGL 的行为由编译期配置决定,配置不同的两棵 LVGL 树不能混进同一进程。构建系统
因此按 `apps/<app>/src/lv_conf_self.h` 的内容(MD5)把应用分组:

- **多应用组** → 生成一个共享库 `libpgs_core_<代表应用>.so`(LVGL + modules +
  utils),安装到 `/usr/lib`,组内所有应用动态链接它——可执行文件因此只有百余 KB,
  运行时同组进程共享同一份代码页;
- **单应用组** → core 直接静态链接进可执行文件(不产生 .so,单文件自包含);
- 应用需要 LVGL demos(如 benchmark)时,在自己的 CMakeLists 里声明
  `set(PGS_DEMOS_NEEDED 1)`,共享 core 会带上 `lvgl/demos/`。

`lv_conf_self.h` 是叠加在 `apps/lv_conf.h` 基础配置之上的薄覆盖层(所有应用当前
统一为 `LV_USE_SYSMON 0` + 5MB 文件读缓存),因此默认只产生**一个**
`libpgs_core_menu.so`。修改任一应用的 `lv_conf_self.h` 会自动产生新分组,无需改
构建代码。

分组逻辑在顶层 `CMakeLists.txt`,core 库创建在 `cmake/pgs-config.cmake` 的
`pgs_core_create()`。详见 [build.md](build.md)。