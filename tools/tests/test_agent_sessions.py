"""Opt-in Linux integration test. Uses two temporary Git worktrees, not the user's VNC."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
import urllib.request

ROOT = Path(__file__).resolve().parents[2]


def run(tree, *command, ok=True, **kwargs):
    result = subprocess.run(command, cwd=tree, text=True, timeout=60,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **kwargs)
    if (result.returncode == 0) != ok:
        raise AssertionError(f"{command}: exit {result.returncode}: {result.stdout[-800:]}")
    return result.stdout


def shutdown(child):
    if child.poll() is None:
        child.terminate()
    child.wait(timeout=8)
    child.stdout.close()


@unittest.skipUnless(os.getenv("PGS_TEST_SIM_BUILD"), "set PGS_TEST_SIM_BUILD to a PC build with setting")
class AgentSessions(unittest.TestCase):
    def test_parallel_worktrees(self):
        build = Path(os.environ["PGS_TEST_SIM_BUILD"]).resolve()
        self.assertTrue((build / "bin/pgs_setting").is_file())
        temp = tempfile.TemporaryDirectory(prefix="escreen-qa-")
        self.addCleanup(temp.cleanup)
        root = Path(temp.name) / "escreen"
        run(ROOT, "git", "clone", "--quiet", "--local", str(ROOT), str(root))
        for path in ("lvgl", "modules/cherryrb"):
            run(root, "git", "clone", "-qn", "--local", str(ROOT / path), path)
            pin = run(root, "git", "rev-parse", f"HEAD:{path}").strip()
            run(root / path, "git", "checkout", "-q", "--detach", pin)

        run(root, "tools/agent-worktree", "new", "../bad", ok=False)
        env = dict(os.environ, PGS_PKG_ROOT="/nonexistent", PGS_DATA_DIR="/nonexistent")
        env.pop("PGS_SIM_VNC_PORT", None)
        sessions = {}
        for slot in (81, 82):
            name = f"test{slot}"
            run(root, "tools/agent-worktree", "new", name)
            run(root, "tools/agent-worktree", "new", name, ok=False)
            tree = root.parent / f"escreen-agent-{name}"
            self.assertFalse(run(tree, "git", "status", "--short", "--ignore-submodules=none"))
            self.assertTrue(all(line.startswith(" ") for line in
                                run(tree, "git", "submodule", "status").splitlines()))
            error = run(tree, "python3", "sim/tools/vncio.py", "grab", "unused.ppm", env=env, ok=False)
            self.assertIn("refusing implicit port", error)
            child = subprocess.Popen(["tools/agent-sim", "setting", "--slot", str(slot),
                                      "--build-dir", build, "--web", "--seconds", "30"],
                                     cwd=tree, env=env, stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT, text=True)
            self.addCleanup(shutdown, child)
            sessions[slot] = (tree, child)

        for slot, (tree, child) in sessions.items():
            output = ""
            for line in child.stdout:
                output += line
                if line.startswith("ready:"):
                    break
            else:
                self.fail(output)
            with urllib.request.urlopen(f"http://127.0.0.1:{16000+slot}/vnc.html", timeout=3) as r:
                self.assertEqual(r.status, 200)
            run(tree, "python3", "sim/tools/vncio.py", "grab", ".sim-run/preview.ppm",
                env=dict(env, PGS_SIM_VNC_PORT=str(15900 + slot)))
            self.assertGreater((tree / ".sim-run/preview.ppm").stat().st_size, 100000)
            self.assertTrue(list(tree.glob(".sim-run/agents/*/data/apps/setting/config.json")))

        error = run(root, "tools/agent-sim", "setting", "--slot", "81", "--build-dir", build,
                    "--seconds", "1", ok=False)
        self.assertIn("busy", error)
        first = sessions[81][1]
        first.terminate()
        first.wait(timeout=8)
        with urllib.request.urlopen("http://127.0.0.1:16082/vnc.html", timeout=3) as r:
            self.assertEqual(r.status, 200)
        self.assertFalse(list(sessions[81][0].glob(".sim-run/agents/*/Xauthority")))
        for tree, _ in sessions.values():
            self.assertFalse(run(tree, "git", "status", "--short", "--ignore-submodules=none"))


if __name__ == "__main__":
    unittest.main()
