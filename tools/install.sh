#!/bin/sh
# Installs the LoopUI CLI (and its matching source SDK) into $LOOPUI_HOME (default: ~/.loopui),
# and the agent skill for using it into ~/.agents/skills and, if Claude is set up, ~/.claude/skills.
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

# The skill must match the CLI, and releases up to 0.8.0 have none.
skill="$tmp/extract/skills/loopui"
for agent_root in "$HOME/.agents" "$HOME/.claude"; do
    if [ "$agent_root" = "$HOME/.claude" ] && [ ! -d "$agent_root" ]; then continue; fi
    rm -rf "$agent_root/skills/loopui"
    if [ -d "$skill" ]; then
        mkdir -p "$agent_root/skills"
        cp -R "$skill" "$agent_root/skills/loopui"
        echo "Installed the LoopUI agent skill in $agent_root/skills/loopui."
    fi
done

if [ "$no_sdk" -eq 0 ]; then
    echo "Installing LoopUI SDK $tag..."
    "$bin_dir/loopui" sdk install "$clean_version"
fi

add_to_path() {
    shell_name="$(basename "${SHELL:-}")"
    if [ "$home_dir" = "$HOME/.loopui" ]; then
        path_entry='$HOME/.loopui/bin'
    else
        path_entry="$bin_dir"
    fi

    case "$shell_name" in
        zsh)
            rc_file="${ZDOTDIR:-$HOME}/.zshrc"
            path_line="export PATH=\"$path_entry:\$PATH\""
            reload_cmd="source \"$rc_file\""
            ;;
        bash)
            rc_file="$HOME/.bash_profile"
            path_line="export PATH=\"$path_entry:\$PATH\""
            reload_cmd="source \"$rc_file\""
            ;;
        fish)
            rc_file="${XDG_CONFIG_HOME:-$HOME/.config}/fish/conf.d/loopui.fish"
            path_line="fish_add_path \"$bin_dir\""
            reload_cmd="source \"$rc_file\""
            ;;
        *)
            rc_file="$HOME/.profile"
            path_line="export PATH=\"$path_entry:\$PATH\""
            reload_cmd=". \"$rc_file\""
            ;;
    esac

    if [ -f "$rc_file" ] && { grep -Fq "$bin_dir" "$rc_file" || { [ "$path_entry" != "$bin_dir" ] && grep -Fq "$path_entry" "$rc_file"; }; }; then
        echo ""
        echo "$bin_dir is already configured in $rc_file."
        echo "Restart your terminal or run:"
        echo "  $reload_cmd"
        return 0
    fi

    rc_dir="$(dirname "$rc_file")"
    if mkdir -p "$rc_dir" 2>/dev/null && {
        if [ -s "$rc_file" ]; then
            if [ "$(tail -c 1 "$rc_file" | wc -l)" -eq 0 ]; then
                printf '\n' >> "$rc_file"
            fi
            printf '\n' >> "$rc_file"
        fi
        printf '# LoopUI\n%s\n' "$path_line" >> "$rc_file"
    } 2>/dev/null; then
        echo ""
        echo "Added $bin_dir to PATH in $rc_file."
        echo "Restart your terminal or run:"
        echo "  $reload_cmd"
    else
        echo ""
        echo "Could not update $rc_file automatically. Add LoopUI to your PATH:"
        echo "  $path_line"
    fi
}

case ":${PATH}:" in
    *":$bin_dir:"*) ;;
    *) add_to_path ;;
esac
echo "Done. Run 'loopui doctor' to verify your toolchain, or 'loopui new MyApp' to start."
