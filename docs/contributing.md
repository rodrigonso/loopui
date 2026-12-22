# Contributing

- **Code:** [Language and memory](language-and-memory.md), and [layers and failing](architecture.md)
- **Components:** the [composition contract and its checklist](composition.md)
- **Visual design:** [Styling](styling.md)
- **User-facing changes:** add an entry under `## [Unreleased]` in [CHANGELOG.md](../CHANGELOG.md)

## Tests

`tools/build.ps1 -Test` or `tools/build.sh --test` builds and runs everything with CTest. Add `-TestFilter`
or `--test-filter` to pick tests by name.

| Test | Covers |
|---|---|
| `LoopUIUnitTests` | Core, runtime and platform services, the headless host and HTTP |
| `LoopUIUiTests` | Offscreen interaction, layout and rendering, the harness and the [option matrix](ui.md#options-do-something). `--only RandomInput --seed N` replays a seed. |
| `LoopUIAttachTests` | Driving a real window. Needs a desktop; don't touch the mouse or keyboard while it runs. |
| `LoopUIBackdropTests` | Window materials on a real window. Needs a desktop. |
| `LoopUIAppBarTests` | macOS title bar geometry. Needs a desktop. |
| `LoopUICrashTests` | Crash reports |
| `LoopUIGalleryTests` | The gallery. `--shots <directory>` saves screenshots. |
| `LoopUIControlsTests` | `loopui test Controls`: every component, driven by the CLI |
| `LoopUITemplateTests` | The app `loopui new` makes |
| `LoopUISkillTests` | The edit loop in the [agent skill](../skills/loopui/SKILL.md) |

`./tests/glass/run.sh` compares Glass with AppKit's on macOS 26 and writes `build/glass/index.html`. Use
`--reuse` to keep the native captures while tuning.

### Test conventions

Prefer a [`.test` file](harness.md#tests) when the CLI can drive and check the behaviour. Title it with a
sentence describing the outcome, such as `test "a context menu opens at the pointer"`. Use C++ for custom
fixtures, internal state, raw events or several hosts.

For C++ tests:

- Put UI cases and their fixtures in `tests/ui/{subsystem}_tests.cpp`, in `namespace UiTests`. Put the
  rest in `tests/unit/{subsystem}_tests.cpp`, in `namespace UnitTests`. Add new files to
  `tests/CMakeLists.txt`.
- Name cases `Subject_Condition_ExpectedBehavior` and fixtures `{Subject}{Scenario}App`. Name the
  behaviour, not a ticket or fix, and test one behaviour per case.
- Register each case once in that directory's `cases.inc`:
  `UI_TEST(Popover_ReopenDuringClose_RestoresContentOpacity)` or
  `UNIT_TEST(Runtime, EventQueue_ShortBurst_KeepsEveryMove)`.
- Run some of them with `--only <text>`. A filter that matches nothing fails.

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
