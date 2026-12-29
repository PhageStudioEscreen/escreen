# 架构说明

本文档描述 escreen 的运行时架构:进程模型、D-Bus 协调协议,以及构建侧的 core
库分组机制。

## 进程模型

```
 ┌─────────────────────┐        session D-Bus         ┌─────────────────────┐
 │  pgs_menu (桌面)     │◄───────────────────────────►│  pgs_<app> (应用)    │
 │  com.pgsapp.menu    │                              │  com.pgsapp.<id>    │
 └─────────┬───────────┘                              └─────────┬───────────┘
           │  扫描 /usr/lib/pgs/apps/*/info.json                │
           │  展示应用列表(图标 + 本地化名称)                    │
           └── pgs_dbus_method_call() 通知目标应用前台/后台 ──────┘
```

- **桌面进程** `pgs_menu`:扫描 `/usr/lib/pgs/apps/<id>/`（跳过自身、隐藏目录和不完整的包）
  下的 `info.json`,`index` 字段排序、`name` 字段按语言显示;用户选中某应用后,
  通过 D-Bus 方法调用通知该应用的进程。
- **应用进程**:每个应用是一个独立可执行文件 `pgs_<app>`,启动后调用
  `pgs_lvgl_init("<id>")` 完成 LVGL/DRM/输入设备初始化,并注册自己的 D-Bus 服务
  (`/usr/share/dbus-1/services/com.pgsapp.<id>.service`)。

### D-Bus 协调协议

