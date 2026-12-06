#pragma once

#include "loopui/core/types/spool.h"
#include "loopui/core/types/ssparseset.h"
#include "loopui/ui/frame_internal.h"
#include "loopui/ui/input/actions_internal.h"
#include "loopui/ui/settings_internal.h"
#include "loopui/ui/theme_internal.h"
#include "loopui/ui/ui.h"

namespace UI::Internal
{
    struct Context;

    // Lifecycle. A host context owns its UI and drives these; apps never call them.
    Context* Create(SArena* permanentArena, SArena* frameArena, const Theme::AppCatalog& themes,
        const Environment& initialEnv = {}, const HostCallbacks& host = {});
    void Destroy(Context* context);
    void Bind(Context* context);
    void CompleteInitialization();
    void ShutdownProcess();
    void RegisterTextCleanup(void (*onFrameEnd)(), void (*onShutdown)());
    Color PrepareFrame(bool systemAppearanceChanged);
    void BeginFrame(Size32 windowSize, f32 scale, u32 doubleClickTimeMs);
    void Build();
    void EndFrame();
    void EndFrameData();
    void PushEvent(const ::Input::Event& evt);
    void PushEvent(const Event& evt);
    bool ConsumeActionEvent(Input::ActionHandle handle);
    Cursor GetFrameCursor();
    bool IsFrameRendering();
    void CheckBalanced(const SChar* builder);
    const Rect32* GetDragAreas(u32* outCount);
    struct DropAnswer
    {
        u32 AcceptedKinds = 0;
        u32 EventsRead = 0;
    };
    DropAnswer GetDropAnswer();
    void DeferEvent(Event* evt);

    enum class InputModality : u8 { Pointer, Keyboard };
    enum class ScrollChildren : u8 { All, Scrolled, Exempt };

    struct FrameContext { SArena* Arena = nullptr; Size32 WindowSize = {}; f32 Scale = 1.0f; };
    struct EventQueue { Event* First = nullptr; Event* Last = nullptr; u32 Count = 0; };
    struct ElementDataPool { const ElementType* Type = nullptr; SPool* Slots = nullptr; ElementDataPool* Next = nullptr; };
    struct TouchState;
    struct PointerTargets { Element* Hover = nullptr; Element* Press = nullptr; Element* Scroll = nullptr; bool TouchActionNone = false; };

    void ResetTouchState(TouchState* touch);

    struct Context
    {
        FrameState* Frame = nullptr;
        Theme::Internal::State* Theme = nullptr;
        Settings::Internal::State* Settings = nullptr;
        Input::Internal::State* Actions = nullptr;

        SArena* Arena = nullptr;
        u32 CurrentFrame = 0;
        PhaseTimings Phases = {};
        Cursor FrameCursor = Cursor::Arrow;
        u64 DoubleClickTimeUs = 0;
        f32 AnimRate = 0.0f;
        u8 FrostEnabled : 1 = false;

        FrameContext* FrameContext = nullptr;
        DragState DragState = {};

        struct
        {
            bool Active = false;
            Point32 Position = {};
            ::Input::DropSummary Summary = {};
            ElementID TargetID = 0;
            u32 TargetKinds = 0;
            ElementID HitID = 0;
            ElementID DroppedID = 0;
            ::Input::DropPayload* Payload = nullptr;
            u32 EventsRead = 0;
        } Drop;
        static constexpr u32 MAX_FRAME_DROPS = 4;
        ::Input::DropPayload* FrameDrops[MAX_FRAME_DROPS] = {};
        u32 FrameDropCount = 0;

        Element* RootElement = nullptr;
        Element* CurrentParent = nullptr;
        Element* CurrentLogicalParent = nullptr;

        static constexpr u32 MAX_FLOATING_DEPTH = 16;
        struct FloatingEntry { Element* Parent; Element* LogicalParent; ElementID FloatingRootID; Layer FloatingLayer; };
        FloatingEntry FloatingStack[MAX_FLOATING_DEPTH] = {};
        u8 FloatingStackDepth = 0;
        ElementID FloatingRootClaimID = 0;
        Layer CurrentFloatingLayer = Layer::Normal;

        static constexpr u32 MAX_STYLE_STACK_DEPTH = 16;
        InheritedStyle StyleStack[MAX_STYLE_STACK_DEPTH] = {};
        u8 StyleStackDepth = 0;
        InheritedStyle CurrentStyle = {};

        struct InternedString { InternedString* Next = nullptr; u64 Hash = 0; const SChar* Text = nullptr; };
        InternedString** Strings = nullptr;
        u32 StringBucketCount = 0;
        u32 StringCount = 0;
        SArena StringArenas[2] = {};
        u8 StringArenaIndex = 0;
        size_t StringBytesAfterCompaction = 0;

        struct { u64 ID = 0; Element* Root = nullptr; } NavRootMemo;
        u64 OwnerThread = 0;
        bool FrameDataActive = false;
        bool FrameComplete = false;

        ElementID KeyboardNavRootID = 0;
        ElementID CancelledNavRootID = 0;
        ElementID PreviousKeyboardNavRootID = 0;
        u8 KeyboardNavRootExplicitlyChanged : 1 = false;
        u8 CancelPressed : 1 = false;
        InputModality CurrentInputModality = InputModality::Pointer;

        struct GestureLatch
        {
            ElementID Active = 0;
            ElementID Handoff = 0;
            bool InMomentum = false;
            void Reset() { Active = 0; Handoff = 0; InMomentum = false; }
        };

        Element* HoverTarget = nullptr;
        ElementID PressTargetID = 0;
        ElementID ScrollTargetID = 0;
        GestureLatch ScrollGesture = {};
        GestureLatch MagnifyGesture = {};
        u8 PointerRoutingValid : 1 = false;
        u32 UnconsumedEventMask = 0;
        u16 FrameModifiers = 0;

