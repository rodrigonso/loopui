# Agent guide: verifying changes with the LoopUI harness

LoopUI apps can be driven from the command line with the **`loopui` CLI**. Use it to check UI
changes yourself: build and start the app, drive it, check the result, and stop it. Don't ask the
user to click through the app, and don't claim a UI change works until you have driven it.

The full reference is [docs/harness.md](docs/harness.md). This file covers
the workflow and the mistakes to avoid.

Building the UI itself: layout is flexbox with CSS's names, defaults and edge orders.
[docs/css.md](docs/css.md) maps CSS to LoopUI and lists where it differs. HTTP, background tasks,
JSON, files, settings and logging are in [docs/services.md](docs/services.md).

## The loop

```powershell
# 1. Build and start the app. It runs in the background until you stop it.
$loopui = '.\build\cmake\windows-x64\harness\Debug\loopui.exe'
& $loopui dev Gallery

# 2. Drive and check it, one command per invocation, from the same shell.
& $loopui type field Hello
& $loopui assert field.value == Hello
& $loopui click open_dialog
& $loopui wait dialog

# 3. After every code change, `dev` again: it stops the app, builds it and starts it with the
#    data it had. A script puts it back on the screen you are working on.
& $loopui dev --script nav.txt

# 4. Always stop it when done, including after a failure.
& $loopui stop
```

The CLI itself comes from a full build, which a fresh checkout or a change under `harness/`
needs: `.\tools\build.ps1 -Architecture x64 -Configuration Debug`, with every app stopped
(`loopui stop`), since a running exe blocks the linker. On macOS, build with
`./tools/build.sh Debug` and use `build/cmake/macos-arm64/harness/Debug/loopui`.

- **`dev` is the edit loop.** It builds only the app's target, in about two seconds for a
  one-file change to the Gallery, and prints `buildMs`. A failed build prints `build_failed` with
  `compilerErrors`, each with its `file`, `line`, `column`, `message` and the compiler's `notes`,
  and leaves the app stopped: fix the code and `dev` again. A build that
  succeeds with warnings lists them in `compilerWarnings` (and `test` in its summary), shaped
  the same with the `flag` that enables each: the
  warnings in what it rebuilt, each once. Treat them as bugs: a warning such as
  `-Wsizeof-pointer-div` or `-Wformat` is often a mistake that runs without crashing. The app
  starts afresh, so in-memory state is gone; what it saved to its data directory is kept.
  `--script FILE` takes the lines `run` takes. Never pass `--watch`: it does not return.
- **App names** come from `loopui-apps.json` next to the CLI: every `loopui_add_app(... HARNESS)`
  target. `start` runs an app without building it, so after a code change it fails
  with `stale_build`, naming the `changed` file: use `dev`. Files under `tests/` and Markdown
  don't count, and a `tools/build` run that finds nothing to rebuild doesn't clear it; `dev` and
  `test` do. `start` also takes a path to an
  executable, which it doesn't check.
- **Release builds leave the harness out**, so the Release CLI fails with `harness_disabled`.
  Drive Debug, or, to measure or test a Release build, build it with
  `.\tools\build.ps1 -Configuration Release -ReleaseHarness` (`./tools/build.sh Release
  --release-harness`). A build run without the switch takes the harness back out.
- **Data is disposable.** Commands perform real actions: they save, rename and delete data.
  `start` gives the app a fresh temporary data directory, never the user's real one. Pass
  `--data-dir` only to reuse a directory on purpose. The app's log, its stdout/stderr and
  screenshots are written there; `loopui logs` shows the ends of the log and output.
- **Sessions.** `--session NAME` runs another independent app instance. Without it, commands go
  to the `default` session, and `start` replaces whatever that session was running. Sessions
  belong to the build tree the CLI came from, so another checkout's `default` is another session;
  agents sharing one build tree need a `--session` each.
- **Viewport size.** `start --size 1024x768` sets the app's size in logical pixels (`dev`
  keeps it; the default is 1280x800); `resize W H` changes it while running. Check layouts at the
  sizes users will have.
