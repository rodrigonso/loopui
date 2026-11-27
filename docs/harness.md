# Harness

The **harness** lets an AI agent (or a script) drive a real app from the command line: launch it,
inspect UI state, send real input, step frames and assert on the result, with no manual clicking.
It is an opt-in add-on in the repository's `harness/` directory, not part of the framework. An
app opts in with one flag:

```cmake
loopui_add_app(MyApp HARNESS SOURCES src/app.cpp)
```

`HARNESS` swaps the framework's `LoopUIEntry` for the harness entry point and links
`LoopUI::Harness`. Launched normally, the app runs in its window exactly as before. Release builds
leave the harness out: see [Release builds](#release-builds). The build also produces
the `loopui` CLI (`build/cmake/<preset>/harness/<Config>/loopui.exe`, also in an app that adds
LoopUI as a subdirectory) and, next to it,
`loopui-apps.json`, which gives each `HARNESS` app's executable and source directory by its
target name, and the command that builds a target. Build once with `tools/build.ps1` (or
`tools/build.sh`), which also builds the CLI; after that `loopui dev` rebuilds an app.

```powershell
$loopui = '.\build\cmake\windows-x64\harness\Debug\loopui.exe'

& $loopui start Gallery
& $loopui type field "Typed by an agent"
& $loopui assert field.value == "Typed by an agent"
& $loopui click open_dialog
& $loopui wait dialog
& $loopui screenshot
& $loopui stop
```

Every command is a separate, short-lived invocation, so an agent drives the app from a single
shell. The app keeps running between commands, in the background, until `stop`. `run` executes
many commands over one connection, from a file or stdin:

```powershell
@'
type field "Typed by a script"
assert field.value == "Typed by a script"
click open_dialog
wait dialog
'@ | & $loopui run -
```

## Commands

```text
loopui <command> [arguments] [--session NAME]
```

| Command | Does |
|---|---|
| `start <app\|path> [--console] [--data-dir DIR] [--size WxH] [--scale N] [--theme light\|dark] [--clock TIME] [--reduced-motion]` | Launches an app under the harness and waits for its first frame. `app` is a name from `loopui-apps.json`, or a path to the executable. The app runs offscreen at `--size` logical pixels (1280x800 by default). `--scale`, `--theme` and `--reduced-motion` set what the app sees of the system, as `prefer` does while it runs: a display scale from 1 to 4 (1 by default), a light or dark system theme (dark by default), and the platform's reduce-motion setting, which makes every change land in the frame it happens. `--clock` sets the local time it starts at, as `clock set` takes it. `--console` opens a console window that follows the session's activity (see below). Stops the session's previous app first. An app from `loopui-apps.json` with a source file newer than its executable fails with `stale_build`, naming the `changed` file, and leaves the previous app running: `dev` builds it. Files in `tests` directories and Markdown files aren't sources. |
| `stop` | Quits the app through normal shutdown and waits for it to exit. Ends it after 10 s (`forced: true`). |
| `dev [app] [--script FILE] [--watch]` and `start`'s options | Stops the app, builds it, starts it again and runs the script: the app brought up to date with its source. See [Edit, build, look](#edit-build-look). |
| `test <app> [file\|dir ...] [--only TEXT] [--no-build]` | Builds the app and runs its `.test` files, each test in a fresh app with fresh data, in the session `test`. See [Tests](#tests). |
| `new <Name> [--path DIR] [--no-build]` | Makes a new app from LoopUI's template, then builds it and runs its tests. It takes no session. See [Making an app](#making-an-app). |
| `upgrade [version]` | Moves the app's `extern/loopui` to a LoopUI release, the newest unless named, and stages it. Run it with the app's own CLI; it takes no session. See [Upgrading LoopUI](#upgrading-loopui). |
| `version` | Reports the LoopUI version the CLI was built from. Also `--version`. |
| `status` | Reports the session's app, process ID, endpoint and data directory, or `running: false`. |
| `logs [--tail N]` | The last N lines (default 50) of the app's log and of its captured stdout/stderr. |
| `watch [--tail N]` | Prints the last N commands (default 10) run in the session, then each new one as it runs, until stopped. For a person: it never returns on its own. |
| `resize W H` | Resizes the app's viewport, in logical pixels, and returns the size it took. |
| `prefer [theme light\|dark \| scale N \| motion full\|reduced]` | Changes one system setting while the app runs, as a person would in the OS's settings, and returns them all: `theme`, `scale`, `motion`, and `dark`, the theme the app shows. An app that follows the system switches theme; one set to its own theme keeps it, and `dark` says which it shows. `scale` (1 to 4, such as 1.5) keeps the logical size, so screenshots grow. Without arguments, it only reports. Takes `--wait`. The settings last until the app restarts; `start` and `dev` take them as options. LoopUI has no text-size or locale setting to vary. |
| `clock [set TIME]` | Reports the app's local time, `{"now":"2026-01-15T09:30:00.016"}`, or sets it: `clock set 2026-01-15T09:30` (`:SS` optional, or a date alone for midnight). The clock moves with frame time, so `wait --frames 60` moves it a second. `start --clock TIME` sets it from the first frame; otherwise it starts at the system's time. Takes `--wait`. |
| `run <file\|-> [--keep-going]` | Runs commands from a file, or stdin with `-`, one per line, over one connection. |
| `query [target] [--depth N] [--fields a,b.c]` | With no target, the full UI snapshot. With one, every element the target matches (possibly none), with their logical descendants down to `--depth` levels (0 by default). |
| `screenshot [target] [--out PATH]` | Saves the last frame, or the target's border box, as a PNG. |
| `screenshot [target] --reference PNG [--origin X,Y] [--tolerance N] [--out PATH]` | Instead counts the pixels of the frame, or the target's border box, that differ from a reference image, and writes an image of the differences to `--out`. |
| `ink [target] [--tolerance N]` | The logical bounds of everything drawn in the target's content box (or the frame) that differs from its background, the colour most common along its edge. |
| `ink --at X,Y` | The `#rrggbbaa` colour at a logical position. |
| `click <target> [--button B] [--count N] [--modifiers A+B]` | Aims the pointer, confirms routing, presses and releases a button (left by default; `right`, `middle`). `--count 2` is a double-click and `3` a triple-click, the presses a frame apart. |
| `hover <target>` | Rests the pointer on the target and steps until the hover lands, without pressing anything. |
| `drag <target> --to <id> \| --by DX,DY [--modifiers A+B]` | Presses the left button on the target, moves in steps to the centre of the `--to` element or by `DX,DY` logical pixels, rests a frame and releases. Returns `{"from":{x,y},"to":{x,y}}`. |
| `type [id] <text>` | Clicks the id to focus it, or uses the focused editor, then types. Inserts; does not replace. `\n` and `\t` press Enter and Tab. |
| `key <chord>` | Presses and releases a key: `enter`, `escape`, `arrow-down`, `a`, `A`, `+`, `Primary+s`, `Shift+Tab`. |
| `key --action <id> [--modifiers M]` | Presses the chord an action is bound to on this platform, such as `edit.deleteWordPrevious` (Ctrl+Backspace on Windows, Option+Backspace on macOS); `--modifiers Shift` extends a selection. The result gives the `chord`. |
| `scroll <target> [--x N] [--y N]` | Scrolls by pixel deltas, positive right and down. |
| `pointer <move\|down\|up> X Y [--button B] [--modifiers A+B]` | Raw pointer input in logical pixels, for a gesture the commands above don't make: holding a press while checking the UI, or a click on empty space. |
| `wait [condition] [--max-frames N] [--timeout-ms N]` | Steps until the condition holds, or with none until the app settles. Returns `{"frames":N}`. |
| `wait --frames N [--delta-us N]` | Steps exactly 1-600 frames of virtual time (default 16667 µs each), whatever happens. Takes no condition. Returns `{"frames":N}`. |
| `assert <condition>` | Checks the condition once, without stepping. |
| `perf [target] [--top N] [--by COUNT]` | Reports the work the app has done since it started or the last reset, the elements that did the most of it, and frame times. With a target, the counts of the elements in its subtree. See [Perf](#perf). |
| `perf [target] <count> <op> <number>` | Checks one count, once, without stepping: `perf text.shaped == 0`. |
| `perf --reset` | Starts counting again from zero, and returns how many `frames` it had counted. |

`click`, `hover` and `drag` take `--offset X,Y`, a point in the target's hit area from its top-left,
instead of its centre: to double-click a word in a wide field, or grab a row by its edge.

`click`, `hover`, `drag`, `type`, `key`, `scroll`, `pointer` and `resize` accept `--wait`, which settles after the
action. Use it after anything that animates (opening a modal, smooth scrolling) instead of
guessing a frame count. The result then says whether the app got there:
`{"settled":true,"frames":N}`, or `{"settled":false,"frames":600,"reasons":[...]}` when it was
still busy after 600 frames or 5 s. An app that never settles is not an error, since the action
happened; a plain `wait` that runs out is. Commands that talk to the app accept `--frame N`, which
fails with `stale_frame` unless N is still the current frame.

**Keys.** `key` types the way a US keyboard does. Key names (`enter`, `page-up`) are
case-insensitive; one character is sent as given. An uppercase letter adds Shift, and a shifted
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
quotes literally. Blank lines and lines starting with `#` are skipped. Every line uses the
script's `--session` and prints its own result with a `line` number. The script stops at the
first failure unless `--keep-going`, and exits with the worst code of its lines. A script cannot
`run` another, or `watch`, `dev`, `test` or `new`; neither can a test.

**Smaller output.** `--fields` keeps only the named element fields (a dotted path such as
`data.value` keeps one nested value), always with `id` and `elementId`. `query --depth N` keeps
elements at most N logical levels below the top of the tree or, with a target, adds the
descendants of each match down to N levels.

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

**Data directory.** Commands perform real application actions and can save or delete data, so
the app never uses your normal app-data directory. `start` creates a fresh temporary directory
unless `--data-dir` is given. The app's log, its captured stdout/stderr (`output.txt`) and
images (`screenshots/screenshot-N.png`, `screenshots/diff-N.png`) are written there.

**Offscreen.** The app runs offscreen, so it needs no desktop window and never takes OS input.
To see what it looks like, take a `screenshot`.

**Watching an agent.** Every command appends one JSON line (time, command, exit code, and the
error or a shortened result) to the session's activity log, `LoopUI/sessions/KEY/NAME.log` next to
the session file. `loopui watch` follows it and prints each command as it runs, so a person can
see what an agent is doing; run it in any terminal. `start --console` opens a console window
running `watch` for the session, unless a watcher is already following it, and `dev` reopens
it if it was closed. The window stays open across `stop` and `start` until you close it.

## Edit, build, look

After changing code, one command brings the running app up to date:

```powershell
& $loopui dev Gallery --script nav.txt
```

`dev` stops the session's app, since a running executable cannot be replaced, builds the app's
target and nothing else, starts the app and runs the script. The app is new, so what it held in
memory is gone: the script is how it gets back to the screen being worked on, a few `click` and
`type` lines that `run` would take. What the app saved survives, because an app the session
has run before keeps its data directory, `--size`, `--scale`, `--theme`, `--clock`, `--reduced-motion` and
`--console`; give an
option to change it. Without a name, `dev` builds the app the session last ran. It takes an
app's name, not a path: an app started from a path has no build to bring up to date.

It prints what `start` prints, with `buildMs`, the time the build took, and, when the build
printed warnings, `compilerWarnings` (up to 20, each once) and `compilerWarningCount`.
Those are the warnings in what the build recompiled. Then it prints one line for
each line of the script; its exit code is the worst of them. A build that fails prints
`build_failed` with the build's `exitCode`, its `compilerErrors` (up to 20, each once) and
`compilerErrorCount`, its warnings, and the `outputPath` of all it printed, and leaves the app
stopped. Each error or warning is an object: `file` (relative to the checkout when it is in it),
`line`, `column` and `message`, with the `flag` that enables a warning (`-Wunused-variable`) or
the tool's `code` (`C2065`, `LNK2019`), the compiler's `notes` (each with its own `file`, `line`
and `message`), and for a linker error, the `tool` and the lines of `detail` it printed. A
linker error takes its `file` and `line` from where the symbol was referenced, when the linker
says. A failure with no error to point at, as when CMake or the build script fails, gives the
end of the `output` instead. For the Gallery, a change to one of its files takes about
two seconds from the command to the app running again.

`dev --watch` does the same and then waits: whenever a file changes in the app's source
directory or the framework's, it builds, restarts and runs the script again. A failed build is
reported and the next change tried. It is for a person working beside an agent or alone, and
never returns; between builds the app answers other commands as usual. An app that writes its
data inside its own source directory would set it off, so keep `--data-dir` out of there.
Editing a `.test` file does not, and does not make the build stale either.

## Tests

`loopui test` turns scripts into a test suite. An app's tests live in `.test` files in a
`tests` directory next to the `CMakeLists.txt` that adds the app (`examples/Gallery/tests` for
the Gallery):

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

A test is a `test "name"` line and the commands under it, up to the next one; the lines are the
ones `run` takes, except `start` and `stop`, since the runner starts and stops each test's app.
`--size WxH`, `--scale N`, `--theme light|dark`, `--clock TIME` and `--reduced-motion` start that test's app as
`start`'s options do. A file with no `test` line is one test, named after the file. A relative `--out` or
`--reference` path is relative to the test file, so a reference image can sit beside it.

```powershell
& $loopui test Gallery                          # every .test file in the app's tests directory
& $loopui test Gallery examples\Gallery\tests\pages.test   # these files, or the .test files in these directories
& $loopui test Gallery --only overlays          # only the tests whose name contains the text
& $loopui test Gallery --no-build               # as built: a stale build fails with stale_build
```

`test` reads every file first, and checks every line as `run` would parse it, so a mistake fails
with `invalid_test`, naming the `file` and `line`, before any app starts. It then builds the app,
unless `--no-build`, and runs each test in its own app, with a new temporary data directory: the
setup lines, then the test's lines, stopping at the first failure. Then it stops the app, which
must quit cleanly: a test whose app crashed, or had to be ended, fails with `unclean_exit` and
the tails of its log and output.

Each test prints one line, `{"ok":true,"test":...,"file":...,"ms":N}`. A failure adds the `line`
and `command` that failed, its `error`, a `screenshot` of the app at that moment and the
`dataDir`, kept for a look at its log and output; a test that passes deletes its data. A last
line sums up: `{"passed":N,"failed":N,"ms":N,"buildMs":N}`, with `compilerWarnings` as `dev` gives them, as the result, or as the details of
`tests_failed` when any test failed. `test` exits with the worst code of its tests and summary,
so a failed check gives 1 and an app that exited gives 2.

Tests run one at a time in the session `test`, so they leave an agent's `default` session alone,
and `loopui watch --session test` follows them. On Windows a running executable cannot be
replaced, so a build fails with `build_failed` while another session runs the same app: stop it,
or pass `--no-build`. CTest runs the Gallery's tests as `LoopUIGalleryTests`, and the app
template's as `LoopUITemplateTests`.

## Making an app

`loopui new` makes an app that is ready to drive: LoopUI's template from `templates/app`, with
the name in place of `__APP_NAME__`.

```powershell
& $loopui new Notes                     # in .\Notes
& $loopui new Notes --path ..\notes     # in a new or empty directory
& $loopui new Notes --no-build          # without building it
```

The name becomes the app's directory, CMake project and target and its `AppName`, so it has
letters, digits and `_`, starts with a letter or `_`, and is not a name CMake or Windows keeps
(`test`, `all`, `con`, ...) or one starting with `LoopUI`; any other fails with
`invalid_arguments`. A destination that is a file or holds files fails with
`destination_not_empty`.

The app is a git repository, with its files staged but nothing committed:

| Path | |
|---|---|
| `src/app.cpp` | A counter: the `App::` lifecycle, and ids such as `count` and `increment` to target |
| `tests/app.test` | Its tests, which `loopui test` and CTest run |
| `CMakeLists.txt`, `CMakePresets.json` | The `HARNESS` app, and presets that match LoopUI's toolchain |
| `tools/build.ps1`, `tools/build.sh` | Build through LoopUI's build scripts (`-SourceDirectory`, `--source-dir`) |
| `AGENTS.md` | How an agent builds, drives and tests the app |
| `.github/workflows/build.yml` | Builds and tests on Windows and macOS, checking out LoopUI with the app |
| `.github/dependabot.yml` | Proposes each new LoopUI release as a pull request; see [Upgrading LoopUI](#upgrading-loopui) |
| `extern/loopui` | LoopUI, as a submodule pinned to the commit this checkout is on and following its `stable` branch |

The submodule's URL is the checkout's `origin`, so a clone of the app fetches LoopUI from there.
The result lists `warnings` when that will not work as is, or isn't a release: the checkout's
commit has no `vX.Y.Z` tag, so the app pins unreleased LoopUI; the checkout has uncommitted
changes, which the app does not get; its commit is on no remote branch, so it must be pushed
first; or it has no `origin`, so the submodule points at the checkout's path. To start from a
release, check out its tag in LoopUI and build before running `new`. Then `new` builds the app
with its own build script, in the configuration the CLI was built in, and runs its tests:

```json
{"ok":true,"result":{"app":"Notes","path":"C:\\src\\Notes","loopui":{"version":"0.1.0","release":"v0.1.0","commit":"7766809...","url":"https://github.com/rodrigonso/loopui.git"},"warnings":[],"buildMs":14000,"cli":"C:\\src\\Notes\\build\\cmake\\windows-x64\\harness\\Debug\\loopui.exe"}}
```

`loopui.version` is the version the CLI was built from, and `release` the tag of the pinned
commit, when it has one. `cli` is the app's own `loopui`, for `dev`, `test` and the rest. A failed build or test fails
with `build_failed` and keeps the app, at the `path` it names. Any earlier failure removes what
`new` made: `template_missing` when the CLI's build tree names no checkout with a template,
`git_failed` with the git `command`, its `output` and a `message`, as when LoopUI is not a git
checkout or git is not on the PATH, and `copy_failed` when a file cannot be written.

## Release builds

Release builds, the ones that ship, leave the harness out of `HARNESS` apps: they take
`LoopUIEntry`, as an app without the flag does, and link no automation code. Only Debug builds
can be driven, and the Release CLI reports `harness_disabled` for an app without the harness.

To drive a Release build, to measure it or to test what ships, build with the harness in:

```powershell
.\tools\build.ps1 -Configuration Release -ReleaseHarness
& .\build\cmake\windows-x64\harness\Release\loopui.exe dev Gallery
```

```sh
./tools/build.sh Release --release-harness
```

The switch sets the CMake option `LOOPUI_RELEASE_HARNESS` for the build tree, and `loopui dev`
and `loopui test` keep it. A build script run without the switch takes the harness back out,
so build what you ship without it. `tools/verify-build` fails if the Release Gallery links the
harness while the option is off.

An app registers its `.test` files with CTest through `loopui_add_harness_test`, which leaves
them out of the configurations without the harness:

```cmake
loopui_add_harness_test(MyAppTests COMMAND test MyApp --session ctest PROPERTIES TIMEOUT 300)
```

## Upgrading LoopUI

LoopUI is released as `vX.Y.Z` tags, listed with their changes in
[CHANGELOG.md](../CHANGELOG.md). Before 1.0, a minor release can change APIs and a patch release
only fixes bugs. An app moves to a release with its own CLI:

```powershell
& $loopui upgrade             # the newest release
& $loopui upgrade 0.2.0       # or a named one, newer or older
.\tools\build.ps1 -Test       # rebuild LoopUI, the CLI and the app, and run the tests
git commit -am "Upgrade LoopUI to v0.2.0"
```

`upgrade` fetches LoopUI's tags, checks out the release in `extern/loopui` and stages it in the
app. It doesn't build: the CLI that runs it is one of the things the build replaces. The newest
release skips prereleases, tags with a suffix such as `v0.2.0-rc.1`, which have to be named.

```json
{"ok":true,"result":{"app":"C:/src/Notes","from":{"release":"v0.1.0","commit":"7766809..."},"to":{"release":"v0.2.0","commit":"91c2f0a..."},"changed":true,"changelog":"https://github.com/rodrigonso/loopui/blob/v0.2.0/CHANGELOG.md","next":"Build LoopUI, ..."}}
```

`changed` is false when the app already pins that release. It fails with `loopui_missing` when
the CLI's build tree names no LoopUI checkout, `not_a_submodule` when
the CLI's LoopUI isn't an app's submodule, as with LoopUI's own build; `loopui_modified` when
`extern/loopui` has changes of its own, which it would lose; `no_release` when LoopUI has no
releases; `unknown_release` when the named one doesn't exist; and `git_failed` when the fetch or
checkout fails.

Apps can also leave upgrades to Dependabot. Each release that is the newest version moves
LoopUI's `stable` branch, which `extern/loopui` follows, and the template's
`.github/dependabot.yml` checks it weekly and opens a pull request that moves the submodule. The
app's CI then builds it and runs the tests. `loopui version` reports the version a CLI was built
from.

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
& $loopui click --element 0x0123456789abcdef --frame 42
```

`--text` matches an element whose own `text` or `label` is exactly the text. With `--type`, it
matches an element of that type that shows the text or holds an element that does, so
`--type collectionRow --text media` finds the row whose title is `media`, where `--name` would
need the row's whole name, every cell joined. `--in ID` narrows any other target option to the
elements inside an element with that id, as when several tables have rows with the same ids.

A `--path` is an exact chain of local IDs from the logical root, excluding `__root`, and cannot
be combined with other filters. Actions and assertions need exactly one match; otherwise they
fail with `missing_target` or `ambiguous_target`. A `missing_target` lists up to five
`suggestions`, the elements whose id, type or name is closest to what was asked for. An
`ambiguous_target` gives the `count` of matches and lists the first ten as `matches`. Each entry
has the element's `id`, `type`, `name`, `elementId` and `path`, ready to narrow the target with.
Use `query` to discover actual paths and identities rather than guessing them.

A condition names a target, then nothing (the element exists), `missing`, or a property, an
operator and a value:

```text
assert dialog                       # exists
wait toast:1 missing
assert field.value == "Hello"
assert count.text != 0
wait count.text >= 3
assert title.text contains Draft
assert --type dialog .open == true
assert __root.geometry.border.width >= 900
```

The target is an id, written before the property's first `.`, or target options, after which the
property starts with `.`; an id that contains `.` is given with `--id`. A property's first name,
when it isn't one of the element's own fields (`id`, `elementId`, `type`, `name`, `parent`,
`visualParent`, `geometry`, `layout`, `style`, `behavior`, `state`, `scroll`, `diagnostics`), is
read from `data`, so `field.value` reads `data.value`; a data field that shares an element field's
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

## Perf

`perf` counts the work the app does in the frames the harness steps: frames, elements built and
laid out, text shaped, glyphs rasterized, draws recorded. A count depends only on what the app did,
not on the machine or how busy it was, so the same steps give the same counts on every run and
every computer, and a test can hold the app to a budget:

```text
test "an idle frame does no new work" --reduced-motion
perf --reset
wait --frames 30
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
| `requested.any`, `.input`, `.animation`, `.layout`, `.window` | Frames that asked for another, in all and by reason. An idle app asks for none. |
| `elements.live` | Elements in the last frame. |
| `elements.built` | Elements built, summed over frames: an element built in 10 frames counts 10. |
| `elements.created`, `elements.retired` | Elements built for the first time, and elements dropped after a frame that didn't build them. |
| `layout.computed`, `layout.cached` | Elements whose size was worked out, and measurements taken from the frame's cache instead, including a size reused when an element is offered exactly the size it already measured to. |
| `text.requests`, `text.shaped` | Strings laid out, and those that missed the shaping cache and were shaped. |
| `text.cacheResets` | Times the shaping cache filled up and was emptied. |
| `glyphs.rasterized` | Glyphs drawn into the glyph atlas. |
| `draw.calls`, `draw.instances`, `draw.pathTriangles` | Draw commands, instances and path triangles recorded. |
| `memory.frameArenaPeak` | The most any frame's scratch memory used, in bytes. |
| `memory.arenaCommitted`, `memory.arenaCommittedChange` | Memory committed to the app's arenas, in bytes, and its change since the reset, which can be negative. The harness's own memory is left out. |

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
the app was reached. Action commands return a null result, or with `--wait` whether the app
settled.

| Exit | Meaning |
|---|---|
| `0` | Success. |
| `1` | The app rejected the command or a check failed. The app is still running. |
| `2` | A CLI, session or transport error: `invalid_arguments` (usage goes to stderr), `unknown_property`, `unknown_action`, `not_running`, `not_responding`, `app_closed` (the command made the app quit), `app_exited`, `timeout`, `unknown_app`, `app_not_built`, `stale_build`, `harness_disabled`, `build_failed`, `launch_failed`, `protocol_mismatch`, `script_unreadable`, `invalid_test`, `no_tests`, `destination_not_empty`, `template_missing`, `git_failed`, `copy_failed`, `loopui_missing`, `not_a_submodule`, `loopui_modified`, `no_release`, `unknown_release`. |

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
  "stack":["App::Build  src/app.cpp:60","Runtime::Frame  extern/loopui/loopui/runtime/context.cpp:310","... 17 more"],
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
| `stack` | Innermost first, each `function  file:line`. Paths are from the app's source directory, or from LoopUI's checkout. It ends at `Runtime::Frame`, the frame that runs the app's callbacks, and says how many lie below; `reportPath` holds every frame, as addresses. |

A frame with no name appears as `module+0xoffset`: the module has no debugging information beside
it. Names need the `.pdb` beside the executable on Windows, which every build writes, and the
`.dSYM` or the build's object files on macOS.

## How it drives the app

Under the CLI, the app runs in an [offscreen host](writing-an-app.md#hosts-and-the-runtime-context), and an
**automation engine** inside the app process drives it (`harness/automation/`). The engine plays
the part of the operating system and of a person: it finds elements in the frame's UI snapshot,
aims the pointer at them, posts the events a native backend would into the host's queue, and steps
the host's clock, so logical time — and with it animations and timers — moves only by each step.
Commands run between frames, so a snapshot or screenshot never races one.

The CLI keeps sessions, launches, rebuilds and stops apps, runs scripts and records activity. Every other
command it checks with the command language (`harness/automation/command.h`), so a mistake fails
without an app, then forwards to the engine. C++ tests run the same commands in-process through
the same engine, so agents, scripts and tests share one language.

The app listens on a private, per-session local endpoint: a named pipe restricted to the current
user on Windows, a Unix-domain socket in a private directory on macOS. Each CLI invocation (or
`run` script) connects, reads a hello, `{"protocolVersion":2,"pid":N,"frame":N}`, exchanges JSON
lines, and disconnects. Both ends encode and decode lines with `harness/protocol.h`:

| Message | Reply |
|---|---|
| `{"args":["click","save","--wait"]}` | Runs one command and replies as the CLI prints it: `{"ok":true,"frame":N,"result":...}` or `{"ok":false,"frame":N,"error":{"code":"...",...}}`. The CLI removes `--session` and makes `--out` and `--reference` paths absolute first. |
| `{"quit":true}` | Asks the app to quit, as its close button would, and replies `{"ok":true}`. |

**Settling.** A `wait` without a condition steps until the app settles: the last frame asked
for no successor, the event queue is empty, and no one-shot task or HTTP request the app started
is in flight or waiting.
Timed renders such as the caret blink do not count as activity, and neither do periodic tasks.
While only tasks or requests are outstanding, the clock holds still: the engine waits for their
completions without stepping, bounded by `--timeout-ms`. Delayed and periodic tasks run on frame
time, not the platform's timers: one due in 5 s starts after 300 frames, and when the app has
nothing else to do, `wait` steps straight to it in one frame (reason `timers` while it waits). A
`wait` that runs out fails with
`settle_timeout` and lists the busy `reasons`; after an action's `--wait`, the same reasons come
back in its result with `settled: false`. Settling does not wait out the UI's own timers (for
example a tooltip's hover delay); step past them with `wait --frames` instead. An animation that
never ends, such as a spinner, keeps the app from settling, so the Gallery's Controls page never
does: wait on a condition there, or start the app with `--reduced-motion`.

**Aiming.** Targeted actions check their target in the snapshot:

- It must be enabled (`disabled_target`), visible, with it and its visual ancestors above zero
  opacity (`invisible_target`), and untransformed (`transformed_target`).
- Its `geometry.hit` area (its `border` when `hit` is absent) must not be empty
  (`clipped_target`). Virtualized items must first be scrolled into the built tree.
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

Typing checks for an editable, focused input (`not_text_target`, `read_only_target`,
`focus_failed`) and stops with `focus_changed` if focus moves mid-text. Text is limited to 8192
UTF-16 units and delivered in batches. Complete raw pointer sequences before targeted clicks or
scrolls (`pointer_busy`).

Beyond the element tree, the snapshot root carries the routing state these checks use: `focus`,
`hot`, `active`, `focusState`, and `pointer` with its logical position, `buttons`, and the
`hover`, `press` and `scroll` targets the router resolved during the frame.

The harness controls input and time; it only reads what the app rendered. Frame time drives
animations, delayed and periodic tasks, and the local clock (`Time::GetLocalDateTime`, which
`UI::Today` reads): it starts at the system's time, or at `--clock`, and `clock set` moves it.
Task work, HTTP and the file system still run for real: this is controlled frame execution,
**not deterministic replay of external I/O**. It needs native fonts and the native GPU renderer (a software device will do),
but no desktop window. It counts the app's work (see [Perf](#perf)), but is not a profiler: it
reports frame times without sampling where they go.

An app that reaches outside its window (opening links or files, reading the system clipboard,
registering global hotkeys) can check `Runtime::IsAutomated()`, true under the harness from
`App::Initialize` on, and leave the desktop alone, so tests don't open browsers or read the
user's clipboard.
