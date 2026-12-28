# Writing an app

`loopui new MyApp` makes a working app; see [Making an app](harness.md#making-an-app). LoopUI supplies
the entry point, window and render loop. Your app implements the `App::` functions.

## The `App::` contract

```cpp
#include "loopui/loopui.h"

void App::Configure(Host::Config& config)
{
    config.AppName = S("MyApp");
    config.Automation = Host::AutomationMode::Launch;
}

void App::Build()
{
    UI::AppBar::Build(S("app_bar"), SString_Literal(UI::GetArena(), S("MyApp")));
    UI::Text(S("greeting"), SString_Literal(UI::GetArena(), S("Hello!")));
}

void App::Initialize(SArena*, SArena*, const SChar*) {}
void App::Begin() {}
void App::End() {}
void App::Shutdown() {}
```

| Function | Runs | Use it to |
|---|---|---|
| `Configure(config)` | Once, on the main thread, before anything exists | Set the app name, themes and automation |
| `Initialize(permanentArena, frameArena, appDataDirectory)` | Once, before the first frame | Load settings, fonts and state |
| `Begin()` | Each frame, before any UI | Change app state; the whole frame sees it |
| `Build()` | Each frame | Build the UI and read widget results |
| `End()` | Each frame, after layout and render | Read the finished frame: `UI::GetRootElement`, `UI::FindChild`, `UI::CaptureFrame` |
| `Shutdown()` | Once, after the last frame | Release what the app owns |

- All but `Configure` run on the context's frame thread, which in a window is not the main thread.
- `UI::Input::Use` works in `Begin` and `Build`.
- Put temporary strings in `UI::GetArena()`, which resets every frame, and anything that lives longer
  in the permanent arena. See [Memory](language-and-memory.md#memory).
- `appDataDirectory` comes from `AppName`, or from `config.AppDataDirectory` when set. `config.json`
  and the logs live there too.

## Hosts and the context

A host creates a `Host::Context`, which owns the app's UI tree, theme, settings, input and arenas, and
runs its frames.

| Host | Runs the app |
|---|---|
| `Host::RunWindow` | In a native window |
| `Host::RunHeadless` | With no window or UI. Frames call only `Begin`. Used by apps declared `HEADLESS`. |
| `Host::CreateOffscreen` (`host/host_internal.h`) | In a texture, on a clock the caller steps. Used by the harness and tests. |

To hand work back from your own thread, capture `EventQueue::Current()` on the frame thread and call
`EventQueue::Call(queue, fn, data)` from any thread. `fn(data)` runs in the next frame, before
`App::Begin`. Calls still waiting when the context closes are dropped. Join your own workers in
`App::Shutdown`, and don't use `Call` there. `Tasks` and `Http` [do this for you](services.md).

`Host::SetAppData(pointer)` and `Host::GetAppData<T>()` keep one pointer on the current context, on
the frame thread. `Host::GetNativeWindowHandle()` returns the `HWND` or `NSWindow*`, or null
without a window.

To confirm before closing, set `config.CloseRequested`, then call `Host::RequestShutdown()` to quit.

## Adding LoopUI to your build

```cmake
find_package(LoopUI REQUIRED)

loopui_add_app(MyApp
    TESTS
    SOURCES src/app.cpp
    WINDOWS_ICON src/app.ico
    WINDOWS_MANIFEST src/app.manifest
    MACOS_ICON src/app.icns
    MACOS_BUNDLE_IDENTIFIER dev.example.MyApp
    RESOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/src/assets"
    RESOURCES logo.png data/defaults.json)
```

`loopui build` finds the SDK pinned in `loopui.json`. Set `LOOPUI_SDK_DIR` to use a local checkout, or
pass `-DLoopUI_DIR=<sdk>/cmake` when running CMake yourself.

| Argument | Effect |
|---|---|
| `TESTS` | Registers `tests/*.test` with CTest |
| `HEADLESS` | No window, renderer or UI. Can't be combined with `TESTS`. |
| `RESOURCES` | Packages files, named at runtime by their path under `RESOURCE_ROOT` |
| `WINDOWS_MANIFEST` | Replaces the framework's manifest. Start from `cmake/windows/LoopUIApp.manifest`; `dpiAwareness` and `supportedOS` are required. |
| `MACOS_BUNDLE_IDENTIFIER` | Defaults to `dev.loopui.<target>` |

`loopui_add_test(Target SOURCES ...)` builds a C++ test linked to `LoopUI::Harness`.

Warnings are errors. Mark noisy third-party include directories `SYSTEM`, or configure with
`-DLOOPUI_WARNINGS_AS_ERRORS=OFF`.

## Automation

Set `config.Automation` in `App::Configure`. It applies to every configuration.

| `Host::AutomationMode` | Offscreen (`loopui start`, `test`) | Live window |
|---|---|---|
| `Off` (default) | Refused | Hidden |
| `Launch` | Allowed | Hidden |
| `Attach` | Allowed | Listed by `loopui windows`; [requests](harness.md#driving-a-live-window) are denied by default |

The rest of this section is for live windows. Call these on the frame thread.

**Permission.** `Host::SetAutomationPermissionMode` affects new requests.

| `Host::AutomationPermissionMode` | Behaviour |
|---|---|
| `Deny` (default) | Rejects requests |
| `AppPrompt` | Lets the app ask. LoopUI shows no dialog of its own. |
| `Allow` | Grants every local client control. Use only in a trusted environment. |

With `AppPrompt`, read `Host::GetAutomationState().PendingRequest` in `Build`. While its `Id` is
nonzero, show its `ProcessId` and `Executable`, then call
`Host::RespondToAutomationRequest(request.Id, allow)`. Only the first answer counts; a late one
returns false. Close the prompt when the `Id` changes or clears; requests expire after 60 seconds.
The gallery has [an example](../harness/cli/gallery/agent.cpp).

`Host::RevokeAutomation()` ends a grant or cancels a request. Set `Deny` to block new ones too.

**Indicators.** Draw your own from `Host::GetAutomationState()`, as
[Controls](../tests/controls/src/automation.h) does.

| Field | Meaning |
|---|---|
| `Authorized` | Access is granted. Use it for a **Stop sharing** button. |
| `Connected` | A connection is open. `config.Driven(bool)` reports changes, even between frames. |
| `Activity` | `Idle`, `Acting`, `Yielding` to the person, or `Observing` until the agent looks again |
| `HasPointer`, `PointerPosition`, `PointerButtons` | The agent's pointer, in physical window pixels |

**Actions.** `config.OnAutomationAction` runs once per command, on the frame thread outside `Build`.
Copy the action to draw it next frame, and read only the member that matches `Kind`:

| `Kind` | Member |
|---|---|
| `Click`, `Hover`, `Drag` | Positions in physical window pixels, and the button and count |
| `Type` | `Type.CharacterCount`. The text is never included. |
| `Key` | `Key` and `Modifiers` |
| `Scroll`, `Magnify` | The delta and gesture phase |
| `ScrollIntoView` | Only `Target` |
| Observations, such as `Query` | None |

`Target` is the resolved `UI::ElementID` when there is one. Inputs are reported when resolved, so a
`Type` can still be interrupted. Rejected inputs aren't reported.

**Pacing.** `Host::SetAutomationActionDelay(300)` keeps live inputs at least 300 ms apart. The default
is 0. Stay well below the CLI's 30-second reply timeout.

## Hot reload

Debug SDK builds split the app into a small host and `<App>_module`, which `loopui start` rebuilds and
swaps in the running process. See [the CLI's side](harness.md#hot-reload) and
[build options](building.md#build-options).

A reload waits for `Tasks` and `Http` work, calls `App::Shutdown`, loads the new module and calls
`App::Configure` and `App::Initialize`. In `App::Shutdown`:

- Join your own threads and close external handles. A thread left running crashes when the module
  unloads.
- Release arenas you created. A reload fails if any remain. The permanent arena, images and app icons
  are released for you.

In long tasks, check `Tasks::IsCanceled()` so a reload doesn't wait for them.

In CMake, calls on `MyApp` such as `target_link_libraries`, `target_sources` and `add_dependencies` are
forwarded to the module. **`POST_BUILD` commands on `MyApp` aren't**, so they don't run on a reload.
Use `RESOURCES`, or an `add_custom_target` wired with `add_dependencies`. To reach the module target
itself, read the `LOOPUI_HOT_MODULE` property of `MyApp`.

## Project layout

| Path | Contents |
|---|---|
| `src/app.cpp` | The `App::` functions |
| `src/components/` | UI components, each with its own `State` and `Build`. They return a `Result` and don't include each other. |
| `src/services/` | Persistence, HTTP and domain logic, without `loopui/ui/` headers |
| `src/assets/` | Packaged resources |
