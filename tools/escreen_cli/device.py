"""Bounded PGS operations over BoardDuet's standalone, restricted client."""
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from pgs_pkg import deployment, formats
from . import CommandError, check, screenshot
from .project import host_env, snapshot


HINTS = {
    "NO_ORIGINAL": "设备上没有此应用的非开发版备份",
    "BAD_ORIGINAL": "正式版备份或所需运行库无法核验，未替换应用",
    "HAS_ORIGINAL": "此应用有正式版备份，请使用恢复正式版",
    "PKG_UNAVAILABLE": "请核对板端 pgs-pkg 是否提供 deploy，不回退到 Shell",
    "UNTRUSTED_SOURCE": "请在设备上独立核对来源和指纹，不自动信任公钥",
    "BAD_PACKAGE": "核对设备上的包签名、目标平台及内容",
    "MISSING_RUNTIME": "请先备齐签名清单指定的精确版本运行库",
    "NO_SPACE": "设备安装空间不足",
    "ALREADY_INSTALLED": "设备已经安装或备份了相同的软件包",
    "UPGRADE_REQUIRED": "请先更新屏幕包管理器，以保护开发版和正式版备份",
    "VERSION_CONFLICT": "同版本内容或来源不一致，请更改版本并重新打包",
    "MENU_REQUIRED": "无法安全交接前台，请核对设备桌面和 pgs-pkg 版本",
    "APP_RUNNING": "该应用进程已经在运行，未发起第二次启动",
    "NO_ROLLBACK": "没有可用的上一版本",
    "DEPLOY_BUSY": "请先处理上一次部署申请",
    "PLAN_CHANGED": "设备或候选内容已改变，请重新预检",
    "SCREEN_REJECTED": "接板人拒绝了本次截图，未取帧",
    "SCREEN_EXPIRED": "本次截图已过期，请重新申请",
    "FRAME_PERMISSION": "设备不允许读取当前显示帧，请核对固件和设备权限",
    "FRAME_BUSY": "画面正在切换，等画面稳定后再申请",
    "FRAME_LAYERS": "检测到多图层，未返回不完整的截图",
    "FRAME_MODE": "显示模式或像素格式暂不支持",
    "FRAME_UNAVAILABLE": "设备未提供可读的 DRM 显示帧，请核对屏幕和固件",
    "PENDING_APPROVAL": "请在接键盘的电脑核对程序申请",
    "REJECTED": "接板人已拒绝这次操作，未执行",
    "APPROVAL_EXPIRED": "确认超时或授权已结束，未执行",
    "GRANT_EXPIRED": "入口已失效，请核对连接后重新申请，不能改用原配对",
    "WRONG_ACCOUNT": "请在接板人批准的独立 Linux 账户下运行",
    "STATION_OFFLINE": "原接板工作台已离线，请核对连接和授权",
    "WRONG_BOARD": "请核对接板端当前保存的板卡别名",
    "ALREADY_USED": "本次内核查询已消耗，不能重复执行",
    "DENIED": "此授权不允许该操作，请核对申请范围",
    "DEVICE_BUSY": "设备忙，请在接板端查看当前任务",
    "NO_JOB": "请核对原授权、会话和请求号",
    "REQUEST_CONFLICT": "请求号已用于不同的任务，请先查询原记录",
    "TRANSFER_BUSY": "同一授权下已有文件申请，请先处理原申请",
    "DESTINATION_EXISTS": "设备已存在同名文件，未覆盖",
    "RESULT_UNKNOWN": "写入结果未确认，只能按原请求号查询，不要重发",
    "TIMEOUT": "等待超时，有文件请求时请查询原请求号",
}
FILE_STATES = {"pending", "approved", "uploading", "writing", "reading", "downloading", "succeeded",
               "failed", "rejected", "invalidated", "expired", "cancelled", "unknown"}


def protocol(condition):
    check(condition, "BAD_REPLY", "设备客户端返回了无法核对的数据，请检查配套版本")


