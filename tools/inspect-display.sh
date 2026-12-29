#!/bin/sh
# D0: read-only inventory for the RK3506 test board. Do not read actual_brightness
# (may start a DSI transaction), open input event streams or activate services.
set -u

tree=/sys/firmware/devicetree/base
panel=$tree/dsi@ff640000/panel@0
if [ ! -r "$tree/model" ]; then
    echo 'No live EScreen device tree; run on the target board.' >&2
    exit 2
fi

model=$(tr '\000' '\n' < "$tree/model")
if ! printf '%s\000' "$model" | cmp -s - "$tree/model"; then
    echo 'Truncated or malformed board model.' >&2
    exit 2
fi
case "$model" in
    'PhageStudio EScreen 1.91') driver=dcs; maximum=255; expected=$panel ;;
    'PhageStudio EScreen 2.29') driver=pwm; maximum=8; expected=$tree/backlight ;;
    *) echo 'Unsupported board; no panel selected.' >&2; exit 2 ;;
esac

printf 'model=%s kernel=%s expected=%s\n' "$model" "$(uname -r)" "$driver"
awk '/^MemTotal:/ {print; exit}' /proc/meminfo
awk '$5 == "/" || $5 == "/userdata" {print "mount=" $5, "device=" $3, "root=" $4}' /proc/self/mountinfo

# The two DT routes are mutually exclusive, even though both expose type=raw.
if ! printf 'simple-panel-dsi\000' | cmp -s - "$panel/compatible"; then
    echo 'Incompatible DSI panel.' >&2
    exit 1
fi
value() {
    if [ -r "$1" ]; then
        cat "$1" 2>/dev/null || printf '?'
    else
        printf '?'
    fi
}
case "$driver" in
    dcs)
        if [ -e "$panel/backlight" ] || [ -L "$panel/backlight" ]; then
            echo 'Unexpected external backlight on the DCS panel.' >&2
            exit 1
        fi ;;
    pwm)
        if ! printf 'pwm-backlight\000' | cmp -s - "$expected/compatible" ||
           [ ! -r "$panel/backlight" ] || [ ! -r "$expected/phandle" ] ||
           [ "$(wc -c < "$panel/backlight")" -ne 4 ] || ! cmp -s "$panel/backlight" "$expected/phandle"; then
            echo 'Incompatible PWM device tree; verify the backlight phandle.' >&2
            exit 1
        fi
        ref=$(od -An -tx1 "$panel/backlight" | tr -d ' \n')
        case "$ref" in
            ????????) case "$ref" in 00000000|ffffffff) echo 'Reserved PWM phandle.' >&2; exit 1 ;; esac ;;
            *) echo 'Invalid PWM phandle.' >&2; exit 1 ;;
        esac ;;
esac

count=0
ready=no
for b in /sys/class/backlight/*; do
    [ -d "$b" ] || continue
    of=$(readlink -f "$b/device/of_node") || continue
    [ "$of" = "$expected" ] || continue
    count=$((count + 1))
    kind=$(value "$b/type")
    max=$(value "$b/max_brightness")
    current=$(value "$b/brightness")
    power=$(value "$b/bl_power")
    printf 'candidate=%s type=%s max=%s cached=%s power=%s\n' "${b##*/}" "$kind" "$max" "$current" "$power"
    [ "$kind" = raw ] && [ "$max" = "$maximum" ] && [ "$power" = 0 ] || continue
    case "$current" in ''|*[!0-9]*) continue ;; esac
    [ "$current" -gt 0 ] && [ "$current" -le "$maximum" ] || continue
    ready=yes
done
if [ "$count" -ne 1 ] || [ "$ready" != yes ]; then
    echo "Backlight not ready: matches=$count ready=$ready" >&2
    exit 1
fi
if grep -qs 'vbetool.*dpms' /etc/input-event-daemon.conf /etc/input-event-daemon.conf.d/*; then
    echo 'Conflicting legacy display rule; check the final root filesystem.' >&2
    exit 1
fi
echo 'One compatible candidate. This does not verify panel readiness, brightness or wake.'
