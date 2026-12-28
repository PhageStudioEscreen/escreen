#!/usr/bin/env bash
# Read-only style checks. Do not load PGS, compile, or run any application.
set -euo pipefail
cd "$(dirname "$0")/../.."

# APP-10: exclude generated code, upstream engines and the hashed LVGL profile.
formatter=${CLANG_FORMAT:-clang-format}
status=0
find apps -regextype posix-extended -type f \
    -regex 'apps/[^/]+/(main\.c|(src|tests)/.*\.[ch])' \
    ! -path 'apps/*/src/lv_conf_self.h' \
    ! -path 'apps/sushi/src/Magic-Sushi/*' \
    ! -path 'apps/menu/src/net_icons.h' -print0 |
    xargs -0 -r "$formatter" --style="file:$PWD/.clang-format" --dry-run --Werror || status=1

# APP-09: use the project-local Prettier and the same configuration as VS Code.
npm run check:json || status=1
exit "$status"
