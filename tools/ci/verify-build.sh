#!/bin/sh
set -eu

configuration=${1:-Debug}
case "$configuration" in
    Debug|Release) ;;
    *) echo "Usage: $0 [Debug|Release]" >&2; exit 2 ;;
esac

[ "$(uname -s)" = Darwin ] || {
    echo "Build verification must run on macOS." >&2
    exit 1
}

repo_root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
build_root="$repo_root/build/cmake/macos-arm64"
cache="$build_root/CMakeCache.txt"
hot_reload=0
if grep '^LOOPUI_HOT_RELOAD:BOOL=ON$' "$cache" >/dev/null 2>&1; then
    hot_reload=1
    library="$build_root/$configuration/libLoopUI.dylib"
else
    library="$build_root/$configuration/libLoopUI.a"
fi
bundle="$build_root/tests/controls/$configuration/Controls.app"
executable="$bundle/Contents/MacOS/Controls"
dsym="$bundle.dSYM"
dsym_binary="$dsym/Contents/Resources/DWARF/Controls"
plist="$bundle/Contents/Info.plist"
resources="$bundle/Contents/Resources"

fail() {
    echo "verify-build: $*" >&2
    exit 1
}

for output in "$library" "$executable" "$dsym_binary" "$plist" \
    "$resources/app.icns" "$resources/assets/logo.png" "$resources/LoopUI.metallib"; do
    [ -s "$output" ] || fail "missing or empty output: $output"
done
[ -s "$cache" ] || fail "missing CMake cache: $cache"

if [ "$hot_reload" -eq 1 ]; then
    file "$library" | grep 'dynamically linked shared library' >/dev/null || fail "libLoopUI.dylib is not a shared library"
else
    file "$library" | grep 'archive' >/dev/null || fail "libLoopUI.a is not an archive"
fi
file "$executable" | grep 'Mach-O' >/dev/null || fail "Controls is not Mach-O"
file "$resources/LoopUI.metallib" >/dev/null
[ "$(lipo -archs "$library")" = arm64 ] ||
    fail "libLoopUI.a is not arm64-only"
[ "$(lipo -archs "$executable")" = arm64 ] ||
    fail "Controls is not arm64-only"
[ "$(lipo -archs "$dsym_binary")" = arm64 ] ||
    fail "Controls.dSYM is not arm64-only"

executable_uuid=$(xcrun dwarfdump --uuid "$executable" | awk 'NR == 1 { print $2, $3 }')
dsym_uuid=$(xcrun dwarfdump --uuid "$dsym_binary" | awk 'NR == 1 { print $2, $3 }')
[ -n "$executable_uuid" ] || fail "Controls has no debug UUID"
[ "$dsym_uuid" = "$executable_uuid" ] ||
    fail "Controls.dSYM does not match the Controls executable"
xcrun dwarfdump --verify "$dsym_binary" >/dev/null ||
    fail "Controls.dSYM contains invalid DWARF"

