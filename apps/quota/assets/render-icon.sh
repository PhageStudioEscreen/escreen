#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ffmpeg -nostdin -loglevel error -i ../../icon.png -i icon.svg \
  -filter_complex '[0:v]scale=96:96:flags=area,format=rgba[frame];[frame][1:v]overlay=format=rgb,format=rgba' \
  -frames:v 1 "$tmp/icon.png"
mv "$tmp/icon.png" ../base/icon.png
