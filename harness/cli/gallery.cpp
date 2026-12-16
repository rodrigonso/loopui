#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "harness/cli/gallery/state.h"
#include "loopui/entry_internal.h"

namespace Harness::Cli
{
    int Gallery(const Platform::Arguments& arguments)
    {
        Reset();
        if (!Parse(arguments, Bit(OForeground), 0, 0)) return Usage();
        if (!Has(OForeground)) return RelaunchDetached(arguments, false);
        return Entry::RunInWindow(GalleryApp::CreateConfig());
    }
}
