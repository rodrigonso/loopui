#include "loopui/pch_platform.h"

#import <AppKit/AppKit.h>
#import <QuartzCore/CAMetalLayer.h>

#include <pthread.h>

#include "loopui/platform/input/drop_internal.h"
#include "loopui/platform/input/macos/macos_input_internal.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/runtime/runtime.h"
#include "loopui/platform/windowing/windowing.h"
#include "loopui/platform/windowing/macos/macos_windowing_internal.h"

@class LoopUIMetalView;

namespace
{
    constexpr u32 c_maxAppBarDragAreas = 16;

    struct RegionRegistry
    {
        Rect32 Regions[c_maxAppBarDragAreas] = {};
        u32 Count = 0;
        SLock Lock = {};
    };

    struct State
    {
        void (*RenderThreadMain)(void* user) = nullptr;
        void* RenderThreadUser = nullptr;
        Runtime::EventQueue::Queue* Events = nullptr;
        u32 FramePending = 0;
        void* MainWindow = nullptr;
        void* MetalView = nullptr;
        void* MetalLayer = nullptr;
        Size32 ClientSize = {};
        f32 ScaleFactor = 1.0f;
        Windowing::AppBarMetrics AppBarMetrics = {};
        SLock MetricsLock = {};
        RegionRegistry DragAreas = {};
        u32 CurrentCursor = (u32)Windowing::Cursor::Arrow;
        u32 DarkTheme = 1;
        u32 SystemDark = 1;
        u32 ReducedMotion = 0;
        u32 DestroyScheduled = 0;
        Input::Internal::Drop::Feedback DropFeedback = {};
    };

    State* g_state = nullptr;

    void RequestFrame();
    void RequestShutdownInFrame(void*);
    Runtime::EventQueue::Queue* Events();
    void UpdateWindowMetrics(NSWindow* window);
    void AppearanceChanged();
    void ReducedMotionChanged();
    void DestroyWindowOnMain();
    void ApplyAppearanceOnMain();
    NSWindow* MainWindow();
    LoopUIMetalView* MetalView();
    NSCursor* CursorForKind(Windowing::Cursor cursor);
    f32 BackingScaleForView(NSView* view);
    Point32 BackingPointForEvent(NSView* view, NSEvent* event);
    bool PushText(NSString* text);
    void PushMouseMove(NSView* view, NSEvent* event);
    void PushMouseButton(Input::PointerButton button, bool down, NSEvent* event);
    Input::PointerButton PointerButtonFromOtherButtonNumber(NSInteger buttonNumber);
    bool IsRegisteredDragPoint(Point32 point);
    Point32 BackingPointForDrag(NSView* view, id<NSDraggingInfo> info);
    NSDragOperation DropOperation(id<NSDraggingInfo> info, u32* outKinds);
    Input::DropSummary SummarizePasteboard(NSPasteboard* pasteboard);
    Input::DropPayload* ReadPasteboard(NSPasteboard* pasteboard, u32 wantedKinds);

