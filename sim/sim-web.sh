#!/usr/bin/env bash
# =============================================================================
#  sim-web.sh - run the PC simulator and expose it to a browser
#
#  Chain:  pgs_<app> (SDL2 window)  ->  Xvfb (virtual :99)
#            ->  x11vnc (VNC :5900, optional auth)
#            ->  noVNC / websockify (HTTP+WS :6080)
#
#  Open on any device on the LAN:   http://<this-host>:6080/vnc.html
#  Keyboard and mouse go both ways: SDL receives them from the virtual X
#  server, and the browser page sends them back - no extra wiring needed.
#
#  Usage:
#    ./sim/sim-web.sh                 build (if needed) + start everything,
#                                     then follow the logs; Ctrl+C stops all
#    ./sim/sim-web.sh detach          same start but return immediately
#    ./sim/sim-web.sh stop            stop simulator, x11vnc and websockify
#    ./sim/sim-web.sh status          show what is running and where to look
#
#  Environment overrides:
#    PGS_APPS            launch the first listed app (default menu)
#    PGS_SIM_DISPLAY     X display number        (default :99)
#    PGS_SIM_VNC_PORT    VNC port                 (default 5900)
#    PGS_SIM_WEB_PORT    web port                 (default 6080)
#    PGS_SIM_VNC_PASSWORD  VNC password (optional; unset = no auth)
#    PGS_SHARE_DIR       resource root            (default: Buildroot target)
#    PGS_DATA_DIR        isolated writable root   (default: .sim-run/data)
#    PGS_CATALOG_DIR     optional settings catalog root
#    PGS_PKG_ROOT        opt-in, isolated writable package-manager test root
#    PGS_FONT_PATH       optional shared font override
#    NO_VNC              set to 1 to skip noVNC/websockify and only expose VNC
# =============================================================================
set -eu
shopt -s nullglob  # No pgs_*.pid entries before the first launch.

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "${HERE}/.." && pwd)"

SIM_DISPLAY="${PGS_SIM_DISPLAY:-:99}"
DISPLAY_NUM="${SIM_DISPLAY#:}"
VNC_PORT="${PGS_SIM_VNC_PORT:-5900}"
WEB_PORT="${PGS_SIM_WEB_PORT:-6080}"
VNC_PASSWORD="${PGS_SIM_VNC_PASSWORD:-}"

read -r APP _ <<< "${PGS_APPS:-menu}"
if [[ ! "$APP" =~ ^[a-zA-Z0-9_]+$ ]]; then
    echo "sim-web: invalid app name: $APP" >&2
    exit 2
fi
PROGRAM="pgs_${APP}"
BUILD_DIR="${SIM_BUILD_DIR:-${ROOT}/build-sim}"
BIN="${BUILD_DIR}/bin/${PROGRAM}"
RUN_DIR="${ROOT}/.sim-run"
PID_XVFB="${RUN_DIR}/xvfb.pid"
PID_X11VNC="${RUN_DIR}/x11vnc.pid"
PID_WEB="${RUN_DIR}/web.pid"
LOG_DIR="${RUN_DIR}/logs"

# Prefer the installed layout; setting previews use the live checkout by default.
DEFAULT_SHARE="${ROOT}/../sdk/buildroot/output/rockchip_rk3506_pgs/target/usr/lib/pgs"
if [ "$APP" = setting ] && [ -z "${PGS_SHARE_DIR:-}${PGS_CATALOG_DIR:-}${PGS_PKG_ROOT:-}${PGS_DATA_DIR:-}" ]; then
    # Seed the simulator once. Never give an install worker write access to
    # Buildroot's target or replace a developer's saved sources on restart.
    preview="$RUN_DIR/pgs-root"
    if [ ! -e "$preview" ] && [ -f "$DEFAULT_SHARE/apps/setting/info.json" ] && [ -d "$DEFAULT_SHARE/libs" ]; then
        mkdir -p "$RUN_DIR"
        staging="$(mktemp -d "$RUN_DIR/.preview.XXXXXXXX")"
        mkdir -p "$staging/usr/lib/pgs"
        cp -a "$DEFAULT_SHARE/apps" "$DEFAULT_SHARE/libs" "$staging/usr/lib/pgs/"
        mv -T "$staging" "$preview"
    fi
    if [ -d "$preview/usr/lib/pgs/apps" ]; then PGS_PKG_ROOT="$preview"; fi
