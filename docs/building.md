# Building LoopUI from source

For an SDK app, use [the CLI](harness.md#making-an-app). To work on the framework:

```sh
git clone https://github.com/rodrigonso/loopui.git
cd loopui
```

## Windows

```powershell
.\tools\build.ps1 -Architecture x64 -Configuration Debug -Test
.\build\cmake\windows-x64\harness\Debug\loopui.exe gallery
```

`AMD64` and `x64` select the same `windows-x64` preset. Use `-Architecture ARM64` for
Windows on Arm and `-Configuration Release` for an optimised build.

The wrapper uses CMake, Ninja Multi-Config and LLVM without MSBuild or a developer shell.
It discovers the Windows SDK and target-specific Microsoft STL/UCRT libraries, retaining
the Microsoft ABI and runtime.

Every configuration emits full PDB debug symbols (for example `Controls.pdb` and `loopui.pdb`). Release keeps those symbols while using
aggressive optimization, dead-code/data folding and LLVM full LTO.

**Requirements**

- CMake 3.25+ and Ninja
- Standalone LLVM with `clang-cl`, `lld-link`, `llvm-lib` and `llvm-rc`, new enough for the
  installed STL: STL 14.52 (Visual Studio 18) and later need Clang 22. CI installs LLVM 22.1.8.
- Windows SDK 10.0.22621 or newer with `Presentation.h`, `DWMWA_SYSTEMBACKDROP_TYPE` and `fxc`
- MSVC-compatible STL/vcruntime headers and x64/ARM64 libraries

The toolchain finds LLVM under `C:\Program Files\LLVM`, on `PATH`, or via `LOOPUI_LLVM_ROOT`;
no developer shell is needed. Visual Studio can open the repository as a CMake project and use
the checked-in presets. To build Debug without tests in a configured environment:

```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64-debug
```

## macOS

Use Apple Silicon, macOS 14+, Xcode (AppleClang and Metal), CMake 3.25+ and Ninja.

```sh
./tools/build.sh Debug --test
./build/cmake/macos-arm64/harness/Debug/loopui gallery
```

Every configuration emits `Controls.app.dSYM`; Release adds full LTO.

To build Debug without running tests using the equivalent CMake presets:

```sh
cmake --preset macos-arm64
cmake --build --preset macos-arm64-debug
```

LoopUI embeds the offline-compiled `LoopUI.metallib` in the framework library.
App bundles need no separate shader resource. `./tools/ci/verify-build.sh Debug|Release`
inspects the archive, executable architecture, deployment target, frameworks, bundle metadata,
resources, metallib and Ninja commands without launching the app.

## Build options

The wrappers configure once. CMake regenerates the build tree when its inputs change.
Use `-ConfigureOnly` (`--configure-only`) to reconfigure explicitly. On Windows,
`-Target Controls` builds just that target and its dependencies; `-KeepGoing` reports
independent failures in one run. A failed step sets the script's exit code.
See [Contributing](contributing.md#tests) for the test suites.

| App | Default | Override |
|---|---|---|
| Debug | SDK apps use hot reload; framework checkouts use a static build. | Enable `LOOPUI_HOT_RELOAD` with `-HotReload` or `./tools/build.sh Debug --hot-reload`. For a static SDK build use `loopui build --no-hot-reload`. |
| Release | Static with full LTO. | None. |

See [module lifecycle and CMake targets](writing-an-app.md#hot-reload),
[reload and restart behaviour](harness.md#hot-reload) and [release builds](harness.md#release-builds).

## Shaders

`loopui_add_shader` embeds [app shaders](ui.md#app-shaders) in the app or its hot-reload
module. Built-in effects in `loopui/ui/effects/` use the same build step.

For renderer primitives, edit `loopui/renderer/shaders/*.wgsl`. Each `loopui_shader` declaration in
`CMakeLists.txt` registers one `*_vs` or `*_ps` module, its entry point and
shared WGSL inputs for both platforms. Only the compiled shaders ship with the app.
There is no native shader fallback.

Both platforms build [LoopShader](../tools/loopshader/README.md) as a native C++20 host
tool, including when cross-compiling for Windows ARM64. CMake generates `constants.wgsl`.

Both backends use WGSL binding numbers directly. Graphics uniforms use slot 2
after Metal's vertex streams, and clips use slot 4. Quads use textures 0 and 1
for images and glyphs. App shaders use uniform buffer 3 and textures 5-8.
Keep `shader_abi.h` in sync with WGSL. FXC compiles the HLSL for Shader Model 5.
Xcode compiles the MSL to AIR and links it into `LoopUI.metallib`.

Windows uses separate quad fragment entry points for dual-source ClearType and
ordinary alpha blending. Metal samples CoreText masks. Both backends use a
color-only entry point for large, pixel-snapped translucent fills without a
rounded clip mask. Windows also uses it for large opaque fills with blending
disabled. Both backends batch adjacent rings under `loopui_quad_ring` because
the arc branch slowed ordinary quads on Metal.
Glyph rasterization and pipeline state remain native.

For renderer comparisons use the handwritten shader baseline at `0708c33`.
Compare identical Gallery and Controls captures at zero pixel tolerance, and alternate native and candidate
GPU timestamp measurements, including RGB/BGR text and 1–32 levels of clipping.
Check timing outliers against native/native controls and reverse the order before
treating a repeatable difference over 1% as a regression.

## Releases

`loopui version` reports the numeric `project(LoopUI VERSION X.Y.Z)` plus `LOOPUI_VERSION_SUFFIX`
from `CMakeLists.txt`. Before 1.0, a minor release can change APIs and a patch release only
fixes bugs. To release:

1. Set the numeric version and suffix in `CMakeLists.txt`. Use `""` for stable releases or
   `"-beta.2"` for a prerelease such as `v0.8.0-beta.2`.
2. For stable releases only, rename `## [Unreleased]` in [CHANGELOG.md](../CHANGELOG.md) to
   `## [X.Y.Z] - YYYY-MM-DD` and start a new, empty `## [Unreleased]` above it.
3. Commit, then push a tag matching the full CLI version prefixed with `v`:

```sh
git tag v0.1.0 && git push origin v0.1.0
```

CI checks the tag against the Windows and macOS CLIs and requires a changelog section for
stable releases. Once both platform builds succeed, it publishes a GitHub Release with:

- `LoopUI-<ver>-src.tar.gz` — the full source SDK archive
- `loopui-cli-windows-x64.zip`, `loopui-cli-windows-arm64.zip`, `loopui-cli-macos-arm64.zip` — standalone `loopui` CLI binaries with the agent skill the installer adds
- `LoopUI-windows-x64-release.zip`, `LoopUI-windows-arm64-release.zip`, `LoopUI-macos-arm64-release.zip` — Release libraries, `loopui` CLI binaries (with `loopui gallery` and `loopui view`), and Windows debug symbols
- `SHA256SUMS.txt` covering every release archive

A tag with a suffix, such as `v0.2.0-rc.1`, publishes a prerelease. Apps pin the SDK version and
SHA-256 in `loopui.json` and update with `loopui sdk upgrade`; see
[Upgrading LoopUI](harness.md#upgrading-loopui).
