"""Host commands shared by human callers and structured integrations."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VERSION = "0.6.0"  # The CLI has its own version, independent of app/core releases.


class CommandError(Exception):
    def __init__(self, code, hint, **result):
        super().__init__(hint)
        self.code, self.result = code, result


def check(condition, code, hint):
    if not condition:
        raise CommandError(code, hint)