- **System settings.** `start --theme light --scale 1.5` starts the app with a light system theme
  and a 150% display scale (`dev` keeps them; the defaults are dark and 1). `prefer theme light`,
  `prefer scale 2` and `prefer motion reduced` change them while it runs, and `prefer` alone
  reports them, with `dark`: the theme the app shows. Check both themes and a high scale.

### Scripts

For a sequence of steps, pipe a script to `run -` (or pass a file) instead of one invocation
per command. It reuses one connection, so it is much faster:

```powershell
@'
type field "Hello world"
assert field.value == "Hello world"
click --name Inputs --wait
assert volume_slider.value == 40
'@ | & $loopui run -
```

One command per line, without `loopui`. Quote with `"..."` (escapes `\"`, `\\`, `\n`, `\t`) or
`'...'` (literal); `#` starts a comment line. Each line prints its own JSON result with a `line`
number. The script stops at the first failure (add `--keep-going` to continue) and exits with the
worst code. Lines can't take `--session`; give it to `run`.

### Tests

To leave a check behind as a regression test, write it as a `.test` file in the app's `tests`
directory, next to its `CMakeLists.txt` (`examples/Gallery/tests` for the Gallery), and run it
with `loopui test`:

```text
# Lines before the first test run at the start of every test in the file.
click --name Inputs --wait

test "the slider starts at 40"
assert volume_slider.value == 40

test "End moves it to the top" --size 900x600 --reduced-motion
click volume_slider --wait
key end --wait
assert volume_slider.value == 100
```

```powershell
& $loopui test Gallery                    # build, then every .test file in the app's tests directory
& $loopui test Gallery --only slider      # only tests whose name contains the text
```

A test's lines are the ones `run` takes, except `start` and `stop`. Each test gets a fresh app and fresh data, in the
session `test`, and its app must quit cleanly at the end. A failed test's line names the `line`
and `command`, the `error`, a `screenshot` and the kept `dataDir`; the last line sums up. Mistakes
in a file (`invalid_test`) fail before any app starts. On Windows the build fails while another
session runs the same app, so `loopui stop` it first. CTest runs the Gallery's tests.

### New apps and the SDK

`loopui new Name [--path DIR] [--sdk VER|PATH]` makes a harness-ready app from `templates/app`:
a minimal git repository with `loopui.json` pinning the SDK version and SHA-256 (or local path
during framework development), a counter, its tests and an `AGENTS.md`. It builds the app and
runs its tests. In an app, `loopui build` builds using the pinned SDK, `loopui docs [topic]` reads
the SDK's guides, `loopui doctor` checks the toolchain, `loopui sdk` manages installed SDKs under
`LOOPUI_HOME`, and `loopui upgrade [version]` installs a newer release and updates `loopui.json`;
then run `loopui test`. When changing the template,
`loopui test LoopUITemplateApp templates/app/tests` tests it. A change worth noting for users goes
under `## [Unreleased]` in `CHANGELOG.md`.

### Reading results

Each call prints one JSON line and sets its exit code:

| Exit | Meaning | What to do |
|---|---|---|
| `0` | `{"ok":true,"frame":N,"result":...}` | Continue. |
| `1` | `{"ok":false,"frame":N,"error":{"code":"..."}}`: the app rejected the command or a check failed. | Read the code (see below). The app is still running. |
| `2` | CLI, session or transport error: `invalid_arguments`, `unknown_property`, `unknown_action`, `not_running`, `app_exited`, `timeout`, `unknown_app`, `app_not_built`, `stale_build`, `harness_disabled`, `build_failed`, ... | `app_exited` means the app crashed or quit: the error includes its exit code, its `crash` if it crashed, and the tails of its log and output. `build_failed` includes the compiler's errors as `compilerErrors` (`file`, `line`, `message`), or the end of the build's output when there are none, and `stale_build` the source file that changed. Fix the cause, then `dev` again. `unknown_property` means the path is wrong, not the UI: use its `suggestion`. |

A `timeout` doesn't undo anything: the action may already have taken effect. Query before
retrying.

## Finding targets

Targets are the **string ids the code already passes to UI calls**, for example
`UI::Button(S("open_dialog"), ...)` or `UI::TextInput::Build(S("field"), ...)`. Grep the
source for the id rather than guessing. There is no separate test-id concept.

