# 设置交接：应用网络代理

**范围**：连接用户已有、无需认证的 HTTP、SOCKS5 或 Mixed 端口。配置属于设备，不随热点切换。默认关闭。
不提供节点、订阅、代理服务器、VPN、自动发现或路由器设置。若代理运行在电脑上，电脑关机时它也会不可用。

## setting 接入

设备后端链接现有 `pgs_settings`，包含 [pgs_proxy.h](../../modules/settings_client/pgs_proxy.h)。
PC 预览使用自己的 mock，不调用宿主机网络或系统总线。设置页只管理草稿和任务，不直接写文件、改环境或做联网测试。

| 操作 | C 接口 | 注意 |
| --- | --- | --- |
| 进入或重读 | `pgs_proxy_read()` | 只有 `OK` 才使用 `event.snapshot`。读取失败不等于关闭；`writable=false` 不允许提交。 |
| 校验 | `pgs_proxy_valid(&draft)` | 启用时必须给出纯 IPv4 或 ASCII 主机名（最多 253 字节）和 1–65535 的端口。拒绝 URL、路径、凭据、非标准数字 IP。 |
| 测试 | `pgs_proxy_test(&draft)` | 测试启用的草稿，无须先保存。不会改变配置；返回 `result`、`elapsed_ms`、`http_status`，没有快照。 |
| 保存 | `pgs_proxy_save(&base, &draft)` | `base` 是编辑开始时的原始快照，含 epoch 和 revision。成功返回回读快照。关闭只需传全零草稿，保留上一次已保存的服务器和类型。 |

`pgs_proxy_config_t` 字段：`enabled`、`type`、`host[254]`、`port`。类型选择：

| 界面 | 枚举 | 请求方式 |
| --- | --- | --- |
| HTTP | `PGS_PROXY_HTTP` (0) | HTTP 代理；HTTPS 走 CONNECT |
| SOCKS5 | `PGS_PROXY_SOCKS5` (1) | socks5h，目标域名由代理解析 |
| Mixed（混合端口） | `PGS_PROXY_MIXED` (2) | 通过该端口的 HTTP 能力连接，无探测切换 |

每个编辑器只保留一个 `pgs_proxy_job_t *`。提交时复制输入，不需要 UI 运行 GLib 循环。
在已有定时器中轮询，**不要**在 LVGL 线程循环等待：

```c
pgs_proxy_event_t event;
if (job && pgs_proxy_poll(job, &event)) {
    pgs_proxy_free(job);
    job = NULL;
    /* 按本次操作及 event.result 分发；仅成功读取/保存时替换 base。 */
}
```

编辑内容变化时废弃旧测试结果；离开页面释放任务。释放仅取消本地等待，不撤销已经受理的写入。
重进时重读。后台至多一个探测，旧探测收尾前新测试可能返回 Busy。配置已保存和网络可用是两件事。
已运行的应用需要完全退出后重新打开，不要求重启键盘。

### event.result 对照

| 结果 | 含义和处理 |
| --- | --- |
| OK | 读写成功，或本次测速在同一条可信 TLS 连接上两次收到 HTTP 204。不代表业务登录成功。 |
| InvalidChange | 地址、端口或类型无效，或测试了关闭状态。 |
| Conflict | 配置或服务代次变化。重读并保留草稿，不能自动覆盖。 |
| ReadOnly / AccessDenied | 存储只读或调用无权限。 |
| WriteFailed / CommitUncertain | 写入失败 / 提交结果不确定；保留草稿，后者先重读核对。 |
| Offline / NotReady / Unsupported | 服务离线、尚未就绪或不支持接口。不是代理被用户关闭。 |
| StorageError / UnsupportedSchema | 配置无法可信读取或格式版本不支持，不覆盖原文件。 |
| Busy / ProbeFailed | 正在检测 / 检测组件不可用。稍后重试或核对系统版本。 |
| NetworkUnavailable / DnsFailed | 无网络路径 / 代理主机名解析失败。 |
| Timeout / ConnectionFailed | 超时 / 未连上代理端口。检查地址、端口及服务是否开放。 |
| AuthRequired / ProxyDenied | 需要身份认证或不接受无认证连接 / 代理明确拒绝。 |
| ProtocolError / TargetUnavailable | 端口协议不匹配或响应异常 / 无法复用连接、测试站不可达或未返回预期的 204。 |
| CertificateError / ClockOrValidity / TlsError | 证书链或主机名错误 / 系统时间或证书有效期异常 / TLS 协商失败。 |

