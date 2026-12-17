#include "loopui/pch_platform.h"
#include "loopui/macos.h"

#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>
#import <QuartzCore/QuartzCore.h>

#include <pthread.h>

#include "loopui/platform/input/drop_internal.h"
#include "loopui/platform/input/input.h"
#include "loopui/platform/input/macos/macos_input_internal.h"
#include "loopui/platform/event_queue/event_queue_internal.h"
#include "loopui/platform/windowing/windowing_internal.h"
#include "loopui/platform/windowing/macos/macos_windowing_internal.h"

@class LoopUIContentView;

bool Windowing::Internal::BackdropsAllowed()
{
    NSWorkspace* workspace = NSWorkspace.sharedWorkspace;
    return !workspace.accessibilityDisplayShouldReduceTransparency && !workspace.accessibilityDisplayShouldIncreaseContrast;
}

namespace
{
    constexpr u32 c_maxAppBarDragAreas = 16;

    struct RegionRegistry
    {
        Rect32 Regions[c_maxAppBarDragAreas] = {};
        u32 Count = 0;
        SLock Lock = {};
    };

    struct State : Windowing::Internal::WindowState
    {
        void (*RenderThreadMain)(void* user) = nullptr;
        void* RenderThreadUser = nullptr;
        void* MainWindow = nullptr;
        void* ContentView = nullptr;
        void* ContentLayer = nullptr;
        void* BackdropView = nullptr; // Owned by the content view's superview, main thread only.
        bool InLiveResize = false;
        Windowing::Internal::SurfaceFrame PendingResize = {};
        void* ResizeReadySemaphore = nullptr;
        Opt<Color> LayerBackground = {}; // Main thread only.
        RegionRegistry DragAreas = {};
        u32 CurrentCursor = (u32)Windowing::Cursor::Arrow;
        u32 SystemDark = 1;
        u32 ReducedMotion = 0;
        u32 Maximized = 0;
        u32 DestroyScheduled = 0;
        u32 WindowVisible = 1;
        u32 ResizeBypass = 0;
        u32 DisplayLinkStop = 0;
        Point32 LastPointerPosition = {};
        bool HasLastPointerPosition = false;
        Input::Internal::Drop::Feedback DropFeedback = {};
    };

    struct PacingState
    {
        pthread_mutex_t Mutex = PTHREAD_MUTEX_INITIALIZER;
        pthread_cond_t Cond = PTHREAD_COND_INITIALIZER;
        CFRunLoopRef RunLoop = nullptr;
        bool Active = false;
        u64 TickSeq = 0;
        u64 LastPacedTickSeq = 0;
        u64 TargetTickSeq = 0;
        f64 TargetTimestamp = 0.0;
        f64 Duration = 1.0 / 60.0;
    };

    PacingState g_pacing = {};

    struct PacingLock
    {
        PacingLock() { pthread_mutex_lock(&g_pacing.Mutex); }
        ~PacingLock() { pthread_mutex_unlock(&g_pacing.Mutex); }
    };

    struct DisplayLinkLaunch
    {
        void* LinkHandle = nullptr;
        void* ReadySemaphore = nullptr;
    };

    constexpr u32 c_resizeSyncTimeoutMs = 50;

    State* g_state = nullptr;
    dispatch_group_t g_sheets = nullptr; // Main thread only.

    void OnDisplayLinkTick(f64 targetTimestamp, f64 duration);
    void WakeDisplayPacing();
    void SetWindowVisible(bool visible);
    void SyncResizeBypassLocked();

    void RequestFrame();
    void RequestShutdownInFrame(void*);
    EventQueue::Queue* Events();
    void UpdateWindowMetrics(NSWindow* window, bool syncPresentation = false);
    void UpdateMaximizedState(NSWindow* window);
    void SetRenderThreadActive(bool active);
    void WaitForResizeFrame(u32 targetGeneration);
    void AppearanceChanged();
    void ReducedMotionChanged();
    bool SetSystemBackdrop(Windowing::Backdrop backdrop);
    void DestroyWindowOnMain();
    NSWindow* MainWindow();
    LoopUIContentView* ContentView();
    NSCursor* CursorForKind(Windowing::Cursor cursor);
    f32 BackingScaleForView(NSView* view);
    Point32 BackingPointForEvent(NSView* view, NSEvent* event);
    bool PushText(NSString* text);
    void InvalidateLastPointerPosition();
    void PushMouseMove(NSView* view, NSEvent* event, bool wake = true);
    void PushMouseButton(Input::PointerButton button, bool down, NSEvent* event);
    Input::PointerButton PointerButtonFromOtherButtonNumber(NSInteger buttonNumber);
    bool IsRegisteredDragPoint(Point32 point);
    Point32 BackingPointForDrag(NSView* view, id<NSDraggingInfo> info);
    NSDragOperation DropOperation(id<NSDraggingInfo> info, u32* outKinds);
    Input::DropSummary SummarizePasteboard(NSPasteboard* pasteboard);
    Input::DropPayload* ReadPasteboard(NSPasteboard* pasteboard, u32 wantedKinds);

    void OnMainThreadAsync(dispatch_block_t block)
    {
        if ([NSThread isMainThread])
        {
            block();
            return;
        }

        dispatch_async(dispatch_get_main_queue(), block);
    }
}

@interface LoopUIContentView : NSView <NSTextInputClient>
- (void)resetInputState;
@end

@interface LoopUIApplicationDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@end

@interface LoopUIDisplayLinkTarget : NSObject
- (void)onDisplayLink:(CADisplayLink*)link;
@end

@implementation LoopUIDisplayLinkTarget
- (void)onDisplayLink:(CADisplayLink*)link
{
    OnDisplayLinkTick(link.targetTimestamp, link.duration);
}
@end

@implementation LoopUIContentView
{
    NSTrackingArea* _trackingArea;
    BOOL _dragInside;
    Point32 _lastDragPoint;
    u32 _dropKinds;
    Input::Key _pressedKeys[128];
}

- (instancetype)initWithFrame:(NSRect)frame
{
    self = [super initWithFrame:frame];
    if (self)
    {
        self.wantsLayer = YES;
        self.layerContentsRedrawPolicy = NSViewLayerContentsRedrawNever;
        self.layerContentsPlacement = NSViewLayerContentsPlacementTopLeft;
    }
    return self;
}

- (CALayer*)makeBackingLayer
{
    CALayer* layer = [CALayer layer];
    layer.opaque = self.isOpaque;
    layer.contentsGravity = kCAGravityTopLeft;
    layer.actions = @{
        @"bounds": [NSNull null],
        @"position": [NSNull null],
        @"contentsScale": [NSNull null],
        @"contents": [NSNull null],
        @"backgroundColor": [NSNull null],
    };
    return layer;
}

- (BOOL)isFlipped
{
    return YES;
}

- (BOOL)isOpaque
{
    return !self.window || self.window.opaque;
}

- (BOOL)acceptsFirstResponder
{
    return YES;
}

- (BOOL)acceptsFirstMouse:(NSEvent*)event
{
    (void)event;
    return YES;
}

- (void)viewDidMoveToWindow
{
    [super viewDidMoveToWindow];
    if (self.window)
    {
        UpdateWindowMetrics(self.window);
    }
}

- (void)viewDidChangeBackingProperties
{
    [super viewDidChangeBackingProperties];
    if (self.window)
    {
        UpdateWindowMetrics(self.window);
    }
}

- (void)viewDidChangeEffectiveAppearance
{
    [super viewDidChangeEffectiveAppearance];
    AppearanceChanged();
}

- (void)updateTrackingAreas
{
    if (_trackingArea)
    {
        [self removeTrackingArea:_trackingArea];
    }

    NSTrackingAreaOptions options =
        NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingCursorUpdate | NSTrackingActiveAlways | NSTrackingInVisibleRect;
    _trackingArea = [[NSTrackingArea alloc] initWithRect:NSZeroRect options:options owner:self userInfo:nil];
    [self addTrackingArea:_trackingArea];
    [super updateTrackingAreas];
}

