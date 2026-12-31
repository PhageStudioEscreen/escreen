"""Offline Actions scenarios. Real Ed25519 proofs and Git objects, no GitHub writes."""
import base64
from copy import deepcopy
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import call, patch

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
from ci import developer_application as action
from tools.tests import test_developer_registry as fixtures


class Applications(unittest.TestCase):
    def git(self, *args, data=None):
        env = dict(PATH=os.defpath, HOME=str(self.root), GIT_CONFIG_NOSYSTEM="1")
        return subprocess.check_output(["git", "-c", "user.name=Fixture", "-c", "user.email=qa@example.invalid",
                                        *args], cwd=self.root, env=env, input=data).decode().strip()

    def setUp(self):
        fixture = fixtures.RegistryTests()
        fixture.setUp()
        self.addCleanup(fixture.doCleanups)
        self.root = fixture.home
        self.git("init", "-q", "-b", "master")
        self.directory = dict(fixture.directory, developers=[])
        path = self.root/action.DIRECTORY
        path.parent.mkdir()
        path.write_text(action.encode(self.directory))
        self.git("add", action.DIRECTORY)
        self.git("commit", "-qm", "base")
        self.repo = dict(full_name=action.OFFICIAL_REPO, default_branch="master")
        self.issue = dict(fixture.issue, state="open")
        self.opened = dict(action="opened", repository=self.repo, issue=deepcopy(self.issue), sender=self.issue["user"])
        self.reviewer = dict(type="User",id=99,login="Maintainer")
        self.role = "maintain"
        self.application = fixture.data
        self.branch = action.BRANCH+"42"
        self.ref = "refs/heads/"+self.branch
        self.head = self.pr = None
        self.labels = {42:{"keep"}, 43:set()}
        self.fail_once = None
        self.calls = []
        self.replies = []
        api = patch.object(action, "api", side_effect=self.github)
        api.start()
        self.addCleanup(api.stop)

    def github(self, path, method="GET", **body):
        self.calls.append((path,method))
        if self.fail_once==(path,method):
            self.fail_once=None
            raise RuntimeError("simulated temporary denial")
        if path=="issues/43/comments" and method=="POST":
            self.replies.append(body["body"])
            return {}
        if path=="issues/42" and method=="GET":
            return deepcopy(self.issue)
        if method=="POST" and path in ("issues/42/labels","issues/43/labels"):
            labels=self.labels[int(path.split("/")[1])]
            labels.update(body["labels"])
            return [dict(name=name) for name in labels]
        if path.startswith("pulls?state=all&head="):
            return [deepcopy(self.pr)] if self.pr else []
        if path=="pulls/43":
            if method=="PATCH":
                self.assertEqual(set(body),{"title","body"})
                self.pr.update(body)
            return deepcopy(self.pr)
        if path=="pulls" and method=="POST":
            self.assertFalse(self.pr)
            self.assertTrue(body["draft"])
            self.assertEqual((body["head"],body["base"]),(self.branch,"master"))
            self.pr=dict(state="open", number=43, node_id="PR", draft=True, user=dict(login=action.BOT),
                         head=dict(ref=self.branch,sha=self.head,repo=self.repo),base=dict(ref="master",repo=self.repo),
                         title=body["title"],body=body["body"])
            return deepcopy(self.pr)
        if path=="collaborators/"+self.reviewer["login"]+"/permission":
            return dict(role_name=self.role,user=self.reviewer)
        if path=="git/matching-refs/heads/"+self.branch:
            return [dict(ref=self.ref, object=dict(sha=self.head))] if self.head else []
        if path=="git/trees":
            self.git("read-tree",body["base_tree"])
            change,=body["tree"]
            self.assertEqual(change["mode"],"100644")
            oid=self.git("hash-object","-w","--stdin",data=change["content"].encode())
            self.git("update-index","--add","--cacheinfo","100644",oid,change["path"])
            return dict(sha=self.git("write-tree"))
        if path=="git/commits":
            parents=[arg for p in body["parents"] for arg in ("-p",p)]
            return dict(sha=self.git("commit-tree",body["tree"],*parents,"-m",body["message"]))
        if path=="git/refs":
            self.assertEqual(body["ref"],self.ref)
            self.assertFalse(self.head)
            self.head=body["sha"]
            return {}
        if path=="git/refs/heads/"+self.branch:
            self.assertIs(body["force"],False)
            self.git("merge-base","--is-ancestor",self.head,body["sha"])
            self.head=self.pr["head"]["sha"]=body["sha"]
            return {}
        if path.startswith("compare/"):
            base,head=path.split("/")[1].split("...")
            files=[]
            for line in self.git("diff","--name-status",base+"..."+head).splitlines():
                status,name=line.split("\t")
                files.append(dict(filename=name,status={"A":"added","M":"modified"}[status],
                                  sha=self.git("rev-parse",head+":"+name)))
            return dict(files=files,ahead_by=int(self.git("rev-list","--count",base+".."+head)))
        if path.startswith("git/blobs/"):
            content=self.git("cat-file","blob",path.split("/")[2])+"\n"
            return dict(encoding="base64",content=base64.b64encode(content.encode()).decode())
        if path=="graphql":
            self.assertIn("markPullRequestReadyForReview",body["query"])
            self.assertNotIn("mergePullRequest",body["query"])
            self.assertEqual(body["variables"],dict(id="PR"))
            self.pr["draft"]=False
            return dict(data=dict(markPullRequestReadyForReview=dict(pullRequest=dict(isDraft=False))))
        self.fail((path,method))

    def event(self, name="issues", event=None):
        action.handle(name,event or self.opened,self.directory,self.git("rev-parse","HEAD"),
                      self.git("rev-parse","HEAD^{tree}"))

    def choose(self,tier="certified",digest=None):
        command=f'/developer {tier} {digest or self.application["fingerprint"]}'
        self.event("issue_comment",dict(action="created",repository=self.repo,issue=dict(number=43,pull_request={}),
                                        sender=self.reviewer,comment=dict(body=command,user=self.reviewer)))

    def test_draft_then_certified_retains_concurrent_base_change(self):
        self.event()
        self.event()
        self.assertEqual(self.calls.count(("pulls","POST")),1)
        self.assertEqual(self.labels,{42:{"keep",action.LABEL},43:{action.LABEL}})
        self.assertTrue(self.pr["draft"])
        self.assertIn("/developer official "+self.application["fingerprint"],self.pr["body"])
        self.assertEqual(json.loads(self.git("show",self.head+":"+action.DIRECTORY)),self.directory)
        self.assertEqual(json.loads(self.git("show",self.head+":"+action.pending(42))),self.application)
        self.git("read-tree","HEAD")
        (self.root/"other").write_text("unrelated")
        self.git("add","other")
        self.git("commit","-qm","other work")
        self.choose()
        self.assertFalse(self.pr["draft"])
        self.assertEqual(self.git("diff","--name-only","master..."+self.head),action.DIRECTORY)
        self.assertEqual(self.git("show",self.head+":other"),"unrelated")
        self.assertEqual(json.loads(self.git("show",self.head+":"+action.DIRECTORY))["developers"],
                         [dict(issue=42,tier="certified",application=self.application)])
        self.choose()
        with self.assertRaisesRegex(action.ReviewError,"重复选级"):
            self.choose("official")
        self.assertEqual(self.calls.count(("graphql","POST")),1)
        self.assertEqual(self.calls.count(("pulls/43","PATCH")),1)
        self.assertEqual(json.loads(self.git("show","master:"+action.DIRECTORY)),self.directory)

    def test_admin_can_classify_own_ready_pr_without_another_transition(self):
        self.event()
        self.pr["draft"]=False
        self.role="admin"
        self.reviewer=self.issue["user"]
        self.choose("official")
        self.assertIn("官方开发者",self.pr["title"])
        self.assertEqual(self.pr["state"],"open")
        self.assertFalse(self.pr["draft"] or self.replies)
        self.assertNotIn(("graphql","POST"),self.calls)
        self.assertEqual(self.git("diff","--name-only","master..."+self.head),action.DIRECTORY)
        entry,=json.loads(self.git("show",self.head+":"+action.DIRECTORY))["developers"]
        self.assertEqual(entry,dict(issue=42,tier="official",application=self.application))
        self.assertEqual(json.loads(self.git("show","master:"+action.DIRECTORY)),self.directory)

    def test_admin_self_review_in_draft_still_checks_fingerprint(self):
        self.event()
        self.reviewer=self.issue["user"]
        self.role="admin"
        with self.assertRaisesRegex(action.ReviewError,"指纹"):
            self.choose(digest="0"*64)
        self.assertTrue(self.pr["draft"])
        self.assertNotIn(("git/refs/heads/"+self.branch,"PATCH"),self.calls)
        self.choose()
        self.assertFalse(self.pr["draft"])
        self.assertEqual(self.calls.count(("graphql","POST")),1)

    def test_ready_maintainer_must_be_independent(self):
        self.event()
        self.pr["draft"]=False
        other=self.reviewer
        self.reviewer=self.issue["user"]
        with self.assertRaisesRegex(action.ReviewError,"Maintain"):
            self.choose()
        self.reviewer=other
        self.choose()
        self.assertIn("认证开发者",self.pr["title"])
        self.assertNotIn(("graphql","POST"),self.calls)

    def test_bad_command_and_failed_api_never_quote_untrusted_data(self):
        self.event()
        self.pr["draft"]=False
        original=self.head
        with self.assertRaisesRegex(action.ReviewError,"命令格式"):
            self.choose(digest="untrusted input")
        self.assertIn("命令格式",self.replies[-1])
        self.assertNotIn("untrusted input",self.replies[-1])
        self.fail_once=("compare/"+self.git("rev-parse","HEAD")+"..."+self.head,"GET")
        with self.assertRaises(RuntimeError):
            self.choose()
        self.assertNotIn("simulated temporary denial",self.replies[-1])
        self.role="read"
        with self.assertRaisesRegex(action.ReviewError,"只有仓库"):
            self.choose()
        self.assertIn("只有仓库",self.replies[-1])
        self.pr["head"]["ref"]="unrelated"
        self.choose()
        self.assertEqual(len(self.replies),3)
        self.assertEqual(self.head,original)

    def test_lagging_pr_head_retries_only_the_read(self):
        self.event()
        old=deepcopy(self.pr)
        self.pr["draft"]=False
        def lag(path, method="GET", **body):
            result=self.github(path,method,**body)
            if path=="pulls/43" and method=="GET" and self.calls.count((path,method)) in (2,3):
                return old
            return result
        with patch.object(action,"api",side_effect=lag), patch.object(action,"time") as clock:
            self.choose()
        self.assertEqual(clock.sleep.call_args_list,[call(0.5),call(1)])
        self.assertFalse(self.replies)
        self.assertEqual(self.calls.count(("git/refs/heads/"+self.branch,"PATCH")),1)
        self.assertEqual(self.calls.count(("pulls/43","PATCH")),1)
        self.assertNotIn(("graphql","POST"),self.calls)

    def test_expired_sync_and_unrelated_head_do_not_finish_review(self):
        self.event()
        old=deepcopy(self.pr)
        with patch.object(action,"api",return_value=old) as api, patch.object(action,"time"):
            with self.assertRaisesRegex(action.ReviewError,"尚未同步"):
                action.refreshed_pull(old,"1"*40)
            self.assertEqual(api.call_count,5)
            self.assertTrue(all(c.args==("pulls/43",) for c in api.call_args_list))
            api.reset_mock()
            api.return_value=deepcopy(old)
            api.return_value["head"]["sha"]="2"*40
            with self.assertRaisesRegex(action.ReviewError,"其他提交"):
                action.refreshed_pull(old,"1"*40)
            api.assert_called_once_with("pulls/43")

    def test_denied_pr_and_interrupted_ready_are_recoverable(self):
        self.fail_once=("pulls","POST")
        with self.assertRaises(RuntimeError):
            self.event()
        self.event()
        self.assertEqual(self.calls.count(("git/refs","POST")),1)
        self.role="admin"
        self.fail_once=("graphql","POST")
        with self.assertRaises(RuntimeError):
            self.choose("official")
        self.assertTrue(self.pr["draft"])
        with self.assertRaises(ValueError):
            self.choose("certified")
        self.choose("official")
        self.assertIn("官方开发者",self.pr["title"])
        self.assertFalse(self.pr["draft"])
        self.assertEqual(self.calls.count(("git/commits","POST")),2)

    def test_invalid_request_or_unrelated_event(self):
        self.event(event=dict(self.opened,issue=dict(self.issue,body="ordinary issue")))
        self.assertFalse(self.calls)
        self.issue["body"]=self.issue["body"].replace("Fixture","Other")
        with self.assertRaises(ValueError):
            self.event()
        self.assertIsNone(self.head)
        self.assertNotIn(("pulls","POST"),self.calls)

    def test_reviewer_role_stale_issue_and_fork(self):
        self.event()
        draft=self.head
        self.role="write"
        with self.assertRaises(ValueError):
            self.choose("official")
        self.role="admin"
        with self.assertRaises(ValueError):
            self.choose(digest="0"*64)
        self.assertIn("指纹",self.replies[-1])
        self.role="maintain"
        self.reviewer["id"]=self.issue["user"]["id"]
        with self.assertRaisesRegex(action.ReviewError,"Maintain"):
            self.choose()
        self.assertIn("不能审批自己",self.replies[-1])
        self.reviewer["id"]=99
        self.issue["state"]="closed"
        with self.assertRaises(ValueError):
            self.choose()
        self.issue["state"]="open"
        self.pr["head"]["repo"]=dict(full_name="other/escreen")
        with self.assertRaises(ValueError):
            self.choose()
        self.assertEqual(self.head,draft)
        self.assertTrue(self.pr["draft"])

    def test_unexpected_branch_content_rejected(self):
        self.event()
        self.git("read-tree",self.head)
        blob=self.git("hash-object","-w","--stdin",data=b"unexpected")
        self.git("update-index","--add","--cacheinfo","100644",blob,"other")
        self.head=self.pr["head"]["sha"]=self.git("commit-tree",self.git("write-tree"),"-p","HEAD","-m","changed")
        with self.assertRaises(ValueError):
            self.choose()
        self.assertNotIn(("git/refs/heads/"+self.branch,"PATCH"),self.calls)

    def test_closed_pr_stays_closed(self):
        self.event()
        self.pr["state"]="closed"
        self.event()
        self.assertEqual(self.calls.count(("pulls","POST")),1)

    def test_edited_issue_cannot_substitute_a_new_valid_key(self):
        self.event()
        other=fixtures.RegistryTests()
        other.setUp()
        self.addCleanup(other.doCleanups)
        self.issue["body"]=other.issue["body"]
        with self.assertRaises(ValueError):
            self.choose()
        with self.assertRaises(ValueError):
            self.choose(digest=other.data["fingerprint"])
        self.assertTrue(self.pr["draft"])
        self.assertNotIn(("git/refs/heads/"+self.branch,"PATCH"),self.calls)

    def test_pending_file_fails_merge_check_and_never_renders(self):
        path=self.root/action.DIRECTORY
        pending=self.root/action.pending(42)
        pending.parent.mkdir()
        pending.write_text(action.encode(self.application))
        with patch.object(action.registry,"REGISTRY",path), patch.object(sys,"argv",["tool","check"]):
            with self.assertRaisesRegex(ValueError,"unclassified"):
                action.registry.main()
            rows=action.registry.entries(self.directory,pending=dict(issue=42,application=self.application))
            self.assertNotIn(self.application["fingerprint"],action.registry.render(rows))
            with self.assertRaises(ValueError):
                action.registry.entries(self.directory,pending=dict(issue=42,application=self.application,tier="official"))


if __name__=="__main__":
    unittest.main()
