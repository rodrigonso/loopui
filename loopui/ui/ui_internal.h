#pragma once

#include "loopui/core/types/sarray.h"
#include "loopui/core/types/spool.h"
#include "loopui/core/types/ssparseset.h"
#include "loopui/platform/windowing/windowing_internal.h"
#include "loopui/renderer/types_internal.h"
#include "loopui/ui/frame_internal.h"
#include "loopui/ui/input/actions_internal.h"
#include "loopui/ui/materials_internal.h"
#include "loopui/ui/settings_internal.h"
#include "loopui/ui/theme_internal.h"
#include "loopui/ui/ui.h"

namespace UI::Internal
{
    struct Context;

    Context* Create(SArena* permanentArena, SArena* frameArena,
        const Environment& initialEnv = {}, const HostCallbacks& host = {});
    void Destroy(Context* context);
    void Bind(Context* context);
    void CompleteInitialization();
    void ShutdownProcess();
    void RegisterTextCleanup(void (*onFrameEnd)(), void (*onShutdown)());
    void PrepareFrame(bool systemAppearanceChanged);
    void BeginFrame(Physical::Size windowSize, f32 scale, u32 doubleClickTimeMs);
    void Build();
    void EndFrame();
    void EndFrameData();
    void PushEvent(const ::Input::Event& evt);
    void PushEvent(const Event& evt);
    bool ConsumeActionEvent(Input::ActionHandle handle);
    Cursor GetFrameCursor();
    void SetElementCursor(Element& element, Cursor cursor);
    bool IsFrameRendering();
    bool IsFrameDataActive();
    void DeferFrameCleanup(void (*fn)(void*), void* ctx);
    void DeferArenaRelease(SArena*& arena);
    void ApplyFocusedBorder(Element& element, bool active);
    Renderer::ShaderContext ShaderInputs(Renderer::Shader shader, const Element* element);
    void DrawElementShader(const Element* element, Renderer::Shader shader, Renderer::Internal::BackdropScope* backdrop = nullptr);
    Theme::ElevationShadow EffectiveShadow(const ElementStyle& style, Physical::Rect rect);

    struct SnapshotField
    {
        const Json::Value* Actual;
        const Json::Value* Default;

        const Json::Value* Value() const { return Actual ? Actual : Default; }
        SnapshotField Child(const SChar* key) const { return { Json::Get(Actual, key), Json::Get(Default, key) }; }
    };

    SnapshotField SnapshotData(const FrameSnapshot& snapshot, const Json::Value* element);

    struct StatePoolDesc
    {
        const char* Name = nullptr;
        u32 SlotSize = 0;
        u32 SlotAlignment = 0;
        void (*Destroy)(void*) = nullptr;
    };

    struct StatePoolNode
    {
        const StatePoolDesc* Desc = nullptr;
        SPool* Slots = nullptr;
        u32 PendingFrees = 0;
        StatePoolNode* Next = nullptr;
    };

    struct PoolStats
    {
        const SChar* Name = nullptr;
        const SChar* Kind = nullptr;
        u32 Live = 0;
        u64 Committed = 0;
    };

    struct MemorySnapshot
    {
        u32 StateLive = 0;
        PoolStats* Pools = nullptr;
        u32 PoolCount = 0;
    };

    void* AllocState(const StatePoolDesc& desc);
    void FreeState(const StatePoolDesc& desc, void* ptr);
    MemorySnapshot SnapshotMemory(SArena* arena);
    void CheckOrphanStatePoolLeaks();

    struct DeferredCleanup
    {
        void (*Fn)(void*) = nullptr;
        void* Ctx = nullptr;
        DeferredCleanup* Next = nullptr;
    };

    void CheckBalanced(const SChar* builder);
    Windowing::AppBarLayout GetAppBarLayout();
    struct DropAnswer
    {
        u32 AcceptedKinds = 0;
        u32 EventsRead = 0;
    };
    DropAnswer GetDropAnswer();

