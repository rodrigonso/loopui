#include "loopui/pch.h"
#include "harness/cli/cli.h"
#include "harness/cli/gallery/state.h"

namespace Harness::Cli
{
    int Gallery(const Platform::Arguments& arguments)
    {
        Reset();
        if (!Parse(arguments, Bit(OForeground), 0, 0)) return Usage();
        if (!Has(OForeground)) return RelaunchDetached(arguments, false);
        return Host::RunWindow(GalleryApp::CreateConfig());
    }
}