minos=$(otool -l "$executable" | awk '
    $1 == "cmd" && $2 == "LC_BUILD_VERSION" { found = 1; next }
    found && $1 == "minos" { print $2; exit }')
[ "$minos" = 14.0 ] || fail "expected deployment target 14.0, found ${minos:-none}"

bundle_id=$(plutil -extract CFBundleIdentifier raw "$plist")
[ "$bundle_id" = dev.loopui.Controls ] ||
    fail "unexpected bundle identifier: $bundle_id"
minimum=$(plutil -extract LSMinimumSystemVersion raw "$plist")
[ "$minimum" = 14.0 ] || fail "unexpected LSMinimumSystemVersion: $minimum"

if [ "$hot_reload" -eq 1 ]; then
    linked=$(otool -L "$executable" "$library")
else
    linked=$(otool -L "$executable")
fi
for framework in AppKit Foundation QuartzCore Metal IOSurface CoreText CoreGraphics ImageIO; do
    printf '%s\n' "$linked" | grep "/$framework.framework/" >/dev/null ||
        fail "missing linked framework: $framework"
done

png_magic=$(od -An -tx1 -N8 "$resources/assets/logo.png" | tr -d ' \n')
[ "$png_magic" = 89504e470d0a1a0a ] || fail "logo.png is not a PNG"
metal_magic=$(od -An -tx1 -N4 "$resources/LoopUI.metallib" | tr -d ' \n')
[ "$metal_magic" = 4d544c42 ] || fail "LoopUI.metallib has an invalid header"

ninja=$(awk '
    /^CMAKE_MAKE_PROGRAM:[^=]*=/ {
        sub(/^[^=]*=/, "")
        if (!found) {
            print
            found = 1
        }
    }
' "$cache")
[ -x "$ninja" ] || fail "configured Ninja executable is unavailable: $ninja"
commands=$("$ninja" -C "$build_root" -f "build-$configuration.ninja" -t commands)
app_executable_rel="tests/controls/$configuration/Controls.app/Contents/MacOS/Controls"
bundle_metallib_rel="tests/controls/$configuration/Controls.app/Contents/Resources/LoopUI.metallib"
app_graph=$("$ninja" -C "$build_root" -f "build-$configuration.ninja" \
    -t graph "$app_executable_rel")
printf '%s\n' "$app_graph" |
    grep "generated/macos/$configuration/metal/LoopUI.metallib" >/dev/null ||
    fail "the app build graph does not depend on the generated metallib"

printf '%s\n' "$commands" | grep 'loopui_check' >/dev/null ||
    fail "source checks do not run the native loopui_check tool"
compiler_commands=$(printf '%s\n' "$commands" |
    awk '/(^|[ \/])clang\+\+([[:space:]]|$).*([[:space:]])-c([[:space:]])/')
[ -n "$compiler_commands" ] ||
    fail "no AppleClang compile commands found"
if printf '%s\n' "$compiler_commands" | grep -v -- '-arch arm64' >/dev/null; then
    fail "a compile command does not target arm64"
fi
if printf '%s\n' "$compiler_commands" |
    grep -v -- '-mmacosx-version-min=14\.0' >/dev/null; then
    fail "a compile command does not target macOS 14.0"
fi
if printf '%s\n' "$compiler_commands" |
    grep -Ev -- '(^|[[:space:]])-std=(c\+\+20|gnu\+\+20|c\+\+2a)([[:space:]]|$)' \
        >/dev/null; then
    fail "a compile command does not select C++20"
fi
classified_commands=$(printf '%s\n' "$compiler_commands" | awk '
    function source_kind(command,    after_c, c, escaped, have_token, i,
            length_, quote, token) {
        after_c = 0
        escaped = 0
        have_token = 0
        quote = ""
        token = ""
        length_ = length(command)

        for (i = 1; i <= length_ + 1; ++i) {
            c = i <= length_ ? substr(command, i, 1) : " "
            if (escaped) {
                token = token c
                escaped = 0
                have_token = 1
            } else if (quote != "") {
                if (c == quote) {
                    quote = ""
                } else if (c == "\\") {
                    escaped = 1
                } else {
                    token = token c
                    have_token = 1
                }
            } else if (c == "\\") {
                escaped = 1
                have_token = 1
            } else if (c == "\"" || c == "\047") {
                quote = c
                have_token = 1
            } else if (c ~ /[[:space:]]/) {
                if (have_token) {
                    if (after_c)
                        return token ~ /\.mm$/ ? "objc" : "cxx"
                    after_c = token == "-c"
                    token = ""
                    have_token = 0
                }
            } else {
                token = token c
                have_token = 1
            }
        }
        return "unknown"
    }

    { print source_kind($0) ":" $0 }
')
unknown_commands=$(printf '%s\n' "$classified_commands" |
    awk 'substr($0, 1, 8) == "unknown:" { print substr($0, 9) }')
[ -z "$unknown_commands" ] ||
    fail "could not extract the -c source argument from a compile command"
objc_commands=$(printf '%s\n' "$classified_commands" |
    awk 'substr($0, 1, 5) == "objc:" { print substr($0, 6) }')
non_objc_commands=$(printf '%s\n' "$classified_commands" |
    awk 'substr($0, 1, 4) == "cxx:" { print substr($0, 5) }')
[ -n "$objc_commands" ] || fail "no Objective-C++ backend commands found"
if printf '%s\n' "$objc_commands" | grep -v -- '-fobjc-arc' >/dev/null; then
    fail "an Objective-C++ backend command does not enable ARC"
fi
if [ -n "$non_objc_commands" ] &&
    printf '%s\n' "$non_objc_commands" | grep -- '-fobjc-arc' >/dev/null; then
    fail "ARC leaked into a C++ compile command"
fi

metal_sources=$(grep -c '^loopui_translate_shader(' "$repo_root/CMakeLists.txt")
if printf '%s\n' "$commands" | grep -F 'cargo build' >/dev/null; then
    fail "Metal shader builds must not depend on Cargo"
fi
wgsl_count=$(printf '%s\n' "$commands" | grep -Ec 'loopshader.*\.wgsl.*--target msl.*\.metal')
[ "$wgsl_count" -eq "$metal_sources" ] ||
    fail "expected $metal_sources WGSL-to-Metal commands, found $wgsl_count"
metal_count=$(printf '%s\n' "$commands" | grep -Ec "xcrun.*-sdk macosx metal -c.*generated/macos/$configuration/metal/.*\\.metal")
[ "$metal_sources" -gt 0 ] && [ "$metal_count" -eq "$metal_sources" ] ||
    fail "expected $metal_sources Metal-to-AIR commands, one per shader, found $metal_count"
metallib_count=$(printf '%s\n' "$commands" | grep -Ec 'xcrun.*-sdk macosx metallib ')
[ "$metallib_count" -eq 1 ] || fail "expected one AIR-to-metallib command, found $metallib_count"
printf '%s\n' "$commands" |
    grep "generated/macos/$configuration/metal/LoopUI.metallib" >/dev/null ||
    fail "Metal outputs are not isolated under generated/macos/$configuration/metal"
printf '%s\n' "$commands" |
    grep -F -- '-E make_directory' |
    grep -F "tests/controls/$configuration/Controls.app/Contents/Resources" \
        >/dev/null ||
    fail "the app does not create its bundle Resources directory"
printf '%s\n' "$commands" |
    grep -F -- '-E copy_if_different' |
    grep -F "generated/macos/$configuration/metal/LoopUI.metallib" |
    grep -F "$bundle_metallib_rel" >/dev/null ||
    fail "the app does not copy the generated metallib into its bundle"

if printf '%s\n' "$commands" |
    grep -E 'clang-cl|lld-link|llvm-rc|fxc(\.exe)?|/SUBSYSTEM:WINDOWS' >/dev/null; then
    fail "Windows-only tools or options leaked into the macOS graph"
fi

if [ "$configuration" = Release ]; then
    if printf '%s\n' "$compiler_commands" | grep -v -- '-flto=full' >/dev/null; then
        fail "a Release compile command does not enable full LTO"
    fi
    if printf '%s\n' "$compiler_commands" |
        grep -v -E -- '(^|[[:space:]])-g([[:space:]]|$)' >/dev/null; then
        fail "a Release compile command does not retain debug information"
    fi
    printf '%s\n' "$commands" |
        grep 'Controls\.app/Contents/MacOS/Controls' |
        grep -- '-flto=full' >/dev/null ||
        fail "the Release app link command does not enable full LTO"
    printf '%s\n' "$commands" |
        grep 'Controls\.app/Contents/MacOS/Controls' |
        grep -- '-object_path_lto' >/dev/null ||
        fail "the Release app link does not preserve its LTO object for dsymutil"
    if printf '%s\n' "$commands" | grep -- '-flto=thin' >/dev/null; then
        fail "a Release command still enables ThinLTO"
    fi
    if ! grep '^LOOPUI_RELEASE_HARNESS:BOOL=ON$' "$cache" >/dev/null &&
        printf '%s\n' "$commands" |
            grep 'Controls\.app/Contents/MacOS/Controls' |
            grep -E 'LoopUIHarness|LoopUIAutomation' >/dev/null; then
        fail "the Release Controls app links the harness, which Release builds leave out unless LOOPUI_RELEASE_HARNESS is ON"
    fi
else
    if printf '%s\n' "$commands" | grep -- '-flto=' >/dev/null; then
        fail "Debug commands unexpectedly enable LTO"
    fi
fi
printf '%s\n' "$commands" |
    grep 'dsymutil' |
    grep 'Controls\.app\.dSYM' >/dev/null ||
    fail "the app build does not generate Controls.app.dSYM"

echo "verify-build: OK - macOS arm64 $configuration"
