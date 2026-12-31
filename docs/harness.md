# Harness

The `loopui` CLI builds an app, runs it offscreen, sends it input and checks the result. An app is
drivable, in Debug and Release, once `App::Configure` sets
`config.Automation = Host::AutomationMode::Launch;`. Use `Attach` for
[live windows](#driving-a-live-window). The default, `Off`, fails with `automation_disabled`.

```sh
loopui start Controls
loopui click open_dialog --wait
loopui assert dialog
loopui screenshot
loopui stop
```

In a checkout of LoopUI, [build it](building.md) once and use the CLI from the build tree
(`build\cmake\windows-x64\harness\Debug\loopui.exe` or `build/cmake/macos-arm64/harness/Debug/loopui`).

## Commands

```text
loopui [--session NAME] <command> [arguments]
```

`loopui help <command>` shows one command's syntax and `loopui --help` shows all of them.

**Apps and sessions**

| Command | Does |
|---|---|
| `start [app\|path] [--no-build] [--restart] [--config Debug\|Release] [--arch x64\|arm64] [--sdk VER\|PATH] [--data-dir DIR] [--size WxH] [--scale N] [--theme light\|dark] [--time live\|stepped] [--clock TIME] [--reduced-motion]` | Builds and starts, or [reloads](#edit-build-look), an offscreen app. Defaults: 1280x800, scale 1 (1–4), dark, live time, a new temporary data directory. |
| `stop` | Quits the app and ends the session. An app that doesn't respond is ended after a few seconds, and the result has `forced: true`. For an attached window, the same as `detach`. |
| `reload` | Runs `App::Shutdown` then `App::Initialize` in the same process, to test cleanup and persistence. |
| `status`, `logs [--tail N]` | The session's app, process and data directory; the app's log and output (50 lines by default). |
| `windows`, `attach PID\|APP\|PATH`, `detach` | See [Driving a live window](#driving-a-live-window). |
| `view [--tail N] [--foreground]`, `gallery [--foreground]` | Open the session viewer or the component gallery, for a person. |

**Projects**

| Command | Does |
|---|---|
| `new <Name> [--path DIR] [--sdk VER\|PATH] [--no-build]` | [Makes an app](#making-an-app). |
| `build [app] [--config C] [--arch A] [--no-hot-reload] [--keep-going] [--sdk VER\|PATH]` | Installs the pinned SDK if needed and builds. |
| `test [app] [file\|dir ...] [--only TEXT] [--no-build] [--config C] [--arch A] [--sdk VER\|PATH]` | Runs [`.test` files](#tests). |
| `sdk [list \| install [ver] \| upgrade [ver] \| remove <ver>]` | Manages [SDKs](#upgrading-loopui). |
| `docs [topic\|symbol [query]] [--raw] [--sdk VER\|PATH]` | Lists or prints guides, filters a guide's `##` sections by `query`, or finds a symbol in the API reference. |
| `doctor`, `version` | Check the toolchain; report the CLI, protocol and SDK versions. |

**Input**

| Command | Does |
|---|---|
| `click <target> [--button B] [--count N] [--modifiers A+B]` | Clicks. `--count 2` double-clicks. Returns [`activated`](#activated). |
| `hover <target>` | Rests the pointer on the target. |
| `drag <target> --to <id> \| --by DX,DY [--modifiers A+B]` | Drags with the left button. |
| `drop <target> [payload] [--hold]`, `drop --leave` | [Drops something from another app](#drops-from-other-apps). |
| `type [target] <text>` | Clicks the target, if given, then types at the caret or over the selection. `\n` and `\t` press Enter and Tab. At most 8192 UTF-16 units. |
| `key <chord>`, `key --action <id> [--modifiers M]` | Presses a [key](#keys). |
| `scroll <target> [up\|down\|left\|right [N]] [--by DX,DY] [--unit pixel\|line] [--phase P] [--modifiers M]` | Scrolls 300 px or 3 lines by default. |
| `scroll --into-view <target>` | Scrolls ancestors until the target is visible. |
| `magnify <target> [--delta F] [--phase P] [--modifiers M]` | Pinches to zoom. |
| `pointer <move\|down\|up> X,Y [--button B] [--modifiers A+B]` | Sends raw pointer input. Finish the press before a targeted action (`pointer_busy`). |
| `touch <down\|move\|up\|cancel> <id> X,Y [--modifiers A+B]` | Sends raw touch input for contact 1–65535. |

`--phase` is `none`, `began`, `changed`, `momentum`, `ended` or `cancelled`. `click`, `hover`, `drag`
and `drop` take `--offset X,Y`, a point from the target's top-left instead of its centre.

**Inspection**

| Command | Does |
|---|---|
| `query [target] [--depth N] [--fields a,b.c] [--interactive] [--diagnostics]` | Returns the [elements](#reading-the-ui) that match, or the whole UI. |
| `assert <condition>` | Checks a [condition](#targets-and-conditions) once. |
| `wait [condition] [--timeout-ms N]` | Waits for a condition, or for the app to [settle](#waiting). 5 s by default, 300 s at most. |
| `screenshot [target] [--out PATH]` | Saves the last frame, or the target, as a PNG. |
| `screenshot [target] --reference PNG [--origin X,Y] [--tolerance N] [--out PATH]` | Counts pixels that differ from a reference and saves an image of the differences. |
| `ink [target] [--tolerance N]`, `ink --at X,Y` | The logical bounds of what is drawn in the target; the colour at a point. |
| `perf ...` | Counts the app's [work](#perf). |

**The app's surroundings**

| Command | Does |
|---|---|
| `resize WxH` | Resizes the viewport, in logical pixels. |
| `prefer [theme light\|dark \| scale N \| motion full\|reduced]` | Changes or reports a system setting. An app with its own theme keeps it and reports `themeOverridden`. |
| `clock [set TIME]` | Reports or sets the app's local time, such as `2026-01-15T09:30`. |
| `step N [--delta-us N]` | Skips 1–600 frames ahead (60 is about a second). |
| `desktop files PATH[,PATH...]`, `desktop button INDEX`, `desktop cancel\|fail\|accept` | Scripts the next dialog, or the opening of an external target. Unscripted requests return `Unsupported`. |
| `http ...`, `files ...` | Script [HTTP and files](#http-and-files). |

### Options for actions

Input commands and `resize` take `--wait`, which waits for the UI to settle after the action. The
result has `settled`, `frames` and, if the app was still busy, `reasons` and `requesters`.

`--observe ID` adds an element's state to `result.observed`, for actions and `wait`. If `observed` is
null, `hint.observation` says why. The action still succeeded, so don't repeat it.

<a id="activated"></a>
**`activated: false`** from `click`, `pointer up` or `touch up` means no control received the click.
Check the state before retrying. `true` doesn't say what the app did, so assert the effect.

### Keys

Key names and chords look like `enter`, `escape`, `arrow-down`, `page-up`, `a`, `A`, `+`, `Primary+s`
and `Shift+Tab`. `Primary` is Ctrl on Windows and Cmd on macOS. Write shortcuts with a lowercase letter:
`Primary+S` means `Primary+Shift+s`.

Some editing shortcuts differ between platforms. `key --action edit.deleteWordPrevious` presses
whatever the action is bound to; add `--modifiers Shift` to select. An unknown id fails and lists
the `available` ones.

### Scripts

`run FILE` or `run -` (stdin) runs one command per line over one connection, without the `loopui`
prefix. Quote with `"..."` (escapes `\"`, `\\`, `\n`, `\t`) or `'...'` (literal); `#` starts a comment
line. A script stops at the first failure unless given `--keep-going`.

### Sessions

Each `--session NAME` (default `default`) is a separate app instance. Build trees have separate
sessions, but agents sharing one tree need a name each. Offscreen apps need no desktop. Their log,
output (`output.txt`), screenshots and user folders are in the data directory.

Stdout and stderr go to `output.txt`, so a Windows app that spawns ConPTY children must set
`STARTF_USESTDHANDLES` with null handles.

## Edit, build, look

Run `loopui start` after each change. It rebuilds the app, then hot-reloads or restarts it. In-memory
state resets; the data directory and launch settings stay. Without a name it reuses the session's
last app, or the one in `loopui.json`.

`compilerErrors` and `compilerWarnings` list up to 20 diagnostics with `file`, `line`, `column` and
`message`. `outputPath` has the full log. `--no-build` runs the existing binary, or fails with
`stale_build` if a source, named in `changed`, is newer.

### Hot reload

Debug builds of SDK apps swap the app's code into the running process and return `"reloaded":true`.
In a checkout, build with `-HotReload` or `--hot-reload`. `start` restarts the app instead when you pass
`--restart` or change a launch setting, when framework source changed, or when the reload fails.
Pass `--restart` after changing resources, manifests or CMake files. See
[what apps must clean up](writing-an-app.md#hot-reload).

## Targets and conditions

A target is an element ID from the code, such as `S("field")`. Actions and assertions need exactly one
match.

```sh
loopui click save
loopui click --name "Open dialog"
loopui click --id primary --type button
loopui click --type collectionRow --text media --in dir_tree
loopui query --path page/fields/row/field
```

| Option | Matches |
|---|---|
| `--id`, `--type`, `--name` | The ID, component type or accessible name. |
| `--text` | An element showing exactly this text. With `--type`, one of that type that shows or contains it. |
| `--in ID` | Only elements inside `ID`. |
| `--path` | The exact chain of IDs from the root. Can't be combined. |
| `--element 0x...` | An `elementId` from a query. |

`missing_target` lists close `suggestions`. `ambiguous_target` lists the `matches` with their paths.

A condition is a target, then nothing or `exists`, `missing`, or a property, operator and value:

```text
assert dialog
wait toast:1 missing
assert field value == "Hello"
wait count text >= 3
assert title text contains Draft
assert __root geometry.border.width >= 900
```

- Operators: `==`, `!=`, `<`, `<=`, `>`, `>=` and `contains` (substring or array member). Quote `<`
  and `>` in PowerShell, but not in scripts.
- Properties are read from the element (`geometry`, `style`, `state`, `scroll`, ...) or its `data`, so
  `value` means `data.value`. Write out `data.style` where the names clash. See
  [the fields](ui.md#frame-capture).
- Values are parsed as JSON if possible. A string property also matches the text as given.
- Omitted properties have their default. An unknown one fails with `unknown_property` and a
  `suggestion`.

### Reading the UI

Start with `query --interactive`: it lists the visible controls with their id, name, state and value,
with text cut to 120 units. `--fields value,geometry.border` picks properties, and `--depth N` limits
descendants. `--diagnostics` lists elements with layout problems.

To replace a field's text, leave the target off `type`, so that it doesn't click and lose the selection:

```text
click field
key Primary+a
type "Release candidate" --observe field
```

To drag a slider, pass its `thumbOffset` as `--offset`. `travel` is the distance in pixels from `min`
to `max`.

Images are in physical pixels, and reported positions in logical ones. At scales such as 1.5 a position can be
a fraction, such as `10.667`; pass it back as it is, since points and offsets take decimals. `--tolerance` is the largest
difference per channel (0–255) that counts as equal. A reference is the size of the compared region, or a
whole frame.

## Waiting

Offscreen apps run in real time between commands, so use `wait` instead of sleeping. Toasts and
tooltips can expire in between: check them in the same script, or use `start --time stepped`, which
stops time between commands.

An app has settled when it needs no more frames, its event queue is empty, and no one-shot task, HTTP
request or [reported work](services.md#work-the-app-runs-itself) is outstanding. Not waited for:

- Threads and child processes the app doesn't report. Wait for a result in the UI.
- Periodic tasks, UI timers such as a tooltip's delay, and
  [decorative animation](styling.md#motion--surface-material).

A `wait` that runs out fails with `settle_timeout`, listing the `reasons`, `requesters` and `work`.

## When an action is refused

Actions do what a person could. A refusal is usually a problem in the UI.

| Error | Meaning |
|---|---|
| `disabled_target`, `invisible_target`, `transformed_target` | The target can't be used as it is. |
| `clipped_target` | It is outside the visible area. Pass `scrollDelta` to `scroll` on `scrollTarget`, or use `scroll --into-view`. Virtualized items must be scrolled into the tree first. |
| `blocked_target` | `blockedBy` covers it. |
| `moving_target`, `moved_target` | It didn't hold still, or content that arrived late moved it. Reserve the space. |
| `unsupported_target`, `not_drop_target` | It doesn't take this input. |
| `not_text_target`, `read_only_target`, `focus_failed`, `focus_changed` | It isn't an editable field (see `textTargets`), or focus moved while typing. |
| `outside_target`, `outside_frame` | The offset or end point is out of bounds. |

## Tests

Put `.test` files in a `tests` directory beside the app's `CMakeLists.txt`:

```text
# Lines before the first test run at the start of every test in the file.
click --name Inputs --wait

test "End moves the slider to the top" --size 900x600 --reduced-motion
click volume_slider --wait
key end --wait
assert volume_slider value == 100
```

```sh
loopui test                              # every test
loopui test Controls tests/pages.test    # some files
loopui test --only overlays              # titles containing the text
```

Each test runs in a new app with fresh data, stepped time and [HTTP offline](#http-and-files), in the
session `test`. It stops at the first failure and fails with `unclean_exit` if the app doesn't quit
cleanly. A test takes `--size`, `--scale`, `--theme`, `--clock` and `--reduced-motion`. Paths are relative
to the file. Syntax errors in any file fail with `invalid_test` before anything runs.

A failure reports the `line`, `command`, `error`, a `screenshot` and the `dataDir`. On Windows, stop other
sessions of the app first, since a running executable can't be rebuilt.

`loopui_add_app(... TESTS ...)` [registers the tests with CTest](writing-an-app.md#adding-loopui-to-your-build).

## HTTP and files

These are framework hooks, not a sandbox: native APIs and explicit paths still reach real files and
servers.

```text
http route https://api.example.com/items* --json '{"items":[]}' --headers '{"ETag":"v2"}'
http route https://api.example.com/avatar.png --body avatar.png --times 1
http fail https://api.example.com/save --method POST
http hold https://api.example.com/*
http release --wait
http requests --url *items* --count 1
```

| Command | Does |
|---|---|
| `http route PATTERN [--method M] [--status N] [--json TEXT \| --body FILE] [--headers JSON] [--times N]` | Answers requests whose whole URL matches, `*` being any text. The newest rule wins. |
| `http fail PATTERN`, `http hold PATTERN` | Fails requests, or keeps them pending to show loading states. Held requests don't block settling. |
| `http release [ID]` | Answers held requests by the other rules. With none, they fail. |
| `http offline`, `http live` | Whether unmatched requests fail or use the network. Tests are offline; `start` is live. |
| `http requests [--url PATTERN] [--count N] [--reset]` | Lists requests, or fails unless N match. |
| `files put PATH --from FILE` | Puts a file in the data directory. |
| `files changes [--reset]` | Lists the app's writes, renames and deletes through `FileSystem`, up to 1,024. |

`FileSystem::GetDirectory` returns folders under the data directory's `folders`, such as
`folders/Documents`. Apps can check `UI::IsAutomated()` to leave the real desktop alone.

## Drops from other apps

```text
drop library --files photos/cat.png,photos/dog.png
drop library --url https://example.com/cat.png --image cat.png
drop library --files cat.png --hold
assert library state.dropTarget == true
drop --leave
```

The payload is any of `--files P,P` (paths only, which needn't exist), `--virtual P,P` (names and
bytes), `--url URL`, `--plain TEXT`, `--html HTML` and `--image PNG`. `--hold` keeps the drag over the
target; the next `drop` moves it, and `drop --leave` takes it away. See
[Dropping from other apps](input.md#dropping-from-other-apps).

## Perf

`perf` counts the work done in the frames that commands run. Counts are the same on every machine,
so tests can check them:

```text
test "typing shapes only the field's text" --reduced-motion
type field x --wait
perf --reset
type x --wait
perf field text.shaped == 1
```

| Command | Does |
|---|---|
| `perf --reset` | Starts again from zero. |
| `perf [target] [--top N] [--by COUNT]` | Reports the counts, the `busiest` elements and frame `timings`. A target limits it to a subtree. |
| `perf [target] <count> <op> <number>` | Checks one count. |

| Count | Counts |
|---|---|
| `frames`, `requested.any`, `requested.<reason>` | Frames built, and those that asked for another (`input`, `animation`, `decorative`, `layout`, `window`). |
| `elements.live`, `.built`, `.created`, `.retired` | Elements now, built in all frames, new, and dropped. |
| `states.live`, `.created`, `.released`, `.change` | Component states. |
| `layout.computed`, `.cached` | Sizes worked out, and reused. |
| `text.requests`, `.shaped`, `.cacheResets`, `glyphs.rasterized` | Strings laid out and shaped, full caches emptied, and glyphs drawn. |
| `text.indexed`, `.paragraphs`, `.widthProbes`, `.widthUnits`, `.runHits`, `.runMisses`, `.runEvictions` | Text editor work: text indexed, paragraphs laid out, widths measured, and shape cache use. |
| `text.markdownLines` | Lines of Markdown parsed. |
| `draw.calls`, `.instances`, `.pathTriangles` | Drawing recorded. |
| `shader.passes`, `.snapshots`, `.pixels`, `.pipelineCreates`, `.surfaceCreates`, `.surfaceReuses`, `.surfaceReleases` | Shader passes, captures and textures. |
| `memory.framePeak`, `.committed`, `.committedChange`, `.shaderTextures`, `.shaderTexturesPeak` | Bytes. `memory.pools` lists UI pools. |

Background threads aren't counted. Timings vary between runs, so they can't be checked: read them from
a Release build.

## Driving a live window

An app with `AutomationMode::Attach` can share its open window, with its real data.

```sh
loopui windows
loopui --session live attach 1234
loopui --session live type field Hello --observe field
loopui --session live detach
```

`attach` takes a PID, the name of a running or built app, or an executable's path, and asks the
[app for approval](writing-an-app.md#automation), which expires after 60 s. Access ends with `detach`,
`stop`, app exit, revocation or 10 minutes without a command. Detaching never closes the window.

Approval covers the CLI and session file, not one agent. Any process in your account can use the
session, so treat its file as sensitive.

**The person has priority.** Their clicks, typing and scrolling interrupt an action; moving the mouse
doesn't.

| Error | Do |
|---|---|
| `user_active` | Run `wait --user-idle`. |
| `interrupted` | Wait, then check the state: the action may have partly happened. |
| `observation_required` | Look again with `query`, `screenshot` or `wait --user-idle --observe ID`, then decide. |

**Differences from offscreen.** Time is real, so `perf` isn't deterministic. `clock` and `prefer` only
report, and `http requests` and `files changes` start at the attach. `reload`, `resize`, `logs`,
`desktop`, `step`, `pointer`, `touch`, `drop`, `files put` and HTTP scripting fail with
`attach_unsupported`.

## Making an app

`loopui new Notes` makes a counter app with tests, a CI workflow and an `AGENTS.md`, pins the SDK in
`loopui.json`, then builds and tests it. The name has letters, digits and `_`, and can't start with
`LoopUI`. From a checkout, `loopui.json` records its path; `loopui sdk upgrade` pins a release.

## Upgrading LoopUI

```sh
loopui sdk upgrade            # the newest stable release
loopui sdk upgrade 0.2.0      # or a named one, newer or older
loopui test
```

This verifies the release's checksum, installs it under `LOOPUI_HOME/sdk` and updates `loopui.json`. Before
1.0, minor releases can change APIs; see [CHANGELOG.md](../CHANGELOG.md). Name a prerelease to get it, and
use the install command on its release page for the matching CLI.

`protocol_mismatch` means the CLI and app differ in `protocolVersion`. Stop sessions, then update
the older one and rebuild.

## Output and exit codes

Each command prints one JSON line: `{"ok":true,"frame":N,"result":...}` or
`{"ok":false,"frame":N,"error":{"code":"...",...}}`.

| Exit | Meaning |
|---|---|
| `0` | Success. |
| `1` | The app refused the command or a check failed. It is still running. |
| `2` | Bad arguments, or a build, launch, session or connection error. |

After a `timeout` the action may still have happened: query before repeating it.

### When the app crashes

`app_exited` includes `crash` and the ends of the log and output. The app is stopped: fix it and run
`start` again.

| Member | Meaning |
|---|---|
| `at` | The innermost line of the app's own code. Start here. |
| `kind` | `fail` for a [framework check](architecture.md#failing), or the fault, such as `access_violation`. |
| `message`, `expression`, `check` | What the check found, and where. |
| `detail` | The address read, written or executed. Near zero is a null pointer. |
| `phase`, `element`, `parent`, `after` | What the app was doing, the last element built, and the command running. |
| `memory` | In Debug, a use of frame memory after its reset. |
| `stack`, `reportPath` | The stack, innermost first, and the full report. |

Without `at`, a state or arena was usually released in `Build` before the renderer read it. Names need
the `.pdb` beside the executable on Windows, or the `.dSYM` or object files on macOS.