fi
if [ "$APP" = setting ] && [ -z "${PGS_SHARE_DIR:-}" ] && [ -f "$DEFAULT_SHARE/apps/setting/info.json" ]; then
    # Measure the ARM packages, while editing the UI and its icons live.
    export PGS_CATALOG_DIR="${PGS_CATALOG_DIR:-$DEFAULT_SHARE}"
fi
if [ "$APP" = setting ] || [ ! -f "$DEFAULT_SHARE/apps/$APP/info.json" ]; then
    DEFAULT_SHARE="$ROOT"
fi
SHARE_DIR="${PGS_SHARE_DIR:-${DEFAULT_SHARE}}"
DATA_DIR="${PGS_DATA_DIR:-${RUN_DIR}/data}"
if [ "$APP" = setting ] && [ -n "${PGS_PKG_ROOT:-}" ]; then
    PGS_PKG_ROOT="$(realpath "$PGS_PKG_ROOT")"
    if [ "$PGS_PKG_ROOT" = / ] || [ ! -d "$PGS_PKG_ROOT/usr/lib/pgs/apps" ] ||
       [ "$PGS_PKG_ROOT" = "$(realpath -m "$ROOT/../sdk/buildroot/output/rockchip_rk3506_pgs/target")" ]; then
        echo "sim-web: PGS_PKG_ROOT must be a separate staged test root" >&2
        exit 2
    fi
    export PGS_PKG_ROOT PGS_CATALOG_DIR="$PGS_PKG_ROOT/usr/lib/pgs" PGS_PKG_BIN="$ROOT/tools/pgs-pkg"
    DATA_DIR="$PGS_PKG_ROOT/userdata/pgs"
    mkdir -p "$PGS_PKG_ROOT/userdata"
fi

LAN_IP="$(hostname -I 2>/dev/null | awk '{print $1}')"
LAN_IP="${LAN_IP:-127.0.0.1}"
WEB_URL="http://${LAN_IP}:${WEB_PORT}/vnc.html?autoconnect=true&resize=scale"

# ---- helpers -----------------------------------------------------------------
require_cmd() {
    command -v "$1" >/dev/null 2>&1 || {
        echo "sim-web: missing '$1'. Install the deps first:" >&2
        echo "         sudo ${HERE}/install-sim-deps.sh" >&2
        exit 1
    }
}

