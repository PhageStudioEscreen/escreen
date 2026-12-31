"""Issue -> unclassified draft -> maintainer-selected registry diff. Never merge."""
import base64
import json
import os
from pathlib import Path
import re
import subprocess
import sys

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
            '维护者在本 PR 单独评论以下一条命令（不要修改申请文件）：\n\n'
            f'认证开发者：\n\n~~~text\n/developer certified {fingerprint}\n~~~\n\n'
            f'官方开发者：\n\n~~~text\n/developer official {fingerprint}\n~~~\n\n'
            '拒绝请关闭草稿及原 Issue。选择级别后仍须人工复核、合并，不会自动授予设备信任。')


def snapshot(base, head, path, content, count, diff=None):
    """Reject branch substitution, unrelated files and edits. Never run PR code."""
    diff = diff or api(f"compare/{base}...{head}")
    files = diff["files"]
    need(diff["ahead_by"] == count and len(files)==1 and files[0]["filename"]==path
         and files[0]["status"] == ("added" if count==1 else "modified"),
         "unexpected application branch changes")
    blob = api("git/blobs/"+files[0]["sha"])
    need(blob["encoding"]=="base64" and base64.b64decode(blob["content"])==content.encode(),
         "application differs from the reviewed snapshot; submit a new issue")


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
    need(issue["state"]=="open", "application is closed")
    return registry.review(issue,number)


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


def decide(event, command, directory, base, tree):
    number = event["issue"]["number"]
    sender = event["sender"]
    pr = api(f"pulls/{number}")
    match = re.fullmatch(BRANCH+r"([1-9][0-9]*)", pr["head"]["ref"])
    if not match or not pr["draft"]:
        return
    check_pull(pr,match[0])
    login = sender["login"]
    need(sender["type"]=="User" and re.fullmatch("[A-Za-z0-9][A-Za-z0-9-]{0,38}",login)
         and event["comment"]["user"]["id"]==sender["id"],"invalid reviewer")
    access = api(f"collaborators/{login}/permission")
    need(access["user"]["id"]==sender["id"] and access["role_name"] in ("maintain","admin"),
         "repository maintain or admin role required")
    issue = int(match[1])
    tier, fingerprint = command.groups()
    data = application(issue)
    need(data["github_id"]!=str(sender["id"]) and data["fingerprint"]==fingerprint,
         "self-approval or wrong fingerprint")
    result = registry.approved(directory,issue,data,tier)
    head = pr["head"]["sha"]
    # A retry after updating the ref may only finish the SAME decision.
    diff = api(f"compare/{base}...{head}")
    if diff["ahead_by"]==1:
        snapshot(base,head,pending(issue),encode(data),1,diff)
        sha = commit(base,tree,DIRECTORY,encode(result),
                     f'feat(developers): 登记{TITLES[tier]} @{data["login"]} (#{issue})',head)
        api("git/refs/heads/"+match[0],"PATCH",sha=sha,force=False)
    else:
        sha = head
    snapshot(base,sha,DIRECTORY,encode(result),2)
    current = api(f"pulls/{number}")
    check_pull(current,match[0])
    need(current["draft"] and current["head"]["sha"]==sha and application(issue)==data,
         "PR or issue changed during review")
    label(number)
    api(f"pulls/{number}","PATCH",title=f'{TITLES[tier]} · @{data["login"]} (#{issue})',
        body=description(issue,data,tier))
    reply = api("graphql","POST",query="""mutation($id:ID!) {
      markPullRequestReadyForReview(input:{pullRequestId:$id}) { pullRequest { isDraft } }
    }""",variables={"id":pr["node_id"]})
    need(reply["data"]["markPullRequestReadyForReview"]["pullRequest"]["isDraft"] is False,
         "failed to mark PR ready")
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
        command = COMMAND.fullmatch(event["comment"]["body"].strip())
        if command:
            decide(event,command,directory,base,tree)


if __name__=="__main__":
    try:
        head, tree = subprocess.check_output(["git","rev-parse","HEAD","HEAD^{tree}"],text=True).split()
        event = json.loads(Path(os.environ["GITHUB_EVENT_PATH"]).read_bytes())
        handle(os.environ["GITHUB_EVENT_NAME"],event,formats.load(registry.REGISTRY),head,tree)
    except GitHubError as exc:
        print(f"::error::{exc}")
        raise SystemExit(1) from None
    except (OSError,ValueError,KeyError,TypeError,AttributeError,RuntimeError,subprocess.SubprocessError):
        # Do not echo raw Issue data, subprocess output or credentials.
        print("::error::Developer application failed. Check author, signature, reviewer, PR state and Actions permissions.")
        raise SystemExit(1) from None
