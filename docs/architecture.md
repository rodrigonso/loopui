# Architecture

## Repository layout

```
├── loopui/                            # Framework — compiled into the static library
│   ├── loopui.h                        #   Public umbrella header for apps (precompiled by loopui_add_app)
│   ├── pch.h                           #   Framework/test precompiled header
│   ├── layering_assertions.h           #   Compile-time OS-header leak checks used by LoopUIHeaderChecks
│   ├── core/                           #   Foundations: types, arenas, virtual memory, crash notes, strings, sync, time, JSON
│   ├── platform/                       #   OS integration — one subdirectory per capability
│   │   ├── filesystem/                 #     File access
│   │   ├── logging/                    #     Log levels, file, and platform sink
│   │   ├── crash/                      #     Crash handler, faults, and the crash report
│   │   ├── event_queue/                #     Thread-safe per-context event & callback queue
│   │   ├── input/                      #     Keys, chords, bindings and drop events
│   │   ├── clipboard/                  #     System text clipboard or per-context offscreen storage
│   │   ├── desktop/                    #     Owner-bound native dialogs and external actions
│   │   ├── resources/                  #     Packaged app files and native lookup
│   │   ├── windowing/                  #     Window contract and native message loop
│   │   ├── tasks/                      #     Asynchronous and periodic work
│   │   ├── text/                       #     Encoding and typography
│   │   ├── icons/                      #     Semantic icons and generated mappings
│   │   ├── image/                      #     Image registry + WIC/ImageIO backends
│   │   ├── http/                       #     Async HTTP API + WinHTTP/NSURLSession
│   │   └── renderer/                   #     Drawing API + d3d11/ and metal/
│   ├── ui/                             #   UI, presentation settings, themes, input actions, components
│   ├── host/                           #   Application hosts, frame loop, config.json persistence, debug overlay, entry.cpp
│   ├── win32.h                         #   Windows helpers, for backends only
│   └── macos.h                         #   macOS helpers, for backends only
├── harness/                            # Opt-in CLI harness, viewer (`loopui view`), and gallery (`loopui gallery`) — see "Harness"
├── tests/                              # Unit, UI, crash, stress, hot-reload, and component/packaging fixture (`tests/controls`)
├── cmake/                              # Toolchain and app-target helper
├── tools/                              # Build wrappers, layering check, icon generator
├── CMakeLists.txt                      # Framework and backend targets
└── CMakePresets.json                   # Windows and macOS Debug/Release presets
```

## Four layers, strictly downward

Dependencies flow strictly downward: `apps / harness / tests` → `host/` → `ui/` → `platform/` → `core/` (with root `ui/` files — grouped as `ui/core` in `loopui_arch` — and `ui/input/` strictly below `ui/components/`).

| Layer | Contains | OS dependency |
|---|---|---|
| `core/` | Pure leaf foundations everything else builds on (types, arenas, virtual memory, crash checks/notes, strings, sync, time, JSON) | Virtual memory & crash trap isolated behind `core/memory/` |
| `platform/` | One subdirectory per OS capability, each a portable contract plus its backends | Isolated to the backend directories |
| `ui/` | The immediate-mode toolkit, presentation settings, themes, actions, and components | None |
| `host/` | Window, headless, and offscreen hosts, frame loop, `config.json` persistence, debug overlay, entry point | A native entry point only |

Within `ui/components/`, primitives stay flat; controls and composites use their own
namespaces. The [composition contract](composition.md) defines which regions callers
can replace while the component retains layout and interaction behaviour.

Every capability under `platform/` keeps its contract at its own top level and its native
implementations in named backend subdirectories:

| | |
|---|---|
| **Portable** — may **not** include native OS or backend headers | All of `core/` (except `core/memory/win32|macos`), `ui/`, `host/` (except `entry.cpp`), and every capability contract directly under `platform/` |
| **Backends** — may include native APIs | `win32/` and `macos/` directories, renderer `d3d11/` and `metal/`, HTTP `winhttp/` and `nsurlsession/`, image `wic/` and `imageio/`, plus `loopui/win32.h` and `loopui/macos.h` |

Backend files are named `<platform>_<module>` after the directory they live in —
`win32_windowing.cpp`, `d3d11_text.cpp`, `winhttp_http.cpp` — so a file's backend is obvious from
its name alone, not just its path. They compile as **`LoopUIWin32`** and **`LoopUIMacOS`**,
object libraries whose objects are folded into the static library. Being separate targets lets
them carry their own precompiled headers, which is why backend translation units never include
`windows.h` themselves. `LoopUIMacOS` owns the Objective-C++ sources and enables ARC only for
that language. PCH reliance is limited to compiled target sources: backend *headers* still include
their prerequisites explicitly, because a header must compile on its own terms.

