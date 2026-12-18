#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
if [ "$(uname -s)" != Darwin ] || [ "$(sw_vers -productVersion | cut -d. -f1)" -lt 26 ]; then
    echo "The native glass comparison requires macOS 26 or newer." >&2
    exit 1
fi
out="$PWD/build/glass"
case "${1:-}" in
    "") source="$PWD/harness/cli/gallery/st_mary_lake.jpg" ;;
    --reuse) source=--reuse ;;
    *) echo "Usage: $0 [--reuse]" >&2; exit 2 ;;
esac

mkdir -p "$out"
./tools/build.sh Release --target GlassComparisonApp --target LoopUICli
xcrun swiftc -O -warnings-as-errors -target arm64-apple-macos26.0 \
    tests/glass/driver.swift tests/glass/native.swift tests/glass/compare.swift -o "$out/reference"
"$out/reference" "$out" "$PWD/build/cmake/macos-arm64/harness/Release/loopui" "$source"
echo "Report: $out/index.html"
