<div align="center">

# LoopUI

**An agent-first desktop UI framework for Windows and macOS, in C++.**

[![Build](https://github.com/rodrigonso/loopui/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/rodrigonso/loopui/actions/workflows/build.yml)
[![License: Apache 2.0](https://img.shields.io/badge/license-Apache%202.0-blue.svg)](LICENSE)
![Platforms: Windows | macOS](https://img.shields.io/badge/platforms-Windows%20%7C%20macOS-lightgrey.svg)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C.svg)

</div>

> [!NOTE]
> LoopUI is pre-1.0, and minor releases can change APIs. Screen readers and IME composition aren't
> supported yet.

- **Native.** Direct3D 11 and DirectWrite on Windows, Metal and Core Text on macOS. No web view.
- **Familiar.** Immediate-mode C++ with CSS's flexbox names and defaults.
- **Complete.** Text editors, menus, dialogs, tables, trees and million-row lists, with themes, motion and
  Glass. HTTP, tasks, JSON, files and settings are built in.
- **Agent-drivable.** The `loopui` CLI builds an app, runs it offscreen, sends real input and checks the
  result. The same commands are its tests.

## Quick start

On Windows:

```powershell
irm https://raw.githubusercontent.com/rodrigonso/loopui/master/tools/install.ps1 | iex
```

On macOS:

```sh
curl -fsSL https://raw.githubusercontent.com/rodrigonso/loopui/master/tools/install.sh | sh
```

Then:

```sh
loopui doctor
loopui new MyApp
cd MyApp
loopui start
```

`loopui doctor` checks the tools you need: CMake 3.25+ and Ninja, with LLVM and the Windows SDK on Windows
10 or 11 (x64 or ARM64), or Xcode on macOS 14+ (Apple Silicon).

The installer also adds a [`loopui` skill](skills/loopui/SKILL.md) that teaches coding agents to build,
drive and test LoopUI apps.

## An app

```cpp
void App::Build()
{
    UI::AppBar::Build(S("app_bar"), SString_Literal(UI::GetArena(), S("MyApp")));
    UI::Text(S("greeting"), SString_Literal(UI::GetArena(), S("Hello!")));
}
```

And a test for it, run by `loopui test`:

```text
test "the app says hello"
assert greeting text == Hello!
```

## Documentation

Installed with the SDK too: run `loopui docs`.

| Task | Guides |
|---|---|
| Build an app | [Writing an app](docs/writing-an-app.md) · [CLI and tests](docs/harness.md) · [Services](docs/services.md) · [Language and memory](docs/language-and-memory.md) |
| Build a UI | [Components](docs/ui.md) · [Coming from CSS](docs/css.md) · [Styling](docs/styling.md) · [Input](docs/input.md) |
| Work on LoopUI | [Building](docs/building.md) · [Contributing](docs/contributing.md) · [Architecture](docs/architecture.md) · [Composition](docs/composition.md) |

See the [changelog](CHANGELOG.md) for releases. LoopUI is licensed under the
[Apache License 2.0](LICENSE).