    enum class InputModality : u8 { Pointer, Keyboard };
    enum class ScrollChildren : u8 { All, Scrolled, Exempt };

    struct FrameContext
    {
        SArena* Arena = nullptr;
        Physical::Size WindowSize = {};
        f32 Scale = 1.0f;
        SArray<Renderer::Shader> Backdrops = {};
        Renderer::Internal::BackdropFrame BackdropFrame = {};
    };
    struct EventQueue { Event* First = nullptr; Event* Last = nullptr; u32 Count = 0; };
    struct ElementDataPool { const ElementType* Type = nullptr; SPool* Slots = nullptr; ElementDataPool* Next = nullptr; };
    struct TouchState;

    struct StringTable
    {
        struct Entry { Entry* Next = nullptr; u64 Hash = 0; const SChar* Text = nullptr; };
        Entry** Buckets = nullptr;
        u32 BucketCount = 0;
        u32 Count = 0;
        SArena* Arenas[2] = {};
        u8 ArenaIndex = 0;
        size_t BytesAfterCompaction = 0;
    };

    struct FloatingState
    {
        static constexpr u32 MAX_DEPTH = 16;
        struct Entry { Element* Parent; Element* LogicalParent; ElementID FloatingRootID; Layer FloatingLayer; u32 CursorDepth; bool AwaitingRootClaim; };
        Entry Stack[MAX_DEPTH] = {};
        u8 Depth = 0;
        ElementID RootClaimID = {};
        bool AwaitingRootClaim = false;
        Layer CurrentLayer = Layer::Normal;

        void Reset()
        {
            Depth = 0;
            RootClaimID = {};
            AwaitingRootClaim = false;
            CurrentLayer = Layer::Normal;
        }
    };

    struct ChildCursorState
    {
        static constexpr u32 MAX_DEPTH = 64;
        Element* Next[MAX_DEPTH] = {};
        u32 Depth = 0;
        Element* PendingParent = nullptr;
        Element* PendingFirst = nullptr;

        void Reset()
        {
            Depth = 0;
            PendingParent = PendingFirst = nullptr;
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
        const Element* PlatformControlsBar = nullptr;
        Opt<u16> PlatformControlsInset = {};
        Physical::Rect ControlAreas[Windowing::AppBarLayout::MaxAreas] = {};
        u32 ControlCount = 0;
        Physical::Rect DragAreas[Windowing::AppBarLayout::MaxAreas] = {};
        u32 DragCount = 0;

        void Reset()
        {
            PlatformControlsBar = nullptr;
            PlatformControlsInset = {};
            ControlCount = DragCount = 0;
        }
    };

    struct DropContext
    {
        static constexpr u32 MAX_FRAME_DROPS = 4;
        bool Active = false;
        Physical::Point Position = {};
        ::Input::DropSummary Summary = {};
        ElementID TargetID = {};
        u32 TargetKinds = 0;
        ElementID HitID = {};
        ElementID DroppedID = {};
        ::Input::DropPayload* Payload = nullptr;
        u32 EventsRead = 0;
        ::Input::DropPayload* FrameDrops[MAX_FRAME_DROPS] = {};
        u32 FrameDropCount = 0;
    };

    struct KeyboardNavState
    {
        static constexpr u32 MAX_SCOPES = 16;

        struct FocusScope
        {
            ElementID ScopeID = {};
            KeyboardFocusInfo Focus = {};
            FocusScopeOptions Options = {};
            u8 Initialized : 1 = false;
        };

        FocusScope Scopes[MAX_SCOPES + 1] = {};
        u32 Depth = 0;
        FocusScope& Current() { return Scopes[Depth]; }

        u8 CancelPressed : 1 = false;
        u8 SpaceScrolls : 1 = false;
        ElementID CancelledScopeID = {};

        Event* Boundary = nullptr;
        SArray<::Input::Event> DeferredEvents = {};
    };

