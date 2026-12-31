# EScreen 应用开发规则（AI 与开发者共用）

适用于本目录内的应用。先读[仓库约定](../AGENTS.md)，再看[创建应用](../docs/new-app.md)、[清单与配置](../docs/architecture.md#应用元数据)和对应应用。自动检查按下列编号报错，人工验收项不能用「编译成功」代替。示例从 EScreen 根目录运行。

## 1. 工程与交付物

| 编号 | 约定与做法 |
| --- | --- |
| APP-01 | 每个应用独占 `apps/<id>/`。ID 最长 100 字符，首字符为英文字母或下划线，后续可含数字。保留 `CMakeLists.txt`、`main.c`、`src/lv_conf_self.h`、`base/info.json`、`base/icon.png` 与 `resources/`。不得用软链接绕过目录边界。不要把构建输出当成应用放在本目录下。 |
| APP-02 | 按[模板](template/)声明 `pgs_app(id)` 和源文件；主入口调用 `pgs_startup_begin("id")`，首屏、焦点组和返回面板就绪后调用 `pgs_startup_ready`。桌面是特例。新增源文件必须在构建中明确收录；检查入口字面量不能代替实际编译。 |
| APP-03 | [清单](template/base/info.json)的 id、目录、服务 `com.pgsapp.<id>.service`、可执行名 `pgs_<id>` 一致。名称和说明同时提供 en、zh-cn，作者非空。应用和 core 独立维护：正式版为三段数字，开发版仅在当前版本后追加一次 `-dev`；源码只写实际依赖的 core 版本，不手填 soname。当前源码版本见[运行库规则](../cmake/pgs-runtime.cmake)，归档库构建用 `check --root` 对照实际安装树。 |
| APP-04 | 交付 96×96、8 位 RGBA、可解码的静态 PNG，保留全透明及不透明像素。以 [icon.png](icon.png) 为母版，等比缩小，中央叠加独立、可重做的透明前景；不涂实色底、不另画外框、不改母版。CLI 检查文件格式、alpha、四角透明度（不高于 32）和四边中点与母版的逐通道偏差（不超过 16，容许缩放差异）；还要人工对照桌面选中、缩小、启动页的居中、圆角、留白和轮廓。参考[番茄钟脚本](pomodoro/assets/render-logos.sh)。 |
| APP-05 | JSON 为 UTF-8，无重复键、NaN、Infinity 或尾随内容。清单、JSON 默认值和硬件配置是对象；无偏好时使用 [空对象](template/resources/defaults.json)。`paths.config` 相对私有目录，`defaults` 和可选 `hardware` 是不同的只读资源文件，配置模板不超过 64 KiB。 |
| APP-06 | **只有 `resources/` 递归安装为应用运行时文件，`assets/` 不会复制。** 不在源码绝对路径、构建目录或当前工作目录查找资源。所有路径大小写精确，禁用空段、反斜杠、绝对路径及 `.`、`..` 段。文本选择文件 `current` 的默认值是一行 `app:resources/...`，目标要存在。 |
| APP-07 | 校验应用专属配置。键盘主题的图像、GIF、等待动画和视频路径相对各自主题目录，禁用项也不得引用丢失的文件。视频 `paths` 是非空字符串数组。番茄钟时间和长休间隔在支持范围内，默认音频须存在。设置偏好与硬件策略分开；桌面初始应用存在且不是自身。 |
| APP-08 | `index` 用非负整数，全量检查时不能重复。复制模板后改为未占用的序号；只检查单个应用无法发现跨应用冲突。新增应用通过 `PGS_APPS` 显式选择测试，不改变普通构建默认集。 |

### 新应用必须同时登记两份清单

按[新应用登记规则](../docs/new-app.md#必填登记发布和预装清单)，每个普通应用的 ID 必须在 [release.json](../release.json) 和 [preinstall.json](../preinstall.json) 中显式出现。新建默认发布（`true`）、不预装（`false`）；未发布不得预装。即使禁用也要写 `false`，不能省略。重命名、删除时同时更新两份清单。系统桌面 `menu` 由固件固定构建。提交前运行 `python3 -B tools/ci/release_manifest.py --lint`；该检查不等于正式发布或签名。

### 哪些路径在设备上存在？

以 `/usr/lib/pgs/apps/<id>/` 为包根，以 `/userdata/pgs/apps/<id>/` 为私有目录，实际路径由 [pgs_paths](../utils/pgs_paths.h) 解析。

| 工程文件 | 设备结果 |
| --- | --- |
| `base/icon.png`、`base/info.json` | 安装在包根，**没有** `base/` 前缀。清单由构建补齐精确 soname；可执行文件和 D-Bus 描述也在包根。 |
| `resources/audio/end.wav` | 安装为 `resources/audio/end.wav`。用 `pgs_path_join(path, pgs_paths()->dir, "resources/audio/end.wav")`。桌面 OPPOSans 字体例外，随工程安装到共享 `fonts/`。 |
| `assets/logo.svg`、`assets/logo.c` | 不作为文件安装。素材源留在这里；生成的 C 数组经 `pgs_app_src` 等显式编入程序。需要运行时打开的 PNG、WAV、JSON 等必须输出到 `resources/`。合法的 `resources/assets/` 与包根的 `assets/` 不同。 |
| `resources/defaults.json` | 只读模板。启动时仅补缺失配置，不能覆盖已有偏好。用 `pgs_read_config` / `pgs_write_config`；存档、日志另存，不写包目录。 |

## 2. 内容校验与排版检查

PGS 只检查工程和配置内容（APP-01 至 APP-08，提供 ARM 暂存树时另查 APP-11）。APP-09、APP-10 属于独立的[排版检查](../tools/ci/check-format.sh)，不经过 PGS。两项检查都只读，不能互相替代。

- **APP-09 · JSON 格式。** 使用项目锁定的 Prettier 和[共享配置](../.prettierrc.json)：两空格缩进、LF、行宽目标 100。不把选择文件改成 JSON。重复键等错误先人工修复，不要靠格式化吞掉数据。
- **APP-10 · C/H 格式。** 使用仓库 [.clang-format](../.clang-format) 和 clang-format 14。检查各应用 `main.c`、`src/`、`tests/` 的 C/H；不批量重写外部引擎、转换素材、生成的网络图标头以及参与 core 分组哈希的 LVGL 配置。不要为规避检查将业务代码移到素材目录。
- **APP-11 · 安装验证。** 只对隔离、干净的 ARM 暂存树执行 `check --root`。核实入口、ELF、运行库、服务、图标和实际资源字节；不向 SDK target 或键盘写入。源检查可发现常见路径字面量，不能推导拼接路径、外部导入数据或资源是否实际可播放。

```bash
tools/escreen check template              # 单应用；可用多个 ID
tools/escreen check --all --json          # 提交前检查所有应用的内容
npm ci --include=dev --ignore-scripts     # 首次使用或依赖锁变化后准备 Prettier
npm run check:json                        # 只检查应用 JSON 排版
tools/ci/check-format.sh                  # 检查 C/H 和 JSON 排版
# 已有 ARM 暂存树时，指定这次实际编译的应用：
tools/escreen check template --root "$STAGE"
```

修改排版时直接用对应工具，例如 `clang-format-14 -i apps/template/main.c`。JSON 先校验内容，再用 `npx prettier --write apps/template/base/info.json` 整理单个文件，或 `npm run format:json` 整理所有应用 JSON。复查差异。VS Code 只对 JSON 启用 Prettier 保存格式化，使用项目本地版本。

依赖、错误返回和特殊路径见 [PGS CLI](../docs/development/pgs-cli.md)；托管和 ARM 检查见 [CI](../docs/ci.md)。不要手工改安装后的签名包或编译目录来让检查变绿。

## 3. AI 实施流程

1. **AI-01 · 计划。** 核对分支、当前差异和目标应用，保留他人工作。复用现有计划；新任务把目标、步骤和证据分别记在应用的 `docs/GOAL.md`、`TODO.md`、`DONE.md`，先定义正常、错误和恢复样例。检查素材来源、分发范围和占用。
2. **AI-02 · 实现。** 新建或开始修改应用时，先给目标 `base/info.json` 的 `version` 追加一次 `-dev`（如 `0.1.1-dev`）。已带后缀则保留，不重复追加、不自动递增。只读查看、诊断或运行不改号。只改应用时不改 core；实际修改 pgs_core 时，同样标记 `cmake/pgs-runtime.cmake` 的 `PGS_CORE_VERSION` 并同步目标应用的 `dependencies.pgs_core.version`。区分首屏、运行中、暂停、空列表、文件缺失、配置损坏、写入失败及返回路径。检查 536×240 上的中文、长文本、焦点、方向键、确认/返回、触控和计时边界；后台线程不直接操作 LVGL。处理取消、释放和退出，不改变全局音量或其他应用数据。
3. **AI-03 · 模拟。** 先复现再修复；独立数据、独立会话，检查画面、真实输入结果、适用的音频输出、异常路径和退出重进。已有 BoardDuet 授权时按用户要求用本次入口通知进度并展示模拟；没有入口就报告本地结果。模拟通过不等于真机通过。
4. **AI-04 · 实机。** 仅在任务授权且模拟通过后进行。核对主机账户、当前入口、机型与权限。构建、暂存、预检、安装、启动分别记录；核对签名和安装方案，遇新信任、降级、覆盖备份或权限不足先询问。超时只查原请求，断线不切回其他入口。不自动刷机、重启或信任密钥。
5. **AI-05 · 交付。** 报告修改、实测证据、未测项及回退办法，模拟和设备分列。实机通过且用户要求时才发验收通知和一次提示音，不替用户确认。检查差异，按问题点分开提交；不擅自推送、打标签或发布。
