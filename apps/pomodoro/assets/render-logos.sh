#!/bin/sh
# Rebuild the launcher and the three transparent in-app logos with FFmpeg/librsvg.
set -eu
cd "$(dirname "$0")"
master=../../icon.png
if [ ! -f "$master" ]; then
    echo "Missing apps/icon.png; keeping existing icons." >&2
    exit 1
fi
tmp=$(mktemp -d .render-XXXXXX)
trap 'rm -rf "$tmp"' EXIT

render() {
    ffmpeg -nostdin -loglevel error -y -i "$1" -frames:v 1 -pix_fmt rgba "$tmp/$2.png"
}

render_variant() {
    sed -e "s/ff9164/$2/g;s/fa494d/$3/g;s/b33536/$4/g" \
        -e "s/76d89b/$5/g;s/83e5a1/$6/g;s/ffd5a4/$7/g" \
        -e "s/361f2c/$8/g;s/ffb086/$9/g" icon.svg > "$tmp/logo.svg"
    render "$tmp/logo.svg" "$1"
}

render icon.svg focus
render_variant short 87efc4 31c899 137463 45ba81 c7f595 d8ffde 123a36 acffde
render_variant long  a3d9ff 508cf5 305aaf 4db8dd 80ebed e0f8ff 132d50 b1e7ff

# Render at the target size. The extra 2 px vertically center the visible
# artwork (including the stem), not the empty SVG viewport.
ffmpeg -nostdin -loglevel error -width 80 -height 80 -i icon.svg \
    -vf 'format=rgba,pad=96:96:8:10:color=black@0' -frames:v 1 "$tmp/foreground.png"
ffmpeg -nostdin -loglevel error -i "$master" -i "$tmp/foreground.png" \
    -filter_complex '[0:v]scale=96:96:flags=area,format=rgba[frame];[frame][1:v]overlay=format=rgb,format=rgba' \
    -frames:v 1 "$tmp/icon.png"

# Never publish partial renders on a missing input or failed conversion.
for file in "$tmp"/*.png; do
    test "$(ffprobe -v error -select_streams v:0 -show_entries stream=width,height,pix_fmt -of csv=p=0 "$file")" = "96,96,rgba"
done
mv "$tmp/foreground.png" foreground.png
for mode in focus short long; do mv "$tmp/$mode.png" "../resources/$mode.png"; done
mv "$tmp/icon.png" ../base/icon.png
