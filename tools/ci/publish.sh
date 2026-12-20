#!/usr/bin/env bash
# A failed upload or digest check must never replace the official Latest index.
set -euo pipefail
: "${GH_TOKEN:?}" "${GITHUB_REF_NAME:?}" "${RUNNER_TEMP:?}"
[[ "$GITHUB_EVENT_NAME" == push && "$GITHUB_REF_TYPE" == tag && "$GITHUB_REPOSITORY" == PhageStudioEscreen/escreen ]]
tag=$GITHUB_REF_NAME
[[ "$tag" =~ ^[a-zA-Z0-9][a-zA-Z0-9._-]*$ ]]
[[ "$(git rev-parse "refs/tags/$tag^{commit}")" == "$(git rev-parse HEAD)" ]]
out="$RUNNER_TEMP/release"
gh release create "$tag" --verify-tag --draft --title "EScreen $tag" \
    --notes-file "$RUNNER_TEMP/notes.md" "$out"/*
# Re-read from the draft (not the build directory), including the checksum file.
check=$(mktemp -d)
gh release download "$tag" --dir "$check"
cmp "$out/SHA256SUMS" "$check/SHA256SUMS"
(cd "$check" && sha256sum --check --strict SHA256SUMS)
gh release edit "$tag" --draft=false --latest
