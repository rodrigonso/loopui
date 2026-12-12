# Building

```powershell
.\tools\build.ps1 -Architecture AMD64 -Configuration Debug
.\tools\build.ps1 -Architecture ARM64 -Configuration Release
```

`AMD64` and `x64` select the same `windows-x64` preset.

The wrappers configure a build tree once; afterwards the build regenerates it when a CMake
file changes, and `-ConfigureOnly` (`--configure-only`) configures again on request. A build
with nothing to do takes under a second. `-Target Controls` builds one target and what it needs
instead of everything, which is what [`loopui start`](harness.md#edit-build-look) does after a
change to an app. `-KeepGoing` builds everything it can after an error, so that one run shows
every error: for a change that touches many files. A step that fails ends the script with that
step's exit code.

Release builds of `HARNESS` apps leave the [harness](harness.md#release-builds) out, so they
ship without it. `-ReleaseHarness` (`--release-harness`) puts it in, so agents can drive a
Release build. Each run sets the choice for the build tree, so a run without the switch takes
the harness back out.

In Debug builds, `-HotReload` (`--hot-reload`) sets `LOOPUI_HOT_RELOAD=ON`, building `LoopUI` as
a shared library and splitting `HARNESS` apps into a thin host executable and a reloadable
`<App>_module` library for sub-second [`loopui start`](harness.md#hot-reload) reloads. `loopui.json`
SDK apps enable Debug hot reload by default (`loopui build --no-hot-reload` opts out); Release
builds always stay static with full LTO.

The Windows wrapper builds with CMake, Ninja Multi-Config, `clang-cl`, `lld-link`, `llvm-lib`
and `llvm-rc`. It discovers the installed tools, Windows SDK and target-specific Microsoft
STL/UCRT libraries without invoking MSBuild, `cl.exe`, `link.exe`, `lib.exe`, `rc.exe`,
`vcvarsall` or `VsDevCmd`. The Microsoft ABI and runtime are retained deliberately; only the
compiler and build driver are replaced.

Every configuration emits full PDB debug symbols (for example `Controls.pdb` and `loopui.pdb`). Release keeps those symbols while using
aggressive optimization, dead-code/data folding and LLVM full LTO.

**Requirements**

- CMake 3.25+ and Ninja
- Standalone LLVM with `clang-cl`, `lld-link`, `llvm-lib` and `llvm-rc`, new enough for the
  installed STL: STL 14.52 (Visual Studio 18) and later need Clang 22. CI installs LLVM 22.1.8.
- Windows 10/11 SDK with `Presentation.h` and `fxc`
- MSVC-compatible STL/vcruntime headers and x64/ARM64 libraries

The toolchain finds LLVM under `C:\Program Files\LLVM`, on `PATH`, or via `LOOPUI_LLVM_ROOT`;
no developer shell is needed. Visual Studio can open the repository as a CMake project and use
the checked-in presets. With the environment already configured, the wrapper is equivalent to:

```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64-debug
```

**macOS** is Apple Silicon only, uses AppleClang and Ninja Multi-Config, and targets macOS 14.0.
Every configuration emits `Controls.app.dSYM`; Release adds full LTO.

```sh
./tools/build.sh Debug
# Equivalent:
cmake --preset macos-arm64
cmake --build --preset macos-arm64-release
```

Seven checked-in Metal shader sources compile offline with `xcrun metal` into one
`LoopUI.metallib`, which every app bundle embeds. `./tools/ci/verify-build.sh Debug|Release`
inspects the archive, executable architecture, deployment target, frameworks, bundle metadata,
resources, metallib and Ninja commands without launching the app.

## Releases

LoopUI's version is the one in `project(LoopUI VERSION X.Y.Z)` in `CMakeLists.txt`, and
`loopui version` reports it. Before 1.0, a minor release can change APIs and a patch release only
fixes bugs. To release:

1. Set the version in `CMakeLists.txt`.
2. In [CHANGELOG.md](../CHANGELOG.md), rename `## [Unreleased]` to `## [X.Y.Z] - YYYY-MM-DD` and
   start a new, empty `## [Unreleased]` above it.
3. Commit, then push a `v*` tag for that commit:

```sh
git tag v0.1.0 && git push origin v0.1.0
```

CI fails the release when the tag doesn't match the version or the changelog has no section for
it. Once both platform builds succeed, it publishes a GitHub Release with:

- `LoopUI-<ver>-src.tar.gz` — the full source SDK archive
- `loopui-cli-windows-x64.zip`, `loopui-cli-windows-arm64.zip`, `loopui-cli-macos-arm64.zip` — standalone `loopui` CLI binaries
- `LoopUI-windows-x64-release.zip`, `LoopUI-windows-arm64-release.zip`, `LoopUI-macos-arm64-release.zip` — Release libraries, `loopui` CLI binaries (with `loopui gallery` and `loopui view`), and debug symbols
- `SHA256SUMS.txt` covering every release archive

A tag with a suffix, such as `v0.2.0-rc.1`, publishes a prerelease. Apps pin the SDK version and
SHA-256 in `loopui.json` and update with `loopui sdk upgrade`; see
[Upgrading LoopUI](harness.md#upgrading-loopui).
