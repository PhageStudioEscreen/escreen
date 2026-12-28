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

# APP-09: compare jq's output byte-for-byte; never redirect it into a source file.
find apps -regextype posix-extended -type f \
    -iregex 'apps/[^/]+/(base|resources|src|tests)/.*\.json' -print0 | (
    failed=0
    while IFS= read -r -d '' file; do
        if ! jq -M --indent 2 . "$file" | cmp -s "$file" -; then
            printf 'APP-09: %s: JSON differs from jq --indent 2 .\n' "$file" >&2
            failed=1
        fi
    done
    exit "$failed"
) || status=1
exit "$status"
