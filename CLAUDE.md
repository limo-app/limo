# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

Limo is a Qt5/C++23 mod manager for Linux games, with NexusMods API, LOOT, FOMOD, OpenMW and Baldur's Gate 3 support.

## Build & test

```sh
# libunrar must be built into ./unrar first (git-ignored):
git clone https://github.com/aawc/unrar.git && make -C unrar lib

cmake -DCMAKE_BUILD_TYPE=Release -S . -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build                     # all tests
./build/tests/tests "[deployer]"           # one Catch2 tag
./build/tests/tests "Mods are being deployed"   # one test case by name
./run-limo.sh                              # runs build/Limo with LD_LIBRARY_PATH=~/local/lib (local libloot)
./install-desktop-entry.sh                 # adds the local build (desktop entry + icon) to the user's app menu
doxygen src/lmm_Doxyfile                   # docs
```

- Dependencies: Qt5 (Widgets, Svg, Network), jsoncpp, libarchive, pugixml, OpenSSL, cpr, libloot, lz4, zstd, zlib; Catch2 v3 for tests. A Nix dev shell is available via `flake.nix` (`.envrc` uses direnv).
- CMake options: `IS_FLATPAK`, `USE_SYSTEM_LIBUNRAR`, `LIMO_INSTALL_PREFIX` (default `/usr/local`), plus `LIBUNRAR_*`/`LIBLOOT_*` path overrides.
- **Source files are listed explicitly** in `CMakeLists.txt` (`CORE_SOURCES` for `src/core`, `PROJECT_SOURCES` for `src/ui`) and in `tests/CMakeLists.txt` (`TEST_SOURCES`). New files have to be added there.
- `src/core/consts.h` is generated from `consts.h.in` (it holds the version and install prefix); edit the `.in` file. The app version comes from `project(Limo VERSION ...)` in `CMakeLists.txt`.

## Architecture

**Core (`src/core`)** has no Qt dependency. It is built as the `core` OBJECT library, which both the `Limo` executable and the `tests` executable link.

- `ModdedApplication` holds everything for one game: the installed mods (in the *staging directory*), deployers, profiles, manual/auto tags, tools and backups. Its state lives in `lmm_mods.json` in the staging dir.
- `Deployer` is the base class: it links or copies enabled mods from staging into a *target directory* using a per-profile load order (lower in the load order wins conflicts), and backs up overwritten target files (`.lmmbak`, tracked via `.lmmfiles`). Subclasses override the virtual hooks (`deploy`, `getLoadorder`, `supports*()`, `getModActions`, ...):
  - `CaseMatchingDeployer`: renames mod files to match case-mismatched target files.
  - `ReverseDeployer`: moves unmanaged files out of the target and links them back in.
  - `PluginDeployer` → `LootDeployer` (→ `OpenMwPluginDeployer`), `OpenMwArchiveDeployer`, `Bg3Deployer`: "autonomous" deployers that manage plugin files and load order themselves, not mods from staging.
  - Register a new deployer type in `DeployerFactory` (name constant, `DEPLOYER_TYPES`, `DEPLOYER_DESCRIPTIONS`, `AUTONOMOUS_DEPLOYERS`, `makeDeployer`).
- `Installer` extracts archives (libarchive + libunrar) into staging. Its types are `Simple Installer` and `Fomod Installer`; the latter uses `fomod/FomodInstaller` plus a UI dialog. Root-level detection decides which archive subdirectory becomes the mod root.
- Other subsystems: `nexus/` (NexusMods API over cpr), `BackupManager`/`BackupTarget`, `AutoTag`/`TagConditionNode` (wildcard/condition-expression tagging), `cryptography` (encrypted API key storage), `lspak*`/`bg3pak*` (BG3 .pak parsing), `ProgressNode` (hierarchical progress reporting).

**UI (`src/ui`)** is Qt Widgets with `.ui` forms (AUTOUIC/AUTOMOC/AUTORCC are on).

- `ApplicationManager` is a `QObject` that owns all `ModdedApplication`s (state in `~/.local/share/linux_mod_manager/lmm_apps.json`). `MainWindow` moves it to a **worker thread**. All interaction goes through signals and slots with `Qt::QueuedConnection`: requests are slots, results come back as signals rather than return values. Exceptions from core are caught by its wrapper and sent back as error signals. Only one instance may exist.
- `IpcServer`/`IpcClient` enforce a single running instance and forward `nxm://` URLs (NexusMods "download with mod manager") from a second launch to the running one.
- `main.cpp` also has headless CLI modes: `--list` and `--deploy <app> --profile <id>`.
- Steam game presets live in `steam_app_configs/<STEAM_APP_ID>.json` (deployers + auto tags). They are installed to `<prefix>/share/limo/`, and a local `./steam_app_configs` is used as a fallback when the app isn't a flatpak.

## Tests

- Catch2 v3 tests are in `tests/`; each file uses a tag such as `[deployer]`, `[loot]`, `[fomod]`, `[installer]`, `[app]`.
- Tests run against fixture trees in `tests/data` (path baked in via `test_utils.h.in` → `BASE_PATH`) and **modify them in place**. `resetAppDir()`/`resetStagingDir()` restore `data/app` and `data/staging` from `data/source/...`. Check `git status tests/data` after a test run and don't commit stray changes.

## Conventions

- Style: 2-space indent, braces on their own line, `snake_case` variables with a trailing `_` for members, `camelCase` methods, Doxygen `/*! \brief ... */` comments on every declaration in headers.
- Releases touch several files together: `project(... VERSION)` in `CMakeLists.txt`, `install_files/changelogs.json` (shown in the in-app changelog dialog; change `type`: 0 = feature, 1 = change, 2 = fix), and the `<release>` entries in `flatpak/io.github.limo_app.limo.metainfo.xml`.
