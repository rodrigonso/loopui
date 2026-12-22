# Harness

The `loopui` CLI lets agents and scripts inspect an app, send input and assert on the result.
For offscreen automation, set `config.Automation = Host::AutomationMode::Launch;` in
`App::Configure`. The default `Off` rejects `start` with `automation_disabled`. For
[live windows](#driving-a-live-window), use `Attach` and [configure permissions](writing-an-app.md#automation).
On macOS, LoopUI sets `LSUIElement` in generated app bundles so offscreen apps stay out of
the Dock and Cmd+Tab from launch. Include the same key in custom bundle plists.

Build the repository once with `tools/build.ps1` or `tools/build.sh`. Beside the CLI,
`loopui-apps.json` maps target names to executables, sources and build commands.
After that, `loopui start` rebuilds just the app target.

```powershell
$loopui = '.\build\cmake\windows-x64\harness\Debug\loopui.exe'

& $loopui start Controls
@'
type field "Typed by a script"
assert field value == "Typed by a script"
click open_dialog
wait dialog
'@ | & $loopui run -
& $loopui screenshot
& $loopui stop
```

The app keeps running in real time between commands until `stop`, so there is no need to sleep and
then step frames. A toast or tooltip may be gone by the next command: `wait` for it in the same `run`
script, or use `start --time stepped`, which holds time still between commands.

Use `run FILE` or `run -` (stdin) to execute several commands over one connection.

## Commands

`loopui help drag`, `loopui drag --help` and `loopui drag -h` show just that command's syntax
and relevant options. `loopui --help` prints the full reference. Help works without connecting
to an app, including with `--session NAME`. If an installed CLI lacks a command, compare `loopui version`
with `& $loopui version` using the build-tree path above.

```text
loopui [--session NAME] <command> [arguments]
```

(`--session NAME` may appear before or after the command on any session-scoped command.)

| Command | Does |
|---|---|
| `start [app\|path] [--no-build] [--restart] [--config Debug\|Release] [--arch x64\|arm64] [--sdk VER\|PATH] [--data-dir DIR] [--size WxH] [--scale N] [--theme light\|dark] [--time live\|stepped] [--clock TIME] [--reduced-motion]` | [Builds and starts or reloads](#edit-build-look) an offscreen app and waits for its first frame. Defaults: 1280x800 logical pixels, scale 1 (range 1–4), dark theme, `--time live`. |
| `windows` | List opted-in windows for this user across projects without requesting access. |
| `attach PID` | Ask to drive a [live window](#driving-a-live-window) by process ID. |
| `attach APP` | Ask to drive the one running window named APP. If none is registered, open the built app. |
| `attach PATH` | Open the specified executable in a new window and request access. Does not build. |
| `detach` | Revoke the session's access and forget the window without quitting it. |
| `stop` | For attached windows, the same as `detach`. Otherwise asks the launched app to quit, waits for exit (forcing termination after 10 s only for a verified app), then removes the session's files. If the CLI cannot confirm exit, it reports an error and keeps the session for retry. |
| `reload` | Reloads the running app in place (`App::Shutdown` → `App::Initialize`), keeping the same process and data directory. In a [hot-reload](#hot-reload) build it also unloads and reloads `<App>_module` (`"moduleReloaded":true`) and runs reload-safety checks; in a static build it cycles the app context in place (`"moduleReloaded":false`). Usable in `run` scripts and `.test` files to test reload hygiene and persistence. |
| `build [app] [--config Debug\|Release] [--arch x64\|arm64] [--no-hot-reload] [--keep-going] [--sdk VER\|PATH]` | Ensures the pinned SDK from `loopui.json` is installed under `LOOPUI_HOME` and builds the project (or builds a named app target from the manifest). Debug builds enable [hot reload](#hot-reload) by default unless `--no-hot-reload` is passed; Release builds stay static with full LTO. |
| `test [app] [file\|dir ...] [--only TEXT] [--no-build] [--config Debug\|Release] [--arch x64\|arm64] [--sdk VER\|PATH]` | Builds the app and runs its `.test` files, each test in a fresh app with fresh data, in the session `test`. In a project with `loopui.json`, `app` defaults to the project's app. See [Tests](#tests). |
| `new <Name> [--path DIR] [--sdk VER\|PATH] [--no-build]` | Makes a new app from LoopUI's template with `loopui.json`, then builds it and runs its tests. It takes no session. See [Making an app](#making-an-app). |
| `sdk [list \| install [ver] \| upgrade [ver] \| remove <ver>]` | Lists installed source SDKs under `LOOPUI_HOME` (along with the active SDK's `path` and `docs`), installs (SHA-256 verified) or removes a release, or upgrades `loopui.json` to the newest (or named) release. See [Upgrading LoopUI](#upgrading-loopui). |
| `docs [topic\|symbol [query]] [--raw] [--sdk VER\|PATH]` | Lists guides in the active SDK's `docs/` directory, reads a guide, filters its `##` sections by `query`, or searches the compiler-generated `api.md` reference directly when given a symbol/header name (for example `loopui docs TextInput --raw` or `loopui docs api TextInput --raw`). `--raw` prints plain text/Markdown instead of JSON. |
| `doctor` | Checks the local toolchain (CMake, Ninja, LLVM/Windows SDK or Xcode, git, curl, tar) and installed SDKs. |
| `version` | Reports the CLI version, automation `protocolVersion`, `LOOPUI_HOME`, and the active project's SDK from `loopui.json`. Also `--version`. |
| `status` | Reports the session's app, process ID, endpoint and data directory, or `running: false`. |
| `logs [--tail N]` | The last N lines (default 50) of the app's log and of its captured stdout/stderr. |
| `view [--tail N] [--foreground]` | Opens a detached live LoopUI window to watch and switch between active sessions across scopes (or attach directly to `--session NAME`), displaying the offscreen frames and recent activity log (default 50 entries) until closed. Pass `--foreground` to keep the process attached to the calling terminal. |
| `gallery [--foreground]` | Opens Gallery. Use the dock button beside the logo to toggle the sidebar. Press Ctrl+K (Cmd+K on macOS) to search by example, page or category and Enter to open the first match. Pass `--foreground` to stay attached to the terminal. |
| `resize WxH` | Resizes the app's viewport, in logical pixels, and returns the size it took. |
| `prefer [theme light\|dark \| scale N \| motion full\|reduced]` | Changes one system setting while the app runs, as a person would in the OS's settings, and returns them all: `systemTheme`, `effectiveTheme`, `themeOverridden` (plus `appTheme` when the app overrides the system theme), `scale`, and `motion`. An app that follows the system switches theme; one set to its own theme keeps it and reports `themeOverridden: true`. `scale` (1 to 4, such as 1.5) keeps the logical size, so screenshots grow. Without arguments, it only reports. Takes `--wait`. The settings last until the app restarts; `start` takes them as options. LoopUI has no text-size or locale setting to vary. |
| `desktop files PATH[,PATH...]`, `desktop button INDEX`, `desktop cancel`, `desktop fail`, `desktop accept` | Script the next desktop request. Button indices are zero-based; `accept` is for opening or revealing external targets. A later command replaces an unused response. Without a script the result is `Unsupported`. No native windows or external apps open. |
| `clock [set TIME]` | Reports the app's local time, `{"now":"2026-01-15T09:30:00.016"}`, or sets it: `clock set 2026-01-15T09:30` (`:SS` optional, or a date alone for midnight). It moves with [the app's time](#how-it-drives-the-app), so `step 60` moves it a second. `start --clock TIME` sets it from the first frame; otherwise it starts at the system's time. Takes `--wait`. |
| `http route PATTERN [--method M] [--status N] [--json TEXT \| --body FILE] [--headers JSON] [--times N]`, `http fail PATTERN`, `http hold PATTERN`, `http release [ID]`, `http offline \| live`, `http requests [--url PATTERN] [--count N] [--reset]` | Answer, fail or hold the app's HTTP requests, and list them. See [HTTP and files](#http-and-files). |
| `files changes [--reset]`, `files put PATH --from FILE` | List the files the app wrote, renamed or deleted, or put a file in the data directory. See [HTTP and files](#http-and-files). |
| `run <file\|-> [--keep-going]` | Runs commands from a file, or stdin with `-`, one per line, over one connection. |
| `query [target] [--depth N] [--fields a,b.c] [--diagnostics] [--interactive]` | With no target, the full UI snapshot. With one, every element the target matches (possibly none), with their logical descendants down to `--depth` levels (0 by default; unlimited with `--interactive` or `--diagnostics`). `--diagnostics` returns only elements that have layout diagnostics (`[]` when clean). `--interactive` summarizes visible controls and their state unless `--fields` is specified. `--fields` accepts the same property paths as `assert`. |
| `screenshot [target] [--out PATH]` | Saves the last frame, or the target's border box, as a PNG. |
| `screenshot [target] --reference PNG [--origin X,Y] [--tolerance N] [--out PATH]` | Instead counts the pixels of the frame, or the target's border box, that differ from a reference image, and writes an image of the differences to `--out`. |
| `ink [target] [--tolerance N]` | The logical bounds of everything drawn in the target's content box (or the frame) that differs from its background, the colour most common along its edge. |
| `ink --at X,Y` | The `#rrggbbaa` colour at a logical position. |
| `click <target> [--button B] [--count N] [--modifiers A+B]` | Aims the pointer, confirms routing, presses and releases a button (left by default; `right`, `middle`). `--count 2` is a double-click and `3` a triple-click, the presses a frame apart. Returns [`activated`](#activated). |
| `hover <target>` | Rests the pointer on the target and steps until the hover lands, without pressing anything. |
| `drag <target> --to <id> \| --by DX,DY [--modifiers A+B]` | Presses the left button on the target, moves in steps to the centre of the `--to` element or by `DX,DY` logical pixels, rests a frame and releases. Returns `{"from":{x,y},"to":{x,y}}`. |
| `drop <target> [--files P,P] [--virtual P,P] [--url URL] [--plain TEXT] [--html HTML] [--image PNG] [--hold]` | Drags what another app would offer in over the window, to the target, and drops it: file paths, virtual files (a file's name and bytes, as a browser offers an image), a URL, plain text, HTML, a PNG image, or several at once as a browser does. Returns the element that took it as `target`, `at`, and the `kinds` it carried. `--hold` leaves the drag over the target, to check its highlight; a later `drop` moves it on, dropping what it holds unless given something new, and `drop --leave` carries it away. See [Drops from other apps](#drops-from-other-apps). |
| `type [target] <text>` | Clicks the target first, or uses the active editor without clicking. Inserts at the caret or replaces the current selection. `\n` and `\t` press Enter and Tab. |
| `key <chord>` | Presses and releases a key: `enter`, `escape`, `arrow-down`, `a`, `A`, `+`, `Primary+s`, `Shift+Tab`. |
| `key --action <id> [--modifiers M]` | Presses the chord an action is bound to on this platform, such as `edit.deleteWordPrevious` (Ctrl+Backspace on Windows, Option+Backspace on macOS); `--modifiers Shift` extends a selection. The result gives the `chord`. |
| `scroll <target> [up\|down\|left\|right [N]] [--by DX,DY] [--unit pixel\|line] [--phase P] [--modifiers M]` | Scrolls by pixel (default) or line deltas (`--by DX,DY`, positive right and down), or by a direction (`up`, `down`, `left`, `right`) with an optional positive distance (default 300 px or 3 lines), with optional gesture phase (`none`, `began`, `changed`, `momentum`, `ended`, `cancelled`). |
| `scroll --into-view <target>` | Scrolls scrollable ancestors so `<target>` is brought into view, returning `{"scrolled":bool,"delta":{"x":N,"y":N}}` (or `clipped_target` if it cannot be scrolled into view). Takes `--wait`. |
| `magnify <target> [--delta F] [--phase P] [--modifiers M]` | Sends a pinch-to-zoom magnify event (`--delta` fractional scale change, e.g. `0.25`) with optional gesture phase. |
| `pointer <move\|down\|up> X,Y [--button B] [--modifiers A+B]` | Raw pointer input in logical pixels, for a gesture the commands above don't make: holding a press while checking the UI, or a click on empty space. `up` returns [`activated`](#activated). |
| `touch <down\|move\|up\|cancel> <id> X,Y [--modifiers A+B]` | Raw touch contact input in logical pixels (contact `id` 1-65535), for testing 1-finger touch scroll/momentum, taps, `TouchAction::None` surfaces, and 2-finger pinch/pan gestures. `up` returns [`activated`](#activated). |
| `wait [condition] [--timeout-ms N]` | Steps until the condition holds, or with none until the app [settles](#how-it-drives-the-app). `--timeout-ms` takes up to 300000 and defaults to 5000. Returns `{"frames":N}`. |
| `wait --user-idle [--observe ID] [--timeout-ms N]` | In a [live window](#driving-a-live-window), wait for human gestures to end and 500 ms of quiet. Returns `frames` and, if requested, `observed`, or `user_active` at the limit. |
| `step N [--delta-us N]` | Skips exactly 1-600 frames ahead (default 16667 µs each), whatever happens. To see a result, use `wait`. Returns `{"frames":N}`. |
| `assert <condition>` | Checks the condition once, without stepping. |
| `perf [target] [--top N] [--by COUNT]` | Reports the work the app has done since it started or the last reset, the elements that did the most of it, and frame times. With a target, the counts of the elements in its subtree. See [Perf](#perf). |
| `perf [target] <count> <op> <number>` | Checks one count, once, without stepping: `perf text.shaped == 0`. |
| `perf --reset` | Starts counting again from zero, and returns how many `frames` it had counted. |

`click`, `hover`, `drag` and `drop` take `--offset X,Y`, a point in the target's hit area from its top-left,
instead of its centre: to double-click a word in a wide field, or grab a row by its edge.

**Reading `query --interactive`.** Each entry has `id`, `type`, `elementId`, a `name` when available,
and a `path` if the ID occurs more than once in the full tree. Flags such as `disabled`, `selected`,
`clipped`, `scrollable`, `draggable` and `droppable` describe the target. Values include defaults
like `on:false` and `step:0`. Text previews are limited to 120 UTF-16 units. Use `--fields data`
for full values. A `group:true` entry summarizes its children: for example, a segmented button's
`activeIndex`, a calendar's `month`, `selected` and `selectedEnd`, or a split view's `position`
and `available` space. Date range pickers show `start` and `end`. For tabs, inspect `reorderable`
and `tearOut` separately: a draggable tab need not support both.

`focused:true` includes both `keyboardFocus:"hot"` (keyboard navigation) and `"active"` (editing
when on an editor). Check `caret`, `selectionStart` and `selectionEnd` on the editor. To replace
text, **omit the target on the final `type`** so a second click doesn't reset the selection:

```text
click field
key Primary+a
type "Release candidate" --observe field
assert field value == "Release candidate"
```

For sliders, use `thumbOffset` (`lowOffset` and `highOffset` for a range) directly with `--offset`.
An offset is omitted if the thumb centre is outside the hit area. `travel` is the logical pixel
distance from `min` to `max`, excluding labels and thumb padding. Increasing values move right
or, for `vertical:true`, up. For a 0–100 slider with `travel:160` and `thumbOffset:{"x":72,"y":14}`,
`drag volume --offset 72,14 --by 40,0 --wait` increases the value by 25, subject to bounds and `step`.

`click`, `hover`, `drag`, `drop`, `type`, `key`, `scroll`, `magnify`, `pointer`, `touch` and `resize` accept `--wait`, which settles after the
action. Use it after anything that animates (opening a modal, smooth scrolling) instead of
guessing a frame count. The result then says whether the app got there:
`{"settled":true,"frames":N}`, or `{"settled":false,"frames":600,"reasons":[...],"requesters":[...]}` when
it was still busy at the [limit](#how-it-drives-the-app). For slower work, give the wait its own:
`click build --wait --timeout-ms 60000`. An app that never settles is not an error, since the
action happened; a plain `wait` that runs out is.

<a id="activated"></a>
**`activated`** in the result of `click`, `pointer up` and `touch up` says whether a control
received the click. `false` means the input was delivered but nothing was clicked, for example
because the control was disabled between the press and the release: check the app before clicking
again. `true` doesn't say what the app did with the click, so assert its effect as well. A drag
isn't a click, even one through an open menu that chooses an item.

**`--observe ID`** adds one element's state to `result.observed` after any of the actions
above or any `wait`. For example, `click increment --wait --observe count` returns the
count label's `text` alongside `settled` and `frames`. The summary follows `query --interactive`
but also works on non-interactive elements. For text longer than the 120-unit preview,
use `query field --fields value` or `assert field value == "..."`.

`--observe` reads the last frame without waiting for the ID to appear. To wait first, use
`wait dialog --observe field`. If `observed` is `null`, `hint.observation`
gives the `id` and `code` (`missing_target`, `ambiguous_target` or `user_active`).
**The command succeeded.** Inspect again rather than repeating the action.

**Keys.** `key` types the way a US keyboard does. Key names (`enter`, `page-up`) are
case-insensitive; `left`, `right`, `up` and `down` are shorthand for the `arrow-` names.
One character is sent as given. An uppercase letter adds Shift, and a shifted
symbol such as `+` or `?` implies it; Shift on a symbol gives its shifted symbol, so `Shift+=` is
`+`. A key that produces text, including `space` and the numpad digits and operators, also types
it, as a native text event would, unless Control, Alt or Super is held. Shortcuts take a
lowercase letter: `Primary+S` is `Primary+Shift+s`.

Text editing shortcuts differ between platforms beyond `Primary`: deleting a word is
Ctrl+Backspace on Windows and Option+Backspace on macOS, and the end of a document is Ctrl+End
on Windows and Cmd+Down on macOS. A test meant for both presses the action instead, with
`key --action edit.deleteWordPrevious`, which sends the action's first binding, including one
the user rebound. The built-in editing actions are `edit.moveWordPrevious`, `edit.moveWordNext`,
`edit.moveLineStart`, `edit.moveLineEnd`, `edit.moveDocumentStart`, `edit.moveDocumentEnd`,
`edit.deleteWordPrevious` and `edit.deleteWordNext`, among others; an unknown id fails with
`unknown_action` (exit 2) listing the `available` ones, and an action with no binding with
`unbound_action`.

**Scripts.** A `run` script has one command per line, without the `loopui` prefix. Arguments
are separated by spaces; `"..."` quotes with the escapes `\"`, `\\`, `\n` and `\t`, and `'...'`
quotes literally. Blank lines and lines starting with `#` are skipped. If stdin contains no
commands, `run -` reports `invalid_arguments` (exit 2). Every command uses the
script's `--session` and prints its own result with a `line` number. The script stops at the
first failure unless `--keep-going`, and exits with the worst code of its lines. A script cannot
`run` another, or `view`, `build`, `test`, `new`, `sdk`, `docs`, `doctor`, or `version`; neither can a test.

**Smaller output.** `--fields` always includes `id` and `elementId`. It resolves each requested
property like `assert`, including defaults, and preserves the spelling you requested: `value`
returns `"value":"Hello"` while `data.value` returns `"data":{"value":"Hello"}`. Element fields
take precedence, so use `data.style` for a text component's own style. Request a specific leaf
such as `style.opacity` to include its default even when the snapshot omits it from `style`.

```text
query field --fields value,caret,readOnly
query --type text --fields text,geometry.border
```

Each element omits fields it doesn't support. If a path matches none of the returned elements,
`hint.unknownFields` lists it and `hint.suggestions` offers corrections such as
`{"bounds":"geometry.border","data.valeu":"data.value"}`. If any path lacks a suggestion,
`hint.availableFields` lists the top-level element fields. An empty result has no field hints.
`query --depth N` keeps elements at most N logical levels below the top of the tree or, with
a target, adds the descendants of each match down to N levels.

**Images.** Image commands work in the last completed frame's physical pixels and report
positions in logical pixels, with the frame's `scale`. Images go to `--out`, or to numbered files
under the data directory's `screenshots` folder. `--tolerance` is the largest per-channel
difference (0-255) that still counts as the same colour. `screenshot --reference` returns
`differentPixels`, `totalPixels`, `ratio`, the logical `bounds` of the differences, and `diffPath`
when there are any: an image with differing pixels in red over a faint copy of the frame. A
reference the size of the compared region is compared as is; any other is taken to be a whole
frame and read at the region's position, or at `--origin X,Y` in the reference's pixels. A
reference too small for the region fails with `size_mismatch`.

**Sessions.** `--session NAME` (default `default`) selects an independent app instance, so
several apps, or several copies of one, can run at once. A session is a small file under the
user's app-data directory (`LoopUI/sessions/KEY/NAME.json`) recording the executable, process
ID, private endpoint and data directory. `KEY` stands for the `loopui` executable that made the
session, so each build tree keeps its own sessions: agents working in two checkouts, or two
worktrees of one, can both use `default` without reaching each other's apps. Two agents sharing
one build tree still need a `--session` each.

**Offscreen sessions.** `start` needs no desktop window and takes no OS input. Instead of
using your normal app-data directory, it creates a fresh temporary directory
unless `--data-dir` is given. The app's log, its captured stdout/stderr (`output.txt`) and
images (`screenshots/screenshot-N.png`, `screenshots/diff-N.png`) are written there, and the
user's folders the app asks for ([HTTP and files](#http-and-files)) are under `folders`. Because
stdout and stderr are redirected to `output.txt`, Windows apps spawning ConPTY child processes
must set `STARTF_USESTDHANDLES` with null standard handles so children bind to the pseudoconsole
rather than inheriting the log file.

**Watching an agent.** `loopui view` discovers sessions across scopes and attaches automatically
if only one is active. Switch sessions in the title bar or pass `--session NAME` for the current
scope. Each command appends a JSON line (time, command, exit code, frame and result or error)
to `LoopUI/sessions/KEY/NAME.log`.

The footer toggles the **Timeline** without losing its width or filter. Drag its left edge to
resize or double-click to reset. In narrow windows it floats over the canvas; Escape dismisses it.
Filter by **All**, **Actions** (hide probes) or **Errors**. **Clear** removes the displayed history.
Expand a run, then a command to inspect its result. Reduced motion makes both toggles instant.
Long results scroll independently, even at the edges. Scroll over a command header or a result
that fits to move the timeline.

**1:1** (Ctrl+1 or Cmd+1) maps each captured pixel to one display
pixel. **Fit** (Ctrl+0 or Cmd+0) adjusts zoom to the available space. Fractional zooms use
linear filtering. Zooming never changes the app's scale or `screenshot` output.

When no viewer is attached, frame publishing does zero readback work and never perturbs `perf`
counts. The viewer stays open across `stop`, `reload`, and `start` until you close it.

## Driving a live window

`loopui windows` lists opted-in windows by app name, PID and instance ID without reading UI
data or requesting access. Use a separate session (`attach` won't replace a running one).
If `attach APP` returns `ambiguous_window`, choose a PID from the list.

```sh
loopui windows
loopui --session live attach 1234
loopui --session live query --interactive
loopui --session live type field Hello --observe field
loopui --session live screenshot --out window.png
loopui --session live detach
```

**Consent.** Only approve requests you expect. A driver can inspect the UI, take screenshots
and act on real data. The window keeps its files, clipboard, desktop requests and network;
`UI::IsAutomated()` stays false. Apps [deny requests by default](writing-an-app.md#automation)
(`authorization_denied`). Unanswered prompts expire after 60 seconds.

**Lifetime.** One approval covers the session, including subsequent CLI invocations. A new
approval replaces the previous one. Access ends on `detach`, `stop`, app exit, app revocation
or 10 minutes of inactivity. After `authorization_expired`, detach and request fresh approval.
The CLI checks the server PID and instance ID on reconnect to prevent PID reuse. `stop` never
quits or terminates an attached window, even if `attach APP` opened it.

**Trust boundary.** Approvals are bound to the client executable path and a random grant kept
in the local session file, not to an individual AI agent. Treat that file as sensitive. Other
processes with access to your account and the same CLI can use your approved session. The grant
is not in `windows`, `status` or the activity log. Discovery uses per-user registrations under
`LoopUI/windows`, removed at shutdown; entries for dead processes are ignored.

If registration fails, the app logs a warning with the `loopui attach PID` command to use
instead. If the listener fails, the app logs the error, withdraws the window from discovery
and ends any grant. The window stays open; restart the app to enable live automation again.

**Gallery example.** In **Tools → Automation**, copy the agent prompt or run
`loopui attach "LoopUI Gallery"`. Expand **Request details** to review the executable,
PID and timeout. **New requests** controls future access; **Stop sharing** in the top bar
ends the current grant. **Action delay** spaces inputs by 0–1,000 ms independently of
cursor and shortcut feedback. The indicator shows **Typing**, not the characters.

**Human input takes priority.** Clicks, drags, typing, touch, scrolling, pinching and drops
interrupt an attached action immediately. Moving the mouse without pressing a button does not.
You can still inspect the window. App replies report `userActive` and `observationRequired`
in `hint` on success (omitted when both are false) or `error` on rejection.

| Action rejected | What to do |
|---|---|
| `user_active` | A gesture is held or the last input was less than 500 ms ago. Use `wait --user-idle` (5 s by default). |
| `interrupted` | Stop the sequence. A pending press or drag is cancelled without a synthetic release. For `type`, `completedCharacters` counts Unicode characters in completed batches, not necessarily the text inserted. The interrupted batch may have had partial effects. Check the actual value after `wait --user-idle` before retrying. |
| `observation_required` | Inspect the window **after** the quiet period with `query`, `screenshot` or `wait --user-idle --observe ID`, then reassess the next action. A wait without a matching observation, `status` or observing while the user is active does not clear this requirement. |

An observation stays valid across commands until the next human input. Animation frames
don't invalidate it. Nothing replays automatically.

**Differences from offscreen sessions.** `windows`, `attach` and `detach` are standalone.
Targets and action checks are the same as for `start`.

- `wait` and `--wait` run on real time, without advancing timers. `perf` counts real frames and
  is not deterministic.
- `screenshot` and `ink` read the app's last rendered frame, not the desktop. Without `--out`,
  captures go to `loopui-attach-PID` in the temporary directory. Watch the window itself;
  the shared-memory viewer and automatic activity log are for offscreen sessions.
- `clock` and `prefer` report only. `http requests` and `files changes` observe operations while
  connected, not a history of the user's activity before attach. Window request URLs omit query
  and fragment. `reload`, `resize`, `logs`, `desktop`, `clock set`, preference changes, `step`,
  HTTP scripting, `files put`, raw `pointer`, `touch` and external `drop` are refused
  (`attach_unsupported`).

## Edit, build, look

After changing code, one command brings the running app up to date:

```powershell
& $loopui start Controls
& $loopui run nav.txt      # go back to the screen you are editing
```

`start` rebuilds the named target and restarts the app or [hot-reloads](#hot-reload) it.
Omit the name to reuse the session's last app or the project's `app` in `loopui.json`.
Both paths reset in-memory state (`App::Shutdown` → `App::Initialize`) but keep the app's
data directory and launch settings unless you override them.

For SDK projects, `build`, `start` and `test` invoke Ninja directly when the configured
tree matches the SDK, architecture, configuration and hot-reload mode. The SDK build
script handles initial setup and configuration changes. `build` without an app name
still builds all default targets; `build <app>` builds just that target and its dependencies.

`--no-build` or an executable path skips the build. For apps in `loopui-apps.json`, a newer
source, build file or declared `RESOURCES` file causes `stale_build`; `changed` names the file.
Files under the project's `build` directory don't count.

### Hot reload

With [Debug hot reload enabled](building.md#build-options), `loopui start` reuses the
running app when only app sources changed. It invokes Ninja on `<App>_module`, copies
the new library and asks the host to swap it in place. The PID, window, graphics device,
data directory and environment stay the same.

A successful hot reload returns `"reloaded":true` alongside `"pid"` and `"buildMs"`. `loopui start`
automatically falls back to a full stop, rebuild and restart when:

- `--restart` is passed (for example after changing `.rc` resources, manifests or CMake files),
- a launch setting changed (`--size`, `--scale`, `--theme`, `--time`, `--clock`, `--reduced-motion`,
  `--data-dir`); equivalent values such as `--scale 1.5` and `--scale 1.50` reuse the process,
- a framework source file changed (in a framework checkout),
- the previous process is no longer running, or
- the in-process reload fails.

See [Hot reload in Writing an app](writing-an-app.md#hot-reload) for lifecycle cleanup rules and
how CMake forwards libraries, includes, defines and `.rc` files between `<App>` and
`<App>_module`.

### Build diagnostics

`start` reports `buildMs` and, if applicable, `compilerWarnings` and `compilerWarningCount`.
`build_failed` leaves the app stopped and includes the build's `exitCode`, `compilerErrors`,
`compilerErrorCount`, warnings and full log `outputPath`. If no diagnostic could be parsed,
look at the tail in `output`.

Each list contains up to 20 distinct diagnostics with `file`, `line`, `column`, `message`,
and any `flag`, `code` or compiler `notes`. Paths inside the checkout are relative. Linker
errors include the `tool`, `detail` lines and the reference location when available.

## Tests

`loopui test` turns scripts into a test suite. An app's tests live in `.test` files in a
`tests` directory next to the `CMakeLists.txt` that adds the app (`tests/controls/tests` for
the `Controls` app):

```text
# Lines before the first test run at the start of every test in the file.
click --name Inputs --wait

test "the slider starts at 40"
assert volume_slider value == 40

test "End moves it to the top" --size 900x600 --reduced-motion
click volume_slider --wait
key end --wait
assert volume_slider value == 100
```

A test is a `test "name"` line and the commands under it, up to the next one; the lines are the
ones `run` takes, except `start` and `stop`, since the runner starts and stops each test's app.
`--size WxH`, `--scale N`, `--theme light|dark`, `--clock TIME` and `--reduced-motion` start that test's app as
`start`'s options do; time is always stepped. A file with no `test` line is one test, named after the
file. A relative `--out` or `--reference` path is relative to the test file, so a reference image can sit beside it.

```powershell
& $loopui test Controls                          # every .test file in the app's tests directory
& $loopui test Controls tests\controls\tests\pages.test   # these files, or the .test files in these directories
& $loopui test Controls --only overlays          # only the tests whose name contains the text
& $loopui test Controls --no-build               # as built: a stale build fails with stale_build
& $loopui test --config Release                  # build and test the Release binary
```

`test` reads every file first and builds the app unless given `--no-build`. The first app process
checks automation commands in batches before `App::Initialize`, including commands in tests
excluded by `--only`. A syntax error returns `invalid_test` with the `file` and `line` before
any test runs. Each test runs in its own app, with a new temporary data directory and
[HTTP offline](#http-and-files): the
setup lines, then the test's lines, stopping at the first failure. Then it stops the app, which
must quit cleanly: a test whose app crashed, or had to be ended, fails with `unclean_exit` and
the tails of its log and output.

Each test prints one line, `{"ok":true,"test":...,"file":...,"ms":N}`. A failure adds the `line`
and `command` that failed, its `error`, a `screenshot` of the app at that moment and the
`dataDir`, kept for a look at its log and output; a test that passes deletes its data. A last
line sums up: `{"passed":N,"failed":N,"ms":N,"buildMs":N}`, with `compilerWarnings` as `start` gives them, as the result, or as the details of
`tests_failed` when any test failed. `test` exits with the worst code of its tests and summary,
so a failed check gives 1 and an app that exited gives 2.

Tests run one at a time in the session `test`, so they leave an agent's `default` session alone,
and `loopui view --session test` follows them. On Windows a running executable cannot be
replaced, so a build fails with `build_failed` while another session runs the same app: stop it,
or pass `--no-build`.

CTest runs `LoopUIControlsTests` and `LoopUITemplateTests` in this repository. For your own
app, use [`loopui_add_app(... TESTS ...)`](writing-an-app.md#adding-loopui-to-your-build)
for automatic registration or register a custom command:

```cmake
loopui_add_harness_test(MyAppTests COMMAND test MyApp --session ctest PROPERTIES TIMEOUT 300)
```

## Making an app

`loopui new` makes a minimal app that is ready to drive from `templates/app`, with the name in
place of `__APP_NAME__` and a `loopui.json` pinning the SDK.

```sh
loopui new Notes                        # in ./Notes
loopui new Notes --path ../notes        # in a new or empty directory
loopui new Notes --sdk 0.2.0            # pin a specific SDK release (or local checkout path)
loopui new Notes --no-build             # without building it
```

The name becomes the app's directory, CMake project and target and its `AppName`, so it has
letters, digits and `_`, starts with a letter or `_`, and is not a name CMake or Windows keeps
(`test`, `all`, `con`, ...) or one starting with `LoopUI`; any other fails with
`invalid_arguments`. A destination that is a file or holds files fails with
`destination_not_empty`.

The app is initialized as a git repository (when `git` is installed), with its files staged:

| Path | |
|---|---|
| `loopui.json` | The app's name and pinned LoopUI SDK version + SHA-256 (or local path during framework development) |
| `src/app.cpp` | A counter: the `App::` lifecycle, and ids such as `count` and `increment` to target |
| `tests/app.test` | Its tests, which `loopui test` and CTest run |
| `CMakeLists.txt` | The app, using `find_package(LoopUI REQUIRED)` and `loopui_add_app(... TESTS ...)` |
| `AGENTS.md` | Short notes for agents, which point to the `loopui` skill the installer adds |
| `.github/workflows/build.yml` | Installs the `loopui` CLI and runs `loopui test` on Windows and macOS |

When run from an unreleased local LoopUI checkout, `loopui.json` records the local `path` and the
result includes a `warnings` note; run `loopui sdk upgrade` to pin a published release. Then `new`
builds the app and runs its tests:

```json
{"ok":true,"result":{"app":"Notes","path":"C:\\src\\Notes","sdk":{"version":"0.2.0","sha256":"...","path":"C:\\Users\\you\\AppData\\Local\\loopui\\sdk\\v0.2.0"},"buildMs":9500}}
```

A failed build or test fails with `build_failed` and keeps the app, at the `path` it names. Any
earlier failure removes what `new` made: `sdk_missing` or `io_failed`.

## Release builds

The same [automation setting](writing-an-app.md#automation) controls Release and Debug builds:

```powershell
.\tools\build.ps1 -Configuration Release
& .\build\cmake\windows-x64\harness\Release\loopui.exe start Controls
```

```sh
./tools/build.sh Release
```

## Upgrading LoopUI

**Match automation protocols, not release numbers.** `loopui version` shows `protocolVersion`.
The CLI checks it in `loopui-apps.json` before launching a listed app and on every connection.

On `protocol_mismatch` (exit 2), compare `error.cliVersion` and `error.appVersion` (protocol
numbers). Stop running sessions, then update the older CLI or upgrade the SDK and rebuild.
A null `appVersion` means the manifest needs regenerating. For a pinned SDK, use its CLI.

LoopUI is released as `vX.Y.Z` tags, listed with their changes in
[CHANGELOG.md](../CHANGELOG.md). Before 1.0, a minor release can change APIs and a patch release
only fixes bugs. An app moves to a release with:

```sh
loopui sdk upgrade            # the newest stable release
loopui sdk upgrade 0.2.0      # or a named one, newer or older
loopui test                   # rebuild with the new SDK and run the tests
git commit -am "Upgrade LoopUI to v0.2.0"
```

**Prereleases are opt-in.** Use the versioned installer command on the GitHub release page
to install the matching CLI and SDK. From a checkout, use `.\tools\install.ps1 -Version 0.8.0-beta.2`
on Windows or `./tools/install.sh --version 0.8.0-beta.2` on macOS. To pin an existing app, run
`loopui sdk upgrade 0.8.0-beta.2` in its directory. `loopui sdk install 0.8.0-beta.2` installs
only the SDK without changing the app or CLI. Omitting the version selects the latest stable
release, even when the app currently pins a prerelease.

`sdk upgrade` fetches the release's `SHA256SUMS.txt` and `LoopUI-<ver>-src.tar.gz`, verifies the
SHA-256 checksum, installs the SDK under `LOOPUI_HOME/sdk/v<ver>/`, and rewrites `loopui.json`.

```json
{"ok":true,"result":{"app":"Notes","root":"C:\\src\\Notes","from":{"version":"0.1.0","sha256":"..."},"to":{"version":"0.2.0","sha256":"...","path":"..."},"changed":true,"changelog":"https://github.com/rodrigonso/loopui/blob/v0.2.0/CHANGELOG.md","next":"Run `loopui test` ..."}}
```

`changed` is false when `loopui.json` already pins that release and checksum. If the installed
`loopui` CLI is older than the upgraded SDK, the result includes a `warnings` hint showing how to
update the CLI (`install.ps1` / `install.sh`). It fails with
`no_project` when no `loopui.json` is found, `download_failed` when GitHub cannot be reached,
`checksum_failed` if verification fails, `sdk_install_failed` if extraction/install fails, or
`io_failed` if `loopui.json` cannot be written.

On Windows, `sdk install` and `sdk upgrade` retry the final rename for about 2.3 seconds on
access-denied or sharing violations. If the rename fails, `error.osError` contains the Win32
error code or macOS `errno`.

## Targets and conditions

Targets use **existing element IDs**, the ones the code already passes to UI calls, not
additional metadata:

```powershell
& $loopui query field                           # by id; must be unique
& $loopui query --type textInput                # by component type
& $loopui click --name "Open dialog"            # by a control's visible name
& $loopui click --id primary --type button      # --id, --type, --name, --text and --element combine
& $loopui assert --text "Saved"                 # the element showing exactly this text or label
& $loopui click --type collectionRow --text media --in dir_tree   # the row holding that text, in dir_tree
& $loopui query --path page/fields/row/field
& $loopui click --element 0x0123456789abcdef
```

`--text` matches an element whose own `text` or `label` is exactly the text. With `--type`, it
matches an element of that type that shows the text or holds an element that does, so
`--type collectionRow --text media` finds the row whose title is `media`, where `--name` would
need the row's whole name, every cell joined. `--in ID` narrows a target (either a bare id such as
`click --in files __row:1` or target options such as `--type collectionRow --in files`) to the
elements inside an element with that id, and also works standalone on `query` (e.g.
`query --interactive --in ID`).

A `--path` is an exact chain of local IDs from the logical root, excluding `__root`, and cannot
be combined with other filters. Actions and assertions need exactly one match; otherwise they
fail with `missing_target` or `ambiguous_target`. A `missing_target` lists up to five
`suggestions` (scoped to `--in` when matches exist inside that container), the elements whose id,
type or name is closest to what was asked for. When
`--type` matches no mounted element, `query` adds a top-level `hint` (and `missing_target`
adds to `details`) with `typeSuggestions` (closest mounted types) or `mountedTypes` (all
currently mounted types). An
`ambiguous_target` gives the `count` of matches and lists the first ten as `matches`. Each entry
has the element's `id`, `type`, `name`, `elementId` and `path`, ready to narrow the target with.
Use `query` to discover actual paths and identities rather than guessing them.

A condition names a target, then nothing or `exists`, `missing`, or a property, an operator and a
value, each a separate argument:

```text
assert dialog                       # exists
wait toast:1 missing
assert field value == "Hello"
assert count text != 0
wait count text >= 3
assert title text contains Draft
assert --type modal open == true
assert __root geometry.border.width >= 900
```

The target is the same id or target options that `query` and `click` take, so an id may contain
`.`: `assert chat.composer value == Hi`. Dots only separate the names in a property.
A property's first name,
when it isn't one of the element's own fields (`id`, `elementId`, `type`, `name`, `parent`,
`visualParent`, `geometry`, `layout`, `style`, `behavior`, `state`, `scroll`, `diagnostics`), is
read from `data`, so `value` reads `data.value`; a data field that shares an element field's
name, such as a text's `data.style`, is written out in full. The operators are `==`, `!=`, `<`,
`<=`, `>`, `>=` and `contains`. The value is parsed as JSON when it can be (`true`, `42`, `null`,
`"quoted"`, `[]`, `{"x":0}`) and is otherwise a string; arrays and objects compare deeply, members
in any order. A string property also matches the text as given, so `== 9` matches `"9"`. `<`,
`<=`, `>` and `>=` take a number and compare it with a number, or a string that holds one; any
other property fails them. `contains` finds a substring of a string, case-sensitively, or an
element of an array. On a PowerShell command line `<` and `>` must be quoted (`'>='`); script and
`.test` lines need no quoting.

A property the snapshot leaves out reads as its real default for the element's type, so
`style.opacity == 1` and `variant == secondary` hold on a
plain button. A path that the element's type does not have fails at once with
`unknown_property` (exit 2), rather than comparing against nothing or waiting out a timeout. The
error names the `property` and the element's `type`, lists the names `available` where the path
broke, and gives the closest as a `suggestion`. A failed property assertion reports the `actual`
value, the `operator` and the `expected` value.

`style.backdropShader` includes shaders selected by `.Material()`.

## Perf

`perf` counts the work the app does in the frames that commands run, not those between commands:
frames, elements built and laid out, text shaped, glyphs rasterized, draws recorded. A count depends only on what the app did,
not on the machine or how busy it was, so the same steps give the same counts on every run and
every computer, and a test can hold the app to a budget:

```text
test "an idle frame does no new work" --reduced-motion
perf --reset
step 30
perf elements.created == 0
perf text.shaped == 0

test "typing shapes only the field's text" --reduced-motion
type field x --wait
perf --reset
type x --wait
perf field text.shaped == 1
```

Counting starts when the app starts under the harness, so its first frames are counted; reset
after the steps that set a test up. Commands that only read, such as `query`, `assert` and `perf`
itself, add nothing. Only the thread that runs the app's frames is counted: work done by
background tasks is not.

**The report.** `perf` with no count returns every count, grouped:

| Count | What it counts |
|---|---|
| `frames` | Frames built. |
| `requested.any`, `.input`, `.animation`, `.decorative`, `.layout`, `.window` | Frames that asked for another, in all and by reason. An idle app asks for none. |
| `elements.live` | Elements in the last frame. |
| `elements.built` | Elements built, summed over frames: an element built in 10 frames counts 10. |
| `elements.created`, `elements.retired` | Elements built for the first time, and elements dropped after a frame that didn't build them. |
| `states.live` | Stateful UI component states currently live (excluding states already passed to `ReleaseState` this frame). |
| `states.created`, `states.released`, `states.change` | Component states allocated via `MakeState`, released via `ReleaseState`, and their net change (`created - released`) since the reset. |
| `layout.computed`, `layout.cached` | Elements whose size was worked out, and measurements taken from the frame's cache instead, including a size reused when an element is offered exactly the size it already measured to. |
| `text.requests`, `text.shaped` | Strings laid out, and those that missed the shaping cache and were shaped. |
| `text.indexed` | UTF-16 units indexed for logical lines in retained text. A local edit indexes the inserted text, not the unchanged prefix or suffix. |
| `text.paragraphs` | Logical paragraphs covered by a layout update, including implicit rows in unwrapped editors. |
| `text.widthProbes`, `text.widthUnits` | Paragraph slots inspected and UTF-16 units examined for offscreen horizontal seeks, including duplicate comparisons. Already measured or empty slots cost a probe but no units. |
| `text.runHits`, `text.runMisses` | Editor paragraphs found or missing in the retained shape cache when preparing a range of rows. A wrapped paragraph counts once per range. |
| `text.runEvictions` | Retained editor runs displaced by demand for other paragraphs. Edits and document resets do not count as evictions. |
| `text.cacheResets` | Times the shaping cache filled up and was emptied. |
| `glyphs.rasterized` | Glyphs drawn into the glyph atlas. |
| `draw.calls`, `draw.instances`, `draw.pathTriangles` | Draw commands, instances and path triangles recorded. |
| `shader.passes`, `shader.snapshots` | Logical shader passes (one per instance, excluding copies) and input captures (fitted images or backdrops), respectively. Batching reduces `draw.calls`, not `shader.passes`. |
| `shader.pixels` | Scaled pass area in physical pixels before clipping or `discard`. |
| `shader.pipelineCreates` | Shader pipeline cache misses. |
| `shader.surfaceCreates`, `shader.surfaceReuses`, `shader.surfaceReleases` | Intermediate textures allocated, reused and released. |
| `memory.framePeak` | The most any frame's scratch memory used, in bytes. |
| `memory.shaderTextures`, `memory.shaderTexturesPeak` | Current and peak pooled texture bytes, including idle textures. Reset sets the peak to the current size without flushing the pool. |
| `memory.committed`, `memory.committedChange` | Memory committed to the app's arenas and pools, in bytes, and its change since the reset, which can be negative. The harness's own memory is left out. |
| `memory.pools` | Active internal UI pools (`kind`: `"state"` or `"element"`), each with `name`, `live` slot count, and `committed` bytes, sorted by committed memory descending. |

`busiest` lists the `--top` elements (5 by default, 0 for none) that did the most of one kind of
work, given by `--by`: `elements.built`, `elements.created`, `layout.computed` (the default),
`text.requests` or `text.shaped`. Each entry describes the element as `query` would, with its
counts; an element that is gone since has `live: false`. `timings` gives the `p50`, `p95`, `max`
and `mean` of `cpuMs` (the frame's CPU time, without waiting for the GPU), `buildMs`, `layoutMs`,
`renderMs` and `gpuMs` over the last 4096 frames at most, the number of `samples`, and the build's
`config`: a debug build is several times slower than a release one.

With a target, `perf` reports the counts of the elements now in the target's logical subtree:
`elements.live`, `.built` and `.created`, `layout.computed`, and `text.requests` and `.shaped`. An
element that was built and then dropped is not in any subtree, but still in the totals.

**Checks.** `perf [target] <count> <op> <number>` checks one count, by its dotted name, with `==`,
`!=`, `<`, `<=`, `>` or `>=`. A count it doesn't report fails with `unknown_property`, listing the
counts `available` and suggesting the closest. A failed check reports the `actual`, `operator` and
`expected` values and, for a count kept for each element, the five `busiest` elements. Timings
can't be checked: they change from run to run, and a test that compared them would fail at
random. Read them to see where the time goes, and check a count to keep it there.

**What it does not measure.** The app is stepped offscreen, frame by frame, so `perf` says nothing
about real frame rates, input latency, startup time or presenting to a window. Counts can be read
from any build; read times from a release build.

## Output and exit codes

Each invocation prints one JSON line: `{"ok":true,"frame":N,"result":...}` or
`{"ok":false,"frame":N,"error":{"code":"...",...}}`. `frame` is the last completed frame, when
the app was reached. Action results may be null. `--wait` adds whether the app settled and
`--observe ID` adds the requested element's state.

| Exit | Meaning |
|---|---|
| `0` | Success. |
| `1` | The app rejected the command or a check failed. The app is still running. |
| `2` | A CLI, session or transport error: `invalid_arguments`, `unknown_property`, `unknown_action`, `not_running`, `not_responding`, `app_closed` (the command made the app quit), `app_exited`, `timeout`, `unknown_app`, `app_not_built`, `stale_build`, `automation_disabled`, `session_busy`, `not_attachable`, `ambiguous_window`, `window_changed`, `authorization_denied`, `authorization_expired`, `build_failed`, `launch_failed`, `protocol_error`, `protocol_mismatch`, `io_failed`, `invalid_test`, `no_tests`, `destination_not_empty`, `no_project`, `sdk_missing`, `sdk_install_failed`, `download_failed`, `checksum_failed`, `docs_missing`. |

When the app has crashed or exited, commands fail with `app_exited` and include its `exitCode`
where available, its `crash` when it left a report, the log path, and the tails of its log and
captured output. A `timeout` does not cancel or replay an action: it may already have taken
effect, so query the app before deciding what to do next.

### When the app crashes

An app that dies, by a failed check (`S_FAIL_IF`) or by a fault such as a null dereference,
leaves a [crash report](architecture.md#failing). The CLI names its stack from the app's
debugging information and returns it as `crash`, in the `app_exited` error, in a failed test's
`error`, and from `loopui logs`:

```json
{"ok":false,"frame":4,"error":{"code":"app_exited","exitCode":-1073741819,"crash":{
  "kind":"access_violation","detail":"write of 0x0","at":"src/app.cpp:60",
  "thread":"ui","frame":5,"phase":"build","element":"increment","parent":"actions",
  "after":"click increment",
  "stack":["App::Build  src/app.cpp:60","Host::RunFrame  loopui/host/context.cpp:310","... 17 more"],
  "reportPath":"...\\app.crash.json"},"logPath":"...","log":["..."]}}
```

| Member | Meaning |
|---|---|
| `kind` | `fail` for a failed check; otherwise the fault: `access_violation`, `stack_overflow`, `illegal_instruction`, `arithmetic`, `abort`, `trap`, or `exception` with its `code`. |
| `message`, `expression`, `check` | A failed check's reason, its condition, and the file and line of the check itself, which is usually the framework's. |
| `detail` | For a fault at an address: `read of`, `write of` or `execute of` the address. An address near zero is a null pointer. |
| `at` | The innermost frame in the app's own code, as `file:line`: where to look first. Absent when the stack never enters the app's code. |
| `thread`, `frame`, `phase` | `ui` or `other`; the frame the app was on; and what it was doing: `initialize`, `dispatch`, `begin`, `build`, `layout`, `render`, `end` or `shutdown`. |
| `element`, `parent` | During `build`, the element last made and its parent, by their ids. |
| `after` | The command that was running. |
| `stack` | Innermost first, each `function  file:line`. Paths are from the app's source directory, or from LoopUI's checkout. It ends at `Host::RunFrame`, the frame that runs the app's callbacks, and says how many lie below; `reportPath` holds every frame, as addresses. |

A frame with no name appears as `module+0xoffset`: the module has no debugging information beside
it. Names need the `.pdb` beside the executable on Windows, which every build writes, and the
`.dSYM` or the build's object files on macOS.

## HTTP and files

In an offscreen session the harness can answer the app's LoopUI HTTP requests and redirects
user-folder lookups. These are framework hooks, not an OS sandbox: explicit paths, native APIs
and third-party clients can still access real files and servers.

**HTTP.** Every request the app starts with `Http::Start` is matched against the rules the session
has set, newest first:

```text
http route https://api.example.com/items* --json '{"items":[]}' --headers '{"ETag":"v2"}'
http route https://api.example.com/avatar.png --body avatar.png --status 200 --times 1
http fail https://api.example.com/save --method POST
http hold https://api.example.com/*
http release
```

A `PATTERN` is the whole URL, with `*` for any run of characters. `--method` narrows a rule to
`GET`, `POST`, `PUT`, `PATCH` or `DELETE`, and `--times N` retires it after N requests. `route`
answers with `--status` (200 by default), a body from `--json` (which also sets
`Content-Type: application/json`) or the file `--body`, and the `--headers` given as a JSON object;
`fail` fails the request with a transport error. `hold` keeps it in flight, as a slow server would,
so the app's loading state can be checked: a held request does not keep `wait` from settling.
`http release [ID] [--wait [--timeout-ms N]]` answers one held request, or all, by the other rules; one that no rule
answers fails as it would offline, since a held request never goes to the network.

A request no rule takes goes to the network, unless the session is offline, when it fails with a
transport error. `loopui test` runs every test offline; `start` runs live; `http offline` and
`http live` switch. `http requests` lists every request, in order, with its `id`, `method`, `url`,
how it was `served` (`route`, `fail`, `hold`, `live` or `offline`), whether it is `held`, and once
answered its `status` or `error`. `--url PATTERN` filters the list, `--count N` fails with
`assertion_failed` unless N requests match, and `--reset` empties it. Bodies are never listed.

Scripted responses use the same worker pool as native responses for parsing. The response
callback runs in a later frame. Concurrent parses may finish out of order; use `http hold` and
`http release ID --wait` to control delivery. `Http::GetResponseHeader` reads the scripted headers.

**Files.** `FileSystem::GetDirectory` gives a harnessed app folders under the data directory's
`folders` (`folders/Documents`, `folders/Downloads`, `folders/Home`, `folders/Temporary` and so on),
made as they are first asked for. `files put
folders/Documents/report.txt --from report.txt` puts a file there, or anywhere in the data
directory, before the app looks for it. Dialogs that pick files are scripted with
[`desktop files`](#commands).

`files changes` lists the first 1,024 changes the app made through `FileSystem` since startup
or the last `--reset`. Each entry has a `change` (`write`, `rename` or `delete`), a `path`
(relative to the data directory when inside it) and, for a rename, a `to`. Harness screenshots,
image diffs and `files put` are excluded. If more changes occurred, `hint.dropped` gives the
number omitted. `--reset` returns the history before clearing it and the dropped count.

## Drops from other apps

`drop` plays the part of another app dragging something in: a file manager's files, a browser's
link or image, a selection of text or HTML. It posts what a native backend does into the host's
queue: the drag entering at the target, then the drop with its payload, which the app reads with
`UI::GetDropPayload` on the element that takes it (see [Dropping from other apps](input.md#dropping-from-other-apps)).

```text
drop library --files photos/cat.png,photos/dog.png
drop library --url https://example.com/cat.png --html "<img src=https://example.com/cat.png>" --image cat.png
drop collection_row:3 --virtual cat.png
drop sidebar --plain "Some text"
```

| Option | The drag carries |
|---|---|
| `--files P,P` | File paths, as a file manager offers. They needn't exist: only the paths are dropped. |
| `--virtual P,P` | Virtual files: each file's name and bytes, read now, as a browser offers a dragged image. |
| `--url URL` | A URL. |
| `--plain TEXT` | Plain text. (`--text` is a target option.) |
| `--html HTML` | An HTML fragment, without a source URL. |
| `--image PNG` | An image, from a PNG file (`invalid_image` when it isn't one). |

Paths are separated by `,`, so a path that holds a comma can't be given. A file that can't be
read fails with `unreadable_file` and its `path`.

To check what the app shows while a drag is over it, hold it there:

```text
drop library --files cat.png --hold
assert library state.dropTarget == true
drop sidebar --hold          # moves the held drag on; it still carries cat.png
drop --leave                 # carries it away; nothing is dropped
assert library state.dropTarget == false
```

A held drag stays until a `drop` without `--hold` drops it, a refused `drop` or `drop --leave`
carries it away, or a `drop` with something new to carry replaces it. `state.dropTarget` is true on
the one element that would take the drag.

## How it drives the app

`start` runs the app in an [offscreen host](writing-an-app.md#hosts-and-the-context), and an
**automation engine** inside the app process drives it (`loopui/automation/`). The engine plays
the part of the operating system and of a person: it finds elements in the frame's UI snapshot,
aims the pointer at them, posts the events a native backend would into the host's queue, and steps
the host's clock, so logical time — and with it animations and timers — moves only by each step.
Commands run between frames, so a snapshot or screenshot never races one.

The CLI keeps sessions, launches, rebuilds and stops apps, runs scripts and records activity. Every other
command it checks with the command language (`loopui/automation/command_internal.h`), so a mistake fails
without an app, then forwards to the engine. C++ tests run the same commands in-process through
the same engine, so agents, scripts and tests share one language.

The offscreen app listens on a private, per-session local endpoint: a named pipe restricted to the current
user on Windows, a Unix-domain socket in a private directory on macOS. Each CLI invocation (or
`run` script) connects, reads a hello, `{"protocolVersion":4,"pid":N,"frame":N}`, exchanges JSON
lines, and disconnects. Both ends encode and decode lines with `Json::ToUtf8` and
`Json::FromUtf8`. In the app a transport thread reads the connection and
hands each line to the thread that runs frames, which replies before taking the next:

| Message | Reply |
|---|---|
| `{"args":["click","save","--wait"]}` | Runs one command and replies as the CLI prints it: `{"ok":true,"frame":N,"result":...}` or `{"ok":false,"frame":N,"error":{"code":"...",...}}`. The CLI removes `--session` and makes the paths of `--out`, `--reference`, `--files`, `--virtual` and `--image` absolute first: from the working directory, or in a `.test` file from the file's directory. |
| `{"quit":true}` | Asks the app to quit, as its close button would, and replies `{"ok":true}`. |

**Settling.** A `wait` without a condition steps until the app settles: the last frame asked
for no successor, the event queue is empty, and no one-shot task, HTTP request or
[work the app reports](services.md#work-the-app-runs-itself) is in flight or waiting. A thread or child
process that the app doesn't report is invisible: wait for a condition its result changes.
Timed renders such as the caret blink do not count as activity, and neither do periodic tasks.
While only such work is outstanding, the clock holds still: the engine waits for its
completion without stepping, bounded by `--timeout-ms` (5 s by default). Otherwise a wait steps its
first 600 frames at full speed. A settle without `--timeout-ms` then gives up; any other wait
continues at 60 frames a second until its limit. Delayed and periodic tasks run on frame
time, not the platform's timers: one due in 5 s starts after 300 frames, and when the app has
nothing else to do, `wait` steps straight to it in one frame (reason `timers` while it waits). A
`wait` that runs out fails with
`settle_timeout` and lists the busy `reasons` along with the `requesters` (element `id`, `type`,
`path`, `reasons`) that kept requesting frames and the names of reported `work`; after an action's
`--wait`, the same fields come back in its result with `settled: false`. Settling does not wait out the UI's own timers (for
example a tooltip's hover delay); wait for what they show, or step past them with `step N`.
[Decorative animations](styling.md#motion--surface-material) request `UI::FrameReason::Decorative`
without blocking `wait` or `--wait`. A standalone `wait` lists active effects in `decorative`, including
cursor feedback, spinners and indeterminate progress bars and rings. Custom components that
request `UI::FrameReason::Animation` every frame still report in `requesters` on timeout.

**Aiming.** Targeted actions check their target in the snapshot:

- It must be enabled (`disabled_target`), visible, with it and its visual ancestors above zero
  opacity (`invisible_target`), and untransformed (`transformed_target`).
- Its `geometry.hit` area (its `border` when `hit` is absent) must not be empty
  (`clipped_target`). A `clipped_target` includes the element's `border` rect, and when a
  scrollable ancestor can move it into view, `scrollTarget` and the signed `scrollDelta` (`x`, `y`)
  to pass to `scroll`. Virtualized items must first be scrolled into the built tree.
- The engine moves the pointer to the centre of `hit`, or to `--offset` within it
  (`outside_target` when the offset is not inside), and steps until the target holds still under
  it, since hover can open an overlay or move a control (`moving_target`). The pointer then rests
  one more frame, because the router reads the previous frame's layout.
- The routed `press` target must be the element, one of its logical descendants, or an element
  that holds it, as a row holds its text: a person clicking the text clicks the row. The routed
  `scroll` target must be the element or one of its descendants (`blocked_target`,
  `unsupported_target`). A `blocked_target` names the element that would get
  the input as `blockedBy`, with its `path`. A `hover` lands as long as nothing else takes it: the
  routed hover may be the element, inside it, what holds it, or nothing, since a tooltip's anchor
  reads the pointer from its geometry.
- `drag` checks its end point is in the window (`outside_frame`, with the `to` it computed).
- A click checks again once its press has landed: if something that arrived in the same frame,
  such as a task's completion, moved the target out from under the pointer so the release would
  miss it, the click is released and fails with `moved_target`, giving the target's `from` and
  `to` hit areas. A person would have missed it too: reserve the space for content that arrives
  late.

- `drop` checks where the drag would land rather than where a click would. The element that
  takes it must be the target, inside it, or hold it, as a drop zone holds its label: a drag
  aimed at an element that isn't Droppable and isn't inside one fails with `not_drop_target`, and
  one whose Droppable element something covers, such as a modal's scrim, with `blocked_target`.
  Either way the drag is carried away, as a person would after seeing the OS refuse it.

Typing checks for an editable, focused input (`not_text_target` — listing descendant `textTargets`
when aimed at a composite wrapper like `numberField` — `read_only_target`, `focus_failed`) and stops
with `focus_changed` if focus moves mid-text. Text is limited to 8192 UTF-16 units and delivered in
batches. Complete raw pointer sequences before targeted clicks or scrolls (`pointer_busy`).

Beyond the element tree, the snapshot root carries the routing state these checks use: `focus`,
`hot`, `active`, `focusState`, and `pointer` with its logical position, `buttons`, and the
`hover`, `press` and `scroll` targets the router resolved during the frame. While a drag from
another app is over the window, `drop` holds its logical position, the `kinds` it offers and
its `fileCount` and `virtualFileCount`, the `target` that would take it and the `hit` a click
there would reach; otherwise it is null.

**Time.** During a command, time moves only with the frames it steps. Between commands an offscreen app
keeps real time, running a frame only when one is due, at up to 60 a second. Decorative animations alone
run none. With `--time stepped`, and in `.test` files, time stands still instead, so a sequence repeats
exactly.

The harness controls input; it only reads what the app rendered. Frame time drives
animations, delayed and periodic tasks, and the local clock (`Time::GetLocalDateTime`, which
`UI::Calendar::Today` reads): it starts at the system's time, or at `--clock`, and `clock set` moves it.
Task work runs for real; HTTP and the user's folders are the harness's to script
([HTTP and files](#http-and-files)). It needs native fonts and the native GPU renderer (a software device will do),
but no desktop window. It counts the app's work (see [Perf](#perf)), but is not a profiler: it
reports frame times without sampling where they go.

An app that reaches outside its window (opening links or files, reading the system clipboard,
registering global hotkeys) can check `UI::IsAutomated()`, true under the harness from
`App::Initialize` on, and leave the desktop alone, so tests don't open browsers or read the
user's clipboard.
