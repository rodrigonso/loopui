# Contributing

## Tests

`tools/build.ps1 -Test` (or `tools/build.sh --test`) builds and then runs the tests with CTest:

| Test | Covers |
|---|---|
| `LoopUIUiTests` (`tests/ui_tests.cpp`) | Interaction tests: small apps in offscreen hosts, driven by the automation engine — clicks and actions, typing and the host clipboard, modals, reduced motion, the debug overlay, the manual clock, task completions, background work per context and on teardown, resizing, contexts running side by side and one after another, and random input. Hosts run with reduced motion unless a test is about motion. |
| `LoopUIHeadlessTests` (`tests/headless_tests.cpp`) | The headless host: frames that run as task completions come back, and shutdown. |
| `LoopUIHttpTests` (`tests/http_tests.cpp`) | Async HTTP against a local loopback server: large responses, repeated headers, request cancellation and teardown with requests in flight. |
| `LoopUICrashTests` (`tests/crash_tests.cpp`) | Crash reports: the program runs itself once for each way of dying, and reads what the copy left as the `loopui` CLI does. |
| `LoopUIOptionsTests` (`tests/options_tests.cpp`) | Every option a component offers does something: see [Options](ui.md#options-do-something). |
| `LoopUICoreTests` (`tests/core_tests.cpp`) | Core data structures and algorithms: JSON, strings, arrays, sparse sets, arenas, pools, colours, flex layout and flyout placement. |
| `LoopUIRuntimeTests` (`tests/runtime_tests.cpp`) | Runtime and platform services: settings loading/saving, file I/O, the event queue, PNG encode/decode and Windows keypad translation. |
| `LoopUIGalleryTests` (`examples/Gallery/tests`) | `loopui test Gallery`: the CLI building the Gallery and driving it through every component in both themes, its popups and dialogs opened and closed, at full and reduced motion, each test in a fresh app that must quit cleanly. See [Tests](harness.md#tests). |
| `LoopUIStressTests` (`tests/stress/tests`) | `loopui test Stress`: budgets for the layout work of thousands of cards with deeply nested groups, so a change that lays elements out again and again fails here, and a list, table and tree of up to a million rows that must build only the rows in view. The app (`tests/stress`) is built with the tests; its toolbar picks the number of cards and the depth, the collections and their row count, or 30,000 of one kind of element (`kind:1` to `kind:5`: element, text, container, icon, button), for measuring by hand with `loopui perf`. |
| `LoopUITemplateTests` (`templates/app/tests`) | The app template [`loopui new`](harness.md#making-an-app) copies, built as `LoopUITemplateApp` and run through its own tests, so a framework change that breaks new apps fails here. |

An interaction test reads like an agent's session:

```cpp
Runtime::Offscreen::HostDesc desc = {};
desc.App = &app;
desc.Size = { 640, 480 };
Runtime::Offscreen::Host* host = Runtime::Offscreen::Create(desc);
Harness::Automation::Engine* engine = Harness::Automation::Create({ host });

const Json::Value& reply = Harness::Automation::Run(engine, S("click increment --wait"));
CHECK(Harness::Automation::Succeeded(reply));

Harness::Automation::Destroy(engine);
Runtime::Offscreen::Destroy(host);
```

`RandomInput` prints the seed it used; `LoopUIUiTests --seed N` replays a run.

## Conventions

| Convention | Example |
|---|---|
| Type aliases | `u8`, `u16`, `u32`, `u64`, `i8`, `i16`, `i32`, `i64`, `f32`, `f64`, `byte` |
| Strings | `S("text")` · `SString_Literal(arena, S("text"))` · `SStr_Format(buf, S("%s: %u"), name, n)` |
| Failing | `S_FAIL_IF(cond)` or `S_FAIL_IF(cond, S("why"))` fails when the condition holds · `S_FAIL(S("why"))` · `S_FAIL_IF_FAILED(hr)` in Windows backends. See [Failing](architecture.md#failing) |
| Synchronisation | `SAtomicLoad/Store/Exchange/CompareExchange/FetchAdd` · `SLock` · `SEvent` · `SCurrentThreadId` |
| System-owned APIs | `Runtime::Config` · `Image::Handle` · `Json::Value` · `UI::Theme::Definition` · `Windowing::Handle` · `FileSystem::File` |
| Stateful UI families | `UI::TextInput::State/Build` · `UI::TableView::State/BeginBuild/ClearSelection` |
| Stateless UI leaves | `UI::Button` · `UI::Text` · `UI::Image` |
| Native UI contracts | `system-ui` · `UI::IconId` · `Input::Key` · `Input::KeyChord` · `UI::Input::ActionScope` |
| Capability services | `Windowing` · `System` · `Input` · `Text` · `FileSystem` · `Tasks` |
| Allocation | `SArena_Alloc(arena, size, align)` · `SArena_PushStruct(arena, Type)` · `SArena_PushAndZeroStruct(arena, Type)` |
| Dynamic arrays | `SArray_Make<T>(arena)` · `SArray_Push(&items, item)` · `SArray_Clear(&items)` |
| Standalone POD operations | `SArena_*` · `SStr_*` · `SString_*` · `SArray_*` · `SSparseSet_*` · `SAtomic*` · `SLock*` / `SEvent*` |
| Implementation scope | anonymous namespace for file-private symbols · named `Internal` for cross-TU contracts |
| Sizing | `UI::Sp(designPx)` · `UI::Em(multiplier)` — both track the user's font size · `Theme::Spacing::{XXS..XXXL}` names the spacing scale · `Theme::Type::{Caption..Title}` names the type scale |
| Colors | `Color{r, g, b, a}` or `Color{0xRRGGBB}` |
| Logging | `Log::Info(...)` · `Log::Warn(...)` · `Log::Error(...)` |
