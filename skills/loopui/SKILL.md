---
name: loopui
description: Build, run, drive and test LoopUI desktop apps with the `loopui` CLI, and look up LoopUI's C++ API. Use when a project has a loopui.json file or includes loopui/loopui.h, when changing or checking such an app's UI, or when the user mentions LoopUI.
---

# LoopUI

LoopUI is a C++ framework for desktop apps. The `loopui` CLI builds an app, runs it offscreen, sends
it real input and reports its UI as JSON. Check every UI change with it yourself: don't ask the user
to click through the app, and don't say a change works until you have driven it.

`loopui` is on PATH. If a shell doesn't find it, run `%LOCALAPPDATA%\loopui\bin\loopui.exe` on Windows
or `~/.loopui/bin/loopui` on macOS. Run it from the app's project directory, where `loopui.json` is.
In a checkout of LoopUI itself, follow that repository's `AGENTS.md` instead.

## The edit loop

```sh
loopui start                      # build the app and run it offscreen
loopui query --interactive        # the controls, with their ids and state
loopui click increment --wait     # act, then let the UI settle
loopui assert count text == 1     # check
loopui screenshot                 # look: prints the PNG's path
loopui stop                       # always, including after a failure
```

- After each code change, run `loopui start` again. It rebuilds and reloads the app, which resets its
  in-memory state. Fix `compilerErrors` and `compilerWarnings` before going on.
- To send several commands at once, put them in a file without the `loopui` prefix and use
  `loopui run FILE`, or pipe them to `loopui run -`.
- Pass `--session NAME` on every command if another agent may be driving the same project.
- Don't run `loopui view` or `loopui gallery`. They open windows for a person.

## Targets

A target is the string id in the code, such as `S("increment")`. Find it with `query --interactive` or
grep instead of guessing. Without a unique id, use options: `click --name "Save"`,
`click --type collectionRow --text media --in files`.

## Waiting

The app keeps running between commands, so don't sleep or count frames. Wait for the result:
`loopui wait dialog`, `loopui wait status text == Done --timeout-ms 60000`. `--wait` after an action
waits for the UI to settle, not for work the app does in the background.

## When a command fails

| Error | Do |
|---|---|
| `not_running` | Run `loopui start`, from the project directory and with the same `--session`. |
| `missing_target` | Check `suggestions`, then `query --interactive`. |
| `blocked_target`, `disabled_target`, `clipped_target` | A person couldn't click it either. Close what covers it, scroll to it, or fix the app. |
| `app_exited` | Open the source line in `crash.at`, fix it and start again. |
| `build_failed` | Fix `compilerErrors`. |

`"activated":false` on a click means no control received it.

## Tests

Leave each check behind in `tests/*.test`, one command per line without the `loopui` prefix:

```text
test "the counter goes up"
click increment
assert count text == 1
```

`loopui test` builds the app and runs them all, each in a fresh app. `loopui test --only counter` runs
the ones whose title contains the text. To run one file, name the app first:
`loopui test MyApp tests/app.test`. Stop the running app first on Windows.

## Look things up

Read the docs before opening the SDK's source. They match the version the project pins.

- `loopui help click`: one command's syntax. `loopui --help`: all of them.
- `loopui docs`: the guides. `loopui docs ui --raw` reads one; `harness`, `css`, `styling`, `services`
  and `writing-an-app` are the most useful.
- `loopui docs TextInput --raw`: a component's or type's header, signatures and options.
