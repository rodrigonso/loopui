#include "loopui/pch.h"
#include "loopui/core/types/spool.h"
#include "loopui/ui/components/text/text_internal.h"
#include "loopui/core/perf.h"
#include "loopui/core/time.h"
#include "loopui/ui/settings.h"
#include "loopui/ui/debug_overlay.h"
#include "loopui/runtime/runtime.h"
#include "loopui/runtime/settings.h"
#include "loopui/ui/ui.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/input/actions_internal.h"
#include "loopui/ui/input/builtin_actions.h"
#include "loopui/ui/input/router.h"
#include "loopui/platform/icons/icons_internal.h"
#include "loopui/platform/input/drop_internal.h"

namespace UI
{
    namespace
    {
        using Context = Internal::Context;
        Context* g_Context = nullptr;

        enum class InputModality : u8 { Pointer, Keyboard };
        enum class ScrollChildren : u8 { All, Scrolled, Exempt };

        struct FrameContext { SArena* Arena = nullptr; Size32 WindowSize = {}; f32 Scale = 1.0f; };
        struct EventQueue { Event* First = nullptr; Event* Last = nullptr; u32 Count = 0; };
        struct ElementDataPool { const ElementType* Type = nullptr; SPool* Slots = nullptr; ElementDataPool* Next = nullptr; };

        void SetInputModality(InputModality modality);
    }

    struct Internal::Context
    {
        Theme::Internal::State* Theme = nullptr;
        Settings::Internal::State* Settings = nullptr;
        Input::Internal::State* Actions = nullptr;
        DebugOverlay::State* Overlay = nullptr;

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

        static constexpr u32 MAX_KEYBOARD_CAPTURE_DEPTH = 8;
        Input::KeyboardCapture KeyboardCaptureStack[MAX_KEYBOARD_CAPTURE_DEPTH] = {};
        u8 KeyboardCaptureDepth = 0;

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

        Element* HoverTarget = nullptr;
        ElementID PressTargetID = 0;
        ElementID ScrollTargetID = 0;
        u8 PointerRoutingValid : 1 = false;
        u32 UnconsumedEventMask = 0;
        u16 FrameModifiers = 0;

        static constexpr u32 MAX_APP_BAR_AREAS = 16;
        Rect32 AppBarControlAreas[MAX_APP_BAR_AREAS] = {};
        u32 AppBarControlAreaCount = 0;
        Rect32 AppBarDragAreas[MAX_APP_BAR_AREAS] = {};
        u32 AppBarDragAreaCount = 0;

        static constexpr u32 MOUSE_BUTTON_COUNT = (u32)MouseButton::COUNT;
        ElementID ActiveID[MOUSE_BUTTON_COUNT] = {};
        ElementID HotID = 0;
        Point32 MousePosition = {};
        struct MouseEdges { u8 Pressed : 1 = false; u8 Down : 1 = false; };
        MouseEdges Mouse[MOUSE_BUTTON_COUNT] = {};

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

    namespace
    {
        constexpr u32 c_initialStringBuckets = 1024;
        constexpr size_t c_internCompactionFloor = 256u * 1024u;

        S_FORCEINLINE bool IsPointerButton(::Input::PointerButton b)
        {
            return b == ::Input::PointerButton::Left || b == ::Input::PointerButton::Middle || b == ::Input::PointerButton::Right;
        }

        S_FORCEINLINE MouseButton MouseButtonFromPointer(::Input::PointerButton b)
        {
            return b == ::Input::PointerButton::Middle ? MouseButton::Middle
                 : (b == ::Input::PointerButton::Right ? MouseButton::Right : MouseButton::Left);
        }

        void SetInputModality(InputModality modality)
        {
            if (g_Context->CurrentInputModality == modality) return;
            g_Context->CurrentInputModality = modality;
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        }

        S_FORCEINLINE bool TakeRootNavAction(Input::ActionHandle action, bool requireUnmodified = true)
        {
            constexpr u16 c_blocking = ::Input::Modifier::Control | ::Input::Modifier::Alt | ::Input::Modifier::Super;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind != EventKind::Action || evt->Action != action) continue;
                if (requireUnmodified && ((evt->Modifiers & ~evt->ConsumedModifiers) & c_blocking) != 0) continue;
                SetInputModality(InputModality::Keyboard);
                ConsumeEvent(evt);
                return true;
            }
            return false;
        }

        S_FORCEINLINE bool HasRootNavAction(Input::ActionHandle action)
        {
            for (Event* evt = nullptr; NextEvent(&evt);)
                if (evt->Kind == EventKind::Action && evt->Action == action) return true;
            return false;
        }

        S_FORCEINLINE bool IsKeyboardNavCandidate(Element* el, Element* scope)
        {
            return el != scope && el->Behavior.KeyboardFocusable && el->State.LastFrameUsed + 1 >= GetCurrentFrame();
        }

        S_FORCEINLINE bool IsNestedKeyboardNavRoot(Element* el, Element* scope) { return el != scope && el->Behavior.IsOpaqueKeyboardNavRoot(); }

        Element* FindFirstKeyboardFocusCandidate(Element* root)
        {
            for (Element* child = FirstChildOf(root); child; child = NextSiblingOf(child))
            {
                if (IsKeyboardNavCandidate(child, root)) return child;
                if (child->Behavior.IsOpaqueKeyboardNavRoot()) continue;
                if (Element* d = FindFirstKeyboardFocusCandidate(child)) return d;
            }
            return nullptr;
        }

        ElementDataPool* FindDataPool(const ElementType& type)
        {
            for (auto* pool = g_Context->DataPools; pool; pool = pool->Next)
                if (pool->Type == &type) return pool;
            return nullptr;
        }

        void* AllocateElementData(const ElementType& type)
        {
            if (type.DataSize == 0) return nullptr;
            auto* pool = FindDataPool(type);
            if (!pool)
            {
                pool = SArena_Push<ElementDataPool>(g_Context->Arena);
                *pool = { &type, SPool_Create({ .Name = "element data", .SlotSize = type.DataSize, .SlotAlignment = type.DataAlignment }),
                    g_Context->DataPools };
                g_Context->DataPools = pool;
            }
            void* data = SPool_Alloc(pool->Slots);
            type.Initialize(data);
            return data;
        }

        void ReleaseElementData(Element& element)
        {
            if (!element.Data) return;
            auto* pool = FindDataPool(*element.Type);
            S_FAIL_IF(!pool, S("Element data pool is missing"));
            element.Type->Release(element.Data);
            SPool_Free(pool->Slots, element.Data);
            element.Data = nullptr;
        }

        constexpr u64 HashString(const SChar* str, u64 seed = 14695981039346656037ull)
        {
            u64 hash = seed;
            while (*str) { hash ^= (u64)(*str++); hash *= 1099511628211ull; }
            return hash;
        }

        constexpr u64 HashCombine(u64 seed, u64 value)
        {
            u64 mixed = seed ^ (value + 0x9e3779b97f4a7c15ull + (seed << 12) + (seed >> 4));
            mixed ^= mixed >> 30;
            mixed *= 0xbf58476d1ce4e5b9ull;
            mixed ^= mixed >> 27;
            mixed *= 0x94d049bb133111ebull;
            mixed ^= mixed >> 31;
            return mixed;
        }

        SArena* StringArena(Context* ctx) { return &ctx->StringArenas[ctx->StringArenaIndex]; }

        void ResizeStringBuckets(Context* ctx, u32 bucketCount)
        {
            auto** buckets = SArena_PushArray<Context::InternedString*>(StringArena(ctx), bucketCount);
            for (u32 i = 0; i < ctx->StringBucketCount; i++)
            {
                for (auto* entry = ctx->Strings[i]; entry;)
                {
                    auto* next = entry->Next;
                    auto** bucket = &buckets[entry->Hash & (bucketCount - 1)];
                    entry->Next = *bucket;
                    *bucket = entry;
                    entry = next;
                }
            }
            ctx->Strings = buckets;
            ctx->StringBucketCount = bucketCount;
        }

        const SChar* InternString(const SChar* text, u64 hash)
        {
            Context* ctx = g_Context;
            for (auto* entry = ctx->Strings[hash & (ctx->StringBucketCount - 1)]; entry; entry = entry->Next)
                if (entry->Hash == hash && SStr_Compare(entry->Text, text) == 0) return entry->Text;

            if (ctx->StringCount >= ctx->StringBucketCount) ResizeStringBuckets(ctx, ctx->StringBucketCount * 2);

            SArena* arena = StringArena(ctx);
            auto* entry = SArena_PushStruct(arena, Context::InternedString);
            const u32 length = SStr_Length(text);
            SChar* copy = (SChar*)SArena_Alloc(arena, (size_t)(length + 1) * sizeof(SChar), alignof(SChar));
            SStr_CopyCounted(copy, length + 1, text, length);
            auto** bucket = &ctx->Strings[hash & (ctx->StringBucketCount - 1)];
            *entry = { *bucket, hash, copy };
            *bucket = entry;
            ctx->StringCount++;
            return copy;
        }

        void CompactInternedStrings()
        {
            Context* ctx = g_Context;
            SArena* previous = StringArena(ctx);
            if (previous->Used < c_internCompactionFloor || previous->Used < ctx->StringBytesAfterCompaction * 2) return;

            ctx->StringArenaIndex ^= 1;
            SArena_Reset(StringArena(ctx));
            u32 bucketCount = c_initialStringBuckets;
            while (bucketCount < SSparseSet_Count(&ctx->ElementPool)) bucketCount *= 2;
            ctx->StringBucketCount = 0;
            ctx->StringCount = 0;
            ResizeStringBuckets(ctx, bucketCount);
            SSparseSet_ForEach(&ctx->ElementPool, [](u64, Element& element)
            {
                if (element.ID.Text) element.ID.Text = InternString(element.ID.Text, HashString(element.ID.Text));
            });
            SArena_ResetAndDecommit(previous);
            ctx->StringBytesAfterCompaction = StringArena(ctx)->Used;
        }

        ElementID LiveID(ElementID id)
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

