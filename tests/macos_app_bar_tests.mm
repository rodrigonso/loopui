#include "tests/test_common.h"
#include "loopui/host/host_internal.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/ui/components/controls/app_bar.h"
#include <array>
#include <cmath>
#include <initializer_list>
#import <AppKit/AppKit.h>

namespace
{
    enum class Action { Check, Resize, ResetOneButton, ToggleFullScreen };
    struct Step
    {
        u16 Height;
        Action Run = Action::Check;
        i32 Inset = -1; // Negative uses the default inset.
    };

    constexpr Step c_steps[] = {
        { 0 }, { 46, Action::Resize }, { 38 }, { 46, Action::Resize, 24 }, { 38, Action::Check, 0 }, { 64, Action::ResetOneButton }, { 46 },
        { 64, Action::Resize }, { 38, Action::ToggleFullScreen }, { 46, Action::ToggleFullScreen }, { 0 }, { 64 }, { 0 },
    };
    constexpr NSWindowButton c_buttons[] = { NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton };
    using ButtonFrames = std::array<NSRect, LoopUI::ArrayCount(c_buttons)>;
    u32 g_step = 0;

    void Build()
    {
        const u16 height = c_steps[g_step].Height;
        if (!height) return;
        UI::AppBar::Options options = UI::AppBar::Options{}.Height(UI::SizePixels(height));
        if (c_steps[g_step].Inset >= 0) options.ControlInset((u16)c_steps[g_step].Inset);
        UI::AppBar::Begin(S("bar"), options);
        UI::AppBar::PlatformControls();
        UI::AppBar::End();
    }

    ButtonFrames ReadFrames(NSWindow* window)
    {
        ButtonFrames frames;
        for (size_t i = 0; i < frames.size(); ++i) frames[i] = [window standardWindowButton:c_buttons[i]].frame;
        return frames;
    }

    void CheckButtons(NSWindow* window, u16 height, const ButtonFrames& native)
    {
        NSView* content = window.contentView;
        NSView* frame = content.superview;
        NSView* titleBar = [window standardWindowButton:NSWindowCloseButton].superview;
        while (titleBar && titleBar.superview != frame) titleBar = titleBar.superview;
        if (!LoopTest::Expect(titleBar && titleBar != content, "separate native title bar")) return;
        const NSRect bar = [content convertRect:titleBar.bounds fromView:titleBar];
        const CGFloat top = content.isFlipped ? NSMinY(bar) : NSHeight(content.bounds) - NSMaxY(bar);
        static const CGFloat originalHeight = NSHeight(bar);
        const auto metrics = Windowing::GetFrameMetrics().AppBar;
        static const auto originalMetrics = metrics;
        LoopTest::Expect(top == 0 && NSHeight(bar) == originalHeight,
            "title bar decoration stays at its native position and height");
        LoopTest::Expect(metrics.MinimumHeight == originalMetrics.MinimumHeight
            && (height || metrics.LeadingControlInset == originalMetrics.LeadingControlInset),
            "button alignment preserves native app bar metrics");
        NSButton* zoomButton = [window standardWindowButton:NSWindowZoomButton];
        const NSRect zoom = [content convertRect:zoomButton.bounds fromView:zoomButton];
        if (height) LoopTest::Expect(metrics.LeadingControlInset == (u16)ceil(NSMaxX(zoom) + 8.0), "leading inset follows buttons");
        const CGFloat firstDx = [window standardWindowButton:c_buttons[0]].frame.origin.x - native[0].origin.x;

        for (size_t i = 0; i < LoopUI::ArrayCount(c_buttons); ++i)
        {
            NSButton* button = [window standardWindowButton:c_buttons[i]];
            if (!LoopTest::Expect(button && !button.hidden, "native button visible")) continue;
            const NSRect original = native[i];
            const CGFloat dx = button.frame.origin.x - original.origin.x;
            LoopTest::Expect(std::abs(dx - firstDx) < 0.01 && NSEqualSizes(button.frame.size, original.size),
                "native button size and horizontal spacing preserved");
            const NSRect rect = [content convertRect:button.bounds fromView:button];
            if (i == 0 && height)
            {
                const i32 override = c_steps[g_step].Inset;
                const CGFloat expected = override >= 0 ? override : (height - NSHeight(rect)) * 0.5;
                LoopTest::Expect(std::abs(NSMinX(rect) - expected) <= 0.5, override >= 0 ? "left inset uses override" : "left inset equals top inset");
            }
            const CGFloat y = content.isFlipped ? NSMidY(rect) : NSHeight(content.bounds) - NSMidY(rect);
            if (height) LoopTest::Expect(std::abs(y - height * 0.5) <= 0.5, "native button centered");
            else LoopTest::Expect(NSEqualRects(button.frame, original), "native button frame restored");

            for (CGFloat dy : { -4.0, 0.0, 4.0 })
            {
                const NSPoint point = NSMakePoint(NSMidX(rect), NSMidY(rect) + dy);
                NSView* hit = [frame hitTest:[content convertPoint:point toView:frame.superview]];
                LoopTest::Expect(hit == button || [hit isDescendantOf:button], "native button receives hits across its face");
            }
        }
    }