    void OnMainThreadSync(dispatch_block_t block)
    {
        if ([NSThread isMainThread])
        {
            block();
            return;
        }

        dispatch_sync(dispatch_get_main_queue(), block);
    }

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

@interface LoopUIMetalView : NSView <NSTextInputClient>
- (void)resetInputState;
@end

@interface LoopUIApplicationDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@end

@implementation LoopUIMetalView
{
    NSTrackingArea* _trackingArea;
    BOOL _dragInside;
    Point32 _lastDragPoint;
    u32 _dropKinds;
    Input::Key _pressedKeys[128];
    u16 _pressedConsumedModifiers[128];
}

- (instancetype)initWithFrame:(NSRect)frame
{
    self = [super initWithFrame:frame];
    if (self)
    {
        self.wantsLayer = YES;
        self.layerContentsRedrawPolicy = NSViewLayerContentsRedrawNever;
    }
    return self;
}

- (CALayer*)makeBackingLayer
{
    CAMetalLayer* layer = [CAMetalLayer layer];
    layer.opaque = YES;
    layer.framebufferOnly = YES;
    return layer;
}

- (BOOL)isFlipped
{
    return YES;
}

- (BOOL)isOpaque
{
    return YES;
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

- (void)resetCursorRects
{
    [self addCursorRect:self.bounds cursor:CursorForKind(Windowing::GetCursor())];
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
        Runtime::EventQueue::PostPointerMove(Events(), -32768, -32768);
        RequestFrame();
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
    PushMouseMove(self, event);
    PushMouseButton(Input::PointerButton::Left, true, event);
}

- (void)mouseUp:(NSEvent*)event
{
    PushMouseMove(self, event);
    PushMouseButton(Input::PointerButton::Left, false, event);
}

- (void)rightMouseDown:(NSEvent*)event
{
    [self.window makeFirstResponder:self];
    PushMouseMove(self, event);
    PushMouseButton(Input::PointerButton::Right, true, event);
}

- (void)rightMouseUp:(NSEvent*)event
{
    PushMouseMove(self, event);
    PushMouseButton(Input::PointerButton::Right, false, event);
}

- (void)otherMouseDown:(NSEvent*)event
{
    Input::PointerButton button = PointerButtonFromOtherButtonNumber(event.buttonNumber);
    if (button == Input::PointerButton::None) return;

    [self.window makeFirstResponder:self];
    PushMouseMove(self, event);
    PushMouseButton(button, true, event);
}

- (void)otherMouseUp:(NSEvent*)event
{
    Input::PointerButton button = PointerButtonFromOtherButtonNumber(event.buttonNumber);
    if (button == Input::PointerButton::None) return;

    PushMouseMove(self, event);
    PushMouseButton(button, false, event);
}

- (void)scrollWheel:(NSEvent*)event
{
    PushMouseMove(self, event);
    bool precise = event.hasPreciseScrollingDeltas;
    f64 deltaX = precise ? event.scrollingDeltaX : event.deltaX;
    f64 deltaY = precise ? event.scrollingDeltaY : event.deltaY;
    Input::ScrollDelta delta = Input::Internal::TranslateScrollDelta(deltaX, deltaY, precise);
    u16 modifiers = Input::Internal::TranslateModifierFlags((u64)(event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask));
    Runtime::EventQueue::PostScroll(Events(), delta, modifiers);
}

- (void)keyDown:(NSEvent*)event
{
    u16 consumedModifiers = 0;
    Input::Key key = {};
    if (event.isARepeat && event.keyCode < 128)
    {
        key = _pressedKeys[event.keyCode];
        consumedModifiers = _pressedConsumedModifiers[event.keyCode];
    }
    if (!Input::IsValidKey(key))
    {
        key = Input::Internal::TranslateEventKey(event, &consumedModifiers);
    }
    const u16 modifiers =
        Input::Internal::TranslateModifierFlags((u64)(event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask));

    if (event.keyCode < 128 && !event.isARepeat)
    {
        _pressedKeys[event.keyCode] = key;
        _pressedConsumedModifiers[event.keyCode] = consumedModifiers;
    }

    if (Input::IsValidKey(key))
    {
        const Input::KeyPhase phase = event.isARepeat ? Input::KeyPhase::Repeat : Input::KeyPhase::Press;
        Runtime::EventQueue::PostKey(Events(), key, phase, modifiers, consumedModifiers);
    }

    [self interpretKeyEvents:@[ event ]];
}

- (void)keyUp:(NSEvent*)event
{
    Input::Key key = {};
    u16 consumedModifiers = 0;
    if (event.keyCode < 128)
    {
        key = _pressedKeys[event.keyCode];
        consumedModifiers = _pressedConsumedModifiers[event.keyCode];
        _pressedKeys[event.keyCode] = {};
        _pressedConsumedModifiers[event.keyCode] = 0;
    }

    if (!Input::IsValidKey(key))
    {
        key = Input::Internal::TranslateKeyCode((u16)event.keyCode);
    }
    if (!Input::IsValidKey(key)) return;

    const u16 modifiers =
        Input::Internal::TranslateModifierFlags((u64)(event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask));
    Runtime::EventQueue::PostKey(Events(), key, Input::KeyPhase::Release, modifiers, consumedModifiers);
}

// Drops from other apps. AppKit asks on the main thread, and the UI answers for its last frame;
// it keeps asking while a drag rests, so the answer catches up.
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender
{
    _dragInside = YES;
    _lastDragPoint = BackingPointForDrag(self, sender);
    g_state->DropFeedback.NotePosted(
        Runtime::EventQueue::PostDropEnter(Events(), _lastDragPoint.X, _lastDragPoint.Y, SummarizePasteboard(sender.draggingPasteboard)));
    return DropOperation(sender, &_dropKinds);
}

- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)sender
{
    const Point32 point = BackingPointForDrag(self, sender);
    if (point.X != _lastDragPoint.X || point.Y != _lastDragPoint.Y)
        g_state->DropFeedback.NotePosted(Runtime::EventQueue::PostDropMove(Events(), point.X, point.Y));
    _lastDragPoint = point;
    return DropOperation(sender, &_dropKinds);
}

- (void)draggingExited:(id<NSDraggingInfo>)sender
{
    (void)sender;
    if (!_dragInside) return;
    _dragInside = NO;
    _dropKinds = 0;
    g_state->DropFeedback.NoteLeft(Runtime::EventQueue::PostDropLeave(Events()));
}

- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender
{
    _dragInside = NO;
    const u32 wantedKinds = _dropKinds ? _dropKinds : g_state->DropFeedback.Kinds();
    _dropKinds = 0;
    const Point32 point = BackingPointForDrag(self, sender);
    g_state->DropFeedback.NotePosted(
        Runtime::EventQueue::PostDrop(Events(), point.X, point.Y, ReadPasteboard(sender.draggingPasteboard, wantedKinds)));
    return YES;
}

- (void)draggingEnded:(id<NSDraggingInfo>)sender
{
    [self draggingExited:sender];
}

- (void)resetInputState
{
    for (Input::Key& key : _pressedKeys) key = {};
    for (u16& modifiers : _pressedConsumedModifiers) modifiers = 0;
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

    Runtime::EventQueue::PostKey(Events(), key, isDown ? Input::KeyPhase::Press : Input::KeyPhase::Release, modifiers);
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
    Runtime::EventQueue::Call(Events(), RequestShutdownInFrame, nullptr);
    return NSTerminateCancel;
}

- (BOOL)windowShouldClose:(NSWindow*)sender
{
    (void)sender;
    Runtime::EventQueue::Call(Events(), RequestShutdownInFrame, nullptr);
    return NO;
}

- (void)windowDidResize:(NSNotification*)notification
{
    UpdateWindowMetrics((NSWindow*)notification.object);
}

- (void)windowDidChangeBackingProperties:(NSNotification*)notification
{
    UpdateWindowMetrics((NSWindow*)notification.object);
}

- (void)windowDidChangeScreen:(NSNotification*)notification
{
    UpdateWindowMetrics((NSWindow*)notification.object);
    RequestFrame();
}

- (void)windowDidMove:(NSNotification*)notification
{
    (void)notification;
    RequestFrame();
}

- (void)windowDidBecomeKey:(NSNotification*)notification
{
    NSWindow* window = (NSWindow*)notification.object;
    LoopUIMetalView* view = MetalView();
    if (window && view)
    {
        [window makeFirstResponder:view];
        UpdateWindowMetrics(window);
    }
}

- (void)windowDidMiniaturize:(NSNotification*)notification
{
    (void)notification;
    RequestFrame();
}

- (void)windowDidResignKey:(NSNotification*)notification
{
    (void)notification;
    LoopUIMetalView* view = MetalView();
    [view resetInputState];
    Runtime::EventQueue::PostInputReset(Events());
}

- (void)windowDidDeminiaturize:(NSNotification*)notification
{
    UpdateWindowMetrics((NSWindow*)notification.object);
    RequestFrame();
}

- (void)windowDidChangeOcclusionState:(NSNotification*)notification
{
    (void)notification;
    RequestFrame();
}

@end

namespace
{
    NSString* StringFromSChar(const SChar* value)
    {
        if (!value) return @"LoopUI";
        return [[NSString alloc] initWithCharacters:(const unichar*)value length:SStr_Length(value)];
    }

