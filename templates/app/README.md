# __APP_NAME__

A desktop app for Windows and macOS, built on [LoopUI](https://github.com/rodrigonso/loopui).

## Set up

Install the `loopui` CLI version pinned in `loopui.json`, then run `loopui doctor` to check your tools.

- **Windows:** `& ([scriptblock]::Create((irm https://raw.githubusercontent.com/rodrigonso/loopui/master/tools/install.ps1))) -Version (Get-Content -Raw loopui.json | ConvertFrom-Json).sdk.version`
- **macOS:** `curl -fsSL https://raw.githubusercontent.com/rodrigonso/loopui/master/tools/install.sh | sh -s -- --version "$(plutil -extract sdk.version raw loopui.json)"`

You also need CMake 3.25+ and Ninja, with LLVM and the Windows SDK on Windows, or Xcode on an Apple
Silicon Mac.

## Build, run and test

```sh
loopui build
loopui test
```

- **Windows:** `.\build\cmake\windows-x64\Debug\__APP_NAME__.exe`
- **macOS:** `open build/cmake/macos-arm64/Debug/__APP_NAME__.app`

The app is in `src/app.cpp` and its tests are in `tests/`. `loopui --help` lists the other commands, and
`loopui docs` reads LoopUI's documentation.

## Update LoopUI

```sh
loopui sdk upgrade
loopui test
```