```powershell
& $loopui query open_dialog                      # by id (must be unique)
& $loopui query --type textInput                 # by component type
& $loopui click --name "Open dialog"             # by a control's visible name
& $loopui click --id primary --type button       # --id, --type, --name, --text and --element combine
& $loopui click --type collectionRow --text media --in files   # the row showing "media", inside files
& $loopui query --path page/fields/row/field     # exact chain of ids from the root
& $loopui click --element 0xd18f50194c57f7d9     # exact identity taken from a query result
```

`--text` matches the element whose own `text` or `label` is exactly the text; with `--type` it
also matches one of that type that holds such an element, which is how to reach a collection row
by its title. `--in ID` keeps any target to the elements inside an element with that id.

An action or assertion target must match **exactly one** element. Otherwise it fails with
`missing_target`, listing the closest elements as `suggestions`, or `ambiguous_target`, with the
`count` and the `matches`. Each entry has its `path`, so pick the one you meant and narrow the
target with `--type` or `--path`.

## Commands

| Command | Use it to |
|---|---|
| `query <target>` | Look at the elements a target matches, any number of them. Add `--fields data.value,geometry.border` to return only those fields (plus `id` and `elementId`), and `--depth N` to add their logical descendants N levels down, for example a panel or dialog you are building. |
| `query` | Get the whole UI tree. This is large and eats context, so use it only when you don't know what's on screen, and cut it down with `--depth 2` and `--fields type,name`. **Prefer a target.** |
| `click <target>` | Click with the left button. `--button right\|middle` for another, `--count 2` for a double-click (3 for a triple), `--modifiers Shift`. |
| `hover <target>` | Rest the pointer on an element, as for a tooltip: `hover save`, then `wait --frames 40` past the hover delay. |
| `drag <target> --to <id>` or `--by DX,DY` | Press on the target, move to another element or by an offset in logical pixels, and release: reordering, split handles, sliders. Returns `from` and `to`. |
| `... --offset X,Y` | On `click`, `hover` and `drag`: aim at a point in the target, from the top-left of its hit area, instead of its centre. To double-click a word: `click field --offset 20,10 --count 2`. |
| `type [id] <text>` | Focus a text input and type into it, or type into the focused one. The text is inserted, not replaced; `\n` and `\t` press Enter and Tab. Typing with an id clicks the input again, which can select a word; to replace text, `key Primary+a` then `type` without an id. |
| `key <chord>` | Press a key as on a US keyboard: `enter`, `escape`, `arrow-down`, `backspace`, `a`, `A`, `+`, `space`, `numpad-add`, `Primary+s`, `Shift+Tab`. `Primary` is Ctrl on Windows and Cmd on macOS. Keys that produce text type it into a focused input; `A` and `+` imply Shift, and `Shift+=` is `+`. Use lowercase letters in shortcuts: `Primary+S` means `Primary+Shift+s`. |
| `key --action <id>` | Press whatever an action is bound to on this platform. Use it for editing shortcuts that differ between Windows and macOS beyond `Primary`, so a test runs on both: `key --action edit.deleteWordPrevious` (Ctrl+Backspace / Option+Backspace), `edit.moveWordNext --modifiers Shift` to select a word, `edit.moveDocumentEnd` (Ctrl+End / Cmd+Down). An unknown id fails with `unknown_action`, listing what is `available`. |
| `scroll <target> --y 200` | Scroll by a pixel delta (`--x`, `--y`). |
| `pointer <move\|down\|up> X Y` | Send raw pointer input, for what the commands above can't do: hold a press while you check the UI, or click empty space. `--button`, `--modifiers Shift+Alt`. |
| `assert <id>` | Check once that an element exists; `assert <id> missing` that it doesn't. |
| `assert <id>.value == Hello` | Check once that a property holds. The operators are `==`, `!=`, `<`, `<=`, `>`, `>=` and `contains` (a substring, or an array element). A name that isn't one of the element's own fields (`geometry`, `style`, `behavior`, `state`, ...) is read from `data`, so `value` means `data.value`. The value is JSON when it parses (`true`, `3`, `[]`, `{"x":0}`), otherwise a string, and a string property also matches the text as given, so `== 9` matches `"9"`; `<` and `>` compare numbers, including a string that holds one. With target options, write the property as `.path`: `assert --type dialog .open == true`. An id containing `.` goes in `--id`. A failure reports the `actual`, `operator` and `expected` values. A path the element's type doesn't have fails with `unknown_property`, listing what is `available`. In PowerShell, quote `'<'` and `'>'`; script and `.test` lines need no quotes. |
| `wait` | Step frames until the app settles. |
| `wait <condition>` | Step frames until a condition holds: `wait dialog`, `wait toast missing`, `wait count.text >= 3`. Same conditions as `assert`. |
| `wait --frames 60` | Step exactly N frames of virtual time (default 16.667 ms each; `--delta-us` changes it). |
| `resize W H` | Resize the app's viewport to W×H logical pixels. Add `--wait` to settle. |
| `prefer theme light\|dark`, `prefer scale N`, `prefer motion full\|reduced` | Change a system setting while the app runs; `prefer` alone reports them. The result's `dark` is the theme the app shows. |
| `clock`, `clock set 2026-01-15T09:30` | Report or set the app's local time, which then moves with frame time. |
| `screenshot [target] [--out PATH]` | Save the last frame as a PNG and return its `path`. With a target, crop to its border box. |
| `screenshot [target] --reference PNG` | Instead count the pixels that differ from a reference image (a whole-frame screenshot, or one cropped to the target). Returns `differentPixels`, `ratio`, `bounds`, and a `diffPath` image with the differences in red. `--tolerance N` ignores small channel differences. |
| `ink [target]` | Get the logical `bounds` of what is drawn inside the target's content box, against its `background`. Use it to check alignment and centring. |
| `ink --at X,Y` | Read the `#rrggbbaa` colour at a logical position. |
| `perf [target]` | Count the work the app did since it started or since `perf --reset`: `frames`, `elements.built`/`.created`, `layout.computed`, `text.shaped`, `glyphs.rasterized`, `draw.calls`, memory and more, the `busiest` elements (`--top N`, `--by text.shaped`), and frame `timings`. With a target, its subtree's counts. Counts are the same on every run, so they show whether a change did more or less work: `perf --reset`, act, then `perf`, before and after the change. |
| `perf [target] <count> <op> <number>` | Check a count once: `perf text.shaped == 0`, `perf list elements.created <= 20`. A failure lists the `busiest` elements. Timings can't be checked: they vary between runs. |
| `logs [--tail N]` | Read the end of the app's log and captured output. |
| `watch` | Not for agents: it never returns. It follows the session's commands for a person. |
| `status` | See whether the session's app is running, and its data directory. |
| `build [--config Debug\|Release] [--arch x64\|arm64] [--release-harness] [--target T]` | Ensure the app's pinned SDK from `loopui.json` is installed and build the app. |
| `dev [app] [--script FILE]` | Build the app, then start it with the same data and run a script. Takes `start`'s options. |
| `test [app] [file\|dir ...] [--only TEXT] [--no-build]` | Build the app and run its `.test` files, each test in a fresh app. See [Tests](#tests). |
| `new <Name> [--path DIR] [--sdk VER\|PATH] [--no-build]` | Make a new app from the template with `loopui.json`, build it and run its tests. See [New apps and the SDK](#new-apps-and-the-sdk). |
| `upgrade [version]` | In an app, install a LoopUI SDK release (the newest unless named) and update `loopui.json`; then run `loopui test`. |
| `sdk [list \| install [ver] \| remove <ver> \| path [ver]]` | Manage installed source SDKs under `LOOPUI_HOME`. |
| `docs [topic]` | List or read guides from the active SDK's `docs/` directory. |
| `doctor` | Check the local toolchain and installed SDKs. |
| `version` | Report the CLI version, `LOOPUI_HOME` and active app's SDK. |

**Snapshots omit default values**, to stay small. `assert` and `wait` read a missing property as
its real default for the element's type, so `behavior.disabled == false`, `style.opacity == 1`
and `variant == secondary` hold on a
plain button. `query --fields` does not fill them in. Enums are camelCase names and colours are
`#rrggbbaa`.

Useful `data` properties from built-in components:
- **Text inputs and editors:** `value`, `readOnly`, `caret`
- **Buttons, checkboxes, toggles, tabs:** `label`; buttons also `variant` and `icon`
- **Checkboxes:** `checked`; **toggles:** `on`
- **Tabs and list items:** `selected`
- **Modals, flyouts, menus, the command palette:** `open`
- **Text:** `text`, `fontSize`, `color`, `style`, `alignment`, `truncated`
- **Icons:** `icon` (the `Icons::Id` name), `fontSize`, `color`

Every element also has:
- `name`, on interactive elements: its label, or the text inside it, or its icon name.
- `parent` (logical) and `visualParent` (only where it differs).
- `geometry` (logical pixels, window space): `border`, plus `content`, `hit` and `transform` when they differ. `hit` is the area that receives the pointer; aim raw `pointer` commands inside it.
- `layout`: the sizing and spacing inputs (`width`, `height`, `padding`, `rowGap`, `columnGap`, `flexDirection`, ...), named as in CSS.
- `style`: `backgroundColor`, `borderColor`, `borderRadius`, `opacity`, `boxShadow`, ...
- `behavior` (`disabled`, `clickable`, `keyboardFocusable`, ...) and `state` (`hot`, `active`, `keyboardFocus`).
- `scroll`, on scroll containers.
- `diagnostics`: layout problems to fix, namely `zeroSize`, `clipped`, `partiallyClipped`, `overflow` and `truncated`.
  Check them after building UI: an unexpected entry usually means a sizing mistake.

The tree root has `focus`, `hot`, `active` and `pointer`.

## Timing: act, settle, then check

The app runs **only** when the CLI steps it, and time is virtual. Nothing happens between your
commands.

- Each action already steps until its immediate effect has shown up.
- **Add `--wait`** to an action that starts an animation (opening a modal, smooth scrolling), or
  follow it with `wait`, before asserting. Its result says whether the app settled:
  `{"settled":true,"frames":N}`, or `settled: false` with the busy `reasons`.
- **Use a conditional `wait`** for results that arrive later, such as background tasks or HTTP.
  While a task or request is running, each frame waits about as long as a real frame, so a
  spinner on screen doesn't use up the 600 frames before the result arrives; the 5 s timeout
  still applies.
- **Endless animations never settle.** With a spinner or indeterminate progress on screen, as on
  the Gallery's Controls and Feedback pages, `--wait` steps 600 frames and returns
  `settled: false` (reason `animation`), and a plain `wait` fails with `settle_timeout`. Wait on a
  condition there (`wait dialog`), or `start` with `--reduced-motion`.
- **Use `wait --frames` for the UI's timers.** A settle doesn't count them, so it won't wait out a
  delay (for example a tooltip's hover delay). Step past the delay instead: 60 frames is
  about 1 s.
- **Delayed tasks and the clock run on frame time.** A `Tasks::SubmitDelayed` of 5 s fires after
  300 frames, and when nothing else is happening a plain `wait` skips straight to it (reason
  `timers` while it waits). `Time::GetLocalDateTime` and `UI::Today` read a clock that starts at
  the system's time, or at `start --clock 2026-01-15T09:30`; `clock` reports it and
  `clock set 2026-12-31T23:59:30` moves it, to test dates without waiting for them.
- **`--frame N` guards against acting on a stale view.** Add it to a command and it fails with
  `stale_frame` if the UI has moved on since you looked.

## Error codes are findings

A rejected action usually means **a real user couldn't do that either**. Treat it as information
about the UI, not as a harness bug to work around.

| Code | Meaning |
|---|---|
| `missing_target` / `ambiguous_target` | The selector matched nothing or more than one element. Query to see what's there. |
| `disabled_target` | The element is disabled. |
| `invisible_target` | The element is hidden or at zero opacity. |
| `clipped_target` | The element is off screen or clipped. Scroll it into view first; virtualized rows only exist once scrolled into range. |
| `blocked_target` | Something else (an overlay or modal) would receive the click. `blockedBy` names it. |
| `moving_target` / `transformed_target` | The element is still animating. Settle with `wait` and retry. |
| `moved_target` | Something that arrived as the click landed, such as a task's completion, moved the element away, so the click missed it. Reserve the space for late content, or `wait` for it before clicking. |
| `not_text_target` / `read_only_target` / `focus_failed` / `focus_changed` | Typing couldn't reach an editable, focused input. |
| `pointer_busy` | A raw `pointer` button is still held down. Release it first. |
| `assertion_failed` / `condition_timeout` | The UI isn't in the expected state. Query it and look at the actual values. A `condition_timeout`'s `reasons` say what was still busy: `tasks` or `requests` means the result hadn't arrived in time. |
| `outside_frame` / `size_mismatch` / `reference_unreadable` / `reference_invalid` | An image command's position or a drag's end is off the frame, or a reference image is too small, missing or not an image. |
| `outside_target` | An `--offset` lies outside the target's hit area, which the error gives as `hit`. |
| `settle_timeout` | A plain `wait` ran out before the app became idle. `reasons` lists what was still busy (`animation`, `tasks`, `requests`, ...). |
| `app_exited` / `app_closed` | The app crashed or shut down. After a crash the error has a `crash`: read its `at` (the line of your code to open), its `message` or `detail`, and its `stack`. See below. |

### Reading a crash

```json
"crash":{"kind":"access_violation","detail":"write of 0x0","at":"src/app.cpp:60",
  "thread":"ui","frame":5,"phase":"build","element":"increment","parent":"actions",
  "after":"click increment","stack":["App::Build  src/app.cpp:60","Runtime::Frame  ...","... 17 more"]}
```

- **`at`** is the innermost line of the app's own code. Start there.
- **`kind: fail`** is a check the framework made: `message` says what was wrong (an element id
  used twice, a call made outside a frame), `expression` is the condition that held, and `check`
  is where the check is. The mistake is in the caller, at `at`.
- **`... still open: 'page' > 'actions'`** means a Begin without its End, somewhere inside the
  innermost element named; **`An End call has no matching Begin`** means an End too many, at
  `at`. Count the Begin and End calls in that scope, including the ones in branches.
- **Any other kind** is a fault. `detail` names the address: one near zero is a null pointer.
  `stack_overflow` is runaway recursion.
- **`memory`** says the address is in memory that was given back, and whose. Frame memory is the
  usual one: a string or pointer from `UI::GetArena()` was kept into a later frame. Make it again
  each frame, or copy it into the permanent arena. Debug builds catch this; release builds do not.
- **`phase`, `element` and `after`** say what the app was doing: which callback, the last element
  it built and that element's parent, and the command you sent.
- **A fault with no `at`**, every frame in the framework's code, usually happened after your code
  returned, in memory your code gave back or handed over: the renderer reads what Build made
  after Build returns. Look at what the app did in that frame (`after`, `element`): released a
  component's state (`ReleaseState`), released or reset an arena (`SArena_Release`), or freed
  something a component still holds. Only when nothing your code did can explain it is it a
  the framework bug: report it with the `crash` and leave the SDK alone.

The app is stopped after a crash. Fix the code and `dev` again.

## Limits

- **Counts, not profiling.** `screenshot` shows what the frame looks like. To match a design,
  compare with `screenshot --reference` and read the diff image; use `ink` for exact positions
  and colours, and `query`/`assert` to check state. Image commands read the last completed frame
  without stepping, so settle first. Images are in device pixels (`scale` times the logical
  size); `ink` and `screenshot --reference` report logical positions. `perf` counts work and
  reports frame times, but it doesn't sample where time goes, and says nothing about real frame
  rates, input latency or startup. Its times come from a debug build unless you built release.
- **Runs offscreen.** The app draws into a texture at `--size` (1280x800 by default) and takes no
  OS input, so it needs a GPU (a software device will do) but no desktop window. To see it, take
  a `screenshot`.
- **Letting the user follow along.** `start --console` opens a console window that shows each
  command you run, and its result, as it happens. Pass it when the user wants to watch you work. Never run `loopui watch` yourself: it does not return.
- **Background work isn't replayed.** Task work, HTTP and the file system run for real; input,
  frame time, task delays and the local clock are controlled.