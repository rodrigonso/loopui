#pragma once
#include "loopui/platform/app_resources/app_resources.h"

namespace AppResources::Internal
{
    Error OpenCanonical(const SChar* relativePath, View* outResource);
    void CloseBackend(View* resource);
}
