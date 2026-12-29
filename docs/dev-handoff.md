# 开发联调：桌面与实板

[构建](build.md) · [PC 模拟器](../sim/README.md) · [隔离预览](development/agents.md#3-隔离预览) · [设置联调](setting-handoff.md) · [实板验证范围](setting-device/README.md)

## 内核改动硬性限制

先在原版上复现，记录机型、内核、镜像和实际表现，排除用户态配置、选错节点和其他写入者。没有证据证明必要性，不改内核、驱动、设备树、内核配置或间接引入的补丁。

确需修改时，改前单独说明依据、风险和回退办法，只改必要范围。改后以**【内核改动】**单列差异、同条件复测结果和未测项，区分源码、重建产物和实际刷写。见[协作约定](../AGENTS.md)和[显示复核记录](setting-device/phase2/hardware.md#内核改动复核)。

## 桌面预览

从仓库根目录执行，无需加载交叉编译环境。下例使用独立构建目录；按[隔离预览说明](development/agents.md#3-隔离预览)选择空闲槽位。启动器只运行已编译的程序，按 Ctrl+C 结束自己的会话。

```bash
out="$(mktemp -d)" &&
make sim PGS_APPS=menu SIM_BUILD_DIR="$out" &&
tools/agent-sim menu --build-dir "$out" --slot 2 --web
```

## 桌面问题排查

| 现象 | 检查方法 |
| --- | --- |
| 仍显示旧版图标或背景 | 核对程序、资源根和测试数据是否来自同一工程。PC 从源码读取时指定 `PGS_SHARE_DIR="$PWD"`。实板[桌面资源](../apps/menu/resources/)在 `/usr/lib/pgs/apps/menu/resources/`，公共字体在 `/usr/lib/pgs/fonts/`。 |
| 分割线或视频缺失 | 核对屏宽对应的 `divider_536.png` 或 `divider_800.png`、`ring.png` 和背景视频。模拟视频默认开启，检查 [CMake 配置](../cmake/pgs-config.cmake)是否找到 FFmpeg 开发库。 |
| 文本裁剪、状态图标或键位提示重叠 | 文本确定后先调用 `lv_obj_update_layout()`，再量宽和定位。核对父容器边界、对齐基准和缩放后的实际坐标；在目标分辨率检查长文本和中英文切换。 |
| 网络角标异常 | 对照[桌面实现](../apps/menu/src/menu.c)分别检查无网卡、有网卡无链路、已连接和双网卡。模拟时可用 `PGS_FAKE_WIFI=down` 查看断链样式，不能据此判断实板联网。 |
| 画面可见但操作无效 | 核对当前窗口和输入焦点，测试方向键、确认、指针、退出和重进。PC 不执行实板的[前台进程交接](architecture.md#d-bus-协调协议)。 |