- (void)cursorUpdate:(NSEvent*)event
{
    (void)event;
    [CursorForKind(Windowing::GetCursor()) set];
}

- (void)mouseEntered:(NSEvent*)event
{
    PushMouseMove(self, event);
    [CursorForKind(Windowing::GetCursor()) set];
}

- (void)mouseExited:(NSEvent*)event
{
    (void)event;
    if (([NSEvent pressedMouseButtons] & 7u) == 0)
    {
        InvalidateLastPointerPosition();
        EventQueue::PostPointerMove(Events(), -32768, -32768);
    }
}

- (void)mouseMoved:(NSEvent*)event
{
    PushMouseMove(self, event);
}

- (void)mouseDragged:(NSEvent*)event
{
    PushMouseMove(self, event);
}

- (void)rightMouseDragged:(NSEvent*)event
{
    PushMouseMove(self, event);
}

- (void)otherMouseDragged:(NSEvent*)event
{
    PushMouseMove(self, event);
}

- (void)mouseDown:(NSEvent*)event
{
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    if (IsRegisteredDragPoint({ (i32)point.x, (i32)point.y }))
    {
        [self.window performWindowDragWithEvent:event];
        return;
    }

    [self.window makeFirstResponder:self];
    PushMouseMove(self, event, false);
    PushMouseButton(Input::PointerButton::Left, true, event);
}

- (void)mouseUp:(NSEvent*)event
{
    PushMouseMove(self, event, false);
    PushMouseButton(Input::PointerButton::Left, false, event);
}

- (void)rightMouseDown:(NSEvent*)event
{
    [self.window makeFirstResponder:self];
    PushMouseMove(self, event, false);
    PushMouseButton(Input::PointerButton::Right, true, event);
}

- (void)rightMouseUp:(NSEvent*)event
{
    PushMouseMove(self, event, false);
    PushMouseButton(Input::PointerButton::Right, false, event);
}

- (void)otherMouseDown:(NSEvent*)event
{
    Input::PointerButton button = PointerButtonFromOtherButtonNumber(event.buttonNumber);
    if (button == Input::PointerButton::None) return;

    [self.window makeFirstResponder:self];
    PushMouseMove(self, event, false);
    PushMouseButton(button, true, event);
}

- (void)otherMouseUp:(NSEvent*)event
{
    Input::PointerButton button = PointerButtonFromOtherButtonNumber(event.buttonNumber);
    if (button == Input::PointerButton::None) return;

    PushMouseMove(self, event, false);
    PushMouseButton(button, false, event);
}

- (void)scrollWheel:(NSEvent*)event
{
    PushMouseMove(self, event, false);
    bool precise = event.hasPreciseScrollingDeltas;
    f64 deltaX = precise ? event.scrollingDeltaX : event.deltaX;
    f64 deltaY = precise ? event.scrollingDeltaY : event.deltaY;
    Input::GesturePhase phase = Input::Internal::TranslateEventPhase((u64)event.phase, (u64)event.momentumPhase);
    Input::ScrollDelta delta = Input::Internal::TranslateScrollDelta(deltaX, deltaY, precise, phase);
    u16 modifiers = Input::Internal::TranslateModifierFlags((u64)(event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask));
    EventQueue::PostScroll(Events(), delta, modifiers);
}

- (void)magnifyWithEvent:(NSEvent*)event
{
    PushMouseMove(self, event, false);
    Input::GesturePhase phase = Input::Internal::TranslateEventPhase((u64)event.phase);
    Input::MagnifyDelta delta = { (f32)event.magnification, phase };
    u16 modifiers = Input::Internal::TranslateModifierFlags((u64)(event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask));
    EventQueue::PostMagnify(Events(), delta, modifiers);
}

- (void)keyDown:(NSEvent*)event
{
    Input::Key key = {};
    if (event.isARepeat && event.keyCode < 128) key = _pressedKeys[event.keyCode];
    if (!Input::IsValidKey(key)) key = Input::Internal::TranslateEventKey(event);
    const u16 modifiers =
        Input::Internal::TranslateModifierFlags((u64)(event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask));

    if (event.keyCode < 128 && !event.isARepeat) _pressedKeys[event.keyCode] = key;

    if (Input::IsValidKey(key))
    {
        const Input::KeyPhase phase = event.isARepeat ? Input::KeyPhase::Repeat : Input::KeyPhase::Press;
        EventQueue::PostKey(Events(), key, phase, modifiers);
    }

    [self interpretKeyEvents:@[ event ]];
}

- (void)keyUp:(NSEvent*)event
{
    Input::Key key = {};
    if (event.keyCode < 128)
    {
        key = _pressedKeys[event.keyCode];
        _pressedKeys[event.keyCode] = {};
    }

    if (!Input::IsValidKey(key)) key = Input::Internal::TranslateKeyCode((u16)event.keyCode);
    if (!Input::IsValidKey(key)) return;

    const u16 modifiers =
        Input::Internal::TranslateModifierFlags((u64)(event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask));
    EventQueue::PostKey(Events(), key, Input::KeyPhase::Release, modifiers);
}

- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender
{
    _dragInside = YES;
    _lastDragPoint = BackingPointForDrag(self, sender);
    g_state->DropFeedback.NotePosted(
        EventQueue::PostDropEnter(Events(), _lastDragPoint.X, _lastDragPoint.Y, SummarizePasteboard(sender.draggingPasteboard)));
    return DropOperation(sender, &_dropKinds);
}

- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)sender
{
    const Point32 point = BackingPointForDrag(self, sender);
    if (point.X != _lastDragPoint.X || point.Y != _lastDragPoint.Y)
        g_state->DropFeedback.NotePosted(EventQueue::PostDropMove(Events(), point.X, point.Y));
    _lastDragPoint = point;
    return DropOperation(sender, &_dropKinds);
}

- (void)draggingExited:(id<NSDraggingInfo>)sender
{
    (void)sender;
    if (!_dragInside) return;
    _dragInside = NO;
    _dropKinds = 0;
    g_state->DropFeedback.NoteLeft(EventQueue::PostDropLeave(Events()));
}

- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender
{
    _dragInside = NO;
    const u32 wantedKinds = _dropKinds ? _dropKinds : g_state->DropFeedback.Kinds();
    _dropKinds = 0;
    const Point32 point = BackingPointForDrag(self, sender);
    g_state->DropFeedback.NotePosted(
        EventQueue::PostDrop(Events(), point.X, point.Y, ReadPasteboard(sender.draggingPasteboard, wantedKinds)));
    return YES;
}

- (void)draggingEnded:(id<NSDraggingInfo>)sender
{
    [self draggingExited:sender];
}

- (void)resetInputState
{
    for (Input::Key& key : _pressedKeys) key = {};
    InvalidateLastPointerPosition();
}

- (void)flagsChanged:(NSEvent*)event
{
    Input::Key key = Input::Internal::TranslateKeyCode((u16)event.keyCode);
    if (!Input::IsValidKey(key)) return;

    const u16 modifiers =
        Input::Internal::TranslateModifierFlags((u64)(event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask));
    bool isDown = true;
    if (event.keyCode < 128)
    {
        isDown = _pressedKeys[event.keyCode] != key;
        _pressedKeys[event.keyCode] = isDown ? key : Input::Key{};
    }

    EventQueue::PostKey(Events(), key, isDown ? Input::KeyPhase::Press : Input::KeyPhase::Release, modifiers);
}

- (BOOL)hasMarkedText
{
    return NO;
}

- (NSRange)markedRange
{
    return NSMakeRange(NSNotFound, 0);
}