    NSWindow* MainWindow() { return (__bridge NSWindow*)g_state->MainWindow; }

    LoopUIMetalView* MetalView() { return (__bridge LoopUIMetalView*)g_state->MetalView; }


    void RequestWindowFrame(void*)
    {
        SAtomicStore(&g_state->FramePending, 0);
        Runtime::RequestNextFrame(Runtime::FrameReason::Window);
    }

    void RequestFrame()
    {
        if (SAtomicCompareExchange(&g_state->FramePending, 0, 1)) Runtime::EventQueue::Call(Events(), RequestWindowFrame, nullptr);
    }

    void RequestShutdownInFrame(void*) { Runtime::RequestShutdown(); }

    Runtime::EventQueue::Queue* Events() { return g_state->Events; }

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

    void UpdateWindowMetrics(NSWindow* window)
    {
        if (!window) return;
        LoopUIMetalView* view = MetalView();
        if (!view) return;

        NSSize pointSize = view.bounds.size;
        f32 scale = BackingScaleForView(view);
        Size32 size = {
            (u32)std::max(1.0, round(pointSize.width * scale)),
            (u32)std::max(1.0, round(pointSize.height * scale)),
        };
        Windowing::AppBarMetrics appBar = MeasureAppBarMetrics(window, view);

        CAMetalLayer* layer = (CAMetalLayer*)view.layer;
        layer.contentsScale = scale;
        layer.drawableSize = CGSizeMake(size.Width, size.Height);

        SLockAcquire(&g_state->MetricsLock);
        Size32 previousSize = g_state->ClientSize;
        f32 previousScale = g_state->ScaleFactor;
        g_state->ClientSize = size;
        g_state->ScaleFactor = scale;
        g_state->AppBarMetrics = appBar;
        SLockRelease(&g_state->MetricsLock);

        bool sizeChanged = previousSize.Width != size.Width || previousSize.Height != size.Height;
        bool scaleChanged = previousScale != scale;
        if (sizeChanged || scaleChanged)
        {
            RequestFrame();
        }
    }