def deployment_result(row, operation, args):
    """Verify the operation, selection and receipt before publishing any device fields."""
    def item(value):
        protocol(isinstance(value, dict) and isinstance(value.get("pick"), str))
        kind, key = deployment.selection(value["pick"])
        app = formats.identifier(value["app"])
        protocol(app != "menu" and (kind == "install" or key == app))
        formats.version(value["version"])
        formats.source_id(value["source"])
        protocol(isinstance(value["name"], str) and value["name"].isprintable() and 0 < len(value["name"]) <= 128)
        result = {k: value[k] for k in ("pick", "app", "name", "source", "version")}
        if kind == "launch" and "uninstall" in value:
            protocol(value["uninstall"] == "uninstall:"+app and type(value["system"]) is bool)
            result.update(uninstall=value["uninstall"], system=value["system"])
        if "original" in value:
            original = value["original"]
            protocol(kind in ("launch", "install") and value["version"].endswith("-dev")
                     and "uninstall" not in value)
            if original is None:
                protocol(kind == "install")
                result["original"] = None
            else:
                formats.version(original["version"])
                protocol(not original["version"].endswith("-dev"))
                result["original"] = dict(version=original["version"], source=formats.source_id(original["source"]))
                if kind == "launch":
                    protocol(value["restore"] == "restore:"+app)
                    result["restore"] = value["restore"]
        if kind == "launch" and value.get("original_error") is True:
            protocol("original" not in value and "uninstall" not in value)
            result["original_error"] = True
        return result

    try:
        if operation == "list":
            protocol(isinstance(row["items"], list) and len(row["items"]) <= 96
                     and type(row["skipped"]) is int and row["skipped"] >= 0)
            result = dict(items=[item(v) for v in row["items"]], skipped=row["skipped"])
            if "installed_complete" in row:
                protocol(type(row["installed_complete"]) is bool)
                result["installed_complete"] = row["installed_complete"]
            return result
        plan = row if operation == "plan" else row["plan"]
        result = item(plan)
        if operation != "receipt":
            protocol(plan["pick"] == args.pick)
        if plan["current"] != "":
            formats.version(plan["current"])
        for field in ("sha256", "token"):
            protocol(re.fullmatch("[a-f0-9]{64}", plan[field]))
        if plan["pick"].startswith("install:"):
            protocol(plan["pick"] == "install:" + plan["sha256"] and re.fullmatch("[a-f0-9]{64}", plan["publisher"]))
        else:
            protocol(plan["publisher"] == "" and plan["current"])
        formats.core_key(dict(soname=plan["core"], version=plan["core"].split(".so.")[-1]))
        protocol(type(plan["install_runtime"]) is bool and type(plan["required"]) is int and plan["required"] >= 0
                 and isinstance(plan["risks"], list) and len(set(plan["risks"])) == len(plan["risks"])
                 and set(plan["risks"]) <= {"unofficial", "downgrade", "replace_previous", "replace_release", "switch_app",
                                            "exit_app", "remove_app", "remove_system"}
                 and ("switch_app" not in plan["risks"] or plan["pick"].startswith("launch:"))
                 and ("exit_app" not in plan["risks"] or plan["pick"].startswith(("install:", "uninstall:", "rollback:", "restore:")))
                 and len(set(plan["risks"]) & {"remove_app", "remove_system"}) == int(plan["pick"].startswith("uninstall:")))
        if plan["pick"].startswith("uninstall:"):
            protocol(plan["current"] == plan["version"] and not plan["install_runtime"] and not plan["required"])
        if plan["pick"].startswith("restore:"):
            protocol(plan["current"].endswith("-dev") and not plan["version"].endswith("-dev")
                     and not plan["install_runtime"] and not plan["required"])
        if (plan["pick"].startswith("install:") and plan["current"].endswith("-dev")
                and not plan["version"].endswith("-dev")):
            saved = plan["backup_current"]
            if saved != "":
                formats.version(saved)
            protocol(plan.get("backup_only") is True and not saved.endswith("-dev") and saved != plan["version"]
                     and bool(saved) == ("replace_release" in plan["risks"])
                     and not {"replace_previous", "exit_app"}.intersection(plan["risks"]))
            result.update(backup_only=True, backup_current=saved)
        else:
            protocol("backup_only" not in plan and "backup_current" not in plan and "replace_release" not in plan["risks"])
        result.update({k: plan[k] for k in ("current", "sha256", "token", "publisher", "core", "install_runtime",
                                            "required", "risks")})
        if operation == "plan":
            return result
        protocol(row["request_id"] == args.request_id and re.fullmatch("[a-f0-9]{32}", row["job_id"])
                 and row["state"] in ("pending", "writing", "rejected", "expired", "invalidated", "succeeded",
                                      "failed", "unknown")
                 and type(row["expires"]) in (int, float) and math.isfinite(row["expires"])
                 and re.fullmatch(r"[\w.-]{0,48}", row["project"]))
        if row["state"] == "succeeded":
            expected = {"launch":"running", "uninstall":"removed", "restore":"restored"}.get(
                plan["pick"].partition(":")[0], "backed_up" if result.get("backup_only") else "installed")
            protocol(row.get("verified") == expected and "code" not in row)
        else:
            protocol("verified" not in row)
        if "code" in row:
            protocol(row["state"] in ("unknown", "failed") and re.fullmatch("[A-Z][A-Z0-9_]{0,63}", row["code"]))
        if "project_id" in row:
            protocol(row["project_id"] == "" or re.fullmatch("[a-f0-9]{24}", row["project_id"]))
        return dict(plan=result, **{k: row[k] for k in ("state", "job_id", "request_id", "expires", "project",
                                                       "project_id", "verified", "code") if k in row})
    except (KeyError, TypeError, AttributeError, ValueError, OverflowError, deployment.Refused) as exc:
        raise CommandError("BAD_REPLY", "无法核对设备返回的应用方案或执行回执") from exc