测试只在用户请求时，通过所选代理向 `https://www.google.com/generate_204` 发出两次不带凭据的 HEAD，不跟随重定向。
参考 [Mihomo 统一延迟](https://github.com/MetaCubeX/mihomo/blob/Meta/adapter/adapter.go)：首次请求预热，在同一条已验证 TLS 连接上用单调时钟计算第二次请求到响应头的时间（最低 1 ms），不含建连和 TLS 握手。不是 Ping，也不是按钮等待总时间。
两次都要求 204；不复用失败的首轮结果、不重连或改为直连。单次套接字超时 5 秒，服务总期限 9 秒。
只在 `OK` 时显示延迟；`Timeout` 显示“超时”，其他失败按错误码提示。
仅判断这个目标的链路，不推断其他站点、账号、地区或业务可用性。

## 系统实现与部署

- [接口](../../modules/settings_client/com.pgs.Settings1.Proxy1.xml)：系统总线 `com.pgs.Settings1`，对象
  `/com/pgs/Settings1/Proxy`，接口 `com.pgs.Settings1.Proxy1`。独立于原十项偏好和 Reset。
  当前开发镜像仅允许 root 读写与测试；同 UID 不是应用隔离。Changed 只提示失效，不广播地址。
- [持久化](../../services/settingsd/proxy/proxy.c)：使用受信任的用户分区系统目录
  `/userdata/pgs/system/proxy.json`，schema 1、单独 revision；临时文件、文件同步、原子替换、目录同步及回读。
  从未保存时 revision 为 0；内容未变不递增。旧 epoch 或 revision 拒绝写入。
- [会话](../../services/session/proxy.c)：监听系统服务换代与配置变化，更新桌面 D-Bus 激活环境。
  服务掉线保留已应用的环境并重试；冷启动发现保存文件会短暂等待服务，但不会无限阻塞桌面。
  如果首次读取持续失败，应用可能在没有新配置时启动；服务恢复后应重新打开。
- 对遵循 `http_proxy` / `https_proxy` 的应用有效，回环名称和地址列入 `no_proxy`。
  不拦截自建 socket、不接管所有流量、不修改系统 DNS、路由、NTP 或 SSH。
  使用可信代理；HTTP 明文内容及 CONNECT/SOCKS 目标对代理可见，HTTPS 保持端到端系统验证。
- [Python 适配](../../services/settingsd/proxy/pgs_proxy.py)与[启动钩子](../../services/settingsd/proxy/pgs_proxy.pth)
  由配套 Buildroot 的 pgs-escreen 包安装到目标 Python site-packages。只在桌面 SOCKS5 模式为 urllib 的
  socks5h 请求适配连接，不更换全局 socket、不修改 SSLContext。不加载 site 的 Python 启动方式不适用。
  更换 Python 版本需复测 urllib 的连接工厂。仅更新 setting 应用不会安装系统支持。
- 回退：优先关闭代理，重新打开联网应用。固件回退时配套恢复系统服务、总线策略及 Python 组件；
  不删除用户工程、应用数据、身份或证书。

## 验证

主机隔离回归需要 Linux、GLib 开发包、D-Bus 工具、OpenSSL、python3-dbus 和 python3-gi。

```sh
tmp=$(mktemp -d)
cmake -S services/settingsd -B "$tmp"
cmake --build "$tmp" --parallel 4
ctest --test-dir "$tmp" --output-on-failure
```

2026-12-30：私有总线覆盖读写、禁用保留、会话冷启动和切换、过期提交、权限、写入故障、
格式保护、认证拒绝、超时和并发；[隔离传输测试](../../services/settingsd/tests/test_proxy_transport.py)
覆盖 TLS、代理端解析、两次 204 的计时边界、连接关闭、次轮超时、异常状态、本机例外和失败不重试直连。
ARM 交叉构建服务和客户端；使用 Buildroot 安装钩子临时暂存并编译 Python 模块，
QEMU 中的目标 Python 3.11、curl 和探测器经临时测试端口访问可信站点，三种配置均返回 HTTP 200，
SOCKS5 下 Python 与 curl 均拒绝主机名不匹配的证书。Mixed 按 HTTP 路径验证，并非真实双协议服务器验收。
这组结果仅覆盖隔离环境。实板验证见下方，完整固件、USB ICS 切换、断电重启及目标业务仍需单独验收。

### 2026-12-30 · EScreen 1.91 实板更新（首次部署，原测速目标）

旧版系统（3aaceb9c-dirty、Linux 6.1.99）已有带代理入口的设置开发版，但无 Proxy1 和系统 CA。
从设备一致性快照制作专用 rootfs，加入当前 ARM 服务、启动脚本、D-Bus 权限、Python 适配、curl 和 118 个公共根。
只写 rootfs，不写 boot、分区表或 userdata；镜像含设备数据，不能用于分发或其他设备。
此版本 Loader 只允许读 eMMC 前 32 MiB，超出范围返回填充值。禁止把这种读取当作完整备份。
刷前校验 ADB 快照两端 SHA-256、ext4 和 25 个保留文件；刷后 Loader 核对分区起始 3 MiB，
回到 ADB 后核对 364 个更新文件或链接及 25 个保留文件，无差异。不是整分区回读。

WLAN 联网后 ntpd 自动校时；GetProxy 返回关闭且可写，桌面获得会话环境。实机 TestProxy
经仅在回环监听的临时测试端口，HTTP、SOCKS5、Mixed（HTTP 路径）到 www.python.org 均返回 200，
HTTP 407 返回 AuthRequired，测试前后配置一致。curl 直连 auth.openai.com 的证书校验通过，HTTP 403 不代表业务登录。
未修改用户代理、应用、配对和签名信任。首次部署时未验证用户实际代理、应用登录、USB ICS 切换、断电重启或完整固件发布。

### 2026-12-30 · Google 统一延迟

1.91 实板使用已保存的 Mixed 配置，原探测总耗时 1064、1228 ms。切换目标和口径后，
临时运行的第二次请求分别为 239、366、247 ms（两次请求加握手共 1365、1296、946 ms）。
只替换探测模块后，系统总线 TestProxy 实测 214 ms、HTTP 204，保存的代理配置未变。
不同站点和计时口径不能用于推断链路提速。新目标下 HTTP、SOCKS5 的独立实网端口仍待验证。
