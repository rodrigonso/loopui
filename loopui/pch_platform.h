#pragma once

// Precompiled header for the platform backends — everything loopui/pch.h has except the UI
// layer. Backends implement portable contracts and are called by portable code; they have no
// business reading UI state, so the UI headers are simply not put within reach. Paired with
// tools/check_layering.ps1, which rejects an explicit loopui/ui/ include under platform/.
//
// Portable: no windows.h, no backend system headers. Each backend includes its own
// (win32.h, renderer/d3d11/d3d11_renderer.h, image/wic/, ...).

#include <cstdint>
#include <algorithm>
#include <new>
#include <type_traits>
#include <limits>
#include <cassert>
#include <cmath>
#include <utility>

#include "loopui/core/compiler.h"
#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/schar.h"
#include "loopui/core/types/synchronization.h"

// project foundation
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sstring.h"
#include "loopui/core/types/sarray.h"

// project core infrastructure
#include "loopui/runtime/settings.h"
#include "loopui/core/json.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/core/utils.h"
#include "loopui/platform/logging/logger.h"
#include "loopui/core/types/ssparseset.h"
