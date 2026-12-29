# 结果与证据

> 最新状态见末节：keyboard 0.2.0-dev 与配套服务已在 1.91 实机部署，用户反馈小鸟按键动画看起来正常。下文缺少入口、权限不足等均为历史阶段记录。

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

## 2026-12-29 · 应用侧订阅边界

- fd41ce1，keyboard 0.1.3，core 0.1.1，作者、资源和原选项不变。沿用独立工作树，只改 keyboard。
- [视图](../src/pgs_app_keyboard.c)按已创建控件分别选择宏、层、锁定灯、输出和 WPM；只消费[命名字段](../src/keyboard_feed.h)，不再读取 HID 命令号和字节偏移。[适配器](../src/keyboard_batch.c)只保留约定前缀。电量独立来自服务，不接收本地电量报文。
- 首屏就绪后再订阅；切到后台停止读取、清空旧提示和事件，重新进入前台只接受新的状态。线程或唤醒描述符创建失败时，间隔 1 秒重试，避免持续创建。
- [测试](../tests/test_feed.c)补充字段映射、同字段合并、实测零速度、仅 WPM 时丢弃无关层和按键。PC 编译、参数及动画检查、键盘契约通过；通信测试在 ASan/UBSan 下连续 3 次通过。应用校验、Prettier、clang-format 14、GCC -fanalyzer -Werror、git diff --check 通过。
- 独立 Xvfb + 虚拟音频，临时测试链接模拟设置快照、键盘报告和前后台切换，注入首次订阅失败。两套主题均验证延迟重试、前台显示、后台退订及清除、恢复不重放、再次响应、Esc / 方向键 / 确认 / 点击返回和切换主题。未验证实机出声。
- **范围边界**：本轮尚未改公共客户端、系统服务和总线策略。现有服务只共享版本和电量等遥测，仍需经校验的只读 HID 队列接收其他状态与动画。字段过滤发生在应用接收侧，不会把服务已有的 theme 初始化组变成单项设备查询。公共侧仍需扩展低频状态快照、受限 WPM 和前台按键事件通道，并验证权限撤销、背压和旧服务降级后才可移除应用端 HID 监听。
- 本次 BoardDuet 入口仍不可用，未安装、未通知验收。源码恢复到上轮可在本分支撤销 fd41ce1；没有设备变更。

## 2026-12-29 · 第二阶段完成（源码、模拟与隔离 ARM）

本节替代历史的“仍需应用只读打开”结论。独立分支 agent/keyboard-hid，起点 f752291；仅修改 keyboard、settings_client 和 settingsd。应用 0.2.0，作者 Egahp，core 0.1.1。

- ebc33dc：[客户端](../../../modules/settings_client/client.c)通过可选的 [status-v1](../../../modules/settings_client/keyboard_wire.c) 读取四组状态。收到变化通知后更新快照；键盘订阅者定期复查服务可达性，不等于轮询硬件。新增[私有事件接收](../../../modules/settings_client/keyboard_stream.c)，按当前 epoch 和 generation 提取事件。
- 7be375f：[设备线程](../../../services/settingsd/keyboard/keyboard.c)复用既有的读写描述符处理上报与查询。公开状态按组缓存；独立唤醒监听仍留在服务内。新增[单向通道](../../../services/settingsd/keyboard/stream.c)，经 D-Bus 定向返回 SOCK_SEQPACKET 的接收端，不把按键或 WPM 写入快照或信号。[主题适配器](../src/keyboard_hidraw.c)沿用文件名以兼容静态检查入口，不再枚举、打开或解析 HID，也不再编入其他应用的传输源码。
- b696e35：保留文档引用的[原适配器头文件路径](../src/keyboard_hidraw.h)，只声明服务数据投影。再次通过 ARM、应用单测和静态分析，私有事件联调连续 3 次通过。
- 当前固件以受信 UID 为基础。私有订阅额外核对调用 PID、前台锁、已安装主题程序的设备号和 inode、设备代次及能力，发送前复查前台及程序身份。一个前台主题通道，不宣称可隔离恶意 root。无前台、屏幕关闭、失联、换代或慢读者堵塞时停止发送；私有通道失效不撤下仍有效的公共状态。

### 测试与证据

| 项目 | 结果 |
| --- | --- |
| 应用和协议单测 | [主题字段映射](../tests/test_feed.c)、[参数和指示器](../tests/test_params.c)、[服务协议及背压](../../../services/settingsd/tests/test_keyboard.c)通过 ASan/UBSan。覆盖空订阅、已知零值、旧能力、非法报文、过期、满队列、只读方向、错代、非前台、屏幕关闭和堵塞时断开。 |
| 私有 D-Bus | CTest 3/3 通过，含 57 项系统服务集成用例。[新增用例](../../../services/settingsd/tests/integration.py)连接[真实主题适配和客户端](../../../services/settingsd/tests/test_keyboard_live.c)，使用模拟硬件及真实前台锁，验证第二个调用者读取缓存无额外请求、非前台拒绝、收回及重新获得前台权限、断开、不重放旧事件、偏好内容不变。 |
| 新旧交叉 | 与改造前的服务、客户端分别联测：新应用在旧服务上只收到有效电量，未触发一组主题查询；旧客户端可读新服务协议和电量。 |
| 536×240 模拟 | Xvfb、SDL2、FFmpeg、独立数据。临时测试链接将标准 PC 空数据源替换为本版客户端与服务，合成硬件报告。默认主题 77 WPM → 停服 N/A → 重启后 0 WPM，旧键帽不重放；蒜皮小鸟停服重启后恢复电量和按键动画。Esc、方向、确认、点击 BACK、切换重进通过。虚拟音频，无新增按键音；跟踪两套界面未见访问宿主 hidraw、串口 sysfs、系统总线或声卡。 |
| ARM 与静态检查 | 隔离交叉构建 keyboard 和 pgs-settingsd，均为 ARM EABI5、链接 GIO、无测试入口；应用符号表含新客户端，不含 uart_hid。仅在新建本地临时根安装所需运行库和 keyboard 组件，`tools/escreen check keyboard --root` 通过，应用暂存根不含服务。GCC -fanalyzer -Werror、clang-format 14、Prettier、应用校验和 git 差异检查通过。 |

