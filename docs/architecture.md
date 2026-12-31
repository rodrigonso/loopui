# Architecture

## Repository layout

| Path | Contents |
|---|---|
| `loopui/` | The framework: a static library and the app entry objects |
| `harness/` | The `loopui` CLI, viewer and gallery |
| `tests/` | Unit, UI, crash and stress tests, and the `Controls` test app |
| `templates/app/` | The app `loopui new` copies |
| `skills/loopui/` | The agent skill the installer adds |
| `cmake/` | Toolchains and app-target helpers |
| `tools/` | Build wrappers, source checks, LoopShader, `loopui_arch` and the icon generator |

## Layers

Dependencies point down. `runtime/` and `renderer/` are peers and don't depend on each other.

```
apps / entry / harness / tests
             |
         automation
             |
            host
             |
             ui
          /      \
      runtime   renderer
          \      /
          platform
             |
            core
```

| Layer in `loopui/` | Contains |
|---|---|
| `core/` | Types, arenas, strings, sync, time, JSON and crash checks |
| `platform/` | One subdirectory per OS capability: a portable contract and its backends |
| `runtime/` | Context binding, event queues, tasks, HTTP and desktop requests |
| `renderer/` | Drawing, images, glyphs, fonts, icons and shaders |
| `ui/` | Layout, themes, input actions and components. `components/` sits above `ui/core` and `ui/input/`. |
| `host/` | Window, headless and offscreen hosts, the frame loop, `config.json` and the debug overlay |
| `automation/` | The engine that drives a host, its commands and server, and the hot-reload loader |

- **A lower layer never includes or calls a higher one.** Push the values it needs in through its own
  contract, such as `Windowing::SetAppearance` or a callback.
- **Only backends include OS headers:** `core/memory/`, `win32/`, `macos/`, `d3d11/`, `metal/`,
  `winhttp/`, `nsurlsession/`, `wic/`, `imageio/`, `loopui/win32.h` and `loopui/macos.h`.
  Name their files `<platform>_<module>`, such as `d3d11_text.cpp`.
- **Core code that needs the OS** becomes a capability under `platform/`.
- **Headers compile alone.** Include what each one needs; don't rely on a precompiled header.

## Pixels

Sizes are rounded once, before layout:

```text
ElementOptions (logical) -> ToPhysical in MakeElement -> layout, input, scrolling, rendering (physical)
```

- **Layout, hit testing and the renderer never round edges.** They work in whole physical pixels already, so
  repeated sizes are equal and neighbours meet.
- Text is shaped at its logical size and scaled, so lines break in the same places at every scale. Glyphs are
  rasterized at their physical size.
- The renderer snaps only animated transforms, which can fall between pixels.
- Automation converts back to logical pixels in its JSON, so scripts work at any scale.
- A component that keeps physical state between frames, such as a scroll position, rescales it with
  `Internal::TakeScaleChange` when the display scale changes.

## Source checks

The build runs `loopui_source_checks` (`tools/check/main.cpp`) and fails on:

| Code | Finding |
|---|---|
| `LOOPUI001` | A layering violation, or an OS header in portable code |
| `LOOPUI010` | STL containers or utilities in `loopui/` |
| `LOOPUI011` | Raw heap allocation |
| `LOOPUI012` | `wchar_t` or `L"..."` in portable code |
| `LOOPUI013` | C++ exceptions |
| `LOOPUI020` | `assert`, `abort`, `exit` or a trap instead of `S_FAIL_IF` |
| `LOOPUI021` | Debug prints instead of `Log` |
| `LOOPUI022` | Scaling by hand with `GetScale` in a component |
| `LOOPUI030` | `TODO` and stub markers |
| `LOOPUI031` | Banner comments and emoji |
| `LOOPUI032` | `#if 0`, or `using namespace std` in a header |
| `LOOPUI040` | A misnamed backend file |
| `LOOPUI041` | `SString_FromCStr` on a literal |

`LoopUIHeaderChecks` compiles every portable header alone. It runs when LoopUI is the top-level
project, or with `LOOPUI_BUILD_HEADER_CHECKS=ON`.

## Failing

Use a check for a programming error the code can't continue from. Return a value for anything that
can happen in a correct program, such as a missing file.

```cpp
S_FAIL_IF(index >= count);
S_FAIL_IF(!desc.Events, S("A context needs an event queue"));
S_FAIL(S("Unknown event kind"));
S_FAIL_IF_FAILED(device->CreateBuffer(&desc, nullptr, &buffer)); // Windows backends: an HRESULT
```

A failed check or a fault writes `<app>.crash.json` beside the log and one `[ERROR] Crash (...)` line.
The CLI resolves its stack and returns it as the `crash` of an `app_exited` error; see
[When the app crashes](harness.md#when-the-app-crashes). `Harness::ReadCrash` (`harness/crash.h`)
reads a report left outside the harness. A worker thread that overflows its stack leaves no report.

### Frame memory

`UI::GetArena()` memory lasts until the next frame begins. In Debug builds a pointer kept longer
faults where it is used, and the crash says so. In Release it silently reads newer data.

## Threading

One thread drives a context: the one that creates it. Other threads reach it only through its
[event queue](writing-an-app.md#hosts-and-the-context).

| Host | Threads |
|---|---|
| Window | The platform thread owns the window and posts input. A render thread runs every frame. |
| Headless | The calling thread runs frames, at most one every 4 ms. |
| Offscreen | The calling thread runs one frame per `Host::Step`. |

- A frame runs when the last one asked for another, something is posted to the queue, or a
  `UI::RequestFrameAfter` comes due.
- Frame deltas are capped at 100 ms. After an idle wait a windowed frame gets at most 16.7 ms and a
  headless one zero; the frame time still advances in full.
- `UI::GetFrameTimeUs` and `UI::GetFrameDeltaMs` follow the host's clock, which the offscreen host
  steps. `Time::GetHighResTicks` and `Time::GetLocalDateTime` are always real.
- Logging, tasks, HTTP, images and the graphics device are shared by every context in the process.
- **Shutdown** closes the context's queue, cancels services and waits for workers and parsers, then
  calls `App::Shutdown`. The log says what it is waiting for after two seconds.

## Architecture graph (`loopui_arch`)

`loopui_arch` extracts dependencies and public APIs from the compilation database with `libclang`.

```powershell
.\tools\build.ps1 -Architecture x64 -Configuration Release -Target loopui_arch
$arch = '.\build\cmake\windows-x64\tools\Release\loopui_arch.exe'
$cache = 'build\arch_cache.json'

& $arch extract --cache $cache
& $arch render html --cache $cache --out build\loopui_arch.html
& $arch render html --cache $cache --diff build\before.json --out build\loopui_diff.html
& $arch render api --cache $cache --out build\docs\api.md
& $arch query summary --cache $cache
& $arch query deps ui --cache $cache
& $arch query impact host/context --cache $cache
& $arch diff build\before.json --cache $cache
& $arch check --cache $cache
```

`query` also takes `nodes`, `api` and `cycles`.