        template <typename Func> S_FORCEINLINE bool VisitPaintChildren(Element* element, Func&& visit)
        {
            const bool scrollable = element->Internal.Scrollable;
            const bool deferExempt = DefersScrollExemptChildren(element);
            if (scrollable) Renderer::PushMatrix(Matrix3x2::Translation(-(f32)element->Scroll.Transform.TranslateX, -(f32)element->Scroll.Transform.TranslateY));
            const bool cont = ForEachChildInPaintOrder<false>(element, deferExempt ? ScrollChildren::Scrolled : ScrollChildren::All, visit);
            if (scrollable) Renderer::PopMatrix();
            if (deferExempt && cont) return ForEachChildInPaintOrder<false>(element, ScrollChildren::Exempt, visit);
            return cont;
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

        template <typename Func> bool TraverseHitOrder(Element* root, Point32 position, Func&& visitor, u16 depth = 0)
        {
            if (!root) return true;
            const bool insideChildren = !root->Internal.ClipChildren
                || PointInRect(position, WindowRect(root, RectIntersection(root->Geometry.PaddingRect, root->Geometry.ClipRect)));
            if (insideChildren)
            {
                auto descend = [&](Element* child) { return TraverseHitOrder(child, position, visitor, (u16)(depth + 1)); };
                if (DefersScrollExemptChildren(root))
                {
                    if (!ForEachChildInPaintOrder<true>(root, ScrollChildren::Exempt, descend)) return false;
                    if (!ForEachChildInPaintOrder<true>(root, ScrollChildren::Scrolled, descend)) return false;
                }
                else if (!ForEachChildInPaintOrder<true>(root, ScrollChildren::All, descend)) return false;
            }
            return visitor(root, depth);
        }

        bool IsHoverInputAllowed(const Element* element)
        {
            if (!element) return false;
            if (!g_Context->PointerRoutingValid) return element->State.FloatingRootID == 0;
            for (u8 button = 0; button < Context::MOUSE_BUTTON_COUNT; button++)
            {
                const ElementID id = g_Context->ActiveID[button];
                if (!id.IsValid()) continue;
                if (Element* active = SSparseSet_Find(&g_Context->ElementPool, id.Value))
                    if (element->State.FloatingRootID == active->State.FloatingRootID) return true;
            }
            const Element* hover = g_Context->HoverTarget;
            return element->State.FloatingRootID == (hover ? hover->State.FloatingRootID : 0);
        }

        struct PointerTargets { Element* Hover = nullptr; Element* Press = nullptr; Element* Scroll = nullptr; };

        PointerTargets FindPointerTargets(Point32 position)
        {
            PointerTargets targets;
            Element* root = g_Context->RootElement;
            bool inAppBarControl = false;
            for (u32 i = 0; i < g_Context->AppBarControlAreaCount; i++)
                if (PointInRect(position, g_Context->AppBarControlAreas[i])) { inAppBarControl = true; break; }

            TraverseHitOrder(root, position,
                [&](Element* el, u16)
                {
                    const auto& b = el->Behavior;
                    if (el == root || !(b.MouseClickable || b.Hoverable || b.Draggable || b.Droppable || el->Internal.Scrollable)) return true;
                    if (!PointInRect(position, HitRect(el))) return true;
                    if (inAppBarControl && el->State.FloatingRootID == el->ID.Value && VisualParentOf(el) == root && (b.MouseClickable || b.Hoverable))
                        return true;
                    if (!targets.Hover) targets.Hover = el;
                    if (!targets.Press && b.MouseClickable) targets.Press = el;
                    if (!targets.Scroll && el->Internal.Scrollable && el->State.FloatingRootID == targets.Hover->State.FloatingRootID)
                        targets.Scroll = el;
                    return !(targets.Press && targets.Scroll);
                });
            return targets;
        }

        Element* ChainScrollTarget(const PointerTargets& targets, const Event& evt)
        {
            if (!targets.Scroll) return nullptr;
            const u64 floating = targets.Hover ? targets.Hover->State.FloatingRootID : 0;
            for (Element* el = targets.Scroll; el; el = VisualParentOf(el))
            {
                if (!el->Internal.Scrollable) continue;
                if (el->State.FloatingRootID != floating) break;
                bool canScroll = false;
                if (el->OwnsScroll)
                {
                    const WheelDelta d = ResolveWheelDelta(evt, ScrollableAxes(el));
                    canScroll = (d.X < 0.0f && el->Scroll.TargetX > 0.0f) || (d.X > 0.0f && el->Scroll.TargetX < (f32)el->Geometry.OverflowSize.Width)
                                || (d.Y < 0.0f && el->Scroll.TargetY > 0.0f) || (d.Y > 0.0f && el->Scroll.TargetY < (f32)el->Geometry.OverflowSize.Height);
                }
                else if (evt.ScrollDeltaY != 0.0f) canScroll = !(el->ScrollEnds & (evt.ScrollDeltaY < 0.0f ? 1 : 2));
                else if (evt.ScrollDeltaX != 0.0f) canScroll = !(el->ScrollEnds & (evt.ScrollDeltaX < 0.0f ? 4 : 8));
                if (canScroll) return el;
            }
            return targets.Scroll;
        }

        void RoutePointerInput()
        {
            auto* ctx = g_Context;
            ctx->PointerRoutingValid = false;
            ctx->HoverTarget = nullptr;
            ctx->PressTargetID = 0;
            ctx->ScrollTargetID = 0;
            if (!ctx->RootElement) return;

            ctx->PointerRoutingValid = true;
            Point32 resolvedAt = ctx->MousePosition;
            PointerTargets targets = FindPointerTargets(resolvedAt);
            ctx->HoverTarget = targets.Hover;
            ctx->PressTargetID = targets.Press ? targets.Press->ID : 0;
            ctx->ScrollTargetID = targets.Scroll ? targets.Scroll->ID : 0;

            auto targetsAt = [&](Point32 pos) -> const PointerTargets&
            {
                if (pos.X != resolvedAt.X || pos.Y != resolvedAt.Y) { resolvedAt = pos; targets = FindPointerTargets(pos); }
                return targets;
            };

            ElementID routedActive[Context::MOUSE_BUTTON_COUNT];
            memcpy(routedActive, ctx->ActiveID, sizeof(routedActive));

            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind == EventKind::InputReset) { memset(routedActive, 0, sizeof(routedActive)); continue; }
                if (evt->Kind == EventKind::Scroll)
                {
                    Element* target = ChainScrollTarget(targetsAt(evt->Position), *evt);
                    evt->TargetID = target ? target->ID : 0;
                    continue;
                }
                if (!IsPointerButton(evt->PointerButton) || (evt->Kind != EventKind::PointerDown && evt->Kind != EventKind::PointerUp)) continue;
                if (evt->Kind == EventKind::PointerDown) SetInputModality(InputModality::Pointer);

                const u8 btnIdx = (u8)MouseButtonFromPointer(evt->PointerButton);
                if (evt->Kind == EventKind::PointerUp && routedActive[btnIdx] != 0)
                {
                    evt->TargetID = routedActive[btnIdx];
                    routedActive[btnIdx] = 0;
                    continue;
                }
                Element* target = targetsAt(evt->Position).Press;
                evt->TargetID = target ? target->ID : 0;
                if (evt->Kind == EventKind::PointerDown) routedActive[btnIdx] = evt->TargetID;
            }
        }

        bool EligibleDragSource(const Element* src)
        {
            return src && src->Behavior.Draggable && src->Behavior.MouseClickable && !src->Behavior.Disabled
                   && src->State.LastFrameUsed + 1 >= g_Context->CurrentFrame;
        }

        void ResolveDragInput()
        {
            auto& drag = g_Context->DragState;
            if (drag.DragID.IsValid() && !EligibleDragSource(GetElement(drag.SourceID))) CancelDrag(drag.SourceID);

            DragSample* last = nullptr;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (!drag.SourceID.IsValid() && evt->Kind == EventKind::PointerDown && evt->PointerButton == ::Input::PointerButton::Left
                    && EligibleDragSource(GetElement(evt->TargetID)))
                {
                    drag.SourceID = drag.DragID = evt->TargetID;
                    drag.PressPosition = drag.Position = evt->Position;
                    drag.Started = true;
                    g_Context->ActiveID[(u8)MouseButton::Left] = drag.SourceID;
                }
                if (!drag.DragID.IsValid()) continue;

                if (evt->Kind == EventKind::MouseMove || (evt->Kind == EventKind::PointerUp && evt->PointerButton == ::Input::PointerButton::Left))
                {
                    auto* sample = SArena_PushAndZeroStruct(GetArena(), DragSample);
                    sample->Position = drag.Position = evt->Position;
                    if (last) last->Next = sample;
                    else drag.Samples = sample;
                    last = sample;
                    if (evt->Kind == EventKind::PointerUp) { drag.Released = true; drag.DragID = 0; }
                }
                if (evt->Kind == EventKind::InputReset || (evt->Kind == EventKind::Action && evt->Semantics.Kind == Input::Semantic::Cancel))
                {
                    drag.Cancelled = true;
                    drag.DragID = 0;
                }
            }
            if (drag.Cancelled) CancelDrag(drag.SourceID);
        }

        Element* FindDropTarget(Point32 position, u32 offeredKinds, Element** outHit = nullptr)
        {
            Element* root = g_Context->RootElement;
            if (outHit) *outHit = nullptr;
            if (!root) return nullptr;
            Element* hit = FindPointerTargets(position).Hover;
            if (outHit) *outHit = hit;
            if (!offeredKinds) return nullptr;
            for (Element* el = hit; el && el != root; el = VisualParentOf(el))
                if (el->Behavior.Droppable && !el->Behavior.Disabled && (el->Behavior.DropKinds & offeredKinds) != 0 && PointInRect(position, HitRect(el)))
                    return el;
            return nullptr;
        }

        ElementID UpdateDropTarget(bool syncElementState)
        {
            auto& drop = g_Context->Drop;
            const ElementID prev = drop.TargetID;
            Element* hit = nullptr;
            Element* target = drop.Active ? FindDropTarget(drop.Position, drop.Summary.Kinds, &hit) : nullptr;
            drop.TargetID = target ? target->ID : ElementID{};
            drop.TargetKinds = target ? target->Behavior.DropKinds : 0u;
            drop.HitID = hit ? hit->ID : ElementID{};
            if (syncElementState && drop.TargetID != prev)
            {
                if (Element* old = GetElement(prev)) old->State.IsDropTarget = false;
                if (target) target->State.IsDropTarget = true;
            }
            return prev;
        }

        void ReleaseFrameDrops()
        {
            Context* ctx = g_Context;
            for (u32 i = 0; i < ctx->FrameDropCount; ++i) ::Input::Internal::Drop::Release(ctx->FrameDrops[i]);
            ctx->FrameDropCount = 0;
            ctx->Drop.Payload = nullptr;
            ctx->Drop.DroppedID = 0;
        }

        void ResolveDropInput()
        {
            auto& drop = g_Context->Drop;
            const ElementID prev = drop.TargetID;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                switch (evt->Kind)
                {
                case EventKind::DropEnter: drop.Active = true; drop.Summary = evt->DropSummary; drop.Position = evt->Position; break;
                case EventKind::DropMove:  drop.Position = evt->Position; break;
                case EventKind::DropLeave: drop.Active = false; break;
                case EventKind::Drop:
                {
                    drop.Active = false;
                    drop.Position = evt->Position;
                    Element* target = evt->DropPayload ? FindDropTarget(evt->Position, evt->DropPayload->Kinds) : nullptr;
                    drop.DroppedID = target ? target->ID : ElementID{};
                    drop.Payload = target ? evt->DropPayload : nullptr;
                    break;
                }
                default: continue;
                }
                drop.EventsRead++;
                ConsumeEvent(evt);
            }
            if (!drop.Active) drop.Summary = {};
            UpdateDropTarget(false);
            if (drop.TargetID != prev || drop.DroppedID.IsValid()) Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        }

        Element* ResolveParentKeyboardNavRoot(Element* element)
        {
            if (!element || element->State.ParentKeyboardNavRootID == 0) return nullptr;
            auto& memo = g_Context->NavRootMemo;
            const u64 id = element->State.ParentKeyboardNavRootID;
            if (id == memo.ID) return memo.Root;
            Element* root = SSparseSet_Find(&g_Context->ElementPool, id);
            if (root) memo = { id, root };
            return root;
        }

        ElementID EffectiveKeyboardNavRootID()
        {
            auto* ctx = g_Context;
            if (ctx->KeyboardNavRootExplicitlyChanged || ctx->PreviousKeyboardNavRootID == 0) return ctx->KeyboardNavRootID;
            for (Element* cur = SSparseSet_Find(&ctx->ElementPool, ctx->KeyboardNavRootID.Value); cur; cur = ResolveParentKeyboardNavRoot(cur))
                if (cur->ID == ctx->PreviousKeyboardNavRootID) return ctx->KeyboardNavRootID;
            return ctx->PreviousKeyboardNavRootID;
        }

        void RegisterActiveNavRoot(u64 id)
        {
            Context* ctx = g_Context;
            if (ctx->ActiveNavRootsOverflowed) return;
            for (u32 i = 0; i < ctx->ActiveNavRootCount; ++i)
                if (ctx->ActiveNavRoots[i] == id) return;
            if (ctx->ActiveNavRootCount < Context::MAX_ACTIVE_NAV_ROOTS) ctx->ActiveNavRoots[ctx->ActiveNavRootCount++] = id;
            else ctx->ActiveNavRootsOverflowed = true;
        }

        void SetKeyboardFocusTarget(Element* root, ElementID targetID, KeyboardFocusState state)
        {
            if (!root) return;
            root->State.KeyboardFocusTargetID = targetID.Value;
            root->State.KeyboardFocusTargetState = state;
            root->State.KeyboardFocusInitialized = true;
            if (state != KeyboardFocusState::None) RegisterActiveNavRoot(root->ID.Value);
        }

        void ClearKeyboardFocusTarget(Element* root) { SetKeyboardFocusTarget(root, 0, KeyboardFocusState::None); }

        bool IsValidKeyboardFocusTarget(Element* root, Element* target, KeyboardFocusState state, bool requireCurrentFrame)
        {
            if (!root || !target || state == KeyboardFocusState::None || target->State.ParentKeyboardNavRootID != root->ID.Value) return false;
            if (requireCurrentFrame ? (target->State.LastFrameUsed != g_Context->CurrentFrame)
                                    : (target->State.LastFrameUsed + 1 < g_Context->CurrentFrame))
                return false;
            return state == KeyboardFocusState::Hot ? target->Behavior.KeyboardFocusable
                                                    : (target->Behavior.KeyboardActivatable || target->Behavior.IsKeyboardNavRoot());
        }

        Element* ResolveKeyboardFocusTarget()
        {
            Element* root = SSparseSet_Find(&g_Context->ElementPool, EffectiveKeyboardNavRootID().Value);
            if (!root || !root->Behavior.IsKeyboardNavRoot()) return nullptr;
            Element* target = SSparseSet_Find(&g_Context->ElementPool, root->State.KeyboardFocusTargetID);
            return IsValidKeyboardFocusTarget(root, target, root->State.KeyboardFocusTargetState, false) ? target : nullptr;
        }

        i32 FindSuspendedFocus(u64 rootID)
        {
            for (u32 i = 0; i < g_Context->SuspendedFocusCount; ++i)
                if (g_Context->SuspendedFocuses[i].RootID == rootID) return (i32)i;
            return -1;
        }

        void EraseSuspendedFocus(u64 rootID)
        {
            const i32 idx = FindSuspendedFocus(rootID);
            if (idx >= 0) g_Context->SuspendedFocuses[idx] = g_Context->SuspendedFocuses[--g_Context->SuspendedFocusCount];
        }

        void ActivateKeyboardNavRootChain(Element* root)
        {
            for (Element *child = root, *parent = ResolveParentKeyboardNavRoot(child); parent; child = parent, parent = ResolveParentKeyboardNavRoot(child))
            {
                if (child->Behavior.IsOpaqueKeyboardNavRoot()
                    && !(parent->State.KeyboardFocusTargetID == child->ID.Value && parent->State.KeyboardFocusTargetState == KeyboardFocusState::Active))
                {
                    const i32 existing = FindSuspendedFocus(child->ID.Value);
                    if (existing >= 0)
                    {
                        if (parent->State.KeyboardFocusTargetState != KeyboardFocusState::None)
                            g_Context->SuspendedFocuses[existing] = { child->ID.Value, parent->State.KeyboardFocusTargetID, parent->State.KeyboardFocusTargetState };
                    }
                    else if (g_Context->SuspendedFocusCount < Context::MAX_SUSPENDED_FOCUS)
                    {
                        g_Context->SuspendedFocuses[g_Context->SuspendedFocusCount++] = {
                            child->ID.Value, parent->State.KeyboardFocusTargetID, parent->State.KeyboardFocusTargetState
                        };
                    }
                }
                SetKeyboardFocusTarget(parent, child->ID, KeyboardFocusState::Active);
            }
            g_Context->KeyboardNavRootID = root->ID;
            g_Context->KeyboardNavRootExplicitlyChanged = true;
        }

        bool ApplyKeyboardFocus(Element* target, KeyboardFocusState state)
        {
            Element* root = ResolveParentKeyboardNavRoot(target);
            if (!IsValidKeyboardFocusTarget(root, target, state, false)) return false;
            SetKeyboardFocusTarget(root, target->ID, state);
            ActivateKeyboardNavRootChain(root);
            return true;
        }

        bool RestoreSuspendedKeyboardFocus(Element* root, bool requireCurrentFrame)
        {
            if (!root || !root->Behavior.IsOpaqueKeyboardNavRoot()) return false;
            const i32 idx = FindSuspendedFocus(root->ID.Value);
            if (idx < 0) return false;
            const auto saved = g_Context->SuspendedFocuses[idx];
            g_Context->SuspendedFocuses[idx] = g_Context->SuspendedFocuses[--g_Context->SuspendedFocusCount];

            Element* parent = ResolveParentKeyboardNavRoot(root);
            if (!parent || parent->State.KeyboardFocusTargetID != root->ID.Value || parent->State.KeyboardFocusTargetState != KeyboardFocusState::Active)
                return false;

            Element* target = SSparseSet_Find(&g_Context->ElementPool, saved.TargetID);
            if (IsValidKeyboardFocusTarget(parent, target, saved.State, requireCurrentFrame))
                SetKeyboardFocusTarget(parent, target->ID, saved.State);
            else
                ClearKeyboardFocusTarget(parent);

            bool activeChain = true;
            for (Element *c = parent, *p = ResolveParentKeyboardNavRoot(c); p; c = p, p = ResolveParentKeyboardNavRoot(p))
                if (p->State.KeyboardFocusTargetID != c->ID.Value || p->State.KeyboardFocusTargetState != KeyboardFocusState::Active)
                {
                    activeChain = false;
                    break;
                }
            if (activeChain)
            {
                Element* leaf = parent;
                for (;;)
                {
                    Element* active = SSparseSet_Find(&g_Context->ElementPool, leaf->State.KeyboardFocusTargetID);
                    if (leaf->State.KeyboardFocusTargetState != KeyboardFocusState::Active || !active || !active->Behavior.IsKeyboardNavRoot()
                        || active->State.ParentKeyboardNavRootID != leaf->ID.Value)
                        break;
                    leaf = active;
                }
                g_Context->KeyboardNavRootID = leaf->ID;
            }
            g_Context->KeyboardNavRootExplicitlyChanged = true;
            return true;
        }

        Element* FindDirectionalCandidate(Element* keyboardRoot, Element* focusBox, i32 dirX, i32 dirY)
        {
            const Rect32 curRect = WindowRect(focusBox, focusBox->Geometry.BorderRect);
            const i32 curCX = (curRect.Left + curRect.Right) / 2, curCY = (curRect.Top + curRect.Bottom) / 2;
            Element* scope = nullptr;
            for (Element* p = VisualParentOf(focusBox); p && p != keyboardRoot; p = VisualParentOf(p))
                if (p->Internal.Scrollable) { scope = p; break; }

            Element *best = nullptr, *bestInScope = nullptr;
            f32 bestScore = 1e18f, bestScopeScore = 1e18f;
            TraversePreOrder(keyboardRoot,
                [&](Element* el, u16) -> bool
                {
                    if (el == keyboardRoot) return true;
                    if (el == focusBox || !IsKeyboardNavCandidate(el, keyboardRoot)) return !el->Behavior.IsKeyboardNavRoot();

                    const Rect32 rect = WindowRect(el, el->Geometry.BorderRect);
                    const i32 dx = (rect.Left + rect.Right) / 2 - curCX, dy = (rect.Top + rect.Bottom) / 2 - curCY;
                    if (!((dirX > 0 && dx <= 0) || (dirX < 0 && dx >= 0) || (dirY > 0 && dy <= 0) || (dirY < 0 && dy >= 0)))
                    {
                        const f32 primary = dirX ? (f32)abs(dx) : (f32)abs(dy), cross = dirX ? (f32)abs(dy) : (f32)abs(dx);
                        const bool overlap = dirX ? !(rect.Bottom <= curRect.Top || rect.Top >= curRect.Bottom)
                                                  : !(rect.Right <= curRect.Left || rect.Left >= curRect.Right);
                        const f32 score = primary + (overlap ? 0.0f : cross * 4.0f);
                        if (score < bestScore) { bestScore = score; best = el; }
                        if (scope && score < bestScopeScore)
                            for (Element* p = VisualParentOf(el); p; p = VisualParentOf(p))
                                if (p == scope) { bestScopeScore = score; bestInScope = el; break; }
                    }
                    return !el->Behavior.IsKeyboardNavRoot();
                });
            return bestInScope ? bestInScope : best;
        }

        Element* FindInTabOrder(Element* tabScope, Element* searchStart, bool forward)
        {
            auto deepestLast = [tabScope](Element* box)
            {
                while (LastChildOf(box) && !IsNestedKeyboardNavRoot(box, tabScope)) box = LastChildOf(box);
                return box;
            };
            for (Element* box = searchStart;;)
            {
                Element* prev = box;
                if (forward)
                {
                    if (FirstChildOf(box) && !IsNestedKeyboardNavRoot(box, tabScope)) box = FirstChildOf(box);
                    else
                    {
                        for (Element* p = box; p && p != tabScope; p = VisualParentOf(p))
                        {
                            if (NextSiblingOf(p)) { box = NextSiblingOf(p); break; }
                            Element* vp = VisualParentOf(p);
                            if (vp == tabScope || !vp) { box = FirstChildOf(tabScope); break; }
                        }
                    }
                }
                else
                {
                    if (PrevSiblingOf(box)) box = deepestLast(PrevSiblingOf(box));
                    else { Element* vp = VisualParentOf(box); box = (vp && vp != tabScope) ? vp : deepestLast(tabScope); }
                }
                if (box == prev) return nullptr;
                if (box != searchStart && IsKeyboardNavCandidate(box, tabScope) && !box->Behavior.SkipTabOrder) return box;
                if (box == searchStart) return nullptr;
            }
        }

        bool MoveKeyboardFocus(Element* keyboardRoot, Element* focusBox)
        {
            const auto& b = Input::Builtins::Get();
            bool next = false, prev = false;
            i32 dirX = 0, dirY = 0;
            if (TakeRootNavAction(b.FocusPrevious)) prev = true;
            else if (TakeRootNavAction(b.FocusNext)) next = true;
            if (keyboardRoot->Behavior.KeyboardNavRootX)
            {
                if (TakeRootNavAction(b.MoveCharacterNext)) { dirX = 1; next = true; }
                else if (TakeRootNavAction(b.MoveCharacterPrevious)) { dirX = -1; prev = true; }
            }
            if (keyboardRoot->Behavior.KeyboardNavRootY)
            {
                if (TakeRootNavAction(b.MoveDown)) { dirY = 1; next = true; }
                else if (TakeRootNavAction(b.MoveUp)) { dirY = -1; prev = true; }
            }
            if (!next && !prev) return false;

            const bool directional = (dirX != 0 || dirY != 0) && focusBox;
            Element* scope = keyboardRoot;
            if (!directional && keyboardRoot->Behavior.KeyboardNavRootTransparent)
                if (Element* parentRoot = ResolveParentKeyboardNavRoot(keyboardRoot)) scope = parentRoot;
            Element* best = directional ? FindDirectionalCandidate(keyboardRoot, focusBox, dirX, dirY)
                                        : FindInTabOrder(scope, focusBox ? focusBox : scope, next);
            if (!best) return false;

            const bool capturesFocusNav = best->Behavior.HasKeyboardCapture(Input::KeyboardCapture::FocusNav);
            const KeyboardFocusState state = (!directional && best->Behavior.KeyboardActivatable && !capturesFocusNav && !best->Behavior.IsKeyboardNavRoot())
                                                 ? KeyboardFocusState::Active
                                                 : KeyboardFocusState::Hot;
            if (!ApplyKeyboardFocus(best, state)) return false;
            ScrollIntoView(best->ID);
            return true;
        }

        void HandleKeyboardNavCancel(Element* keyboardRoot)
        {
            const auto& builtins = Input::Builtins::Get();
            Element* parentRoot = ResolveParentKeyboardNavRoot(keyboardRoot);
            const auto entered = [](const Element* parent, const Element* root)
            {
                return parent && parent->State.KeyboardFocusTargetID == root->ID.Value && parent->State.KeyboardFocusTargetState == KeyboardFocusState::Active;
            };
            bool passedThrough = false;
            while (keyboardRoot->Behavior.KeyboardNavRootTransparent && !keyboardRoot->Behavior.KeyboardFocusable && entered(parentRoot, keyboardRoot))
            {
                keyboardRoot = parentRoot;
                parentRoot = ResolveParentKeyboardNavRoot(keyboardRoot);
                passedThrough = true;
            }
            if (entered(parentRoot, keyboardRoot))
            {
                if (keyboardRoot->Behavior.KeyboardNavRootHoldsCancel || !TakeRootNavAction(builtins.Cancel)) return;
                if (!keyboardRoot->Behavior.KeyboardNavRootTransparent)
                {
                    g_Context->CancelledNavRootID = keyboardRoot->ID;
                    ExitKeyboardNavRoot(keyboardRoot->ID);
                }
                else SetKeyboardFocusTarget(parentRoot, keyboardRoot->ID, KeyboardFocusState::Hot);
            }
            else if ((passedThrough || keyboardRoot->State.KeyboardFocusTargetState == KeyboardFocusState::Hot) && TakeRootNavAction(builtins.Cancel))
            {
                ClearKeyboardFocusTarget(keyboardRoot);
            }
        }

        void ProcessKeyboardNavFocus()
        {
            auto* ctx = g_Context;
            if (ctx->KeyboardNavRootID == 0) return;
            Element* keyboardRoot = SSparseSet_Find(&ctx->ElementPool, ctx->KeyboardNavRootID.Value);
            if (!keyboardRoot) return;

            if (!keyboardRoot->State.KeyboardFocusInitialized)
            {
                keyboardRoot->State.KeyboardFocusInitialized = true;
                if (keyboardRoot->State.KeyboardFocusTargetState == KeyboardFocusState::None)
                    if (Element* first = FindFirstKeyboardFocusCandidate(keyboardRoot)) ApplyKeyboardFocus(first, KeyboardFocusState::Hot);
            }

            Element* focusBox = SSparseSet_Find(&ctx->ElementPool, keyboardRoot->State.KeyboardFocusTargetID);
            const auto& builtins = Input::Builtins::Get();

            bool restoreActiveFocus = false;
            if (keyboardRoot->State.KeyboardFocusTargetState == KeyboardFocusState::Active && focusBox && !focusBox->Behavior.IsKeyboardNavRoot())
            {
                if (TakeRootNavAction(builtins.ReleaseKeyboardCapture, false))
                {
                    keyboardRoot->State.KeyboardFocusTargetState = KeyboardFocusState::Hot;
                    return;
                }
                const bool cancelled = !focusBox->Behavior.HasKeyboardCapture(Input::KeyboardCapture::Cancel) && HasRootNavAction(builtins.Cancel);
                restoreActiveFocus = !cancelled && !focusBox->Behavior.HasKeyboardCapture(Input::KeyboardCapture::FocusNav)
                                     && (HasRootNavAction(builtins.FocusNext) || HasRootNavAction(builtins.FocusPrevious));
                if (!cancelled && !restoreActiveFocus) return;
                SetInputModality(InputModality::Keyboard);
                keyboardRoot->State.KeyboardFocusTargetState = KeyboardFocusState::Hot;
                if (cancelled) return;
            }

            if (keyboardRoot->State.KeyboardFocusTargetState != KeyboardFocusState::Active)
            {
                Input::ActionHandle activation = {};
                if (focusBox && !restoreActiveFocus)
                {
                    for (Event* evt = nullptr; NextEvent(&evt);)
                        if (evt->Kind == EventKind::Action && evt->KeyPhase == ::Input::KeyPhase::Press
                            && (evt->Action == builtins.Accept || evt->Action == builtins.Activate))
                        {
                            activation = evt->Action;
                            break;
                        }
                }
                if (activation && focusBox->Behavior.IsKeyboardNavRoot())
                {
                    TakeRootNavAction(activation, false);
                    ActivateKeyboardNavRootChain(focusBox);
                    if (focusBox->State.KeyboardFocusTargetState == KeyboardFocusState::None)
                    {
                        focusBox->State.KeyboardFocusInitialized = false;
                        if (Element* first = FindFirstKeyboardFocusCandidate(focusBox)) ApplyKeyboardFocus(first, KeyboardFocusState::Hot);
                    }
                }
                else if (activation && focusBox->Behavior.KeyboardActivatable)
                {
                    TakeRootNavAction(activation, false);
                    keyboardRoot->State.KeyboardFocusTargetState = KeyboardFocusState::Active;
                }
                else if (MoveKeyboardFocus(keyboardRoot, focusBox))
                {
                    restoreActiveFocus = false;
                }
            }

            if (restoreActiveFocus) keyboardRoot->State.KeyboardFocusTargetState = KeyboardFocusState::Active;
            if (keyboardRoot->State.KeyboardFocusTargetState != KeyboardFocusState::Active) HandleKeyboardNavCancel(keyboardRoot);
        }

        void PruneKeyboardNavFocus()
        {
            auto checkRoot = [](Element& el)
            {
                if (!el.Behavior.IsKeyboardNavRoot() || el.State.KeyboardFocusTargetState == KeyboardFocusState::None) return false;
                Element* target = SSparseSet_Find(&g_Context->ElementPool, el.State.KeyboardFocusTargetID);
                if (!IsValidKeyboardFocusTarget(&el, target, el.State.KeyboardFocusTargetState, true))
                {
                    if (!target || !RestoreSuspendedKeyboardFocus(target, true)) ClearKeyboardFocusTarget(&el);
                    Runtime::RequestNextFrame(Runtime::FrameReason::Input);
                }
                return el.State.KeyboardFocusTargetState != KeyboardFocusState::None;
            };

            Context* ctx = g_Context;
            if (!ctx->ActiveNavRootsOverflowed)
            {
                u32 kept = 0;
                for (u32 i = 0; i < ctx->ActiveNavRootCount; ++i)
                {
                    Element* el = SSparseSet_Find(&ctx->ElementPool, ctx->ActiveNavRoots[i]);
                    if (el && checkRoot(*el)) ctx->ActiveNavRoots[kept++] = ctx->ActiveNavRoots[i];
                }
                ctx->ActiveNavRootCount = kept;
                return;
            }

            ctx->ActiveNavRootCount = 0;
            ctx->ActiveNavRootsOverflowed = false;
            SSparseSet_ForEach(&ctx->ElementPool, [&](u64 id, Element& el) { if (checkRoot(el)) RegisterActiveNavRoot(id); });
        }

        bool PushElementVisualTransform(Element* el)
        {
            if (el->VisualTransform.IsIdentity()) return false;
            const Rect32 r = el->Geometry.BorderRect;
            const f32 cx = (f32)(r.Left + r.Right) * 0.5f;
            const f32 cy = (f32)(r.Top + r.Bottom) * 0.5f;
            Renderer::PushMatrix(Matrix3x2::Translation(-cx, -cy) * Matrix3x2::Scale(el->VisualTransform.ScaleX, el->VisualTransform.ScaleY)
                                 * Matrix3x2::Translation(cx + (f32)el->VisualTransform.TranslateX, cy + (f32)el->VisualTransform.TranslateY));
            return true;
        }

        bool ElementIsClippedOut(const Element* el)
        {
            Rect32 b = LayoutMarginRect(el->Geometry);
            if (el->Style.HasShadow)
            {
                const auto& s = el->Style.Shadow;
                const f32 e = s.BlurRadius + s.Spread;
                b.Left -= max(0, (i32)ceilf(e - s.OffsetX));
                b.Top -= max(0, (i32)ceilf(e - s.OffsetY));
                b.Right += max(0, (i32)ceilf(e + s.OffsetX));
                b.Bottom += max(0, (i32)ceilf(e + s.OffsetY));
            }
            if (el->State.FocusT > 0.0f) { b.Left -= 2; b.Top -= 2; b.Right += 2; b.Bottom += 2; }
            if (b.Right <= b.Left || b.Bottom <= b.Top) return false;
            return !Renderer::LogicalRectIntersectsCurrentClip((f32)b.Left, (f32)b.Top, (f32)(b.Right - b.Left), (f32)(b.Bottom - b.Top));
        }

        S_FORCEINLINE void RenderElement(Element* element)
        {
            if (!element) return;
            const bool visible = element->Internal.Visible;
            const bool clipChildren = element->Internal.ClipChildren;
            const f32 opacity = element->Style.Opacity;
            const bool hasOpacity = opacity < 1.0f;
            if (opacity <= 0.0f || (!visible && (clipChildren || !element->Hierarchy.First))) return;

            const bool hasTransform = PushElementVisualTransform(element);
            const bool paintsSelf = visible && (element->Geometry.CumulativeVisualTransform.IsIdentity() || !ElementIsClippedOut(element));
            if (!paintsSelf && (clipChildren || !element->Hierarchy.First))
            {
                if (hasTransform) Renderer::PopMatrix();
                return;
            }

            if (hasOpacity) Renderer::PushOpacity(opacity);
            if (paintsSelf && element->Style.RenderBackground)
            {
                Perf::SetScope(element->PerfPlace);
                element->Style.RenderBackground(element);
            }
            if (clipChildren)
            {
                const BorderRadius clip = InnerClipRadii(element);
                Renderer::PushClipRect(element->Geometry.PaddingRect, clip.TopLeft, clip.TopRight, clip.BottomRight, clip.BottomLeft);
            }

            VisitPaintChildren(element, [](Element* child) { RenderElement(child); return true; });

            if (clipChildren) Renderer::PopClipRect();
            if (paintsSelf && element->Style.RenderForeground)
            {
                Perf::SetScope(element->PerfPlace);
                element->Style.RenderForeground(element);
            }
            if (hasOpacity) Renderer::PopOpacity();
            if (hasTransform) Renderer::PopMatrix();
        }

        bool RenderKeyboardFocusOverlayElement(Element* element, Element* focusTarget, f32 opacity)
        {
            if (!element || element->Style.Opacity <= 0.0f || (!element->Internal.Visible && element->Internal.ClipChildren)) return false;
            const bool hasTransform = PushElementVisualTransform(element);
            opacity *= element->Style.Opacity;
            bool found = element == focusTarget;
            if (found && element->Internal.Visible && !element->Behavior.SuppressKeyboardFocusRing
                && RectIntersects(element->Geometry.BorderRect, element->Geometry.ClipRect))
            {
                const f32 focusT = element->State.SampleFocusT();
                if (focusT > 0.0f) Chrome::DrawFocusRing(element->Geometry.BorderRect, element->Style.BorderRadius, opacity * focusT);
            }
            if (!found)
            {
                VisitPaintChildren(element, [&](Element* child) { found = RenderKeyboardFocusOverlayElement(child, focusTarget, opacity); return !found; });
            }
            if (hasTransform) Renderer::PopMatrix();
            return found;
        }

        void PruneElementPool()
        {
            if (g_Context->BuiltThisFrame == SSparseSet_Count(&g_Context->ElementPool))
            {
                g_Context->NavRootMemo = {};
                return;
            }
            const u32 currentFrame = g_Context->CurrentFrame;
            SSparseSet_Prune(&g_Context->ElementPool,
                [=](u64, Element& element)
                {
                    if (currentFrame - element.State.LastFrameUsed <= 1) return false;
                    Perf::Count(Perf::Counter::ElementsRetired);
                    ReleaseElementData(element);
                    EraseSuspendedFocus(element.ID.Value);
                    if (g_Context->DragState.DragID == element.ID) CancelDrag(element.ID);
                    if (g_Context->HotID == element.ID) g_Context->HotID = 0;
                    for (u8 k = 0; k < Context::MOUSE_BUTTON_COUNT; k++)
                        if (g_Context->ActiveID[k] == element.ID) g_Context->ActiveID[k] = 0;
                    return true;
                });
            g_Context->NavRootMemo = {};
        }

        S_FORCEINLINE u64 HashKeyed(const SChar* prefix, u64 key, u64 seed = 14695981039346656037ull)
        {
            u64 hash = HashString(prefix, seed);
            hash = (hash ^ (u64)u':') * 1099511628211ull;
            SChar digits[20];
            u32 n = 0;
            do { digits[n++] = (SChar)(u'0' + key % 10); key /= 10; } while (key);
            while (n) hash = (hash ^ (u64)digits[--n]) * 1099511628211ull;
            return hash;
        }

        const SChar* FormatKeyedInto(const SChar* prefix, u64 key, SChar* stackBuf, u32 stackCap)
        {
            const u32 prefixLen = SStr_Length(prefix);
            const u32 needed = prefixLen + 22;
            SChar* id = needed <= stackCap ? stackBuf : (SChar*)SArena_Alloc(GetArena(), (size_t)needed * sizeof(SChar), alignof(SChar));
            memcpy(id, prefix, (size_t)prefixLen * sizeof(SChar));
            SChar digits[20];
            u32 n = 0;
            do { digits[n++] = (SChar)(u'0' + key % 10); key /= 10; } while (key);
            SChar* out = id + prefixLen;
            *out++ = u':';
            while (n) *out++ = digits[--n];
            *out = 0;
            return id;
        }

        Element* AcquireElement(Context* ctx, u64 textHash, u64* outIdValue)
        {
            S_FAIL_IF(!ctx || !ctx->FrameDataActive || ctx->FrameComplete, S("Elements can only be built during a UI frame"));
            S_FAIL_IF(SCurrentThreadId() != ctx->OwnerThread, S("Elements belong to the UI thread"));
            const u64 combined = HashCombine(ctx->CurrentParent ? ctx->CurrentParent->ID.Value : 0, textHash);
            const u64 idValue = combined ? combined : 1;
            Element* element = SSparseSet_GetOrCreate(&ctx->ElementPool, idValue);
            S_FAIL_IF(!element, S("UI::MakeElement: the element pool has no room for another element."));
            *outIdValue = idValue;
            return element;
        }

        Element& MakeElementImpl(Context* ctx, Element* element, ElementID elementId, const ElementOptions& options, const ElementType& type)
        {
            Crash::NoteElement(elementId.Text, ctx->CurrentParent ? ctx->CurrentParent->ID.Text : nullptr);

            const bool wasVisible = element->Internal.Visible;
            const bool wasScrollable = element->Internal.Scrollable;
            const u32 prevFrame = element->State.LastFrameUsed;
            const bool isFirstFrame = (prevFrame == 0) || (ctx->CurrentFrame - prevFrame > 1);
            if (prevFrame == ctx->CurrentFrame)
            {
                SChar message[256];
                SStr_Format(message, S("UI::MakeElement: element id '%s' was used twice in one frame (0x%llx)."),
                    elementId.Text ? elementId.Text : S("(implicit)"), (unsigned long long)elementId.Value);
                S_FAIL(message);
            }

            if (element->Type != &type || isFirstFrame)
            {
                ReleaseElementData(*element);
                element->Type = &type;
                element->Data = AllocateElementData(type);
            }
            element->ID = elementId;
            ctx->BuiltThisFrame++;
            Perf::ElementBuilt(&element->PerfPlace, elementId.Value, elementId.Text, isFirstFrame);

            element->Hierarchy = {};
            element->LogicalParent = nullptr;
            element->ChildLayerMask = 0;
            element->HasScrollExemptChild = 0;
            element->OwnsScroll = 0;
            element->ScrollEnds = 0;
            element->State.LastFrameUsed = ctx->CurrentFrame;

            const ElementLayout& lo = options.Layout;
            const FlexDirection dir = lo.Direction.Or(FlexDirection::Column);
            const bool row = dir == FlexDirection::Row;
            element->Layout = {
                .Margin = lo.Margin.Or(Margin{}),
                .Padding = lo.Padding.Or(Padding{}),
                .Border = lo.Border.Or(Border{}),
                .Width = lo.Width.Or(SizeFit()),
                .Height = lo.Height.Or(SizeFit()),
                .MaxWidth = lo.MaxWidth.Or(Size{}),
                .MaxHeight = lo.MaxHeight.Or(Size{}),
                .MinWidth = lo.MinWidth.Or(Size{}),
                .MinHeight = lo.MinHeight.Or(Size{}),
                .Gap = (row ? lo.ColumnGap : lo.RowGap).Or((u16)0),
                .CrossGap = (row ? lo.RowGap : lo.ColumnGap).Or((u16)0),
                .Inset = lo.Inset.Or(Inset{}),
                .FlexGrow = lo.FlexGrow.Or((u16)0),
                .FlexShrink = lo.FlexShrink.Or((u8)1),
                .Direction = dir,
                .JustifyContent = lo.JustifyContent.Or(JustifyContent::Start),
                .AlignItems = lo.AlignItems.Or(AlignItems::Stretch),
                .AlignSelf = lo.AlignSelf.Or(AlignSelf::Auto),
                .AlignContent = lo.AlignContent.Or(AlignContent::Stretch),
                .Overflow = lo.Overflow.Or(Overflow::Visible),
                .Position = lo.Position.Or(Position::Relative),
                .Wrap = lo.Wrap.Or((u8)0),
                .Reverse = lo.Reverse.Or((u8)0),
                .IgnoresParentScroll = 0,
            };

            const ElementStyleOptions& so = options.Style;
            ElementStyle& style = element->Style;
            style.RenderBackground = so.RenderBackground ? so.RenderBackground : DefaultRenderBackground;
            style.RenderForeground = so.RenderForeground ? so.RenderForeground : DefaultRenderForeground;
            element->Measure = so.MeasureContent;
            element->HasContentBaseline = 0;
            element->ContentMinHeightIsNatural = 0;
            style.BackgroundColor = so.BackgroundColor.Or(Color{});
            style.BorderColor = so.BorderColor.Or(Color{});
            style.BorderRadius = so.BorderRadius.Or(BorderRadius{});
            style.Material = so.Material.Or(Material::Solid);
            style.HasShadow = so.Shadow.Set;
            if (style.HasShadow) style.Shadow = *so.Shadow;
            style.SurfaceMaterial = ctx->CurrentParent ? ctx->CurrentParent->Style.Material : Material::Solid;

            const ElementBehaviorOptions& bo = options.Behavior;
            const u32 dropKinds = bo.DropKinds.Or(0u) & ::Input::DropKind::All;
            const Input::KeyboardCapture capture = bo.KeyboardCapture.Or(Input::KeyboardCapture::None);
            const bool activatable = bo.KeyboardActivatable.Or(false) || capture != Input::KeyboardCapture::None;
            ElementBehavior& flags = element->Behavior;
            flags = {
                .Hoverable = bo.Hoverable.Or(false),
                .Draggable = bo.Draggable.Or(false),
                .HideScrollbar = bo.HideScrollbar.Or(false),
                .MouseClickable = bo.MouseClickable.Or(false),
                .Droppable = dropKinds != 0,
                .DropKinds = dropKinds,
                .KeyboardFocusable = bo.KeyboardFocusable.Or(false) || activatable,
                .KeyboardActivatable = activatable,
                .KeyboardNavRootX = bo.KeyboardNavRootX.Or(false),
                .KeyboardNavRootY = bo.KeyboardNavRootY.Or(false),
                .KeyboardNavRootTransparent = bo.KeyboardNavRootTransparent.Or(false),
                .Disabled = bo.Disabled.Or(false),
                .Selected = bo.Selected.Or(false),
                .SuppressHoverOverlay = bo.SuppressHoverOverlay.Or(false),
                .SuppressPressedOverlay = bo.SuppressPressedOverlay.Or(false),
                .SuppressKeyboardFocusRing = bo.SuppressKeyboardFocusRing.Or(false),
                .SkipTabOrder = bo.SkipTabOrder.Or(false),
                .KeyboardCapture = capture,
            };

            element->State.IsDropTarget = ctx->Drop.Active && ctx->Drop.TargetID == elementId
                && flags.Droppable && !flags.Disabled && (flags.DropKinds & ctx->Drop.Summary.Kinds) != 0;
            style.Cursor = flags.Disabled ? Cursor::Arrow : so.Cursor.Or(Cursor::Arrow);
            if (ctx->DragState.SourceID == element->ID && (!flags.Draggable || !flags.MouseClickable || flags.Disabled))
            {
                ctx->DragState.Cancelled = true;
                CancelDrag(element->ID);
            }

            style.Layer = so.Layer.Or((ctx->FloatingStackDepth > 0 && ctx->CurrentParent == ctx->RootElement) ? ctx->CurrentFloatingLayer : Layer::Normal);
            S_FAIL_IF((u8)style.Layer >= (u8)Layer::Count, S("Invalid element layer"));
            style.Opacity = so.Opacity.Or(flags.Disabled ? Theme::DisabledOpacity : 1.0f);

            element->Internal = {};
            element->Internal.Visible = isFirstFrame ? false : wasVisible;
            element->Internal.Scrollable = isFirstFrame ? false : wasScrollable;
            element->VisualTransform = {};

            if (ctx->FloatingRootClaimID == UINT64_MAX) ctx->FloatingRootClaimID = elementId;
            element->State.FloatingRootID = ctx->FloatingRootClaimID.Value;

            element->Hierarchy.Parent = ctx->CurrentParent;
            element->LogicalParent = ctx->CurrentLogicalParent;
            if (!ctx->CurrentParent)
            {
                element->State.ParentKeyboardNavRootID = 0;
                ctx->RootElement = ctx->CurrentParent = ctx->CurrentLogicalParent = element;
                if (flags.IsKeyboardNavRoot()) ctx->KeyboardNavRootID = element->ID;
                return *element;
            }

            if (ctx->CurrentParent->Hierarchy.Last)
            {
                ctx->CurrentParent->Hierarchy.Last->Hierarchy.Next = element;
                element->Hierarchy.Prev = ctx->CurrentParent->Hierarchy.Last;
                ctx->CurrentParent->Hierarchy.Last = element;
            }
            else
            {
                ctx->CurrentParent->Hierarchy.First = ctx->CurrentParent->Hierarchy.Last = element;
            }
            ctx->CurrentParent->Hierarchy.ChildCount++;
            ctx->CurrentParent->ChildLayerMask |= (u8)(1u << (u8)style.Layer);

            Element* lp = element->LogicalParent;
            element->State.ParentKeyboardNavRootID = !lp ? 0 : (lp->Behavior.IsKeyboardNavRoot() ? lp->ID.Value : lp->State.ParentKeyboardNavRootID);

            Element* owningRoot = ResolveParentKeyboardNavRoot(element);
            if (owningRoot && owningRoot->State.KeyboardFocusTargetID == element->ID.Value)
            {
                const KeyboardFocusState state = owningRoot->State.KeyboardFocusTargetState;
                const bool valid = (state == KeyboardFocusState::Hot && flags.KeyboardFocusable)
                                   || (state == KeyboardFocusState::Active && (flags.KeyboardActivatable || flags.IsKeyboardNavRoot()));
                if (!valid && !RestoreSuspendedKeyboardFocus(element, false)) ClearKeyboardFocusTarget(owningRoot);
            }
            if (flags.IsKeyboardNavRoot()
                && (!owningRoot
                    || (owningRoot->ID == ctx->KeyboardNavRootID && owningRoot->State.KeyboardFocusTargetID == element->ID.Value
                        && owningRoot->State.KeyboardFocusTargetState == KeyboardFocusState::Active)))
            {
                ctx->KeyboardNavRootID = element->ID;
            }
            return *element;
        }

        bool MultiPress(const Context* ctx, u8 button, ElementID id, u32 count)
        {
            constexpr i32 c_multiClickDistanceSq = 10 * 10;
            for (u32 i = 0; i < count; ++i)
                if (ctx->PressIDHistory[button][i] != id) return false;
            for (u32 i = 0; i + 1 < count; ++i)
            {
                if (ctx->PressTimestampHistory[button][i] - ctx->PressTimestampHistory[button][i + 1] > ctx->DoubleClickTimeUs) return false;
                const i32 dx = ctx->PressPositionHistory[button][i].X - ctx->PressPositionHistory[button][i + 1].X;
                const i32 dy = ctx->PressPositionHistory[button][i].Y - ctx->PressPositionHistory[button][i + 1].Y;
                if (dx * dx + dy * dy >= c_multiClickDistanceSq) return false;
            }
            return true;
        }

        void DeferEvent(Event* evt)
        {
            Context* ctx = g_Context;
            if (ctx->DeferredEventCount < Context::MAX_DEFERRED_EVENTS) ctx->DeferredEvents[ctx->DeferredEventCount++] = *evt;
            ConsumeEvent(evt);
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        }

        S_NOINLINE void ProcessPointerAndScrollEvents(
            Context* ctx, Element* element, ElementResult& result, KeyboardFocusState keyboardFocus, bool activates, i8& hoverAllowedCache)
        {
            const auto& elFlags = element->Behavior;
            const auto& elGeo = element->Geometry;
            const bool isClickable = elFlags.MouseClickable;
            auto hoverAllowed = [&]() -> bool
            {
                if (hoverAllowedCache < 0) hoverAllowedCache = IsHoverInputAllowed(element) ? 1 : 0;
                return hoverAllowedCache != 0;
            };

            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                bool taken = false;
                result.Modifiers |= evt->Modifiers;
                if (evt->Kind == EventKind::InputReset)
                    for (ElementID& active : ctx->ActiveID)
                        if (active == element->ID) active = 0;

                const bool isMouse = IsPointerButton(evt->PointerButton);
                const bool needsGeometry = isMouse || evt->Kind == EventKind::Scroll;
                Point32 evtMouse = {};
                bool inBounds = false;
                if (needsGeometry)
                {
                    evtMouse = TransformPoint(evt->Position, elGeo.CumulativeScrollTransform);
                    inBounds = PointInRect(evtMouse, elGeo.BorderRect) && PointInRect(evtMouse, elGeo.ClipRect);
                }

                const u8 btnIdx = isMouse ? (u8)MouseButtonFromPointer(evt->PointerButton) : 0;
                const bool pointerTargetsElement = !needsGeometry || !ctx->PointerRoutingValid || evt->TargetID == element->ID;

                if (isClickable && isMouse && pointerTargetsElement)
                {
                    if (evt->Kind == EventKind::PointerDown && inBounds && hoverAllowed())
                    {
                        if (activates)
                        {
                            ctx->HotID = element->ID;
                            ctx->ActiveID[btnIdx] = element->ID;
                            result.Flags |= (LeftPressed << btnIdx);
                            result.PressPosition = evtMouse;
                            for (u32 i = Context::PRESS_HISTORY_DEPTH - 1; i > 0; --i)
                            {
                                ctx->PressIDHistory[btnIdx][i] = ctx->PressIDHistory[btnIdx][i - 1];
                                ctx->PressTimestampHistory[btnIdx][i] = ctx->PressTimestampHistory[btnIdx][i - 1];
                                ctx->PressPositionHistory[btnIdx][i] = ctx->PressPositionHistory[btnIdx][i - 1];
                            }
                            ctx->PressIDHistory[btnIdx][0] = element->ID;
                            ctx->PressTimestampHistory[btnIdx][0] = evt->TimestampUs;
                            ctx->PressPositionHistory[btnIdx][0] = evtMouse;
                        }
                        taken = true;
                    }
                    else if (evt->Kind == EventKind::PointerUp && ctx->ActiveID[btnIdx] == element->ID)
                    {
                        ctx->ActiveID[btnIdx] = 0;
                        if (!inBounds) ctx->HotID = 0;
                        if (activates)
                        {
                            result.Flags |= (LeftReleased << btnIdx);
                            if (inBounds)
                            {
                                result.Flags |= (LeftClicked << btnIdx);
                                if (MultiPress(ctx, btnIdx, element->ID, 2)) result.Flags |= (LeftDoubleClicked << btnIdx);
                                if (MultiPress(ctx, btnIdx, element->ID, 3)) result.Flags |= (LeftTripleClicked << btnIdx);
                            }
                        }
                        taken = true;
                    }
                }

                if (activates && !elFlags.KeyboardActivatable && keyboardFocus == KeyboardFocusState::Hot
                    && evt->KeyPhase == ::Input::KeyPhase::Press && evt->Kind == EventKind::Action
                    && (evt->Action == Input::Builtins::Get().Accept || evt->Action == Input::Builtins::Get().Activate))
                {
                    SetInputModality(InputModality::Keyboard);
                    result.Flags |= KeyboardPressed;
                    taken = true;
                }

                if (element->Internal.Scrollable && evt->Kind == EventKind::Scroll && pointerTargetsElement
                    && (ctx->PointerRoutingValid || (inBounds && hoverAllowed())))
                {
                    result.ScrollX += ScrollPixelsFromDelta(evt->ScrollDeltaX, evt->ScrollUnit);
                    result.ScrollY += ScrollPixelsFromDelta(evt->ScrollDeltaY, evt->ScrollUnit);
                    taken = true;
                }

                if (taken) ConsumeEvent(evt);
            }
        }

        S_NOINLINE void ProcessKeyboardResultEvents(ElementResult& result, KeyboardFocusState keyboardFocus, bool activates)
        {
            const bool keyboardActive = keyboardFocus == KeyboardFocusState::Active;
            u32 textCapacity = 0;
            for (Event* evt = nullptr; NextEvent(&evt);)
                if (keyboardActive && evt->Kind == EventKind::Text && evt->CodePoint != 0) textCapacity += evt->CodePoint >= 0x10000 ? 2 : 1;

            SString textRun = textCapacity > 0 ? SString_MakeEmpty(GetArena(), textCapacity + 1) : SString{};
            // An element takes one keyboard operation a frame (a run of typed text counts as one);
            // later events are held back in order for the next frame so fast bursts never reorder.
            bool tookOperation = false, tookText = false, deferring = false;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (keyboardActive && evt->Kind == EventKind::Key && evt->IsText)
                {
                    if (deferring) DeferEvent(evt);
                    else ConsumeEvent(evt);
                    continue;
                }
                if (keyboardActive && evt->Kind == EventKind::Text && evt->CodePoint != 0)
                {
                    if (deferring || (tookOperation && !tookText)) { deferring = true; DeferEvent(evt); continue; }
                    SChar units[2];
                    const u32 unitCount = SChar_EncodeUtf16(evt->CodePoint, units);
                    SStringInternal::AppendCounted(textRun, units, unitCount);
                    tookOperation = tookText = true;
                    ConsumeEvent(evt);
                    continue;
                }
                if (evt->Kind != EventKind::Action || evt->ActionScope != Input::ActionScope::ActiveElement) continue;

                const auto& sem = evt->Semantics;
                const bool navigates = keyboardActive && sem.Kind == Input::Semantic::Navigate;
                const bool edits = keyboardActive && sem.Kind == Input::Semantic::Edit;
                const bool submits = keyboardActive && activates && sem.Kind == Input::Semantic::Accept;
                const bool cancels = sem.Kind == Input::Semantic::Cancel;
                if (!navigates && !edits && !submits && !cancels) continue;

                if (deferring || tookOperation) { deferring = true; DeferEvent(evt); continue; }
                tookOperation = true;

                if (navigates) result.Navigate = { true, sem.DeltaUnit, sem.DeltaX, sem.DeltaY, (evt->Modifiers & ::Input::Modifier::Shift) != 0 };
                else if (edits) result.Edit = { true, sem.Op, sem.DeltaUnit, sem.DeltaX };
                else if (submits) { result.Submitted = true; result.SubmitModifiers = evt->Modifiers; }
                else result.Cancelled = true;
                ConsumeEvent(evt);
            }
            result.Text = textRun;
        }

        [[noreturn]] S_NOINLINE void FailUnbalanced(const SChar* builder)
        {
            constexpr u32 c_shown = 8;
            const Element* open[c_shown];
            u32 count = 0;
            for (const Element* el = g_Context->CurrentParent; el && el != g_Context->RootElement; el = VisualParentOf(el))
            {
                if (count < c_shown) open[count] = el;
                ++count;
            }
            SChar message[512];
            SStr_Format(message, S("%s ended with %u element%s still open: "), builder, count, count == 1 ? S("") : S("s"));
            if (count > c_shown) SStr_Append(message, S("... > "));
            for (u32 i = min(count, c_shown); i > 0; --i)
            {
                SStr_Append(message, S("'"));
                SStr_Append(message, open[i - 1]->ID.Text ? open[i - 1]->ID.Text : S("?"));
                SStr_Append(message, i > 1 ? S("' > ") : S("'"));
            }
            SStr_Append(message, S(". A Begin is missing its End: the innermost may be the one, or may have been closed by an End meant for another."));
            S_FAIL(message);
        }

        void ApplyKeyboardScroll()
        {
            const auto& keys = Input::Builtins::Get();
            Element* target = nullptr;
            bool resolved = false;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind != EventKind::Action || evt->KeyPhase == ::Input::KeyPhase::Release) continue;
                const Input::ActionHandle a = evt->Action;
                const bool page = a == keys.MovePageUp || a == keys.MovePageDown || a == keys.Activate;
                const bool edge = a == keys.MoveDocumentStart || a == keys.MoveDocumentEnd || a == keys.MoveLineStart || a == keys.MoveLineEnd;
                const bool line = a == keys.MoveUp || a == keys.MoveDown;
                const bool sideways = a == keys.MoveCharacterPrevious || a == keys.MoveCharacterNext;
                if (!page && !edge && !line && !sideways) continue;

                if (!resolved)
                {
                    const KeyboardFocusInfo focus = GetKeyboardFocus();
                    Element* start = focus.State != KeyboardFocusState::None ? GetElement(focus.TargetID) : GetElement(g_Context->ScrollTargetID);
                    if (!start) start = GetElement(g_Context->ScrollTargetID);
                    for (Element* el = start; el; el = VisualParentOf(el))
                        if (el->OwnsScroll && el->Internal.Scrollable) { target = el; break; }
                    resolved = true;
                }
                if (!target) return;

                const f32 view = (f32)(target->Geometry.ContentRect.Bottom - target->Geometry.ContentRect.Top);
                const f32 step = ScrollPixelsFromDelta(1.0f, ::Input::ScrollUnit::Line);
                const bool back = a == keys.MovePageUp || a == keys.MoveDocumentStart || a == keys.MoveLineStart || a == keys.MoveUp || a == keys.MoveCharacterPrevious;
                f32 x = target->Scroll.TargetX, y = target->Scroll.TargetY;
                if (page) y += (back ? -1.0f : 1.0f) * max(view * 0.875f, step);
                else if (edge) y = back ? 0.0f : (f32)target->Geometry.OverflowSize.Height;
                else if (line) y += back ? -step : step;
                else x += back ? -step : step;
                ScrollTo(target->ID, { (i32)x, (i32)y });
                ConsumeEvent(evt);
            }
        }
    }

    void AddAppBarControlArea(Rect32 area)
    {
        if (g_Context->AppBarControlAreaCount < Context::MAX_APP_BAR_AREAS)
            g_Context->AppBarControlAreas[g_Context->AppBarControlAreaCount++] = area;
    }

    void AddAppBarDragArea(Rect32 area)
    {
        if (g_Context->AppBarDragAreaCount < Context::MAX_APP_BAR_AREAS)
            g_Context->AppBarDragAreas[g_Context->AppBarDragAreaCount++] = area;
    }

    Internal::Context* Internal::Create(SArena* permanentArena, SArena* frameArena, const Theme::AppCatalog& themes)
    {
        Context* ctx = SArena_PushAndZeroStruct(permanentArena, Context);
        ctx->Theme = Theme::Internal::Create(permanentArena, themes);
        Theme::Internal::Bind(ctx->Theme);
        ctx->Settings = Settings::Internal::Create(permanentArena);
        Settings::Internal::Bind(ctx->Settings);
        Settings::Internal::Load();
        ctx->Actions = Input::Internal::Create(permanentArena, { Runtime::Settings::Save, Runtime::Settings::RequestSaveAfterInitialization });
        Input::Internal::Bind(ctx->Actions);
        Runtime::Settings::RegisterSection({ S("hotkeys"), Input::Internal::LoadBindings, Input::Internal::SaveBindings, nullptr });
        Input::Internal::RegisterBuiltins();
        ctx->Overlay = DebugOverlay::Create(permanentArena);
        DebugOverlay::Bind(ctx->Overlay);

        ctx->Arena = permanentArena;
        ctx->OwnerThread = SCurrentThreadId();
        ctx->FrameContext = SArena_PushAndZeroStruct(permanentArena, FrameContext);
        ctx->FrameContext->Arena = frameArena;
        ctx->ElementPool = SSparseSet_Make<Element>(512, "element pool", 16ULL << 30);
        ctx->StringArenas[0] = SArena_MakeSmall("element ids");
        ctx->StringArenas[1] = SArena_MakeSmall("element ids");
        ResizeStringBuckets(ctx, c_initialStringBuckets);
        Bind(ctx);
        return ctx;
    }

    void Internal::CompleteRegistration() { Input::Internal::CompleteRegistration(); }
    void Internal::ShutdownProcess() { TextInternal::Shutdown(); }

    void Internal::Destroy(Context* ctx)
    {
        S_FAIL_IF(SCurrentThreadId() != ctx->OwnerThread, S("UI shutdown belongs to the UI thread"));
        Context* previous = g_Context;
        g_Context = ctx;
        SSparseSet_ForEach(&ctx->ElementPool, [](u64, Element& element) { ReleaseElementData(element); });
        for (u32 i = 0; i < ctx->FrameDropCount; ++i) ::Input::Internal::Drop::Release(ctx->FrameDrops[i]);
        ctx->FrameDropCount = 0;
        g_Context = previous == ctx ? nullptr : previous;
        for (ElementDataPool* pool = ctx->DataPools; pool; pool = pool->Next) SPool_Release(pool->Slots);
        ctx->DataPools = nullptr;
        SArena_Release(&ctx->StringArenas[0]);
        SArena_Release(&ctx->StringArenas[1]);
        SSparseSet_Release(&ctx->ElementPool);
    }

    void Internal::Bind(Context* ctx)
    {
        g_Context = ctx;
        Theme::Internal::Bind(ctx ? ctx->Theme : nullptr);
        Settings::Internal::Bind(ctx ? ctx->Settings : nullptr);
        Input::Internal::Bind(ctx ? ctx->Actions : nullptr);
        DebugOverlay::Bind(ctx ? ctx->Overlay : nullptr);
        if (ctx) Renderer::SetDefaultFont(Theme::FontFamily(), (u16)Theme::FontSize());
    }

    const Rect32* Internal::GetDragAreas(u32* outCount)
    {
        *outCount = g_Context->AppBarDragAreaCount;
        return g_Context->AppBarDragAreas;
    }

    Internal::DropAnswer Internal::GetDropAnswer()
    {
        const auto& drop = g_Context->Drop;
        return { drop.Active && drop.TargetID.IsValid() ? drop.TargetKinds : 0u, drop.EventsRead };
    }

    void BeginFrame(Size32 windowSize, f32 scale, u32 doubleClickTimeMs)
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->FrameDataActive, S("Previous UI frame data was not closed"));
        S_FAIL_IF(SCurrentThreadId() != ctx->OwnerThread, S("UI frames run on the thread that created the context"));
        ctx->FrameDataActive = true;
        ctx->FrameComplete = false;
        ctx->CurrentFrame++;
        Input::Internal::BeginFrame();
        ctx->DoubleClickTimeUs = (u64)doubleClickTimeMs * 1000;

        const f32 dt = Runtime::GetFrameDeltaMs() / 1000.0f;
        const f32 rawRate = (dt > 0.0f && isfinite(dt)) ? 1.0f - powf(2.0f, -60.0f * dt) : 0.0f;
        ctx->AnimRate = Settings::IsMotionReduced() ? 1.0f : max(0.0f, min(rawRate, 1.0f));

        const f32 safeScale = (scale > 0.0f && isfinite(scale)) ? scale : 1.0f;
        ctx->FrameContext->Scale = safeScale;
        ctx->FrameContext->WindowSize = { (u32)(windowSize.Width / safeScale), (u32)(windowSize.Height / safeScale) };
        ctx->FrostEnabled = Settings::IsFrostedLayersEnabled();

        ctx->Events = {};
        const u32 deferredCount = ctx->DeferredEventCount;
        ctx->DeferredEventCount = 0;
        for (u32 i = 0; i < deferredCount; i++) PushEvent(ctx->DeferredEvents[i]);

        ctx->HotID = 0;
        ctx->FrameCursor = Cursor::Arrow;
        for (u8 k = 0; k < Context::MOUSE_BUTTON_COUNT; k++)
            if (ctx->ActiveID[k] != 0 && !ctx->Mouse[k].Down) ctx->ActiveID[k] = 0;
        for (Context::MouseEdges& edges : ctx->Mouse) edges.Pressed = false;

        if (ctx->DragState.Released || ctx->DragState.Cancelled) ctx->DragState = {};
        ctx->DragState.Started = false;
        ctx->DragState.Samples = nullptr;
        ReleaseFrameDrops();

        ctx->FloatingStackDepth = 0;
        ctx->FloatingRootClaimID = 0;
        ctx->CurrentFloatingLayer = Layer::Normal;
        ctx->PointerRoutingValid = false;
        ctx->HoverTarget = nullptr;
        ctx->PressTargetID = ctx->ScrollTargetID = 0;
        ctx->UnconsumedEventMask = 0;
        ctx->FrameModifiers = 0;
    }

    void Build()
    {
        auto* ctx = g_Context;
        Input::Internal::ResolveEvents();
        ctx->CancelPressed = HasRootNavAction(Input::Builtins::Get().Cancel);

        RoutePointerInput();
        ResolveDragInput();
        ResolveDropInput();
        ctx->CancelledNavRootID = 0;
        ProcessKeyboardNavFocus();
        ctx->UnconsumedEventMask = 0;
        ctx->FrameModifiers = 0;
        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            ctx->UnconsumedEventMask |= (1u << (u8)evt->Kind);
            ctx->FrameModifiers |= evt->Modifiers;
        }
        ctx->AppBarControlAreaCount = ctx->AppBarDragAreaCount = ctx->BuiltThisFrame = 0;
        ctx->PreviousKeyboardNavRootID = ctx->KeyboardNavRootID;
        ctx->KeyboardNavRootID = 0;
        ctx->KeyboardNavRootExplicitlyChanged = false;
        ctx->StyleStackDepth = ctx->KeyboardCaptureDepth = 0;
        ctx->CurrentStyle = {};
        ctx->CurrentParent = ctx->CurrentLogicalParent = nullptr;

        const Size32 win = ctx->FrameContext->WindowSize;
        MakeElement(S("__root"), ElementOptions{}.Width(SizePixels(win.Width)).Height(SizePixels(win.Height)).KeyboardNavRootY());
    }

    void EndFrame()
    {
        auto* ctx = g_Context;
        Internal::CheckBalanced(S("The frame's build"));
        S_FAIL_IF(ctx->StyleStackDepth != 0);
        S_FAIL_IF(ctx->KeyboardCaptureDepth != 0);

        Input::Internal::DispatchGlobal();
        ApplyKeyboardScroll();

        if (ctx->Mouse[(u8)MouseButton::Left].Pressed && ctx->ActiveID[(u8)MouseButton::Left] == 0)
        {
            Element* root = SSparseSet_Find(&ctx->ElementPool, ctx->KeyboardNavRootID.Value);
            if (!root) root = ctx->RootElement;
            if (root && root->Behavior.IsKeyboardNavRoot()) ClearKeyboardFocusTarget(root);
        }

        const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();
        const Size32 window = ctx->FrameContext->WindowSize;
        Constraints wc;
        wc.MinWidth = wc.MaxWidth = window.Width;
        wc.MinHeight = wc.MaxHeight = window.Height;

        Perf::SetScope(Perf::NoElement);
        u32 (*perfPlace)(LayoutNode*) = Perf::IsEnabled() ? +[](LayoutNode* n) { return AsElement(n)->PerfPlace; } : nullptr;
        Crash::NotePhase(Crash::Phase::Layout);
        const u64 measureStart = Time::GetHighResTicks();
        LayoutMeasure(ctx->RootElement, wc, GetArena(), perfPlace);
        const u64 arrangeStart = Time::GetHighResTicks();
        const LayoutResult layout = LayoutArrange(ctx->RootElement, GetArena(), ctx->AnimRate);
        if (ctx->Drop.Active && UpdateDropTarget(true) != ctx->Drop.TargetID)
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);

        Crash::NotePhase(Crash::Phase::Render);
        const u64 renderStart = Time::GetHighResTicks();
        if (ctx->RootElement)
        {
            RenderElement(ctx->RootElement);
            if (ctx->CurrentInputModality == InputModality::Keyboard)
                if (Element* focusTarget = ResolveKeyboardFocusTarget())
                    RenderKeyboardFocusOverlayElement(ctx->RootElement, focusTarget, 1.0f);
        }
        const u64 renderEnd = Time::GetHighResTicks();
        Perf::SetScope(Perf::NoElement);
        if (layout.NeedsAnotherFrame) Runtime::RequestNextFrame(Runtime::FrameReason::Animation);

        const f32 measureMs = (f32)((arrangeStart - measureStart) * ticksToMs);
        const f32 arrangeMs = (f32)((renderStart - arrangeStart) * ticksToMs);
        const f32 renderMs = (f32)((renderEnd - renderStart) * ticksToMs);
        Perf::RecordUiPhases(measureMs + arrangeMs, renderMs);
        constexpr f32 kSmoothing = 0.1f;
        ctx->Phases.MeasureMs += (measureMs - ctx->Phases.MeasureMs) * kSmoothing;
        ctx->Phases.ArrangeMs += (arrangeMs - ctx->Phases.ArrangeMs) * kSmoothing;
        ctx->Phases.RenderMs += (renderMs - ctx->Phases.RenderMs) * kSmoothing;

        TextInternal::ReleaseFrameResources();
        PruneKeyboardNavFocus();
        PruneElementPool();
        CompactInternedStrings();
        ctx->FrameComplete = true;
    }

    void DefaultRenderBackground(Element* element)
    {
        const BorderRadius cr = element->Style.BorderRadius;
        const bool frost = IsFrostEnabled();
        const bool frosted = element->Style.Material == Material::Frost && frost;
        const bool onFrost = element->Style.SurfaceMaterial == Material::Frost && frost;

        if (element->Style.HasShadow && Settings::IsShadowsEnabled())
        {
            const bool fillsOwnRect = element->Style.BackgroundColor.A == 255 && !frosted && !onFrost;
            Renderer::DrawShadow(element->Geometry.BorderRect, element->Style.Shadow, cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft, fillsOwnRect);
        }
        if (frosted)
        {
            Renderer::DrawMaterial(element->Geometry.BorderRect, Theme::FrostMaterial(), cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);
            return;
        }
        Color bg = element->Style.BackgroundColor;
        if (bg.A == 0) return;
        if (onFrost)
        {
            const u8 ceiling = (u8)(255.0f * Theme::MaxOverlayOpacity());
            if (bg.A > ceiling) bg.A = ceiling;
        }
        Renderer::FillRect(element->Geometry.BorderRect, bg, cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);
    }

    void DefaultRenderForeground(Element* element)
    {
        const BorderRadius cr = element->Style.BorderRadius;
        const Border bw = element->Layout.Border;
        Renderer::DrawBorder(element->Geometry.BorderRect, Color{}, element->Style.BorderColor, bw.Left, bw.Top, bw.Right, bw.Bottom,
            cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);

        if (!element->Behavior.Hoverable) return;
        if (!element->Behavior.SuppressHoverOverlay)
        {
            const f32 hotT = element->State.SampleHotT();
            if (hotT > 0.0f)
            {
                const f32 hover = hotT * (element->Behavior.Selected ? 0.5f : 1.0f);
                Renderer::FillRect(element->Geometry.BorderRect, Theme::GetColor(Theme::ColorToken::Hover).ScaleAlpha(hover),
                    cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);
            }
        }
        if (!element->Behavior.SuppressPressedOverlay)
        {
            const f32 activeT = element->State.SampleActiveT();
            if (activeT > 0.0f)
            {
                Renderer::FillRect(element->Geometry.BorderRect, Theme::GetColor(Theme::ColorToken::Pressed).ScaleAlpha(activeT),
                    cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);
            }
        }
    }

    Element& MakeElement(const SChar* id, const ElementOptions& options, const ElementType& type)
    {
        S_FAIL_IF(!id || !id[0], S("An element ID is required"));
        Context* ctx = g_Context;
        const u64 textHash = HashString(id);
        u64 idValue = 0;
        Element* element = AcquireElement(ctx, textHash, &idValue);
        const SChar* internedText = element->ID.Text;
        if (!internedText) internedText = InternString(id, textHash);
#if defined(_DEBUG)
        else S_FAIL_IF(SStr_Compare(internedText, id) != 0, S("Element ID hash collision"));
#endif
        return MakeElementImpl(ctx, element, { idValue, internedText }, options, type);
    }

    Element& MakeElement(const SChar* prefix, u64 key, const ElementOptions& options, const ElementType& type)
    {
        S_FAIL_IF(!prefix || !prefix[0], S("A keyed element ID requires a prefix"));
        Context* ctx = g_Context;
        const u64 textHash = HashKeyed(prefix, key);
        u64 idValue = 0;
        Element* element = AcquireElement(ctx, textHash, &idValue);
        const SChar* internedText = element->ID.Text;
        if (!internedText)
        {
            SChar stackBuf[128];
            internedText = InternString(FormatKeyedInto(prefix, key, stackBuf, 128), textHash);
        }
#if defined(_DEBUG)
        else
        {
            SChar stackBuf[128];
            S_FAIL_IF(SStr_Compare(internedText, FormatKeyedInto(prefix, key, stackBuf, 128)) != 0, S("Element ID hash collision"));
        }
#endif
        return MakeElementImpl(ctx, element, { idValue, internedText }, options, type);
    }

    Element* GetElement(ElementID ID) { return SSparseSet_Find(&g_Context->ElementPool, ID.Value); }

    ElementResult ResultFromElement(Element* element)
    {
        auto* ctx = g_Context;
        ElementResult result = {};
        result.Box = element;
        if (!element) return result;

        if (ctx->DragState.SourceID == element->ID)
        {
            if (!EligibleDragSource(element)) { ctx->DragState.Cancelled = true; CancelDrag(element->ID); }
            if (ctx->DragState.Started) result.Flags |= DragStarted;
            if (ctx->DragState.Released || ctx->DragState.Cancelled) result.Flags |= DragEnded;
        }
        if (element->State.IsDropTarget) result.Flags |= DropHovering;
        if (ctx->Drop.DroppedID.IsValid() && ctx->Drop.DroppedID == element->ID) result.Flags |= Dropped;

        const auto& elFlags = element->Behavior;
        const auto& elGeo = element->Geometry;
        const bool anyInteractive = elFlags.MouseClickable || elFlags.Hoverable || elFlags.Draggable || elFlags.Droppable
                                    || elFlags.KeyboardFocusable || element->Internal.Scrollable;
        if (!anyInteractive)
        {
            element->State.KeyboardFocus = KeyboardFocusState::None;
            const Point32 passiveMouse = TransformPoint(ctx->MousePosition, elGeo.CumulativeScrollTransform);
            if (PointInRect(passiveMouse, elGeo.BorderRect) && PointInRect(passiveMouse, elGeo.ClipRect) && IsHoverInputAllowed(element))
                result.Flags |= MouseOver;
            return result;
        }

        const bool isClickable = elFlags.MouseClickable;
        const bool activates = !elFlags.Disabled;
        i8 hoverAllowedCache = -1;
        auto hoverAllowed = [&]() -> bool
        {
            if (hoverAllowedCache < 0) hoverAllowedCache = IsHoverInputAllowed(element) ? 1 : 0;
            return hoverAllowedCache != 0;
        };

        KeyboardFocusState keyboardFocus = KeyboardFocusState::None;
        if (elFlags.KeyboardFocusable || elFlags.IsKeyboardNavRoot())
        {
            if (Element* navRoot = ResolveParentKeyboardNavRoot(element))
                if (navRoot->ID == EffectiveKeyboardNavRootID() && navRoot->State.KeyboardFocusTargetID == element->ID.Value)
                    keyboardFocus = navRoot->State.KeyboardFocusTargetState;
        }

        if (isClickable || element->Internal.Scrollable || keyboardFocus != KeyboardFocusState::None)
        {
            u32 wanted = (1u << (u8)EventKind::InputReset);
            if (isClickable) wanted |= (1u << (u8)EventKind::PointerDown) | (1u << (u8)EventKind::PointerUp);
            if (element->Internal.Scrollable) wanted |= (1u << (u8)EventKind::Scroll);
            if (activates && !elFlags.KeyboardActivatable && keyboardFocus == KeyboardFocusState::Hot)
                wanted |= (1u << (u8)EventKind::Action);

            if ((ctx->UnconsumedEventMask & wanted) != 0)
                ProcessPointerAndScrollEvents(ctx, element, result, keyboardFocus, activates, hoverAllowedCache);
            else
                result.Modifiers |= ctx->FrameModifiers;

            if (keyboardFocus != KeyboardFocusState::None
                && (ctx->UnconsumedEventMask & ((1u << (u8)EventKind::Text) | (1u << (u8)EventKind::Key) | (1u << (u8)EventKind::Action))) != 0)
            {
                ProcessKeyboardResultEvents(result, keyboardFocus, activates);
            }
        }

        if (isClickable && activates)
        {
            for (u8 k = 0; k < Context::MOUSE_BUTTON_COUNT; k++)
            {
                if (ctx->ActiveID[k] != element->ID) continue;
                result.Flags |= (LeftDragging << k);
                if (MultiPress(ctx, k, element->ID, 2)) result.Flags |= (LeftDoubleDragging << k);
                if (MultiPress(ctx, k, element->ID, 3)) result.Flags |= (LeftTripleDragging << k);
            }
        }

        const Point32 mouse = TransformPoint(ctx->MousePosition, elGeo.CumulativeScrollTransform);
        if (PointInRect(mouse, elGeo.BorderRect) && PointInRect(mouse, elGeo.ClipRect) && hoverAllowed())
        {
            result.Flags |= MouseOver;
            if ((isClickable || elFlags.Hoverable) && (!ctx->PointerRoutingValid || ctx->HoverTarget == element)
                && (ctx->HotID == 0 || ctx->HotID == element->ID))
            {
                bool noOtherCapture = true;
                for (u8 k = 0; k < Context::MOUSE_BUTTON_COUNT; k++)
                    if (ctx->ActiveID[k] != 0 && ctx->ActiveID[k] != element->ID) { noOtherCapture = false; break; }
                if (noOtherCapture)
                {
                    ctx->HotID = element->ID;
                    ctx->FrameCursor = element->Style.Cursor;
                    result.Flags |= Hovering;
                }
            }
        }

        if (result.Flags & LeftPressed)
        {
            for (Element* c = element; c; c = VisualParentOf(c))
            {
                if (!c->Behavior.KeyboardFocusable) continue;
                const KeyboardFocusState state = c->Behavior.KeyboardActivatable ? KeyboardFocusState::Active : KeyboardFocusState::Hot;
                if (!ApplyKeyboardFocus(c, state)) continue;
                if (c == element) keyboardFocus = state;
                break;
            }
        }

        auto& st = element->State;
        st.KeyboardFocus = result.KeyboardFocus = keyboardFocus;
        st.IsHot = (ctx->HotID == element->ID);
        st.IsActive = (ctx->ActiveID[(u8)MouseButton::Left] == element->ID) && activates;

        const f32 hotTarget = (st.IsHot && !st.IsActive && st.KeyboardFocus != KeyboardFocusState::Active) ? 1.0f : 0.0f;
        const f32 activeTarget = st.IsActive ? 1.0f : 0.0f;
        const f32 focusTarget = (st.KeyboardFocus != KeyboardFocusState::None && ctx->CurrentInputModality == InputModality::Keyboard) ? 1.0f : 0.0f;
        const f32 rate = ctx->AnimRate;
        auto advance = [rate](f32& value, f32 target) -> bool
        {
            value += rate * (target - value);
            if (fabsf(value - target) <= 0.01f) { value = target; return false; }
            return true;
        };
        st.HotSettling = advance(st.HotT, hotTarget);
        st.ActiveSettling = advance(st.ActiveT, activeTarget);
        st.FocusSettling = advance(st.FocusT, focusTarget);
        return result;
    }

    void RequestStateAnimation() { Runtime::RequestNextFrame(Runtime::FrameReason::Animation); }

    const Element* GetRootElement()
    {
        const Element* root = g_Context ? g_Context->RootElement : nullptr;
        return root && root->State.LastFrameUsed == g_Context->CurrentFrame ? root : nullptr;
    }

    const Element* FindChild(const Element* parent, const SChar* id)
    {
        if (!g_Context || !parent || parent->State.LastFrameUsed != g_Context->CurrentFrame || !id) return nullptr;
        u64 childID = HashCombine(parent->ID.Value, HashString(id));
        if (childID == 0) childID = 1;
        const Element* child = SSparseSet_Find(&g_Context->ElementPool, childID);
        return child && child->State.LastFrameUsed == g_Context->CurrentFrame && VisualParentOf(child) == parent ? child : nullptr;
    }

    void Internal::CheckBalanced(const SChar* builder)
    {
        auto* ctx = g_Context;
        if (ctx->FloatingStackDepth != 0)
        {
            SChar message[160];
            SStr_Format(message, S("%s ended with a floating layer still open: BeginFloatingLayer is missing its EndFloatingLayer."), builder);
            S_FAIL(message);
        }
        if (ctx->CurrentParent != ctx->RootElement) FailUnbalanced(builder);
    }

    void BeginParent(Element* element) { g_Context->CurrentParent = g_Context->CurrentLogicalParent = element; }

    void EndParent()
    {
        auto* ctx = g_Context;
        S_FAIL_IF(!ctx->CurrentParent || ctx->CurrentParent == ctx->RootElement,
            S("An End call has no matching Begin: no element is open. Look for an End called twice, or a Begin that was skipped."));
        ctx->CurrentParent = VisualParentOf(ctx->CurrentParent);
        if (ctx->CurrentLogicalParent) ctx->CurrentLogicalParent = LogicalParentOf(ctx->CurrentLogicalParent);
    }

    Element* GetCurrentParent() { return g_Context->CurrentParent; }

    void BeginFloatingLayer(Layer layer)
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->FloatingStackDepth >= Context::MAX_FLOATING_DEPTH);
        ctx->FloatingStack[ctx->FloatingStackDepth++] = { ctx->CurrentParent, ctx->CurrentLogicalParent, ctx->FloatingRootClaimID, ctx->CurrentFloatingLayer };
        ctx->CurrentParent = ctx->RootElement;
        ctx->CurrentFloatingLayer = layer;
        ctx->FloatingRootClaimID = UINT64_MAX;
    }

    void EndFloatingLayer()
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->FloatingStackDepth == 0, S("EndFloatingLayer has no matching BeginFloatingLayer"));
        if (ctx->CurrentParent != ctx->RootElement) FailUnbalanced(S("A floating layer"));
        const auto& saved = ctx->FloatingStack[--ctx->FloatingStackDepth];
        ctx->FloatingRootClaimID = saved.FloatingRootID;
        ctx->CurrentFloatingLayer = saved.FloatingLayer;
        ctx->CurrentParent = saved.Parent;
        ctx->CurrentLogicalParent = saved.LogicalParent;
    }

    bool SetKeyboardFocus(ElementID key, KeyboardFocusState state) { return ApplyKeyboardFocus(GetElement(key), state); }

    void EnterKeyboardNavRoot(ElementID navRootID)
    {
        Element* root = GetElement(navRootID);
        if (!root || !root->Behavior.IsKeyboardNavRoot()) return;
        Element* parent = ResolveParentKeyboardNavRoot(root);
        if (!parent) return;
        const bool wasActive = parent->State.KeyboardFocusTargetID == root->ID.Value && parent->State.KeyboardFocusTargetState == KeyboardFocusState::Active;
        ActivateKeyboardNavRootChain(root);
        if (!wasActive && root->State.KeyboardFocusTargetState == KeyboardFocusState::None) root->State.KeyboardFocusInitialized = false;
    }

    void ExitKeyboardNavRoot(ElementID navRootID)
    {
        Element* root = GetElement(navRootID);
        if (root && root->Behavior.IsOpaqueKeyboardNavRoot()) RestoreSuspendedKeyboardFocus(root, false);
    }

    bool IsKeyboardNavRootActive(ElementID navRootID)
    {
        Element* root = GetElement(navRootID);
        if (!root || !root->Behavior.IsKeyboardNavRoot()) return false;
        Element* parent = ResolveParentKeyboardNavRoot(root);
        return parent && parent->State.KeyboardFocusTargetID == navRootID.Value && parent->State.KeyboardFocusTargetState == KeyboardFocusState::Active;
    }

    KeyboardFocusInfo GetKeyboardFocus()
    {
        Element* root = SSparseSet_Find(&g_Context->ElementPool, EffectiveKeyboardNavRootID().Value);
        if (!root || !root->Behavior.IsKeyboardNavRoot()) return {};
        return { LiveID(root->State.KeyboardFocusTargetID), root->State.KeyboardFocusTargetState };
    }

    bool IsInActiveKeyboardNavRoot(const Element* element) { return GetActiveKeyboardNavRootDistance(element) >= 0; }

    i32 GetActiveKeyboardNavRootDistance(const Element* element)
    {
        if (!element) return -1;
        Element* navRoot = element->Behavior.IsKeyboardNavRoot() ? const_cast<Element*>(element)
                                                                 : ResolveParentKeyboardNavRoot(const_cast<Element*>(element));
        if (!navRoot) return -1;
        i32 distance = 0;
        for (Element* active = SSparseSet_Find(&g_Context->ElementPool, EffectiveKeyboardNavRootID().Value); active;
             active = ResolveParentKeyboardNavRoot(active), ++distance)
        {
            if (active->ID == navRoot->ID) return distance;
            if (active->Behavior.IsOpaqueKeyboardNavRoot()) return -1;
        }
        return -1;
    }

    void PushInheritedStyle(const InheritedStyle& style)
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->StyleStackDepth >= Context::MAX_STYLE_STACK_DEPTH);
        ctx->StyleStack[ctx->StyleStackDepth++] = ctx->CurrentStyle;
        InheritedStyle& cur = ctx->CurrentStyle;
        cur.Size = style.Size.Or(cur.Size);
        cur.FontColor = style.FontColor.Or(cur.FontColor);
        if (style.FontFamily) cur.FontFamily = style.FontFamily;
        cur.FontSize = style.FontSize.Or(cur.FontSize);
        cur.StyleFlags = style.StyleFlags.Or(cur.StyleFlags);
        cur.TextAlign = style.TextAlign.Or(cur.TextAlign);
        cur.Wrapping = style.Wrapping.Or(cur.Wrapping);
        cur.Overflow = style.Overflow.Or(cur.Overflow);
    }

    void PopInheritedStyle()
    {
        S_FAIL_IF(g_Context->StyleStackDepth == 0);
        g_Context->CurrentStyle = g_Context->StyleStack[--g_Context->StyleStackDepth];
    }

    const InheritedStyle& GetInheritedStyle() { return g_Context->CurrentStyle; }

    void PushEvent(const Event& evt)
    {
        auto* ctx = g_Context;
        Event* e = SArena_PushStruct(ctx->FrameContext->Arena, Event);
        *e = evt;
        e->Next = e->Prev = nullptr;

        const f32 scale = ctx->FrameContext->Scale;
        if (evt.Kind == EventKind::MouseMove)
        {
            ctx->MousePosition = { (i32)(evt.Position.X / scale), (i32)(evt.Position.Y / scale) };
            e->Position = ctx->MousePosition;
        }
        else if (evt.Kind == EventKind::DropEnter || evt.Kind == EventKind::DropMove || evt.Kind == EventKind::Drop)
        {
            e->Position = { (i32)(evt.Position.X / scale), (i32)(evt.Position.Y / scale) };
        }
        else if (evt.Kind == EventKind::Scroll
                 || ((evt.Kind == EventKind::PointerDown || evt.Kind == EventKind::PointerUp) && evt.PointerButton != ::Input::PointerButton::None))
        {
            e->Position = ctx->MousePosition;
        }

        if (evt.DropPayload)
        {
            if (ctx->FrameDropCount < Context::MAX_FRAME_DROPS) ctx->FrameDrops[ctx->FrameDropCount++] = evt.DropPayload;
            else { ::Input::Internal::Drop::Release(evt.DropPayload); e->DropPayload = nullptr; }
        }
        if (evt.Kind == EventKind::InputReset)
        {
            for (ElementID& active : ctx->ActiveID) active = 0;
            for (Context::MouseEdges& edges : ctx->Mouse) edges = {};
        }
        if (IsPointerButton(evt.PointerButton))
        {
            auto& edges = ctx->Mouse[(u8)MouseButtonFromPointer(evt.PointerButton)];
            if (evt.Kind == EventKind::PointerDown) { edges.Pressed = true; edges.Down = true; }
            if (evt.Kind == EventKind::PointerUp) edges.Down = false;
        }

        e->Prev = ctx->Events.Last;
        if (ctx->Events.Last) ctx->Events.Last->Next = e;
        else ctx->Events.First = e;
        ctx->Events.Last = e;
        ctx->Events.Count++;
        ctx->UnconsumedEventMask |= (1u << (u8)e->Kind);
        ctx->FrameModifiers |= e->Modifiers;
    }

    static_assert((u8)MouseButton::Left == 0 && (u8)MouseButton::Middle == 1 && (u8)MouseButton::Right == 2
        && MiddlePressed == (LeftPressed << 1) && RightPressed == (LeftPressed << 2)
        && MiddleDragging == (LeftDragging << 1) && RightDragging == (LeftDragging << 2)
        && MiddleDoubleDragging == (LeftDoubleDragging << 1) && RightDoubleDragging == (LeftDoubleDragging << 2)
        && MiddleTripleDragging == (LeftTripleDragging << 1) && RightTripleDragging == (LeftTripleDragging << 2)
        && MiddleReleased == (LeftReleased << 1) && RightReleased == (LeftReleased << 2)
        && MiddleClicked == (LeftClicked << 1) && RightClicked == (LeftClicked << 2)
        && MiddleDoubleClicked == (LeftDoubleClicked << 1) && RightDoubleClicked == (LeftDoubleClicked << 2)
        && MiddleTripleClicked == (LeftTripleClicked << 1) && RightTripleClicked == (LeftTripleClicked << 2));

    bool NextEvent(Event** evt)
    {
        auto* ctx = g_Context;
        for (Event* cur = *evt ? (*evt)->Next : ctx->Events.First; cur; cur = cur->Next)
        {
            if (ctx->KeyboardCaptureDepth > 0)
            {
                const auto cap = ctx->KeyboardCaptureStack[ctx->KeyboardCaptureDepth - 1];
                const bool reserved = cur->Kind == EventKind::Action ? Input::Internal::IsReservedCaptureAction(cur->Action, cap)
                                                                     : (cur->Kind == EventKind::Key && cur->IsGlobalChord);
                if (reserved) continue;
            }
            *evt = cur;
            return true;
        }
        *evt = nullptr;
        return false;
    }

    void PushKeyboardCapture(ElementID elementId)
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->KeyboardCaptureDepth >= Context::MAX_KEYBOARD_CAPTURE_DEPTH);
        const Element* el = GetElement(elementId);
        ctx->KeyboardCaptureStack[ctx->KeyboardCaptureDepth++] = el ? el->Behavior.KeyboardCapture : Input::KeyboardCapture::None;
    }

    void PopKeyboardCapture()
    {
        S_FAIL_IF(g_Context->KeyboardCaptureDepth == 0);
        g_Context->KeyboardCaptureDepth--;
    }

    void ConsumeEvent(Event* evt)
    {
        if (!evt) return;
        EventQueue& q = g_Context->Events;
        S_FAIL_IF(evt->Prev == evt);
        S_FAIL_IF(q.Count == 0);
        if (evt->Prev) evt->Prev->Next = evt->Next;
        else q.First = evt->Next;
        if (evt->Next) evt->Next->Prev = evt->Prev;
        else q.Last = evt->Prev;
        q.Count--;
        evt->Prev = evt;
    }
    bool CancelPressed() { return g_Context->CancelPressed; }

    Input::NavigateInfo NavigateFromEvent(const Event& evt)
    {
        if (evt.Kind != EventKind::Action || evt.Semantics.Kind != Input::Semantic::Navigate) return {};
        return { true, evt.Semantics.DeltaUnit, evt.Semantics.DeltaX, evt.Semantics.DeltaY, (evt.Modifiers & ::Input::Modifier::Shift) != 0 };
    }

    Point32 GetMousePosition() { return g_Context->MousePosition; }
    Point32 GetMousePositionInScrollSpace(const Element* el) { return TransformPoint(g_Context->MousePosition, el->Geometry.CumulativeScrollTransform); }
    ElementID GetHotID() { return LiveID(g_Context->HotID); }
    ElementID GetActiveID(MouseButton button) { return LiveID(g_Context->ActiveID[(u8)button]); }
    bool IsMouseButtonDown(MouseButton button) { return (u32)button < Context::MOUSE_BUTTON_COUNT && g_Context->Mouse[(u8)button].Down; }

    void ScrollTo(ElementID scrollableID, Transform32 target)
    {
        Element* el = GetElement(scrollableID);
        if (!el) return;
        el->Scroll.TargetX = (f32)max(0, min(target.TranslateX, (i32)el->Geometry.OverflowSize.Width));
        el->Scroll.TargetY = (f32)max(0, min(target.TranslateY, (i32)el->Geometry.OverflowSize.Height));
    }

    bool ScrollIntoView(ElementID id, ElementID outermost)
    {
        Element* el = GetElement(id);
        if (!el) return false;
        Rect32 rect = el->Geometry.BorderRect;
        for (Element* scroller = VisualParentOf(el); scroller; scroller = VisualParentOf(scroller))
        {
            if (scroller->Internal.Scrollable)
            {
                const Rect32 view = scroller->Geometry.ContentRect;
                const i32 viewSize[2] = { view.Right - view.Left, view.Bottom - view.Top };
                if (viewSize[0] <= 0 || viewSize[1] <= 0) return false;

                i32 scrolled[2] = { scroller->Scroll.Transform.TranslateX, scroller->Scroll.Transform.TranslateY };
                if (scroller->OwnsScroll)
                {
                    const i32 start[2] = { rect.Left - view.Left, rect.Top - view.Top };
                    const i32 end[2] = { rect.Right - view.Left, rect.Bottom - view.Top };
                    for (u8 axis = 0; axis < 2; ++axis)
                    {
                        i32 to = (i32)(axis == 0 ? scroller->Scroll.TargetX : scroller->Scroll.TargetY);
                        if (start[axis] < to || end[axis] - start[axis] > viewSize[axis]) to = start[axis];
                        else if (end[axis] > to + viewSize[axis]) to = end[axis] - viewSize[axis];
                        scrolled[axis] = to;
                    }
                    ScrollTo(scroller->ID, { scrolled[0], scrolled[1] });
                    scrolled[0] = (i32)scroller->Scroll.TargetX;
                    scrolled[1] = (i32)scroller->Scroll.TargetY;
                }
                rect = { rect.Left - scrolled[0], rect.Top - scrolled[1], rect.Right - scrolled[0], rect.Bottom - scrolled[1] };
                const Rect32 p = scroller->Geometry.PaddingRect;
                rect = { clamp(rect.Left, p.Left, p.Right), clamp(rect.Top, p.Top, p.Bottom),
                    clamp(rect.Right, p.Left, p.Right), clamp(rect.Bottom, p.Top, p.Bottom) };
            }
            if (scroller->ID == outermost) break;
        }
        return true;
    }

    void ReportScrollEnds(Element* el, bool atTop, bool atBottom, bool atLeft, bool atRight)
    {
        if (el) el->ScrollEnds = (u8)((atTop ? 1 : 0) | (atBottom ? 2 : 0) | (atLeft ? 4 : 0) | (atRight ? 8 : 0));
    }

    f32 ScrollPixelsFromDelta(f32 delta, ::Input::ScrollUnit unit)
    {
        constexpr u16 c_wheelLinePixelsDesign = 60;
        return unit == ::Input::ScrollUnit::Line ? delta * (f32)Sp(c_wheelLinePixelsDesign) : delta;
    }

    ScrollAxes ScrollableAxes(const Element* el)
    {
        if (!el || !el->Internal.Scrollable) return ScrollAxes::None;
        ScrollAxes axes = ScrollAxes::None;
        if (el->Geometry.OverflowSize.Width > 0) axes = axes | ScrollAxes::Horizontal;
        if (el->Geometry.OverflowSize.Height > 0) axes = axes | ScrollAxes::Vertical;
        return axes;
    }

    WheelDelta ResolveWheelDelta(const Event& event, ScrollAxes available)
    {
        if (available == ScrollAxes::None) return {};
        const f32 x = ScrollPixelsFromDelta(event.ScrollDeltaX, event.ScrollUnit);
        const f32 y = ScrollPixelsFromDelta(event.ScrollDeltaY, event.ScrollUnit);
        const bool h = HasAxis(available, ScrollAxes::Horizontal);
        const bool v = HasAxis(available, ScrollAxes::Vertical);
        if (h && !v) return { x != 0.0f ? x : y, 0.0f };
        if (!h) return { 0.0f, y };
        if (x == 0.0f && (event.Modifiers & ::Input::Modifier::Shift) != 0) return { y, 0.0f };
        return { x, y };
    }

    void CancelDrag(ElementID id)
    {
        if (!id.IsValid() || !g_Context || g_Context->DragState.SourceID != id) return;
        auto& drag = g_Context->DragState;
        if (!drag.Released) drag.Cancelled = true;
        drag.DragID = 0;
        if (g_Context->ActiveID[(u8)MouseButton::Left] == id) g_Context->ActiveID[(u8)MouseButton::Left] = 0;
        if (g_Context->HotID == id) g_Context->HotID = 0;
        for (Event* e = nullptr; NextEvent(&e);)
            if (e->TargetID == id && e->PointerButton == ::Input::PointerButton::Left && (e->Kind == EventKind::PointerDown || e->Kind == EventKind::PointerUp))
                ConsumeEvent(e);
        Runtime::RequestNextFrame(Runtime::FrameReason::Input);
    }

    DropState GetDropState()
    {
        const auto& d = g_Context->Drop;
        return { d.Active, d.Position, d.Summary, LiveID(d.TargetID) };
    }

    const ::Input::DropPayload* GetDropPayload(ElementID id)
    {
        return id.IsValid() && g_Context->Drop.DroppedID == id ? g_Context->Drop.Payload : nullptr;
    }

    DragState GetDragState(ElementID id)
    {
        const auto& d = g_Context->DragState;
        return !id.IsValid() || d.SourceID == id ? d : DragState{};
    }

    void SetDragStartValue(ElementID id, f32 value)
    {
        if (id.IsValid() && g_Context->DragState.SourceID == id) g_Context->DragState.DragStartValue = value;
    }

    SArena* GetArena() { return g_Context->FrameContext->Arena; }
    SArena* GetPermanentArena() { return g_Context->Arena; }
    Size32 GetWindowSize() { return g_Context->FrameContext->WindowSize; }
    Layer GetCurrentFloatingLayer() { return g_Context->CurrentFloatingLayer; }
    bool IsFrostEnabled() { return g_Context->FrostEnabled; }
    Cursor GetFrameCursor() { return g_Context->FrameCursor; }
    u32 GetCurrentFrame() { return g_Context->CurrentFrame; }
    bool IsKeyboardModality() { return g_Context && g_Context->CurrentInputModality == InputModality::Keyboard; }
    bool WasKeyboardNavRootCancelled(ElementID id) { return g_Context && id.IsValid() && g_Context->CancelledNavRootID == id; }
    bool Internal::IsFrameRendering() { return g_Context && g_Context->FrameDataActive && !g_Context->FrameComplete; }
    f32 GetAnimationRate() { return g_Context->AnimRate; }
    u32 GetElementPoolCount() { return SSparseSet_Count(&g_Context->ElementPool); }
    u32 GetElementPoolCapacity() { return g_Context->ElementPool.DenseCapacity; }
    PhaseTimings GetPhaseTimings() { return g_Context->Phases; }

    void ValidateElementData(const Element& element, const ElementType& type)
    {
        S_FAIL_IF(!g_Context || SCurrentThreadId() != g_Context->OwnerThread, S("Element data belongs to the UI thread"));
        S_FAIL_IF(!g_Context->FrameDataActive || element.State.LastFrameUsed != g_Context->CurrentFrame,
            S("Element data is outside its frame lifetime"));
        if (element.Type != &type || (type.DataSize > 0 && !element.Data)) [[unlikely]]
        {
            SChar message[384];
            SStr_Format(message, S("Expected a '%s' element, but '%s' is a '%s'. When this is a component's End, the element open is not the one it began: a Begin and End are unbalanced."),
                type.Name, element.ID.Text ? element.ID.Text : S("?"), element.Type ? element.Type->Name : S("?"));
            S_FAIL(message);
        }
    }

    void EndFrameData()
    {
        S_FAIL_IF(!g_Context || SCurrentThreadId() != g_Context->OwnerThread, S("UI frames run on the thread that created the context"));
        g_Context->FrameDataActive = g_Context->FrameComplete = false;
    }

    const SChar* KeyedID(const SChar* prefix, u64 key)
    {
        S_FAIL_IF(!prefix || !prefix[0], S("A keyed element ID requires a prefix"));
        return FormatKeyedInto(prefix, key, nullptr, 0);
    }

    SString CopyFrameString(SString value)
    {
        const u32 len = value.Data ? SString_Length(value) : 0;
        return SString_Make(GetArena(), len + 1, len ? SString_Cstr(value) : S(""), len);
    }

    const SChar* CopyFrameText(const SChar* text)
    {
        if (!text) return nullptr;
        const u32 len = SStr_Length(text);
        SChar* copy = (SChar*)SArena_Alloc(GetArena(), ((size_t)len + 1) * sizeof(SChar), alignof(SChar));
        memcpy(copy, text, ((size_t)len + 1) * sizeof(SChar));
        return copy;
    }

    Json::Value CaptureString(SArena* arena, SString value)
    {
        const u32 len = value.Data ? SString_Length(value) : 0;
        SChar* copy = (SChar*)SArena_Alloc(arena, ((size_t)len + 1) * sizeof(SChar), alignof(SChar));
        if (len) memcpy(copy, SString_Cstr(value), len * sizeof(SChar));
        copy[len] = 0;
        Json::Value r = {};
        r.Type = Json::Type::String;
        r.StringValue = { copy, len };
        return r;
    }

    Json::Value CaptureColor(SArena* arena, Color c)
    {
        SChar text[10];
        SStr_Format(text, S("#%02x%02x%02x%02x"), c.R, c.G, c.B, c.A);
        return Json::MakeString(arena, text);
    }

    Json::Value CaptureIcon(SArena* arena, const Icons::Icon& icon)
    {
        if (!icon) return Json::MakeNull();
        if (Image::IsValid(icon.Bitmap)) return Json::MakeString(arena, S("image"));
        const u32 value = Icons::GetValue(icon);
        if (Icons::GetCatalog(icon) == Icons::Catalog::Semantic)
            if (const SChar* name = Icons::GetName((Icons::Id)value)) return Json::MakeString(arena, name);
        SChar text[32];
        SStr_Format(text, S("catalog:%u:0x%x"), (u32)Icons::GetCatalog(icon), value);
        return Json::MakeString(arena, text);
    }

    namespace
    {
        struct CaptureCtx
        {
            SArena* Arena;
            bool Defaults = false;

            void Set(Json::Value* o, const SChar* k, Json::Value v) const { Json::ObjectSet(Arena, o, k, v); }

            Json::Value ID(ElementID id) const
            {
                if (!id.IsValid()) return Json::MakeNull();
                SChar text[19];
                SStr_Format(text, S("0x%016llx"), (unsigned long long)id.Value);
                return Json::MakeString(Arena, text);
            }

            Json::Value Rect(Rect32 r) const
            {
                Json::Value o = Json::MakeObject(Arena, 4);
                Set(&o, S("x"), Json::MakeNumber(r.Left));
                Set(&o, S("y"), Json::MakeNumber(r.Top));
                Set(&o, S("width"), Json::MakeNumber(r.Right - r.Left));
                Set(&o, S("height"), Json::MakeNumber(r.Bottom - r.Top));
                return o;
            }

            template <u32 N> void Name(Json::Value* o, const SChar* k, const SChar* const (&names)[N], u32 v) const
            {
                if (Defaults) v = 0;
                else if (!v) return;
                Set(o, k, Json::MakeString(Arena, v < N ? names[v] : S("unknown")));
            }

            void Flag(Json::Value* o, const SChar* k, bool v) const
            {
                if (v || Defaults) Set(o, k, Json::MakeBool(!Defaults));
            }

            void Num(Json::Value* o, const SChar* k, f64 v, f64 fb = 0) const
            {
                if (Defaults) v = fb;
                else if (v == fb) return;
                Set(o, k, Json::MakeNumber(v));
            }

            void Col(Json::Value* o, const SChar* k, Color c) const
            {
                if (Defaults) c = {};
                else if (!c.A) return;
                Set(o, k, CaptureColor(Arena, c));
            }

            void SizeField(Json::Value* o, const SChar* k, Size s) const
            {
                if (Defaults) { Set(o, k, Json::MakeNumber(0)); return; }
                Json::Value v;
                if (s.Kind == SizeKind::Fit) v = Json::MakeString(Arena, S("fit"));
                else if (s.Kind == SizeKind::Fill) v = Json::MakeString(Arena, S("fill"));
                else if (s.Kind == SizeKind::Percent) { SChar t[8]; SStr_Format(t, S("%u%%"), (u32)s.Value); v = Json::MakeString(Arena, t); }
                else { if (!s.Value) return; v = Json::MakeNumber(s.Value); }
                Set(o, k, v);
            }

            template <typename T> void FourSides(Json::Value* o, const SChar* k, const T (&vals)[4], T autoVal, T zeroVal) const
            {
                auto encode = [&](T v) { return v == autoVal ? Json::MakeString(Arena, S("auto")) : Json::MakeNumber(v); };
                if (Defaults) { Set(o, k, encode(zeroVal)); return; }
                if (vals[0] == zeroVal && vals[1] == zeroVal && vals[2] == zeroVal && vals[3] == zeroVal) return;
                if (vals[0] == vals[1] && vals[1] == vals[2] && vals[2] == vals[3]) { Set(o, k, encode(vals[0])); return; }
                Json::Value sides = Json::MakeArray(Arena, 4);
                for (T s : vals) Json::ArrayPush(Arena, &sides, encode(s));
                Set(o, k, sides);
            }

            Json::Value Transform(Transform32 t) const
            {
                Json::Value r = Json::MakeObject(Arena, 4);
                Num(&r, S("translateX"), t.TranslateX); Num(&r, S("translateY"), t.TranslateY);
                Num(&r, S("scaleX"), t.ScaleX, 1);      Num(&r, S("scaleY"), t.ScaleY, 1);
                return r;
            }

            Json::Value Layout(const LayoutSpec& s) const
            {
                Json::Value l = Json::MakeObject(Arena, 8);
                struct SizeEntry { const SChar* K; Size V; };
                for (const SizeEntry& e : { SizeEntry{ S("width"), s.Width }, { S("height"), s.Height },
                         { S("minWidth"), s.MinWidth }, { S("maxWidth"), s.MaxWidth }, { S("minHeight"), s.MinHeight }, { S("maxHeight"), s.MaxHeight } })
                    SizeField(&l, e.K, e.V);
                struct EdgeEntry { const SChar* K; Edges V; };
                for (const EdgeEntry& e : { EdgeEntry{ S("margin"), s.Margin }, { S("padding"), s.Padding }, { S("border"), s.Border } })
                {
                    const u16 v[4] = { e.V.Top, e.V.Right, e.V.Bottom, e.V.Left };
                    FourSides<u16>(&l, e.K, v, UINT16_MAX, 0);
                }
                const i16 iv[4] = { s.Inset.Top, s.Inset.Right, s.Inset.Bottom, s.Inset.Left };
                FourSides<i16>(&l, S("inset"), iv, InsetAuto, InsetAuto);
                const bool row = s.Direction == FlexDirection::Row;
                Num(&l, S("rowGap"), row ? s.CrossGap : s.Gap);
                Num(&l, S("columnGap"), row ? s.Gap : s.CrossGap);
                Num(&l, S("flexGrow"), s.FlexGrow);
                Num(&l, S("flexShrink"), s.FlexShrink, 1);
                constexpr const SChar* dirs[] = { S("column"), S("row"), S("columnReverse"), S("rowReverse") };
                constexpr const SChar* just[] = { S("start"), S("end"), S("center"), S("spaceBetween"), S("spaceAround"), S("spaceEvenly") };
                constexpr const SChar* items[] = { S("start"), S("end"), S("center"), S("stretch"), S("baseline") };
                constexpr const SChar* self[] = { S("auto"), S("start"), S("end"), S("center"), S("stretch"), S("baseline") };
                constexpr const SChar* content[] = { S("stretch"), S("start"), S("end"), S("center"), S("spaceBetween"), S("spaceAround"), S("spaceEvenly") };
                constexpr const SChar* ovf[] = { S("visible"), S("auto"), S("hidden"), S("scroll") };
                constexpr const SChar* pos[] = { S("relative"), S("absolute") };
                constexpr const SChar* wraps[] = { S("nowrap"), S("wrap") };
                Name(&l, S("flexDirection"), dirs, (u32)s.Direction + (s.Reverse ? 2u : 0u));
                Name(&l, S("justifyContent"), just, (u32)s.JustifyContent);
                Name(&l, S("alignItems"), items, (u32)s.AlignItems);
                Name(&l, S("alignSelf"), self, (u32)s.AlignSelf);
                Name(&l, S("alignContent"), content, (u32)s.AlignContent);
                Name(&l, S("overflow"), ovf, (u32)s.Overflow);
                Name(&l, S("position"), pos, (u32)s.Position);
                Name(&l, S("flexWrap"), wraps, s.Wrap ? 1u : 0u);
                Flag(&l, S("ignoresParentScroll"), s.IgnoresParentScroll);
                return l;
            }

            Json::Value Style(const ElementStyle& s) const
            {
                Json::Value r = Json::MakeObject(Arena, 6);
                Col(&r, S("backgroundColor"), s.BackgroundColor);
                Col(&r, S("borderColor"), s.BorderColor);
                const BorderRadius& rad = s.BorderRadius;
                if (Defaults || (rad.TopLeft == rad.TopRight && rad.TopRight == rad.BottomRight && rad.BottomRight == rad.BottomLeft))
                    Num(&r, S("borderRadius"), rad.TopLeft);
                else
                {
                    Json::Value c = Json::MakeArray(Arena, 4);
                    for (u16 v : { rad.TopLeft, rad.TopRight, rad.BottomRight, rad.BottomLeft }) Json::ArrayPush(Arena, &c, Json::MakeNumber(v));
                    Set(&r, S("borderRadius"), c);
                }
                Num(&r, S("opacity"), s.Opacity, 1);
                constexpr const SChar* layers[] = { S("normal"), S("raised"), S("overlay"), S("drag"), S("chrome"), S("popup"), S("modal"), S("debug") };
                constexpr const SChar* cursors[] = { S("arrow"), S("iBeam"), S("hand"), S("sizeNS"), S("sizeWE"), S("sizeNWSE"), S("sizeNESW"), S("sizeAll"), S("wait"), S("notAllowed") };
                constexpr const SChar* mats[] = { S("solid"), S("frost") };
                static_assert(sizeof(layers) / sizeof(layers[0]) == (u32)Layer::Count && sizeof(cursors) / sizeof(cursors[0]) == (u32)Cursor::Count);
                Name(&r, S("layer"), layers, (u32)s.Layer);
                Name(&r, S("cursor"), cursors, (u32)s.Cursor);
                Name(&r, S("material"), mats, (u32)s.Material);
                if (s.HasShadow || Defaults)
                {
                    Json::Value sh = Json::MakeObject(Arena, 5);
                    Set(&sh, S("color"), CaptureColor(Arena, Defaults ? Color{} : s.Shadow.ShadowColor));
                    Num(&sh, S("blurRadius"), s.Shadow.BlurRadius);
                    Num(&sh, S("offsetX"), s.Shadow.OffsetX);
                    Num(&sh, S("offsetY"), s.Shadow.OffsetY);
                    Num(&sh, S("spread"), s.Shadow.Spread);
                    Set(&r, S("boxShadow"), sh);
                }
                return r;
            }

            Json::Value Behavior(const ElementBehavior& b) const
            {
                Json::Value f = Json::MakeObject(Arena, 4);
                struct FlagEntry { const SChar* K; u32 V; };
                for (const FlagEntry& e : { FlagEntry{ S("disabled"), b.Disabled }, { S("selected"), b.Selected },
                         { S("clickable"), b.MouseClickable }, { S("hoverable"), b.Hoverable }, { S("draggable"), b.Draggable },
                         { S("droppable"), b.Droppable }, { S("keyboardFocusable"), b.KeyboardFocusable },
                         { S("keyboardActivatable"), b.KeyboardActivatable }, { S("skipTabOrder"), b.SkipTabOrder },
                         { S("hideScrollbar"), b.HideScrollbar } })
                    Flag(&f, e.K, e.V != 0);
                return f;
            }

            Json::Value State(const ElementState& st) const
            {
                constexpr const SChar* focusNames[] = { S("none"), S("hot"), S("active") };
                Json::Value r = Json::MakeObject(Arena, 3);
                Flag(&r, S("hot"), st.IsHot);
                Flag(&r, S("active"), st.IsActive);
                Flag(&r, S("dropTarget"), st.IsDropTarget);
                Name(&r, S("keyboardFocus"), focusNames, (u32)st.KeyboardFocus);
                return r;
            }

            Json::Value Scroll(f64 x, f64 y, f64 ow, f64 oh, f64 tx, f64 ty) const
            {
                Json::Value sc = Json::MakeObject(Arena, 6);
                Set(&sc, S("x"), Json::MakeNumber(x));
                Set(&sc, S("y"), Json::MakeNumber(y));
                Set(&sc, S("overflowWidth"), Json::MakeNumber(ow));
                Set(&sc, S("overflowHeight"), Json::MakeNumber(oh));
                Num(&sc, S("targetX"), tx, x);
                Num(&sc, S("targetY"), ty, y);
                return sc;
            }
        };

        bool SameRect(Rect32 a, Rect32 b) { return a.Left == b.Left && a.Top == b.Top && a.Right == b.Right && a.Bottom == b.Bottom; }

        void StripDefaults(Json::Value* data, const Json::Value* defaults, const SChar* type)
        {
            if (!Json::IsObject(data)) return;
            u32 kept = 0;
            for (u32 i = 0; i < data->ObjectValue.Count; ++i)
            {
                Json::Member& m = data->ObjectValue.Members[i];
                const Json::Value* fb = Json::Get(defaults, m.Key);
                if (!fb)
                {
                    SChar msg[256];
                    SStr_Format(msg, S("%s data has a field, %s, that its default data lacks: CaptureData must write every field"), type, m.Key);
                    S_FAIL(msg);
                }
                if (Json::IsObject(&m.Value) && Json::IsObject(fb)) { StripDefaults(&m.Value, fb, type); if (!m.Value.ObjectValue.Count) continue; }
                else if (Json::Equal(&m.Value, fb)) continue;
                data->ObjectValue.Members[kept++] = m;
            }
            data->ObjectValue.Count = kept;
        }

        bool ChildrenOverflow(const Element& el)
        {
            const Rect32 box = el.Geometry.PaddingRect;
            for (const Element* c = FirstChildOf(&el); c; c = NextSiblingOf(c))
            {
                if (c->Layout.Position == Position::Absolute) continue;
                const Rect32 r = c->Geometry.BorderRect;
                if (r.Left < box.Left || r.Top < box.Top || r.Right > box.Right || r.Bottom > box.Bottom) return true;
            }
            return false;
        }

        struct CapturedElement { const Element* Source; u16 Depth; Json::Value Data; const Json::Value* Defaults; };

        const Json::Value* OwnName(const Json::Value& data)
        {
            for (const SChar* key : { S("label"), S("title"), S("text") })
                if (const Json::Value* v = Json::Get(&data, key); v && Json::IsString(v) && v->StringValue.Length) return v;
            return nullptr;
        }

        const Json::Value* OwnIcon(const Json::Value& data)
        {
            const Json::Value* v = Json::Get(&data, S("icon"));
            return v && Json::IsString(v) ? v : nullptr;
        }

        Json::Value AccessibleName(SArena* arena, const CapturedElement* cap, u32 count, u32 index)
        {
            const Element& el = *cap[index].Source;
            if (!el.Behavior.MouseClickable && !el.Behavior.KeyboardFocusable) return Json::MakeNull();
            if (const Json::Value* own = OwnName(cap[index].Data)) return *own;

            constexpr u32 c_maxName = 160;
            SChar* text = (SChar*)SArena_Alloc(arena, (c_maxName + 1) * sizeof(SChar), alignof(SChar));
            u32 len = 0;
            const Json::Value* icon = OwnIcon(cap[index].Data);
            for (u32 i = index + 1; i < count && cap[i].Depth > cap[index].Depth && len < c_maxName;)
            {
                const Json::Value* part = OwnName(cap[i].Data);
                if (!part) { if (!icon) icon = OwnIcon(cap[i].Data); ++i; continue; }
                if (len) text[len++] = u' ';
                const u32 take = min(part->StringValue.Length, c_maxName - min(len, c_maxName));
                memcpy(text + len, part->StringValue.Chars, take * sizeof(SChar));
                len += take;
                const u16 depth = cap[i].Depth;
                for (++i; i < count && cap[i].Depth > depth; ++i) {}
            }
            if (!len) return icon ? *icon : Json::MakeNull();
            text[len] = 0;
            Json::Value r = {};
            r.Type = Json::Type::String;
            r.StringValue = { text, len };
            return r;
        }

        Json::Value CaptureElement(const CaptureCtx& w, const Element& el, Rect32 viewport, Json::Value data, Json::Value name,
            const Json::Value* dataDefaults)
        {
            SArena* arena = w.Arena;
            Json::Value r = Json::MakeObject(arena, 14);
            auto field = [&](const SChar* key, Json::Value v)
            {
                if (!Json::IsObject(&v) || v.ObjectValue.Count) Json::ObjectSet(arena, &r, key, v);
            };
            field(S("id"), Json::MakeString(arena, el.ID.Text));
            field(S("elementId"), w.ID(el.ID));
            field(S("type"), Json::MakeString(arena, el.Type->Name));
            if (Json::IsString(&name)) field(S("name"), name);
            const Element* parent = LogicalParentOf(&el);
            const Element* vp = VisualParentOf(&el);
            if (parent) field(S("parent"), w.ID(parent->ID));
            if (vp && vp != parent) field(S("visualParent"), w.ID(vp->ID));

            const Rect32 border = WindowRect(&el, el.Geometry.BorderRect);
            const Rect32 content = WindowRect(&el, el.Geometry.ContentRect);
            const Rect32 hit = RectIntersection(HitRect(&el), viewport);
            Json::Value geo = Json::MakeObject(arena, 4);
            Json::ObjectSet(arena, &geo, S("border"), w.Rect(border));
            if (!SameRect(content, border)) Json::ObjectSet(arena, &geo, S("content"), w.Rect(content));
            if (!SameRect(hit, border)) Json::ObjectSet(arena, &geo, S("hit"), w.Rect(hit));
            if (!el.VisualTransform.IsIdentity()) Json::ObjectSet(arena, &geo, S("transform"), w.Transform(el.VisualTransform));
            field(S("geometry"), geo);
            field(S("layout"), w.Layout(el.Layout));
            field(S("style"), w.Style(el.Style));
            field(S("behavior"), w.Behavior(el.Behavior));
            field(S("state"), w.State(el.State));
            if (el.Internal.Scrollable)
            {
                field(S("scroll"), w.Scroll(el.Scroll.PositionX, el.Scroll.PositionY, el.Geometry.OverflowSize.Width,
                    el.Geometry.OverflowSize.Height, el.Scroll.TargetX, el.Scroll.TargetY));
            }

            Json::Value diag = Json::MakeArray(arena, 2);
            auto diagnose = [&](const SChar* code) { Json::ArrayPush(arena, &diag, Json::MakeString(arena, code)); };
            const bool emptyW = border.Right <= border.Left, emptyH = border.Bottom <= border.Top;
            const bool empty = emptyW || emptyH;
            const bool zeroW = el.Layout.Width.Kind == SizeKind::Pixels && el.Layout.Width.Value == 0 && el.Layout.FlexGrow == 0;
            const bool zeroH = el.Layout.Height.Kind == SizeKind::Pixels && el.Layout.Height.Value == 0 && el.Layout.FlexGrow == 0;
            bool inherited = false;
            if (vp)
            {
                const Rect32 pb = WindowRect(vp, vp->Geometry.BorderRect);
                inherited = pb.Right <= pb.Left || pb.Bottom <= pb.Top || !SameRect(RectIntersection(HitRect(vp), viewport), pb);
            }
            if (!inherited)
            {
                if (empty && !((!emptyW || zeroW) && (!emptyH || zeroH))) diagnose(S("zeroSize"));
                else if (!empty && hit.Right <= hit.Left) diagnose(S("clipped"));
                else if (!empty && !SameRect(hit, border)) diagnose(S("partiallyClipped"));
            }
            if (!empty && !el.Internal.Scrollable && ChildrenOverflow(el)) diagnose(S("overflow"));
            if (const Json::Value* trunc = Json::Get(&data, S("truncated")); trunc && Json::AsBool(trunc)) diagnose(S("truncated"));
            if (diag.ArrayValue.Count) field(S("diagnostics"), diag);

            StripDefaults(&data, dataDefaults, el.Type->Name);
            field(S("data"), data);
            return r;
        }
    }

    FrameSnapshot CaptureFrame(SArena* destination)
    {
        S_FAIL_IF(!g_Context || !destination || destination == g_Context->FrameContext->Arena,
            S("Frame capture requires a separate destination arena"));
        S_FAIL_IF(SCurrentThreadId() != g_Context->OwnerThread || !g_Context->FrameDataActive || !g_Context->FrameComplete,
            S("Frame capture requires a completed UI frame, on the context's thread"));

        const CaptureCtx w = { destination, false };
        constexpr const SChar* c_focusNames[] = { S("none"), S("hot"), S("active") };
        FrameSnapshot snap = { g_Context->CurrentFrame, Json::MakeObject(destination, 12) };
        Json::ObjectSet(destination, &snap.Root, S("schemaVersion"), Json::MakeNumber(2));
        Json::ObjectSet(destination, &snap.Root, S("frame"), Json::MakeNumber(snap.Frame));
        Json::ObjectSet(destination, &snap.Root, S("width"), Json::MakeNumber(GetWindowSize().Width));
        Json::ObjectSet(destination, &snap.Root, S("height"), Json::MakeNumber(GetWindowSize().Height));
        Json::ObjectSet(destination, &snap.Root, S("scale"), Json::MakeNumber(g_Context->FrameContext->Scale));
        Json::ObjectSet(destination, &snap.Root, S("coordinateSpace"), Json::MakeString(destination, S("logical")));
        Json::ObjectSet(destination, &snap.Root, S("hot"), w.ID(GetHotID()));
        Json::ObjectSet(destination, &snap.Root, S("active"), w.ID(GetActiveID(MouseButton::Left)));
        const KeyboardFocusInfo focus = GetKeyboardFocus();
        Json::ObjectSet(destination, &snap.Root, S("focus"), w.ID(focus.TargetID));
        Json::ObjectSet(destination, &snap.Root, S("focusState"), Json::MakeString(destination, c_focusNames[(u32)focus.State < 3 ? (u32)focus.State : 0]));

        Json::Value pointer = Json::MakeObject(destination, 6);
        Json::ObjectSet(destination, &pointer, S("x"), Json::MakeNumber(g_Context->MousePosition.X));
        Json::ObjectSet(destination, &pointer, S("y"), Json::MakeNumber(g_Context->MousePosition.Y));
        Json::Value buttons = Json::MakeObject(destination, 3);
        Json::ObjectSet(destination, &buttons, S("left"), Json::MakeBool(IsMouseButtonDown(MouseButton::Left)));
        Json::ObjectSet(destination, &buttons, S("middle"), Json::MakeBool(IsMouseButtonDown(MouseButton::Middle)));
        Json::ObjectSet(destination, &buttons, S("right"), Json::MakeBool(IsMouseButtonDown(MouseButton::Right)));
        Json::ObjectSet(destination, &pointer, S("buttons"), buttons);
        Json::ObjectSet(destination, &pointer, S("hover"), w.ID(g_Context->HoverTarget ? g_Context->HoverTarget->ID : ElementID{}));
        Json::ObjectSet(destination, &pointer, S("press"), w.ID(g_Context->PressTargetID));
        Json::ObjectSet(destination, &pointer, S("scroll"), w.ID(g_Context->ScrollTargetID));
        Json::ObjectSet(destination, &snap.Root, S("pointer"), pointer);

        Json::Value dropJson = Json::MakeNull();
        if (const auto& d = g_Context->Drop; d.Active)
        {
            dropJson = Json::MakeObject(destination, 8);
            Json::ObjectSet(destination, &dropJson, S("x"), Json::MakeNumber(d.Position.X));
            Json::ObjectSet(destination, &dropJson, S("y"), Json::MakeNumber(d.Position.Y));
            constexpr const SChar* c_kindNames[] = { S("files"), S("virtualFiles"), S("urls"), S("text"), S("html"), S("image") };
            static_assert(::Input::DropKind::Files == 1 && ::Input::DropKind::Image == 1 << 5);
            Json::Value kinds = Json::MakeArray(destination, 6);
            for (u32 i = 0; i < 6; ++i)
                if (d.Summary.Kinds & (1u << i)) Json::ArrayPush(destination, &kinds, Json::MakeString(destination, c_kindNames[i]));
            Json::ObjectSet(destination, &dropJson, S("kinds"), kinds);
            Json::ObjectSet(destination, &dropJson, S("fileCount"), Json::MakeNumber(d.Summary.FileCount));
            Json::ObjectSet(destination, &dropJson, S("virtualFileCount"), Json::MakeNumber(d.Summary.VirtualFileCount));
            Json::ObjectSet(destination, &dropJson, S("target"), w.ID(d.TargetID));
            Json::ObjectSet(destination, &dropJson, S("hit"), w.ID(d.HitID));
        }
        Json::ObjectSet(destination, &snap.Root, S("drop"), dropJson);

        const u32 cap = SSparseSet_Count(&g_Context->ElementPool);
        auto* captured = SArena_PushArrayNoZero<CapturedElement>(destination, cap);
        auto* types = SArena_PushArrayNoZero<const ElementType*>(destination, cap);
        auto* typeDefaults = SArena_PushArrayNoZero<Json::Value>(destination, cap);
        u32 typeCount = 0, count = 0;
        TraversePreOrder(GetRootElement(), [&](const Element* el, u16 depth)
        {
            S_FAIL_IF(count >= cap, S("Frame capture found more elements than the pool holds"));
            ValidateElementData(*el, *el->Type);
            u32 t = 0;
            while (t < typeCount && types[t] != el->Type) ++t;
            if (t == typeCount)
            {
                void* initial = el->Type->DataSize > 0 ? SArena_Alloc(destination, el->Type->DataSize, el->Type->DataAlignment) : nullptr;
                if (initial) el->Type->Initialize(initial);
                types[typeCount] = el->Type;
                typeDefaults[typeCount++] = el->Type->Capture(initial, destination);
            }
            captured[count++] = { el, depth, el->Type->Capture(el->Data, destination), &typeDefaults[t] };
            return true;
        });

        const Rect32 viewport = { 0, 0, (i32)GetWindowSize().Width, (i32)GetWindowSize().Height };
        Json::Value elements = Json::MakeArray(destination, count);
        for (u32 i = 0; i < count; ++i)
            Json::ArrayPush(destination, &elements,
                CaptureElement(w, *captured[i].Source, viewport, captured[i].Data, AccessibleName(destination, captured, count, i), captured[i].Defaults));
        Json::ObjectSet(destination, &snap.Root, S("elements"), elements);

        const CaptureCtx d = { destination, true };
        Json::Value geoDef = Json::MakeObject(destination, 4);
        for (const SChar* k : { S("border"), S("content"), S("hit") }) Json::ObjectSet(destination, &geoDef, k, d.Rect({}));
        Json::ObjectSet(destination, &geoDef, S("transform"), d.Transform({}));
        Json::Value elDef = Json::MakeObject(destination, 15);
        for (const SChar* k : { S("id"), S("type") }) Json::ObjectSet(destination, &elDef, k, Json::MakeString(destination, S("")));
        for (const SChar* k : { S("elementId"), S("name"), S("parent"), S("visualParent") }) Json::ObjectSet(destination, &elDef, k, Json::MakeNull());
        Json::ObjectSet(destination, &elDef, S("geometry"), geoDef);
        Json::ObjectSet(destination, &elDef, S("layout"), d.Layout({}));
        Json::ObjectSet(destination, &elDef, S("style"), d.Style({}));
        Json::ObjectSet(destination, &elDef, S("behavior"), d.Behavior({}));
        Json::ObjectSet(destination, &elDef, S("state"), d.State({}));
        Json::ObjectSet(destination, &elDef, S("scroll"), d.Scroll(0, 0, 0, 0, 0, 0));
        Json::ObjectSet(destination, &elDef, S("diagnostics"), Json::MakeArray(destination, 0));
        Json::ObjectSet(destination, &elDef, S("data"), Json::MakeObject(destination, 0));
        snap.ElementDefaults = elDef;

        snap.DataDefaults = Json::MakeObject(destination, typeCount);
        for (u32 i = 0; i < typeCount; ++i) Json::ObjectSet(destination, &snap.DataDefaults, types[i]->Name, typeDefaults[i]);
        return snap;
    }

    PropertyLookup FindProperty(const FrameSnapshot& snapshot, const Json::Value* element, const Json::Value* path)
    {
        struct PropertyAlias { const SChar* Section; const SChar* Key; const SChar* Target; };
        constexpr PropertyAlias c_aliases[] = {
            { nullptr, S("visualParent"), S("parent") },
            { S("geometry"), S("content"), S("border") },
            { S("geometry"), S("hit"), S("border") },
            { S("scroll"), S("targetX"), S("x") },
            { S("scroll"), S("targetY"), S("y") },
        };
        auto memberOf = [](const Json::Value* o, const SChar* k) { return o ? Json::Get(o, k) : nullptr; };

        const Json::Value* actual = element;
        const Json::Value* known = &snapshot.ElementDefaults;
        const u32 count = path && Json::IsArray(path) ? path->ArrayValue.Count : 0;
        for (u32 i = 0; i < count; ++i)
        {
            const SChar* key = Json::AsString(&path->ArrayValue.Items[i]);
            const Json::Value* knownChild = memberOf(known, key);
            if (i == 0 && !SStr_Compare(key, S("data")))
            {
                const Json::Value* type = memberOf(element, S("type"));
                knownChild = type && Json::IsString(type) ? memberOf(&snapshot.DataDefaults, Json::AsString(type)) : nullptr;
            }
            const Json::Value* actualChild = memberOf(actual, key);
            for (const PropertyAlias& a : c_aliases)
            {
                if (actualChild || i > 1 || SStr_Compare(a.Key, key)) continue;
                if (i == 0 ? !a.Section : a.Section && !SStr_Compare(a.Section, Json::AsString(&path->ArrayValue.Items[0])))
                    actualChild = memberOf(actual, a.Target);
            }
            if (!actualChild && !knownChild) return { nullptr, known, i };
            actual = actualChild;
            known = knownChild;
        }
        return { actual ? actual : known, known, count };
    }
}
