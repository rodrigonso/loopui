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

    struct StringTable
    {
        struct Entry { Entry* Next = nullptr; u64 Hash = 0; const SChar* Text = nullptr; };
        Entry** Buckets = nullptr;
        u32 BucketCount = 0;
        u32 Count = 0;
        SArena Arenas[2] = {};
        u8 ArenaIndex = 0;
        size_t BytesAfterCompaction = 0;
    };

    struct FloatingState
    {
        static constexpr u32 MAX_DEPTH = 16;
        struct Entry { Element* Parent; Element* LogicalParent; ElementID FloatingRootID; Layer FloatingLayer; };
        Entry Stack[MAX_DEPTH] = {};
        u8 Depth = 0;
        ElementID RootClaimID = 0;
        Layer CurrentLayer = Layer::Normal;

        void Reset()
        {
            Depth = 0;
            RootClaimID = 0;
            CurrentLayer = Layer::Normal;
        }
    };

    struct StyleState
    {
        static constexpr u32 MAX_DEPTH = 16;
        InheritedStyle Stack[MAX_DEPTH] = {};
        u8 Depth = 0;
        InheritedStyle Current = {};

        void Reset()
        {
            Depth = 0;
            Current = {};
        }
    };

    struct AppBarState
    {
        static constexpr u32 MAX_AREAS = 16;
        Rect32 ControlAreas[MAX_AREAS] = {};
        u32 ControlCount = 0;
        Rect32 DragAreas[MAX_AREAS] = {};
        u32 DragCount = 0;

        void Reset() { ControlCount = DragCount = 0; }
    };

    struct DropContext
    {
        static constexpr u32 MAX_FRAME_DROPS = 4;
        bool Active = false;
        Point32 Position = {};
        ::Input::DropSummary Summary = {};
        ElementID TargetID = 0;
        u32 TargetKinds = 0;
        ElementID HitID = 0;
        ElementID DroppedID = 0;
        ::Input::DropPayload* Payload = nullptr;
        u32 EventsRead = 0;
        ::Input::DropPayload* FrameDrops[MAX_FRAME_DROPS] = {};
        u32 FrameDropCount = 0;
    };

    struct KeyboardNavState
    {
        static constexpr u32 MAX_ACTIVE_ROOTS = 64;
        static constexpr u32 MAX_SUSPENDED_FOCUS = 16;
        struct SuspendedFocus { u64 RootID; u64 TargetID; KeyboardFocusState State; };

        ElementID RootID = 0;
        ElementID CancelledRootID = 0;
        ElementID PreviousRootID = 0;
        u8 RootExplicitlyChanged : 1 = false;
        u8 CancelPressed : 1 = false;
        struct { u64 ID = 0; Element* Root = nullptr; } RootMemo;
        u64 ActiveRoots[MAX_ACTIVE_ROOTS] = {};
        u32 ActiveRootCount = 0;
        u8 ActiveRootsOverflowed : 1 = false;
        SuspendedFocus SuspendedFocuses[MAX_SUSPENDED_FOCUS] = {};
        u32 SuspendedFocusCount = 0;
    };

    struct PointerState
    {
        static constexpr u32 MOUSE_BUTTON_COUNT = 3; // Left, Middle, Right
        static constexpr u32 PRESS_HISTORY_DEPTH = 3;
        static constexpr u32 MAX_DEFERRED_EVENTS = 256;

        struct GestureLatch
        {
            ElementID Active = 0;
            ElementID Handoff = 0;
            bool InMomentum = false;
            void Reset() { Active = 0; Handoff = 0; InMomentum = false; }
        };
        struct MouseEdges { u8 Pressed : 1 = false; u8 Down : 1 = false; };

        Element* HoverTarget = nullptr;
        ElementID PressTargetID = 0;
        ElementID ScrollTargetID = 0;
        GestureLatch ScrollGesture = {};
        GestureLatch MagnifyGesture = {};
        u8 RoutingValid : 1 = false;
        u8 HoverSuppressed : 1 = false;

        ElementID ActiveID[MOUSE_BUTTON_COUNT] = {};
        ElementID HotID = 0;
        Point32 Position = {};
        MouseEdges Mouse[MOUSE_BUTTON_COUNT] = {};
        TouchState* Touch = nullptr;

        ElementID PressIDHistory[MOUSE_BUTTON_COUNT][PRESS_HISTORY_DEPTH] = {};
        u64 PressTimestampHistory[MOUSE_BUTTON_COUNT][PRESS_HISTORY_DEPTH] = {};
        Point32 PressPositionHistory[MOUSE_BUTTON_COUNT][PRESS_HISTORY_DEPTH] = {};

        DragState Drag = {};
        InputModality Modality = InputModality::Pointer;
        u64 DoubleClickTimeUs = 0;
        u32 UnconsumedEventMask = 0;
        u16 FrameModifiers = 0;

        EventQueue Events = {};
        Event DeferredEvents[MAX_DEFERRED_EVENTS] = {};
        u32 DeferredEventCount = 0;

        void ResetGestures() { ScrollGesture.Reset(); MagnifyGesture.Reset(); }

        void ResetPointer()
        {
            for (ElementID& active : ActiveID) active = 0;
            for (MouseEdges& edges : Mouse) edges = {};
            ResetGestures();
            ResetTouchState(Touch);
            HoverSuppressed = false;
        }
    };

    struct Context
    {
        FrameState* Frame = nullptr;
        Theme::Internal::State* Theme = nullptr;
        Settings::Internal::State* Settings = nullptr;
        Input::Internal::State* Actions = nullptr;

        SArena* Arena = nullptr;
        FrameContext* FrameContext = nullptr;
        u64 OwnerThread = 0;
        u32 CurrentFrame = 0;
        u32 BuiltThisFrame = 0;
        bool FrameDataActive = false;
        bool FrameComplete = false;
        PhaseTimings Phases = {};
        Cursor FrameCursor = Cursor::Arrow;
        f32 AnimRate = 0.0f;
        u8 FrostEnabled : 1 = false;

        Element* RootElement = nullptr;
        Element* CurrentParent = nullptr;
        Element* CurrentLogicalParent = nullptr;
        SSparseSet<Element> ElementPool;
        ElementDataPool* DataPools = nullptr;

        StringTable Strings = {};
        FloatingState Floating = {};
        StyleState Styles = {};
        AppBarState AppBar = {};
        DropContext Drop = {};
        KeyboardNavState Nav = {};
        PointerState Input = {};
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

    void InitInput(SArena* permanentArena);
    void DestroyInput(Context* ctx);
    void BeginFrameInput(u32 doubleClickTimeMs);
    void BeginBuildInput();
    void SyncElementInput(Element* element);
    void FinishBuildInput();
    void UpdatePostLayoutDrop();
    Element* ResolveKeyboardFocusOverlayTarget();
    void PruneKeyboardNavFocus();
    void RetireElementInput(ElementID id);
    PointerTargets FindPointerTargets(Point32 position);
    bool CanElementScrollAxis(const Element* el, f32 dx, f32 dy, bool* outCanX = nullptr, bool* outCanY = nullptr);
    void InsertLogicalEventBefore(Event* before, const Event& evt);
    TouchState* CreateTouchState(SArena* arena);
    void ResolveTouchEvents();
}
