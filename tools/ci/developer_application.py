"""Issue -> unclassified draft -> maintainer-selected registry diff. Never merge."""
import base64
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import developer_registry as registry
from pgs_pkg import formats
from pgs_pkg.sources import OFFICIAL_REPO

BASE = "master"
BOT = "github-actions[bot]"
LABEL = "开发者认证申请"
BRANCH = "automation/developer-"
DIRECTORY = "developers/registry.json"
TITLES = {"official": "官方开发者", "certified": "认证开发者"}
COMMAND = re.compile(r"/developer (official|certified) ([0-9a-f]{64})")
need = formats.require


class GitHubError(RuntimeError):
    """Only the fixed endpoint family, HTTP method and status may reach logs."""


class ReviewError(ValueError):
    """Only fixed, actionable messages from this module may be posted to a PR."""


def require_review(ok, message):
    if not ok:
        raise ReviewError(message)


def api(path, method="GET", **body):
    # All arguments are fixed endpoints, validated identifiers or JSON on stdin.
    route = "graphql" if path == "graphql" else f"repos/{OFFICIAL_REPO}/{path}"
    args = ["gh", "api", "--hostname", "github.com", "--method", method, route]
    if body:
        args.extend(["--input", "-"])
    reply = subprocess.run(args, input=json.dumps(body).encode() if body else b"",
                           capture_output=True, timeout=40)
    if reply.returncode:
        match = re.search(rb"HTTP (\d{3})", reply.stderr)
        status = match[1].decode() if match else "unknown"
        message = f"GitHub {method} {path.split('/')[0]} failed ({status})"
        if path=="pulls" and method=="POST":
            message += ". Check organization and repository Actions PR permissions, then rerun this job."
        raise GitHubError(message)
    return json.loads(reply.stdout)


def encode(data):
    return json.dumps(data, indent=2, ensure_ascii=False)+"\n"


def label(number):
    # POST adds our label without replacing other triage decisions.
    labels = api(f"issues/{number}/labels", "POST", labels=[LABEL])
    need(any(item["name"] == LABEL for item in labels), "missing application label")


def pending(number):
    return f"developers/pending/{number}.json"


def description(number, data, tier=None):
    identity = f'@{data["login"]} · GitHub ID {data["github_id"]}'
    fingerprint = data["fingerprint"]
    if tier:
        return (f'Closes #{number}\n\n{identity}\n\n级别：**{TITLES[tier]}**\n\n'
                f'公钥 SHA-256：`{fingerprint}`\n\n请复核申请原文、贡献和名录差异，等待人工合并。')
    return (f'申请 #{number} · {identity}\n\n已核对账号和公钥持有证明，**尚未认证**。'
            '请核对申请原文、编辑记录、完整指纹和贡献。\n\n'
            '仓库 Admin 可审核自己的申请，Maintain 只能审核他人。草稿和待审核状态均可操作。请在本 PR 单独评论以下一条命令（不要修改申请文件）：\n\n'
            f'认证开发者：\n\n~~~text\n/developer certified {fingerprint}\n~~~\n\n'
            f'官方开发者：\n\n~~~text\n/developer official {fingerprint}\n~~~\n\n'
            '拒绝请关闭草稿及原 Issue。选择级别后仍须人工复核、合并，不会自动授予设备信任。')


def snapshot(base, head, path, content, count, diff=None):
    """Reject branch substitution, unrelated files and edits. Never run PR code."""
    diff = diff or api(f"compare/{base}...{head}")
    files = diff["files"]
    require_review(diff["ahead_by"] == count and len(files)==1 and files[0]["filename"]==path
                   and files[0]["status"] == ("added" if count==1 else "modified"),
                   "申请分支包含非预期变更。请核对 PR 文件和提交，不要手动修改机器人分支。")
    blob = api("git/blobs/"+files[0]["sha"])
    require_review(blob["encoding"]=="base64" and base64.b64decode(blob["content"])==content.encode(),
                   "申请内容已变化，请关闭旧申请并重新提交。" if count==1 else
                   "名录与待提交的审批结果不同。请核对现有级别和主线变更，不要重复选级。")


def commit(base, tree, path, content, message, parent=None):
    # Construct from master, not the draft tree: no pending file, extra files,
    # executable bits or symlinks can be carried over from a PR.
    new = api("git/trees", "POST", base_tree=tree,
              tree=[dict(path=path,mode="100644",type="blob",content=content)])
    parents = [parent,base] if parent else [base]
    return api("git/commits", "POST", message=message, tree=new["sha"],parents=parents)["sha"]


