// Aggregate layering guard, compiled into LoopUI.lib.
//
// Includes the whole portable surface at once, then fails if any of it dragged in a
// platform header — directly or transitively. Paired with tools/check_layering.ps1, which
// catches direct includes earlier and with a better diagnostic.
//
// Compiled without the shared PCH: a PCH would inject its own includes and mask exactly
// what is being tested.
//
// This file answers "did anything leak?" for the surface as a whole. It deliberately cannot
// answer "is each header self-contained?" — after the first include, every later header sees
// whatever the earlier ones defined, so a header using SChar without including schar.h still
// compiles here. That question is answered one header at a time by the generated translation
// units in CMakeLists.txt (see LOOPUI_PORTABLE_HEADERS).
//
// If the build failed here, move the offending code into its subsystem backend.

// ── The portable surface ─────────────────────────────────────────────────
#include "loopui/core/compiler.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/core/types/sstring.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sarray.h"
#include "loopui/core/types/ssparseset.h"
#include "loopui/core/emoji.h"
#include "loopui/core/utils.h"
#include "loopui/platform/app_resources/app_resources.h"
#include "loopui/platform/crash/crash.h"
#include "loopui/platform/crash/crash_internal.h"
#include "loopui/platform/logging/logger.h"
#include "loopui/core/json.h"
#include "loopui/runtime/settings.h"
#include "loopui/ui/theme.h"
#include "loopui/ui/settings.h"
#include "loopui/platform/memory/memory.h"
#include "loopui/core/time.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/text/text.h"
#include "loopui/platform/icons/icons.h"
#include "loopui/platform/input/input.h"

// Subsystem interfaces — each must stay backend-agnostic
#include "loopui/platform/windowing/windowing.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/platform/tasks/tasks.h"
#include "loopui/platform/renderer/types.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/renderer/glyph_atlas.h"
#include "loopui/platform/renderer/draw_list.h"
#include "loopui/platform/renderer/image_cache.h"
#include "loopui/platform/renderer/material.h"
#include "loopui/platform/renderer/text_policy.h"
#include "loopui/platform/renderer/shader_abi.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/http/http.h"

// UI layer
#include "loopui/ui/ui.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/animations.h"

// App-facing contract
#include "loopui/runtime/runtime.h"
#include "loopui/runtime/app.h"
#include "loopui/pch.h"

// ── The assertions ───────────────────────────────────────────────────────
#include "loopui/layering_assertions.h"

// Keeps the translation unit non-empty.
namespace LoopUILayering
{
    inline constexpr int Verified = 1;
}
