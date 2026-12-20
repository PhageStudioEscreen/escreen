#!/usr/bin/env bash
# A runner can provide clean, read-only bare repositories of published commits.
# Never clone from the developer checkout or use the tip of a moving branch.
set -euo pipefail
seeds=${ESCREEN_GIT_SEEDS:-/opt/escreen-seeds}
if [[ -d "$seeds" ]]; then
    while read -r -d '' mode sha stage path; do
        [[ "$mode" == 160000 && -d "$seeds/$sha" && ! -e "$path/.git" ]] || continue
        if [[ "$(git -C "$seeds/$sha" rev-parse HEAD)" == "$sha" ]]; then
            echo "Using published submodule snapshot: $path @ $sha"
            git clone --quiet --no-local --depth=1 -- "$seeds/$sha" "$path"
        fi
    done < <(git ls-files --stage -z)
fi

# New pins and unseeded runners use the upstream URLs. Retry transient TLS
# interruptions separately from checkout, without re-fetching the main repo.
export GIT_TERMINAL_PROMPT=0
for delay in 0 10 30 60; do
    sleep "$delay"
    if git -c http.version=HTTP/1.1 submodule update --init --checkout --recursive --depth=1; then
        git submodule status --recursive
        exit 0
    fi
done
echo "::error::Failed to fetch pinned Git submodules" >&2
exit 1