    struct PointerDrag
    {
        enum class Phase : u8 { Idle, Pressed, Dragging, Released, Cancelled };
        ElementID SourceID = {};
        Physical::Point PressPosition = {}, Position = {};
        f32 StartValue = 0;
        Phase State = Phase::Idle;
        bool Threshold = false;

        bool Started = false;
        Event* PressEvent = nullptr;
        DragSample* Samples = nullptr;
        PointerDrag* Earlier = nullptr;

        bool Held() const { return State == Phase::Pressed || State == Phase::Dragging; }
        bool Ended() const { return State == Phase::Released || State == Phase::Cancelled; }
        void BeginFrame()
        {
            if (Ended()) *this = {};
            Started = false;
            PressEvent = nullptr;
            Samples = nullptr;
            Earlier = nullptr;
        }
    };

    struct PointerState
    {
        static constexpr u32 MOUSE_BUTTON_COUNT = 3;
        static constexpr u32 PRESS_HISTORY_DEPTH = 3;

        struct GestureLatch
        {
            ElementID Active = {};
            ElementID Handoff = {};
            bool InMomentum = false;
            void Reset() { Active = {}; Handoff = {}; InMomentum = false; }
        };
        struct MouseEdges
        {
            u8 Pressed : 1 = false;
            u8 Clicked : 1 = false;
            u8 Down : 1 = false;
        };

        Element* HoverTarget = nullptr;
        ElementID PressTargetID = {};
        ElementID ScrollTargetID = {};
        GestureLatch ScrollGesture = {};
        GestureLatch MagnifyGesture = {};
        u8 RoutingValid : 1 = false;
        u8 HoverSuppressed : 1 = false;

        ElementID ActiveID[MOUSE_BUTTON_COUNT] = {};
        ElementID HotID = {};
        Physical::Point Position = {};
        MouseEdges Mouse[MOUSE_BUTTON_COUNT] = {};
        TouchState* Touch = nullptr;

        ElementID PressIDHistory[MOUSE_BUTTON_COUNT][PRESS_HISTORY_DEPTH] = {};
        u64 PressTimestampHistory[MOUSE_BUTTON_COUNT][PRESS_HISTORY_DEPTH] = {};
        Physical::Point PressPositionHistory[MOUSE_BUTTON_COUNT][PRESS_HISTORY_DEPTH] = {};

        PointerDrag Drag = {};
        InputModality Modality = InputModality::Pointer;
        u64 DoubleClickTimeUs = 0;
        u32 UnconsumedEventMask = 0;
        u16 FrameModifiers = 0;

        EventQueue Events = {};

        void ResetGestures() { ScrollGesture.Reset(); MagnifyGesture.Reset(); }
    };

    using ScrollRectFn = bool (*)(void* context, Physical::Rect rectInContent, ScrollAlignment alignment, Physical::Point* scrolled);
    struct ScrollRectHandler
    {
        ElementID ID = {};
        ScrollRectFn Fn = nullptr;
        void* Context = nullptr;
    };

    struct Context
    {
        FrameState* Frame = nullptr;
        Theme::Internal::State* Theme = nullptr;
        Settings::Internal::State* Settings = nullptr;
        Input::Internal::State* Actions = nullptr;
        Materials::Internal::Presets Presets = {};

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

        Element* RootElement = nullptr;
        Element* CurrentParent = nullptr;
        Element* CurrentLogicalParent = nullptr;
        Element* RenderingElement = nullptr;
        SSparseSet<Element> ElementPool;
        SArray<ScrollRectHandler> ScrollHandlers = {};
        ElementDataPool* DataPools = nullptr;
        StatePoolNode* StatePools = nullptr;
        DeferredCleanup* DeferredCleanups = nullptr;
        DeferredCleanup* DeferredCleanupsTail = nullptr;

        StringTable Strings = {};
        FloatingState Floating = {};
        const void* OverlayScope = nullptr;
        ChildCursorState ChildCursor = {};
        StyleState Styles = {};
        AppBarState AppBar = {};
        DropContext Drop = {};
        KeyboardNavState Nav = {};
        PointerState Input = {};
    };