在仓库根目录复测服务（主机 GLib 开发包、dbus-run-session、gdbus、Python 3；应用构建见上文）：

```sh
build=$(mktemp -d)
cmake -S services/settingsd -B "$build" \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-no-pie"
cmake --build "$build" --parallel 4
ctest --test-dir "$build" --output-on-failure --no-tests=error
```

### 实机仍待验证

指定 BoardDuet 入口仍缺失，未改用其他设备入口，未远程预览、签包、部署或发送验收提示。主机测试不代替生产系统总线策略、已安装程序身份、真实键盘、热插拔、休眠唤醒和实际声音验证。完整能力需先由固件侧提供配套服务与 [D-Bus 策略](../../../services/settingsd/dbus/com.pgs.Settings1.conf)；旧服务上只安装新版主题不会得到实时数据。服务不随应用升级。未改设备，无须板端回退；源码回退可按 b696e35、7be375f、ebc33dc 顺序撤销并重新构建，保留用户选择和资源。

## 2026-12-29 · 恢复连接，预检阻止安装

- 新入口的 doctor、status 核对通过：escreen-191、完全接管、ADB 在线，实板型号为 1.91。模拟预览请求只看到 queued，未据此判定通过；实时预览由 doctor 确认 live。板上 keyboard 是内置 0.1.0，core 0.1.1 对应槽位存在。旧服务可读 Ready / Fresh，但服务二进制与系统总线策略均无 OpenKeyboardStream。
- 再次通过主机应用测试、私有总线 57 项用例、显示与键盘契约（CTest 3/3）和 ARM 暂存树检查。直连入口绑定的主检出是 0.1.1，故采用工程支持的 dev-package --root --dev-version 对独立工作树 81bc75a 的新建 ARM 暂存根签包，避免误装旧源码。使用原有开发者身份，无信任变更。
- 仅通过本次入口传输 keyboard 0.2.0-dev（11,619,767 字节），stage 和原号 receipt 均 succeeded，摘要一致。deploy-list 略过该包，按暂存摘要查 deploy-plan 返回 UNTRUSTED_SOURCE。用设备包管理器的只读开发者证明核对，签名与包一致且为 trusted，但内置 keyboard 不在授权范围。未提交 deploy，未替换服务、总线策略或应用，未发送验收提示。

## 2026-12-29 · 1.91 实机部署与回归

- 接续已暂存的 0.2.0-dev。重新核对本次入口、设备型号、完整控制、ADB 在线和包摘要；在用户明确确认后使用原有开发者证明，只追加内置 keyboard 的更新范围，核对其他授权集合不变。未新增签名、未刷机、未重启整机。
- 新预检从 0.1.0 升级到 0.2.0-dev，唯一安装风险为开发包来源；不替换运行库、不覆盖已有备份。配套组件独立备份于板端 `/etc/pgs/.before-keyboard-1c3d5abe34e3/`，保留 original-daemon、original-policy。核对旧文件后切换服务及策略，系统总线 ReloadConfig，无须重启总线。就绪检查通过，备份与旧件摘要一致。服务执行文件摘要前缀 e1eedf662958，策略 efffe5591727。
- 安装、首次启动和两次主题切换后启动使用不同请求号，原号回执均 succeeded；安装 verified=installed，三次启动 verified=running。内置 0.1.0 仍可恢复。实机进程对应本次 ARM 应用（摘要前缀 877365027ee2），使用 core 0.1.1。测试前后系统偏好与主题选择文件摘要不变。
- 小鸟主题：读取原选择并显示电量和充电状态；抓到啄键动画和随后待机画面。Esc 打开列表，指针点击 BACK 返回；上下移动焦点，确认 default，回桌面后重新启动。默认主题四组缓存有效（known=15），支持按键和 WPM（streams=3），显示层、锁定灯、输出、电量及实测 0 WPM。高帧率主题普通截图报告 FRAME_BUSY，改用限时暂停目标渲染后由同一截图入口取帧；复核进程自动恢复，无遗留暂停。
- 默认主题前台重启设置服务一次，主题 PID 未变。私有连接恢复、状态重新齐备，截图核对无旧键帽残留。重启脚本尾部诊断因监护进程没有 HID 描述符返回非零；未重发重启，独立只读核实监护和工作进程、摘要、Ready/Fresh、已连接套接字及画面。主题进程持有 DRM、无 hidraw；服务工作进程有一个读写、一个唤醒只读 HID 描述符。指针选回蒜皮小鸟并重新启动，保留该主题供验收。
- 实测使用板端标准导航输入和逻辑指针，不把它们当作 MCU Monitor 报告。未测物理热插拔、持续打字下 WPM 数值准确性、物理触摸面板和扬声器出声。已发送验收步骤及一次 ready 请求，doctor 核对同号，最近状态为 queued；没有据此声称已播放或用户已验收。
- 回退方式：如需回退，先退出主题，经部署列表预检恢复保留的内置 0.1.0；如需恢复系统组件，先确认仍是本次版本，再停服务、按备份恢复原策略和程序、重载总线策略并启动服务，复核桌面、状态及输入。勿覆盖用户偏好。

### 用户实机反馈

用户试打后反馈蒜皮小鸟的按键动画“看起来正常”。此项为实际观感确认，不代表已量化漏键率或延迟。
