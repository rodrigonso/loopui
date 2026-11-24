# __APP_NAME__: notes for agents

__APP_NAME__ is a desktop app built on LoopUI, which is pinned as the submodule `extern/loopui`.
Change the app under `src/`, not the framework.

## Check every UI change yourself

Drive the app with the `loopui` CLI: build and start it, act on it, check the result and stop it.
Don't ask the user to click through the app, and don't claim a UI change works until you have
driven it.

```powershell
.\tools\build.ps1                                   # once, and after a change to CMake files
$loopui = '.\build\cmake\windows-x64\harness\Debug\loopui.exe'
& $loopui dev __APP_NAME__                         # build the app and start it
& $loopui click increment
& $loopui assert count.text == 1
& $loopui test __APP_NAME__                        # build, then run every test in tests/
& $loopui stop                                     # always, including after a failure
```

On macOS, build with `./tools/build.sh` and use `build/cmake/macos-arm64/harness/Debug/loopui`.

- After every code change, run `dev` again: it stops the app, builds it and starts it with the
  data it had. A failed build prints `build_failed` with `compilerErrors`: each error's `file`,
  `line`, `column` and `message`. A build that succeeds with warnings lists them the same way
  in `compilerWarnings`: fix them as you would an error.
- A crash ends a command with `app_exited` and a `crash`: its `at` is the line of `src/` to open,
  and its `message` or `detail` says what went wrong there.
- Targets are the string ids the code passes to UI calls, such as `S("increment")` in
  `src/app.cpp`. Grep for the id rather than guessing it.
- Leave each check behind as a test in a `.test` file in `tests/`. Each test runs in a fresh app
  with fresh data. `.\tools\build.ps1 -Test` builds and runs them through CTest.
- `perf` counts the work the app does: elements built, text shaped, draws and more. The counts
  are the same on every run, so `perf --reset`, act, then `perf text.shaped == 0` holds a test to
  a budget.
- To move LoopUI to a newer release, `& $loopui upgrade` (or `upgrade 0.2.0`), then
  `.\tools\build.ps1 -Test`, and fix what the release's entry in
  [extern/loopui/CHANGELOG.md](extern/loopui/CHANGELOG.md) says changed.

## Reference

- [extern/loopui/AGENTS.md](extern/loopui/AGENTS.md) is the full guide to driving an app:
  finding targets, every command, timing, and what each error code means. Its examples use
  LoopUI's Gallery app; here the app is __APP_NAME__.
- [extern/loopui/docs/harness.md](extern/loopui/docs/harness.md) is the CLI's reference.
- [extern/loopui/docs/css.md](extern/loopui/docs/css.md) maps CSS to LoopUI's layout and style
  options: it is flexbox with CSS's names, defaults and edge orders, and says where it differs.
- [extern/loopui/docs/writing-an-app.md](extern/loopui/docs/writing-an-app.md) covers the
  `App::` lifecycle, CMake options and how to lay out a larger app, and
  [extern/loopui/docs/components.md](extern/loopui/docs/components.md) the components.
- [extern/loopui/docs/services.md](extern/loopui/docs/services.md) covers HTTP, background tasks,
  JSON, files, settings and logging, and the threads their callbacks run on.
