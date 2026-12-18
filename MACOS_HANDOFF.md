# macOS validation: platform and renderer refactor

Validate `refactor/platform-boundaries` on Apple Silicon. The code tip is `184e01b1`;
the six changes start after `26438dd3`. Read `AGENTS.md` before working. Windows was
exercised, but the native Apple paths have not been built or run here.

Validate this branch as pushed first. At handoff, `origin/master` had advanced to
`91cdbcb6` and a merge preview conflicted in `CHANGELOG.md`. Do not mix that update
into the initial results. Use `26438dd3` in a separate worktree for baseline checks.

## Run from the repository root

Use macOS 14+, native arm64, CMake 3.25+, Ninja and Xcode with the Metal toolchain.
Use a logged-in desktop session for the native window tests. The following mirrors
the macOS jobs in `.github/workflows/build.yml`, including Release unit tests.

```sh
(
  set -eu
  git rev-parse HEAD
  sw_vers
  uname -m
  xcodebuild -version
  xcrun --find metal
  xcrun --find metallib
  ./tools/build.sh Debug --test
  ./tools/ci/verify-build.sh Debug
  ./tools/build.sh Release --target LoopUI --target Controls --target LoopUICli --target LoopUIUnitTests
  ./tools/ci/verify-build.sh Release
  ctest --test-dir build/cmake/macos-arm64 -C Release -R '^LoopUIUnitTests$' --output-on-failure --no-tests=error
  ./tools/build.sh Debug --hot-reload --test \
    --test-filter '^(LoopUIHotReloadTests|LoopUIControlsTests|LoopUIUnitTests|LoopUITemplateTests)$'
  ./tools/ci/verify-build.sh Debug
)
```

## Check the Apple paths

- **AppKit and Metal:** Check resize handoff, including a rapid return to the original
  size and shutdown while resizing. Look for stale surfaces, blank edges and hangs.
  Offscreen resizing alone does not verify native window presentation.
- **Metal and Core Text:** Check `GlyphCache_`, `Fonts_`, `Renderer_AlternatingPathLoads_`
  and `Image_` in `build/cmake/macos-arm64/tests/Debug/LoopUIUiTests` using `--only`
  with one substring at a time if needed. Look for missing glyphs, stale textures or
  lost paths after buffers shrink.
- **Runtime and services:** Check `Window_ResizeWait_`, `Image_RegistryGrowth_`,
  `EventQueue_`, `Tasks_` and `Http` in `LoopUIUnitTests`. Pay particular attention to
  NSURLSession cancellation and shutdown.

Run this offscreen smoke check after the builds. It uses the Release app, not the
hot-reload Debug build. Stop the session even if an assertion fails.

```sh
(
  set -eu
  cli=build/cmake/macos-arm64/harness/Release/loopui
  ui() { "$cli" --session platform-mac "$@"; }
  ui start Controls --config Release --no-build --reduced-motion --scale 1
  trap 'ui stop' EXIT
  ui run - <<'EOF'
wait
type field "hello world" --wait
assert field.value == "hello world"
click --in surface --text Frost --wait
click open_dialog --wait
assert dialog.style.backdropShader == true
key escape --wait
click --in surface --text "Liquid Glass" --wait
click open_dialog --wait
resize 960x640
prefer scale 2
resize 1280x800
prefer scale 1
wait
assert dialog.style.backdropShader == true
perf --reset
wait --frames 30
perf shader.snapshots == 30
perf shader.surfaceCreates == 0
perf --top 0
EOF
  ui stop
  trap - EXIT
)
```

Report the SHA, macOS and Xcode versions, build/test totals, warnings, native resize
coverage and anything skipped. For failures, include the first diagnostic, a reproducible
command and whether the same case fails on the baseline. Keep unrelated dashboard
and hover optimizations out of this branch.
