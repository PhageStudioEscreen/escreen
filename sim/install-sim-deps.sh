# =============================================================================
#  install-sim-deps.sh - one-time apt install for the PC-simulator web viewer
#
#  Route A of the "see the LVGL UI in a browser" plan: Xvfb renders the SDL2
#  window into a virtual display, x11vnc mirrors it as a VNC desktop and
#  noVNC/websockify expose that in a browser (keyboard/mouse included).
#
#  This script needs root. Run it yourself:
#      sudo ./sim/install-sim-deps.sh
#
#  Packages:
#    xvfb                        virtual X server
#    x11vnc                      VNC mirror of an existing X display
#    tigervnc-common || novnc    web client + websockify proxy
#    websockify                  VNC<->WebSocket bridge (pulled by novnc)
#  novnc and websockify are alternative ways to serve the browser page;
#  both are installed and the launcher prefers whichever is present.
# =============================================================================
set -eu

if [ "$(id -u)" -ne 0 ]; then
    echo "install-sim-deps: must run as root (try: sudo $0)" >&2
    exit 1
fi

export DEBIAN_FRONTEND=noninteractive

apt-get update

apt-get install -y --no-install-recommends \
    xvfb \
    x11vnc \
    novnc \
    websockify

# x11vnc needs an X display it can attach to; xvfb provides it. No further
# config: sim-web.sh wires DISPLAY/XAUTHORITY itself.
echo
echo "install-sim-deps: done."
echo "  now run:  ./sim/sim-web.sh"