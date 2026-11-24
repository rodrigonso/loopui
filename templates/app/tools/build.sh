#!/bin/sh
# Builds the app with LoopUI's build script:
# tools/build.sh [Debug|Release] [--configure-only | --test] [--release-harness]
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
loopui="$root/extern/loopui/tools/build.sh"
[ -f "$loopui" ] || {
    echo "extern/loopui is missing. Run: git submodule update --init" >&2
    exit 1
}
exec sh "$loopui" --source-dir "$root" "$@"
