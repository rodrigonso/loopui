# LoopUI

A desktop app framework for Windows and macOS. Direct3D 11 / DirectWrite and Metal / Core Text
renderers, an arena-based memory model, an immediate-mode UI toolkit, and native async HTTP.
It ships as one static library: `LoopUI.lib` on Windows, `libLoopUI.a` on macOS.

You write an app by implementing six functions and linking LoopUI. The framework owns the
native entry point, the window, the render loop and the engine; your code provides configuration
and per-frame UI.

## Quick start

Clone the repository and build the included Gallery:

```powershell
git clone https://github.com/rodrigonso/loopui.git
cd loopui
.\tools\build.ps1 -Architecture x64 -Configuration Debug
.\build\cmake\windows-x64\examples\Gallery\Debug\Gallery.exe
```

On an Apple Silicon Mac with the Xcode toolchain, CMake 3.25+ and Ninja:

```sh
./tools/build.sh Debug
open build/cmake/macos-arm64/examples/Gallery/Debug/Gallery.app
```

`examples/Gallery` is the reference consumer: it implements `App::`, packages an icon and an
image, and shows every component in each of its states under the theme, accent and size picked
at its top. [Project layout](docs/writing-an-app.md#project-layout) describes how to lay out a
larger app.

## Starting an app

With LoopUI built, `loopui new` makes a new app next to it, builds it and runs its tests:

```powershell
.\build\cmake\windows-x64\harness\Debug\loopui.exe new MyApp --path ..\MyApp
```

The app is a git repository with this checkout's commit pinned as the submodule
`extern/loopui`, a small counter in `src/app.cpp`, its tests in `tests/`, build scripts, CI and an
`AGENTS.md` that shows an agent how to drive it. See [Making an app](docs/harness.md#making-an-app).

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

Declare it in CMake. The helper supplies the entry point, the precompiled header, platform app
metadata and the backend libraries:

```cmake
add_subdirectory(extern/loopui)
loopui_add_app(MyApp SOURCES src/app.cpp)
```

[Writing an app](docs/writing-an-app.md) covers the frame lifecycle, hosts, every CMake option
and the recommended project layout. [Services](docs/services.md) covers HTTP, background tasks,
JSON, files, settings and logging.

## Building

Windows builds with standalone LLVM (`clang-cl`, `lld-link`), CMake 3.25+, Ninja and the Windows
SDK, with no developer shell or MSBuild; `tools/build.ps1` finds the tools. macOS builds on Apple
Silicon with AppleClang through `tools/build.sh`. Pass `-Test` (or `--test`) to run the tests
after building. Requirements, presets, build verification and releases are in
[Building](docs/building.md).

## Driving an app from the command line

Apps declared with `HARNESS` can be launched and driven by the `loopui` CLI, so an agent or a
script can query UI state, send real input, step frames, assert on the result and count the work
the app did:

```powershell
$loopui = '.\build\cmake\windows-x64\harness\Debug\loopui.exe'
& $loopui start Gallery
& $loopui type field "Typed by an agent"
& $loopui assert field.value == "Typed by an agent"
& $loopui stop
```

See [Harness](docs/harness.md) for every command.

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
| [Contributing](docs/contributing.md) | Tests and code conventions |

## License

LoopUI is licensed under the [Apache License 2.0](LICENSE).
