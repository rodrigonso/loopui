# Contributing

## Tests

`tools/build.ps1 -Test` (or `tools/build.sh --test`) builds and then runs the tests with CTest:

| Test | Covers |
|---|---|
| `LoopUIUnitTests` (`tests/unit_tests.cpp`, `core_tests.cpp`, `runtime_tests.cpp`, `headless_tests.cpp`, `http_tests.cpp`) | Core data structures and algorithms (JSON, strings, arrays, sparse sets, arenas, pools, colours, date math, flex layout, flyout placement), runtime and platform services (settings, files, event queue, PNG encode/decode, Windows keypad translation), the headless host and async HTTP against a local loopback server. Pass `--only <name>` to run one suite. |
| `LoopUIUiTests` (`tests/ui_tests.cpp`, `options_tests.cpp`) | Interaction, regression and option-matrix tests in offscreen hosts driven by the automation engine: clicks and actions, typing and clipboard, hotkeys, reduced motion, timers and the manual clock, background work per context, layout/text/collection regressions, random input, and the matrix verifying every offered component option does something (see [Options](ui.md#options-do-something)). Pass `--only <name>` to filter or `--seed N` to replay `RandomInput`. |
| `LoopUICrashTests` (`tests/crash_tests.cpp`) | Crash reports: the program runs itself once for each way of dying, and reads what the copy left as the `loopui` CLI does. |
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

- **Types, strings, arenas & naming:** [Language and memory](language-and-memory.md)
- **Layering & failure (`S_FAIL_IF`):** [Architecture](architecture.md)
- **Visual design & component checklist:** [Styling](styling.md)
- **Changelog:** Put user-facing changes under `## [Unreleased]` in [CHANGELOG.md](../CHANGELOG.md).