- (NSRange)selectedRange
{
    return NSMakeRange(NSNotFound, 0);
}

- (void)setMarkedText:(id)text selectedRange:(NSRange)selectedRange replacementRange:(NSRange)replacementRange
{
    (void)text;
    (void)selectedRange;
    (void)replacementRange;
}

- (void)unmarkText
{
}

- (NSArray<NSAttributedStringKey>*)validAttributesForMarkedText
{
    return @[];
}

- (NSAttributedString*)attributedSubstringForProposedRange:(NSRange)range actualRange:(NSRangePointer)actualRange
{
    (void)range;
    if (actualRange) *actualRange = NSMakeRange(NSNotFound, 0);
    return nil;
}

- (NSUInteger)characterIndexForPoint:(NSPoint)point
{
    (void)point;
    return NSNotFound;
}

- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(NSRangePointer)actualRange
{
    if (actualRange) *actualRange = NSMakeRange(NSNotFound, 0);
    (void)range;
    return NSZeroRect;
}

- (void)insertText:(id)text replacementRange:(NSRange)replacementRange
{
    NSString* string = nil;
    if ([text isKindOfClass:[NSAttributedString class]])
    {
        string = [text string];
    }
    else if ([text isKindOfClass:[NSString class]])
    {
        string = text;
    }

    (void)replacementRange;
    PushText(string ?: @"");
}

- (void)doCommandBySelector:(SEL)selector
{
    (void)selector;
}

@end

@implementation LoopUIApplicationDelegate

- (void)observeValueForKeyPath:(NSString*)keyPath
                      ofObject:(id)object
                        change:(NSDictionary<NSKeyValueChangeKey, id>*)change
                       context:(void*)context
{
    (void)object;
    (void)change;
    (void)context;
    if ([keyPath isEqualToString:@"effectiveAppearance"])
    {
        AppearanceChanged();
        return;
    }
    [super observeValueForKeyPath:keyPath ofObject:object change:change context:context];
}

