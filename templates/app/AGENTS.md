# __APP_NAME__: notes for agents

__APP_NAME__ is a desktop app built on [LoopUI](https://github.com/rodrigonso/loopui). `loopui.json`
pins its SDK version. Change the app under `src/`, not the SDK.

- Use the `loopui` skill to build, drive and test the app. It is installed with the `loopui` CLI;
  without it, start with `loopui --help` and `loopui docs harness --raw`.
- Check every UI change by driving the app yourself, then stop the app.
- Leave each check behind as a test in `tests/`, and run `loopui test` before you finish.
- Look up LoopUI's API with `loopui docs <name> --raw` before reading the SDK's source.
