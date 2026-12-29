# 开发交接备忘(踩坑与工作流)

本文汇总近期迭代(菜单 UI、网络状态角标、PC 模拟器调试)中踩过的坑与已验证的
工作流。**新开发任务开始时先读完本页**，区分已验证结论和待验证假设。

> 实板设置后端：[八阶段开发计划](setting-device/README.md) · [第一阶段偏好服务](setting-device/phase1/verification.md#验收记录) · [第二阶段显示与本机信息验收](setting-device/phase2/evidence.md#第二阶段验收复核) · [第三阶段键盘与共享电池实现及验证](setting-device/phase3/README.md)。单独升级应用不会安装系统服务。
>
> 接续开发：先核对[第三阶段剩余现场项](setting-device/phase3/README.md#现场补测清单)，再按[后续共用契约](setting-device/contracts.md#6-后续阶段共用契约)分别查看 [WLAN](setting-device/phase4/README.md)、[USB](setting-device/phase5/README.md)、[蓝牙](setting-device/phase6/README.md)、[音频](setting-device/phase7/README.md)、[语言、时间与电源](setting-device/phase8/README.md)。这五篇是开发设计，不是板端操作说明。

## 内核改动硬性限制

**没有明确的验证结论，或不能证明改动确有必要，不得改内核。任何内核改动都必须单独、醒目地向用户说明。** 适用于所有阶段，包括 SDK 中的驱动、通用代码、模块、DTS/DTSI、Kconfig、defconfig、配置片段，以及由补丁或构建脚本间接引入的变化。

1. **先验证原版。** 记录机型、运行内核和镜像、复现步骤、预期与实际结果，排除用户态配置、错误节点和其他写入者。涉及硬件效果必须有对应实板证据。代码看起来可疑、命令格式不同、缺少自定义接口、缓存值一致或编译通过，都不能单独证明有缺陷。
2. **先说明必要性。** 给出问题定位和现有接口或用户态方案不能满足要求的原因。原版已满足需求或证据不足时，保留原状；不得为验证猜想顺手改驱动、改初始化表或加私有接口。
3. **改前明确提示，改后逐项交代。** 用 **【内核改动】** 单列涉及的文件、机型、行为变化、依据、风险、验证和回退办法，不混在应用更新里。只改必要范围；按相同条件复测，列明结果、未验证项和保留或撤回的结论。分别说明源码差异、产物重建和是否刷写，不把本地构建说成板端生效。回退时核对原有差异，不能覆盖无关工作。

示例：[设置第一、二阶段内核复核](setting-device/phase2/hardware.md#内核改动复核)。通过既有 sysfs 接口进行受控验证，不等于修改内核。

## 1. 构建与模拟器(最常见的坑)

### 1.1 严禁裸 `make`

模拟器构建必须走封装入口:

```sh
cd "$(git rev-parse --show-toplevel)"  # 在 escreen 仓库内执行
source env.sh >/dev/null
pgs sim          # 构建 + 运行
```

`env.sh` 的 `pgs` 函数会把 `CC=arm-...-gcc STAGING_DIR=...` 传给 make,子 make
继承后交叉工具链会污染 host 构建(报 "unsafe header/library path" 或
`gnu/stubs-soft.h` fatal)。已在 `Makefile sim` 目标内修复:

- `sim` 配方强制 `CC=$(SIM_CC,默认 gcc) STAGING_DIR=`;
- 用剔除 Buildroot `host/bin` 的 `PATH` 跑子 make,避免 cross pkg-config 返回
  ARM staging include;
- PC_SIM 分支(`cmake/pgs-config.cmake`,STAGING_DIR 为空时)才走 pkg-config
  找 SDL2;交叉构建不受 PATH 污染影响。

历史上这两个污染源都造成过 `pgs sim-web` exit 2。

### 1.2 编译器切换后必须删 `build-sim/`

CMake 缓存换编译器不可靠;且 configure stamp 只比对 `CMAKE_ARGS+Makefile`,
不检测工具链变化。换 gcc/clang 后直接 `rm -rf build-sim` 再构建。

### 1.3 旧进程残留(两类)

- **二进制替换后**:旧 `pgs_menu` 进程映射着 "(deleted)" 二进制会继续渲染旧
  UI。改代码重启后必须确认 `/proc/$(pgrep -f pgs_menu)/exe` 无 "(deleted)"。
- **端口残留**:残留的 websockify(旧会话遗留)会占 `:6080`,新实例 bind 失败
  静默退出、pidfile 悬空(`sim-web.sh status` 显示 stopped 但页面仍 200)。遇
  此先 `ps aux | grep -E 'websockify|x11vnc|pgs_menu'` 杀旧进程,再
  `bash sim/sim-web.sh restart`。

### 1.4 标准重启/验证流程(可直接复制)

```sh
cd "$(git rev-parse --show-toplevel)"  # 在 escreen 仓库内执行
bash sim/sim-web.sh stop >/dev/null 2>&1
pkill -f pgs_menu 2>/dev/null
sleep 1
# 需要注入伪造状态时加前缀,如 PGS_FAKE_WIFI=MyWiFi / down
PGS_SHARE_DIR=../sdk/buildroot/output/rockchip_rk3506_pgs/target/usr/lib/pgs \
PGS_FONT_PATH=../sdk/buildroot/output/rockchip_rk3506_pgs/target/usr/lib/pgs/fonts/OPPOSans-M.ttf \
bash sim/sim-web.sh start >/tmp/simweb.log 2>&1 &
sleep 12
readlink /proc/$(pgrep -f 'build-sim/bin/pgs_menu' | head -1)/exe   # 应无 "(deleted)"
```

浏览器入口:remote-ssh 下集成浏览器的 localhost 指向用户本地机,**必须用
LAN IP**:`http://<主机LAN IP>:6080/vnc.html?autoconnect=true`。

### 1.5 视频背景依赖 `LV_USE_FFMPEG`

- PC_SIM 下 `PGS_SIM_FFMPEG` cmake 默认已 ON;若关着则菜单背景视频编译为空、
  回退纯黑。历史上"背景消失"根因即此。
- aurora mp4 源文件已归档进 `apps/menu/resources/`,`CMake install(DIRECTORY)`
  自动装到 `/usr/lib/pgs/apps/menu/resources/`;清理 buildroot output 不会丢,
  但**设备侧要用新素材必须重新 `make install` 到 target**(或重装 share)。
- 屏幕上下缘的粉紫渐隐条是静态 PNG `divider_<W>.png`(`tools/make_menu_assets.py`
  生成)，已和光环图一同纳入桌面资源。更新素材时用 `--out apps/menu/resources` 输出到源码包，再重新安装，避免下次同步丢失。

## 2. LVGL 9.2(本分支)API 陷阱

以下均为实际踩过并验证:

| 陷阱 | 表现 | 修法 |
|---|---|---|
| `lv_obj_align()` 之后 `lv_obj_set_x/y()` 无效 | 对象"钉死"在初始 align 位置:有坐标有宽度有文本却不可见 | `set_x/y` 不会清除 `LV_STYLE_ALIGN`,每次布局 align 重新生效覆盖。需精确摆位的对象一律**不调 align**:先定稿文本→`lv_obj_update_layout`→量宽→纯 `set_pos`,偏移用本地变量算 |
| `LV_SIZE_CONTENT` 父容器不计 align 偏移摆放的子对象尺寸 | 子对象被裁剪消失 | 底片/容器宽度必须在 `lv_obj_update_layout()` 后按实测子对象宽手动 `lv_obj_set_width()` |
| 链式 `align_to(OUT_LEFT_MID)` 读已被 set 过的对象坐标 | 读 `get_x()` 拿到的是旧 coords,链式累加错位 | 偏移量用本地变量算,勿读链上对象的 get_x |
| `lv_obj_align` 无 target 参数 | 相对对齐用 `lv_obj_align_to`;注意 `OUT_RIGHT_MID` 有子像素行偏移 | 精确同行优先手动锁定坐标 |
| `LV_OPA_*` 枚举只有 10 的倍数 | 85/75/55 不存在 | 用 90/80/70/50 |
| 多行 label 行内左对齐 | 多行 label 整体右锚定但行内参差 | 必须 `LV_TEXT_ALIGN_RIGHT` + 固定宽度文本框 |
| 渐变拆段取色 | 手调色值不连续 | `lv_color_mix(c0, c1, p*255/s)` 按跨度整数 x2 数学(免浮点),分割点取间隙中点 |

其他:OPPOSans-M 字体无电池/WiFi/齿轮/⏎ 等符号字形,状态图标需手绘或外部
素材;图标 32px→18px 用 `lv_image_set_scale(256)` 1:1 渲染。

## 3. 像素级验证方法论(必须遵守)

UI 对齐/字形结论**一律以 raw 像素扫描为准**,不要相信放大目测:

- **放大图会误读**:4x/8x neighbor 放大曾把地球图标误读成 `‹···›`、把渐变
  暗端误判为"缺一截"。**raw 逐像素扫描 > 70 亮度阈值**(不是 >120——渐变左
  端 dusty azure max 通道 <120,只扫亮部必漏)。
- 抓帧:`ffmpeg -f x11grab -video_size 1024x600 -i :99 -frames:v 1 -f rawvideo
  -pix_fmt rgb24 /tmp/f.raw`,python 逐像素读。SDL 窗口 536x240 位于整帧
  (244,180)——这是**整帧坐标**,crop/scale 前勿再加换算。
- 视觉放大给人看:`ffmpeg` raw crop(x244 偏移,y 180..420)→ rawvideo 536x240
  → `scale 1072:480`(neighbor)→ PNG → view_image。**只用于最终目验,不用于
  精确结论**。
- 判定"静态 UI vs 视频内容 vs 渲染伪影"三连法:双帧对比(0.6s 两帧不变→静态
  UI)÷ 全帧扫描视频缘亮度 ÷ `xwininfo` 确认窗口几何。曾据此证明屏幕上下缘
  亮条是 divider 静态装饰而非视频伪影。
- 动画像素验证:ffmpeg crop 目标像素区 rawvideo,python 算亮度序列看波动;
  裁剪坐标必须先逐列扫描墨水位移定位,凭估算易偏 4-5px。

## 4. 环境与工具链

- **PIL 只在 `python3.10`**(PIL 10.3.0)。`python3` 无 PIL(ModuleNotFoundError),
  `python3.11` 无,`python3.12` 有 9.0.1 但统一用 3.10。素材生成一律:
  `python3.10 -c "import make_menu_assets as m; ..."`。
- 网络状态角标模块在 `apps/menu/src/menu.c`(约 240-700 行),图标数据在
  `apps/menu/src/net_icons.h`(由 `tools/fluent_icon2c.py` 生成,纯 python)。
- `fluent_icon2c.py` 已修的坑:**Q 终点是 (v2,v3) 不是控制点**、弧线
  atan2+单调 sweep、多 path findall、注释闭合 `*/`、支持 S/T 隐式命令。
- `PGS_FAKE_WIFI` 语义:`MyWiFi`=注入 wifi 行预览;`down`=强制 hw_wifi=true
  预览红条断连态;缺失/0=不注入(主机只有 enp6s18 一块物理网卡,不注入即
  天然验证"无 wifi 网卡隐藏")。
- git 工作流:`temp/` 已被 .gitignore 忽略(会话工作区,勿入库);提交前
  `git status --short` 确认干净;commit message 用中文 `menu: ...` 风格。
- 设备侧资源变更(素材、字体)需重新 `make install DESTDIR=<target>` 才生效,
  模拟器 share 目录与设备 share 目录是两套。

## 5. 网络状态角标现状(2026-12-14 收敛, HEAD=4a2f298)

演进史(新→旧):4a2f298(gitignore temp)→ fe6a59c(硬件分级显示)→ 95659a0
(条目间距 16px)→ 140e15d(竖条每条目一根)→ 1b72722(横线改竖条)→ b347cc4
(下移)→ d452057(右边距 8px + divider 5px)→ c5816a0(下划线两段)→ 4d2d8b0
(下划线版)。

当前结构(用户已认可,勿随意回退):

- 每条目结构 `[3x16 竖渐变条][label][18px 图标]`,右锚定链式布局,所有
  TOP_RIGHT 与偏移统一走 `NET_EDGE=8`(与左上 ESCREEN accent 左边距对称)。
- 双条目时 wifi 前有线后;无有线网卡时 wifi 锚 TOP_RIGHT。
- 竖条配色:`NET_BAR_HOT=0x6f9fe8`(dusty azure)→ `NET_BAR_DEEP=0xc07098`
  (dusty rose),与左上 accent 完全同参,呼应 aurora 背景。
- 状态三态:①无网卡硬件(wifi 槽整体隐藏)②有网卡无链路(文本隐藏+wifi
  图标切 `g_fluent_wifi_off` 划线态+竖条红渐变 `0xe07070→0x902f2f`)③正常
  链路。`net_scan_hw()` 扫 `/sys/class/net` 且要求存在 `device` 符号链接
  (自动排除 lo/veth/tun 虚拟口)。
- 用户否决过的方案(**不要再加回**):圆形徽章+字标(太塑料感)、胶囊底片
  网络角标("非常不协调")、横线下划线("太丑")、左下实时时钟(已移除)、
  静态落款(已删)。用户的否决倾向:扁平、与 ESCREEN 排版语言一致、克制。
- 键位提示条底部布局曾出 bug:从右往左排布必须"先放置再减光标",混用顺序
  会重叠。

## 6. 快速核对清单(改动菜单 UI 后)

1. `source env.sh && pgs sim` 构建零错误(不要跳 env.sh);
2. 重启 sim-web 后 `readlink /proc/PID/exe` 无 "(deleted)";
3. raw 像素探针核对对齐/间距(≥ >70 阈值);
4. 放大目验整体观感;
5. `git status` 干净、提交信息中文 `menu: ...`。
