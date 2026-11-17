#pragma once

// Precompiled header for portable code — the platform subset plus the UI layer on top.
// Backends use loopui/pch_platform.h instead; see the comment there for why.
//
// Portable: no windows.h, no backend system headers. Each backend includes its own
// (win32.h, renderer/d3d11/d3d11_renderer.h, image/wic/, ...).

#include "loopui/pch_platform.h"

#include "loopui/ui/theme.h"
#include "loopui/ui/ui.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/settings.h"
#include "loopui/runtime/runtime.h"