The rule has a second direction: **nothing under `platform/` may depend on `ui/` or `host/`, and
nothing under `ui/` may depend on `host/`.** A capability exists to be called by the layers above
it, so one that reads higher-layer state back could not be reimplemented for another platform
without dragging those layers along. Values a backend needs are pushed in through its own contract
— `Windowing::RefreshAppearance`, `Renderer::SetDefaultFont`, or callbacks on `Windowing::LaunchConfig` —
or passed per frame, as the clear colour is.

`host/entry.cpp` is the one file outside backend directories that touches a native header, and
deliberately: it is the program entry point, not a backend. A backend implements a portable
declaration and is called by portable code, whereas `entry.cpp` implements nothing and calls a
host itself — the only place where a native file is the caller rather than the callee.
Since the platform difference is one function signature, it is selected with `#if` instead of a
backend directory, exactly as `core/time.cpp` selects `localtime_s`/`localtime_r`.

**The build enforces this**, so it cannot decay silently:

| Check | Catches |
|---|---|
| `tools/check/main.cpp` (`loopui_source_checks`) — in the build, whenever a source or header changes | Runs both layering and AI-slop/convention checks in one native pass: portable files including platform/backend headers or `platform/` including `ui/` (`LOOPUI001`), STL containers/utilities in `loopui/` (`LOOPUI010`), raw heap allocations (`LOOPUI011`), `wchar_t`/`L"..."` in portable code (`LOOPUI012`), C++ exceptions (`LOOPUI013`), failure-path bypasses (`LOOPUI020`), stray debug prints (`LOOPUI021`), `TODO`/stub markers (`LOOPUI030`), banner/emoji clutter (`LOOPUI031`), `#if 0` dead code and `using namespace std` in headers (`LOOPUI032`), backend file naming (`LOOPUI040`), and `SString_FromCStr` on literals (`LOOPUI041`). |
| `loopui/pch_platform.h` — precompiled for `LoopUIWin32` | The same rule by construction: the backend PCH omits the UI headers, so `UI::` does not resolve in a backend even without an include. |
| `LoopUIHeaderChecks` — one generated TU per portable header | Both self-containment and transitive OS-header leakage: auto-discovers every portable header under `loopui/` (`CONFIGURE_DEPENDS`) and compiles each one *alone* with no PCH, `LOOPUI_NO_SHORT_NAMES`, and `loopui/layering_assertions.h`. Built when LoopUI is the top-level project; an app that adds LoopUI as a subdirectory opts in with `LOOPUI_BUILD_HEADER_CHECKS=ON`. |

If you hit `LOOPUI001`, either move the code into a backend directory or add the operation to the
owning portable contract. Backends and `core/compiler.h` are exempt by design. Every new portable
header under `loopui/` is picked up automatically by `LoopUIHeaderChecks` and must compile with
nothing included before it.

`core/` may not contain backend directories outside `core/memory/`. Anything else in core that
turns out to need the OS is a capability in disguise: promote it to its own subsystem under
`platform/` (as `logging/` and `crash/` were) or make it genuinely portable (as synchronization,
time and thread identity are).

## Failing

A LoopUI process has one way to fail on purpose (`S_FAIL_IF` / `S_FAIL` in `loopui/core/crash.h`),
and one crash-report writer behind it (`loopui/platform/crash/crash_internal.h`).

```cpp
S_FAIL_IF(index >= count);                                  // fails when the condition holds
S_FAIL_IF(!desc.Events, S("A context needs an event queue")); // with a reason
S_FAIL(S("Unknown event kind"));                             // unconditionally
S_FAIL_IF_FAILED(device->CreateBuffer(&desc, nullptr, &buffer)); // Windows backends: an HRESULT
```

Each records the condition's text, the file and the line, so a check with nothing more to say
needs no message. There is no other spelling: no `assert`, no bare trap, and nothing that logs
and then terminates by hand. A check is for a programming error, a state the code cannot go on
from; a thing that can happen in a correct program, such as a file that is missing, is a return
value.

A failed check, and a fault the process did not choose (a null dereference, a stack overflow, an
`abort` from the C runtime, on any thread), end the same way: a **crash report**,
`<app>.crash.json` beside the log, and one `[ERROR] Crash (...)` line in the log. The report says
what happened, where the app was, and the stack:

| Member | Contents |
|---|---|
| `kind` | `fail`, `access_violation`, `stack_overflow`, `illegal_instruction`, `arithmetic`, `abort`, `trap` or `exception` |
| `message`, `expression`, `file`, `line` | A failed check's reason, its condition and its place |
| `code`, `address`, `access` | A fault's exception code or signal, the address it touched, and whether it read, wrote or executed |
| `thread`, `threadId` | `ui` for the thread that drives the app's frames, `other` for any other |
| `frame`, `phase` | The frame the app was on and what it was doing: `initialize`, `dispatch`, `begin`, `build`, `layout`, `render`, `end` or `shutdown` |
| `element`, `parent` | During `build`, the element last made and its parent, by the ids the app gave them |
| `command` | The automation command being run, under the harness |
| `modules`, `frames` | The stack, innermost first, as addresses, and the module each lies in |

The runtime keeps the notes current as it goes (`Crash::NoteFrame`, `NotePhase`, `NoteElement`,
`NoteCommand`), each a store into static memory.

The process that writes the report is already broken, so it does as little as it can: the report
is built in static storage, with no heap, arena or lock, and the stack is written as raw
addresses. Names come later, from a process that is whole: the `loopui` CLI reads the report,
resolves the addresses against the app's debugging information, and returns the result as the
`crash` of an `app_exited` error ([harness](harness.md#when-the-app-crashes)). A report from an
app that ran outside the harness is named the same way by `Harness::ReadCrash` (`harness/crash.h`).

`Host::InitializeProcess` installs this before anything else, so every host has it. A check
that fails earlier, or in a process with no directory to write to, prints the report to standard
error. With a debugger attached, a failed check stops in the debugger after writing its report,
and a fault goes to the debugger as it always did. The main thread and a window's render thread
can report a stack overflow of their own; a worker thread that overflows dies without a report.

### Frame memory

Memory from `UI::GetArena()` lasts until the next frame begins. A pointer or an `SString` kept
past that is the easiest mistake to make with it, and by itself it does not fail: it reads
whatever the next frame allocated at the same address. Debug builds therefore guard the frame
arena (`SArena_GuardResets`): a reset gives the frame's pages back and the arena carries on in
address space it has not used, so a stale pointer faults where it is used. The crash report
says so, as `region` in the report and `memory` in the CLI's `crash`:

```json
"crash":{"kind":"access_violation","detail":"read of 0x1c8a3f50008",
  "memory":"frame memory that has been reset. Memory from UI::GetArena() ... lasts until the next frame begins: ...",
  "at":"src/app.cpp:57", ...}
```

The arena starts over at the beginning of its reservation once a quarter of it is behind, so a
pointer faults for many frames after its own, not for ever. Release builds do not guard: there a
stale pointer reads newer data, as it always did. `Crash::NoteRegion` marks any other address
range in which a fault means one thing.

## Threading

One thread drives a context: the one that creates it. The host API (`loopui/host/host.h`) and UI
frame helpers (`loopui/ui/ui.h`) act on the current context, the one most recently created or
framed. Other threads reach a context only through its event queue.

- **Window host** (`host/host.cpp`): the platform thread (`win32_windowing.cpp`,
  `macos_windowing.mm`) owns the window and its message pump, and posts input into the context's
  queue. A render thread of the host's own creates the context and runs every frame, so a modal
  resize or move loop on the platform thread never stalls drawing. A drag from another app is
  asked about on the platform thread, which answers with what the UI found in its last frame
  (`Windowing::SetDropAccepted`), waiting a moment for the frame that read the drag's latest
  move; a drop's data is read there while the OS lends it, and posted with the drop.
- **Headless host** (`host/host.cpp`): the calling thread runs frames, at most one
  every 4 ms, so chained frame requests and chatty worker wakes cannot spin a core.
- **Offscreen host** (`host/offscreen.cpp`): the caller's thread runs one frame per `Step`.

```
Wait -> Frame(time, delta, environment, target)
            |
            +-> Dispatch -> Begin -> Build -> EndFrame
                   |          |        |         |
                   |          |        |         +-> Layout, render or present, App::End
                   |          |        +-> UI::Build, then App::Build
                   |          +-> App::Begin
                   +-> Drain the context's EventQueue
```

The window and headless hosts wait between frames (`host/host.cpp`). A frame is due at once
when the last one asked for another, when something is posted to the queue, or when a frame
scheduled with `UI::RequestFrameAfter` comes due. A frame reached through an actual wait
gets zero delta, so idle time does not advance delta-driven animation; logical `now` still
advances, which lets timers and debounce deadlines expire. Deltas are clamped to 100 ms. The
completed frame's UI data stays readable until the next frame begins.

The window host reads the environment before each frame and applies the frame's output after it:
the cursor, the app bar's drag areas and whether the window's chrome is dark.

`UI::RequestNextFrame(reason)` continues rendering after the current frame, and
`UI::RequestFrameAfter()` schedules against the current logical frame time.
`Host::RequestShutdown()` asks the current context's host to stop after this frame; another
thread `Call`s it through the queue, as a window's close button does. Contexts can run one after
another or side by side on one thread, which is how tests isolate cases. Process services —
logging, tasks, HTTP, images and the renderer's device — are shared by every context.

Host clock domains are intentionally separate:

- `UI::GetFrameTimeUs()` and `UI::GetFrameDeltaMs()` are frame values used by animation, caret
  timing, editing behavior and debounce logic.
- `Time::GetHighResTicks()` remains real time for CPU/UI profiling, even if logical time is frozen.
- Events are stamped with their host's clock when posted: the real monotonic clock for the window
  and headless hosts, the stepped clock for the offscreen host.
- `Time::GetLocalDateTime()` remains the real civil clock.

## Image rendering

`UI::Image` handles layout, fit, alignment and fallback content. `Renderer::DrawImage` in
`renderer/image.cpp` prepares fractional geometry, clipping, texture coordinates and tint for
the existing quad batch. Each backend's quad shader isolates image sampling and tinting before
applying shared clip coverage.

The image system owns source bytes and pins pixels during upload. `internal/image_cache.cpp`
owns GPU textures by handle generation, including failure and device-loss handling. Backends
allocate textures and upload pixels separately, except that immutable D3D11 textures take
their initial data at allocation. Draw commands retain their texture even if the image slot
is reused before submission.

## App shaders

`renderer/shader.cpp` records [app shader](ui.md#app-shaders) graphs in draw order.
Each draw resolves dependencies once per node, scale and texture format, retaining inputs
through submission. Full linear images bind directly. Cropped, tiled or nearest images
and backdrops first draw into a separate texture, with the original target unbound.
Intermediate passes reuse exact-size surfaces after their last consumer. Pass dimensions
are relative to the destination. At scale one the final pass draws directly into the
original target. Otherwise a linear blit composites its surface with the original
clip, tint and opacity.
Native pipelines are cached by compiled shader content, not app module addresses.

`ui/ui.cpp` owns per-context surface presets and selects the style for `.SurfaceBackground()`.
`ui/effects.cpp` validates presets, resolves theme defaults and builds Frost and Liquid Glass
with the same generated bindings as app shaders, without accessing the UI context.
Liquid Glass uses the host's bounds and corner radii for
refraction and highlights. Its optional blur shares Frost's Kawase passes,
choosing the capture scale from the physical blur radius. The planner adds
passes rather than spreading samples too far apart, so thin features don't
split into displaced copies. The spacing limit grows from half a texel for
two or three passes to two-thirds for four, six or seven and one for longer chains.
At the 12-pass cap, spacing can grow further to reach the requested blur.
An opaque tint on either effect needs only a solid color pass. Otherwise Frost captures the
backdrop at quarter width and height, runs a DPI-adjusted Kawase
blur in FP16, and applies luminosity and tint in the last blur pass. A final
full-resolution pass adds screen-anchored grain when enabled.

`Chrome::Surface` uses `.SurfaceBackground()` for floating surfaces and dialogs.
It resolves the preference to a fill or shader at build time, so neither element
painting nor the rendering backends need to know the preference.

## Text rendering

LoopUI uses ClearType for text and font icons in windows, switching to grayscale antialiasing
for offscreen targets, non-unit transforms, or monitors reporting flat pixel geometry. Rendering follows the active monitor's DirectWrite gamma, contrast, ClearType
level and RGB/BGR geometry. There is intentionally no application compatibility switch or
text-antialiasing configuration API.

## Architecture graph (`loopui_arch`)

`tools/arch/` builds **`loopui_arch`**, a standalone C++20 developer tool that extracts
compiler-verified dependencies and public APIs from LoopUI's Ninja compilation database via
dynamically loaded `libclang` (no build-time LLVM dependency).

```powershell
# Build the tool
.\tools\build.ps1 -Architecture x64 -Configuration Release -Target loopui_arch

# 1. Extract an AST cache (explicit cache file, reusable across commands)
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe extract --cache build\arch_cache.json

# 2. Render an interactive HTML diagram or API reference Markdown from the cache
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe render html --cache build\arch_cache.json --out build\loopui_arch.html
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe render html --cache build\after.json --diff build\before.json --out build\loopui_diff.html
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe render api --cache build\arch_cache.json --out build\docs\api.md

# 3. Query, diff, or check rules as structured JSON (for agents and CI)
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe query summary --cache build\arch_cache.json
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe query deps ui --cache build\arch_cache.json
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe query impact host/context --cache build\arch_cache.json
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe diff build\before.json --cache build\after.json
.\build\cmake\windows-x64\tools\Release\loopui_arch.exe check --cache build\arch_cache.json
```

The interactive HTML diagram loads `elkjs@0.9.3` from jsDelivr with a pinned SHA-384 subresource
integrity hash and embeds all graph data inline.