- (void)accessibilityDisplayOptionsChanged:(NSNotification*)notification
{
    (void)notification;
    ReducedMotionChanged();
    g_state->RequestBackdrop(g_state->Metrics.Backdrop.Requested, SetSystemBackdrop);
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender
{
    (void)sender;
    return NO;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)sender
{
    (void)sender;
    if (SAtomicLoad(&g_state->DestroyScheduled) != 0) return NSTerminateCancel;
    EventQueue::Call(Events(), RequestShutdownInFrame, nullptr);
    return NSTerminateCancel;
}

- (BOOL)windowShouldClose:(NSWindow*)sender
{
    (void)sender;
    EventQueue::Call(Events(), RequestShutdownInFrame, nullptr);
    return NO;
}

- (void)windowWillStartLiveResize:(NSNotification*)notification
{
    (void)notification;
    SLockAcquire(&g_state->MetricsLock);
    g_state->InLiveResize = true;
    SyncResizeBypassLocked();
    SLockRelease(&g_state->MetricsLock);
    WakeDisplayPacing();
}

- (void)windowDidEndLiveResize:(NSNotification*)notification
{
    SLockAcquire(&g_state->MetricsLock);
    g_state->InLiveResize = false;
    SyncResizeBypassLocked();
    SLockRelease(&g_state->MetricsLock);
    UpdateWindowMetrics((NSWindow*)notification.object);
}

- (void)windowDidResize:(NSNotification*)notification
{
    UpdateWindowMetrics((NSWindow*)notification.object, true);
}

- (void)windowDidChangeBackingProperties:(NSNotification*)notification
{
    UpdateWindowMetrics((NSWindow*)notification.object, true);
}

- (void)windowDidChangeScreen:(NSNotification*)notification
{
    UpdateWindowMetrics((NSWindow*)notification.object);
    RequestFrame();
}

- (void)windowDidMove:(NSNotification*)notification
{
    if (!g_state->InLiveResize) UpdateMaximizedState((NSWindow*)notification.object);
}

- (void)windowDidEnterFullScreen:(NSNotification*)notification
{
    UpdateWindowMetrics((NSWindow*)notification.object);
}

- (void)windowDidExitFullScreen:(NSNotification*)notification
{
    UpdateWindowMetrics((NSWindow*)notification.object);
}

- (void)windowDidBecomeKey:(NSNotification*)notification
{
    NSWindow* window = (NSWindow*)notification.object;
    LoopUIContentView* view = ContentView();
    if (window && view)
    {
        [window makeFirstResponder:view];
        UpdateWindowMetrics(window);
    }
}

- (void)windowDidMiniaturize:(NSNotification*)notification
{
    (void)notification;
    SetWindowVisible(false);
    RequestFrame();
}

- (void)windowDidResignKey:(NSNotification*)notification
{
    (void)notification;
    LoopUIContentView* view = ContentView();
    [view resetInputState];
    EventQueue::PostInputReset(Events());
}

- (void)windowDidDeminiaturize:(NSNotification*)notification
{
    SetWindowVisible(true);
    UpdateWindowMetrics((NSWindow*)notification.object);
    RequestFrame();
}

- (void)windowDidChangeOcclusionState:(NSNotification*)notification
{
    NSWindow* window = (NSWindow*)notification.object;
    SetWindowVisible(window && !window.miniaturized && ((window.occlusionState & NSWindowOcclusionStateVisible) != 0));
    RequestFrame();
}

@end

namespace
{
    NSWindow* MainWindow() { return (__bridge NSWindow*)g_state->MainWindow; }

    LoopUIContentView* ContentView() { return (__bridge LoopUIContentView*)g_state->ContentView; }

    void RequestFrame() { EventQueue::Wake(Events()); }

    void RequestShutdownInFrame(void*)
    {
        if (g_state->Launch.OnShutdownRequested) g_state->Launch.OnShutdownRequested(g_state->Launch.User);
    }

    EventQueue::Queue* Events() { return g_state->Launch.Events; }

    bool SystemDarkOnMain()
    {
        NSAppearance* appearance = NSApp.effectiveAppearance;
        NSString* best = [appearance bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]];
        return [best isEqualToString:NSAppearanceNameDarkAqua];
    }

    void AppearanceChanged()
    {
        bool dark = SystemDarkOnMain();
        u32 previous = SAtomicExchange(&g_state->SystemDark, dark ? 1u : 0u);
        if (previous == (dark ? 1u : 0u)) return;

        RequestFrame();
    }

    bool ReducedMotionOnMain() { return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion]; }

    void ReducedMotionChanged()
    {
        bool reduced = ReducedMotionOnMain();
        u32 previous = SAtomicExchange(&g_state->ReducedMotion, reduced ? 1u : 0u);
        if (previous != (reduced ? 1u : 0u)) RequestFrame();
    }

    bool SetSystemBackdrop(Windowing::Backdrop backdrop)
    {
        NSVisualEffectView* effect = (__bridge NSVisualEffectView*)g_state->BackdropView;
        if (backdrop == Windowing::Backdrop::Solid)
        {
            [effect removeFromSuperview];
            g_state->BackdropView = nullptr;
            return true;
        }
        if (!effect)
        {
            LoopUIContentView* content = ContentView();
            effect = [[NSVisualEffectView alloc] initWithFrame:content.frame];
            if (!effect)
            {
                Log::Warn(S("Windowing: could not create the system backdrop; using solid"));
                return false;
            }
            effect.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
            effect.blendingMode = NSVisualEffectBlendingModeBehindWindow;
            effect.state = NSVisualEffectStateFollowsWindowActiveState;
            [content.superview addSubview:effect positioned:NSWindowBelow relativeTo:content];
            g_state->BackdropView = (__bridge void*)effect;
        }
        effect.material = backdrop == Windowing::Backdrop::Frosted ? NSVisualEffectMaterialPopover : NSVisualEffectMaterialWindowBackground;
        return true;
    }

    void StartObserving(NSApplication* application, LoopUIApplicationDelegate* delegate)
    {
        [application addObserver:delegate forKeyPath:@"effectiveAppearance" options:NSKeyValueObservingOptionNew context:nullptr];
        [[[NSWorkspace sharedWorkspace] notificationCenter] addObserver:delegate
                                                               selector:@selector(accessibilityDisplayOptionsChanged:)
                                                                   name:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
                                                                 object:nil];
    }

    void StopObserving(NSApplication* application, LoopUIApplicationDelegate* delegate)
    {
        [application removeObserver:delegate forKeyPath:@"effectiveAppearance"];
        [[[NSWorkspace sharedWorkspace] notificationCenter] removeObserver:delegate];
    }

    Windowing::AppBarMetrics MeasureAppBarMetrics(NSWindow* window, NSView* contentView)
    {
        Windowing::AppBarMetrics result = {};
        result.ControlsAreNative = true;
        [contentView.superview layoutSubtreeIfNeeded];

        NSButton* close = [window standardWindowButton:NSWindowCloseButton];
        NSButton* minimize = [window standardWindowButton:NSWindowMiniaturizeButton];
        NSButton* zoom = [window standardWindowButton:NSWindowZoomButton];
        NSArray<NSButton*>* buttons = @[ close, minimize, zoom ];

        f64 maxX = 0;
        f64 maxY = 0;
        for (NSButton* button in buttons)
        {
            if (!button || !button.superview) continue;
            NSRect rect = [button.superview convertRect:button.frame toView:contentView];
            maxX = std::max(maxX, NSMaxX(rect));
            maxY = std::max(maxY, NSMaxY(rect));
        }

        result.LeadingControlInset = (u16)std::min<f64>(UINT16_MAX, ceil(maxX + 8.0));
        result.MinimumHeight = (u16)std::min<f64>(UINT16_MAX, ceil(std::max(28.0, maxY + 4.0)));
        return result;
    }

    void OnDisplayLinkTick(f64 targetTimestamp, f64 duration)
    {
        PacingLock lock;
        g_pacing.TickSeq++;
        g_pacing.TargetTimestamp = targetTimestamp;
        if (duration > 0.0) g_pacing.Duration = duration;
        pthread_cond_broadcast(&g_pacing.Cond);
    }

    void WakeDisplayPacing()
    {
        PacingLock lock;
        pthread_cond_broadcast(&g_pacing.Cond);
    }

    void SetWindowVisible(bool visible)
    {
        const u32 value = visible ? 1u : 0u;
        if (SAtomicExchange(&g_state->WindowVisible, value) != value) WakeDisplayPacing();
    }

    void SyncResizeBypassLocked() { SAtomicStore(&g_state->ResizeBypass, (g_state->InLiveResize || g_state->WaitingForResize) ? 1u : 0u); }

    void* DisplayLinkThreadMain(void* user)
    {
        pthread_setname_np("LoopUI DisplayLink Thread");
        DisplayLinkLaunch* launch = (DisplayLinkLaunch*)user;
        @autoreleasepool
        {
            CADisplayLink* link = (__bridge_transfer CADisplayLink*)launch->LinkHandle;
            dispatch_semaphore_t ready = (__bridge dispatch_semaphore_t)launch->ReadySemaphore;
            NSRunLoop* runLoop = [NSRunLoop currentRunLoop];
            CFRunLoopRef cfRunLoop = [runLoop getCFRunLoop];
            {
                PacingLock lock;
                g_pacing.RunLoop = cfRunLoop;
                g_pacing.Active = link != nil;
            }
            if (link) [link addToRunLoop:runLoop forMode:NSRunLoopCommonModes];
            dispatch_semaphore_signal(ready);

            while (SAtomicLoad(&g_state->DisplayLinkStop) == 0)
            {
                @autoreleasepool
                {
                    [runLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.25]];
                }
            }

            if (link) [link invalidate];
            {
                PacingLock lock;
                g_pacing.RunLoop = nullptr;
                g_pacing.Active = false;
                pthread_cond_broadcast(&g_pacing.Cond);
            }
        }
        return nullptr;
    }

    void SetRenderThreadActive(bool active)
    {
        dispatch_semaphore_t ready = nullptr;
        SLockAcquire(&g_state->MetricsLock);
        g_state->RenderThreadActive = active;
        if (!active && g_state->WaitingForResize)
        {
            g_state->WaitingForResize = false;
            SyncResizeBypassLocked();
            ready = (__bridge dispatch_semaphore_t)g_state->ResizeReadySemaphore;
        }
        SLockRelease(&g_state->MetricsLock);
        if (!active) WakeDisplayPacing();
        if (ready) dispatch_semaphore_signal(ready);
    }

    void PresentOnMain(CALayer* layer, Windowing::Internal::SurfaceFrame frame)
    {
        const Color background = frame.Background;
        // A queued surface can arrive after a live resize has already presented a newer frame.
        const bool opaque = background.A == 255;
        if (opaque != (g_state->Metrics.Backdrop.ForFrame() == Windowing::Backdrop::Solid)) return;
        if (frame.BackdropToken && !frame.Surface) return g_state->RetryBackdrop(frame.BackdropToken);
        const bool changed = g_state->LayerBackground != background;
        if (!frame.Surface && !changed) return;

        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        if (changed)
        {
            NSWindow* window = MainWindow();
            if (window.opaque != opaque)
            {
                window.opaque = opaque;
                window.backgroundColor = opaque ? NSColor.windowBackgroundColor : NSColor.clearColor;
            }
            layer.opaque = opaque;
            NSColor* fill = [NSColor colorWithSRGBRed:background.R / 255.0
                                               green:background.G / 255.0
                                                blue:background.B / 255.0
                                               alpha:background.A / 255.0];
            layer.backgroundColor = fill.CGColor;
            g_state->LayerBackground = background;
        }
        if (frame.Surface) layer.contents = (__bridge id)frame.Surface;
        if (frame.BackdropToken) g_state->CompleteBackdrop(frame.BackdropToken, SetSystemBackdrop);
        [CATransaction commit];
    }

    void WaitForResizeFrame(u32 targetGeneration)
    {
        dispatch_semaphore_t ready = (__bridge dispatch_semaphore_t)g_state->ResizeReadySemaphore;
        CALayer* layer = (__bridge CALayer*)g_state->ContentLayer;
        if (!ready || !layer) return;

        while (dispatch_semaphore_wait(ready, DISPATCH_TIME_NOW) == 0) {}

        SLockAcquire(&g_state->MetricsLock);
        if (!g_state->RenderThreadActive || (i32)(g_state->PresentedGeneration - targetGeneration) >= 0)
        {
            SLockRelease(&g_state->MetricsLock);
            return;
        }
        g_state->WaitingForResize = true;
        g_state->WaitingGeneration = targetGeneration;
        SyncResizeBypassLocked();
        SLockRelease(&g_state->MetricsLock);
        WakeDisplayPacing();

        const long timedOut = dispatch_semaphore_wait(ready, dispatch_time(DISPATCH_TIME_NOW, (i64)c_resizeSyncTimeoutMs * NSEC_PER_MSEC));

        SLockAcquire(&g_state->MetricsLock);
        const auto frame = g_state->PendingResize;
        g_state->PendingResize = {};
        g_state->WaitingForResize = false;
        SyncResizeBypassLocked();
        SLockRelease(&g_state->MetricsLock);

        if (frame.Surface)
        {
            if (timedOut != 0) dispatch_semaphore_wait(ready, DISPATCH_TIME_FOREVER);
            PresentOnMain(layer, frame);
            CFRelease(frame.Surface);
        }
    }

    void UpdateMaximizedState(NSWindow* window)
    {
        if (!window) return;
        const u32 maximized = window.isZoomed ? 1u : 0u;
        if (SAtomicExchange(&g_state->Maximized, maximized) != maximized) RequestFrame();
    }

    void UpdateWindowMetrics(NSWindow* window, bool syncPresentation)
    {
        if (!window) return;
        LoopUIContentView* view = ContentView();
        if (!view) return;

        NSSize pointSize = view.bounds.size;
        f32 scale = BackingScaleForView(view);
        Size32 size = {
            (u32)std::max(1.0, round(pointSize.width * scale)),
            (u32)std::max(1.0, round(pointSize.height * scale)),
        };

        CALayer* layer = view.layer;
        layer.contentsScale = scale;

        const bool liveResize = g_state->InLiveResize;
        auto& metrics = g_state->Metrics;
        const bool sizeChanged = metrics.ClientSize.Width != size.Width || metrics.ClientSize.Height != size.Height;
        const bool scaleChanged = metrics.Scale != scale;
        const bool updateAppBar = !liveResize || scaleChanged || metrics.AppBar.MinimumHeight == 0;
        const auto appBar = updateAppBar ? MeasureAppBarMetrics(window, view) : metrics.AppBar;

        u32 generation = 0;
        SLockAcquire(&g_state->MetricsLock);
        metrics.ClientSize = size;
        metrics.Scale = scale;
        metrics.AppBar = appBar;
        if (sizeChanged || scaleChanged) generation = ++metrics.Token.Resize;
        SLockRelease(&g_state->MetricsLock);

        if (!liveResize) UpdateMaximizedState(window);
        if (sizeChanged || scaleChanged)
        {
            RequestFrame();
            if (syncPresentation) WaitForResizeFrame(generation);
        }
    }

    NSCursor* CursorForKind(Windowing::Cursor cursor)
    {
        switch (cursor)
        {
        case Windowing::Cursor::Arrow:
            return NSCursor.arrowCursor;
        case Windowing::Cursor::IBeam:
            return NSCursor.IBeamCursor;
        case Windowing::Cursor::Hand:
            return NSCursor.pointingHandCursor;
        case Windowing::Cursor::SizeNS:
            return NSCursor.resizeUpDownCursor;
        case Windowing::Cursor::SizeWE:
            return NSCursor.resizeLeftRightCursor;
        case Windowing::Cursor::SizeNWSE:
            return NSCursor.resizeLeftRightCursor;
        case Windowing::Cursor::SizeNESW:
            return NSCursor.resizeUpDownCursor;
        case Windowing::Cursor::SizeAll:
            return NSCursor.openHandCursor;
        case Windowing::Cursor::Wait:
            return NSCursor.arrowCursor;
        case Windowing::Cursor::NotAllowed:
            return NSCursor.operationNotAllowedCursor;
        case Windowing::Cursor::Count:
            break;
        }
        return NSCursor.arrowCursor;
    }

    f32 BackingScaleForView(NSView* view)
    {
        NSWindow* window = view.window;
        return window ? (f32)std::max<CGFloat>(1.0, window.backingScaleFactor) : 1.0f;
    }

    Point32 BackingPointForEvent(NSView* view, NSEvent* event)
    {
        NSPoint point = [view convertPoint:event.locationInWindow fromView:nil];
        f32 scale = BackingScaleForView(view);
        return {
            (i32)std::lround(point.x * scale),
            (i32)std::lround(point.y * scale),
        };
    }

    void InvalidateLastPointerPosition() { g_state->HasLastPointerPosition = false; }

    void PushMouseMove(NSView* view, NSEvent* event, bool wake)
    {
        const Point32 point = BackingPointForEvent(view, event);
        if (g_state->HasLastPointerPosition && g_state->LastPointerPosition.X == point.X && g_state->LastPointerPosition.Y == point.Y)
            return;
        g_state->LastPointerPosition = point;
        g_state->HasLastPointerPosition = true;
        EventQueue::PostPointerMove(Events(), point.X, point.Y, wake);
    }

    void PushMouseButton(Input::PointerButton button, bool down, NSEvent* event)
    {
        const u16 modifiers =
            Input::Internal::TranslateModifierFlags((u64)(event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask));
        EventQueue::PostPointerButton(Events(), button, down, modifiers);
    }

    Input::PointerButton PointerButtonFromOtherButtonNumber(NSInteger buttonNumber)
    {
        switch (buttonNumber)
        {
        case 2:
            return Input::PointerButton::Middle;
        case 3:
            return Input::PointerButton::Back;
        case 4:
            return Input::PointerButton::Forward;
        default:
            return Input::PointerButton::None;
        }
    }

    bool PushText(NSString* text)
    {
        if (!text || text.length == 0) return false;

        bool pushed = false;
        for (NSUInteger i = 0; i < text.length;)
        {
            const SChar unit = (SChar)[text characterAtIndex:i];
            u32 codePoint = unit;
            NSUInteger consumedUnits = 1;

            if (SChar_IsHighSurrogate(unit))
            {
                if (i + 1 < text.length)
                {
                    const SChar low = (SChar)[text characterAtIndex:i + 1];
                    if (SChar_IsLowSurrogate(low))
                    {
                        codePoint = SChar_DecodeSurrogatePair(unit, low);
                        consumedUnits = 2;
                    }
                    else
                    {
                        codePoint = 0xFFFD;
                    }
                }
                else
                {
                    codePoint = 0xFFFD;
                }
            }
            else if (SChar_IsLowSurrogate(unit))
            {
                codePoint = 0xFFFD;
            }

            EventQueue::PostText(Events(), codePoint);
            pushed = true;
            i += consumedUnits;
        }
        return pushed;
    }

    Point32 BackingPointForDrag(NSView* view, id<NSDraggingInfo> info)
    {
        NSPoint point = [view convertPoint:info.draggingLocation fromView:nil];
        f32 scale = BackingScaleForView(view);
        return {
            (i32)std::lround(point.x * scale),
            (i32)std::lround(point.y * scale),
        };
    }

    NSDragOperation DropOperation(id<NSDraggingInfo> info, u32* outKinds)
    {
        const u32 kinds = g_state->DropFeedback.AwaitKinds();
        *outKinds = kinds;
        if (!kinds) return NSDragOperationNone;
        const NSDragOperation allowed = info.draggingSourceOperationMask;
        if (allowed & NSDragOperationCopy) return NSDragOperationCopy;
        if (allowed & NSDragOperationLink) return NSDragOperationLink;
        if (allowed & NSDragOperationGeneric) return NSDragOperationGeneric;
        return NSDragOperationNone;
    }

    NSArray<NSURL*>* ReadUrls(NSPasteboard* pasteboard)
    {
        return [pasteboard readObjectsForClasses:@[ NSURL.class ] options:@{}] ?: @[];
    }

    Input::DropSummary SummarizePasteboard(NSPasteboard* pasteboard)
    {
        Input::DropSummary summary = {};
        for (NSURL* url in ReadUrls(pasteboard))
        {
            if (url.isFileURL) summary.FileCount++;
            else summary.Kinds |= Input::DropKind::Urls;
        }
        if (summary.FileCount) summary.Kinds |= Input::DropKind::Files;
        if ([pasteboard availableTypeFromArray:@[ NSPasteboardTypeString ]]) summary.Kinds |= Input::DropKind::Text;
        if ([pasteboard availableTypeFromArray:@[ NSPasteboardTypeHTML ]]) summary.Kinds |= Input::DropKind::Html;
        if ([pasteboard availableTypeFromArray:@[ NSPasteboardTypePNG, NSPasteboardTypeTIFF ]]) summary.Kinds |= Input::DropKind::Image;
        return summary;
    }

    template <typename Use> void WithCharacters(NSString* string, Input::DropPayload* payload, Use&& use)
    {
        if (!string.length) return;
        if (string.length > Input::MaxDropBytes / sizeof(SChar))
        {
            if (payload) payload->Truncated = true;
            return;
        }
        const SArenaTemp scratch = SArena_BeginScratch();
        const u32 length = (u32)string.length;
        SChar* characters = SArena_PushArrayRaw<SChar>(scratch.Arena, length);
        [string getCharacters:(unichar*)characters range:NSMakeRange(0, length)];
        use(characters, length);
        SArena_EndScratch(scratch);
    }

    Input::DropPayload* ReadPasteboard(NSPasteboard* pasteboard, u32 wantedKinds)
    {
        namespace Drop = Input::Internal::Drop;
        Input::DropPayload* payload = Drop::Create();
        if (!wantedKinds) return payload;
        if (wantedKinds & (Input::DropKind::Files | Input::DropKind::Urls))
        {
            for (NSURL* url in ReadUrls(pasteboard))
            {
                if (url.isFileURL)
                {
                    if (wantedKinds & Input::DropKind::Files)
                    {
                        NSString* path = url.filePathURL.path ?: url.path;
                        WithCharacters(path, payload, [&](const SChar* chars, u32 length) { Drop::AddFile(payload, chars, length); });
                    }
                }
                else if (wantedKinds & Input::DropKind::Urls)
                {
                    WithCharacters(url.absoluteString, payload, [&](const SChar* text, u32 length) { Drop::AddUrl(payload, text, length); });
                }
            }
        }
        if (wantedKinds & Input::DropKind::Text)
            WithCharacters([pasteboard stringForType:NSPasteboardTypeString], payload,
                [&](const SChar* text, u32 length) { Drop::SetText(payload, text, length); });
        if (wantedKinds & Input::DropKind::Html)
            WithCharacters([pasteboard stringForType:NSPasteboardTypeHTML], payload,
                [&](const SChar* html, u32 length) { Drop::SetHtml(payload, html, length, nullptr, 0); });

        if (wantedKinds & Input::DropKind::Image)
        {
            NSData* png = [pasteboard dataForType:NSPasteboardTypePNG];
            if (!png)
            {
                NSData* tiff = [pasteboard dataForType:NSPasteboardTypeTIFF];
                NSBitmapImageRep* bitmap = tiff ? [NSBitmapImageRep imageRepWithData:tiff] : nil;
                png = bitmap ? [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}] : nil;
            }
            if (png && png.length <= UINT32_MAX) Drop::SetImagePng(payload, (const byte*)png.bytes, (u32)png.length);
        }
        return payload;
    }

    bool IsRegisteredDragPoint(Point32 point)
    {
        bool found = false;
        SLockAcquire(&g_state->DragAreas.Lock);
        for (u32 i = 0; i < g_state->DragAreas.Count; i++)
        {
            const Rect32& region = g_state->DragAreas.Regions[i];
            if (point.X >= region.Left && point.X < region.Right && point.Y >= region.Top && point.Y < region.Bottom)
            {
                found = true;
                break;
            }
        }
        SLockRelease(&g_state->DragAreas.Lock);
        return found;
    }

    void StopApplicationRunLoop()
    {
        [NSApp stop:nil];
        NSEvent* wake = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                           location:NSZeroPoint
                                      modifierFlags:0
                                          timestamp:0
                                       windowNumber:0
                                            context:nil
                                            subtype:0
                                              data1:0
                                              data2:0];
        [NSApp postEvent:wake atStart:false];
    }

    void DestroyWindowOnMain()
    {
        SLockAcquire(&g_state->MetricsLock);
        void* pendingSurface = g_state->PendingResize.Surface;
        g_state->PendingResize = {};
        SLockRelease(&g_state->MetricsLock);
        if (pendingSurface) CFRelease(pendingSurface);

        NSWindow* window = MainWindow();
        [ContentView() unregisterDraggedTypes];
        if (window)
        {
            window.delegate = nil;
            [window orderOut:nil];
            [window close];
        }
        StopApplicationRunLoop();
    }

    void ScheduleDestroy()
    {
        if (!SAtomicCompareExchange(&g_state->DestroyScheduled, 0, 1)) return;
        WakeDisplayPacing();
        OnMainThreadAsync(^{
            // Ending a sheet can deliver its completion after the dismissal animation.
            // Keep the run loop alive until that callback releases its presentation.
            if (g_sheets) dispatch_group_notify(g_sheets, dispatch_get_main_queue(), ^{ DestroyWindowOnMain(); });
            else DestroyWindowOnMain();
        });
    }

    void* RenderThreadMain(void*)
    {
        pthread_setname_np("LoopUI Render Thread");
        SetRenderThreadActive(true);
        @autoreleasepool
        {
            g_state->RenderThreadMain(g_state->RenderThreadUser);
            SetRenderThreadActive(false);
            ScheduleDestroy();
        }
        return nullptr;
    }

    NSWindow* CreateMainWindow(NSString* appName, LoopUIApplicationDelegate* delegate)
    {
        NSRect frame = NSMakeRect(0, 0, 1280, 800);
        NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
                                  | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView;

        NSWindow* window = [[NSWindow alloc] initWithContentRect:frame styleMask:style backing:NSBackingStoreBuffered defer:NO];
        window.title = appName;
        window.titleVisibility = NSWindowTitleHidden;
        window.titlebarAppearsTransparent = YES;
        window.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
        window.movableByWindowBackground = NO;
        window.acceptsMouseMovedEvents = YES;
        window.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;
        window.releasedWhenClosed = NO;
        window.delegate = delegate;
        [window center];

        LoopUIContentView* contentView = [[LoopUIContentView alloc] initWithFrame:window.contentView.bounds];
        if (!contentView) return nil;
        contentView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [window.contentView addSubview:contentView];
        [contentView registerForDraggedTypes:@[
            NSPasteboardTypeFileURL, NSPasteboardTypeURL, NSPasteboardTypeString, NSPasteboardTypeHTML, NSPasteboardTypePNG,
            NSPasteboardTypeTIFF
        ]];

        NSButton* zoom = [window standardWindowButton:NSWindowZoomButton];
        zoom.target = window;
        zoom.action = @selector(performZoom:);

        g_state->MainWindow = (__bridge void*)window;
        g_state->ContentView = (__bridge void*)contentView;
        g_state->ContentLayer = (__bridge void*)contentView.layer;

        UpdateWindowMetrics(window);
        [window makeFirstResponder:contentView];
        return window;
    }

    void InstallApplicationMenu(NSString* appName)
    {
        NSMenu* menuBar = [[NSMenu alloc] initWithTitle:@""];
        NSMenuItem* appMenuItem = [[NSMenuItem alloc] initWithTitle:@"" action:nil keyEquivalent:@""];
        [menuBar addItem:appMenuItem];
        NSApp.mainMenu = menuBar;

        NSMenu* appMenu = [[NSMenu alloc] initWithTitle:appName];
        NSString* quitTitle = [@"Quit " stringByAppendingString:appName];
        NSMenuItem* quit = [[NSMenuItem alloc] initWithTitle:quitTitle action:@selector(terminate:) keyEquivalent:@"q"];
        [appMenu addItem:quit];
        appMenuItem.submenu = appMenu;
    }
}

