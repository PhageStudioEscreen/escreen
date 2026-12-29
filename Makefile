# =============================================================================
#  PhageStudio EScreen - thin Makefile wrapper around CMake
#
#  The real build logic lives in CMakeLists.txt. This wrapper only forwards
#  the common variables and invokes CMake, so the familiar `make` workflow
#  keeps working while CMake owns configuration, dependency tracking and
#  install.
#
#  Targets:
#     make                     configure + build the default release apps
#     make <app>               build a single app, e.g. `make nes`,
#                              `make menu` (configures only that app)
#     make install             build, then install into DESTDIR (or /)
#     make bundle-setting      stage only that app and its D-Bus link (no shared libraries)
#     make bundle-libs         stage the exact shared runtime versions for PGS_APPS
#     make clean               remove the whole build directory
#     make clean <app>         remove just one app's artifacts, e.g. `make clean nes`
#     make rebuild             clean + build
#
#  Variables (override on the command line or via the environment):
#     CC                     C compiler                  (default: gcc)
#     STAGING_DIR            target sysroot for cross libs (Buildroot staging)
#     PREFIX                 install prefix              (default: /usr)
#     DESTDIR                install staging root        (used by `make install`)
#     BUILD_DIR              build directory             (default: build)
#     CMAKE                  cmake executable            (default: cmake)
#     PGS_APPS               space-separated app subset (non-firmware builds)
#     PGS_PREINSTALL         ON: select firmware apps from preinstall.json
#     PGS_CORE_ARCHIVE       root of previously released pgs_core/<version>/ libraries
#     PGS_JOBS               parallel build jobs         (default: physical cores)
#
#  Cross build example (as used by the Buildroot package):
#     make CC=arm-buildroot-linux-gnueabihf-gcc \
#          STAGING_DIR=/path/to/staging PREFIX=/usr
# =============================================================================

CMAKE        ?= cmake
CC           ?= gcc
PREFIX       ?= /usr
DESTDIR      ?=
BUILD_DIR    ?= build

# ---- parallel build jobs -------------------------------------------------------
# Default is -j4. Override precedence:
#   1. PGS_JOBS on the command line / environment   (PGS_JOBS=0 = serial)
#   2. PGS_DEFAULT_JOBS environment variable        (per-user preference)
#   3. .pgs-jobs file in the repo root              (machine-local, not committed)
#   4. -j4, unless the machine has fewer than 4 cores: then nproc (or physical
#      cores with HT siblings excluded, when detectable)
PGS_DEFAULT_JOBS ?=
PGS_MACHINE_JOBS := $(shell cat $(dir $(lastword $(MAKEFILE_LIST))).pgs-jobs 2>/dev/null \
    | tr -d '[:space:]')
PGS_CORES := $(shell nproc 2>/dev/null || echo 1)
PGS_AUTO_JOBS := $(shell \
    if [ $(PGS_CORES) -ge 4 ]; then echo 4; \
    else awk -F': *' '/siblings|cpu cores/{print $$2}' /proc/cpuinfo 2>/dev/null \
        | sort -un | tail -1 | xargs -I{} expr $(PGS_CORES) - {} 2>/dev/null \
        || echo $(PGS_CORES); fi)
PGS_JOBS ?= $(if $(PGS_DEFAULT_JOBS),$(PGS_DEFAULT_JOBS),\
            $(if $(PGS_MACHINE_JOBS),$(PGS_MACHINE_JOBS),$(PGS_AUTO_JOBS)))

ifneq ($(strip $(PGS_JOBS)),0)
  ifneq ($(strip $(PGS_JOBS)),)
    JOBS_ARG := -j$(PGS_JOBS)
  endif
endif