def check_pull(pr, branch):
    need(pr["state"]=="open" and pr["base"]["ref"]==BASE and pr["head"]["ref"]==branch
         and pr["base"]["repo"]["full_name"]==pr["head"]["repo"]["full_name"]==OFFICIAL_REPO
         and pr["user"]["login"]==BOT, "not an open automation PR")


def application(number):
    issue = api(f"issues/{number}")
    require_review(issue["state"]=="open", "原申请 Issue 已关闭，请先核对申请状态。")
    try:
        return registry.review(issue,number)
    except (ValueError, KeyError, TypeError, AttributeError) as exc:
        raise ReviewError("原申请的账号或签名证明核验失败，请核对 Issue 作者和 BoardDuet 生成的原文。") from exc


def open_draft(issue, directory, base, tree):
    number = issue["number"]
    label(number)
    data = application(number)
    need(data==registry.review(issue,number), "issue changed during processing")
    registry.entries(directory, pending=dict(issue=number, application=data))
    branch = BRANCH+str(number)
    owner = OFFICIAL_REPO.split("/")[0]
    existing = api(f"pulls?state=all&head={owner}:{branch}")
    if existing:
        pr = existing[0]
        if pr["state"]=="closed":
            return
        check_pull(pr,branch)
        label(pr["number"])
        if pr["draft"]:
            snapshot(base,pr["head"]["sha"],pending(number),encode(data),1)
        return
    ref = "refs/heads/"+branch
    found = next((r for r in api("git/matching-refs/heads/"+branch) if r["ref"]==ref), None)
    if found:
        # e.g. the branch succeeded but GitHub denied PR creation.
        snapshot(base,found["object"]["sha"],pending(number),encode(data),1)
    else:
        sha = commit(base,tree,pending(number),encode(data),f"chore(developers): 待审核申请 #{number}")
        api("git/refs","POST",ref=ref,sha=sha)
    pr = api("pulls","POST",head=branch,base=BASE,draft=True,
             title=f'开发者认证申请 #{number} · @{data["login"]}',body=description(number,data))
    label(pr["number"])
    print(f'Created draft PR #{pr["number"]} for issue #{number}')


def decide(event, directory, base, tree):
    number = event["issue"]["number"]
    pr = api(f"pulls/{number}")
    match = re.fullmatch(BRANCH+r"([1-9][0-9]*)", pr["head"]["ref"])
    if not match or pr["state"]!="open":
        return
    # Verify the destination before replying, including for malformed commands.
    check_pull(pr,match[0])
    try:
        apply_decision(event,pr,int(match[1]),directory,base,tree)
    except (OSError, ValueError, KeyError, TypeError, AttributeError, RuntimeError, subprocess.SubprocessError) as exc:
        if isinstance(exc, ReviewError):
            reason = str(exc)
        elif isinstance(exc, GitHubError):
            reason = "GitHub 接口请求失败。请检查 Actions 权限和运行记录，核对分支后重试原命令。"
        else:
            reason = "未能核对审批结果，请检查 Actions 运行记录和 PR 差异，再决定是否重试。"
        api(f"issues/{number}/comments", "POST", body="**开发者审批未完成**："+reason)
        raise


def refreshed_pull(pr, expected):
    # The pull endpoint can lag behind a successful ref update. Retry GET
    # only while the exact pre-write head is visible, never retry a write.
    for delay in (0, 0.5, 1, 2, 4):
        if delay:
            time.sleep(delay)
        current = api(f"pulls/{pr['number']}")
        check_pull(current, pr["head"]["ref"])
        if current["head"]["sha"] == expected:
            return current
        require_review(current["head"]["sha"] == pr["head"]["sha"],
                       "审批期间分支出现其他提交，请核对 PR 差异后再操作。")
    raise ReviewError("名录已写入申请分支，但 GitHub 尚未同步 PR。请稍后核对差异并重跑原审批任务。")


