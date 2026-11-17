#!/bin/sh
set -eu

usage() {
    echo "Usage: $0 [Debug|Release] [--configure-only | --test] [--source-dir DIR]" >&2
    exit 2
}

configuration=Debug
configure_only=0
run_tests=0
source_dir=
while [ $# -gt 0 ]; do
    case "$1" in
        Debug|Release) configuration=$1 ;;
        --configure-only) configure_only=1 ;;
        --test) run_tests=1 ;;
        # An app that consumes LoopUI, with presets that match LoopUI's.
        --source-dir) [ $# -gt 1 ] || usage; source_dir=$2; shift ;;
        -h|--help) usage ;;
        *) usage ;;
    esac
    shift
done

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

repo_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
if [ -n "$source_dir" ]; then
    [ -d "$source_dir" ] || { echo "Source directory does not exist: $source_dir" >&2; exit 1; }
    repo_root=$(CDPATH= cd -- "$source_dir" && pwd)
fi
[ -f "$repo_root/CMakePresets.json" ] || {
    echo "Source directory does not contain CMakePresets.json: $repo_root" >&2
    exit 1
}
preset=macos-arm64
build_preset="macos-arm64-$(printf '%s' "$configuration" | tr '[:upper:]' '[:lower:]')"

cd "$repo_root"
# A configured tree regenerates itself during the build when a CMake file changes, so
# configuring again would only add time to every build.
if [ "$configure_only" -eq 1 ] || [ ! -f "build/cmake/$preset/build-$configuration.ninja" ]; then
    cmake --preset "$preset" "-DCMAKE_MAKE_PROGRAM=$(command -v ninja)"
fi
if [ "$configure_only" -eq 0 ]; then
    cmake --build --preset "$build_preset"
fi
if [ "$run_tests" -eq 1 ]; then
    [ "$configure_only" -eq 0 ] || usage
    ctest --test-dir "build/cmake/$preset" -C "$configuration" --output-on-failure
fi
