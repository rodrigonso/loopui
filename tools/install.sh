#!/bin/sh
# Installs the LoopUI CLI (and its matching source SDK) into $LOOPUI_HOME (default: ~/.loopui).
# Usage:
#   curl -fsSL https://raw.githubusercontent.com/rodrigonso/loopui/master/tools/install.sh | sh
#   LOOPUI_VERSION=0.2.0 sh install.sh
set -eu

repo="${LOOPUI_REPO:-rodrigonso/loopui}"
version="${LOOPUI_VERSION:-}"
no_sdk=0
while [ $# -gt 0 ]; do
    case "$1" in
        --version) version="$2"; shift ;;
        --no-sdk) no_sdk=1 ;;
        *) echo "Usage: $0 [--version X.Y.Z] [--no-sdk]" >&2; exit 2 ;;
    esac
    shift
done

[ "$(uname -s)" = Darwin ] || { echo "This installer supports macOS only." >&2; exit 1; }
[ "$(uname -m)" = arm64 ] || { echo "LoopUI on macOS requires Apple Silicon (arm64)." >&2; exit 1; }

home_dir="${LOOPUI_HOME:-$HOME/.loopui}"
bin_dir="$home_dir/bin"

if [ -z "$version" ]; then
    tag=$(curl -fsSL "https://api.github.com/repos/$repo/releases/latest" \
        | sed -n 's/.*"tag_name"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' | head -n 1)
    [ -n "$tag" ] || { echo "Could not determine the latest LoopUI release." >&2; exit 1; }
else
    case "$version" in
        v*) tag="$version" ;;
        *) tag="v$version" ;;
    esac
fi
clean_version="${tag#v}"
asset="loopui-cli-macos-arm64.zip"
base_url="https://github.com/$repo/releases/download/$tag"

tmp=$(mktemp -d "${TMPDIR:-/tmp}/loopui-install.XXXXXX")
trap 'rm -rf "$tmp"' EXIT

echo "Downloading LoopUI $tag (macos-arm64)..."
curl -fsSL "$base_url/SHA256SUMS.txt" -o "$tmp/SHA256SUMS.txt"
curl -fsSL "$base_url/$asset" -o "$tmp/$asset"

expected=$(awk -v a="$asset" '$2 == a || $2 == ("*" a) { print $1; exit }' "$tmp/SHA256SUMS.txt")
[ -n "$expected" ] || { echo "SHA256SUMS.txt does not list $asset." >&2; exit 1; }
actual=$(shasum -a 256 "$tmp/$asset" | awk '{ print $1 }')
[ "$actual" = "$expected" ] || { echo "SHA-256 mismatch for $asset (expected $expected, got $actual)." >&2; exit 1; }

mkdir -p "$tmp/extract" "$bin_dir"
ditto -x -k "$tmp/$asset" "$tmp/extract"
cp "$tmp/extract/loopui" "$bin_dir/loopui"
chmod +x "$bin_dir/loopui"
xattr -d com.apple.quarantine "$bin_dir/loopui" 2>/dev/null || true

echo "Installed $bin_dir/loopui ($tag)."

if [ "$no_sdk" -eq 0 ]; then
    echo "Installing LoopUI SDK $tag..."
    "$bin_dir/loopui" sdk install "$clean_version"
fi

case ":${PATH}:" in
    *":$bin_dir:"*) ;;
    *)
        echo ""
        echo "Add LoopUI to your PATH:"
        echo "  export PATH=\"$bin_dir:\$PATH\""
        ;;
esac
echo "Done. Run 'loopui doctor' to verify your toolchain, or 'loopui new MyApp' to start."