def apply_decision(event, pr, issue, directory, base, tree):
    number = pr["number"]
    sender = event["sender"]
    login = sender["login"]
    command = COMMAND.fullmatch(event["comment"]["body"].strip())
    require_review(command, "命令格式不正确。请复制 PR 正文中的一条完整命令，包含 64 位小写公钥指纹。")
    require_review(sender["type"]=="User" and re.fullmatch("[A-Za-z0-9][A-Za-z0-9-]{0,38}",login)
                   and event["comment"]["user"]["id"]==sender["id"], "无法确认审批账号，请使用本人账号评论。")
    access = api(f"collaborators/{login}/permission")
    role = access.get("role_name")
    require_review(role in ("maintain","admin") and access["user"]["id"]==sender["id"],
                   "只有仓库 Admin 或 Maintain 可以审批，请联系维护者。")
    tier, fingerprint = command.groups()
    data = application(issue)
    require_review(role=="admin" or data["github_id"]!=str(sender["id"]),
                   "Maintain 不能审批自己的申请，请由其他维护者或仓库 Admin 审批。")
    require_review(data["fingerprint"]==fingerprint,
                   "公钥指纹与原申请不符，请核对 Issue 和 PR 中的完整指纹后重新评论。")
    try:
        result = registry.approved(directory,issue,data,tier)
    except ValueError as exc:
        raise ReviewError("申请与开发者名录冲突，请检查公钥、申请编号和 GitHub 账号是否已登记。") from exc
    head = pr["head"]["sha"]
    # A retry after updating the ref may only finish the SAME decision.
    diff = api(f"compare/{base}...{head}")
    if diff["ahead_by"]==1:
        snapshot(base,head,pending(issue),encode(data),1,diff)
        sha = commit(base,tree,DIRECTORY,encode(result),
                     f'feat(developers): 登记{TITLES[tier]} @{data["login"]} (#{issue})',head)
        api("git/refs/heads/"+pr["head"]["ref"],"PATCH",sha=sha,force=False)
    else:
        sha = head
    snapshot(base,sha,DIRECTORY,encode(result),2)
    current = refreshed_pull(pr,sha)
    require_review(application(issue)==data, "审批过程中原申请已变化，请重新核对后再操作。")
    title = f'{TITLES[tier]} · @{data["login"]} (#{issue})'
    body = description(issue,data,tier)
    if not current["draft"] and current["title"]==title and current["body"]==body:
        return
    label(number)
    api(f"pulls/{number}","PATCH",title=title,body=body)
    if current["draft"]:
        reply = api("graphql","POST",query="""mutation($id:ID!) {
          markPullRequestReadyForReview(input:{pullRequestId:$id}) { pullRequest { isDraft } }
        }""",variables={"id":pr["node_id"]})
        require_review(reply["data"]["markPullRequestReadyForReview"]["pullRequest"]["isDraft"] is False,
                       "名录已写入申请分支，但未能转为待审核状态。请核对差异并重试相同命令。")
    print(f'PR #{number} is ready for human review; not merged')


def handle(name, event, directory, base, tree):
    need(event["repository"]["full_name"]==OFFICIAL_REPO and event["repository"]["default_branch"]==BASE,
         "unexpected repository")
    issue = event["issue"]
    number = issue["number"]
    need(type(number) is int and number>0,"invalid issue number")
    if name=="issues" and event["action"] in ("opened","edited","reopened"):
        if "pull_request" not in issue and (issue.get("body") or "").startswith("EScreen 开发者认证申请"):
            need(event["sender"]["id"]==issue["user"]["id"],"only the applicant may submit an issue")
            open_draft(issue,directory,base,tree)
    elif name=="issue_comment" and event["action"]=="created" and "pull_request" in issue:
        if event["comment"]["body"].strip().split(maxsplit=1)[:1]==["/developer"]:
            decide(event,directory,base,tree)


if __name__=="__main__":
    try:
        head, tree = subprocess.check_output(["git","rev-parse","HEAD","HEAD^{tree}"],text=True).split()
        event = json.loads(Path(os.environ["GITHUB_EVENT_PATH"]).read_bytes())
        handle(os.environ["GITHUB_EVENT_NAME"],event,formats.load(registry.REGISTRY),head,tree)
    except (GitHubError, ReviewError) as exc:
        print(f"::error::{exc}")
        raise SystemExit(1) from None
    except (OSError,ValueError,KeyError,TypeError,AttributeError,RuntimeError,subprocess.SubprocessError):
        # Do not echo raw Issue data, subprocess output or credentials.
        print("::error::Developer application failed. Check author, signature, reviewer, PR state and Actions permissions.")
        raise SystemExit(1) from None