    extern Context* g_Context;

    S_FORCEINLINE bool DefersScrollExemptChildren(const Element* el) { return el->Internal.Scrollable && el->HasScrollExemptChild; }

    S_FORCEINLINE bool IsPointerTarget(const Element* el)
    {
        const auto& b = el->Behavior;
        return b.MouseClickable || b.Hoverable || b.Draggable || b.Droppable || el->Internal.Scrollable;
    }

    S_FORCEINLINE bool ParticipatesInPointerRouting(const Element* el)
    {
        return IsPointerTarget(el) || el->Behavior.TouchActionNone;
    }

    S_FORCEINLINE bool MayRouteToChildren(const Element* el)
    {
        if (!el->Hierarchy.First || !el->MayHavePointerDescendants) return false;
        return !el->Internal.ClipChildren || el->Internal.Visible || el->HasTransformedClip || !el->Geometry.CumulativeVisualTransform.IsIdentity();
    }

    S_FORCEINLINE bool SubtreeParticipatesInPointerRouting(const Element* el)
    {
        return ParticipatesInPointerRouting(el) || MayRouteToChildren(el);
    }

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

    bool HitTest(const Element* el, Physical::Point position, Physical::Point* local = nullptr);

    S_FORCEINLINE Physical::Rect WindowRect(const Element* el, Physical::Rect rect)
    {
        const Physical::Offset s = el->Geometry.CumulativeScrollTransform;
        return TransformRect(rect, -s);
    }

    S_FORCEINLINE Physical::Rect HitRect(const Element* el)
    {
        return WindowRect(el, RectIntersection(el->Geometry.BorderRect, el->Geometry.ClipRect));
    }

    inline f32 RevealScrollOffset(f32 current, f32 start, f32 end, f32 viewSize, ScrollAlignment alignment)
    {
        if (alignment == ScrollAlignment::Start) return start;
        if (alignment == ScrollAlignment::End) return end - viewSize;
        if (alignment == ScrollAlignment::Center) return start - (viewSize - (end - start)) * 0.5f;
        if (start < current || end - start > viewSize) return start;
        if (end > current + viewSize) return end - viewSize;
        return current;
    }
    void RegisterScrollRectHandler(ElementID id, ScrollRectFn fn, void* context);
    void UnregisterScrollRectHandler(ElementID id);
    bool ScrollRectIntoView(ElementID id, Physical::Rect rect, ScrollAlignment alignment = ScrollAlignment::Nearest, ElementID outermost = {});

    void InitInput(SArena* permanentArena);
    void DestroyInput(Context* ctx);
    void BeginFrameInput(u32 doubleClickTimeMs);
    void ResolveKeyEvents();
    ElementID CurrentFrameElementID();
    void BeginBuildInput();
    void SyncElementInput(Element* element);
    void FinishBuildInput();

    Element* KeyScrollTarget(const Element* scroller = nullptr);
    struct ScrollKey
    {
        f32 X = 0.0f;
        f32 Y = 0.0f;
        i8 Edge = 0;
    };
    bool ResolveScrollKey(const Event& event, f32 viewportHeight, ScrollKey* key);
    f32 DragScrollStep(i32 start, i32 end, i32 pointer, i32 edge, u16 speed);
    void UpdatePostLayoutDrop();
    void SetInputModality(InputModality modality);
    ElementID PointerOrigin(::Input::PointerButton button);
    ElementID ClickedElement(::Input::PointerButton button);
    KeyboardFocusState FocusOnPress(Element* element);
    void ProcessKeyboardNavFocus();
    Element* ArrowFocusTarget(const Event& event);
    void MoveArrowFocus();
    void RetireElementFocus(ElementID id);
    Element* ResolveKeyboardFocusOverlayTarget();
    void PruneKeyboardNavFocus();
    void RetireElementInput(ElementID id);
}
