"""Versioned CLI contract. Standard output is a single object in JSON mode."""
import argparse
import json
from pathlib import Path
import sys

from pgs_pkg.formats import TARGET
from . import CommandError, VERSION
from .device import Device
from .development import dev_package, developer_key
from .project import doctor, package


class Parser(argparse.ArgumentParser):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, allow_abbrev=False, **kwargs)

    def error(self, message):
        # argparse errors can include credentials, absolute paths and untrusted input.
        raise CommandError("BAD_ARGUMENTS", "请用 tools/escreen --help 核对命令和必需参数")


class Once(argparse.Action):
    def __call__(self, parser, namespace, values, option_string=None):
        if getattr(namespace, self.dest, None) is not None:
            parser.error("选项不能重复")
        setattr(namespace, self.dest, values)


def parse(argv):
    parser = Parser(prog="tools/escreen", description="EScreen 编译端 PGS CLI，设备操作只使用受限 BoardDuet 授权",
                    epilog="加载 env.sh 后可用 pgs 调用上述操作；pgs <应用>、clean、install 等仍走原 Make 构建。")
    parser.add_argument("--json", action="store_true", help="标准输出只返回一个 JSON 对象，亦可放在命令末尾")
    parser.add_argument("--version", action="store_true", help="显示编译端 CLI 版本")
    commands = parser.add_subparsers(dest="command")
    commands.add_parser("capabilities", help="离线列出接口版本及支持的操作")
    info = commands.add_parser("app-info", help="查看或更新应用名称、简介、作者和版本")
    info.add_argument("app")
    info.add_argument("--update", action="store_true", help="从标准输入读取带原始 revision 的 JSON")
    op = commands.add_parser("check", help="离线校验应用结构、清单、图标和运行时资源")
    op.add_argument("apps", nargs="*", metavar="APP", help="应用 ID，可指定多个；默认全部")
    op.add_argument("--all", action="store_true", help="检查所有应用，含非默认应用")
    op.add_argument("--root", type=Path, action=Once, help="额外对照 ARM 暂存树（DESTDIR）")
    probe = commands.add_parser("doctor", help="只读核对交叉编译环境，不连接设备")
    probe.add_argument("--device", action="store_true", required=True)
    pack = commands.add_parser("package", help="编译并打包一个应用，不安装、不发布")
    pack.add_argument("app")
    pack.add_argument("--root", type=Path, help="已有 ARM 安装树；指定时跳过编译")
    pack.add_argument("--source", required=True, action=Once)
    pack.add_argument("--key", type=Path, required=True, action=Once, help="指定源的签名密钥")
    pack.add_argument("--out", type=Path, required=True, action=Once)
    pack.add_argument("--revision", type=int)
    public = commands.add_parser("developer-key", help="证明当前账户持有开发签名，输出公钥，不连接设备")
    public.add_argument("--challenge", required=True, action=Once)
    public.add_argument("--prepare", action="store_true", help="仅在初次配置且尚无密钥时创建")
    dev = commands.add_parser("dev-package", help="用当前账户的开发者密钥签名，不安装或信任软件源")
    dev.add_argument("app")
    dev.add_argument("--out", type=Path, required=True, action=Once)
    dev.add_argument("--root", type=Path, action=Once, help="已有 ARM 暂存树")
    dev.add_argument("--dev-version", action="store_true", help="已有暂存树也给签名包加 -dev；从工程构建时默认启用")
    dev.add_argument("--revision", type=int)
    dev.add_argument("--legacy-app-key", action="store_true", help="仅用该应用已有的旧开发密钥，不创建新密钥")

    device = commands.add_parser("device", help="设备状态、文件、截图和单应用部署")
    actions = device.add_subparsers(dest="operation", required=True)
    for name, help_text in (("status", "只读核对目标和在线状态"), ("version", "按当前模式查询内核版本"),
                            ("deploy-list", "列出板端暂存包和可选的应用操作"),
                            ("deploy-plan", "只读预检，不提交申请"), ("deploy", "提交单应用方案，完全接管模式立即执行"),
                            ("deploy-receipt", "只查原申请，不重放安装、回滚或启动"),
                            ("screenshot", "按当前模式获取一张实机截图"),
                            ("build-stage", "使用当前账户签名、编译并暂存所选应用，不安装"),
                            ("stage", "验签并暂存一个应用包，不安装"), ("fetch", "取回交换目录中的一个文件"),
                            ("receipt", "只查询原文件请求，不执行写入")):
        op = actions.add_parser(name, help=help_text)
        op.add_argument("--station", required=True, action=Once, help="编译端视角的完整站点 ID 或 local")
        op.add_argument("--board", required=True, action=Once, help="接板端保存的板卡别名")
        op.add_argument("--program", required=True, action=Once, help="已批准的程序入口 UID:ID")
        op.add_argument("--session", action=Once, help="固定的业务会话名，默认 pgs")
        if name in ("deploy", "deploy-plan"):
            op.add_argument("--pick", action=Once, required=True, help="deploy-list 返回的完整选项标识")
        if name in ("stage", "build-stage", "fetch", "receipt", "screenshot", "deploy", "deploy-receipt"):
            op.add_argument("--request-id", required=True, action=Once)
        if name == "screenshot":
            dest = op.add_mutually_exclusive_group(required=True)
            dest.add_argument("--out", type=Path, action=Once, help="编译端新 PNG 文件，不覆盖")
            dest.add_argument("--inline", action="store_true", help="仅供已批准的网页会话回传 PNG")
            op.add_argument("--timeout", type=int, default=120, help="等待单次批准的秒数，1–120")
        if name in ("stage", "fetch"):
            op.add_argument("--submit-only", action="store_true", help="只交付申请，不等待确认或传输")
            op.add_argument("--timeout", type=int, default=120, help="等待秒数，1–300")
        if name == "build-stage":
            op.add_argument("app")
            op.add_argument("--manifest", required=True, action=Once)
            op.add_argument("--fingerprint", required=True, action=Once)
            op.set_defaults(submit_only=False, timeout=240)
        elif name == "stage":
            op.add_argument("package", type=Path, help="带内嵌签名的 .pgsapp")
            op.add_argument("--public-key", type=Path, required=True, action=Once, help="独立核对过的发布者公钥")
        elif name == "fetch":
            op.add_argument("file", help="设备交换目录内的文件名，不含路径")
            op.add_argument("--out", type=Path, required=True, action=Once, help="本地新文件，不覆盖")
            op.add_argument("--max-bytes", type=int, default=16*1024**2)
    args = parser.parse_args(argv)
    if getattr(args, "inline", False) and not args.json:
        parser.error("网页回传需要 JSON")
    if bool(args.version) == bool(args.command):
        parser.error("请选择一个操作")
    return args


