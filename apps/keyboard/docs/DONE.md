# 结果与证据

- 基线 d1c3ed0，分支 agent/keyboard-hid，子模块与基线一致。原检出其他目录的未提交改动未带入。原作者 Egahp。
- 源码核对：主题原先已用只读方式打开，但对所有主题无差别枚举、接收并请求 theme，电量依赖本地 fd。服务无原始按键接口。
- 首次连接检查：指定入口不存在，doctor、status 未能启动；未接触设备。后续仅在本次授权入口恢复后核对。

## 2026-12-28 · 本地完成，实机待连接

- 基线探针：向原读取线程提供匹配的模拟设备和快照，一次启动出现 1 次枚举、1 次只读打开、1 次整组刷新，停止后仍能取出旧批次。原接口不区分主题需求；原本就不是写入者。
- bff083b：界面通过[订阅接口](../src/keyboard_feed.h)声明实际控件需求。[读取线程](../src/keyboard_hidraw.c)仅在需要独立报告且描述符匹配时调用只读打开。纯电量不依赖本地 fd；蒜皮小鸟仅需按键动画和电量，不再请求整组状态。服务近期性、身份、代次和读端断开分别校验；停止后清空队列。
- 051e80f：应用 0.1.2，core 仍为 0.1.1。模拟发现旧 USB 图标在断开后还会闪烁；原动画未绑定控件，按控件取消无效。已改成按目标取消闪烁，并清除旧键帽、动画、锁定指示和 WPM。保留主题自带未知电量素材，无假满电或伪造速度。

### 验证

| 项目 | 证据与结果 |
| --- | --- |
| 构建和静态检查 | 仅选择 keyboard 的 PC 构建（SDL2、FFmpeg）成功；检查生成清单的应用版本、作者及 core。应用检查、Prettier、clang-format 14、GCC -fanalyzer -Werror 和差异检查通过。 |
| [读取线程测试](../tests/test_feed.c) | 用 GLib、SOCK_SEQPACKET 和假服务链接设备版线程，不接真 HID。普通构建通过，ASan/UBSan 连续 5 次通过。覆盖无订阅、仅电量、仅按键、按键加电量、仅状态、混合、短帧和释放、拒绝打开、过期、身份不符、同名换代、服务重启/旧版、HUP 重连、重复停止。 |
| [参数及指示器](../tests/test_params.c)和[协议契约](../../../services/settingsd/tests/test_keyboard.c) | 两套主题与异常配置、独立取消动画、帧长、队列溢出和电量解码，ASan/UBSan 通过。 |
| 私有总线联调 | 临时测试程序链接本应用读取线程、真实设置客户端和测试版 settingsd，以独立接收队列模拟硬件。只显示电量、完整状态、两个消费进程同时运行三种情形通过。并发观察窗口内共一次电量查询、五项状态各一次，偏好 revision 仍为 1。这不是实际多 fd 或实板时延证明。 |
| 536×240 本地模拟 | 隔离数据和 Xvfb，普通模拟器核对初始未知、Esc、上下、确认、指针点击 BACK、切换主题、退出重进。另用临时测试链接替换 PC 空数据源，向真实读取线程注入合成报告。核对默认主题状态、键帽、77 WPM → 断开 N/A → 恢复 0 WPM，旧 USB 闪烁不再出现；小鸟按键、掉线回待机、恢复充电和再次响应通过。测试夹具未加入应用包。 |
| 音效和隔离 | 两套内置主题没有独立按键音。初次普通模拟的 SDL 初始化有宿主总线连接；显式隔离总线地址后重测，两套夹具及普通模拟的 openat/connect 跟踪未见宿主系统总线、串口枚举、hidraw 或声卡访问。采用虚拟音频驱动，未验证实机出声。 |

在仓库根目录复测（临时构建目录，读取线程测试需要 GLib 开发包）：

```sh
out=$(mktemp -d)
cmake -S . -B "$out" -DPGS_APPS=keyboard
cmake --build "$out" --target pgs_keyboard test_keyboard_params test_keyboard_feed --parallel 4
"$out/bin/test_keyboard_params" "$PWD"/apps/keyboard/resources/themes/*/config.json
"$out/bin/test_keyboard_feed"
tools/escreen check keyboard
```

### 未完成与恢复

本次 BoardDuet 入口文件缺失，不能验证 doctor 的 preview.set、身份、权限、program.preview 或设备状态。未通过其他入口操作；未远程展示、切实时、打包、暂存、安装、发验收通知或响铃。恢复本次授权入口后，从身份与模拟展示核对开始，再做单包预检、部署与实机交互。未部署，设备无需回退；源码可在独立分支逆序撤销 051e80f 和 bff083b，无须清除用户数据。
