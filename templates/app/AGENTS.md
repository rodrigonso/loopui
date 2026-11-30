# __APP_NAME__: notes for agents

__APP_NAME__ is a desktop app built on LoopUI. Its pinned SDK version lives in `loopui.json`.
Change the app under `src/`, not the SDK.

## Check every UI change yourself

Drive the app with the `loopui` CLI: build and start it, act on it, check the result and stop it.
Don't ask the user to click through the app, and don't claim a UI change works until you have
driven it.

```sh
loopui dev                          # build the app and start it
loopui click increment
loopui assert count.text == 1
loopui test                         # build, then run every test in tests/
loopui stop                         # always, including after a failure
```

- After every code change, run `loopui dev` again: it hot-reloads the running app when only app
  sources changed, or pass `loopui dev --restart` for a full rebuild and fresh process. A failed
  build prints `build_failed` with `compilerErrors`: each error's `file`, `line`, `column` and
  `message`. A build that succeeds with warnings lists them the same way in `compilerWarnings`: fix
  them as you would an error.
- A crash ends a command with `app_exited` and a `crash`: its `at` is the line of `src/` to open,
  and its `message` or `detail` says what went wrong there.
- Targets are the string ids the code passes to UI calls, such as `S("increment")` in
  `src/app.cpp`. Grep for the id rather than guessing it.
- Leave each check behind as a test in a `.test` file in `tests/`. Each test runs in a fresh app
  with fresh data. `loopui test` builds and runs them all. On Windows, stop any running `loopui dev`
  session first (or pass `loopui test --no-build`) so the build can overwrite the executable.
- Run `loopui query --diagnostics` to check for layout issues (`zeroSize`, `clipped`, `overflow`,
  `truncated`) without dumping the full UI tree.
- `loopui perf` counts the work the app does: elements built, text shaped, draws and more. The
  counts are the same on every run, so `perf --reset`, act, then `perf text.shaped == 0` holds a
  test to a budget.
- To move LoopUI to a newer release, run `loopui upgrade` (or `loopui upgrade 0.2.0`), then
  `loopui test`, and fix what the release's changelog says changed.

## Reference

Run `loopui docs --raw` to list all guides in the pinned SDK and `loopui docs <topic> --raw` (for
example `harness`, `css`, `components`, `services`, `styling`, `writing-an-app`) to read one
directly as plain Markdown. For exact C++ `#include` paths, signatures, options, and results, query
the generated API reference with `loopui docs api <query> --raw` (for example
`loopui docs api TextInput --raw`, `loopui docs api StatusBar --raw`, or
`loopui docs api FileSystem --raw`; `loopui docs api Index --raw` lists every public header).
