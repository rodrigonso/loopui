# Agent guide: working in LoopUI

Check every UI change yourself with the `loopui` CLI: start the app, drive it, assert the result and stop
it. Don't ask the user to click through the app, and don't say a change works until you have driven it.

## The edit loop

```powershell
$loopui = '.\build\cmake\windows-x64\harness\Debug\loopui.exe'
& $loopui start Controls                  # build the app and run it offscreen
& $loopui type field Hello
& $loopui assert field value == Hello
& $loopui click open_dialog --wait
& $loopui wait dialog
& $loopui start                           # after each code change
& $loopui stop                            # always: a running app blocks linking on Windows
```

On macOS the CLI is `build/cmake/macos-arm64/harness/Debug/loopui`.

- **Targets** are the ids in the source, such as `S("open_dialog")`. Grep for them or run
  `query --interactive`.
- **Wait for results** with `wait <condition>`; don't sleep or count frames.
- Pipe several commands to `run -`. Pass `--session NAME` when agents share a build tree.
- Check layouts with `--size`, `--theme`, `--scale` and `--reduced-motion`.
- A rejected action, such as `blocked_target`, is a finding about the UI, not a harness bug.
- After a crash, start at `crash.at`. See [When the app crashes](docs/harness.md#when-the-app-crashes).
- Never run `loopui view` or `loopui gallery`. They open windows for a person.

[docs/harness.md](docs/harness.md) covers every command, target, error and exit code.

## Build and test

- **Full build and tests**, needed on a fresh checkout or after changing `harness/`:
  `.\tools\build.ps1 -Architecture x64 -Configuration Debug -Test`, or `./tools/build.sh Debug --test`.
- **App tests:** `loopui test Controls [--only TEXT]`. After editing `templates/app`, run
  `loopui test LoopUITemplateApp templates/app/tests`. Stop the app's other sessions first on Windows.
- Treat every compiler warning as a bug.
- Follow the [test conventions](docs/contributing.md#test-conventions). In `.test` files use
  `key --action edit.deleteWordPrevious` for shortcuts that differ between platforms.
- Never assert timings. Use `perf` work counts.

## Rules

- **Components:** follow the [composition contract](docs/composition.md) and its
  [checklist](docs/composition.md#review-checklist).
- **Code:** no comments. Follow [Language and memory](docs/language-and-memory.md) and the
  [layers](docs/architecture.md#layers).
- **Docs:** keep them short, with one home per topic. Update them with the code.
- **Changelog:** add user-facing changes under `## [Unreleased]` in [CHANGELOG.md](CHANGELOG.md).
- **Agent skill:** update `skills/loopui/SKILL.md` when a command it teaches changes.