class Device:
    def __init__(self, args):
        self.args = args
        session = "pgs" if args.session is None else args.session
        check(re.fullmatch(r"local|(?:shared|server|program)-[0-9a-f]{64}", args.station)
              and re.fullmatch(r"[A-Za-z0-9_-]{1,64}", args.board)
              and re.fullmatch(r"[0-9]{1,10}:[0-9a-f]{32}", args.program)
              and re.fullmatch(r"[\w-]{1,64}", session), "BAD_TARGET", "请提供完整站点、板卡别名、入口和固定会话")
        if hasattr(args, "request_id"):
            check(re.fullmatch(r"[A-Za-z0-9_.:-]{1,128}", args.request_id),
                  "BAD_REQUEST_ID", "请提供 1–128 位的唯一请求号")
        if hasattr(args, "timeout"):
            check(1 <= args.timeout <= 300, "BAD_TIMEOUT", "等待时间应为 1–300 秒")
        if args.operation == "screenshot":
            check(args.timeout <= 120, "BAD_TIMEOUT", "截图确认最长等待 120 秒")
            web = re.fullmatch(r"pgsweb-[0-9a-f]{32}", session)
            check(bool(web) == args.inline and (not web or session == "pgsweb-" + args.request_id),
                  "BAD_TARGET", "网页回传仅限对应的工作台请求，程序截图请指定 --out")
        script = os.environ.get("PGS_RKCTL_REMOTE")
        if script is None:
            script = shutil.which("rkctl-remote") or str(Path.home()/".local/bin/rkctl-remote")
        check(script and Path(script).is_absolute() and Path(script).is_file(), "CLIENT_MISSING",
              "请用 PGS_RKCTL_REMOTE 指定可信 rkctl-remote 单文件客户端的绝对路径")
        self.client = [sys.executable, "-I", "-B", script, "--json"]
        self.flags = ["--program", args.program, "--board="+args.board, "--session="+session]
        self.grant = args.program.partition(":")[2]
        self.session = session

    def call(self, *command, probe=False, timeout=65):
        # No SSH, adb, management profile or paired identity. The station is
        # an assertion about a fixed grant, never a routing override.
        flags = [] if probe else self.flags
        try:
            proc = subprocess.run([*self.client, *flags, *command], stdin=subprocess.DEVNULL,
                                  env=dict(host_env(), RKCTL_PROFILE=os.devnull), capture_output=True, timeout=timeout)
        except subprocess.TimeoutExpired as exc:
            raise CommandError("TIMEOUT", HINTS["TIMEOUT"]) from exc
        except OSError as exc:
            raise CommandError("CLIENT_MISSING", "无法运行指定的单文件客户端") from exc
        if probe and proc.returncode:
            raise CommandError("CLIENT_INCOMPATIBLE", "需要支持 capabilities 和 --program 的新版单文件客户端")
        try:
            reply = formats.parse(proc.stdout)
        except (ValueError, RecursionError) as exc:
            raise CommandError("BAD_REPLY", "客户端未返回单个 JSON 对象") from exc
        protocol(reply.get("v") == 1)
        if reply.get("ok") is False:
            code = reply.get("code")
            protocol(proc.returncode and isinstance(code, str) and re.fullmatch(r"[A-Z][A-Z0-9_]{0,63}", code))
            raise CommandError(code, HINTS.get(code, "请核对客户端、工作台状态和授权，不要自动重试"))
        protocol(not proc.returncode and reply.get("ok") is True and isinstance(reply.get("result"), dict))
        if not probe:
            check("station" in reply, "WORKSTATION_INCOMPATIBLE", "请更新并重启编译端 BoardDuet，旧版本无法核对站点")
            check(reply["station"] == self.args.station, "WRONG_STATION", "程序入口和指定接板站点不一致，未改用其他设备")
            check(reply.get("board") == self.args.board, "WRONG_BOARD", HINTS["WRONG_BOARD"])
            check(reply.get("program_id") == self.grant and reply.get("session") == self.session,
                  "WRONG_GRANT", "程序授权或会话与本次请求不一致")
        return reply["result"]

    def identify(self):
        caps = self.call("capabilities", probe=True, timeout=10)
        check(caps.get("program") == 1, "CLIENT_INCOMPATIBLE", "请使用支持受限程序入口的客户端")
        info = self.call("doctor")
        grant, workspace, profile = (info.get(k) for k in ("program", "workspace", "profile"))
        protocol(all(isinstance(item, dict) for item in (grant, workspace, profile)))
        check(grant.get("id") == self.grant, "WRONG_GRANT", "申请编号不同，请核对本次入口")
        check(workspace.get("board") == info.get("board") == self.args.board, "WRONG_BOARD", HINTS["WRONG_BOARD"])
        check(info.get("system") in ("linux", "win32", "darwin"), "WORKSTATION_INCOMPATIBLE", "请更新接板端工作台")
        check(profile.get("model") == "ESCREEN 1.91‘" and profile.get("soc") == "RK3506"
              and profile.get("storage") == "eMMC", "UNSUPPORTED_PROFILE", "当前仅支持 ESCREEN 1.91‘ eMMC 设备档案")
        allowed = info.get("capabilities")
        protocol(isinstance(allowed, list) and all(isinstance(item, str) for item in allowed)
                 and "devices.list" in allowed and grant.get("scope") in ("full", "ask", "read", "version", "propose", "files", "screen", "deploy"))
        self.target = workspace.get("adb")
        check(isinstance(self.target, str) and self.target, "NOT_BOUND", "请在接板电脑上绑定 ADB 设备")
        self.allowed = set(allowed)
        self.used = grant.get("used") is True
        combined = grant["scope"] in ("full", "ask")
        self.files = caps.get("files") == 1 and (combined or grant["scope"] == "files") and "transfer.request" in allowed
        if self.files:
            protocol(grant.get("directory") == "/tmp/boardduet" and type(grant.get("max_bytes")) is int
                     and 0 < grant["max_bytes"] <= 64*1024**2)
            self.limit = grant["max_bytes"]
            self.directory = grant["directory"]
        return dict(station=self.args.station, system=info["system"], board=self.args.board,
                    model=profile["model"], scope=grant["scope"], session=self.session, program_id=self.grant,
                    can_query_version=(combined or grant["scope"] == "version") and not self.used and "adb.version" in allowed,
                    can_request_screen=caps.get("screen") == 1 and (combined or grant["scope"] == "screen")
                    and {"screen.request", "screen.take"} <= self.allowed,
                    can_deploy=caps.get("deploy") == 1 and (combined or grant["scope"] == "deploy")
                    and {"deploy.list", "deploy.plan", "deploy.submit", "deploy.receipt"} <= self.allowed,
                    can_request_files=self.files)

    def online(self):
        scan = self.call("devices", "list")
        check(not scan.get("adb_code"), "ADB_DETECTION_FAILED", "请在接板端检查 ADB 工具和 USB 权限")
        rows = scan.get("adb")
        protocol(isinstance(rows, list) and all(isinstance(r, dict) for r in rows))
        check(rows, "ADB_OFFLINE", "请核对键盘 USB 数据线、VIA 的 USB HUB 开关和设备状态")
        check(len(rows) == 1 and rows[0].get("id") == self.target,
              "TARGET_MISMATCH", "未唯一匹配已绑定的设备，请到接板电脑重新检测")
        check(rows[0].get("state") != "unauthorized", "ADB_UNAUTHORIZED", "请在设备上确认 USB 调试授权")
        check(rows[0].get("state") == "device", "ADB_OFFLINE", "绑定的 ADB 设备尚未就绪")

    def receipt(self, row):
        args = self.args
        protocol(row.get("kind") == "transfer" and row.get("request_id") == args.request_id
                 and row.get("board") == args.board
                 and row.get("target") == self.target and row.get("direction") in ("push", "pull")
                 and isinstance(row.get("job_id"), str) and re.fullmatch("[a-f0-9]{32}", row["job_id"])
                 and isinstance(row.get("state"), str) and row["state"] in FILE_STATES)
        if "size" in row or "sha256" in row or row["state"] == "succeeded" or row["direction"] == "push":
            protocol(type(row.get("size")) is int and 0 < row["size"] <= self.limit
                     and isinstance(row.get("sha256"), str) and re.fullmatch("[a-f0-9]{64}", row["sha256"]))
        if "code" in row:
            protocol(isinstance(row["code"], str) and re.fullmatch("[A-Z][A-Z0-9_]{0,63}", row["code"]))
        return {k: row[k] for k in ("request_id", "job_id", "direction", "state", "size", "sha256", "code") if k in row}

    def transfer(self, direction, name, path, purpose, *extra):
        args = self.args
        remote = self.directory + "/" + name
        pair = [str(path), remote] if direction == "push" else [remote, str(path)]
        if args.submit_only:
            extra = (*extra, "--submit-only")
        try:
            row = self.call("adb", direction, *pair, "--purpose", purpose, "--request-id="+args.request_id,
                            "--timeout", str(args.timeout), *extra, timeout=args.timeout+70)
            result = self.receipt(row)
            protocol(row.get("path") == remote and row["direction"] == direction)
            if not args.submit_only:
                protocol(row["state"] == "succeeded")
            return result
        except CommandError as exc:
            exc.result["request_id"] = args.request_id
            raise

    def build_stage(self, result):
        from types import SimpleNamespace
        from .development import dev_package
        from .workspace import app_info
        args = self.args
        check(result["can_deploy"] and self.files and "adb.push" in self.allowed,
              "DENIED", "编译安装需要同时拥有文件传输和应用部署权限")
        check(re.fullmatch("[0-9a-f]{64}", args.fingerprint), "BAD_ARGUMENTS", "请先核对签名")
        original = app_info(args.app)
        check(original["revision"] == args.manifest, "MANIFEST_CHANGED", "应用信息已变化")
        with tempfile.TemporaryDirectory(prefix="escreen-workspace-") as tmp:
            out = Path(tmp)/"release"
            built, files = dev_package(SimpleNamespace(app=args.app, out=out, legacy_app_key=False,
                                                       fingerprint=args.fingerprint, root=None, revision=None))
            check(app_info(args.app) == original and built["version"] == formats.development_version(original["version"]),
                  "MANIFEST_CHANGED", "编译期间应用信息已变化，未发送应用包")
            packages = [f["file"] for f in files if f["file"].endswith(".pgsapp")]
            check(len(packages) == 1, "PACKAGE_FAILED", "没有找到唯一的应用包")
            args.package, args.public_key = out/packages[0], out/(built["source"]+".pub")
            # The grant, policy or device may have changed during compilation.
            current = self.identify()
            check(current["scope"] == result["scope"], "STALE_REQUEST", "授权模式已变化，未发送")
            self.online()
            transfer, _ = self.stage()
            return dict(result, transfer=transfer), []

    def stage(self):
        args = self.args
        with tempfile.TemporaryDirectory(prefix="escreen-stage-") as tmp:
            copy, app = snapshot(args.package, args.public_key, Path(tmp), self.limit)
            name = app["sha256"]+".pgsapp"
            receipt = self.transfer("push", name, copy, f"暂存 {app['app']} {app['version']}，不安装")
            protocol(receipt.get("sha256") == app["sha256"] and receipt.get("size") == app["bytes"])
            return dict(receipt, package=app, file=name, install_attempted=False), []

    def fetch(self):
        args = self.args
        check(re.fullmatch("[A-Za-z0-9][A-Za-z0-9_.-]{0,127}", args.file),
              "BAD_PATH", "只接受交换目录内的单个文件名")
        check(0 < args.max_bytes <= self.limit, "BAD_SIZE", "请核对取回字节数上限")
        check(args.out.parent.is_dir() and not os.path.lexists(args.out),
              "OUTPUT_EXISTS", "请指定现有目录中的新文件，不能覆盖")
        with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
            copy = Path(tmp).absolute() / "payload"
            receipt = self.transfer("pull", args.file, copy, "取回 EScreen 交换文件", "--max-bytes", str(args.max_bytes))
            if args.submit_only:
                return receipt, []
            protocol(copy.is_file() and not copy.is_symlink() and 0 < copy.stat().st_size <= args.max_bytes
                     and copy.stat().st_size == receipt.get("size") and formats.sha256(copy) == receipt.get("sha256"))
            os.link(copy, args.out)
            return receipt, [dict(file=args.out.name, bytes=receipt["size"], sha256=receipt["sha256"])]

    def deployment(self, result):
        args = self.args
        check(result["can_deploy"], "DENIED", "需要支持部署的程序授权和配套客户端")
        operation = {"deploy-list": "list", "deploy-plan": "plan", "deploy": "submit",
                     "deploy-receipt": "receipt"}[args.operation]
        flags = []
        if operation in ("plan", "submit"):
            check(re.fullmatch(r"install:[a-f0-9]{64}|(?:rollback|launch|uninstall|restore):[A-Za-z_][A-Za-z0-9_]{0,99}", args.pick),
                  "BAD_SELECTION", "请使用 deploy-list 返回的完整选项标识")
            flags.append("--pick="+args.pick)
        if operation in ("submit", "receipt"):
            flags.append("--request-id="+args.request_id)
        if operation != "receipt":
            self.online()
            result["adb"] = "online"
        row = self.call("deploy", operation, *flags)
        return dict(result, deployment=deployment_result(row, operation, args)), []

    def execute(self):
        args = self.args
        result = self.identify()
        if args.operation.startswith("deploy"):
            return self.deployment(result)
        if args.operation == "receipt":
            check(self.files and "job.find" in self.allowed, "DENIED", HINTS["DENIED"])
            return dict(result, transfer=self.receipt(self.call("job", "find", "--request-id="+args.request_id))), []
        self.online()
        result["adb"] = "online"
        if args.operation == "build-stage":
            return self.build_stage(result)
        if args.operation == "status":
            return result, []
        if args.operation == "screenshot":
            return screenshot.capture(self, result)
        if args.operation == "version":
            check(not self.used, "ALREADY_USED", HINTS["ALREADY_USED"])
            check(result["can_query_version"], "DENIED", "当前授权不允许查询版本，不会改用 Shell")
            text = self.call("adb", "version").get("text")
            protocol(isinstance(text, str) and re.fullmatch(r"[A-Za-z0-9_.+-]{1,128}", text.strip()))
            result.update(kernel=text.strip(), can_query_version=result["scope"] in ("full", "ask"))
            return result, []
        needed = "adb.push" if args.operation == "stage" else "adb.pull"
        check(self.files and needed in self.allowed, "DENIED", "请核对客户端和当前文件权限")
        transfer, artifacts = self.stage() if args.operation == "stage" else self.fetch()
        return dict(result, transfer=transfer), artifacts
