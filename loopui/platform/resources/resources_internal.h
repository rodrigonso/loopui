#pragma once
#include "loopui/platform/resources/resources.h"

namespace Resources::Internal
{
    Error OpenCanonical(const SChar* relativePath, View* outResource);
    void CloseBackend(View* resource);
}