void Windowing::Initialize(SArena* permanentArena)
{
    S_FAIL_IF(g_state != nullptr, S("Windowing can only be initialized once"));
    S_FAIL_IF(![NSThread isMainThread], S("macOS Windowing must initialize on the process main thread"));

    g_state = SArena_Push<State>(permanentArena);
    g_state->Metrics.AppBar.ControlsAreNative = true;
    g_state->ResizeReadySemaphore = (__bridge_retained void*)dispatch_semaphore_create(0);
    [NSApplication sharedApplication];
    SAtomicStore(&g_state->SystemDark, SystemDarkOnMain() ? 1u : 0u);
    SAtomicStore(&g_state->ReducedMotion, ReducedMotionOnMain() ? 1u : 0u);
    (void)Input::GetDoubleClickTimeMs();
}

void Windowing::Internal::SheetBegan()
{
    if (!g_sheets) g_sheets = dispatch_group_create();
    dispatch_group_enter(g_sheets);
}

void Windowing::Internal::SheetEnded() { dispatch_group_leave(g_sheets); }

bool Windowing::Post(Handle, NativeWork* work)
{
    dispatch_async(dispatch_get_main_queue(), ^{ work->Run(work->Data); });
    return true;
}

int Windowing::Run(const LaunchConfig& config, void (*renderThreadMain)(void* user), void* user)
{
    S_FAIL_IF(![NSThread isMainThread], S("macOS Windowing::Run must execute on the process main thread"));
    S_FAIL_IF(!renderThreadMain, S("Windowing needs a render thread entry point"));
    S_FAIL_IF(!config.Events, S("A window needs an event queue"));

    g_state->Launch = config;
    g_state->RenderThreadMain = renderThreadMain;
    g_state->RenderThreadUser = user;
    g_state->HasLastPointerPosition = false;
    SAtomicStore(&g_state->DestroyScheduled, 0);
    SAtomicStore(&g_state->WindowVisible, 1);
    SAtomicStore(&g_state->ResizeBypass, 0);
    SAtomicStore(&g_state->DisplayLinkStop, 0);
    {
        PacingLock lock;
        g_pacing.RunLoop = nullptr;
        g_pacing.Active = false;
        g_pacing.TickSeq = 0;
        g_pacing.LastPacedTickSeq = 0;
        g_pacing.TargetTickSeq = 0;
        g_pacing.TargetTimestamp = 0.0;
        g_pacing.Duration = 1.0 / 60.0;
    }

    @autoreleasepool
    {
        NSApplication* application = [NSApplication sharedApplication];
        [application setActivationPolicy:NSApplicationActivationPolicyRegular];
        [NSEvent setMouseCoalescingEnabled:NO];

        if (config.AppIconPng && config.AppIconPngSize)
        {
            NSData* iconData = [NSData dataWithBytesNoCopy:const_cast<u8*>(config.AppIconPng)
                                                    length:config.AppIconPngSize
                                              freeWhenDone:NO];
            NSImage* iconImage = [[NSImage alloc] initWithData:iconData];
            if (iconImage) [application setApplicationIconImage:iconImage];
        }

        NSString* appName = config.AppName ? MacOS::String(config.AppName) : @"LoopUI";
        LoopUIApplicationDelegate* delegate = [[LoopUIApplicationDelegate alloc] init];
        application.delegate = delegate;
        StartObserving(application, delegate);
        InstallApplicationMenu(appName);

        NSWindow* window = CreateMainWindow(appName, delegate);
        if (!window)
        {
            StopObserving(application, delegate);
            application.delegate = nil;
            return 1;
        }

        [application finishLaunching];

        LoopUIDisplayLinkTarget* displayLinkTarget = [[LoopUIDisplayLinkTarget alloc] init];
        CADisplayLink* displayLink = [ContentView() displayLinkWithTarget:displayLinkTarget selector:@selector(onDisplayLink:)];
        dispatch_semaphore_t displayLinkReady = dispatch_semaphore_create(0);
        DisplayLinkLaunch displayLinkLaunch = {
            displayLink ? (__bridge_retained void*)displayLink : nullptr,
            (__bridge void*)displayLinkReady,
        };
        pthread_t displayLinkThread = {};
        const bool displayLinkStarted =
            displayLink && pthread_create(&displayLinkThread, nullptr, DisplayLinkThreadMain, &displayLinkLaunch) == 0;
        if (displayLinkStarted)
        {
            dispatch_semaphore_wait(displayLinkReady, DISPATCH_TIME_FOREVER);
        }
        else if (displayLinkLaunch.LinkHandle)
        {
            CADisplayLink* unused = (__bridge_transfer CADisplayLink*)displayLinkLaunch.LinkHandle;
            (void)unused;
        }

        auto StopDisplayLinkThread = [&]()
        {
            if (!displayLinkStarted) return;
            SAtomicStore(&g_state->DisplayLinkStop, 1);
            {
                PacingLock lock;
                if (g_pacing.RunLoop) CFRunLoopStop(g_pacing.RunLoop);
            }
            pthread_join(displayLinkThread, nullptr);
        };

        pthread_t renderThread = {};
        int createResult = pthread_create(&renderThread, nullptr, RenderThreadMain, nullptr);
        if (createResult != 0)
        {
            StopDisplayLinkThread();
            window.delegate = nil;
            [window close];
            StopObserving(application, delegate);
            application.delegate = nil;
            return 1;
        }

        [application run];

        pthread_join(renderThread, nullptr);
        StopDisplayLinkThread();
        StopObserving(application, delegate);
        application.delegate = nil;
    }
    return 0;
}