def execute(args):
    if args.version:
        return {"version": VERSION}, []
    if args.command == "capabilities":
        return dict(target=TARGET, commands=["doctor --device", "check", "app-info", "package", "dev-package", "developer-key", "device status", "device version",
                                             "device build-stage",
                                             "device stage", "device fetch", "device receipt", "device screenshot",
                                             "device deploy-list", "device deploy-plan", "device deploy", "device deploy-receipt"],
                    transport="boardduet.program.v1", package_manager="pgs-pkg"), []
    if args.command == "doctor":
        return doctor(), []
    if args.command == "app-info":
        from .workspace import app_info
        return app_info(args.app, sys.stdin.buffer.read(16385) if args.update else None), []
    if args.command == "package":
        return package(args)
    if args.command == "developer-key":
        return developer_key(args)
    if args.command == "dev-package":
        return dev_package(args)
    return Device(args).execute()


def show(result, args):
    if args.version:
        print("escreen", VERSION)
    elif args.command == "capabilities":
        print("EScreen CLI", VERSION, "·", result["target"])
        print("可用操作：" + "、".join(result["commands"]))
    elif args.command == "app-info":
        print(json.dumps(result, ensure_ascii=False, indent=2))
    elif args.command == "check":
        print(f"已检查 {len(result['apps'])} 个应用：" + "、".join(result["apps"]))
        if args.root:
            print("ARM 暂存树、安装清单和资源一致")
    elif args.command == "doctor":
        print(f"交叉编译环境已核对 · {result['compiler']} · CMake {result['cmake']}（未连接设备）")
    elif args.command == "developer-key":
        print("开发公钥 SHA-256：" + result["proof"]["fingerprint"])
    elif args.command in ("package", "dev-package"):
        print(f"已打包 {result['app']} {result['version']} · 未安装，未发布")
        if args.command == "dev-package":
            print("签名身份：" + ("旧版单应用" if result["identity"] == "legacy-app" else "当前账户开发者"))
            print("开发公钥指纹（请在可信终端独立核对，未更改设备信任）：" + result["fingerprint"])
    else:
        print(f"{result['station']} · {result['board']} · {result['system']}")
        if args.operation == "status":
            print(f"ADB 在线 · 预期型号 {result['model']} · 授权范围 {result['scope']}")
        elif args.operation == "version":
            print("设备内核：" + result["kernel"])
        elif args.operation == "screenshot":
            print("实机截图 536 × 240 · " + result["screenshot"]["sha256"])
        elif args.operation.startswith("deploy"):
            print(json.dumps(result["deployment"], indent=2, ensure_ascii=False))
        else:
            row = result["transfer"]
            print(f"文件请求 {row['request_id']} · {row['state']} · 未执行安装")
            if row["state"] == "pending":
                print("请在接键盘的电脑上核对本次文件申请。")


def main(argv):
    machine = "--json" in argv
    if machine:
        argv = ["--json", *(a for a in argv if a != "--json")]
    report = dict(v=1, cli="escreen", version=VERSION, status="ok", errors=[], artifacts=[], result={})
    try:
        args = parse(argv)
        if args.command == "check":
            from .appcheck import run
            report["result"], report["errors"] = run(args)
            if report["errors"]:
                report["status"] = "error"
        else:
            report["result"], report["artifacts"] = execute(args)
    except CommandError as exc:
        report.update(status="error", errors=[dict(code=exc.code, hint=str(exc))], result=exc.result)
    except KeyboardInterrupt:
        report.update(status="error", errors=[dict(code="INTERRUPTED", hint="已停止等待；有写入请求时只查原请求号")])
    except OSError:
        report.update(status="error", errors=[dict(code="IO_ERROR", hint="请核对文件权限、目录及可用空间")])
    if machine:
        print(json.dumps(report, ensure_ascii=False, allow_nan=False))
    elif report["errors"]:
        for problem in report["errors"]:
            location = problem.get("path", "")
            if location:
                location += ": "
            print(f"{problem['code']}: {location}{problem['hint']}", file=sys.stderr)
    else:
        show(report["result"], args)
        for item in report["artifacts"]:
            print(f"{item['file']} · {item['bytes']} B · {item['sha256']}")
    if report["errors"]:
        return 130 if report["errors"][0]["code"] == "INTERRUPTED" else 2
    return 0
