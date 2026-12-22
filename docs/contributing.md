# Contributing

## Tests

`tools/build.ps1 -Test` (or `tools/build.sh --test`) builds and then runs the tests with CTest:

| Test | Covers |
|---|---|
| `LoopUIUnitTests` (`tests/unit/`, `tests/headless_tests.cpp`, `tests/http_tests.cpp`) | Core algorithms and data structures, runtime and platform services, the headless host and async HTTP against a local loopback server. Filter by case or suite (`Core`, `Runtime`, `Headless`, `Http`). Push builds also run this suite in Release on Windows x64 and macOS ARM64. |
| `LoopUIUiTests` (`tests/ui/`, `tests/options_tests.cpp`) | Native offscreen interaction, layout, rendering, runtime and harness tests, including seeded input and the [component option matrix](ui.md#options-do-something). Use `--only <name>` to filter or `--only RandomInput --seed N` to replay a seed. |
| `LoopUIAttachTests` (`tests/attach_tests.cpp`) | Opens a real window, tests discovery, authorization and revocation, drives it via the CLI, checks readback and verifies that detach and stop leave it open. Requires a desktop; CTest label `window`. |
| `LoopUIAppBarTests` (`tests/macos_app_bar_tests.mm`) | Checks title bar geometry, native button alignment and hit targets through repeated resizes, app bar height changes, removal and a fullscreen round trip. Requires a macOS desktop; CTest label `window`. |
| `LoopUIBackdropTests` (`tests/attach_tests.cpp`) | Checks native activation, frame alpha and the return to solid on a real window, including DWM material selection on Windows. Requires a desktop; CTest label `window`. Unit tests exercise fallback and recovery independently of desktop settings. |
| `LoopUICrashTests` (`tests/crash_tests.cpp`) | Crash reports: the program runs itself once for each way of dying, and reads what the copy left as the `loopui` CLI does. |
| `LoopUIGalleryTests` (`tests/gallery_tests.cpp`) | Gallery navigation and interactions, each in a fresh offscreen host. Use `--shots <directory>` to capture screenshots of the selected cases. |
| `LoopUIControlsTests` (`tests/controls/tests`) | `loopui test Controls`: the CLI building the `Controls` test app and driving it through every component in both themes, popups and dialogs at full and reduced motion, and layout/collection stress budgets (nested cards and million-row virtualized collections on the Stress page), each test in a fresh app that must quit cleanly. See [Tests](harness.md#tests). |
| `LoopUITemplateTests` (`templates/app/tests`) | The app template [`loopui new`](harness.md#making-an-app) copies, built as `LoopUITemplateApp` and run through its own tests, so a framework change that breaks new apps fails here. |
| `LoopUISkillTests` (`tests/test_skill.cmake`) | Runs the edit loop in the [agent skill](../skills/loopui/SKILL.md) against `LoopUITemplateApp`, so the skill can't fall behind the CLI. |

### Liquid Glass comparison (macOS 26+)

Run `./tests/glass/run.sh` on an Apple Silicon Mac with a 2× display and the
macOS 26 or newer SDK. The script builds Release and briefly activates **Glass
Study**. It captures only that app's own window via ScreenCaptureKit. The
comparison is opt-in, not part of CTest or the normal build.

Open `build/glass/index.html` for matched AppKit, LoopUI and amplified difference
images, expandable crops and per-surface scores. `build/glass/scores.csv` has
the same measurements. **Use `./tests/glass/run.sh --reuse` while tuning** to
rebuild LoopUI against the same local native captures. A fresh run replaces
the references; `reference.txt` records the OS version and capture time.

- The real `NSToolbar` zoom group and `.glass` button sit above the document.
  The other controls and sidebar-, popover- and sheet-sized samples use
  `NSGlassEffectView`, not system sheets or popovers. The capsule and clear
  panel compare AppKit Clear with Gallery's Clear preset; the rest use Regular
  and LoopUI's theme glass. These are resting states, not interaction tests.
- In each theme the harness shows the Gallery photo, ruled color bands, charcoal
  and paper. It captures the bare backdrop including unscored window chrome,
  then adds the controls. LoopUI renders its own controls over the bare image
  at the same coordinates. Geometry mismatches and missing effects fail the run.
- Compare mean absolute sRGB channel differences separately for the body,
  inner 2-point rim and outer 6-point shadow band. The body masks out the
  central label/icon area. Signed body bias shows which side is brighter.
  The full difference image includes typography and icons. Scores are diagnostic,
  not a percentage match or a cross-OS pass threshold.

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