Windowing::Handle Windowing::GetMainWindow() { return { g_state ? g_state->MainWindow : nullptr }; }

Windowing::FrameMetrics Windowing::GetFrameMetrics() { return g_state->ReadMetrics(); }

void Windowing::NotifyFrameSubmitted(FrameToken token)
{
    if (g_state->MarkResizePresented(token.Resize)) dispatch_semaphore_signal((__bridge dispatch_semaphore_t)g_state->ResizeReadySemaphore);
}

void Windowing::ShowAndFocus(Handle window)
{
    if (!window.IsValid()) return;
    OnMainThreadAsync(^{
        NSWindow* nativeWindow = MainWindow();
        if (!nativeWindow || (__bridge void*)nativeWindow != window.Value) return;
        [nativeWindow makeKeyAndOrderFront:nil];
        [nativeWindow makeFirstResponder:ContentView()];
        [NSApp activateIgnoringOtherApps:YES];
        SetWindowVisible(true);
        UpdateWindowMetrics(nativeWindow);
    });
}

void Windowing::Minimize(Handle window)
{
    if (!window.IsValid()) return;
    OnMainThreadAsync(^{
        [(__bridge NSWindow*)window.Value miniaturize:nil];
    });
}

void Windowing::ToggleMaximize(Handle window, bool isCurrentlyMaximized)
{
    if (!window.IsValid()) return;
    (void)isCurrentlyMaximized;
    OnMainThreadAsync(^{
        [(__bridge NSWindow*)window.Value performZoom:nil];
    });
}

