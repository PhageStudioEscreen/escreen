# PhageStudio EScreen

[![CI Build](https://github.com/PhageStudioEscreen/escreen/actions/workflows/cibuild.yml/badge.svg?branch=master)](https://github.com/PhageStudioEscreen/escreen/actions/workflows/cibuild.yml) · [CI and releases (Chinese)](docs/ci.md)

[中文](README.md)

A multi-process embedded UI system based on [LVGL](https://github.com/lvgl/lvgl) v9,
targeting the Rockchip RK3506 platform (Buildroot rootfs, DRM/KMS display).

A single `pgs_menu` desktop process owns the app list and launching; every app runs
as an independent process. Processes coordinate foreground/background switching over
the session D-Bus. Shared code (LVGL + common modules) is grouped automatically by
LVGL configuration and built into shared libraries reused across apps.

Each application, including the launcher, installs under `/usr/lib/pgs/apps/<id>/`.
Settings and saves live separately under `/userdata/pgs/apps/<id>/`. See the
[build and migration guide](docs/build.md) before upgrading an existing image.

The [release guide](docs/packages.md) covers signed multi-source catalogs, `.pgsapp` and `.pgslib` packages, offline installation and rollback.

## Features

- **Multi-process architecture**: a crashing app never takes the desktop down; each
  app can be built, installed and replaced independently
- **D-Bus coordination**: an app's name is its D-Bus service name `com.pgsapp.<id>`;
  foreground/background switching and key-focus handover are handled via D-Bus calls
- **Shared core library**: apps pin a release and LVGL profile; shared libraries coexist
  in `/usr/lib/pgs/libs/pgs_core/<version>/`
- **Key / touch / mouse input**: DRM input devices (libinput + xkbcommon keyboard
  mapping)
- **App metadata**: `info.json` carries localized names and icons, scanned by the
  desktop to build the app list
- **Quick start**: copy `apps/template` to start a new app (see
  [docs/new-app.md](docs/new-app.md))

## Layout

```
escreen/
├── apps/               # applications (each subdirectory is one executable)
│   ├── template/       #   template for new apps
│   ├── menu/           #   desktop launcher (scans info.json for the app list)
│   ├── keyboard/  setting/  helloworld/
│   ├── flappybird/  sushi/               # games
│   ├── nes/            #   NES emulator
│   └── benchmark/      #   LVGL performance test
├── modules/            # common modules (D-Bus, backlist panel, PNG bridge, ring buffer)
├── utils/              # LVGL bootstrap, transitions, shared fonts, cursor icon
├── cmake/              # build framework (cmake-ext.cmake helpers + pgs-config.cmake)
├── lvgl/               # LVGL v9 (git submodule)
├── xkb/                # X11 keyboard layout data (installed to /usr/share/X11)
├── CMakeLists.txt      # top level: app selection, config grouping, core assembly
├── Makefile            # thin wrapper: make → cmake
└── env.sh              # cross-build environment (source it for `pgs`)
```

## Build

Cross-build environment (recommended): `source` the `env.sh` at the repo root.
It expects **this repo and the Rockchip SDK as sibling directories**
(`<root>/escreen/` + `<root>/sdk/`) and locates the Buildroot toolchain inside
the SDK automatically:

```sh
source env.sh     # sets ESCREEN_* variables and provides the `pgs` wrapper

pgs                                          # full cross build (default apps)
pgs nes                                      # single app only
pgs rebuild                                  # clean + rebuild
pgs install DESTDIR=$ESCREEN_BR_OUTPUT/target  # install into the target
```

env.sh can also be skipped by passing the toolchain variables manually
(giving `STAGING_DIR` pointing at the Buildroot staging switches to cross
mode automatically):

```sh
make CC=<cross-gcc> STAGING_DIR=<sysroot> PREFIX=/usr
make install DESTDIR=<rootfs>
```

Full build instructions (Buildroot package integration, standalone per-app
builds, app subsets) live in [docs/build.md](docs/build.md).

## Documentation

| Document | Contents |
|---|---|
| [docs/architecture.md](docs/architecture.md) | Multi-process architecture, D-Bus protocol, core-library grouping |
| [docs/build.md](docs/build.md) | Build system in detail, common commands |
| [docs/new-app.md](docs/new-app.md) | Creating a new app from the template |
| [docs/apps.md](docs/apps.md) | Overview of the bundled apps |

## License

Project code: see [LICENSE](LICENSE). The `lvgl/` submodule is MIT-licensed under
its own terms.