    void RunStep(NSWindow* window, Step step, dispatch_block_t advance)
    {
        static const ButtonFrames native = ReadFrames(window);
        static ButtonFrames fullScreenFrames;
        const bool wasFullScreen = (window.styleMask & NSWindowStyleMaskFullScreen) != 0;
        if (!wasFullScreen) CheckButtons(window, step.Height, native);
        else
        {
            const auto current = ReadFrames(window);
            for (size_t i = 0; i < current.size(); ++i)
                LoopTest::Expect(NSEqualRects(current[i], fullScreenFrames[i]), "changing bar height leaves fullscreen buttons alone");
        }
        if (step.Run == Action::Resize)
        {
            for (NSSize size : { NSMakeSize(800, 520), NSMakeSize(960, 620), NSMakeSize(780, 560) })
            {
                [window setContentSize:size];
                CheckButtons(window, step.Height, native);
            }
        }
        // Model an AppKit relayout that resets one control before the next height change.
        if (step.Run == Action::ResetOneButton) [[window standardWindowButton:c_buttons[1]] setFrameOrigin:native[1].origin];
        if (step.Run != Action::ToggleFullScreen) return advance();

        NSNotificationName name = wasFullScreen ? NSWindowDidExitFullScreenNotification : NSWindowDidEnterFullScreenNotification;
        __block __weak id observer;
        observer = [NSNotificationCenter.defaultCenter addObserverForName:name object:window queue:nil usingBlock:^(NSNotification*) {
            [NSNotificationCenter.defaultCenter removeObserver:observer];
            // Let the window delegate finish before checking the new layout.
            dispatch_async(dispatch_get_main_queue(), ^{
                if (wasFullScreen) CheckButtons(window, step.Height, native);
                else fullScreenFrames = ReadFrames(window);
                advance();
            });
        }];
        [window toggleFullScreen:nil];
    }

    void Between(void*)
    {
        static u32 next = 0;
        if (next != g_step) return;
        const Step step = c_steps[next++];
        auto* queue = EventQueue::Current();
        NSWindow* window = (__bridge NSWindow*)Host::GetNativeWindowHandle();
        // Run after the host's queued window updates, without blocking the render thread during resize.
        dispatch_async(dispatch_get_main_queue(), ^{
            RunStep(window, step, ^{
                EventQueue::Call(queue, [](void*) {
                    if (++g_step == LoopUI::ArrayCount(c_steps)) Host::RequestShutdown();
                }, nullptr);
            });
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
    LoopTest::Expect(g_step == LoopUI::ArrayCount(c_steps), "all app bar layouts checked");
    return LoopTest::g_failures ? 1 : result;
}
