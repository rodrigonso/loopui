# Agent guide: working in LoopUI

LoopUI apps can be driven from the command line with the **`loopui` CLI**. Always verify UI
changes yourself: build and start the app, drive it, assert the result, and stop it. Don't ask
the user to click through the app, and don't claim a UI change works until you have driven it.

- Full CLI, target, assertion, timing and error reference: [docs/harness.md](docs/harness.md)
- For core component changes, follow the [composition contract](docs/composition.md) and
  complete its [review checklist](docs/composition.md#review-checklist).
- CSS-to-LoopUI layout mapping: [docs/css.md](docs/css.md)
- API reference (`loopui docs <query> --raw`), styling, services, input, architecture:
  [docs/styling.md](docs/styling.md), [docs/services.md](docs/services.md),
  [docs/input.md](docs/input.md), [docs/architecture.md](docs/architecture.md)

## The edit loop

```powershell
# 1. Build and start the app offscreen (runs in background until stopped).
$loopui = '.\build\cmake\windows-x64\harness\Debug\loopui.exe'
& $loopui start Controls

# 2. Drive and check it (pipe multi-step sequences to `run -` to reuse one connection).
& $loopui type field Hello
& $loopui assert field value == Hello
& $loopui click open_dialog --wait
& $loopui wait dialog

# 3. After any code change, `start` again (rebuilds only the app target, ~2s, or <1s with -HotReload; keeps dataDir).
& $loopui start

# 4. Always stop it when done, including after a failure (a running exe blocks linking on Windows).
& $loopui stop
```

- **Full builds** (needed after a fresh checkout or a change under `harness/`):
  `.\tools\build.ps1 -Architecture x64 -Configuration Debug -Test` on Windows, or
  `./tools/build.sh Debug --test` on macOS (`build/cmake/macos-arm64/harness/Debug/loopui`).
  Add `-HotReload` (`--hot-reload`) in Debug for sub-second in-process `loopui start` reloads
  (default for `loopui.json` SDK apps; pass `loopui start --restart` for a full restart, or
  `--no-build` to launch an existing binary without building).
- **Compiler diagnostics:** `start`, `build`, and `test` return structured `compilerErrors` on
  `build_failed` and `compilerWarnings` on success. Treat every compiler warning as a bug.
- **Never run `loopui view` or `loopui gallery`:** they open interactive desktop windows for a person.
- **Automation is a runtime switch:** an app is drivable in every configuration once
  `App::Configure` sets `config.Automation` to `Host::AutomationMode::Launch` or `Attach`.
  `loopui windows` lists windows opted in with `Attach`. `loopui attach PID` requests access;
  use `detach` to revoke it and leave the window running. The window runs in real time with real data.
- **HTTP & files:** `loopui test` is offline; script responses with `http route|fail|hold`,
  check them with `http requests --count N`, and inspect writes with `files changes`. User
  folders are sandboxed under the data directory's `folders`.
- **Sessions & settings:** `--session NAME` (before or after the command) isolates parallel
  instances (required when multiple agents share one build tree). Check layouts across sizes
  (`--size`, `resize`), themes (`--theme light|dark`, `prefer theme`), scales (`--scale 1.5`,
  `prefer scale 2`), and reduced motion (`--reduced-motion`, `prefer motion reduced`).

## Tests & SDK

- **Test names:** Use `Subject_Condition_ExpectedBehavior` for native cases and
  `{Subject}{Scenario}App` for UI fixtures. Put subsystem files in `tests/ui` or `tests/unit`
  and register each case once in that directory's `cases.inc`. Give `.test` cases plain-language
  titles describing the outcome. See [test conventions](docs/contributing.md#test-conventions).
- **Regression tests** live in `.test` files beside the app's `CMakeLists.txt`
  (`tests/controls/tests`, `templates/app/tests`). Run with
  `loopui test Controls [--only TEXT]` (runs each test in a fresh app and data directory in session
  `test`; apps must quit cleanly). Stop other sessions of the same app on Windows first.
- **Platform-neutral shortcuts:** In `.test` files, use `key --action <id>` (e.g.
  `edit.deleteWordPrevious`, `edit.moveDocumentEnd`) instead of Ctrl-style chords for editing
  shortcuts that differ between Windows and macOS.
- **SDK & template:** `loopui new Name [--path DIR] [--sdk VER|PATH]` scaffolds a minimal app
  with `loopui.json` (no git submodule). `loopui build`, `loopui sdk` (`list|install|upgrade|remove`),
  `loopui docs`, and `loopui doctor` manage builds and SDKs under `LOOPUI_HOME`.
  When editing `templates/app`, run `loopui test LoopUITemplateApp templates/app/tests`.
- **Agent skill:** the installer gives app developers' agents `skills/loopui/SKILL.md`. Update it when a
  command it teaches changes; `LoopUISkillTests` runs its edit loop.
- **Changelog:** Put user-facing changes under `## [Unreleased]` in [CHANGELOG.md](CHANGELOG.md).
- **Architecture queries (`loopui_arch`):** Extract compiler-verified dependencies and APIs into a
  cache with `loopui_arch extract --cache build/arch_cache.json`, then run `render <html|api>`,
  `query <summary|nodes|deps|api|impact|cycles>`, `diff <base.json>`, or `check`
  (see [docs/architecture.md](docs/architecture.md#architecture-graph-loopui_arch)).

## Targets, timing & results

- **Targets** are the string IDs passed to UI calls (`S("open_dialog")`, `S("field")`). Grep the
  source rather than guessing. Narrow ambiguous targets with `--type`, `--name`, `--text`,
  `--in ID`, `--path a/b/c`, or `--element 0x...`. Avoid bare `query` without `--depth` and
  `--fields` (it dumps the entire tree).
- **Time:** The app keeps running in real time between commands, so never sleep and then step frames:
  use `wait <condition>`. Toasts and tooltips can expire while you think; check them in the same `run`
  script, or `start --time stepped` to hold time still (`.test` files always do).
- **Settling:** Pass `--wait` after actions that animate (decorative effects like `Spinner` and
  indeterminate progress bars use `FrameReason::Decorative` and do not block settle; any custom
  continuous `FrameReason::Animation` requester is reported in `requesters` on timeout; work on the
  app's own threads is waited for only between `Tasks::Begin` and `End`); add `--timeout-ms N` for slow work; use
  `step N` (60 ≈ 1s) to skip ahead; use `clock` / `clock set` to test dates.
- **`activated: false`** on a click means no control received it: check the state before retrying.
- **Exit codes:** `0` ok; `1` app rejected command or assertion failed (app still running);
  `2` CLI/transport/build/crash error (`app_exited`, `build_failed`, `stale_build`,
  `unknown_property` with `suggestion`, `unknown_action`, `timeout`). A rejected action
  (`disabled_target`, `clipped_target`, `blocked_target`, `moved_target`, ...) is a UI finding,
  not a harness bug to work around.
- **Visual & perf checks:** `screenshot [target] [--reference PNG]` checks visuals; `ink [target]`
  / `ink --at X,Y` checks alignment and colours; `perf --reset` + `perf [target] <count> <op> N`
  checks deterministic work counts (never assert timings).

## Reading a crash (`app_exited` → `crash`)

- **`at`** is the innermost frame in app code — start there.
- **`kind: fail`** is a framework check (`S_FAIL_IF`): read `message` and `expression`.
  `... still open: 'a' > 'b'` means a missing `End*`; `An End call has no matching Begin` means an
  extra `End*`.
- **`memory`** (Debug builds) flags use-after-reset of frame memory (`UI::GetArena()` kept across
  frames). Copy persistent data into the permanent arena.
- **Fault with no `at`** (all frames in framework code): usually a state/arena released in `Build`
  before the renderer read it (`ReleaseState`, `SArena_Release`). Inspect `phase`, `element`, and
  `after`.

The app is stopped after a crash. Fix the cause and run `start` again.