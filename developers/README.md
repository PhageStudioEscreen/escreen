# EScreen 开发者认证

[公开名录](registry.json)按签名公钥区分开发者，不是软件源信任列表。Setting 显示的是所安装版本打包时审核过的快照。没有在线查名或上传使用记录，离线也能判定。

| 显示 | 依据 |
| --- | --- |
| 官方开发者 | 固件已有官方发布公钥，或维护者明确审核为 `official` 的个人开发公钥。个人签名不因此成为官方发行签名。 |
| 认证开发者 | 维护者核对身份与贡献后登记为 `certified` 的公钥。只认证身份，不担保包的安全性。 |
| 第三方开发者 | 没有匹配的完整公钥或指纹。软件源添加和安装确认中会提示风险，不跳过核对。 |

## 提交申请

1. 在 BoardDuet 的「开发者身份」中选择实际用于发布应用的开发签名。本机签名先关联当前 GitHub 账号；双机签名需连接原 Linux 开发账户。请先备份私钥，勿上传备份、令牌或私钥。
2. 点「生成认证申请」，检查账号、数字 ID 和 SHA-256 指纹。点「前往 GitHub 提交申请」，用同一 GitHub 账号在本仓库创建公开 Issue。保持预填正文不变，贡献说明、PR 等可另发评论。**草稿不等于已提交，提交不等于已认证。**
3. 已提交的申请会公开用户名、GitHub 数字 ID、公钥、指纹和持有证明。申请人不能在正文中指定等级。未申请或未获批不会阻止代码贡献。
4. Ed25519 公钥可以从原私钥重新导出。恢复相同备份无需再次申请。丢失私钥及备份、密钥泄露或更换签名时，请联系维护者撤销旧记录并用新密钥重新申请。需要停用设备上的来源时应直接停用或移除，不能等待名录更新。

## 维护者审核

### 通过 GitHub Actions 审核

1. [申请工作流](../.github/workflows/developer-application.yml)识别 BoardDuet 生成的 Issue 正文，自动追加 **开发者认证申请** 标签。通过账号、签名和名录冲突检查后，为每个申请创建一个带同名标签的草稿 PR。草稿只有 `developers/pending/<Issue 编号>.json`，没有级别，不能被 Setting 识别为认证。标签只用于筛选。
2. 核对原 Issue、编辑记录、独立取得的完整指纹、贡献和团队身份。仓库 **Maintain 或 Admin** 权限的维护者在 **申请 PR 的对话区** 单独发一条新评论，直接复制 PR 正文中已填好指纹的对应命令。**Admin 可以审批自己的申请，Maintain 只能审批他人**，以 GitHub 实时仓库角色和数字 ID 为准。即使已手动点过 Ready for review，仍可在原 PR 继续选级。以下为格式示例，不要原样提交占位符：

   | 选择 | PR 评论 |
   | --- | --- |
   | 认证开发者 | `/developer certified <完整的 64 位小写 SHA-256 指纹>` |
   | 官方开发者 | `/developer official <完整的 64 位小写 SHA-256 指纹>` |
   | 拒绝 | 关闭申请 PR 和原 Issue，不写入名录。 |

3. 工作流重新读取开放的原 Issue，检查当前维护权限、签名、指纹和草稿差异。通过后在同一分支用名录变更替换待审文件，若仍是草稿则转为可审查状态，**不自动批准或合并**。维护者核对最终差异只有 [registry.json](registry.json) 的预期增量，检查 CI 后人工合并；合并会关闭关联 Issue。若 GitHub 提示批准运行工作流，先确认代码和文件范围。
4. 申请格式错误且尚无草稿时，申请人可以修正正文。已有草稿的公钥或账号变了，请关闭旧申请并重新提交，不要直接编辑机器人分支。网络或仓库权限问题排除后可重跑失败任务；已创建分支将核对后复用，已关闭的 PR 不自动重开。如工作流已识别该申请 PR 但选级失败，机器人会在 PR 下说明原因。写入后如 GitHub 仍显示原提交，工作流会短暂重查，不重复写入；若出现其他提交则停止。已写入名录但后续步骤失败时，只能用同样的决定继续。Ready 状态不代表认证完成，合并前务必查看文件差异。

### 手动审核与故障恢复

在干净的可信主线工作区执行，不要从申请人提供的脚本、仓库或附件中运行代码。以下参数均为示意，使用真实 Issue 编号和从独立渠道核对的完整指纹：

```sh
python3 tools/developer_registry.py review "$ISSUE"
python3 tools/developer_registry.py approve "$ISSUE" --tier certified --fingerprint "$FINGERPRINT"
python3 tools/developer_registry.py check
python3 -B -m unittest tools.tests.test_developer_registry tools.tests.test_developer_application
git diff -- developers/registry.json
```

- `review` 从本仓库的公开 GitHub API 读取 Issue，拒绝 PR、非个人账号、额外字段、签名异常和作者不符的申请。确认 Issue 由本人提交，检查编辑历史和账号改名情况，必要时要求本人重新提交。核对其贡献、维护记录和指纹；不能只看昵称、源码作者或仓库名。
- `approve` 会再次联网检查并比对完整指纹，仅追加到本地名录，不提交、不推送、不关闭 Issue。一般认证使用 `certified`，只有经项目方确认的官方团队成员才使用 `official`。按完整公钥分别批准，同一账号的新密钥不继承原级别。已登记公钥和申请编号不能重复使用。
- 名录改动需维护者审核 PR。**离线自签名验证并不能证明 GitHub 账号归属**，审查新增条目必须重新执行 `review`，对照作者、指纹和申请原文；不能只看 CI。改级只改该条目的 `tier`，撤销则移除该条目；不要修改已签名字段。账号改名须用一致的数字 ID 和新用户名重新提交证明并替换原记录。
- 合入后重新构建、审核和分发 Setting。未更新的设备会继续显示原快照；改级或撤销不更改已安装的来源或公钥。既有[官方签名](../tools/pgs_pkg/official.pub)、开发签名授权、安装风险确认与 PGS 锁内复核均保持独立。

## 数据契约

`escreen.developer-application.v1` 只包含 `format`、`login`、`github_id`（十进制字符串）、`public_key`（Ed25519 SubjectPublicKeyInfo 的 DER 标准 Base64）、`fingerprint`（同一 DER 的完整小写 SHA-256）和 `signature`（Base64）。签名对象是不含 signature 的按键排序、无额外空白的 UTF-8 JSON。此格式不用于安装授权。已批准记录外层保存 issue 编号及维护者决定的 tier，不接受由申请人自报的角色。

已安装应用详情读取 PGS 写入版本槽的签名公钥指纹，不通过来源别名反查。来源后来换钥、改名或删除时，原版本的签名身份仍按原指纹查询。旧回执缺少指纹时只显示无法核对。应用包摘要不是开发者指纹。

[名录工具](../tools/developer_registry.py)复用 PGS 的 OpenSSL 验签；Setting 的构建不访问 GitHub。构建时验证名录并生成只读表。查看软件源时按配置的规范 Ed25519 PEM 精确匹配；添加来源及安装时按 PGS 验签后的完整指纹匹配，不把当前源的密钥反推为历史已安装包的身份。
