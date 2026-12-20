#!/bin/sh
# Run on the old device before replacing rootfs. An optional mounted root
# allows the same migration on a backup, without touching the host system.
set -eu
umask 077
root=${1:-/}
case "$root" in
    /) grep -q ' /userdata .* rw[, ]' /proc/mounts || {
        echo 'Mount the writable userdata partition before migration.' >&2
        exit 1
    } ;;
    /*) [ -d "$root/userdata" ] || { echo 'Missing userdata in mounted root.' >&2; exit 1; } ;;
    *) echo "Usage: $0 [absolute-mounted-root]" >&2; exit 1 ;;
esac
root=${root%/}
old=$root/usr/share/pgs
data=$root/userdata/pgs/apps

# Never overwrite a new selection or remove an original. Stage and link on
# the same ext4 partition, so an interruption cannot publish a partial file.
tmp=
trap 'if [ -n "$tmp" ]; then rm -f "$tmp"; fi' EXIT
import_file() {
    src=$1
    dest=$data/$2
    [ -f "$src" ] && [ ! -L "$src" ] || return 0
    [ ! -e "$dest" ] && [ ! -L "$dest" ] || return 0
    dir=${dest%/*}
    check=$dir
    while [ "$check" != "$root/userdata" ]; do
        [ ! -L "$check" ] || { echo "Not following $check" >&2; exit 1; }
        check=${check%/*}
    done
    mkdir -p "$dir"
    tmp=$(mktemp "$dir/.import.XXXXXX")
    case "$2" in
        keyboard/current) sed -e 's|^/usr/share/pgs/apps/keyboard/resources/|app:resources/|' \
                              -e 's|^/usr/share/pgs/apps/keyboard/themes/|app:resources/themes/|' "$src" > "$tmp" ;;
        nes/current) sed 's|^/usr/share/pgs/apps/nes/resources/|app:resources/|' "$src" > "$tmp" ;;
        *) cat "$src" > "$tmp" ;;
    esac
    ln "$tmp" "$dest"
    rm -f "$tmp"
    tmp=
    echo "Imported $2"
}

import_file "$old/menu/resources/config.json" menu/config.json
import_file "$old/apps/keyboard/resources/themes/current" keyboard/current
import_file "$old/apps/flappybird/best" flappybird/best
import_file "$old/apps/nes/current" nes/current
for save in "$old/apps/nes/resources/roms/"*.srm; do
    import_file "$save" "nes/saves/bundle/${save##*/}"
done
for save in "$root/userdata/nes/"*.srm; do
    import_file "$save" "nes/saves/external/${save##*/}"
done
