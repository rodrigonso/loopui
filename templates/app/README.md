# __APP_NAME__

A desktop app for Windows and macOS, built on [LoopUI](extern/loopui/README.md).

## Requirements

- **Windows:** LLVM (`clang-cl`, `lld-link`), CMake 3.25+, Ninja and the Windows SDK. See
  [LoopUI's build guide](extern/loopui/docs/building.md).
- **macOS:** Apple Silicon with the Xcode toolchain, CMake 3.25+ and Ninja.

After cloning, fetch LoopUI:

```sh
git submodule update --init
```

## Build and run

```powershell
.\tools\build.ps1                     # -Architecture ARM64, -Configuration Release
.\build\cmake\windows-x64\Debug\__APP_NAME__.exe
```

```sh
./tools/build.sh                      # Release
open build/cmake/macos-arm64/Debug/__APP_NAME__.app
```

## Test

The tests in `tests/` drive the app the way a person would: each runs in a fresh app with fresh
data. Build and run them with `.\tools\build.ps1 -Test` or `./tools/build.sh --test`, or with the
`loopui` CLI the build makes:

```powershell
.\build\cmake\windows-x64\harness\Debug\loopui.exe test __APP_NAME__
```

[AGENTS.md](AGENTS.md) shows how to drive the app from the command line.

## Layout

| Path | |
|---|---|
| `src/app.cpp` | The app: its `App::` lifecycle and UI |
| `tests/*.test` | End-to-end tests, run by `loopui test` |
| `CMakeLists.txt` | The app's target, declared with `loopui_add_app` |
| `CMakePresets.json` | Windows x64 and ARM64 and macOS arm64 presets, matching LoopUI's toolchain |
| `tools/build.ps1`, `tools/build.sh` | Build through LoopUI's build scripts |
| `AGENTS.md` | How an agent builds, drives and tests the app |
| `extern/loopui` | LoopUI, pinned to a commit (a release, normally) and following its `stable` branch |

[Writing an app](extern/loopui/docs/writing-an-app.md) covers the `App::` lifecycle, every
`loopui_add_app` option and how to lay out a larger app.

## Update LoopUI

Move LoopUI to its newest release, or a named one, with the app's `loopui` CLI, then rebuild and
run the tests:

```powershell
.\build\cmake\windows-x64\harness\Debug\loopui.exe upgrade       # or: upgrade 0.2.0
.\tools\build.ps1 -Test
git commit -am "Upgrade LoopUI"
```

LoopUI's [changelog](extern/loopui/CHANGELOG.md) lists what each release changed. Dependabot
(`.github/dependabot.yml`) also opens a pull request for each new release.

## Continuous integration

`.github/workflows/build.yml` builds the app and runs its tests on Windows and macOS.
