#include "tests/test_common.h"
#include "loopui/host/host_internal.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/ui/components/controls/app_bar.h"
#include <cmath>
#include <iterator>
#import <AppKit/AppKit.h>

namespace
{
    constexpr u16 c_heights[] = { 0, 46, 46, 38, 0 };
    u32 g_step = 0;

    void Build()
    {
        const u16 height = c_heights[g_step];
        if (!height) return;
        UI::AppBar::Begin(S("bar"), UI::AppBar::Options{}.Height(UI::SizePixels(height)));
        UI::AppBar::PlatformControls();
        UI::AppBar::End();
    }

    void CheckButtons(NSWindow* window, u32 step)
    {
        static NSPoint original[3] = {};
        constexpr NSWindowButton kinds[] = { NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton };
        NSView* content = window.contentView;
        NSView* frame = content.superview;
        for (u32 i = 0; i < std::size(kinds); ++i)
        {
            NSButton* button = [window standardWindowButton:kinds[i]];
            if (!LoopTest::Expect(button && !button.hidden, "native button visible")) continue;
            NSPoint center = [button convertPoint:NSMakePoint(NSMidX(button.bounds), NSMidY(button.bounds)) toView:nil];
            const NSPoint point = frame.superview ? [frame.superview convertPoint:center fromView:nil] : center;
            NSView* hit = [frame hitTest:point];
            LoopTest::Expect(hit == button || [hit isDescendantOf:button], "native button receives hits at its center");
            center = [content convertPoint:center fromView:nil];
            if (!content.isFlipped) center.y = NSHeight(content.bounds) - center.y;
            if (!step) original[i] = center;
            const CGFloat expected = c_heights[step] ? c_heights[step] * 0.5 : original[i].y;
            LoopTest::Expect(center.x == original[i].x, "native horizontal spacing preserved");
            LoopTest::Expect(std::abs(center.y - expected) <= 0.5, "native button centered or restored");
        }
    }

    void Between(void*)
    {
        static u32 next = 0;
        if (next != g_step) return;
        const u32 step = next++;
        auto* queue = EventQueue::Current();
        NSWindow* window = (__bridge NSWindow*)Host::GetNativeWindowHandle();
        // Run after the host's queued window updates, without blocking the render thread during resize.
        dispatch_async(dispatch_get_main_queue(), ^{
            if (step == 2) [window setContentSize:NSMakeSize(800, 520)];
            CheckButtons(window, step);
            EventQueue::Call(queue, [](void*) {
                if (++g_step == std::size(c_heights)) Host::RequestShutdown();
            }, nullptr);
        });
    }
}

int main()
{
    LoopTest::TempDir directory(S("app-bar"));
    if (!LoopTest::Expect(directory.Ready, "app bar test directory")) return 1;
    Host::Config config = {};
    config.AppName = S("LoopUIAppBarTests");
    config.AppDataDirectory = directory.Path;
    config.Build = Build;
    const int result = Host::RunWindow(config, { .Between = Between });
    LoopTest::Expect(g_step == std::size(c_heights), "all app bar layouts checked");
    return LoopTest::g_failures ? 1 : result;
}
