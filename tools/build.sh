#!/bin/sh
set -eu

usage() {
    echo "Usage: $0 [Debug|Release] [--configure-only | --test] [--test-filter REGEX] [--release-harness] [--hot-reload] [--target NAME]... [--keep-going] [--source-dir DIR] [--cli PATH]" >&2
    exit 2
}

configuration=Debug
configure_only=0
run_tests=0
test_filter=
# Links the harness into Release builds of HARNESS apps, so the loopui CLI can drive them.
# Release builds leave it out otherwise, so they ship without it. Every run sets the choice for
# the build tree: a run without the option takes the harness back out.
release_harness=OFF
hot_reload=OFF
source_dir=
targets=
keep_going=0
cli_path=
while [ $# -gt 0 ]; do
    case "$1" in
        Debug|Release) configuration=$1 ;;
        --configure-only) configure_only=1 ;;
        --test) run_tests=1 ;;
        --test-filter) [ $# -gt 1 ] || usage; test_filter=$2; shift ;;
        --release-harness) release_harness=ON ;;
        --hot-reload) hot_reload=ON ;;
        --target) [ $# -gt 1 ] || usage; targets="${targets:+$targets }$2"; shift ;;
        --keep-going) keep_going=1 ;;
        --cli) [ $# -gt 1 ] || usage; cli_path=$2; shift ;;
        # An app that consumes LoopUI via the SDK.
        --source-dir) [ $# -gt 1 ] || usage; source_dir=$2; shift ;;
        -h|--help) usage ;;
        *) usage ;;
    esac
    shift
done

if [ -n "$test_filter" ] && [ "$run_tests" -eq 0 ]; then
    echo "--test-filter requires --test." >&2
    exit 2
fi
if [ "$hot_reload" = ON ] && [ "$configuration" = Release ]; then
    echo "--hot-reload is supported for Debug builds only." >&2
    exit 2
fi

[ "$(uname -s)" = Darwin ] || {
    echo "LoopUI's macOS build must run on macOS." >&2
    exit 1
}
[ "$(uname -m)" = arm64 ] || {
    echo "LoopUI's macOS build requires an Apple Silicon arm64 host." >&2
    exit 1
}

command -v cmake >/dev/null 2>&1 || { echo "CMake is required." >&2; exit 1; }
command -v ninja >/dev/null 2>&1 || { echo "Ninja is required." >&2; exit 1; }
command -v xcrun >/dev/null 2>&1 || { echo "The Xcode toolchain is required." >&2; exit 1; }
xcrun --find clang++ >/dev/null
xcrun --find dsymutil >/dev/null
xcrun --find metal >/dev/null
xcrun --find metallib >/dev/null

framework_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
repo_root="$framework_root"
if [ -n "$source_dir" ]; then
    [ -d "$source_dir" ] || { echo "Source directory does not exist: $source_dir" >&2; exit 1; }
    repo_root=$(CDPATH= cd -- "$source_dir" && pwd)
fi
[ -f "$repo_root/CMakeLists.txt" ] || {
    echo "Source directory does not contain CMakeLists.txt: $repo_root" >&2
    exit 1
}
preset=macos-arm64
build_root="$repo_root/build/cmake/$preset"

cd "$repo_root"
# A configured tree regenerates itself during the build when a CMake file changes, so
# configuring again would only add time to every build, unless the Release harness choice or SDK changed.
cached_release_harness=$(sed -n 's/^LOOPUI_RELEASE_HARNESS:BOOL=//p' "$build_root/CMakeCache.txt" 2>/dev/null || true)
cached_hot_reload=$(sed -n 's/^LOOPUI_HOT_RELOAD:BOOL=//p' "$build_root/CMakeCache.txt" 2>/dev/null || true)
cached_sdk_dir=$(sed -n 's/^LoopUI_DIR:[^=]*=//p' "$build_root/CMakeCache.txt" 2>/dev/null || true)
sdk_cmake_dir="$framework_root/cmake"
sdk_changed=0
if [ "$repo_root" != "$framework_root" ] && [ "$cached_sdk_dir" != "$sdk_cmake_dir" ]; then
    sdk_changed=1
fi
if [ "$configure_only" -eq 1 ] || [ ! -f "$build_root/build-$configuration.ninja" ] ||
    [ "$cached_release_harness" != "$release_harness" ] || [ "$cached_hot_reload" != "$hot_reload" ] || [ "$sdk_changed" -eq 1 ]; then
    set -- -S "$repo_root" -B "$build_root" -G "Ninja Multi-Config" \
        -DCMAKE_CONFIGURATION_TYPES="Debug;Release" \
        -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
        -DCMAKE_OBJCXX_COMPILER=/usr/bin/clang++ \
        -DCMAKE_OSX_ARCHITECTURES=arm64 \
        -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 \
        "-DCMAKE_MAKE_PROGRAM=$(command -v ninja)" \
        "-DLOOPUI_RELEASE_HARNESS=$release_harness" \
        "-DLOOPUI_HOT_RELOAD=$hot_reload"
    if [ "$repo_root" != "$framework_root" ]; then
        set -- "$@" "-DLoopUI_DIR=$sdk_cmake_dir" "-DCMAKE_PREFIX_PATH=$sdk_cmake_dir"
    fi
    if [ -n "$cli_path" ]; then
        set -- "$@" "-DLOOPUI_CLI=$cli_path"
    fi
    cmake "$@"
fi
if [ "$configure_only" -eq 0 ]; then
    set -- --build "$build_root" --config "$configuration"
    if [ -n "$targets" ]; then
        # shellcheck disable=SC2086
        set -- "$@" --target $targets
    fi
    if [ "$keep_going" -eq 1 ]; then
        set -- "$@" -- -k 0
    fi
    cmake "$@"
fi
if [ "$run_tests" -eq 1 ]; then
    [ "$configure_only" -eq 0 ] || usage
    jobs=$(sysctl -n hw.ncpu 2>/dev/null || echo 4)
    set -- --test-dir "$build_root" -C "$configuration" --output-on-failure --parallel "$jobs"
    if [ -n "$test_filter" ]; then
        set -- "$@" -R "$test_filter"
    fi
    ctest "$@"
fi