此处是 **Session D-Bus** 的进程交接协议。独立的[系统偏好服务](setting-device/phase1/dbus.md#总线接口与权限)走 **System D-Bus**，不会随前台进程退出。[空闲计时和唤醒](setting-device/phase2/wake.md#空闲与唤醒)也不能依赖桌面进程常驻。

| 常量 | 值 |
|---|---|
| 服务名前缀 | `com.pgsapp.`(`PGS_DBUS_NAME_PREFIX`) |
| 对象路径前缀 | `/com/pgsapp/`(`PGS_DBUS_PATH_PREFIX`) |
| 方法参数 | `(state, pid)`;`state=1` resume(前台),`0` suspend(后台) |

1. [接收线程](../modules/dbus_handler/pgs_dbus_handler.c)处理 `States`，经[状态机](../modules/dbus_dispatch/pgs_dbus_dispatch.c)更新前后台状态、唤醒等待线程；非零 pid 用于结束交接方进程。回调本身并不直接创建或销毁 DRM 显示。
2. 非桌面应用以后台态启动，[初始化入口](../utils/pgs_lvgl_base.c)等待前台指派后才获取显示资源。[桌面](../apps/menu/src/menu.c)启动应用前主动释放 DRM，再请求目标进入前台。正常返回菜单时，应用请求桌面恢复并退出。
3. 前台程序交接时会更换进程和显示对象。不能假设桌面始终存活，也不能假设应用崩溃时桌面一定自动恢复。显示策略服务不接管 DRM，面板重新使能后需要独立核对亮度。同节点短暂未准备好不会重置空闲时钟。
4. 设备端 core 0.1.1 通过[前台输入保护](../utils/pgs_wake.c)和[公共读入器](../utils/pgs_input.c)配合设置服务过滤唤醒手势，保留系统电源事件。旧应用无前台声明时不自动熄光。该协议不改变 Session D-Bus，也不依赖某个应用常驻。

## 应用元数据

每个应用的 `base/info.json`、`base/icon.png` 与可执行文件、资源和生成的 D-Bus 服务描述一起安装到 `/usr/lib/pgs/apps/<id>/`。以键盘为例：

```jsonc
// base/info.json - 应用和共享库版本各自独立
{
  "id": "keyboard",
  "description": { "en": "Keyboard status and themes", "zh-cn": "键盘状态与主题" },
  "name": { "en": "keyboard", "zh-cn": "键盘主题" },  // 本地化名称
  "index": 1,                                        // 排序
  "author": "Egahp",
  "version": "0.1.1",
  "package": "com.pgsapp.keyboard.service",
  "dependencies": { "pgs_core": { "version": "0.1.1" } },
  "paths": {
    "executable": "pgs_keyboard",
    "config": "current",
    "defaults": "resources/default.current"
  }
}
```

[公共路径解析器](../utils/pgs_paths.c)用同一个目录 ID 解析桌面、应用进程和设置列表。目录名与 `id` 一致，只允许字母、数字、下划线，不以数字开头，长度不超过 100 字节。包名和入口必须分别匹配 `com.pgsapp.<id>.service` 和 `pgs_<id>`。已安装应用需有可执行入口；PC 源码预览可以读取 `base/info.json`。清单不再列出散落在系统各处的绝对路径。

| 字段 | 相对哪个目录 | 用途 |
| --- | --- | --- |
| `paths.executable` | 应用包 | 可执行文件，与自动生成的 D-Bus 描述匹配 |
| `paths.defaults` | 应用包 | 只读出厂配置模板，与用户配置格式一致。主题和 ROM 只用文本引用，不复制资源本体 |
| `paths.hardware`（可选） | 应用包 | 例如模拟器从包内读取[电池及麦克风规则](setting-architecture.md#电池共享与内置)。实板服务读固件的 `/etc/pgs/hardware.json`，不随应用包替换 |
| `paths.config` | 私有数据目录 | 主配置或选择记录，可包含子目录。无自定义选项的应用使用空 JSON 对象作为模板 |

包根为 `$PGS_SHARE_DIR/apps/<id>`，可写根为 `$PGS_DATA_DIR/apps/<id>`，板端分别默认在 `/usr/lib/pgs` 和 `/userdata/pgs` 下。拒绝绝对配置路径、空段和 `.`、`..` 段。扫描清单和查看详情只读。应用启动时，如果用户配置缺失，才从本包的出厂模板创建独立文件；已有配置在升级和重启时保持原样。初始化用独占原子发布，普通保存用原子替换。用户分区未挂载时不向系统分区回写。公共字体、共享 core 和 D-Bus 注册链接都不计入单个应用的大小。

- 桌面从私有 `config.json` 读取语言和上次应用，缺省用包内配置。子应用退出时只更新已有的桌面记录，不重建刚被清除的配置。
- 键盘与 NES 的 `current` 用 `app:`、`data:` 前缀记录相对路径。新主题和 ROM 分别放在各自私有目录的 `themes/`、`roms/`；兼容原来的 `/userdata/themes`、`/userdata/nes` 外部导入目录，不计入私有数据。NES 存档写入 `saves/{bundle,user,external}/`，区分内置、私有与外部同名 ROM。
- 飞扬的小鸟最高分写入私有 `best`。应用日志同样写入私有目录。清除数据仅删除 `paths.config` 指向的普通文件，保留出厂配置、硬件策略、最高分、存档、导入内容与日志。下次启动按届时安装的模板初始化。
- 单应用打包、旧格式首次切换见[构建指南](build.md#单应用升级与旧数据迁移)。

## 运行时公共设施

- `utils/pgs_utils.*`:`pgs_lvgl_init()`(DRM 设备默认 `/dev/dri/card0`,可用
  环境变量 `PGS_DRM_CARD` 覆盖)、display/keyboard/mouse indev 句柄访问、
  `pgs_cleanup()` 等;`base_font_*` 共享字体指针。
- `utils/pgs_transition.*`:应用切换的淡入淡出转场。
- [普通应用启动页](../utils/pgs_startup.c)：由应用可执行文件链接，复用现有 core 接口。上一进程仍先淡到全黑并释放显示；目标进程取得显示后先提交自己的图标帧，从该帧起至少显示 1 秒，准备工作和计时并行。两者都完成后才淡入首页、绑定键盘焦点。桌面 `menu` 不链接此模块，启动和恢复只走原有淡入。见[接入步骤](new-app.md#应用启动先显示图标首页就绪后再接收输入)。
- [实机预览](../utils/pgs_preview.c)：桌面和普通应用都链接，沿用原有 core ABI。前台应用在 LVGL 提交横屏整帧、DRM 旋转前取图，只有本机 root 订阅抽象 Unix 套接字 `pgs.preview.v1` 时才分配双缓冲并复制。像素没有变化的重绘不再复制。后台线程按连接复用 JPEG 编码器和输出缓冲，批量编码最新帧；切换质量可直接重编码静止画面。三档共用 536 × 240 和 4:4:4 采样。[绝对坐标触控](../utils/pgs_pointer.c)由前台运行库独立提供，不移动物理鼠标。换屏销毁监听和旧帧；不影响桌面的启动策略、单次 DRM 截图和 PC 模拟器。
- `modules/backlist`:屏幕顶层的返回/操作面板(`pgs_backlist_init()` /
  `pgs_backlist_add_item()` / `pgs_backlist_hidden()`),ESC 键回桌面的统一实现。
- `modules/libpng`:PNG 软解码桥(`LV_USE_LIBPNG=1`,禁用 LVGL 内置 lodepng)。
- `modules/cherryrb`:无锁环形缓冲(音频等流式数据用)。

## core 库分组机制

[运行库构建规则](../cmake/pgs-runtime.cmake)中 `PGS_CORE_VERSION` 标识本份源码的版本。应用清单中的 `dependencies.pgs_core.version` 指定它需要的**完整版本**，不从应用自身的 `version` 推导。即使只构建单个应用，也按同样的规则动态链接。

- 安装槽为 `/usr/lib/pgs/libs/pgs_core/<版本>/`。库名为 `libpgs_core_<配置标识>.so.<版本>`，配置标识来自公共与应用级 LVGL 配置文件和是否启用 demos，和应用顺序、构建子集无关。相同版本且配置一致的应用复用同一个库。
- 构建时将精确 SONAME 写入安装清单的 `dependencies.pgs_core.soname`，同时写入应用 ELF 的 `DT_NEEDED`。搜索路径为 `$ORIGIN/../../libs/pgs_core/<版本>`；Buildroot 收尾时可将其转为对应板端绝对路径。不依赖全局 `LD_LIBRARY_PATH` 或可变的 latest 链接。
- 桌面检查目标应用自己的库，不要求它与桌面同版本。缺少依赖的应用不会被启动；设置仍能列出其包。修改安装清单不能改变已链接的 ELF。
- 发布不兼容修改时，升级源码库版本以及需要新库的应用的版本依赖。旧应用可继续使用原有槽。重建依赖旧版的应用时，提供与该应用头文件、目标架构和配置匹配的已发布库，不能把新库改名伪装成旧版。

构建、分包和回归步骤见[构建指南](build.md#单应用升级与旧数据迁移)。
