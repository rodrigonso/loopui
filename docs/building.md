# Building LoopUI from source

To build an app with the SDK, use [the CLI](harness.md#making-an-app). To work on the framework, clone
the repository and run a wrapper script. Each builds a gallery you can open with `loopui gallery`.

## Windows

```powershell
.\tools\build.ps1 -Architecture x64 -Configuration Debug -Test
.\build\cmake\windows-x64\harness\Debug\loopui.exe gallery
```

You need:

- CMake 3.25+ and Ninja
- LLVM with `clang-cl`, `lld-link`, `llvm-lib` and `llvm-rc`. STL 14.52 (Visual Studio 18) and later need
  Clang 22; CI uses 22.1.8. It is found in `C:\Program Files\LLVM`, on `PATH` or through
  `LOOPUI_LLVM_ROOT`.
- Windows SDK 10.0.22621 or newer
- The Microsoft STL and runtime libraries, from Visual Studio or its Build Tools

No developer shell is needed. Use `-Architecture ARM64` for Windows on Arm.

## macOS

```sh
./tools/build.sh Debug --test
./build/cmake/macos-arm64/harness/Debug/loopui gallery
```

You need Apple Silicon, macOS 14+, Xcode, CMake 3.25+ and Ninja.

Release builds turn off SLP vectorisation when compiling and linking, because AppleClang 17 can lose zeroed struct
fields with it.

## Build options

| `build.ps1` | `build.sh` | Effect |
|---|---|---|
| `-Configuration Release` | `Release` | Optimised build with full LTO |
| `-Test`, `-TestFilter REGEX` | `--test`, `--test-filter REGEX` | Runs the [tests](contributing.md#tests), or some of them, after building |
| `-Target Controls` | `--target Controls` | Builds one target |
| `-HotReload` | `--hot-reload` | Debug only: builds apps for [hot reload](writing-an-app.md#hot-reload) |
| `-ConfigureOnly` | `--configure-only` | Reconfigures without building |
| `-KeepGoing` | `--keep-going` | Reports every independent failure |

SDK apps hot reload in Debug by default; `loopui build --no-hot-reload` turns it off. Framework checkouts
don't unless you ask.

You can also use the CMake presets, such as `cmake --preset windows-x64` then
`cmake --build --preset windows-x64-debug`. On macOS they are `macos-arm64` and `macos-arm64-debug`.

`build.ps1`, `build.sh` and `loopui build` export `build/compile_commands.json` for `clangd` and other
IDEs. Preset builds only write it to `build/cmake/<preset>`.

## Shaders

Shaders are written in WGSL and compiled by [LoopShader](../tools/loopshader/README.md) for both
platforms.

- **App shaders:** declare them with `loopui_add_shader`. See [App shaders](ui.md#app-shaders).
- **Renderer shaders:** edit `loopui/renderer/shaders/*.wgsl`. Each `loopui_shader` in `CMakeLists.txt`
  registers one `*_vs` or `*_ps` module. Keep `shader_abi.h` in sync.

## Releases

Before 1.0, a minor release can change APIs and a patch release only fixes bugs.

1. Set `project(LoopUI VERSION X.Y.Z)` and `LOOPUI_VERSION_SUFFIX` in `CMakeLists.txt`. The suffix is
   `""` for a stable release or, for example, `"-beta.2"`.
2. For a stable release, rename `## [Unreleased]` in [CHANGELOG.md](../CHANGELOG.md) to
   `## [X.Y.Z] - YYYY-MM-DD` and add a new empty `## [Unreleased]` above it.
3. Merge the release commit through a pull request. Every change to `master` needs one, with the `Windows`
   and `macOS ARM64` checks passing.
4. Tag the merged commit with the full version: `git tag v0.1.0 && git push origin v0.1.0`.

CI checks the tag, builds every platform and publishes the source SDK, CLI, libraries and checksums.