is_running() {
    local pidfile="$1"
    [ -f "$pidfile" ] || return 1
    local pid
    pid="$(cat "$pidfile" 2>/dev/null)"
    [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null
}

stop_pid() {
    local pidfile="$1" name="$2"
    # A foreground Ctrl+C reaches every component directly (they share this
    # script's process group), so "not running" here is normal - still clear
    # the stale pidfile so the next start does not get confused.
    if ! is_running "$pidfile"; then
        rm -f "$pidfile"
        echo "sim-web: $name not running"
        return 0
    fi
    local pid; pid="$(cat "$pidfile")"
    kill "$pid" 2>/dev/null || true
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        kill -0 "$pid" 2>/dev/null || break
        sleep 0.2
    done
    if kill -0 "$pid" 2>/dev/null; then
        echo "sim-web: $name ($pid) ignored TERM, sending KILL"
        kill -9 "$pid" 2>/dev/null || true
    fi
    rm -f "$pidfile"
    echo "sim-web: stopped $name"
}

stop_app() {
    local pidfile name
    for pidfile in "$RUN_DIR"/pgs_*.pid; do
        [ -f "$pidfile" ] || continue
        name="$(basename "$pidfile" .pid)"
        stop_pid "$pidfile" "$name"
    done
}

do_stop() {
    stop_app
    stop_pid "$PID_WEB" "websockify/noVNC"
    stop_pid "$PID_X11VNC" "x11vnc"
    stop_pid "$PID_XVFB" "Xvfb"
}

do_status() {
    echo "sim-web status:"
    local pidfile name
    for pidfile in "$PID_XVFB" "$PID_X11VNC" "$PID_WEB" "$RUN_DIR"/pgs_*.pid; do
        name="$(basename "$pidfile" .pid)"
        if is_running "$pidfile"; then
            printf '  %-10s running (pid %s)\n' "$name" "$(cat "$pidfile")"
        else
            printf '  %-10s stopped\n' "$name"
        fi
    done
    echo
    echo "  display   ${SIM_DISPLAY}"
    echo "  VNC       ${LAN_IP}:${VNC_PORT}"
    if [ "${NO_VNC:-0}" != "1" ]; then
        echo "  browser   ${WEB_URL}"
    else
        echo "  browser   (NO_VNC=1 - use any VNC client at the address above)"
    fi
}

# ---- start -------------------------------------------------------------------
do_start() {
    require_cmd Xvfb
    require_cmd x11vnc
    # Detached children must survive the launching SSH/VS Code terminal closing.
    if [ "${SIM_WEB_DETACH:-0}" = "1" ]; then
        trap '' HUP
    fi

    if [ ! -x "$BIN" ]; then
        echo "sim-web: $BIN not found - building (this takes a minute)"
        make -C "$ROOT" sim PGS_APPS="${PGS_APPS:-menu}" || { echo "sim-web: build failed" >&2; exit 1; }
    fi

    if is_running "$PID_XVFB"; then
        echo "sim-web: reusing Xvfb on ${SIM_DISPLAY}"
    else
        mkdir -p "$RUN_DIR" "$LOG_DIR"
        echo "sim-web: starting Xvfb on ${SIM_DISPLAY} (1024x600x24)"
        Xvfb "$SIM_DISPLAY" -screen 0 1024x600x24 -nolisten tcp \
            >"${LOG_DIR}/xvfb.log" 2>&1 &
        echo $! > "$PID_XVFB"
        sleep 1
    fi
    export DISPLAY="$SIM_DISPLAY"

    # Stop a leftover simulator from a previous session so VNC does not show
    # a stale frame under the new one.
    stop_app

    # ---- x11vnc ----------------------------------------------------------------
    # Show the centered SDL window at browser width for setting. Keep the
    # full Xvfb desktop for menu's existing frame-grab tools.
    local clip=1024x600+0+0
    if [ "$APP" = setting ]; then
        clip=536x240+244+180
    fi
    if is_running "$PID_X11VNC"; then
        echo "sim-web: reusing x11vnc"
        x11vnc -display "$SIM_DISPLAY" -R "clip:$clip"
    else
        local vnc_args=(-display "$SIM_DISPLAY" -rfbport "$VNC_PORT"
                        -clip "$clip"
                        -shared -forever -noshm -noxdamage -bg
                        -o "${LOG_DIR}/x11vnc.log")
        if [ -n "$VNC_PASSWORD" ]; then
            vnc_args+=(-passwd "$VNC_PASSWORD")
            echo "sim-web: VNC password enabled"
        else
            # -nopw silences x11vnc's interactive "no password" warning; it
            # would otherwise block forever on a TTY-less start.
            vnc_args+=(-nopw)
            echo "sim-web: VNC without password (LAN-only - see README warning)"
        fi
        # x11vnc daemonizes itself via -bg (prints "PORT=..." on stdout).
        x11vnc "${vnc_args[@]}" >"${LOG_DIR}/x11vnc-stderr.log" 2>&1 || true
        # Find the daemon pid by its rfbport argument (x11vnc re-forks).
        local pid
        pid="$(pgrep -f "x11vnc .*rfbport ${VNC_PORT}" | head -1 || true)"
        [ -n "$pid" ] && echo "$pid" > "$PID_X11VNC"
        for _ in 1 2 3 4 5 6 7 8 9 10; do
            if ss -ltn 2>/dev/null | grep -q ":${VNC_PORT} "; then break; fi
            sleep 0.3
        done
        ss -ltn 2>/dev/null | grep -q ":${VNC_PORT} " || {
            echo "sim-web: x11vnc did not come up on :${VNC_PORT}" >&2
            tail -5 "${LOG_DIR}/x11vnc.log" >&2 || true
            exit 1
        }
        # x11vnc -bg re-forks: the pid captured above may be the parent that
        # already exited. Refresh from the port-ready daemon.
        pid="$(pgrep -f "x11vnc .*rfbport ${VNC_PORT}" | sort -n | tail -1 || true)"
        [ -n "$pid" ] && echo "$pid" > "$PID_X11VNC"
    fi

    # ---- SDL2 window on the virtual display ------------------------------------
    echo "sim-web: starting ${PROGRAM} on ${SIM_DISPLAY} (share: ${SHARE_DIR})"
    PGS_SHARE_DIR="$SHARE_DIR" PGS_DATA_DIR="$DATA_DIR" PGS_SIM_BIN_DIR="$BUILD_DIR/bin" DISPLAY="$SIM_DISPLAY" \
        SDL_VIDEODRIVER=x11 "$BIN" >"${LOG_DIR}/${PROGRAM}.log" 2>&1 &
    echo $! > "${RUN_DIR}/${PROGRAM}.pid"

    # ---- focus the SDL window ---------------------------------------------------
    # Xvfb has no window manager, so the X focus would stay on the root window
    # and x11vnc-injected keys/mouse would never reach SDL. Build the tiny
    # xfocus helper (first run only) and point the focus at the SDL window.
    local xfocus_bin="${RUN_DIR}/xfocus"
    if [ ! -x "$xfocus_bin" ]; then
        if command -v gcc >/dev/null 2>&1; then
            gcc -O2 -o "$xfocus_bin" "${HERE}/tools/xfocus.c" -lX11 \
                2>"${LOG_DIR}/xfocus-build.log" || true
        fi
    fi
    if [ -x "$xfocus_bin" ]; then
        "$xfocus_bin" "$SIM_DISPLAY" "LVGL" --wait 10 \
            >>"${LOG_DIR}/xfocus.log" 2>&1 || \
            echo "sim-web: warning - could not focus the SDL window (see ${LOG_DIR}/xfocus.log)"
    else
        echo "sim-web: warning - gcc or xfocus build unavailable; keyboard input may not reach the window"
    fi

    # ---- noVNC / websockify ----------------------------------------------------
    if [ "${NO_VNC:-0}" = "1" ]; then
        echo "sim-web: NO_VNC=1 - skipping browser bridge"
    elif is_running "$PID_WEB"; then
        echo "sim-web: reusing websockify"
    elif command -v websockify >/dev/null 2>&1; then
        local web_dir=""
        for cand in /usr/share/novnc /usr/share/noVNC; do
            [ -d "$cand" ] && web_dir="$cand" && break
        done
        echo "sim-web: starting websockify on :${WEB_PORT} -> VNC :${VNC_PORT}"
        websockify --web "${web_dir:-/usr/share/novnc}" \
            "$WEB_PORT" "localhost:${VNC_PORT}" \
            >"${LOG_DIR}/web.log" 2>&1 &
        echo $! > "$PID_WEB"
    else
        echo "sim-web: websockify/novnc not installed - skipping browser bridge"
        echo "         (VNC is available at ${LAN_IP}:${VNC_PORT})"
    fi

    echo
    echo "sim-web: up and running."
    if is_running "$PID_WEB"; then
        echo "  open in a browser:  ${WEB_URL}"
    fi
    echo "  logs in ${LOG_DIR}/"

    # ---- attach: follow the logs; Ctrl+C stops everything ----------------------
    if [ "${SIM_WEB_DETACH:-0}" = "1" ]; then
        echo "  detached (SIM_WEB_DETACH=1): stop later with:  $0 stop"
        return 0
    fi

    trap 'echo; echo "sim-web: Ctrl+C - stopping everything..."; do_stop; exit 0' INT TERM

    local logs=()
    local f
    for f in "$PROGRAM" x11vnc web xvfb xfocus; do
        [ -f "${LOG_DIR}/${f}.log" ] && logs+=("${LOG_DIR}/${f}.log")
    done
    echo "  following logs - press Ctrl+C to stop everything"
    echo "  ---------------------------------------------------------------"
    if [ ${#logs[@]} -gt 0 ]; then
        tail -n 3 -F "${logs[@]}"
    else
        # Nothing to follow yet; just wait (the trap still fires on Ctrl+C).
        while :; do sleep 1; done
    fi
}

# ---- dispatch -----------------------------------------------------------------
case "${1:-start}" in
    start)   do_start ;;
    detach)  SIM_WEB_DETACH=1 do_start ;;
    stop)    do_stop ;;
    status)  do_status ;;
    restart) do_stop; SIM_WEB_DETACH=1 do_start ;;
    *) echo "usage: $0 [start|detach|stop|status|restart]" >&2; exit 2 ;;
esac
