#!/bin/sh
set -eu

usage() {
    echo "Usage: $0 [Debug|Release] [--configure-only | --test] [--test-filter REGEX] [--hot-reload] [--target NAME]... [--keep-going] [--source-dir DIR] [--cli PATH]" >&2
    exit 2
}

configuration=Debug
configure_only=0
run_tests=0
test_filter=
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
        --hot-reload) hot_reload=ON ;;
        --target) [ $# -gt 1 ] || usage; targets="${targets:+$targets }$2"; shift ;;
        --keep-going) keep_going=1 ;;
        --cli) [ $# -gt 1 ] || usage; cli_path=$2; shift ;;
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
cached_hot_reload=$(sed -n 's/^LOOPUI_HOT_RELOAD:BOOL=//p' "$build_root/CMakeCache.txt" 2>/dev/null || true)
cached_compile_commands=$(sed -n 's/^CMAKE_EXPORT_COMPILE_COMMANDS:[^=]*=//p' "$build_root/CMakeCache.txt" 2>/dev/null || true)
cached_sdk_dir=$(sed -n 's/^LoopUI_DIR:[^=]*=//p' "$build_root/CMakeCache.txt" 2>/dev/null || true)
sdk_cmake_dir="$framework_root/cmake"
sdk_changed=0
if [ "$repo_root" != "$framework_root" ] && [ "$cached_sdk_dir" != "$sdk_cmake_dir" ]; then
    sdk_changed=1
fi
sync_compile_commands() {
    src="$build_root/compile_commands.json"
    dst="$repo_root/build/compile_commands.json"
    [ -f "$src" ] || return 0
    if [ ! -f "$dst" ] || ! cmp -s "$src" "$dst"; then
        tmp="$dst.tmp.$$"
        cp -p "$src" "$tmp" && mv -f "$tmp" "$dst"
    fi
}
if [ "$configure_only" -eq 1 ] || [ ! -f "$build_root/build-$configuration.ninja" ] ||
    [ "$cached_hot_reload" != "$hot_reload" ] || [ "$cached_compile_commands" != ON ] || [ "$sdk_changed" -eq 1 ]; then
    set -- -S "$repo_root" -B "$build_root" -G "Ninja Multi-Config" \
        -DCMAKE_CONFIGURATION_TYPES="Debug;Release" \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
        -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
        -DCMAKE_OBJCXX_COMPILER=/usr/bin/clang++ \
        -DCMAKE_OSX_ARCHITECTURES=arm64 \
        -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 \
        "-DCMAKE_MAKE_PROGRAM=$(command -v ninja)" \
        "-DLOOPUI_HOT_RELOAD=$hot_reload"
    if [ "$repo_root" != "$framework_root" ]; then
        set -- "$@" "-DLoopUI_DIR=$sdk_cmake_dir" "-DCMAKE_PREFIX_PATH=$sdk_cmake_dir"
    fi
    if [ -n "$cli_path" ]; then
        set -- "$@" "-DLOOPUI_CLI=$cli_path"
    fi
    cmake "$@"
    sync_compile_commands
fi
if [ "$configure_only" -eq 0 ]; then
    set -- --build "$build_root" --config "$configuration"
    if [ -n "$targets" ]; then
        set -- "$@" --target $targets
    fi
    if [ "$keep_going" -eq 1 ]; then
        set -- "$@" -- -k 0
    fi
    build_rc=0
    cmake "$@" || build_rc=$?
    sync_compile_commands
    [ "$build_rc" -eq 0 ] || exit "$build_rc"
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