    void ApplyAppearanceOnMain()
    {
        NSWindow* window = MainWindow();
        if (!window) return;

        bool dark = SAtomicLoad(&g_state->DarkTheme) != 0;
        window.appearance = [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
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

    void PushMouseMove(NSView* view, NSEvent* event)
    {
        Point32 point = BackingPointForEvent(view, event);
        Runtime::EventQueue::PostPointerMove(Events(), point.X, point.Y);
    }

    void PushMouseButton(Input::PointerButton button, bool down, NSEvent* event)
    {
        const u16 modifiers =
            Input::Internal::TranslateModifierFlags((u64)(event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask));
        Runtime::EventQueue::PostPointerButton(Events(), button, down, modifiers);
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

            Runtime::EventQueue::PostText(Events(), codePoint);
            pushed = true;
            i += consumedUnits;
        }
        return pushed;
    }

    void RegistryClear(RegionRegistry* registry)
    {
        SLockAcquire(&registry->Lock);
        registry->Count = 0;
        SLockRelease(&registry->Lock);
    }

    void RegistryAdd(RegionRegistry* registry, Rect32 area)
    {
        SLockAcquire(&registry->Lock);
        if (registry->Count < c_maxAppBarDragAreas)
        {
            registry->Regions[registry->Count++] = area;
        }
        SLockRelease(&registry->Lock);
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

    // A copy, or a link where the source allows only that; never a move, which would have the
    // source delete what it gave. The answer is the UI's for where the drag is now, waited for a
    // moment: a drag let go just after it reaches an element would be refused on an older one. A
    // UI that is busy answers late rather than holding the drag up.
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

    // Files and links alike: a file manager's are file URLs.
    NSArray<NSURL*>* ReadUrls(NSPasteboard* pasteboard)
    {
        NSArray<NSURL*>* urls = [pasteboard readObjectsForClasses:@[ NSURL.class ] options:@{}];
        return urls ? urls : @[];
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

    // The string's UTF-16, for a moment, in scratch memory.
    template <typename Use> void WithCharacters(NSString* string, Input::DropPayload* payload, Use&& use)
    {
        if (!string.length) return;
        if (string.length > Input::MaxDropBytes / sizeof(SChar) || string.length >= UINT32_MAX)
        {
            if (payload) payload->Truncated = true;
            return;
        }
        SArenaScope scratch = SArena_Scratch();
        const u32 length = (u32)string.length;
        SChar* characters = SArena_PushArrayNoZero<SChar>(scratch, length);
        [string getCharacters:(unichar*)characters range:NSMakeRange(0, length)];
        use(characters, length);
    }

    // Read while the drop's pasteboard is still the drag's. Only reads kinds the target accepts.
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
        NSWindow* window = MainWindow();
        [MetalView() unregisterDraggedTypes];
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
        OnMainThreadAsync(^{
            DestroyWindowOnMain();
        });
    }

    void* RenderThreadMain(void*)
    {
        pthread_setname_np("LoopUI Render Thread");
        @autoreleasepool
        {
            g_state->RenderThreadMain(g_state->RenderThreadUser);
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

        LoopUIMetalView* metalView = [[LoopUIMetalView alloc] initWithFrame:window.contentView.bounds];
        if (!metalView) return nil;
        window.contentView = metalView;
        [metalView registerForDraggedTypes:@[
            NSPasteboardTypeFileURL, NSPasteboardTypeURL, NSPasteboardTypeString, NSPasteboardTypeHTML, NSPasteboardTypePNG,
            NSPasteboardTypeTIFF
        ]];

        NSButton* zoom = [window standardWindowButton:NSWindowZoomButton];
        zoom.target = window;
        zoom.action = @selector(performZoom:);

        g_state->MainWindow = (__bridge void*)window;
        g_state->MetalView = (__bridge void*)metalView;
        g_state->MetalLayer = (__bridge void*)metalView.layer;

        ApplyAppearanceOnMain();
        UpdateWindowMetrics(window);
        [window makeFirstResponder:metalView];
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

    g_state = SArena_PushAndZeroStruct(permanentArena, State);
    g_state->ScaleFactor = 1.0f;
    g_state->AppBarMetrics.ControlsAreNative = true;
    g_state->DarkTheme = 1;
    [NSApplication sharedApplication];
    SAtomicStore(&g_state->SystemDark, SystemDarkOnMain() ? 1u : 0u);
    SAtomicStore(&g_state->ReducedMotion, ReducedMotionOnMain() ? 1u : 0u);
}

int Windowing::Run(const LaunchConfig& config, void (*renderThreadMain)(void* user), void* user)
{
    S_FAIL_IF(![NSThread isMainThread], S("macOS Windowing::Run must execute on the process main thread"));
    S_FAIL_IF(!renderThreadMain, S("Windowing needs a render thread entry point"));
    S_FAIL_IF(!config.Events, S("A window needs an event queue"));

    g_state->RenderThreadMain = renderThreadMain;
    g_state->RenderThreadUser = user;
    g_state->Events = config.Events;
    SAtomicStore(&g_state->DestroyScheduled, 0);

    @autoreleasepool
    {
        NSApplication* application = [NSApplication sharedApplication];
        [application setActivationPolicy:NSApplicationActivationPolicyRegular];

        NSString* appName = StringFromSChar(config.AppName);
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

        pthread_t renderThread = {};
        int createResult = pthread_create(&renderThread, nullptr, RenderThreadMain, nullptr);
        if (createResult != 0)
        {
            window.delegate = nil;
            [window close];
            StopObserving(application, delegate);
            application.delegate = nil;
            return 1;
        }

        [application run];

        pthread_join(renderThread, nullptr);
        StopObserving(application, delegate);
        application.delegate = nil;
    }
    return 0;
}

Windowing::Handle Windowing::GetMainWindow() { return { g_state ? g_state->MainWindow : nullptr }; }

Size32 Windowing::GetClientSize()
{
    SLockAcquire(&g_state->MetricsLock);
    Size32 result = g_state->ClientSize;
    SLockRelease(&g_state->MetricsLock);
    return result;
}

f32 Windowing::GetScaleFactor()
{
    SLockAcquire(&g_state->MetricsLock);
    f32 result = g_state->ScaleFactor;
    SLockRelease(&g_state->MetricsLock);
    return result;
}

void Windowing::ShowAndFocus(Handle window)
{
    if (!window.IsValid()) return;
    OnMainThreadSync(^{
        NSWindow* nativeWindow = (__bridge NSWindow*)window.Value;
        [nativeWindow makeKeyAndOrderFront:nil];
        [nativeWindow makeFirstResponder:MetalView()];
        [NSApp activateIgnoringOtherApps:YES];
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
    if (!window.IsValid()) return false;
    __block bool result = false;
    OnMainThreadSync(^{
        result = ((__bridge NSWindow*)window.Value).isZoomed;
    });
    return result;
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
    ScheduleDestroy();
}

bool Windowing::IsSystemThemeDark() { return SAtomicLoad(&g_state->SystemDark) != 0; }

bool Windowing::IsReducedMotion() { return SAtomicLoad(&g_state->ReducedMotion) != 0; }

Windowing::AppBarMetrics Windowing::GetAppBarMetrics()
{
    SLockAcquire(&g_state->MetricsLock);
    AppBarMetrics result = g_state->AppBarMetrics;
    SLockRelease(&g_state->MetricsLock);
    return result;
}

void Windowing::RefreshAppearance(bool isDarkTheme)
{
    SAtomicStore(&g_state->DarkTheme, isDarkTheme ? 1u : 0u);
    OnMainThreadSync(^{
        ApplyAppearanceOnMain();
    });
}

void Windowing::SetAppBarDragAreas(const Rect32* areas, u32 count)
{
    RegistryClear(&g_state->DragAreas);
    for (u32 i = 0; i < count; i++) RegistryAdd(&g_state->DragAreas, areas[i]);
}

void Windowing::SetCursor(Cursor cursor)
{
    if (cursor >= Cursor::Count) cursor = Cursor::Arrow;
    u32 previous = SAtomicExchange(&g_state->CurrentCursor, (u32)cursor);
    if (previous == (u32)cursor) return;

    OnMainThreadAsync(^{
        LoopUIMetalView* view = MetalView();
        if (!view) return;
        [view.window invalidateCursorRectsForView:view];
        NSPoint point = [view convertPoint:view.window.mouseLocationOutsideOfEventStream fromView:nil];
        if (NSPointInRect(point, view.bounds))
        {
            [CursorForKind(cursor) set];
        }
    });
}

Windowing::Cursor Windowing::GetCursor() { return (Cursor)SAtomicLoad(&g_state->CurrentCursor); }

void Windowing::SetDropAccepted(u32 acceptedKinds, u32 eventsRead) { g_state->DropFeedback.Answer(acceptedKinds, eventsRead); }

void* Windowing::Internal::GetMetalLayer(Handle window)
{
    if (window != Windowing::GetMainWindow()) return nullptr;
    return g_state->MetalLayer;
}
