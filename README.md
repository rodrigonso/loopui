<div align="center">

# LoopUI

**An agent-first desktop UI framework for Windows and macOS, in C++.**

Native GPU rendering, arena memory and an immediate-mode toolkit, shipped as one static library,
with a command-line harness that lets an agent or a script build, drive and test your app.

[![Build](https://github.com/rodrigonso/loopui/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/rodrigonso/loopui/actions/workflows/build.yml)
[![License: Apache 2.0](https://img.shields.io/badge/license-Apache%202.0-blue.svg)](LICENSE)
![Platforms: Windows | macOS](https://img.shields.io/badge/platforms-Windows%20%7C%20macOS-lightgrey.svg)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C.svg)

[Quick start](#quick-start) · [Documentation](#documentation) · [Gallery](examples/Gallery) · [Harness](docs/harness.md) · [Contributing](docs/contributing.md)

</div>

> [!NOTE]
> LoopUI is pre-1.0 and under active development. Minor releases can change APIs; each release's
> changes are in the [changelog](CHANGELOG.md). Apps pin a release and move with
> [`loopui upgrade`](docs/harness.md#upgrading-loopui). Native screen-reader accessibility and
> IME/preedit composition are not yet implemented.

## Why LoopUI

- **Native, no web view.** Direct3D 11 and DirectWrite on Windows, Metal and Core Text on macOS.
  Text, icons and images use each platform's own stack.
- **One static library.** `LoopUI.lib` or `libLoopUI.a`. The framework owns the entry point,
  window, render loop and engine; your app implements six functions.
- **Immediate-mode UI with flexbox layout.** Build the UI each frame from plain C++ calls, laid
  out with CSS's flexbox names, defaults and edge orders.
- **Components that cover a real app.** Buttons, text fields and editors, menus, dialogs and
  sheets, tabs, lists, tables and trees of up to a million rows, pickers, toasts, split views and
  more, with light and dark themes, accents, motion and frosted layers.
- **Built-in services.** Async HTTP (WinHTTP and NSURLSession), background tasks, JSON, files,
  settings and logging.
- **Predictable memory.** Arena allocation throughout, with frame arenas for per-frame work.
- **Agent-drivable.** The `loopui` CLI builds an app, starts it offscreen, sends real input,
  steps virtual time, queries the UI tree, asserts on state, takes screenshots and counts the work
  each frame did. The same commands become `.test` files that run in CI.
- **Crash reports that point at your code.** Faults and failed checks report the line of your
  app, the phase and element it was building, and the command that led there.

## Requirements

| Platform | Toolchain | Targets |
|---|---|---|
| Windows 10/11 | CMake 3.25+, Ninja, standalone LLVM (`clang-cl`, `lld-link`), Windows SDK | x64, ARM64 |
| macOS 14+ | CMake 3.25+, Ninja, Xcode (AppleClang) | Apple Silicon |

No Visual Studio developer shell or MSBuild is needed on Windows: `tools/build.ps1` finds the
tools. See [Building](docs/building.md) for details.

## Quick start

Install the `loopui` CLI and SDK, then create and run your first app:

```powershell
irm https://raw.githubusercontent.com/rodrigonso/loopui/master/tools/install.ps1 | iex
loopui doctor
loopui new MyApp
cd MyApp
loopui dev
```

```sh
curl -fsSL https://raw.githubusercontent.com/rodrigonso/loopui/master/tools/install.sh | sh
loopui doctor
loopui new MyApp
cd MyApp
loopui dev
```

`loopui new` creates a minimal app repository with `loopui.json` pinning the SDK version and
SHA-256, `src/app.cpp`, `tests/app.test`, CI and an `AGENTS.md`, then builds it and runs its tests.

To build the framework and run the Gallery from source:

```powershell
git clone https://github.com/rodrigonso/loopui.git
cd loopui
.\tools\build.ps1 -Architecture x64 -Configuration Debug -Test
.\build\cmake\windows-x64\examples\Gallery\Debug\Gallery.exe
```

```sh
./tools/build.sh Debug --test
open build/cmake/macos-arm64/examples/Gallery/Debug/Gallery.app
```

## A minimal app

Implement the `App::` namespace from `loopui/runtime/app.h`:

```cpp
#include "loopui/pch.h"
#include "loopui/runtime/app.h"
#include "loopui/ui/components/app_bar.h"
#include "loopui/ui/components/text/text.h"

void App::Configure(Runtime::Config& config)
{
    config.AppName = S("MyApp");
}

void App::Build()
{
    UI::AppBar(S("app_bar"), SString_Literal(UI::GetArena(), S("MyApp")));
    UI::Text(S("greeting"), SString_Literal(UI::GetArena(), S("Hello!")));
}

void App::Initialize(SArena*, SArena*, const SChar*) {}
void App::Begin() {}
void App::End() {}
void App::Shutdown() {}
```

Declare it in CMake. `loopui build` points `find_package(LoopUI)` at the SDK pinned in
`loopui.json`, and the helper supplies the entry point, precompiled header, platform app metadata,
CTest registration and backend libraries:

```cmake
find_package(LoopUI REQUIRED)
loopui_add_app(MyApp HARNESS TESTS SOURCES src/app.cpp)
```

[Writing an app](docs/writing-an-app.md) covers the frame lifecycle, hosts, every CMake option
and the recommended project layout.

## Driving an app from the command line

Apps declared with `HARNESS` can be launched and driven by the `loopui` CLI. Release builds leave
the harness out, so shipped apps don't carry it, unless
[you opt in](docs/harness.md#release-builds):

```powershell
$loopui = '.\build\cmake\windows-x64\harness\Debug\loopui.exe'
& $loopui start Gallery
& $loopui type field "Typed by an agent"
& $loopui assert field.value == "Typed by an agent"
& $loopui screenshot
& $loopui stop
```

Leave a check behind as a regression test in the app's `tests` directory and run it with
`loopui test`:

```text
test "the slider starts at 40"
click --name Inputs --wait
assert volume_slider.value == 40
```

See [Harness](docs/harness.md) for every command, and [AGENTS.md](AGENTS.md) for the workflow
an agent follows.

## Documentation

| Guide | Covers |
|---|---|
| [Building](docs/building.md) | Toolchains, requirements, presets, build verification, releases |
| [Writing an app](docs/writing-an-app.md) | The `App::` contract, hosts and the runtime context, CMake, project layout |
| [Language and memory](docs/language-and-memory.md) | Strings, arenas, naming |
| [Services](docs/services.md) | HTTP, background tasks, JSON, files, settings, logging, strings and arrays |
| [Coming from CSS](docs/css.md) | Flexbox and style options mapped from CSS, and where LoopUI differs |
| [Building UI](docs/ui.md) | Components, element identity and state, the box model, scrollbars, images |
| [Input](docs/input.md) | Wheel routing, keyboard focus, actions and hotkeys |
| [Components](docs/components.md) | Inputs, overlays, layout, feedback and pickers: what each one does and how to call it |
| [Styling](docs/styling.md) | Control metrics, component chrome, icons and typography, themes, motion, frosted layers |
| [Design language](docs/design.md) | The rules behind colour, shape, spacing, type and motion |
| [Harness](docs/harness.md) | The `loopui` CLI: commands, targets, output, and how it drives an app |
| [Recipes](docs/recipes.md) | Short examples: text, rows, buttons, editors, the AppBar, dialogs, menus |
| [Architecture](docs/architecture.md) | Repository layout, layering, threading, text rendering |

## Contributing

Issues and pull requests are welcome. [Contributing](docs/contributing.md) describes the tests
and code conventions; run `tools/build.ps1 -Test` (or `tools/build.sh --test`) before sending a
change.

## License

LoopUI is licensed under the [Apache License 2.0](LICENSE).