# Discover single-app shortcuts only; never preinstall an app just because it exists.
APPS         := $(notdir $(patsubst %/base/info.json,%,$(wildcard apps/*/base/info.json)))

# Enable cross-compile mode automatically when a target staging dir is given.
ifneq ($(STAGING_DIR),)
CROSS_ARGS   := -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=arm
else
CROSS_ARGS   :=
endif

CMAKE_ARGS   := -DCMAKE_INSTALL_PREFIX=$(PREFIX) \
                -DCMAKE_C_COMPILER=$(CC) \
                -DSTAGING_DIR="$(STAGING_DIR)" \
                -DPGS_PREINSTALL:BOOL=$(or $(PGS_PREINSTALL),OFF) \
                -DPGS_BUILD_SETTINGSD:BOOL=$(or $(PGS_BUILD_SETTINGSD),OFF) \
                -DPGS_SETTING_BACKEND_DIR:PATH="$(if $(PGS_SETTING_BACKEND_DIR),$(abspath $(PGS_SETTING_BACKEND_DIR)))" \
                $(if $(PGS_APPS),-DPGS_APPS="$(PGS_APPS)",-UPGS_APPS) \
                $(if $(PGS_CORE_ARCHIVE),-DPGS_CORE_ARCHIVE:PATH="$(abspath $(PGS_CORE_ARCHIVE))",-UPGS_CORE_ARCHIVE) \
                $(CROSS_ARGS)

.PHONY: all configure build install install/strip clean rebuild pgs-size \
        sim sim-run sim-web sim-stop sim-status \
        $(addprefix clean-,$(APPS))

# Keep nested `make -C` output free of "Entering/Leaving directory" noise for
# every $(MAKE) recipe line, and remove partial targets on failure.
MAKEFLAGS += --no-print-directory
.DELETE_ON_ERROR:

all: build pgs-size

# Only re-run CMake when the build dir is missing or the configuration inputs
# changed. The stamp compares all flags that affect configure: app subset,
# toolchain, staging, prefix and cross mode.
STAMP_FILE  := $(BUILD_DIR)/.pgs-configure.stamp
STAMP_INPUT := $(CMAKE_ARGS) $(CMAKE) Makefile
# Firmware builds resolve the checklist on every configure. CMake still
# handles incremental compilation of the selected targets.
configure:
	@set -e; if [ "$(PGS_PREINSTALL)" = ON ] || [ ! -f "$(BUILD_DIR)/CMakeCache.txt" ] || \
	    [ "$$(cat $(STAMP_FILE) 2>/dev/null)" != '$(STAMP_INPUT)' ]; then \
		mkdir -p $(BUILD_DIR); \
		( cd $(BUILD_DIR) && $(CMAKE) $(CURDIR) $(CMAKE_ARGS) ); \
		printf '%s\n' '$(STAMP_INPUT)' > "$(STAMP_FILE)"; \
	fi

build: configure
	@$(MAKE) -C $(BUILD_DIR) $(JOBS_ARG)

# Print detailed size info of every produced artifact after a build.
# The text/data/bss breakdown comes from the toolchain's own `size` tool
# (CMAKE_SIZE, recorded in the CMake cache); if unavailable, falls back to a
# plain file-size table.
pgs-size:
	@test -d $(BUILD_DIR)/bin || exit 0
	@size_tool=$$(sed -n 's|^CMAKE_SIZE:FILEPATH=||p' $(BUILD_DIR)/CMakeCache.txt 2>/dev/null); \
	[ -x "$$size_tool" ] || size_tool=$$(command -v size 2>/dev/null); \
	echo; \
	echo "== 编译产物 =="; \
	if [ -n "$$size_tool" ]; then \
	    printf "%-26s %8s %8s %8s %9s\n" "文件" "text" "data" "bss" "文件"; \
	    printf "%-26s %8s %8s %8s %9s\n" "--------------------------" "--------" "--------" "--------" "---------"; \
	    for f in $(BUILD_DIR)/bin/pgs_* $(BUILD_DIR)/libs/pgs_core/*/libpgs_core_*.so.*; do \
	        [ -f "$$f" ] || continue; \
	        set -- $$("$$size_tool" "$$f" | tail -1); \
	        printf "%-26s %7dK %7dK %7dK %9s\n" \
	            "$$(basename "$$f")" "$$(($$1/1024))" "$$(($$2/1024))" "$$(($$3/1024))" \
	            "$$(du -h "$$f" | cut -f1)"; \
	    done; \
	    printf "%-26s %8s %8s %8s %9s\n" "--------------------------" "--------" "--------" "--------" "---------"; \
	    total=$$(du -ch $(BUILD_DIR)/bin/pgs_* $(BUILD_DIR)/libs/pgs_core/*/libpgs_core_*.so.* 2>/dev/null | tail -1 | cut -f1); \
	    printf "%-26s %9s\n" "合计(文件占用)" "$${total:-0}"; \
	else \
	    printf "%-26s %9s\n" "文件" "尺寸"; \
	    printf "%-26s %9s\n" "--------------------------" "---------"; \
	    for f in $(BUILD_DIR)/bin/pgs_* $(BUILD_DIR)/libs/pgs_core/*/libpgs_core_*.so.*; do \
	        [ -f "$$f" ] || continue; \
	        printf "%-26s %9s\n" "$$(basename "$$f")" "$$(du -h "$$f" | cut -f1)"; \
	    done; \
	    printf "%-26s %9s\n" "--------------------------" "---------"; \
	    total=$$(du -ch $(BUILD_DIR)/bin/pgs_* $(BUILD_DIR)/libs/pgs_core/*/libpgs_core_*.so.* 2>/dev/null | tail -1 | cut -f1); \
	    printf "%-26s %9s\n" "合计(文件占用)" "$${total:-0}"; \
	fi

.DEFAULT_GOAL := all

# =============================================================================
#  PC simulator: build (and run) the menu natively with LVGL's SDL2 window.
#
#    make sim          configure + build only `menu` (host gcc, no STAGING_DIR)
#    make sim-run      build, then launch it against the Buildroot rootfs copy
#                      so the real app list/icons/font are shown:
#                        PGS_SHARE_DIR=<rootfs>/usr/lib/pgs
#                        PGS_FONT_PATH=<rootfs>/usr/lib/pgs/fonts/OPPOSans-M.ttf
#
#  Override the resource root:  make sim-run PGS_SHARE_DIR=/path/to/lib/pgs
#  Any app can be simulated by passing PGS_APPS:  make sim PGS_APPS="menu setting"
# =============================================================================
SIM_BUILD_DIR ?= build-sim
DEFAULT_SIM_APPS := menu
SIM_INSTALLED_ROOT := $(CURDIR)/../sdk/buildroot/output/rockchip_rk3506_pgs/target/usr/lib/pgs
SIM_FIRST_APP := $(firstword $(or $(PGS_APPS),$(DEFAULT_SIM_APPS)))
SHARE_DIR ?= $(or $(PGS_SHARE_DIR),$(if $(wildcard $(SIM_INSTALLED_ROOT)/apps/$(SIM_FIRST_APP)/info.json),$(SIM_INSTALLED_ROOT),$(CURDIR)))
PGS_DATA_DIR ?= $(CURDIR)/.sim-run/data

# The simulator ALWAYS builds for this PC. Force the host compiler and drop
# any cross-toolchain settings inherited from the command line - notably the
# `pgs` wrapper in env.sh, which passes the Buildroot ARM gcc and STAGING_DIR
# to every invocation. Without pinning those here, `pgs sim-web` would try to
# cross-compile the SDL2 menu for ARM and die on host include paths such as
# -I/usr/include/SDL2 ("unsafe header/library path used in cross-compilation").
#
# env.sh ALSO prepends the Buildroot host/bin directory to PATH, and its
# pkg-config/sdl2-config wrappers report ARM staging paths. The PC-sim branch
# of cmake/pgs-config.cmake resolves SDL2/dbus/freetype through pkg-config,
# so a polluted PATH would bake ARM sysroot includes into the host build even
# with CC=gcc. Run the sub-make under `env` with those PATH entries stripped.
SIM_CC ?= gcc

sim:
	@_pgs_path="$$(printf '%s' "$$PATH" | tr ':' '\n' \
	    | grep -v "^$${ESCREEN_BR_OUTPUT:-/__pgs_no_such_dir__}/" \
	    | paste -sd: -)"; \
	env PATH="$${_pgs_path}" $(MAKE) BUILD_DIR=$(SIM_BUILD_DIR) \
	    PGS_APPS="$(or $(PGS_APPS),$(DEFAULT_SIM_APPS))" \
	    CC=$(SIM_CC) STAGING_DIR= all

sim-run: sim
	@BIN=$(SIM_BUILD_DIR)/bin/pgs_$(SIM_FIRST_APP); \
	if [ ! -x "$$BIN" ]; then echo "sim-run: $$BIN not built"; exit 1; fi; \
	echo "sim-run: $$BIN (PGS_SHARE_DIR=$(SHARE_DIR))"; \
	mkdir -p "$(CURDIR)/.sim-run"; \
	PGS_SHARE_DIR="$(SHARE_DIR)" PGS_DATA_DIR="$(PGS_DATA_DIR)" PGS_SIM_BIN_DIR="$(abspath $(SIM_BUILD_DIR))/bin" exec "$$BIN"

# Browser-accessible simulator (Xvfb + x11vnc + noVNC/websockify).
# First-time setup needs root once:  sudo $(CURDIR)/sim/install-sim-deps.sh
# make sim-web follows the logs in the foreground; Ctrl+C stops everything.
# Then:  ./sim/sim-web.sh [start|detach|stop|status|restart]
sim-web: sim
	@bash $(CURDIR)/sim/sim-web.sh start

sim-web-detach: sim
	@bash $(CURDIR)/sim/sim-web.sh detach

sim-stop:
	@bash $(CURDIR)/sim/sim-web.sh stop

sim-status:
	@bash $(CURDIR)/sim/sim-web.sh status

install: build
	@DESTDIR="$(DESTDIR)" $(MAKE) -C $(BUILD_DIR) install $(JOBS_ARG)

install/strip: build
	@DESTDIR="$(DESTDIR)" $(MAKE) -C $(BUILD_DIR) install/strip $(JOBS_ARG)

# Build in the image's normal core group, but stage only the named component.
# A fresh directory keeps removed resources out of each update.
bundle-%: configure
	@$(MAKE) -C "$(BUILD_DIR)" $(JOBS_ARG) pgs_$*
	@set -e; stage="$(DESTDIR)"; \
	if [ -z "$$stage" ]; then stage=$$(mktemp -d "$(abspath $(BUILD_DIR))/bundle-$*.XXXXXXXX"); fi; \
	DESTDIR="$$stage" $(CMAKE) -DCMAKE_INSTALL_COMPONENT=pgs_$* -P "$(BUILD_DIR)/cmake_install.cmake"; \
	echo "Staged pgs_$*: $$stage"

# clean           - remove the whole build directory
# clean-<app>     - remove one app's artifacts, leaving the rest of the tree
#                   (e.g. `make clean-nes`).  The build dir is a single CMake
#                   tree, so this drops that app's executable, its CMake
#                   intermediate dir and the configure stamp (forcing a
#                   reconfigure next time); other apps stay untouched.
clean:
	@rm -rf $(BUILD_DIR)
	@echo "clean: removed $(BUILD_DIR)"

define PGS_APP_CLEAN
clean-$(1):
	@if [ ! -d $(BUILD_DIR) ]; then \
	    echo "clean-$(1): nothing to clean ($(BUILD_DIR) does not exist)"; \
	 else \
	    rm -f  $(BUILD_DIR)/bin/pgs_$(1); \
	    rm -rf $(BUILD_DIR)/apps/$(1); \
	    rm -f  $(BUILD_DIR)/CMakeFiles/pgs_$(1).dir; \
	    rm -f  $(BUILD_DIR)/.pgs-configure.stamp; \
	    echo "clean-$(1): removed pgs_$(1) artifacts from $(BUILD_DIR)"; \
	 fi
endef
$(foreach app,$(APPS),$(eval $(call PGS_APP_CLEAN,$(app))))

rebuild: clean all

# ---- single-app convenience targets, e.g. `make nes` ------------------------
# Configures a tree containing only that app. To install the same subset,
# pass PGS_APPS explicitly; bundle-<app> uses the image's normal core group.
# The recipes run sequentially (.NOTPARALLEL) so combinations like
# `make nes rebuild` do not race on nested builds.
.NOTPARALLEL:
define PGS_APP_TARGET
.PHONY: $(1)
$(1):
	@$(MAKE) PGS_APPS="$(1)" all
endef
$(foreach app,$(APPS),$(eval $(call PGS_APP_TARGET,$(app))))