bool Windowing::IsMaximized(Handle window)
{
    if (!g_state || !window.IsValid() || window != GetMainWindow()) return false;
    return SAtomicLoad(&g_state->Maximized) != 0;
}

void Windowing::Close(Handle window)
{
    if (!window.IsValid()) return;
    OnMainThreadAsync(^{
        [(__bridge NSWindow*)window.Value performClose:nil];
    });
}

void Windowing::Destroy(Handle window)
{
    if (!window.IsValid()) return;
    SetRenderThreadActive(false);
    ScheduleDestroy();
}

bool Windowing::IsSystemThemeDark() { return SAtomicLoad(&g_state->SystemDark) != 0; }

bool Windowing::IsReducedMotion() { return SAtomicLoad(&g_state->ReducedMotion) != 0; }

void Windowing::SetAppearance(Appearance appearance)
{
    S_FAIL_IF(appearance.Backdrop >= Backdrop::Count, S("Invalid window backdrop"));
    OnMainThreadAsync(^{
        MainWindow().appearance = [NSAppearance appearanceNamed:appearance.Dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
        g_state->RequestBackdrop(appearance.Backdrop, SetSystemBackdrop);
    });
}

void Windowing::SetAppBarDragAreas(const Rect32* areas, u32 count)
{
    const u32 clamped = areas ? min(count, c_maxAppBarDragAreas) : 0;
    SLockAcquire(&g_state->DragAreas.Lock);
    g_state->DragAreas.Count = clamped;
    for (u32 i = 0; i < clamped; i++) g_state->DragAreas.Regions[i] = areas[i];
    SLockRelease(&g_state->DragAreas.Lock);
}

void Windowing::SetCursor(Cursor cursor)
{
    if (cursor >= Cursor::Count) cursor = Cursor::Arrow;
    u32 previous = SAtomicExchange(&g_state->CurrentCursor, (u32)cursor);
    if (previous == (u32)cursor) return;

    OnMainThreadAsync(^{
        LoopUIContentView* view = ContentView();
        if (!view || !view.window) return;
        NSPoint point = [view convertPoint:view.window.mouseLocationOutsideOfEventStream fromView:nil];
        if (NSPointInRect(point, view.bounds))
        {
            [CursorForKind(Windowing::GetCursor()) set];
        }
    });
}

Windowing::Cursor Windowing::GetCursor() { return (Cursor)SAtomicLoad(&g_state->CurrentCursor); }

void Windowing::SetDropAccepted(u32 acceptedKinds, u32 eventsRead) { g_state->DropFeedback.Answer(acceptedKinds, eventsRead); }

void Windowing::Internal::RetryBackdrop(u32 token)
{
    if (g_state && !SAtomicLoad(&g_state->DestroyScheduled)) g_state->RetryBackdrop(token);
}

Windowing::Internal::ResizeSync Windowing::Internal::CheckResizeSync(Handle window, Size32 renderedSize)
{
    if (!g_state || window != Windowing::GetMainWindow()) return ResizeSync::None;
    SLockAcquire(&g_state->MetricsLock);
    ResizeSync state = ResizeSync::None;
    if (g_state->WaitingForResize)
    {
        const auto size = g_state->Metrics.ClientSize;
        const bool sameSize = size.Width == renderedSize.Width && size.Height == renderedSize.Height;
        state = sameSize ? ResizeSync::Matching : ResizeSync::Stale;
    }
    SLockRelease(&g_state->MetricsLock);
    return state;
}

void Windowing::Internal::PresentSurface(Handle window, SurfaceFrame frame, ResizeSync sync)
{
    if (!g_state || !frame.Surface || window != Windowing::GetMainWindow()) return;
    if (SAtomicLoad(&g_state->DestroyScheduled) != 0) return;

    CALayer* layer = (__bridge CALayer*)g_state->ContentLayer;
    if (!layer) return;

    CFRetain(frame.Surface);
    if (sync == ResizeSync::Matching)
    {
        SLockAcquire(&g_state->MetricsLock);
        const auto size = g_state->Metrics.ClientSize;
        const bool handOff = g_state->WaitingForResize && !g_state->PendingResize.Surface
            && size.Width == frame.Size.Width && size.Height == frame.Size.Height;
        if (handOff)
        {
            g_state->PendingResize = frame;
            g_state->WaitingForResize = false;
        }
        SLockRelease(&g_state->MetricsLock);
        if (handOff)
        {
            dispatch_semaphore_signal((__bridge dispatch_semaphore_t)g_state->ResizeReadySemaphore);
            return;
        }
    }

    OnMainThreadAsync(^{
        const CGFloat scale = layer.contentsScale > 0.0 ? layer.contentsScale : 1.0;
        const u32 layerWidth = (u32)std::max(1.0, round(layer.bounds.size.width * scale));
        const u32 layerHeight = (u32)std::max(1.0, round(layer.bounds.size.height * scale));
        auto current = frame;
        if (layerWidth != frame.Size.Width || layerHeight != frame.Size.Height) current.Surface = nullptr;
        PresentOnMain(layer, current);
        CFRelease(frame.Surface);
    });
}

void Windowing::Internal::WaitForDisplayPacing(f32 estimatedWorkMs)
{
    if (!g_state) return;

    auto ShouldBypass = []() -> bool
    {
        return !g_pacing.Active || SAtomicLoad(&g_state->DestroyScheduled) != 0 || SAtomicLoad(&g_state->ResizeBypass) != 0;
    };

    auto WaitRelativeSec = [](f64 seconds) -> int
    {
        if (seconds <= 0.0) return ETIMEDOUT;
        const i64 totalNs = (i64)(seconds * 1e9);
        timespec rel = { (time_t)(totalNs / 1000000000LL), (long)(totalNs % 1000000000LL) };
        return pthread_cond_timedwait_relative_np(&g_pacing.Cond, &g_pacing.Mutex, &rel);
    };

    PacingLock lock;
    if (ShouldBypass())
    {
        g_pacing.TargetTickSeq = 0;
        return;
    }

    const f64 duration = g_pacing.Duration > 0.0 ? g_pacing.Duration : (1.0 / 60.0);
    if (SAtomicLoad(&g_state->WindowVisible) == 0)
    {
        g_pacing.TargetTickSeq = 0;
        WaitRelativeSec(duration);
        return;
    }

    auto ComputeLeadSec = [&](f64 frameDuration) -> f64
    {
        constexpr f64 c_compositorMarginSec = 0.0040;
        const f64 workSec = std::max(0.0, (f64)estimatedWorkMs * 0.001);
        return std::clamp(c_compositorMarginSec + workSec, c_compositorMarginSec, std::max(c_compositorMarginSec, frameDuration - 0.0005));
    };

    // Wake immediately from true idle (>1 VBlank since last commit); pace continuous and back-to-back input streams.
    // If an idle wake arrives after the current tick's composition cutoff, it will present on tick+1, so reserve tick+1
    // to prevent the next frame from stacking +1 VBlank behind it.
    if (g_pacing.TickSeq == 0 || g_pacing.LastPacedTickSeq == 0 || g_pacing.TickSeq > g_pacing.LastPacedTickSeq + 1)
    {
        const bool missedCurrentCutoff = g_pacing.TickSeq != 0 && CACurrentMediaTime() > (g_pacing.TargetTimestamp - ComputeLeadSec(duration));
        g_pacing.TargetTickSeq = missedCurrentCutoff ? g_pacing.TickSeq + 1 : g_pacing.TickSeq;
        return;
    }

    auto ShouldStopWaiting = [&]() -> bool { return ShouldBypass() || SAtomicLoad(&g_state->WindowVisible) == 0; };

    if (g_pacing.TickSeq <= g_pacing.LastPacedTickSeq)
    {
        const u64 neededSeq = g_pacing.LastPacedTickSeq + 1;
        const f64 waitDeadline = CACurrentMediaTime() + std::clamp(duration * 2.5, 0.025, 0.050);
        while (g_pacing.TickSeq < neededSeq && !ShouldStopWaiting())
        {
            const f64 remaining = waitDeadline - CACurrentMediaTime();
            if (remaining <= 0.0 || WaitRelativeSec(remaining) == ETIMEDOUT) break;
        }

        if (ShouldStopWaiting() || g_pacing.TickSeq < neededSeq)
        {
            g_pacing.TargetTickSeq = g_pacing.TickSeq;
            return;
        }
    }

    g_pacing.TargetTickSeq = g_pacing.TickSeq;

    const f64 nextDuration = g_pacing.Duration > 0.0 ? g_pacing.Duration : (1.0 / 60.0);
    const f64 wakeGoal = g_pacing.TargetTimestamp - ComputeLeadSec(nextDuration);

    while (!ShouldStopWaiting())
    {
        const f64 remaining = wakeGoal - CACurrentMediaTime();
        if (remaining <= 0.0002 || remaining >= nextDuration || WaitRelativeSec(remaining) == ETIMEDOUT) break;
    }
}

void Windowing::Internal::NoteFrameCommitted()
{
    if (!g_state) return;
    PacingLock lock;
    g_pacing.LastPacedTickSeq = g_pacing.TargetTickSeq != 0 ? g_pacing.TargetTickSeq : g_pacing.TickSeq;
    g_pacing.TargetTickSeq = 0;
}
