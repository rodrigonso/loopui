# Contributing

## Tests

`tools/build.ps1 -Test` (or `tools/build.sh --test`) builds and then runs the tests with CTest:

| Test | Covers |
|---|---|
| `LoopUIUnitTests` (`tests/unit/`, `tests/headless_tests.cpp`, `tests/http_tests.cpp`) | Core algorithms and data structures, runtime and platform services, the headless host and async HTTP against a local loopback server. Filter by case or suite (`Core`, `Runtime`, `Headless`, `Http`). Push builds also run this suite in Release on Windows x64 and macOS ARM64. |
| `LoopUIUiTests` (`tests/ui/`, `tests/options_tests.cpp`) | Native offscreen interaction, layout, rendering, runtime and harness tests, including seeded input and the [component option matrix](ui.md#options-do-something). Use `--only <name>` to filter or `--only RandomInput --seed N` to replay a seed. |
| `LoopUIAttachTests` (`tests/attach_tests.cpp`) | Opens a real window, tests discovery, authorization and revocation, drives it via the CLI, checks readback and verifies that detach and stop leave it open. Requires a desktop; CTest label `window`. |
| `LoopUIBackdropTests` (`tests/attach_tests.cpp`) | Checks native activation, frame alpha and the return to solid on a real window, including DWM material selection on Windows. Requires a desktop; CTest label `window`. Unit tests exercise fallback and recovery independently of desktop settings. |
| `LoopUICrashTests` (`tests/crash_tests.cpp`) | Crash reports: the program runs itself once for each way of dying, and reads what the copy left as the `loopui` CLI does. |
| `LoopUIGalleryTests` (`tests/gallery_tests.cpp`) | Gallery navigation and interactions, each in a fresh offscreen host. Use `--shots <directory>` to capture screenshots of the selected cases. |
| `LoopUIControlsTests` (`tests/controls/tests`) | `loopui test Controls`: the CLI building the `Controls` test app and driving it through every component in both themes, popups and dialogs at full and reduced motion, and layout/collection stress budgets (nested cards and million-row virtualized collections on the Stress page), each test in a fresh app that must quit cleanly. See [Tests](harness.md#tests). |
| `LoopUITemplateTests` (`templates/app/tests`) | The app template [`loopui new`](harness.md#making-an-app) copies, built as `LoopUITemplateApp` and run through its own tests, so a framework change that breaks new apps fails here. |

### Test conventions

All four native runners accept `--only <substring>`. Matching is case-insensitive, and a
missing or unmatched filter fails the run. For example, `LoopUIUnitTests --only JsonNumbers`
runs number parsing and serialization; `LoopUIUiTests --only ReopenDuringClose` runs the
modal and popover cases.

Prefer a `.test` when the CLI can drive the behavior and verify the result. Write the title
as a sentence describing what happens, for example `test "a context menu opens at the pointer"`.
Use C++ when the test needs a custom fixture, internal state, raw events or multiple hosts.

- Put native UI cases and their fixtures together in `tests/ui/{subsystem}_tests.cpp` in
  `namespace UiTests`. Add new source files to `LoopUIUiTests` in `tests/CMakeLists.txt`.
  Keep `tests/ui_tests.cpp` for the runner and `tests/ui/support.h` for shared helpers.
- Name cases `Subject_Condition_ExpectedBehavior` and fixtures `{Subject}{Scenario}App`,
  for example `Popover_ReopenDuringClose_RestoresContentOpacity` and `PopoverReopenApp`.
  Aim for one behavior per case. Name the behavior, not a phase, ticket, fix or regression.
- Put Core and Runtime cases in `tests/unit/{subsystem}_tests.cpp` in `namespace UnitTests`.
  Add new source files to `LoopUIUnitTests` in `tests/CMakeLists.txt`.
- Register each case once in [`tests/ui/cases.inc`](../tests/ui/cases.inc) or
  [`tests/unit/cases.inc`](../tests/unit/cases.inc), for example
  `UI_TEST(Popover_ReopenDuringClose_RestoresContentOpacity)` or
  `UNIT_TEST(Runtime, EventQueue_ShortBurst_KeepsEveryMove)`. The entry supplies both the
  declaration and the displayed name.

An interaction test reads like an agent's session:

```cpp
Host::OffscreenDesc desc = {};
desc.Size = { 640, 480 };
Host::Instance* host = Host::CreateOffscreen(desc);
Automation::Engine* engine = Automation::Create({ .Host = host, .Offline = true, .App = &app });

const Json::Value& reply = Automation::Run(engine, S("click increment --wait"));
CHECK(Automation::Succeeded(reply));

Automation::Destroy(engine);
Host::Destroy(host);
```

## Conventions

- **Types, strings, arenas & naming:** [Language and memory](language-and-memory.md)
- **Layering & failure (`S_FAIL_IF`):** [Architecture](architecture.md)
- **Core component APIs:** [Composition contract and review checklist](composition.md)
- **Visual design and tokens:** [Styling](styling.md)
- **Changelog:** Put user-facing changes under `## [Unreleased]` in [CHANGELOG.md](../CHANGELOG.md).