        static constexpr u32 MAX_APP_BAR_AREAS = 16;
        Rect32 AppBarControlAreas[MAX_APP_BAR_AREAS] = {};
        u32 AppBarControlAreaCount = 0;
        Rect32 AppBarDragAreas[MAX_APP_BAR_AREAS] = {};
        u32 AppBarDragAreaCount = 0;

        static constexpr u32 MOUSE_BUTTON_COUNT = 3; // Left, Middle, Right
        ElementID ActiveID[MOUSE_BUTTON_COUNT] = {};
        ElementID HotID = 0;
        Point32 MousePosition = {};
        struct MouseEdges { u8 Pressed : 1 = false; u8 Down : 1 = false; };
        MouseEdges Mouse[MOUSE_BUTTON_COUNT] = {};

        void ResetGestures() { ScrollGesture.Reset(); MagnifyGesture.Reset(); }

        TouchState* Touch = nullptr;
        u8 HoverSuppressed : 1 = false;

        void ResetPointerInput()
        {
            for (ElementID& active : ActiveID) active = 0;
            for (MouseEdges& edges : Mouse) edges = {};
            ResetGestures();
            ResetTouchState(Touch);
            HoverSuppressed = false;
        }

        static constexpr u32 PRESS_HISTORY_DEPTH = 3;
        ElementID PressIDHistory[MOUSE_BUTTON_COUNT][PRESS_HISTORY_DEPTH] = {};
        u64 PressTimestampHistory[MOUSE_BUTTON_COUNT][PRESS_HISTORY_DEPTH] = {};
        Point32 PressPositionHistory[MOUSE_BUTTON_COUNT][PRESS_HISTORY_DEPTH] = {};

        EventQueue Events = {};
        static constexpr u32 MAX_DEFERRED_EVENTS = 256;
        Event DeferredEvents[MAX_DEFERRED_EVENTS] = {};
        u32 DeferredEventCount = 0;
        u32 BuiltThisFrame = 0;
        static constexpr u32 MAX_ACTIVE_NAV_ROOTS = 64;
        u64 ActiveNavRoots[MAX_ACTIVE_NAV_ROOTS] = {};
        u32 ActiveNavRootCount = 0;
        u8 ActiveNavRootsOverflowed : 1 = false;
        static constexpr u32 MAX_SUSPENDED_FOCUS = 16;
        struct SuspendedFocus { u64 RootID; u64 TargetID; KeyboardFocusState State; };
        SuspendedFocus SuspendedFocuses[MAX_SUSPENDED_FOCUS] = {};
        u32 SuspendedFocusCount = 0;
        SSparseSet<Element> ElementPool;
        ElementDataPool* DataPools = nullptr;
    };

    extern Context* g_Context;

    S_FORCEINLINE ElementID LiveID(ElementID id)
    {
        if (!id.Value) return id;
        Element* el = SSparseSet_Find(&g_Context->ElementPool, id.Value);
        return { id.Value, el ? el->ID.Text : nullptr };
    }

    S_FORCEINLINE bool DefersScrollExemptChildren(const Element* el) { return el->Internal.Scrollable && el->HasScrollExemptChild; }

    template <bool Reverse, typename Func> S_FORCEINLINE bool ForEachChildInPaintOrder(Element* element, ScrollChildren which, Func&& visit)
    {
        auto walk = [&](i32 layer) -> bool
        {
            for (Element* child = Reverse ? LastChildOf(element) : FirstChildOf(element); child;
                 child = Reverse ? PrevSiblingOf(child) : NextSiblingOf(child))
            {
                if (layer >= 0 && (i32)child->Style.Layer != layer) continue;
                if (which != ScrollChildren::All && (child->Layout.IgnoresParentScroll != 0) != (which == ScrollChildren::Exempt)) continue;
                if (!visit(child)) return false;
            }
            return true;
        };

        const u8 mask = element->ChildLayerMask;
        if ((mask & (mask - 1)) == 0) return walk(-1);
        for (i32 i = 0; i < (i32)Layer::Count; i++)
        {
            const i32 layer = Reverse ? (i32)Layer::Count - 1 - i : i;
            if ((mask & (1u << layer)) && !walk(layer)) return false;
        }
        return true;
    }

    S_FORCEINLINE Rect32 WindowRect(const Element* el, Rect32 rect)
    {
        const ScrollOffset s = el->Geometry.CumulativeScrollTransform;
        return TransformRect(rect, ScrollOffset{ -s.TranslateX, -s.TranslateY });
    }

    S_FORCEINLINE Rect32 HitRect(const Element* el)
    {
        return WindowRect(el, RectIntersection(el->Geometry.BorderRect, el->Geometry.ClipRect));
    }

    void ResetFrameInput();
    void RouteFrameInput();
    void ApplyKeyboardScroll();
    void PruneKeyboardNavFocus();
    void RetireElementInput(ElementID id);
    PointerTargets FindPointerTargets(Point32 position);
    bool CanElementScrollAxis(const Element* el, f32 dx, f32 dy, bool* outCanX = nullptr, bool* outCanY = nullptr);
    void InsertLogicalEventBefore(Event* before, const Event& evt);
    TouchState* CreateTouchState(SArena* arena);
    void ResolveTouchEvents();
    ElementID UpdateDropTarget(bool syncElementState);
    Element* ResolveParentKeyboardNavRoot(Element* element);
    Element* ResolveKeyboardFocusTarget();
    void ClearKeyboardFocusTarget(Element* root);
    bool RestoreSuspendedKeyboardFocus(Element* root, bool requireCurrentFrame);
}
