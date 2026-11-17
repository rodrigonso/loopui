#pragma once
#include "loopui/core/types/schar.h"

// The Windows half of app resources, which is a lookup no other platform has.
//
// PE resources are addressed by numeric id, so the canonical path an app asks for has to be
// mapped to one. loopui_add_app generates that mapping into each application target alongside
// the .rc that assigns the ids, which is why this is a declaration with no definition here.
//
// macOS has no counterpart: CFBundle resolves bundle-relative paths directly, so its backend
// implements AppResources::Internal::OpenCanonical and needs no generated code at all. That
// asymmetry is why this lives beside the Windows backend rather than in the portable seam.

namespace AppResources::Internal
{
    // Returns 0 when the path names no packaged resource.
    u16 ResolveWindowsResourceId(const SChar* relativePath);
}
