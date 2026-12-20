#!/usr/bin/env bash
# Build a clean ARM staging tree and prepare signed assets. Never publishes.
set -eu
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
if [[ $# == 0 || $1 == --help || $1 == -h ]]; then
    echo "This wrapper provides --root by building from the adjacent Buildroot SDK."
    exec python3 "$root/tools/pgs_pack.py" --help
fi
stage="$(mktemp -d "${TMPDIR:-/tmp}/escreen-release.XXXXXXXX")"
trap 'rm -rf -- "$stage"' EXIT
(
    cd "$root"
    source ./env.sh >/dev/null
    pgs install/strip DESTDIR="$stage"
)
python3 "$root/tools/pgs_pack.py" --root "$stage" "$@"
