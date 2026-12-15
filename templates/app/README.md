# __APP_NAME__

A desktop app for Windows and macOS, built on [LoopUI](https://github.com/rodrigonso/loopui).

## Requirements

- The `loopui` CLI (`loopui doctor` checks your toolchain):
  - **Windows:** `irm https://raw.githubusercontent.com/rodrigonso/loopui/master/tools/install.ps1 | iex`
  - **macOS:** `curl -fsSL https://raw.githubusercontent.com/rodrigonso/loopui/master/tools/install.sh | sh`
- Rust 1.87+ and Cargo on `PATH` for shader compilation.
- **Windows:** LLVM (`clang-cl`, `lld-link`), CMake 3.25+, Ninja and the Windows SDK.
- **macOS:** Apple Silicon with the Xcode toolchain, CMake 3.25+ and Ninja.

## Build and run

```sh
loopui build                            # --config Release, --arch arm64
```

- Windows: `.\build\cmake\windows-x64\Debug\__APP_NAME__.exe`
- macOS: `open build/cmake/macos-arm64/Debug/__APP_NAME__.app`

## Test

The tests in `tests/` drive the app the way a person would: each runs in a fresh app with fresh
data. `loopui` installs the pinned SDK from `loopui.json` automatically on first build:

```sh
loopui test
```

[AGENTS.md](AGENTS.md) shows how to drive the app from the command line, and `loopui docs` reads
the pinned SDK's documentation.

## Layout

| Path | |
|---|---|
| `loopui.json` | App name and pinned LoopUI SDK version + SHA-256 |
| `src/app.cpp` | The app: its `App::` lifecycle and UI |
| `src/app.ico`, `src/app.icns` | Windows and macOS app icons |
| `tests/*.test` | End-to-end tests, run by `loopui test` |
| `CMakeLists.txt` | The app's target, declared with `loopui_add_app` |
| `AGENTS.md` | How an agent builds, drives and tests the app |

## Update LoopUI

Move `loopui.json` to the newest LoopUI release (or a named one), rebuild and run the tests:

```sh
loopui sdk upgrade                      # or: loopui sdk upgrade 0.2.0
loopui test
git commit -am "Upgrade LoopUI"
```

## Continuous integration

`.github/workflows/build.yml` installs the `loopui` CLI and runs `loopui test` on Windows and macOS.
