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

        enum class InputModality : u8
        {
            Pointer,
            Keyboard,
        };
        void SetInputModality(InputModality modality);

        S_FORCEINLINE bool IsPointerButton(::Input::PointerButton button)
        {
            return button == ::Input::PointerButton::Left || button == ::Input::PointerButton::Middle
                   || button == ::Input::PointerButton::Right;
        }
        S_FORCEINLINE MouseButton MouseButtonFromPointer(::Input::PointerButton button)
        {
            switch (button)
            {
            case ::Input::PointerButton::Middle:
                return MouseButton::Middle;
            case ::Input::PointerButton::Right:
                return MouseButton::Right;
            default:
                return MouseButton::Left;
            }
        }
        S_FORCEINLINE bool IsActionPress(Event* evt, Input::ActionHandle action)
        {
            return evt->Kind == EventKind::Action && evt->Action == action;
        }

        S_FORCEINLINE bool IsUnmodified(Event* evt)
        {
            constexpr u16 c_blocking = ::Input::Modifier::Control | ::Input::Modifier::Alt | ::Input::Modifier::Super;
            return ((evt->Modifiers & ~evt->ConsumedModifiers) & c_blocking) == 0;
        }

        S_FORCEINLINE bool TakeRootNavAction(Input::ActionHandle action, bool requireUnmodified = true)
        {
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (!IsActionPress(evt, action)) continue;
                if (requireUnmodified && !IsUnmodified(evt)) continue;
                SetInputModality(InputModality::Keyboard);
                ConsumeEvent(evt);
                return true;
            }

            return false;
        }

        S_FORCEINLINE bool HasRootNavAction(Input::ActionHandle action)
        {
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (IsActionPress(evt, action)) return true;
            }

            return false;
        }

        S_FORCEINLINE Input::ActionHandle RootNavActivationAction()
        {
            const Input::Builtins::Handles& builtins = Input::Builtins::Get();
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind != EventKind::Action) continue;
                if (evt->KeyPhase != ::Input::KeyPhase::Press) continue;
                if (evt->Action == builtins.Accept || evt->Action == builtins.Activate)
                {
                    return evt->Action;
                }
            }

            return {};
        }

        S_FORCEINLINE bool IsKeyboardNavCandidate(Element* el, Element* scope)
        {
            return el != scope && el->Behavior.KeyboardFocusable && el->State.LastFrameUsed + 1 >= GetCurrentFrame();
        }

        S_FORCEINLINE bool IsTabStop(Element* el, Element* scope) { return IsKeyboardNavCandidate(el, scope) && !el->Behavior.SkipTabOrder; }

        S_FORCEINLINE bool IsNestedKeyboardNavRoot(Element* el, Element* scope)
        {
            return el != scope && el->Behavior.IsOpaqueKeyboardNavRoot();
        }
        Element* FindFirstKeyboardFocusCandidate(Element* root)
        {
            for (Element* child = FirstChildOf(root); child != nullptr; child = NextSiblingOf(child))
            {
                if (IsKeyboardNavCandidate(child, root))
                {
                    return child;
                }

                if (child->Behavior.IsOpaqueKeyboardNavRoot()) continue;
                Element* descendant = FindFirstKeyboardFocusCandidate(child);
                if (descendant) return descendant;
            }

            return nullptr;
        }

        struct FrameContext
        {
            SArena* Arena = nullptr;
            Size32 WindowSize = {};
            f32 Scale = 1.0f;
        };

        struct EventQueue
        {
            Event* First = nullptr;
            Event* Last = nullptr;
            u32 Count = 0;
        };

        struct ElementDataPool
        {
            const ElementType* Type = nullptr;
            SPool* Slots = nullptr;
            ElementDataPool* Next = nullptr;
        };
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
        struct FloatingEntry
        {
            Element* Parent;
            Element* LogicalParent;
            ElementID FloatingRootID;
            Layer FloatingLayer;
        };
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

        struct InternedString
        {
            InternedString* Next = nullptr;
            u64 Hash = 0;
            const SChar* Text = nullptr;
        };
        InternedString** Strings = nullptr;
        u32 StringBucketCount = 0;
        u32 StringCount = 0;
        SArena StringArenas[2] = {};
        u8 StringArenaIndex = 0;
        size_t StringBytesAfterCompaction = 0;

        // The pool's values never move, so a pointer lasts until the next prune clears this.
        struct
        {
            u64 ID = 0;
            Element* Root = nullptr;
        } NavRootMemo;
        u64 OwnerThread = 0;
        bool FrameDataActive = false;
        bool FrameComplete = false;

        ElementID KeyboardNavRootID = 0;
        ElementID CancelledNavRootID = 0;
        ElementID PreviousKeyboardNavRootID = 0;
        u8 KeyboardNavRootExplicitlyChanged : 1 = false;
        u8 CancelPressed : 1 = false;
        InputModality CurrentInputModality = InputModality::Pointer;

        // Routed pointer state from the previous frame tree. The hover target is one of that tree's
        // elements, so it outlives the prune at the end of this frame and is cleared before the next.
        Element* HoverTarget = nullptr;
        ElementID PressTargetID = 0;
        ElementID ScrollTargetID = 0;
        u8 PointerRoutingValid : 1 = false;
        u32 UnconsumedEventMask = 0;
        u16 FrameModifiers = 0;

        static constexpr u32 MAX_APP_BAR_CONTROL_AREAS = 16;
        Rect32 AppBarControlAreas[MAX_APP_BAR_CONTROL_AREAS] = {};
        u32 AppBarControlAreaCount = 0;

        static constexpr u32 MAX_APP_BAR_DRAG_AREAS = 16;
        Rect32 AppBarDragAreas[MAX_APP_BAR_DRAG_AREAS] = {};
        u32 AppBarDragAreaCount = 0;

        static constexpr u32 MOUSE_BUTTON_COUNT = (u32)MouseButton::COUNT;
        ElementID ActiveID[MOUSE_BUTTON_COUNT] = {};
        ElementID HotID = 0;
        Point32 MousePosition = {};
        struct MouseEdges
        {
            u8 Pressed : 1 = false;
            u8 Down : 1 = false;
        };
        MouseEdges Mouse[MOUSE_BUTTON_COUNT] = {};

        static constexpr u32 PRESS_HISTORY_DEPTH = 3;
        ElementID PressIDHistory[MOUSE_BUTTON_COUNT][PRESS_HISTORY_DEPTH] = {};
        u64 PressTimestampHistory[MOUSE_BUTTON_COUNT][PRESS_HISTORY_DEPTH] = {};
        Point32 PressPositionHistory[MOUSE_BUTTON_COUNT][PRESS_HISTORY_DEPTH] = {};

        EventQueue Events = {};
        // Keyboard events an element held back for the next frame, as it takes one operation a frame.
        static constexpr u32 MAX_DEFERRED_EVENTS = 256;
        Event DeferredEvents[MAX_DEFERRED_EVENTS] = {};
        u32 DeferredEventCount = 0;
        u32 BuiltThisFrame = 0;
        static constexpr u32 MAX_ACTIVE_NAV_ROOTS = 64;
        u64 ActiveNavRoots[MAX_ACTIVE_NAV_ROOTS] = {};
        u32 ActiveNavRootCount = 0;
        u8 ActiveNavRootsOverflowed : 1 = false;
        SSparseSet<Element> ElementPool;
        ElementDataPool* DataPools = nullptr;
    };

    namespace
    {
        ElementDataPool* FindDataPool(const ElementType& type)
        {
            for (auto* pool = g_Context->DataPools; pool; pool = pool->Next)
                if (pool->Type == &type) return pool;
            return nullptr;
        }

        // Each type's payloads have a pool of their own, so a slot is reused by the same type.
        void* AllocateElementData(const ElementType& type)
        {
            if (type.DataSize == 0) return nullptr;
            auto* pool = FindDataPool(type);
            if (!pool)
            {
                pool = SArena_Push<ElementDataPool>(g_Context->Arena);
                pool->Type = &type;
                pool->Slots = SPool_Create({ .Name = "element data", .SlotSize = type.DataSize, .SlotAlignment = type.DataAlignment });
                pool->Next = g_Context->DataPools;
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

        void SetInputModality(InputModality modality)
        {
            if (g_Context->CurrentInputModality == modality) return;
            g_Context->CurrentInputModality = modality;
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        }

        constexpr u64 HashString(const SChar* str, u64 seed = 14695981039346656037ull)
        {
            u64 hash = seed;
            while (*str)
            {
                hash ^= static_cast<u64>(*str++);
                hash *= 1099511628211ull;
            }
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

        constexpr u32 c_initialStringBuckets = 1024;
        constexpr size_t c_internCompactionFloor = 256u * 1024u;

        SArena* StringArena(Context* ctx) { return &ctx->StringArenas[ctx->StringArenaIndex]; }

        void ResizeStringBuckets(Context* ctx, u32 bucketCount)
        {
            auto** buckets = (Context::InternedString**)SArena_Alloc(StringArena(ctx), sizeof(Context::InternedString*) * bucketCount,
                alignof(Context::InternedString*));
            memset(buckets, 0, sizeof(Context::InternedString*) * bucketCount);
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
            {
                if (entry->Hash == hash && SStr_Compare(entry->Text, text) == 0) return entry->Text;
            }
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

        // Stored ids can outlive their element, and their interned text with it, so an id handed
        // out to callers takes its text from the live element.
        ElementID LiveID(ElementID id)
        {
            if (!id.Value) return id;
            Element* element = SSparseSet_Find(&g_Context->ElementPool, id.Value);
            return { id.Value, element ? element->ID.Text : nullptr };
        }

        S_FORCEINLINE void QueuePush(EventQueue* events, Event* evt)
        {
            evt->Next = nullptr;
            evt->Prev = events->Last;
            if (events->Last) events->Last->Next = evt;
            else events->First = evt;
            events->Last = evt;
            events->Count++;
        }

        S_FORCEINLINE void QueueConsume(EventQueue* events, Event* evt)
        {
            if (!evt) return;

            S_FAIL_IF(evt->Prev == evt);
            S_FAIL_IF(events->Count == 0);

            if (evt->Prev)
            {
                evt->Prev->Next = evt->Next;
            }
            else
            {
                events->First = evt->Next;
            }

            if (evt->Next)
            {
                evt->Next->Prev = evt->Prev;
            }
            else
            {
                events->Last = evt->Prev;
            }

            events->Count--;
            evt->Prev = evt;
        }

        S_FORCEINLINE void QueueClear(EventQueue* events)
        {
            events->First = nullptr;
            events->Last = nullptr;
            events->Count = 0;
        }

        enum class ScrollChildren : u8
        {
            All,
            Scrolled,
            Exempt,
        };

        S_FORCEINLINE bool DefersScrollExemptChildren(const Element* element) { return element->Internal.Scrollable && element->HasScrollExemptChild; }

        template <bool Reverse, typename Func> S_FORCEINLINE bool ForEachChildInPaintOrder(Element* element, ScrollChildren which, Func&& visit)
        {
            auto walk = [&](i32 layer) -> bool
            {
                for (Element* child = Reverse ? LastChildOf(element) : FirstChildOf(element); child; child = Reverse ? PrevSiblingOf(child) : NextSiblingOf(child))
                {
                    if (layer >= 0 && (i32)child->Style.Layer != layer) continue;
                    if (which != ScrollChildren::All && (child->Layout.IgnoresParentScroll != 0) != (which == ScrollChildren::Exempt)) continue;
                    if (!visit(child)) return false;
                }
                return true;
            };

            const u8 layerMask = element->ChildLayerMask;
            if ((layerMask & (layerMask - 1)) == 0) return walk(-1);
            for (i32 i = 0; i < (i32)Layer::Count; i++)
            {
                const i32 layer = Reverse ? (i32)Layer::Count - 1 - i : i;
                if ((layerMask & (1u << layer)) && !walk(layer)) return false;
            }
            return true;
        }

        S_FORCEINLINE bool PointerTargetCandidate(Element* element)
        {
            return element->Behavior.MouseClickable || element->Behavior.Hoverable || element->Behavior.Draggable || element->Behavior.Droppable
                   || element->Internal.Scrollable;
        }
        S_FORCEINLINE Rect32 WindowRect(const Element* element, Rect32 rect)
        {
            const ScrollOffset scroll = element->Geometry.CumulativeScrollTransform;
            return TransformRect(rect, ScrollOffset{ -scroll.TranslateX, -scroll.TranslateY });
        }

        template <typename Func> bool TraverseHitOrder(Element* root, Point32 position, Func&& visitor, u16 depth = 0)
        {
            if (root == nullptr) return true;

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
                else if (!ForEachChildInPaintOrder<true>(root, ScrollChildren::All, descend))
                {
                    return false;
                }
            }

            return visitor(root, depth);
        }
        S_FORCEINLINE Rect32 HitRect(const Element* element)
        {
            return WindowRect(element, RectIntersection(element->Geometry.BorderRect, element->Geometry.ClipRect));
        }
        S_FORCEINLINE bool PointHitsElement(Element* element, Point32 position)
        {
            return PointInRect(position, HitRect(element));
        }
        bool IsInAppBarControlArea(Point32 point)
        {
            for (u32 i = 0; i < g_Context->AppBarControlAreaCount; i++)
            {
                if (PointInRect(point, g_Context->AppBarControlAreas[i])) return true;
            }
            return false;
        }
        S_FORCEINLINE bool ShouldDeferToAppBarControl(Element* element, bool mouseInAppBarControl)
        {
            if (!mouseInAppBarControl) return false;
            if (element->State.FloatingRootID != element->ID.Value) return false;
            if (VisualParentOf(element) != g_Context->RootElement) return false;
            return element->Behavior.MouseClickable || element->Behavior.Hoverable;
        }
        S_FORCEINLINE bool MatchesFloatingScope(const Element* element, u64 floatingRootID)
        {
            if (!element) return false;
            if (floatingRootID != 0) return element->State.FloatingRootID == floatingRootID;
            return element->State.FloatingRootID == 0;
        }
        bool IsHoverInputAllowed(const Element* element)
        {
            if (!element) return false;
            if (!g_Context->PointerRoutingValid) return element->State.FloatingRootID == 0;

            for (u8 button = 0; button < Context::MOUSE_BUTTON_COUNT; button++)
            {
                const ElementID id = g_Context->ActiveID[button];
                if (!id.IsValid()) continue;
                Element* active = SSparseSet_Find(&g_Context->ElementPool, id.Value);
                if (active && MatchesFloatingScope(element, active->State.FloatingRootID))
                {
                    return true;
                }
            }

            const Element* hover = g_Context->HoverTarget;
            return MatchesFloatingScope(element, hover ? hover->State.FloatingRootID : 0);
        }

        struct PointerTargets
        {
            Element* Hover = nullptr;
            Element* Press = nullptr;
            Element* Scroll = nullptr;
        };

        PointerTargets FindPointerTargets(Point32 position)
        {
            PointerTargets targets;
            Element* root = g_Context->RootElement;
            bool mouseInAppBarControl = IsInAppBarControlArea(position);

            TraverseHitOrder(root, position,
                [&](Element* element, u16)
                {
                    if (element == root) return true;
                    if (!PointerTargetCandidate(element)) return true;
                    if (!PointHitsElement(element, position)) return true;
                    if (ShouldDeferToAppBarControl(element, mouseInAppBarControl)) return true;

                    if (!targets.Hover) targets.Hover = element;
                    if (!targets.Press && element->Behavior.MouseClickable) targets.Press = element;
                    if (!targets.Scroll && element->Internal.Scrollable
                        && MatchesFloatingScope(element, targets.Hover->State.FloatingRootID))
                    {
                        targets.Scroll = element;
                    }
                    return !(targets.Press && targets.Scroll);
                });

            return targets;
        }

        bool CanScrollToward(const Element* element, const Event& evt)
        {
            if (element->OwnsScroll)
            {
                const WheelDelta d = ResolveWheelDelta(evt, ScrollableAxes(element));
                const f32 maxX = (f32)element->Geometry.OverflowSize.Width;
                const f32 maxY = (f32)element->Geometry.OverflowSize.Height;
                return (d.X < 0.0f && element->Scroll.TargetX > 0.0f) || (d.X > 0.0f && element->Scroll.TargetX < maxX)
                       || (d.Y < 0.0f && element->Scroll.TargetY > 0.0f) || (d.Y > 0.0f && element->Scroll.TargetY < maxY);
            }
            const u8 ends = element->ScrollEnds;
            if (evt.ScrollDeltaY != 0.0f) return !(ends & (evt.ScrollDeltaY < 0.0f ? 1 : 2));
            if (evt.ScrollDeltaX != 0.0f) return !(ends & (evt.ScrollDeltaX < 0.0f ? 4 : 8));
            return false;
        }

        Element* ChainScrollTarget(const PointerTargets& targets, const Event& evt)
        {
            if (!targets.Scroll) return nullptr;
            const u64 floating = targets.Hover ? targets.Hover->State.FloatingRootID : 0;
            for (Element* element = targets.Scroll; element; element = VisualParentOf(element))
            {
                if (!element->Internal.Scrollable) continue;
                if (!MatchesFloatingScope(element, floating)) break;
                if (CanScrollToward(element, evt)) return element;
            }
            return targets.Scroll;
        }

        void RoutePointerInput()
        {
            g_Context->PointerRoutingValid = false;
            g_Context->HoverTarget = nullptr;
            g_Context->PressTargetID = 0;
            g_Context->ScrollTargetID = 0;

            Element* root = g_Context->RootElement;
            if (!root) return;

            g_Context->PointerRoutingValid = true;

            Point32 resolvedAt = g_Context->MousePosition;
            PointerTargets targets = FindPointerTargets(resolvedAt);
            g_Context->HoverTarget = targets.Hover;
            g_Context->PressTargetID = targets.Press ? targets.Press->ID : 0;
            g_Context->ScrollTargetID = targets.Scroll ? targets.Scroll->ID : 0;

            auto targetsAt = [&](Point32 position) -> const PointerTargets&
            {
                if (position.X != resolvedAt.X || position.Y != resolvedAt.Y)
                {
                    resolvedAt = position;
                    targets = FindPointerTargets(position);
                }
                return targets;
            };

            ElementID routedActive[Context::MOUSE_BUTTON_COUNT] = {};
            for (u8 button = 0; button < Context::MOUSE_BUTTON_COUNT; button++)
            {
                routedActive[button] = g_Context->ActiveID[button];
            }

            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (evt->Kind == EventKind::InputReset)
                {
                    for (ElementID& active : routedActive) active = 0;
                    continue;
                }

                if (evt->Kind == EventKind::Scroll)
                {
                    Element* target = ChainScrollTarget(targetsAt(evt->Position), *evt);
                    evt->TargetID = target ? target->ID : 0;
                    continue;
                }

                if (!IsPointerButton(evt->PointerButton)) continue;
                if (evt->Kind != EventKind::PointerDown && evt->Kind != EventKind::PointerUp) continue;

                if (evt->Kind == EventKind::PointerDown)
                {
                    SetInputModality(InputModality::Pointer);
                }

                u8 btnIdx = (u8)MouseButtonFromPointer(evt->PointerButton);
                if (evt->Kind == EventKind::PointerUp && routedActive[btnIdx] != 0)
                {
                    evt->TargetID = routedActive[btnIdx];
                    routedActive[btnIdx] = 0;
                    continue;
                }

                Element* target = targetsAt(evt->Position).Press;
                evt->TargetID = target ? target->ID : 0;
                if (evt->Kind == EventKind::PointerDown)
                {
                    routedActive[btnIdx] = evt->TargetID;
                }
            }
        }

        void BeginDragFrame()
        {
            auto& drag = g_Context->DragState;
            if (drag.Released || drag.Cancelled) drag = {};
            drag.Started = false;
            drag.Samples = nullptr;
        }

        bool EligibleDragSource(const Element* source)
        {
            return source && source->Behavior.Draggable && source->Behavior.MouseClickable && !source->Behavior.Disabled && source->State.LastFrameUsed + 1 >= g_Context->CurrentFrame;
        }

        void ResolveDragInput()
        {
            auto& drag = g_Context->DragState;
            if (drag.DragID.IsValid() && !EligibleDragSource(GetElement(drag.SourceID))) CancelDrag(drag.SourceID);

            DragSample* last = nullptr;
            for (Event* event = nullptr; NextEvent(&event);)
            {
                if (!drag.SourceID.IsValid() && event->Kind == EventKind::PointerDown && event->PointerButton == ::Input::PointerButton::Left && EligibleDragSource(GetElement(event->TargetID)))
                {
                    drag.SourceID = drag.DragID = event->TargetID;
                    drag.PressPosition = drag.Position = event->Position;
                    drag.Started = true;
                    g_Context->ActiveID[(u8)MouseButton::Left] = drag.SourceID;
                }

                if (!drag.DragID.IsValid()) continue;

                if (event->Kind == EventKind::MouseMove || (event->Kind == EventKind::PointerUp && event->PointerButton == ::Input::PointerButton::Left))
                {
                    auto* sample = SArena_PushAndZeroStruct(GetArena(), DragSample);
                    sample->Position = drag.Position = event->Position;
                    if (last) last->Next = sample;
                    else drag.Samples = sample;
                    last = sample;
                    if (event->Kind == EventKind::PointerUp)
                    {
                        drag.Released = true;
                        drag.DragID = 0;
                    }
                }

                if (event->Kind == EventKind::InputReset || (event->Kind == EventKind::Action && event->Semantics.Kind == Input::Semantic::Cancel))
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
            const bool inAppBarControl = IsInAppBarControlArea(position);
            Element* hit = nullptr;
            TraverseHitOrder(root, position,
                [&](Element* element, u16)
                {
                    if (element == root || !PointerTargetCandidate(element) || !PointHitsElement(element, position)) return true;
                    if (ShouldDeferToAppBarControl(element, inAppBarControl)) return true;
                    hit = element;
                    return false;
                });
            if (outHit) *outHit = hit;
            if (!offeredKinds) return nullptr;
            for (Element* element = hit; element && element != root; element = VisualParentOf(element))
            {
                if (element->Behavior.Droppable && !element->Behavior.Disabled
                    && (element->Behavior.DropKinds & offeredKinds) != 0 && PointHitsElement(element, position))
                {
                    return element;
                }
            }
            return nullptr;
        }

        ElementID UpdateDropTarget(bool syncElementState)
        {
            auto& drop = g_Context->Drop;
            const ElementID previousTarget = drop.TargetID;
            Element* hit = nullptr;
            Element* target = drop.Active ? FindDropTarget(drop.Position, drop.Summary.Kinds, &hit) : nullptr;
            drop.TargetID = target ? target->ID : ElementID{};
            drop.TargetKinds = target ? target->Behavior.DropKinds : 0u;
            drop.HitID = hit ? hit->ID : ElementID{};
            if (syncElementState && drop.TargetID != previousTarget)
            {
                if (Element* old = GetElement(previousTarget)) old->State.IsDropTarget = false;
                if (target) target->State.IsDropTarget = true;
            }
            return previousTarget;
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
            const ElementID previousTarget = drop.TargetID;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                switch (evt->Kind)
                {
                case EventKind::DropEnter:
                    drop.Active = true;
                    drop.Summary = evt->DropSummary;
                    drop.Position = evt->Position;
                    break;
                case EventKind::DropMove:
                    drop.Position = evt->Position;
                    break;
                case EventKind::DropLeave:
                    drop.Active = false;
                    break;
                case EventKind::Drop:
                {
                    drop.Active = false;
                    drop.Position = evt->Position;
                    Element* target = evt->DropPayload ? FindDropTarget(evt->Position, evt->DropPayload->Kinds) : nullptr;
                    drop.DroppedID = target ? target->ID : ElementID{};
                    drop.Payload = target ? evt->DropPayload : nullptr;
                    break;
                }
                default:
                    continue;
                }
                drop.EventsRead++;
                ConsumeEvent(evt);
            }

            if (!drop.Active) drop.Summary = {};
            UpdateDropTarget(false);
            if (drop.TargetID != previousTarget || drop.DroppedID.IsValid()) Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        }

        Element* ResolveParentKeyboardNavRoot(Element* element)
        {
            if (!element || element->State.ParentKeyboardNavRootID == 0) return nullptr;
            Context* ctx = g_Context;
            auto& memo = ctx->NavRootMemo;
            const u64 id = element->State.ParentKeyboardNavRootID;
            if (id == memo.ID) return memo.Root;
            Element* root = SSparseSet_Find(&ctx->ElementPool, id);
            if (root) memo = { id, root };
            return root;
        }

        bool IsKeyboardNavRootDescendantOf(Element* root, ElementID ancestorID)
        {
            if (!root || ancestorID == 0) return false;
            for (Element* current = root; current; current = ResolveParentKeyboardNavRoot(current))
            {
                if (current->ID == ancestorID) return true;
            }
            return false;
        }

        ElementID EffectiveKeyboardNavRootID()
        {
            auto* ctx = g_Context;
            if (ctx->KeyboardNavRootExplicitlyChanged)
            {
                return ctx->KeyboardNavRootID;
            }

            Element* currentRoot = SSparseSet_Find(&ctx->ElementPool, ctx->KeyboardNavRootID.Value);
            if (ctx->PreviousKeyboardNavRootID != 0 && !IsKeyboardNavRootDescendantOf(currentRoot, ctx->PreviousKeyboardNavRootID))
            {
                return ctx->PreviousKeyboardNavRootID;
            }
            return ctx->KeyboardNavRootID;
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
            if (!root || !target || state == KeyboardFocusState::None) return false;
            if (target->State.ParentKeyboardNavRootID != root->ID.Value) return false;
            if (requireCurrentFrame)
            {
                if (target->State.LastFrameUsed != g_Context->CurrentFrame) return false;
            }
            else if (target->State.LastFrameUsed + 1 < g_Context->CurrentFrame)
            {
                return false;
            }

            if (state == KeyboardFocusState::Hot) return target->Behavior.KeyboardFocusable;
            return target->Behavior.KeyboardActivatable || target->Behavior.IsKeyboardNavRoot();
        }

        Element* ResolveKeyboardFocusTarget()
        {
            Element* root = SSparseSet_Find(&g_Context->ElementPool, EffectiveKeyboardNavRootID().Value);
            if (!root || !root->Behavior.IsKeyboardNavRoot()) return nullptr;

            Element* target = SSparseSet_Find(&g_Context->ElementPool, root->State.KeyboardFocusTargetID);
            return IsValidKeyboardFocusTarget(root, target, root->State.KeyboardFocusTargetState, false) ? target : nullptr;
        }

        void ClearSuspendedKeyboardFocus(Element* root)
        {
            root->State.ParentKeyboardFocusSuspended = false;
            root->State.SuspendedKeyboardFocusTargetID = 0;
            root->State.SuspendedKeyboardFocusTargetState = KeyboardFocusState::None;
        }

        void ActivateChildKeyboardNavRoot(Element* parent, Element* root)
        {
            if (!parent || !root || !root->Behavior.IsKeyboardNavRoot()) return;

            if (root->Behavior.IsOpaqueKeyboardNavRoot() && !(parent->State.KeyboardFocusTargetID == root->ID.Value && parent->State.KeyboardFocusTargetState == KeyboardFocusState::Active))
            {
                root->State.ParentKeyboardFocusSuspended = true;
                root->State.SuspendedKeyboardFocusTargetID = parent->State.KeyboardFocusTargetID;
                root->State.SuspendedKeyboardFocusTargetState = parent->State.KeyboardFocusTargetState;
            }

            SetKeyboardFocusTarget(parent, root->ID, KeyboardFocusState::Active);
        }

        void ActivateKeyboardNavRootChain(Element* root)
        {
            Element* childRoot = root;
            for (Element* parent = ResolveParentKeyboardNavRoot(childRoot); parent; parent = ResolveParentKeyboardNavRoot(childRoot))
            {
                ActivateChildKeyboardNavRoot(parent, childRoot);
                childRoot = parent;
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

        void ClaimDeepestActiveKeyboardNavRoot(Element* root)
        {
            if (!root) return;

            for (Element *child = root, *parent = ResolveParentKeyboardNavRoot(child); parent; child = parent, parent = ResolveParentKeyboardNavRoot(parent))
            {
                if (parent->State.KeyboardFocusTargetID != child->ID.Value || parent->State.KeyboardFocusTargetState != KeyboardFocusState::Active)
                {
                    return;
                }
            }

            Element* leaf = root;
            for (;;)
            {
                Element* active = SSparseSet_Find(&g_Context->ElementPool, leaf->State.KeyboardFocusTargetID);
                if (leaf->State.KeyboardFocusTargetState != KeyboardFocusState::Active || !active || !active->Behavior.IsKeyboardNavRoot() || active->State.ParentKeyboardNavRootID != leaf->ID.Value)
                {
                    break;
                }
                leaf = active;
            }
            g_Context->KeyboardNavRootID = leaf->ID;
        }

        bool RestoreSuspendedKeyboardFocus(Element* root, bool requireCurrentFrame)
        {
            if (!root || !root->Behavior.IsOpaqueKeyboardNavRoot() || !root->State.ParentKeyboardFocusSuspended)
            {
                return false;
            }

            Element* parent = ResolveParentKeyboardNavRoot(root);
            if (!parent || parent->State.KeyboardFocusTargetID != root->ID.Value || parent->State.KeyboardFocusTargetState != KeyboardFocusState::Active)
            {
                ClearSuspendedKeyboardFocus(root);
                return false;
            }

            Element* target = SSparseSet_Find(&g_Context->ElementPool, root->State.SuspendedKeyboardFocusTargetID);
            if (IsValidKeyboardFocusTarget(parent, target, root->State.SuspendedKeyboardFocusTargetState, requireCurrentFrame))
            {
                SetKeyboardFocusTarget(parent, target->ID, root->State.SuspendedKeyboardFocusTargetState);
            }
            else
            {
                ClearKeyboardFocusTarget(parent);
            }

            ClearSuspendedKeyboardFocus(root);
            ClaimDeepestActiveKeyboardNavRoot(parent);
            g_Context->KeyboardNavRootExplicitlyChanged = true;
            return true;
        }

        struct NavRequest
        {
            bool Next = false;
            bool Previous = false;
            i32 DirX = 0;
            i32 DirY = 0;
        };

        NavRequest TakeNavRequest(const Element* keyboardRoot)
        {
            const Input::Builtins::Handles& builtins = Input::Builtins::Get();
            NavRequest nav;
            if (TakeRootNavAction(builtins.FocusPrevious)) nav.Previous = true;
            else if (TakeRootNavAction(builtins.FocusNext)) nav.Next = true;

            if (keyboardRoot->Behavior.KeyboardNavRootX)
            {
                if (TakeRootNavAction(builtins.MoveCharacterNext))
                {
                    nav.DirX = 1;
                    nav.Next = true;
                }
                else if (TakeRootNavAction(builtins.MoveCharacterPrevious))
                {
                    nav.DirX = -1;
                    nav.Previous = true;
                }
            }

            if (keyboardRoot->Behavior.KeyboardNavRootY)
            {
                if (TakeRootNavAction(builtins.MoveDown))
                {
                    nav.DirY = 1;
                    nav.Next = true;
                }
                else if (TakeRootNavAction(builtins.MoveUp))
                {
                    nav.DirY = -1;
                    nav.Previous = true;
                }
            }
            return nav;
        }

        Rect32 VisibleRect(const Element* el)
        {
            const Rect32& r = el->Geometry.BorderRect;
            const ScrollOffset scroll = el->Geometry.CumulativeScrollTransform;
            return { r.Left - scroll.TranslateX, r.Top - scroll.TranslateY, r.Right - scroll.TranslateX, r.Bottom - scroll.TranslateY };
        }

        Element* ScrollScopeOf(Element* el, Element* root)
        {
            for (Element* p = VisualParentOf(el); p && p != root; p = VisualParentOf(p))
                if (p->Internal.Scrollable) return p;
            return nullptr;
        }

        bool IsInside(Element* el, Element* scope)
        {
            for (Element* p = VisualParentOf(el); p; p = VisualParentOf(p))
                if (p == scope) return true;
            return false;
        }

        Element* FindDirectionalCandidate(Element* keyboardRoot, Element* focusBox, i32 dirX, i32 dirY)
        {
            const Rect32 curRect = VisibleRect(focusBox);
            const i32 curCX = (curRect.Left + curRect.Right) / 2;
            const i32 curCY = (curRect.Top + curRect.Bottom) / 2;
            Element* const scope = ScrollScopeOf(focusBox, keyboardRoot);
            Element* best = nullptr;
            Element* bestInScope = nullptr;
            f32 bestScore = 1e18f;
            f32 bestScopeScore = 1e18f;

            TraversePreOrder(keyboardRoot,
                [&](Element* el, u16) -> bool
                {
                    if (el == keyboardRoot) return true;
                    if (el == focusBox || !IsKeyboardNavCandidate(el, keyboardRoot)) return !el->Behavior.IsKeyboardNavRoot();

                    const Rect32 rect = VisibleRect(el);
                    const i32 dx = (rect.Left + rect.Right) / 2 - curCX;
                    const i32 dy = (rect.Top + rect.Bottom) / 2 - curCY;
                    const bool ahead = !((dirX > 0 && dx <= 0) || (dirX < 0 && dx >= 0) || (dirY > 0 && dy <= 0) || (dirY < 0 && dy >= 0));
                    if (ahead)
                    {
                        const f32 primaryDist = dirX ? (f32)abs(dx) : (f32)abs(dy);
                        const f32 crossDist = dirX ? (f32)abs(dy) : (f32)abs(dx);
                        const bool crossOverlap = dirX ? !(rect.Bottom <= curRect.Top || rect.Top >= curRect.Bottom)
                                                       : !(rect.Right <= curRect.Left || rect.Left >= curRect.Right);
                        const f32 score = primaryDist + (crossOverlap ? 0.0f : crossDist * 4.0f);
                        if (score < bestScore)
                        {
                            bestScore = score;
                            best = el;
                        }
                        if (scope && score < bestScopeScore && IsInside(el, scope))
                        {
                            bestScopeScore = score;
                            bestInScope = el;
                        }
                    }
                    return !el->Behavior.IsKeyboardNavRoot();
                });
            return bestInScope ? bestInScope : best;
        }

        Element* FindNextInTabOrder(Element* tabScope, Element* searchStart)
        {
            for (Element* box = searchStart;;)
            {
                Element* prev = box;
                if (FirstChildOf(box) && !IsNestedKeyboardNavRoot(box, tabScope))
                {
                    box = FirstChildOf(box);
                }
                else
                {
                    for (Element* p = box; p && p != tabScope; p = VisualParentOf(p))
                    {
                        if (NextSiblingOf(p))
                        {
                            box = NextSiblingOf(p);
                            break;
                        }
                        Element* visualParent = VisualParentOf(p);
                        if (visualParent == tabScope || !visualParent)
                        {
                            box = FirstChildOf(tabScope);
                            break;
                        }
                    }
                }
                if (box == prev) return nullptr;
                if (box != searchStart && box != tabScope && IsTabStop(box, tabScope)) return box;
                if (box == searchStart) return nullptr;
            }
        }

        Element* FindPreviousInTabOrder(Element* tabScope, Element* searchStart)
        {
            for (Element* box = searchStart;;)
            {
                Element* prev = box;
                if (PrevSiblingOf(box))
                {
                    box = PrevSiblingOf(box);
                    while (LastChildOf(box) && !IsNestedKeyboardNavRoot(box, tabScope)) box = LastChildOf(box);
                }
                else
                {
                    Element* visualParent = VisualParentOf(box);
                    if (visualParent && visualParent != tabScope)
                    {
                        box = visualParent;
                    }
                    else
                    {
                        box = tabScope;
                        while (LastChildOf(box) && !IsNestedKeyboardNavRoot(box, tabScope)) box = LastChildOf(box);
                    }
                }
                if (box == prev) return nullptr;
                if (box != searchStart && box != tabScope && IsTabStop(box, tabScope)) return box;
                if (box == searchStart) return nullptr;
            }
        }

        bool MoveKeyboardFocus(Element* keyboardRoot, Element* focusBox)
        {
            const NavRequest nav = TakeNavRequest(keyboardRoot);
            if (!nav.Next && !nav.Previous) return false;

            const bool useDirectional = (nav.DirX != 0 || nav.DirY != 0) && focusBox;
            Element* best;
            if (useDirectional)
            {
                best = FindDirectionalCandidate(keyboardRoot, focusBox, nav.DirX, nav.DirY);
            }
            else
            {
                Element* tabScope = keyboardRoot;
                if (keyboardRoot->Behavior.KeyboardNavRootTransparent)
                {
                    if (Element* parentRoot = ResolveParentKeyboardNavRoot(keyboardRoot)) tabScope = parentRoot;
                }
                Element* searchStart = focusBox ? focusBox : tabScope;
                best = nav.Next ? FindNextInTabOrder(tabScope, searchStart) : FindPreviousInTabOrder(tabScope, searchStart);
            }
            if (!best) return false;

            const bool capturesFocusNav = best->Behavior.HasKeyboardCapture(Input::KeyboardCapture::FocusNav);
            const KeyboardFocusState state = !useDirectional && best->Behavior.KeyboardActivatable && !capturesFocusNav && !best->Behavior.IsKeyboardNavRoot() ? KeyboardFocusState::Active : KeyboardFocusState::Hot;
            if (!ApplyKeyboardFocus(best, state)) return false;
            ScrollIntoView(best->ID);
            return true;
        }

        void ActivateFocusedNavRoot(Element* focusBox, Input::ActionHandle activation)
        {
            TakeRootNavAction(activation, false);
            ActivateKeyboardNavRootChain(focusBox);
            if (focusBox->State.KeyboardFocusTargetState != KeyboardFocusState::None) return;

            focusBox->State.KeyboardFocusInitialized = false;
            if (Element* firstCandidate = FindFirstKeyboardFocusCandidate(focusBox)) ApplyKeyboardFocus(firstCandidate, KeyboardFocusState::Hot);
        }

        void HandleKeyboardNavCancel(Element* keyboardRoot)
        {
            const Input::Builtins::Handles& builtins = Input::Builtins::Get();
            Element* parentRoot = ResolveParentKeyboardNavRoot(keyboardRoot);
            const auto entered = [](const Element* parent, const Element* root) {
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
                if (keyboardRoot->Behavior.KeyboardNavRootHoldsCancel) return;
                if (!TakeRootNavAction(builtins.Cancel)) return;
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

            ElementID navRootID = ctx->KeyboardNavRootID;
            if (navRootID == 0) return;

            Element* keyboardRoot = SSparseSet_Find(&ctx->ElementPool, navRootID.Value);
            if (!keyboardRoot) return;

            if (!keyboardRoot->State.KeyboardFocusInitialized)
            {
                keyboardRoot->State.KeyboardFocusInitialized = true;
                if (keyboardRoot->State.KeyboardFocusTargetState == KeyboardFocusState::None)
                {
                    if (Element* firstCandidate = FindFirstKeyboardFocusCandidate(keyboardRoot)) ApplyKeyboardFocus(firstCandidate, KeyboardFocusState::Hot);
                }
            }

            Element* focusBox = SSparseSet_Find(&ctx->ElementPool, keyboardRoot->State.KeyboardFocusTargetID);
            const Input::Builtins::Handles& builtins = Input::Builtins::Get();

            bool restoreActiveFocus = false;
            if (keyboardRoot->State.KeyboardFocusTargetState == KeyboardFocusState::Active && focusBox && !focusBox->Behavior.IsKeyboardNavRoot())
            {
                if (TakeRootNavAction(builtins.ReleaseKeyboardCapture, false))
                {
                    keyboardRoot->State.KeyboardFocusTargetState = KeyboardFocusState::Hot;
                    return;
                }

                const bool capturesCancel = focusBox->Behavior.HasKeyboardCapture(Input::KeyboardCapture::Cancel);
                const bool capturesFocusNav = focusBox->Behavior.HasKeyboardCapture(Input::KeyboardCapture::FocusNav);

                const bool cancelled = !capturesCancel && HasRootNavAction(builtins.Cancel);
                restoreActiveFocus = !cancelled && !capturesFocusNav && (HasRootNavAction(builtins.FocusNext) || HasRootNavAction(builtins.FocusPrevious));

                if (!cancelled && !restoreActiveFocus) return;

                SetInputModality(InputModality::Keyboard);
                keyboardRoot->State.KeyboardFocusTargetState = KeyboardFocusState::Hot;

                if (cancelled) return;
            }

            if (keyboardRoot->State.KeyboardFocusTargetState != KeyboardFocusState::Active)
            {
                const Input::ActionHandle activation = (focusBox && !restoreActiveFocus) ? RootNavActivationAction() : Input::ActionHandle{};
                if (activation && focusBox->Behavior.IsKeyboardNavRoot())
                {
                    ActivateFocusedNavRoot(focusBox, activation);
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

            if (restoreActiveFocus)
            {
                keyboardRoot->State.KeyboardFocusTargetState = KeyboardFocusState::Active;
            }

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
                    if (!target || !RestoreSuspendedKeyboardFocus(target, true))
                    {
                        ClearKeyboardFocusTarget(&el);
                    }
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
            SSparseSet_ForEach(&ctx->ElementPool,
                [&](u64 id, Element& el)
                {
                    if (checkRoot(el)) RegisterActiveNavRoot(id);
                });
        }

        bool PushElementVisualTransform(Element* element)
        {
            if (element->VisualTransform.IsIdentity()) return false;

            Rect32 rect = element->Geometry.BorderRect;
            f32 cx = (f32)(rect.Left + rect.Right) / 2.0f;
            f32 cy = (f32)(rect.Top + rect.Bottom) / 2.0f;
            Renderer::PushMatrix(Matrix3x2::Translation(-cx, -cy) * Matrix3x2::Scale(element->VisualTransform.ScaleX, element->VisualTransform.ScaleY) * Matrix3x2::Translation(cx + (f32)element->VisualTransform.TranslateX, cy + (f32)element->VisualTransform.TranslateY));
            return true;
        }

        Rect32 ElementPaintBounds(const Element* element)
        {
            Rect32 bounds = LayoutMarginRect(element->Geometry);

            if (element->Style.HasShadow)
            {
                const Renderer::ShadowStyle& shadow = element->Style.Shadow;
                const f32 extent = shadow.BlurRadius + shadow.Spread;
                const i32 left = (i32)ceilf(extent - shadow.OffsetX);
                const i32 top = (i32)ceilf(extent - shadow.OffsetY);
                const i32 right = (i32)ceilf(extent + shadow.OffsetX);
                const i32 bottom = (i32)ceilf(extent + shadow.OffsetY);
                bounds.Left -= max(0, left);
                bounds.Top -= max(0, top);
                bounds.Right += max(0, right);
                bounds.Bottom += max(0, bottom);
            }

            constexpr i32 c_focusRingExtent = 2;
            if (element->State.FocusT > 0.0f)
            {
                bounds.Left -= c_focusRingExtent;
                bounds.Top -= c_focusRingExtent;
                bounds.Right += c_focusRingExtent;
                bounds.Bottom += c_focusRingExtent;
            }

            return bounds;
        }

        bool ElementIsClippedOut(const Element* element)
        {
            const Rect32 bounds = ElementPaintBounds(element);
            if (bounds.Right <= bounds.Left || bounds.Bottom <= bounds.Top) return false;

            return !Renderer::LogicalRectIntersectsCurrentClip((f32)bounds.Left, (f32)bounds.Top, (f32)(bounds.Right - bounds.Left), (f32)(bounds.Bottom - bounds.Top));
        }

        S_FORCEINLINE void RenderElement(Element* element)
        {
            if (element == nullptr) return;

            const bool visible = element->Internal.Visible;
            const bool scrollable = element->Internal.Scrollable;
            const bool clipChildren = element->Internal.ClipChildren;
            const f32 opacity = (element->Style.Opacity);
            const bool hasOpacity = opacity < 1.0f;

            if (opacity <= 0.0f || (!visible && (clipChildren || !element->Hierarchy.First)))
            {
                return;
            }

            bool hasVisualTransform = PushElementVisualTransform(element);

            const bool paintsSelf = visible && (element->Geometry.CumulativeVisualTransform.IsIdentity() || !ElementIsClippedOut(element));
            if (!paintsSelf && (clipChildren || !element->Hierarchy.First))
            {
                if (hasVisualTransform) Renderer::PopMatrix();
                return;
            }

            if (hasOpacity)
            {
                Renderer::PushOpacity(opacity);
            }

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

            if (scrollable)
            {
                Renderer::PushMatrix(Matrix3x2::Translation(-(f32)element->Scroll.Transform.TranslateX, -(f32)element->Scroll.Transform.TranslateY));
            }

            const bool deferExempt = DefersScrollExemptChildren(element);
            auto render = [](Element* child)
            {
                RenderElement(child);
                return true;
            };
            ForEachChildInPaintOrder<false>(element, deferExempt ? ScrollChildren::Scrolled : ScrollChildren::All, render);

            if (scrollable)
            {
                Renderer::PopMatrix();
            }

            if (deferExempt) ForEachChildInPaintOrder<false>(element, ScrollChildren::Exempt, render);

            if (clipChildren)
            {
                Renderer::PopClipRect();
            }

            if (paintsSelf && element->Style.RenderForeground)
            {
                Perf::SetScope(element->PerfPlace);
                element->Style.RenderForeground(element);
            }

            if (hasOpacity)
            {
                Renderer::PopOpacity();
            }

            if (hasVisualTransform)
            {
                Renderer::PopMatrix();
            }
        }

        void RenderKeyboardFocusRing(Element* element, f32 opacity)
        {
            if (element->Behavior.SuppressKeyboardFocusRing || element->State.FocusT <= 0.0f || !RectIntersects(element->Geometry.BorderRect, element->Geometry.ClipRect))
            {
                return;
            }

            Chrome::DrawFocusRing(element->Geometry.BorderRect, element->Style.BorderRadius, opacity * element->State.FocusT);
        }

        bool RenderKeyboardFocusOverlayElement(Element* element, Element* focusTarget, f32 opacity)
        {
            if (!element || element->Style.Opacity <= 0.0f || (!element->Internal.Visible && element->Internal.ClipChildren)) return false;

            bool hasVisualTransform = PushElementVisualTransform(element);

            opacity *= element->Style.Opacity;
            bool found = element == focusTarget;
            if (found && element->Internal.Visible)
            {
                RenderKeyboardFocusRing(element, opacity);
            }

            if (!found)
            {
                const bool scrollable = element->Internal.Scrollable;
                const bool deferExempt = DefersScrollExemptChildren(element);
                auto search = [&](Element* child)
                {
                    found = RenderKeyboardFocusOverlayElement(child, focusTarget, opacity);
                    return !found;
                };
                if (scrollable) Renderer::PushMatrix(Matrix3x2::Translation(-(f32)element->Scroll.Transform.TranslateX, -(f32)element->Scroll.Transform.TranslateY));
                ForEachChildInPaintOrder<false>(element, deferExempt ? ScrollChildren::Scrolled : ScrollChildren::All, search);
                if (scrollable) Renderer::PopMatrix();
                if (deferExempt && !found) ForEachChildInPaintOrder<false>(element, ScrollChildren::Exempt, search);
            }

            if (hasVisualTransform) Renderer::PopMatrix();
            return found;
        }

        void RenderKeyboardFocusOverlay()
        {
            if (g_Context->CurrentInputModality != InputModality::Keyboard) return;
            Element* focusTarget = ResolveKeyboardFocusTarget();
            if (!focusTarget) return;
            RenderKeyboardFocusOverlayElement(g_Context->RootElement, focusTarget, 1.0f);
        }

        void Render()
        {
            Element* root = g_Context->RootElement;
            if (!root) return;
            RenderElement(root);
            RenderKeyboardFocusOverlay();
        }

        void PruneElementPool()
        {
            if (g_Context->BuiltThisFrame == SSparseSet_Count(&g_Context->ElementPool))
            {
                g_Context->NavRootMemo = {};
                return;
            }
            u32 currentFrame = g_Context->CurrentFrame;
            SSparseSet_Prune(&g_Context->ElementPool,
                [=](u64, Element& element)
                {
                    bool stale = currentFrame - element.State.LastFrameUsed > 1;
                    if (stale)
                    {
                        Perf::Count(Perf::Counter::ElementsRetired);
                        ReleaseElementData(element);

                        if (g_Context->DragState.DragID == element.ID) CancelDrag(element.ID);
                        if (g_Context->HotID == element.ID) g_Context->HotID = 0;
                        for (u8 k = 0; k < g_Context->MOUSE_BUTTON_COUNT; k++)
                        {
                            if (g_Context->ActiveID[k] == element.ID) g_Context->ActiveID[k] = 0;
                        }
                    }
                    return stale;
                });
            g_Context->NavRootMemo = {};
        }

        void Cleanup()
        {
            TextInternal::ReleaseFrameResources();
            PruneKeyboardNavFocus();
            PruneElementPool();
            CompactInternedStrings();
        }
    }

    void AddAppBarControlArea(Rect32 area)
    {
        if (g_Context->AppBarControlAreaCount >= Context::MAX_APP_BAR_CONTROL_AREAS) return;
        g_Context->AppBarControlAreas[g_Context->AppBarControlAreaCount++] = area;
    }

    void AddAppBarDragArea(Rect32 area)
    {
        if (g_Context->AppBarDragAreaCount >= Context::MAX_APP_BAR_DRAG_AREAS) return;
        g_Context->AppBarDragAreas[g_Context->AppBarDragAreaCount++] = area;
    }

    Internal::Context* Internal::Create(SArena* permanentArena, SArena* frameArena, const Theme::AppCatalog& themes)
    {
        Context* context = SArena_PushAndZeroStruct(permanentArena, Context);
        context->Theme = Theme::Internal::Create(permanentArena, themes);
        Theme::Internal::Bind(context->Theme);
        context->Settings = Settings::Internal::Create(permanentArena);
        Settings::Internal::Bind(context->Settings);
        Settings::Internal::Load();

        context->Actions = Input::Internal::Create(permanentArena, { Runtime::Settings::Save, Runtime::Settings::RequestSaveAfterInitialization });
        Input::Internal::Bind(context->Actions);
        Runtime::Settings::RegisterSection({ S("hotkeys"), Input::Internal::LoadBindings, Input::Internal::SaveBindings, nullptr });
        Input::Internal::RegisterBuiltins();
        context->Overlay = DebugOverlay::Create(permanentArena);
        DebugOverlay::Bind(context->Overlay);

        context->Arena = permanentArena;
        context->OwnerThread = SCurrentThreadId();
        context->FrameContext = SArena_PushAndZeroStruct(permanentArena, FrameContext);
        context->FrameContext->Arena = frameArena;
        context->ElementPool = SSparseSet_Make<Element>(512, "element pool", 16ULL << 30);
        context->StringArenas[0] = SArena_MakeSmall("element ids");
        context->StringArenas[1] = SArena_MakeSmall("element ids");
        ResizeStringBuckets(context, c_initialStringBuckets);
        Bind(context);
        return context;
    }

    void Internal::CompleteRegistration() { Input::Internal::CompleteRegistration(); }

    void Internal::ShutdownProcess() { TextInternal::Shutdown(); }

    void Internal::Destroy(Context* context)
    {
        S_FAIL_IF(SCurrentThreadId() != context->OwnerThread, S("UI shutdown belongs to the UI thread"));
        Context* previous = g_Context;
        g_Context = context;
        SSparseSet_ForEach(&context->ElementPool, [](u64, Element& element)
        {
            ReleaseElementData(element);
        });
        for (u32 i = 0; i < context->FrameDropCount; ++i) ::Input::Internal::Drop::Release(context->FrameDrops[i]);
        context->FrameDropCount = 0;
        g_Context = previous == context ? nullptr : previous;
        for (ElementDataPool* pool = context->DataPools; pool; pool = pool->Next) SPool_Release(pool->Slots);
        context->DataPools = nullptr;
        SArena_Release(&context->StringArenas[0]);
        SArena_Release(&context->StringArenas[1]);
        SSparseSet_Release(&context->ElementPool);
    }

    void Internal::Bind(Context* context)
    {
        g_Context = context;
        Theme::Internal::Bind(context ? context->Theme : nullptr);
        Settings::Internal::Bind(context ? context->Settings : nullptr);
        Input::Internal::Bind(context ? context->Actions : nullptr);
        DebugOverlay::Bind(context ? context->Overlay : nullptr);
        if (context) Renderer::SetDefaultFont(Theme::FontFamily(), (u16)Theme::FontSize());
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
        S_FAIL_IF(g_Context->FrameDataActive, S("Previous UI frame data was not closed"));
        S_FAIL_IF(SCurrentThreadId() != g_Context->OwnerThread, S("UI frames run on the thread that created the context"));
        g_Context->FrameDataActive = true;
        g_Context->FrameComplete = false;
        g_Context->CurrentFrame++;
        Input::Internal::BeginFrame();
        g_Context->DoubleClickTimeUs = (u64)doubleClickTimeMs * 1000;

        f32 dt = Runtime::GetFrameDeltaMs() / 1000.0f;
        const f32 rawRate = (dt > 0.0f && isfinite(dt)) ? 1.0f - powf(2.0f, -60.0f * dt) : 0.0f;
        g_Context->AnimRate = Settings::IsMotionReduced() ? 1.0f : max(0.0f, min(rawRate, 1.0f));

        const f32 safeScale = (scale > 0.0f && isfinite(scale)) ? scale : 1.0f;
        g_Context->FrameContext->Scale = safeScale;
        g_Context->FrameContext->WindowSize = {
            (u32)(windowSize.Width / safeScale),
            (u32)(windowSize.Height / safeScale),
        };

        g_Context->FrostEnabled = Settings::IsFrostedLayersEnabled();

        QueueClear(&g_Context->Events);
        // Events held back last frame come first, ahead of anything that arrived since.
        const u32 deferredCount = g_Context->DeferredEventCount;
        g_Context->DeferredEventCount = 0;
        for (u32 i = 0; i < deferredCount; i++) PushEvent(g_Context->DeferredEvents[i]);
        g_Context->HotID = 0;
        g_Context->FrameCursor = Cursor::Arrow;
        for (u8 k = 0; k < Context::MOUSE_BUTTON_COUNT; k++)
        {
            if (g_Context->ActiveID[k] != 0 && !g_Context->Mouse[k].Down)
            {
                g_Context->ActiveID[k] = 0;
            }
        }

        for (Context::MouseEdges& edges : g_Context->Mouse) edges.Pressed = false;
        BeginDragFrame();
        ReleaseFrameDrops();

        g_Context->FloatingStackDepth = 0;
        g_Context->FloatingRootClaimID = 0;
        g_Context->CurrentFloatingLayer = Layer::Normal;
        g_Context->PointerRoutingValid = false;
        g_Context->HoverTarget = nullptr;
        g_Context->PressTargetID = 0;
        g_Context->ScrollTargetID = 0;
        g_Context->UnconsumedEventMask = 0;
        g_Context->FrameModifiers = 0;
    }

    void Build()
    {
        Input::Internal::ResolveEvents();
        g_Context->CancelPressed = HasRootNavAction(Input::Builtins::Get().Cancel);

        RoutePointerInput();
        ResolveDragInput();
        ResolveDropInput();
        g_Context->CancelledNavRootID = 0;
        ProcessKeyboardNavFocus();
        g_Context->UnconsumedEventMask = 0;
        g_Context->FrameModifiers = 0;
        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            g_Context->UnconsumedEventMask |= (1u << (u8)evt->Kind);
            g_Context->FrameModifiers |= evt->Modifiers;
        }
        g_Context->AppBarControlAreaCount = 0;
        g_Context->AppBarDragAreaCount = 0;
        g_Context->BuiltThisFrame = 0;

        g_Context->PreviousKeyboardNavRootID = g_Context->KeyboardNavRootID;
        g_Context->KeyboardNavRootID = 0;
        g_Context->KeyboardNavRootExplicitlyChanged = false;
        g_Context->StyleStackDepth = 0;
        g_Context->CurrentStyle = {};
        g_Context->KeyboardCaptureDepth = 0;

        auto* frameCtx = g_Context->FrameContext;
        g_Context->CurrentParent = nullptr;
        g_Context->CurrentLogicalParent = nullptr;

        MakeElement(S("__root"), ElementOptions{}
                                     .Width(SizePixels(frameCtx->WindowSize.Width))
                                     .Height(SizePixels(frameCtx->WindowSize.Height))
                                     .KeyboardNavRootY());
    }

    static Element* KeyboardScrollTarget()
    {
        const KeyboardFocusInfo focus = GetKeyboardFocus();
        Element* start = focus.State != KeyboardFocusState::None ? GetElement(focus.TargetID) : nullptr;
        if (!start) start = GetElement(g_Context->ScrollTargetID);
        for (Element* element = start; element; element = VisualParentOf(element))
        {
            if (element->OwnsScroll && element->Internal.Scrollable) return element;
        }
        return nullptr;
    }

    static void ApplyKeyboardScroll()
    {
        const Input::Builtins::Handles& keys = Input::Builtins::Get();
        Element* target = nullptr;
        bool resolved = false;
        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            if (evt->Kind != EventKind::Action || evt->KeyPhase == ::Input::KeyPhase::Release) continue;
            const Input::ActionHandle action = evt->Action;
            const bool page = action == keys.MovePageUp || action == keys.MovePageDown || action == keys.Activate;
            const bool edge = action == keys.MoveDocumentStart || action == keys.MoveDocumentEnd || action == keys.MoveLineStart || action == keys.MoveLineEnd;
            const bool line = action == keys.MoveUp || action == keys.MoveDown;
            const bool sideways = action == keys.MoveCharacterPrevious || action == keys.MoveCharacterNext;
            if (!page && !edge && !line && !sideways) continue;

            if (!resolved)
            {
                target = KeyboardScrollTarget();
                resolved = true;
            }
            if (!target) return;

            const f32 view = (f32)(target->Geometry.ContentRect.Bottom - target->Geometry.ContentRect.Top);
            const f32 step = ScrollPixelsFromDelta(1.0f, ::Input::ScrollUnit::Line);
            const bool back = action == keys.MovePageUp || action == keys.MoveDocumentStart || action == keys.MoveLineStart || action == keys.MoveUp || action == keys.MoveCharacterPrevious;
            f32 x = target->Scroll.TargetX;
            f32 y = target->Scroll.TargetY;
            if (page) y += (back ? -1.0f : 1.0f) * max(view * 0.875f, step);
            else if (edge) y = back ? 0.0f : (f32)target->Geometry.OverflowSize.Height;
            else if (line) y += back ? -step : step;
            else x += back ? -step : step;
            ScrollTo(target->ID, { (i32)x, (i32)y });
            ConsumeEvent(evt);
        }
    }

    void EndFrame()
    {
        Internal::CheckBalanced(S("The frame's build"));
        S_FAIL_IF(g_Context->StyleStackDepth != 0);
        S_FAIL_IF(g_Context->KeyboardCaptureDepth != 0);

        Input::Internal::DispatchGlobal();
        ApplyKeyboardScroll();

        if (g_Context->Mouse[(u8)MouseButton::Left].Pressed && g_Context->ActiveID[(u8)MouseButton::Left] == 0)
        {
            Element* root = SSparseSet_Find(&g_Context->ElementPool, g_Context->KeyboardNavRootID.Value);
            if (!root) root = g_Context->RootElement;
            if (root && root->Behavior.IsKeyboardNavRoot())
            {
                ClearKeyboardFocusTarget(root);
            }
        }

        constexpr f32 kSmoothing = 0.1f;
        const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();

        const Size32 window = g_Context->FrameContext->WindowSize;
        Constraints windowConstraints;
        windowConstraints.MinWidth = windowConstraints.MaxWidth = window.Width;
        windowConstraints.MinHeight = windowConstraints.MaxHeight = window.Height;

        Perf::SetScope(Perf::NoElement);
        u32 (*perfPlace)(LayoutNode*) = nullptr;
        if (Perf::IsEnabled()) perfPlace = [](LayoutNode* node) { return AsElement(node)->PerfPlace; };
        Crash::NotePhase(Crash::Phase::Layout);
        const u64 measureStart = Time::GetHighResTicks();
        LayoutMeasure(g_Context->RootElement, windowConstraints, GetArena(), perfPlace);
        const u64 arrangeStart = Time::GetHighResTicks();
        const LayoutResult layout = LayoutArrange(g_Context->RootElement, GetArena(), g_Context->AnimRate);
        if (g_Context->Drop.Active && UpdateDropTarget(true) != g_Context->Drop.TargetID)
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        Crash::NotePhase(Crash::Phase::Render);
        const u64 renderStart = Time::GetHighResTicks();
        Render();
        const u64 renderEnd = Time::GetHighResTicks();
        Perf::SetScope(Perf::NoElement);

        if (layout.NeedsAnotherFrame) Runtime::RequestNextFrame(Runtime::FrameReason::Animation);

        const f32 measureMs = (f32)((arrangeStart - measureStart) * ticksToMs);
        const f32 arrangeMs = (f32)((renderStart - arrangeStart) * ticksToMs);
        const f32 renderMs = (f32)((renderEnd - renderStart) * ticksToMs);
        Perf::RecordUiPhases(measureMs + arrangeMs, renderMs);
        PhaseTimings& t = g_Context->Phases;
        t.MeasureMs += (measureMs - t.MeasureMs) * kSmoothing;
        t.ArrangeMs += (arrangeMs - t.ArrangeMs) * kSmoothing;
        t.RenderMs += (renderMs - t.RenderMs) * kSmoothing;

        Cleanup();
        g_Context->FrameComplete = true;
    }

    static Color ClampToFrostOpacity(Color color)
    {
        u8 ceiling = (u8)(255.0f * Theme::MaxOverlayOpacity());
        return color.A > ceiling ? Color(color.R, color.G, color.B, ceiling) : color;
    }

    void DefaultRenderBackground(Element* element)
    {
        BorderRadius cr = element->Style.BorderRadius;

        const bool frosted = element->Style.Material == Material::Frost && IsFrostEnabled();
        const bool onFrost = element->Style.SurfaceMaterial == Material::Frost && IsFrostEnabled();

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

        Color bgColor = element->Style.BackgroundColor;
        if (bgColor.A == 0) return;
        if (onFrost) bgColor = ClampToFrostOpacity(bgColor);
        Renderer::FillRect(element->Geometry.BorderRect, bgColor, cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);
    }

    void DefaultRenderForeground(Element* element)
    {
        BorderRadius cr = element->Style.BorderRadius;
        Border bw = element->Layout.Border;

        Color borderColor = element->Style.BorderColor;
        Renderer::DrawBorder(element->Geometry.BorderRect, Color{}, borderColor, bw.Left, bw.Top, bw.Right, bw.Bottom, cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);

        if (element->Behavior.Hoverable && !element->Behavior.SuppressHoverOverlay && element->State.HotT > 0.0f)
        {
            const f32 hover = element->State.HotT * (element->Behavior.Selected ? 0.5f : 1.0f);
            Renderer::FillRect(element->Geometry.BorderRect, Theme::GetColor(Theme::ColorToken::Hover).ScaleAlpha(hover), cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);
        }
        if (element->Behavior.Hoverable && !element->Behavior.SuppressPressedOverlay && element->State.ActiveT > 0.0f)
        {
            Renderer::FillRect(element->Geometry.BorderRect, Theme::GetColor(Theme::ColorToken::Pressed).ScaleAlpha(element->State.ActiveT), cr.TopLeft, cr.TopRight, cr.BottomRight, cr.BottomLeft);
        }
    }

    namespace
    {
        S_FORCEINLINE u64 HashKeyed(const SChar* prefix, u64 key, u64 seed = 14695981039346656037ull)
        {
            u64 hash = HashString(prefix, seed);
            hash ^= static_cast<u64>(u':');
            hash *= 1099511628211ull;
            SChar digits[20];
            u32 digitCount = 0;
            do
            {
                digits[digitCount++] = (SChar)(u'0' + key % 10);
                key /= 10;
            } while (key);
            while (digitCount)
            {
                hash ^= static_cast<u64>(digits[--digitCount]);
                hash *= 1099511628211ull;
            }
            return hash;
        }

        const SChar* FormatKeyedInto(const SChar* prefix, u64 key, SChar* stackBuf, u32 stackCap)
        {
            const u32 prefixLength = SStr_Length(prefix);
            const u32 needed = prefixLength + 22;
            SChar* id = needed <= stackCap ? stackBuf : (SChar*)SArena_Alloc(GetArena(), (size_t)needed * sizeof(SChar), alignof(SChar));
            memcpy(id, prefix, (size_t)prefixLength * sizeof(SChar));
            SChar digits[20];
            u32 digitCount = 0;
            do
            {
                digits[digitCount++] = (SChar)(u'0' + key % 10);
                key /= 10;
            } while (key);
            SChar* out = id + prefixLength;
            *out++ = u':';
            while (digitCount) *out++ = digits[--digitCount];
            *out = 0;
            return id;
        }

        Element& MakeElementImpl(Context* ctx, Element* element, ElementID elementId, const ElementOptions& options, const ElementType& type)
        {
            Crash::NoteElement(elementId.Text, ctx->CurrentParent ? ctx->CurrentParent->ID.Text : nullptr);

            bool wasVisible = element->Internal.Visible;
            bool wasScrollable = element->Internal.Scrollable;
            u32 previousFrameUsed = element->State.LastFrameUsed;
            bool isFirstFrame = (previousFrameUsed == 0) || (ctx->CurrentFrame - previousFrameUsed > 1);
            if (previousFrameUsed == ctx->CurrentFrame)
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

        element->Hierarchy.First = nullptr;
        element->Hierarchy.Last = nullptr;
        element->Hierarchy.Next = nullptr;
        element->Hierarchy.Prev = nullptr;
        element->Hierarchy.Parent = nullptr;
        element->LogicalParent = nullptr;
        element->Hierarchy.ChildCount = 0;
        element->ChildLayerMask = 0;
        element->HasScrollExemptChild = 0;
        element->OwnsScroll = 0;
        element->ScrollEnds = 0;
        element->State.LastFrameUsed = ctx->CurrentFrame;

        {
            const ElementLayout& layoutOpts = options.Layout;
            LayoutSpec& layout = element->Layout;
            layout.Direction = layoutOpts.Direction.Or(FlexDirection::Column);
            layout.Position = layoutOpts.Position.Or(Position::Relative);
            layout.JustifyContent = layoutOpts.JustifyContent.Or(JustifyContent::Start);
            layout.AlignItems = layoutOpts.AlignItems.Or(AlignItems::Stretch);
            layout.AlignSelf = layoutOpts.AlignSelf.Or(AlignSelf::Auto);
            layout.AlignContent = layoutOpts.AlignContent.Or(AlignContent::Stretch);
            layout.Overflow = layoutOpts.Overflow.Or(Overflow::Visible);
            layout.Wrap = layoutOpts.Wrap.Or((u8)0);
            layout.Reverse = layoutOpts.Reverse.Or((u8)0);
            layout.Width = layoutOpts.Width.Or(SizeFit());
            layout.Height = layoutOpts.Height.Or(SizeFit());
            layout.MinWidth = layoutOpts.MinWidth.Or(Size{});
            layout.MinHeight = layoutOpts.MinHeight.Or(Size{});
            layout.MaxWidth = layoutOpts.MaxWidth.Or(Size{});
            layout.MaxHeight = layoutOpts.MaxHeight.Or(Size{});
            layout.Margin = layoutOpts.Margin.Or(Margin{});
            layout.Padding = layoutOpts.Padding.Or(Padding{});
            layout.Border = layoutOpts.Border.Or(Border{});
            layout.Inset = layoutOpts.Inset.Or(Inset{});
            const bool row = layout.Direction == FlexDirection::Row;
            layout.Gap = (row ? layoutOpts.ColumnGap : layoutOpts.RowGap).Or((u16)0);
            layout.CrossGap = (row ? layoutOpts.RowGap : layoutOpts.ColumnGap).Or((u16)0);
            layout.FlexGrow = layoutOpts.FlexGrow.Or((u16)0);
            layout.FlexShrink = layoutOpts.FlexShrink.Or((u8)1);
            layout.IgnoresParentScroll = 0;
        }
        {
            const ElementStyleOptions& renderOpts = options.Style;
            ElementStyle& render = element->Style;
            render.RenderBackground = renderOpts.RenderBackground ? renderOpts.RenderBackground : DefaultRenderBackground;
            render.RenderForeground = renderOpts.RenderForeground ? renderOpts.RenderForeground : DefaultRenderForeground;
            element->Measure = renderOpts.MeasureContent;
            element->HasContentBaseline = 0;
            element->ContentMinHeightIsNatural = 0;
            render.BackgroundColor = renderOpts.BackgroundColor.Or(Color{});
            render.BorderColor = renderOpts.BorderColor.Or(Color{});
            render.BorderRadius = renderOpts.BorderRadius.Or(BorderRadius{});
            render.Material = renderOpts.Material.Or(Material::Solid);
            render.HasShadow = renderOpts.Shadow.Set;
            if (render.HasShadow) render.Shadow = *renderOpts.Shadow;

            Element* parent = ctx->CurrentParent;
            render.SurfaceMaterial = parent ? parent->Style.Material : Material::Solid;
        }
        {
            const ElementBehaviorOptions& flagOpts = options.Behavior;
            ElementBehavior& flags = element->Behavior;
            flags = {};
            flags.Hoverable = flagOpts.Hoverable.Or(false);
            flags.Draggable = flagOpts.Draggable.Or(false);
            flags.HideScrollbar = flagOpts.HideScrollbar.Or(false);
            flags.MouseClickable = flagOpts.MouseClickable.Or(false);
            const u32 dropKinds = flagOpts.DropKinds.Or(0u) & ::Input::DropKind::All;
            flags.DropKinds = dropKinds;
            flags.Droppable = dropKinds != 0;
            flags.KeyboardFocusable = flagOpts.KeyboardFocusable.Or(false);
            flags.KeyboardActivatable = flagOpts.KeyboardActivatable.Or(false);
            if (flags.KeyboardActivatable) flags.KeyboardFocusable = true;
            flags.KeyboardNavRootX = flagOpts.KeyboardNavRootX.Or(false);
            flags.KeyboardNavRootY = flagOpts.KeyboardNavRootY.Or(false);
            flags.KeyboardNavRootTransparent = flagOpts.KeyboardNavRootTransparent.Or(false);
            flags.Disabled = flagOpts.Disabled.Or(false);
            flags.Selected = flagOpts.Selected.Or(false);
            flags.SuppressHoverOverlay = flagOpts.SuppressHoverOverlay.Or(false);
            flags.SuppressPressedOverlay = flagOpts.SuppressPressedOverlay.Or(false);
            flags.SuppressKeyboardFocusRing = flagOpts.SuppressKeyboardFocusRing.Or(false);
            flags.SkipTabOrder = flagOpts.SkipTabOrder.Or(false);
            flags.KeyboardCapture = flagOpts.KeyboardCapture.Or(Input::KeyboardCapture::None);
            if (flags.KeyboardCapture != Input::KeyboardCapture::None)
            {
                flags.KeyboardActivatable = true;
                flags.KeyboardFocusable = true;
            }
        }

        element->State.IsDropTarget = ctx->Drop.Active && ctx->Drop.TargetID == elementId
            && element->Behavior.Droppable && !element->Behavior.Disabled
            && (element->Behavior.DropKinds & ctx->Drop.Summary.Kinds) != 0;
        element->Style.Cursor = options.Style.Cursor.Or(Cursor::Arrow);
        if (ctx->DragState.SourceID == element->ID && (!element->Behavior.Draggable || !element->Behavior.MouseClickable || element->Behavior.Disabled))
        {
            ctx->DragState.Cancelled = true;
            CancelDrag(element->ID);
        }

        element->Style.Layer = options.Style.Layer.Or((ctx->FloatingStackDepth > 0 && ctx->CurrentParent == ctx->RootElement) ? ctx->CurrentFloatingLayer : Layer::Normal);
        S_FAIL_IF((u8)element->Style.Layer >= (u8)Layer::Count, S("Invalid element layer"));

        if (element->Behavior.Disabled)
        {
            element->Style.Cursor = Cursor::Arrow;
        }

        element->Style.Opacity = options.Style.Opacity.Or(element->Behavior.Disabled ? Theme::DisabledOpacity : 1.0f);
        element->Internal = {};
        element->Internal.Visible = isFirstFrame ? false : wasVisible;
        element->Internal.Scrollable = isFirstFrame ? false : wasScrollable;
        element->VisualTransform = {};

        if (ctx->FloatingRootClaimID == UINT64_MAX)
        {
            ctx->FloatingRootClaimID = elementId;
        }
        element->State.FloatingRootID = ctx->FloatingRootClaimID.Value;

        element->Hierarchy.Parent = ctx->CurrentParent;
        element->LogicalParent = ctx->CurrentLogicalParent;
        if (ctx->CurrentParent == nullptr)
        {
            element->State.ParentKeyboardNavRootID = 0;
            ctx->RootElement = element;
            ctx->CurrentParent = element;
            ctx->CurrentLogicalParent = element;
            if (element->Behavior.IsKeyboardNavRoot())
            {
                ctx->KeyboardNavRootID = element->ID;
            }
            return *element;
        }
        else if (ctx->CurrentParent->Hierarchy.Last != nullptr)
        {
            ctx->CurrentParent->Hierarchy.Last->Hierarchy.Next = element;
            element->Hierarchy.Prev = ctx->CurrentParent->Hierarchy.Last;
            ctx->CurrentParent->Hierarchy.Last = element;
        }
        else
        {
            ctx->CurrentParent->Hierarchy.First = element;
            ctx->CurrentParent->Hierarchy.Last = element;
        }
        ctx->CurrentParent->Hierarchy.ChildCount++;
        ctx->CurrentParent->ChildLayerMask |= (u8)(1u << (u8)element->Style.Layer);

        Element* logicalParent = element->LogicalParent;
        if (!logicalParent)
        {
            element->State.ParentKeyboardNavRootID = 0;
        }
        else if (logicalParent->Behavior.IsKeyboardNavRoot())
        {
            element->State.ParentKeyboardNavRootID = logicalParent->ID.Value;
        }
        else
        {
            element->State.ParentKeyboardNavRootID = logicalParent->State.ParentKeyboardNavRootID;
        }

        Element* owningKeyboardRoot = ResolveParentKeyboardNavRoot(element);
        if (owningKeyboardRoot && owningKeyboardRoot->State.KeyboardFocusTargetID == element->ID.Value)
        {
            KeyboardFocusState state = owningKeyboardRoot->State.KeyboardFocusTargetState;
            bool valid = (state == KeyboardFocusState::Hot && element->Behavior.KeyboardFocusable) || (state == KeyboardFocusState::Active && (element->Behavior.KeyboardActivatable || element->Behavior.IsKeyboardNavRoot()));
            if (!valid && !RestoreSuspendedKeyboardFocus(element, false))
            {
                ClearKeyboardFocusTarget(owningKeyboardRoot);
            }
        }

        if (element->Behavior.IsKeyboardNavRoot())
        {
            Element* parentNavRoot = ResolveParentKeyboardNavRoot(element);
            if (!parentNavRoot || (parentNavRoot->ID == g_Context->KeyboardNavRootID && parentNavRoot->State.KeyboardFocusTargetID == element->ID.Value && parentNavRoot->State.KeyboardFocusTargetState == KeyboardFocusState::Active))
            {
                g_Context->KeyboardNavRootID = element->ID;
            }
        }

        return *element;
        }
    }

    Element& MakeElement(const SChar* id, const ElementOptions& options, const ElementType& type)
    {
        Context* ctx = g_Context;
        S_FAIL_IF(!ctx || !ctx->FrameDataActive || ctx->FrameComplete, S("Elements can only be built during a UI frame"));
        S_FAIL_IF(SCurrentThreadId() != ctx->OwnerThread, S("Elements belong to the UI thread"));
        S_FAIL_IF(!id || !id[0], S("An element ID is required"));
        const u64 parentValue = ctx->CurrentParent ? ctx->CurrentParent->ID.Value : 0;
        const u64 textHash = HashString(id);
        const u64 combined = HashCombine(parentValue, textHash);
        const u64 idValue = combined ? combined : 1;

        Element* element = SSparseSet_GetOrCreate(&ctx->ElementPool, idValue);
        S_FAIL_IF(element == nullptr, S("UI::MakeElement: the element pool has no room for another element."));

        const SChar* internedText = element->ID.Text;
        if (internedText)
        {
#if defined(_DEBUG)
            S_FAIL_IF(SStr_Compare(internedText, id) != 0, S("Element ID hash collision"));
#endif
        }
        else
        {
            internedText = InternString(id, textHash);
        }
        return MakeElementImpl(ctx, element, { idValue, internedText }, options, type);
    }

    Element& MakeElement(const SChar* prefix, u64 key, const ElementOptions& options, const ElementType& type)
    {
        Context* ctx = g_Context;
        S_FAIL_IF(!ctx || !ctx->FrameDataActive || ctx->FrameComplete, S("Elements can only be built during a UI frame"));
        S_FAIL_IF(SCurrentThreadId() != ctx->OwnerThread, S("Elements belong to the UI thread"));
        S_FAIL_IF(!prefix || !prefix[0], S("A keyed element ID requires a prefix"));
        const u64 parentValue = ctx->CurrentParent ? ctx->CurrentParent->ID.Value : 0;
        const u64 textHash = HashKeyed(prefix, key);
        const u64 combined = HashCombine(parentValue, textHash);
        const u64 idValue = combined ? combined : 1;

        Element* element = SSparseSet_GetOrCreate(&ctx->ElementPool, idValue);
        S_FAIL_IF(element == nullptr, S("UI::MakeElement: the element pool has no room for another element."));

        const SChar* internedText = element->ID.Text;
        if (internedText)
        {
#if defined(_DEBUG)
            SChar stackBuf[128];
            const SChar* formatted = FormatKeyedInto(prefix, key, stackBuf, 128);
            S_FAIL_IF(SStr_Compare(internedText, formatted) != 0, S("Element ID hash collision"));
#endif
        }
        else
        {
            SChar stackBuf[128];
            const SChar* formatted = FormatKeyedInto(prefix, key, stackBuf, 128);
            internedText = InternString(formatted, textHash);
        }
        return MakeElementImpl(ctx, element, { idValue, internedText }, options, type);
    }

    Element* GetElement(ElementID ID) { return SSparseSet_Find(&g_Context->ElementPool, ID.Value); }

    namespace
    {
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
    }

    ElementResult ResultFromElement(Element* element)
    {
        auto* ctx = g_Context;
        ElementResult result = {};
        result.Box = element;

        if (!element) return result;

        if (ctx->DragState.SourceID == element->ID)
        {
            if (!EligibleDragSource(element))
            {
                ctx->DragState.Cancelled = true;
                CancelDrag(element->ID);
            }
            if (ctx->DragState.Started) result.Flags |= DragStarted;
            if (ctx->DragState.Released || ctx->DragState.Cancelled) result.Flags |= DragEnded;
        }
        if (element->State.IsDropTarget) result.Flags |= DropHovering;
        if (ctx->Drop.DroppedID.IsValid() && ctx->Drop.DroppedID == element->ID) result.Flags |= Dropped;

        const auto& elFlags = element->Behavior;
        const auto& elInternalFlags = element->Internal;
        const auto& elState = element->State;
        const auto& elGeo = element->Geometry;

        const bool anyInteractive = elFlags.MouseClickable || elFlags.Hoverable || elFlags.Draggable || elFlags.Droppable || elFlags.KeyboardFocusable || elInternalFlags.Scrollable;

        if (!anyInteractive)
        {
            element->State.KeyboardFocus = KeyboardFocusState::None;

            Point32 passiveMouse = TransformPoint(ctx->MousePosition, elGeo.CumulativeScrollTransform);
            if (PointInRect(passiveMouse, elGeo.BorderRect) && PointInRect(passiveMouse, elGeo.ClipRect) && IsHoverInputAllowed(element))
            {
                result.Flags |= MouseOver;
            }
            return result;
        }

        const bool isClickable = elFlags.MouseClickable;

        const bool activates = !elFlags.Disabled;
        KeyboardFocusState keyboardFocus = KeyboardFocusState::None;
        bool mouseInputAllowed = IsHoverInputAllowed(element);

        Rect32 borderRect = elGeo.BorderRect;
        Rect32 clipRect = elGeo.ClipRect;

        Element* navRoot = ResolveParentKeyboardNavRoot(element);

        if (navRoot)
        {
            ElementID activeRootID = EffectiveKeyboardNavRootID();
            if (navRoot->ID == activeRootID && navRoot->State.KeyboardFocusTargetID == element->ID.Value)
            {
                keyboardFocus = navRoot->State.KeyboardFocusTargetState;
            }
        }

        bool canConsumeEvents = isClickable || elInternalFlags.Scrollable || keyboardFocus != KeyboardFocusState::None;
        if (!canConsumeEvents) goto post_events;

        {
            u32 wantedEvents = (1u << (u8)EventKind::InputReset);
            if (isClickable) wantedEvents |= (1u << (u8)EventKind::PointerDown) | (1u << (u8)EventKind::PointerUp);
            if (elInternalFlags.Scrollable) wantedEvents |= (1u << (u8)EventKind::Scroll);
            if (activates && !elFlags.KeyboardActivatable && keyboardFocus == KeyboardFocusState::Hot)
                wantedEvents |= (1u << (u8)EventKind::Action);
            if ((ctx->UnconsumedEventMask & wantedEvents) == 0)
            {
                result.Modifiers |= ctx->FrameModifiers;
                goto keyboard_events;
            }
        }

        for (Event* evt = nullptr; NextEvent(&evt);)
        {
            bool taken = false;
            result.Modifiers |= evt->Modifiers;
            if (evt->Kind == EventKind::InputReset)
            {
                for (ElementID& active : ctx->ActiveID)
                {
                    if (active == element->ID) active = 0;
                }
            }

            bool isMouse = IsPointerButton(evt->PointerButton);
            bool needsGeometry = isMouse || evt->Kind == EventKind::Scroll;

            Point32 evtMouse = {};
            bool inBounds = false;

            if (needsGeometry)
            {
                evtMouse = TransformPoint(evt->Position, elGeo.CumulativeScrollTransform);
                inBounds = PointInRect(evtMouse, borderRect) && PointInRect(evtMouse, clipRect);
            }

            u8 btnIdx = isMouse ? (u8)MouseButtonFromPointer(evt->PointerButton) : 0;
            bool pointerTargetsElement = !needsGeometry || !ctx->PointerRoutingValid || evt->TargetID == element->ID;

            if (isClickable && evt->Kind == EventKind::PointerDown && inBounds && isMouse && mouseInputAllowed && pointerTargetsElement)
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

            if (isClickable && evt->Kind == EventKind::PointerUp && isMouse && ctx->ActiveID[btnIdx] == element->ID && inBounds && pointerTargetsElement)
            {
                ctx->ActiveID[btnIdx] = 0;
                taken = true;

                if (activates)
                {
                    result.Flags |= (LeftReleased << btnIdx);

                    result.Flags |= (LeftClicked << btnIdx);

                    if (MultiPress(ctx, btnIdx, element->ID, 2)) result.Flags |= (LeftDoubleClicked << btnIdx);
                    if (MultiPress(ctx, btnIdx, element->ID, 3)) result.Flags |= (LeftTripleClicked << btnIdx);
                }
            }

            if (isClickable && evt->Kind == EventKind::PointerUp && isMouse && ctx->ActiveID[btnIdx] == element->ID && !inBounds && pointerTargetsElement)
            {
                ctx->HotID = 0;
                ctx->ActiveID[btnIdx] = 0;
                if (activates) result.Flags |= (LeftReleased << btnIdx);
                taken = true;
            }

            if (activates && !elFlags.KeyboardActivatable && keyboardFocus == KeyboardFocusState::Hot && evt->KeyPhase == ::Input::KeyPhase::Press && evt->Kind == EventKind::Action && (evt->Action == Input::Builtins::Get().Accept || evt->Action == Input::Builtins::Get().Activate))
            {
                SetInputModality(InputModality::Keyboard);
                result.Flags |= KeyboardPressed;
                taken = true;
            }

            if (elInternalFlags.Scrollable && evt->Kind == EventKind::Scroll && pointerTargetsElement && (ctx->PointerRoutingValid || (inBounds && mouseInputAllowed)))
            {
                result.ScrollX += ScrollPixelsFromDelta(evt->ScrollDeltaX, evt->ScrollUnit);
                result.ScrollY += ScrollPixelsFromDelta(evt->ScrollDeltaY, evt->ScrollUnit);
                taken = true;
            }

            if (taken) ConsumeEvent(evt);
        }

    keyboard_events:
        if (keyboardFocus != KeyboardFocusState::None
            && (ctx->UnconsumedEventMask & ((1u << (u8)EventKind::Text) | (1u << (u8)EventKind::Key) | (1u << (u8)EventKind::Action))) != 0)
        {
            const bool keyboardActive = keyboardFocus == KeyboardFocusState::Active;
            SString textRun = {};
            u32 textCapacity = 0;
            for (Event* evt = nullptr; NextEvent(&evt);)
            {
                if (keyboardActive && evt->Kind == EventKind::Text && evt->CodePoint != 0)
                {
                    textCapacity += evt->CodePoint >= 0x10000 ? 2 : 1;
                }
            }

            if (textCapacity > 0)
            {
                textRun = SString_MakeEmpty(GetArena(), textCapacity + 1);
            }

            // An element takes one keyboard operation a frame, a run of typed text counting as one,
            // because its result has one slot of each kind. What it would take after that is held
            // back for the next frame, in order, so keys that arrive faster than frames are neither
            // dropped nor reordered (typing x, Backspace, y still deletes x).
            bool tookOperation = false;
            bool tookText = false;
            bool deferring = false;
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
                    if (deferring || (tookOperation && !tookText))
                    {
                        deferring = true;
                        DeferEvent(evt);
                        continue;
                    }
                    SChar units[2];
                    u32 unitCount = SChar_EncodeUtf16(evt->CodePoint, units);
                    SStringInternal::AppendCounted(textRun, units, unitCount);
                    tookOperation = tookText = true;
                    ConsumeEvent(evt);
                    continue;
                }

                if (evt->Kind != EventKind::Action) continue;
                if (evt->ActionScope != Input::ActionScope::ActiveElement) continue;

                const Input::ActionSemantics& semantics = evt->Semantics;
                const bool navigates = keyboardActive && semantics.Kind == Input::Semantic::Navigate;
                const bool edits = keyboardActive && semantics.Kind == Input::Semantic::Edit;
                const bool submits = keyboardActive && activates && semantics.Kind == Input::Semantic::Accept;
                const bool cancels = semantics.Kind == Input::Semantic::Cancel;
                if (!navigates && !edits && !submits && !cancels) continue;

                if (deferring || tookOperation)
                {
                    deferring = true;
                    DeferEvent(evt);
                    continue;
                }
                tookOperation = true;

                if (navigates)
                {
                    result.Navigate = {
                        true,
                        semantics.DeltaUnit,
                        semantics.DeltaX,
                        semantics.DeltaY,
                        (evt->Modifiers & ::Input::Modifier::Shift) != 0,
                    };
                }
                else if (edits)
                {
                    result.Edit = {
                        true,
                        semantics.Op,
                        semantics.DeltaUnit,
                        semantics.DeltaX,
                    };
                }
                else if (submits)
                {
                    result.Submitted = true;
                    result.SubmitModifiers = evt->Modifiers;
                }
                else
                {
                    result.Cancelled = true;
                }
                ConsumeEvent(evt);
            }

            result.Text = textRun;
        }

    post_events:

        if (isClickable && activates)
        {
            for (u8 k = 0; k < (u8)MouseButton::COUNT; k++)
            {
                if (ctx->ActiveID[k] == element->ID)
                {
                    result.Flags |= (LeftDragging << k);
                }
            }

            for (u8 k = 0; k < (u8)MouseButton::COUNT; k++)
            {
                if (!(result.Flags & (LeftDragging << k))) continue;
                if (MultiPress(ctx, k, element->ID, 2)) result.Flags |= (LeftDoubleDragging << k);
                if (MultiPress(ctx, k, element->ID, 3)) result.Flags |= (LeftTripleDragging << k);
            }
        }

        Point32 mouse = TransformPoint(ctx->MousePosition, elGeo.CumulativeScrollTransform);
        bool mouseInBounds = PointInRect(mouse, borderRect) && PointInRect(mouse, clipRect);
        bool mouseTargetsElement = !ctx->PointerRoutingValid || ctx->HoverTarget == element;

        if (mouseInBounds && mouseInputAllowed)
        {
            result.Flags |= MouseOver;

            if (isClickable || elFlags.Hoverable)
            {
                bool noActiveCapture = true;
                for (u8 k = 0; k < (u8)MouseButton::COUNT; k++)
                {
                    if (ctx->ActiveID[k] != 0 && ctx->ActiveID[k] != element->ID)
                    {
                        noActiveCapture = false;
                        break;
                    }
                }

                if (mouseTargetsElement && noActiveCapture && (ctx->HotID == 0 || ctx->HotID == element->ID))
                {
                    ctx->HotID = element->ID;
                    ctx->FrameCursor = element->Style.Cursor;
                    result.Flags |= Hovering;
                }
            }
        }

        if (result.Flags & LeftPressed)
        {
            for (Element* candidate = element; candidate; candidate = VisualParentOf(candidate))
            {
                if (!candidate->Behavior.KeyboardFocusable) continue;

                KeyboardFocusState state = candidate->Behavior.KeyboardActivatable ? KeyboardFocusState::Active : KeyboardFocusState::Hot;
                if (!ApplyKeyboardFocus(candidate, state)) continue;

                if (candidate == element) keyboardFocus = state;
                break;
            }
        }

        element->State.KeyboardFocus = keyboardFocus;
        result.KeyboardFocus = keyboardFocus;

        element->State.IsHot = (ctx->HotID == element->ID);
        element->State.IsActive = (ctx->ActiveID[(u8)MouseButton::Left] == element->ID) && activates;

        f32 hotTarget = (elState.IsHot && !elState.IsActive && elState.KeyboardFocus != KeyboardFocusState::Active) ? 1.0f : 0.0f;
        f32 activeTarget = elState.IsActive ? 1.0f : 0.0f;
        f32 focusTarget = (elState.KeyboardFocus != KeyboardFocusState::None && ctx->CurrentInputModality == InputModality::Keyboard) ? 1.0f : 0.0f;

        f32 rate = ctx->AnimRate;

        element->State.HotT += rate * (hotTarget - element->State.HotT);
        element->State.ActiveT += rate * (activeTarget - element->State.ActiveT);
        element->State.FocusT += rate * (focusTarget - element->State.FocusT);

        constexpr f32 kSettleThreshold = 0.001f;
        auto snapIfSettled = [&](f32* value, f32 target) -> bool
        {
            if (fabsf(*value - target) <= kSettleThreshold)
            {
                *value = target;
                return false;
            }
            return true;
        };

        bool hotSettling = snapIfSettled(&element->State.HotT, hotTarget);
        bool activeSettling = snapIfSettled(&element->State.ActiveT, activeTarget);
        bool focusSettling = snapIfSettled(&element->State.FocusT, focusTarget);
        bool settling = hotSettling || activeSettling || focusSettling;
        if (settling) Runtime::RequestNextFrame(Runtime::FrameReason::Animation);

        return result;
    }

    const Element* GetRootElement()
    {
        const Element* root = g_Context ? g_Context->RootElement : nullptr;
        return root && root->State.LastFrameUsed == g_Context->CurrentFrame ? root : nullptr;
    }

    const Element* FindChild(const Element* parent, const SChar* id)
    {
        if (!g_Context || !parent || parent->State.LastFrameUsed != g_Context->CurrentFrame || !id) return nullptr;

        ElementID childID = HashCombine(parent->ID.Value, HashString(id));
        if (childID == 0) childID = 1;

        const Element* child = SSparseSet_Find(&g_Context->ElementPool, childID.Value);
        return child && child->State.LastFrameUsed == g_Context->CurrentFrame && VisualParentOf(child) == parent ? child : nullptr;
    }

    namespace
    {
        [[noreturn]] S_NOINLINE void FailUnbalanced(const SChar* builder)
        {
            constexpr u32 c_shown = 8;
            const Element* open[c_shown];
            u32 count = 0;
            for (const Element* element = g_Context->CurrentParent; element && element != g_Context->RootElement; element = VisualParentOf(element))
            {
                if (count < c_shown) open[count] = element;
                ++count;
            }
            SChar message[512];
            SStr_Format(message, S("%s ended with %u element%s still open: "), builder, count, count == 1 ? S("") : S("s"));
            if (count > c_shown) SStr_Append(message, S("... > "));
            for (u32 i = count < c_shown ? count : c_shown; i > 0; --i)
            {
                SStr_Append(message, S("'"));
                SStr_Append(message, open[i - 1]->ID.Text ? open[i - 1]->ID.Text : S("?"));
                SStr_Append(message, i > 1 ? S("' > ") : S("'"));
            }
            SStr_Append(message, S(". A Begin is missing its End: the innermost may be the one, or may have been closed by an End meant for another."));
            S_FAIL(message);
        }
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

    void BeginParent(Element* element)
    {
        g_Context->CurrentParent = element;
        g_Context->CurrentLogicalParent = element;
    }

    void EndParent()
    {
        auto* ctx = g_Context;
        S_FAIL_IF(!ctx->CurrentParent || ctx->CurrentParent == ctx->RootElement,
            S("An End call has no matching Begin: no element is open. Look for an End called twice, or a Begin that was skipped."));
        ctx->CurrentParent = VisualParentOf(ctx->CurrentParent);

        if (ctx->CurrentLogicalParent != nullptr)
        {
            ctx->CurrentLogicalParent = LogicalParentOf(ctx->CurrentLogicalParent);
        }
    }

    Element* GetCurrentParent() { return g_Context->CurrentParent; }

    void BeginFloatingLayer(Layer layer)
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->FloatingStackDepth >= Context::MAX_FLOATING_DEPTH);

        ctx->FloatingStack[ctx->FloatingStackDepth] = {
            ctx->CurrentParent,
            ctx->CurrentLogicalParent,
            ctx->FloatingRootClaimID,
            ctx->CurrentFloatingLayer,
        };
        ctx->FloatingStackDepth++;

        ctx->CurrentParent = ctx->RootElement;
        ctx->CurrentFloatingLayer = layer;
        ctx->FloatingRootClaimID = UINT64_MAX;
    }

    void EndFloatingLayer()
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->FloatingStackDepth == 0, S("EndFloatingLayer has no matching BeginFloatingLayer"));
        if (ctx->CurrentParent != ctx->RootElement) FailUnbalanced(S("A floating layer"));

        ctx->FloatingStackDepth--;
        auto& saved = ctx->FloatingStack[ctx->FloatingStackDepth];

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
        if (parent)
        {
            bool wasActive = parent->State.KeyboardFocusTargetID == root->ID.Value && parent->State.KeyboardFocusTargetState == KeyboardFocusState::Active;
            ActivateKeyboardNavRootChain(root);
            if (!wasActive && root->State.KeyboardFocusTargetState == KeyboardFocusState::None)
            {
                root->State.KeyboardFocusInitialized = false;
            }
        }
    }

    void ExitKeyboardNavRoot(ElementID navRootID)
    {
        Element* root = GetElement(navRootID);
        if (!root || !root->Behavior.IsOpaqueKeyboardNavRoot()) return;
        RestoreSuspendedKeyboardFocus(root, false);
    }

    bool IsKeyboardNavRootActive(ElementID navRootID)
    {
        Element* root = GetElement(navRootID);
        if (!root || !root->Behavior.IsKeyboardNavRoot()) return false;

        Element* parent = ResolveParentKeyboardNavRoot(root);
        if (!parent) return false;

        return parent->State.KeyboardFocusTargetID == navRootID.Value && parent->State.KeyboardFocusTargetState == KeyboardFocusState::Active;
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

        Element* navRoot = element->Behavior.IsKeyboardNavRoot() ? const_cast<Element*>(element) : ResolveParentKeyboardNavRoot(const_cast<Element*>(element));
        if (!navRoot) return -1;

        i32 distance = 0;
        for (Element* activeRoot = SSparseSet_Find(&g_Context->ElementPool, EffectiveKeyboardNavRootID().Value); activeRoot; activeRoot = ResolveParentKeyboardNavRoot(activeRoot))
        {
            if (activeRoot->ID == navRoot->ID) return distance;
            if (activeRoot->Behavior.IsOpaqueKeyboardNavRoot()) return -1;
            distance++;
        }
        return -1;
    }

    void PushInheritedStyle(const InheritedStyle& style)
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->StyleStackDepth >= ctx->MAX_STYLE_STACK_DEPTH);

        ctx->StyleStack[ctx->StyleStackDepth++] = ctx->CurrentStyle;

        InheritedStyle& current = ctx->CurrentStyle;
        current.Size = style.Size.Or(current.Size);
        current.FontColor = style.FontColor.Or(current.FontColor);
        if (style.FontFamily) current.FontFamily = style.FontFamily;
        current.FontSize = style.FontSize.Or(current.FontSize);
        current.StyleFlags = style.StyleFlags.Or(current.StyleFlags);
        current.TextAlign = style.TextAlign.Or(current.TextAlign);
        current.Wrapping = style.Wrapping.Or(current.Wrapping);
        current.Overflow = style.Overflow.Or(current.Overflow);
    }

    void PopInheritedStyle()
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->StyleStackDepth == 0);
        ctx->CurrentStyle = ctx->StyleStack[--ctx->StyleStackDepth];
    }

    const InheritedStyle& GetInheritedStyle() { return g_Context->CurrentStyle; }

    void PushEvent(const Event& evt)
    {
        auto* ctx = g_Context;
        SArena* arena = ctx->FrameContext->Arena;
        Event* e = SArena_PushStruct(arena, Event);
        *e = evt;
        e->Next = e->Prev = nullptr;

        if (evt.Kind == EventKind::MouseMove)
        {
            f32 scale = ctx->FrameContext->Scale;
            ctx->MousePosition = { (i32)(evt.Position.X / scale), (i32)(evt.Position.Y / scale) };
            e->Position = ctx->MousePosition;
        }

        if (evt.Kind == EventKind::DropEnter || evt.Kind == EventKind::DropMove || evt.Kind == EventKind::Drop)
        {
            const f32 scale = ctx->FrameContext->Scale;
            e->Position = { (i32)(evt.Position.X / scale), (i32)(evt.Position.Y / scale) };
        }

        if (evt.DropPayload)
        {
            if (ctx->FrameDropCount < Context::MAX_FRAME_DROPS) ctx->FrameDrops[ctx->FrameDropCount++] = evt.DropPayload;
            else
            {
                ::Input::Internal::Drop::Release(evt.DropPayload);
                e->DropPayload = nullptr;
            }
        }

        bool stampsPointerPosition = evt.Kind == EventKind::Scroll || ((evt.Kind == EventKind::PointerDown || evt.Kind == EventKind::PointerUp) && evt.PointerButton != ::Input::PointerButton::None);
        if (stampsPointerPosition)
        {
            e->Position = ctx->MousePosition;
        }

        if (evt.Kind == EventKind::InputReset)
        {
            for (ElementID& active : ctx->ActiveID) active = 0;
            for (Context::MouseEdges& edges : ctx->Mouse) edges = {};
        }

        if (IsPointerButton(evt.PointerButton))
        {
            Context::MouseEdges& edges = ctx->Mouse[(u8)MouseButtonFromPointer(evt.PointerButton)];
            if (evt.Kind == EventKind::PointerDown)
            {
                edges.Pressed = true;
                edges.Down = true;
            }

            if (evt.Kind == EventKind::PointerUp)
            {
                edges.Down = false;
            }
        }

        QueuePush(&ctx->Events, e);
        ctx->UnconsumedEventMask |= (1u << (u8)e->Kind);
        ctx->FrameModifiers |= e->Modifiers;
    }

    static_assert(RightPressed == (LeftPressed << 2));
    static_assert(RightDragging == (LeftDragging << 2));
    static_assert(RightDoubleDragging == (LeftDoubleDragging << 2));
    static_assert(RightTripleDragging == (LeftTripleDragging << 2));
    static_assert(RightReleased == (LeftReleased << 2));
    static_assert(RightClicked == (LeftClicked << 2));
    static_assert(RightDoubleClicked == (LeftDoubleClicked << 2));
    static_assert(RightTripleClicked == (LeftTripleClicked << 2));
    static_assert(MiddlePressed == (LeftPressed << 1));
    static_assert(MiddleDragging == (LeftDragging << 1));
    static_assert(MiddleDoubleDragging == (LeftDoubleDragging << 1));
    static_assert(MiddleTripleDragging == (LeftTripleDragging << 1));
    static_assert(MiddleReleased == (LeftReleased << 1));
    static_assert(MiddleClicked == (LeftClicked << 1));
    static_assert(MiddleDoubleClicked == (LeftDoubleClicked << 1));
    static_assert(MiddleTripleClicked == (LeftTripleClicked << 1));

    static_assert((u8)MouseButton::Left == 0 && (u8)MouseButton::Middle == 1 && (u8)MouseButton::Right == 2);

    Point32 GetMousePosition() { return g_Context->MousePosition; }

    static bool NextQueuedEvent(Event** evt)
    {
        EventQueue* events = &g_Context->Events;
        Event* start = events->First;
        if (*evt != nullptr)
        {
            start = (*evt)->Next;
            *evt = nullptr;
        }

        if (start != nullptr)
        {
            *evt = start;
        }

        return *evt != nullptr;
    }

    static bool IsReservedCaptureEvent(const Event& evt, Input::KeyboardCapture capture)
    {
        if (evt.Kind == EventKind::Action)
        {
            return Input::Internal::IsReservedCaptureAction(evt.Action, capture);
        }

        return evt.Kind == EventKind::Key && evt.IsGlobalChord;
    }

    bool NextEvent(Event** evt)
    {
        auto* ctx = g_Context;
        while (NextQueuedEvent(evt))
        {
            if (ctx->KeyboardCaptureDepth == 0) return true;
            if (!IsReservedCaptureEvent(**evt, ctx->KeyboardCaptureStack[ctx->KeyboardCaptureDepth - 1])) return true;
        }
        return false;
    }

    void PushKeyboardCapture(ElementID elementId)
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->KeyboardCaptureDepth >= ctx->MAX_KEYBOARD_CAPTURE_DEPTH);

        const Element* element = GetElement(elementId);
        ctx->KeyboardCaptureStack[ctx->KeyboardCaptureDepth++] = element ? element->Behavior.KeyboardCapture : Input::KeyboardCapture::None;
    }

    void PopKeyboardCapture()
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->KeyboardCaptureDepth == 0);
        ctx->KeyboardCaptureDepth--;
    }

    void ConsumeEvent(Event* evt) { QueueConsume(&g_Context->Events, evt); }

    bool CancelPressed() { return g_Context->CancelPressed; }

    Input::NavigateInfo NavigateFromEvent(const Event& evt)
    {
        if (evt.Kind != EventKind::Action || evt.Semantics.Kind != Input::Semantic::Navigate)
        {
            return {};
        }

        return {
            true,
            evt.Semantics.DeltaUnit,
            evt.Semantics.DeltaX,
            evt.Semantics.DeltaY,
            (evt.Modifiers & ::Input::Modifier::Shift) != 0,
        };
    }

    ElementID GetHotID() { return LiveID(g_Context->HotID); }

    ElementID GetActiveID(MouseButton button) { return LiveID(g_Context->ActiveID[(u8)button]); }

    bool IsMouseButtonDown(MouseButton button)
    {
        if ((u32)button >= Context::MOUSE_BUTTON_COUNT) return false;
        return g_Context->Mouse[(u8)button].Down;
    }

    Point32 GetMousePositionInScrollSpace(const Element* element)
    {
        return TransformPoint(g_Context->MousePosition, element->Geometry.CumulativeScrollTransform);
    }

    void ScrollTo(ElementID scrollableID, Transform32 target)
    {
        Element* element = GetElement(scrollableID);
        if (!element) return;

        element->Scroll.TargetX = (f32)max(0, min(target.TranslateX, (i32)element->Geometry.OverflowSize.Width));
        element->Scroll.TargetY = (f32)max(0, min(target.TranslateY, (i32)element->Geometry.OverflowSize.Height));
    }

    bool ScrollIntoView(ElementID id, ElementID outermost)
    {
        Element* element = GetElement(id);
        if (!element) return false;

        Rect32 rect = element->Geometry.BorderRect;
        for (Element* scroller = VisualParentOf(element); scroller; scroller = VisualParentOf(scroller))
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
                const Rect32 port = scroller->Geometry.PaddingRect;
                rect = { max(port.Left, min(rect.Left, port.Right)), max(port.Top, min(rect.Top, port.Bottom)),
                    max(port.Left, min(rect.Right, port.Right)), max(port.Top, min(rect.Bottom, port.Bottom)) };
            }
            if (scroller->ID == outermost) break;
        }
        return true;
    }

    void ReportScrollEnds(Element* element, bool atTop, bool atBottom, bool atLeft, bool atRight)
    {
        if (!element) return;
        element->ScrollEnds = (u8)((atTop ? 1 : 0) | (atBottom ? 2 : 0) | (atLeft ? 4 : 0) | (atRight ? 8 : 0));
    }

    f32 ScrollPixelsFromDelta(f32 delta, ::Input::ScrollUnit unit)
    {
        constexpr u16 c_wheelLinePixelsDesign = 60;
        return unit == ::Input::ScrollUnit::Line ? delta * (f32)Sp(c_wheelLinePixelsDesign) : delta;
    }

    ScrollAxes ScrollableAxes(const Element* element)
    {
        if (!element || !element->Internal.Scrollable) return ScrollAxes::None;

        ScrollAxes axes = ScrollAxes::None;
        if (element->Geometry.OverflowSize.Width > 0) axes = axes | ScrollAxes::Horizontal;
        if (element->Geometry.OverflowSize.Height > 0) axes = axes | ScrollAxes::Vertical;
        return axes;
    }

    WheelDelta ResolveWheelDelta(const Event& event, ScrollAxes available)
    {
        WheelDelta resolved = {};
        if (available == ScrollAxes::None) return resolved;

        const f32 x = ScrollPixelsFromDelta(event.ScrollDeltaX, event.ScrollUnit);
        const f32 y = ScrollPixelsFromDelta(event.ScrollDeltaY, event.ScrollUnit);
        const bool horizontal = HasAxis(available, ScrollAxes::Horizontal);
        const bool vertical = HasAxis(available, ScrollAxes::Vertical);

        if (horizontal && !vertical)
        {
            resolved.X = x != 0.0f ? x : y;
            return resolved;
        }

        if (!horizontal)
        {
            resolved.Y = y;
            return resolved;
        }

        if (x == 0.0f && (event.Modifiers & ::Input::Modifier::Shift) != 0)
        {
            resolved.X = y;
            return resolved;
        }

        resolved.X = x;
        resolved.Y = y;
        return resolved;
    }

    void CancelDrag(ElementID id)
    {
        if (!id.IsValid() || !g_Context || g_Context->DragState.SourceID != id) return;
        auto& drag = g_Context->DragState;
        if (!drag.Released) drag.Cancelled = true;
        drag.DragID = 0;
        if (g_Context->ActiveID[(u8)MouseButton::Left] == id) g_Context->ActiveID[(u8)MouseButton::Left] = 0;
        if (g_Context->HotID == id) g_Context->HotID = 0;
        for (Event* event = nullptr; NextEvent(&event);)
        {
            if (event->TargetID == id && event->PointerButton == ::Input::PointerButton::Left && (event->Kind == EventKind::PointerDown || event->Kind == EventKind::PointerUp))
            {
                ConsumeEvent(event);
            }
        }
        Runtime::RequestNextFrame(Runtime::FrameReason::Input);
    }

    DropState GetDropState()
    {
        const auto& drop = g_Context->Drop;
        return { drop.Active, drop.Position, drop.Summary, LiveID(drop.TargetID) };
    }

    const ::Input::DropPayload* GetDropPayload(ElementID id)
    {
        const auto& drop = g_Context->Drop;
        return id.IsValid() && drop.DroppedID == id ? drop.Payload : nullptr;
    }

    DragState GetDragState(ElementID id)
    {
        const auto& drag = g_Context->DragState;
        return !id.IsValid() || drag.SourceID == id ? drag : DragState{};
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

    bool WasKeyboardNavRootCancelled(ElementID navRootID) { return g_Context && navRootID.IsValid() && g_Context->CancelledNavRootID == navRootID; }

    bool Internal::IsFrameRendering() { return g_Context && g_Context->FrameDataActive && !g_Context->FrameComplete; }

    f32 GetAnimationRate() { return g_Context->AnimRate; }

    void ValidateElementData(const Element& element, const ElementType& type)
    {
        S_FAIL_IF(!g_Context || SCurrentThreadId() != g_Context->OwnerThread,
            S("Element data belongs to the UI thread"));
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
        g_Context->FrameDataActive = false;
        g_Context->FrameComplete = false;
    }

    const SChar* KeyedID(const SChar* prefix, u64 key)
    {
        S_FAIL_IF(!prefix || !prefix[0], S("A keyed element ID requires a prefix"));
        const u32 prefixLength = SStr_Length(prefix);
        SChar* id = (SChar*)SArena_Alloc(GetArena(), (size_t)(prefixLength + 22) * sizeof(SChar), alignof(SChar));
        memcpy(id, prefix, (size_t)prefixLength * sizeof(SChar));
        SChar digits[20];
        u32 digitCount = 0;
        do
        {
            digits[digitCount++] = (SChar)(u'0' + key % 10);
            key /= 10;
        } while (key);
        SChar* out = id + prefixLength;
        *out++ = u':';
        while (digitCount) *out++ = digits[--digitCount];
        *out = 0;
        return id;
    }

    SString CopyFrameString(SString value)
    {
        const u32 length = value.Data ? SString_Length(value) : 0;
        return SString_Make(GetArena(), length + 1, length ? SString_Cstr(value) : S(""), length);
    }

    const SChar* CopyFrameText(const SChar* text)
    {
        if (!text) return nullptr;
        const u32 length = SStr_Length(text);
        SChar* copy = (SChar*)SArena_Alloc(GetArena(), ((size_t)length + 1) * sizeof(SChar), alignof(SChar));
        memcpy(copy, text, ((size_t)length + 1) * sizeof(SChar));
        return copy;
    }

    Json::Value CaptureString(SArena* arena, SString value)
    {
        const u32 length = value.Data ? SString_Length(value) : 0;
        SChar* copy = (SChar*)SArena_Alloc(arena, ((size_t)length + 1) * sizeof(SChar), alignof(SChar));
        if (length) memcpy(copy, SString_Cstr(value), length * sizeof(SChar));
        copy[length] = 0;
        Json::Value result = {};
        result.Type = Json::Type::String;
        result.StringValue = { copy, length };
        return result;
    }

    Json::Value CaptureColor(SArena* arena, Color color)
    {
        SChar text[10];
        SStr_Format(text, S("#%02x%02x%02x%02x"), color.R, color.G, color.B, color.A);
        return Json::MakeString(arena, text);
    }

    Json::Value CaptureIcon(SArena* arena, const Icons::Icon& icon)
    {
        if (!icon) return Json::MakeNull();
        if (Image::IsValid(icon.Bitmap)) return Json::MakeString(arena, S("image"));
        const u32 value = Icons::GetValue(icon);
        if (Icons::GetCatalog(icon) == Icons::Catalog::Semantic)
        {
            if (const SChar* name = Icons::GetName((Icons::Id)value)) return Json::MakeString(arena, name);
        }
        SChar text[32];
        SStr_Format(text, S("catalog:%u:0x%x"), (u32)Icons::GetCatalog(icon), value);
        return Json::MakeString(arena, text);
    }

    namespace
    {
        bool g_CapturingDefaults = false;

        Json::Value CaptureID(SArena* arena, ElementID id)
        {
            if (!id.IsValid()) return Json::MakeNull();
            SChar text[19];
            SStr_Format(text, S("0x%016llx"), (unsigned long long)id.Value);
            return Json::MakeString(arena, text);
        }

        Json::Value CaptureRect(SArena* arena, Rect32 rect)
        {
            Json::Value result = Json::MakeObject(arena, 4);
            Json::ObjectSet(arena, &result, S("x"), Json::MakeNumber(rect.Left));
            Json::ObjectSet(arena, &result, S("y"), Json::MakeNumber(rect.Top));
            Json::ObjectSet(arena, &result, S("width"), Json::MakeNumber(rect.Right - rect.Left));
            Json::ObjectSet(arena, &result, S("height"), Json::MakeNumber(rect.Bottom - rect.Top));
            return result;
        }

        bool SameRect(Rect32 a, Rect32 b) { return a.Left == b.Left && a.Top == b.Top && a.Right == b.Right && a.Bottom == b.Bottom; }

        template <u32 N> void SetName(SArena* arena, Json::Value* object, const SChar* key, const SChar* const (&names)[N], u32 value)
        {
            if (g_CapturingDefaults) value = 0;
            else if (!value) return;
            Json::ObjectSet(arena, object, key, Json::MakeString(arena, value < N ? names[value] : S("unknown")));
        }

        void SetFlag(SArena* arena, Json::Value* object, const SChar* key, bool value)
        {
            if (value || g_CapturingDefaults) Json::ObjectSet(arena, object, key, Json::MakeBool(!g_CapturingDefaults));
        }

        void SetNumber(SArena* arena, Json::Value* object, const SChar* key, f64 value, f64 fallback = 0)
        {
            if (g_CapturingDefaults) value = fallback;
            else if (value == fallback) return;
            Json::ObjectSet(arena, object, key, Json::MakeNumber(value));
        }

        void SetColor(SArena* arena, Json::Value* object, const SChar* key, Color color)
        {
            if (g_CapturingDefaults) color = {};
            else if (!color.A) return;
            Json::ObjectSet(arena, object, key, CaptureColor(arena, color));
        }

        Json::Value CaptureTransform(SArena* arena, Transform32 transform)
        {
            Json::Value result = Json::MakeObject(arena, 4);
            SetNumber(arena, &result, S("translateX"), transform.TranslateX);
            SetNumber(arena, &result, S("translateY"), transform.TranslateY);
            SetNumber(arena, &result, S("scaleX"), transform.ScaleX, 1);
            SetNumber(arena, &result, S("scaleY"), transform.ScaleY, 1);
            return result;
        }

        void SetSize(SArena* arena, Json::Value* object, const SChar* key, Size size)
        {
            if (g_CapturingDefaults)
            {
                Json::ObjectSet(arena, object, key, Json::MakeNumber(0));
                return;
            }
            Json::Value value;
            switch (size.Kind)
            {
            case SizeKind::Fit: value = Json::MakeString(arena, S("fit")); break;
            case SizeKind::Fill: value = Json::MakeString(arena, S("fill")); break;
            case SizeKind::Percent:
            {
                SChar text[8];
                SStr_Format(text, S("%u%%"), (u32)size.Value);
                value = Json::MakeString(arena, text);
                break;
            }
            default:
                if (!size.Value) return;
                value = Json::MakeNumber(size.Value);
                break;
            }
            Json::ObjectSet(arena, object, key, value);
        }

        Json::Value CaptureEdge(SArena* arena, u16 value)
        {
            return value == UINT16_MAX ? Json::MakeString(arena, S("auto")) : Json::MakeNumber(value);
        }

        void SetEdges(SArena* arena, Json::Value* object, const SChar* key, Edges edges)
        {
            if (g_CapturingDefaults)
            {
                Json::ObjectSet(arena, object, key, Json::MakeNumber(0));
                return;
            }
            if (!edges.Left && !edges.Top && !edges.Right && !edges.Bottom) return;
            if (edges.Left == edges.Top && edges.Top == edges.Right && edges.Right == edges.Bottom)
            {
                Json::ObjectSet(arena, object, key, CaptureEdge(arena, edges.Top));
                return;
            }
            Json::Value sides = Json::MakeArray(arena, 4);
            const u16 values[] = { edges.Top, edges.Right, edges.Bottom, edges.Left };
            for (u16 side : values)
                Json::ArrayPush(arena, &sides, CaptureEdge(arena, side));
            Json::ObjectSet(arena, object, key, sides);
        }

        Json::Value CaptureInsetSide(SArena* arena, i16 value)
        {
            return value == InsetAuto ? Json::MakeString(arena, S("auto")) : Json::MakeNumber(value);
        }

        void SetInset(SArena* arena, Json::Value* object, const SChar* key, Inset inset)
        {
            if (g_CapturingDefaults)
            {
                Json::ObjectSet(arena, object, key, Json::MakeString(arena, S("auto")));
                return;
            }
            const i16 values[] = { inset.Top, inset.Right, inset.Bottom, inset.Left };
            if (values[0] == InsetAuto && values[1] == InsetAuto && values[2] == InsetAuto && values[3] == InsetAuto) return;
            if (values[0] == values[1] && values[1] == values[2] && values[2] == values[3])
            {
                Json::ObjectSet(arena, object, key, CaptureInsetSide(arena, values[0]));
                return;
            }
            Json::Value sides = Json::MakeArray(arena, 4);
            for (i16 side : values)
                Json::ArrayPush(arena, &sides, CaptureInsetSide(arena, side));
            Json::ObjectSet(arena, object, key, sides);
        }

        constexpr const SChar* c_focusNames[] = { S("none"), S("hot"), S("active") };
        const SChar* FocusName(KeyboardFocusState focus) { return c_focusNames[(u32)focus < 3 ? (u32)focus : 0]; }

        Json::Value CaptureLayout(SArena* arena, const LayoutSpec& spec)
        {
            Json::Value layout = Json::MakeObject(arena, 8);
            SetSize(arena, &layout, S("width"), spec.Width);
            SetSize(arena, &layout, S("height"), spec.Height);
            SetSize(arena, &layout, S("minWidth"), spec.MinWidth);
            SetSize(arena, &layout, S("maxWidth"), spec.MaxWidth);
            SetSize(arena, &layout, S("minHeight"), spec.MinHeight);
            SetSize(arena, &layout, S("maxHeight"), spec.MaxHeight);
            SetEdges(arena, &layout, S("margin"), spec.Margin);
            SetEdges(arena, &layout, S("padding"), spec.Padding);
            SetEdges(arena, &layout, S("border"), spec.Border);
            SetInset(arena, &layout, S("inset"), spec.Inset);
            const bool row = spec.Direction == FlexDirection::Row;
            SetNumber(arena, &layout, S("rowGap"), row ? spec.CrossGap : spec.Gap);
            SetNumber(arena, &layout, S("columnGap"), row ? spec.Gap : spec.CrossGap);
            SetNumber(arena, &layout, S("flexGrow"), spec.FlexGrow);
            SetNumber(arena, &layout, S("flexShrink"), spec.FlexShrink, 1);
            constexpr const SChar* directions[] = { S("column"), S("row"), S("columnReverse"), S("rowReverse") };
            constexpr const SChar* justify[] = { S("start"), S("end"), S("center"), S("spaceBetween"), S("spaceAround"), S("spaceEvenly") };
            constexpr const SChar* items[] = { S("start"), S("end"), S("center"), S("stretch"), S("baseline") };
            constexpr const SChar* self[] = { S("auto"), S("start"), S("end"), S("center"), S("stretch"), S("baseline") };
            constexpr const SChar* content[] = { S("stretch"), S("start"), S("end"), S("center"), S("spaceBetween"), S("spaceAround"), S("spaceEvenly") };
            constexpr const SChar* overflow[] = { S("visible"), S("auto"), S("hidden"), S("scroll") };
            constexpr const SChar* position[] = { S("relative"), S("absolute") };
            SetName(arena, &layout, S("flexDirection"), directions, (u32)spec.Direction + (spec.Reverse ? 2u : 0u));
            SetName(arena, &layout, S("justifyContent"), justify, (u32)spec.JustifyContent);
            SetName(arena, &layout, S("alignItems"), items, (u32)spec.AlignItems);
            SetName(arena, &layout, S("alignSelf"), self, (u32)spec.AlignSelf);
            SetName(arena, &layout, S("alignContent"), content, (u32)spec.AlignContent);
            SetName(arena, &layout, S("overflow"), overflow, (u32)spec.Overflow);
            SetName(arena, &layout, S("position"), position, (u32)spec.Position);
            constexpr const SChar* wraps[] = { S("nowrap"), S("wrap") };
            SetName(arena, &layout, S("flexWrap"), wraps, spec.Wrap ? 1u : 0u);
            SetFlag(arena, &layout, S("ignoresParentScroll"), spec.IgnoresParentScroll);
            return layout;
        }

        Json::Value CaptureStyle(SArena* arena, const ElementStyle& style)
        {
            Json::Value result = Json::MakeObject(arena, 6);
            SetColor(arena, &result, S("backgroundColor"), style.BackgroundColor);
            SetColor(arena, &result, S("borderColor"), style.BorderColor);
            const BorderRadius& radius = style.BorderRadius;
            if (g_CapturingDefaults || (radius.TopLeft == radius.TopRight && radius.TopRight == radius.BottomRight && radius.BottomRight == radius.BottomLeft))
                SetNumber(arena, &result, S("borderRadius"), radius.TopLeft);
            else
            {
                Json::Value corners = Json::MakeArray(arena, 4);
                const u16 values[] = { radius.TopLeft, radius.TopRight, radius.BottomRight, radius.BottomLeft };
                for (u16 corner : values)
                    Json::ArrayPush(arena, &corners, Json::MakeNumber(corner));
                Json::ObjectSet(arena, &result, S("borderRadius"), corners);
            }
            SetNumber(arena, &result, S("opacity"), style.Opacity, 1);
            constexpr const SChar* layers[] = { S("normal"), S("raised"), S("overlay"), S("drag"), S("chrome"), S("popup"), S("modal"), S("debug") };
            static_assert(sizeof(layers) / sizeof(layers[0]) == (u32)Layer::Count);
            constexpr const SChar* cursors[] = { S("arrow"), S("iBeam"), S("hand"), S("sizeNS"), S("sizeWE"), S("sizeNWSE"), S("sizeNESW"),
                S("sizeAll"), S("wait"), S("notAllowed") };
            static_assert(sizeof(cursors) / sizeof(cursors[0]) == (u32)Cursor::Count);
            constexpr const SChar* materials[] = { S("solid"), S("frost") };
            SetName(arena, &result, S("layer"), layers, (u32)style.Layer);
            SetName(arena, &result, S("cursor"), cursors, (u32)style.Cursor);
            SetName(arena, &result, S("material"), materials, (u32)style.Material);
            if (style.HasShadow || g_CapturingDefaults)
            {
                Json::Value shadow = Json::MakeObject(arena, 5);
                Json::ObjectSet(arena, &shadow, S("color"), CaptureColor(arena, g_CapturingDefaults ? Color{} : style.Shadow.ShadowColor));
                SetNumber(arena, &shadow, S("blurRadius"), style.Shadow.BlurRadius);
                SetNumber(arena, &shadow, S("offsetX"), style.Shadow.OffsetX);
                SetNumber(arena, &shadow, S("offsetY"), style.Shadow.OffsetY);
                SetNumber(arena, &shadow, S("spread"), style.Shadow.Spread);
                Json::ObjectSet(arena, &result, S("boxShadow"), shadow);
            }
            return result;
        }

        Json::Value CaptureBehavior(SArena* arena, const ElementBehavior& behavior)
        {
            Json::Value flags = Json::MakeObject(arena, 4);
            SetFlag(arena, &flags, S("disabled"), behavior.Disabled);
            SetFlag(arena, &flags, S("selected"), behavior.Selected);
            SetFlag(arena, &flags, S("clickable"), behavior.MouseClickable);
            SetFlag(arena, &flags, S("hoverable"), behavior.Hoverable);
            SetFlag(arena, &flags, S("draggable"), behavior.Draggable);
            SetFlag(arena, &flags, S("droppable"), behavior.Droppable);
            SetFlag(arena, &flags, S("keyboardFocusable"), behavior.KeyboardFocusable);
            SetFlag(arena, &flags, S("keyboardActivatable"), behavior.KeyboardActivatable);
            SetFlag(arena, &flags, S("skipTabOrder"), behavior.SkipTabOrder);
            SetFlag(arena, &flags, S("hideScrollbar"), behavior.HideScrollbar);
            return flags;
        }

        Json::Value CaptureState(SArena* arena, const ElementState& state)
        {
            Json::Value result = Json::MakeObject(arena, 3);
            SetFlag(arena, &result, S("hot"), state.IsHot);
            SetFlag(arena, &result, S("active"), state.IsActive);
            SetFlag(arena, &result, S("dropTarget"), state.IsDropTarget);
            SetName(arena, &result, S("keyboardFocus"), c_focusNames, (u32)state.KeyboardFocus);
            return result;
        }

        Json::Value CaptureScroll(SArena* arena, f64 x, f64 y, f64 overflowWidth, f64 overflowHeight, f64 targetX, f64 targetY)
        {
            Json::Value scroll = Json::MakeObject(arena, 6);
            Json::ObjectSet(arena, &scroll, S("x"), Json::MakeNumber(x));
            Json::ObjectSet(arena, &scroll, S("y"), Json::MakeNumber(y));
            Json::ObjectSet(arena, &scroll, S("overflowWidth"), Json::MakeNumber(overflowWidth));
            Json::ObjectSet(arena, &scroll, S("overflowHeight"), Json::MakeNumber(overflowHeight));
            SetNumber(arena, &scroll, S("targetX"), targetX, x);
            SetNumber(arena, &scroll, S("targetY"), targetY, y);
            return scroll;
        }

        Json::Value CaptureElementDefaults(SArena* arena)
        {
            g_CapturingDefaults = true;
            Json::Value result = Json::MakeObject(arena, 15);
            Json::ObjectSet(arena, &result, S("id"), Json::MakeString(arena, S("")));
            Json::ObjectSet(arena, &result, S("elementId"), Json::MakeNull());
            Json::ObjectSet(arena, &result, S("type"), Json::MakeString(arena, S("")));
            Json::ObjectSet(arena, &result, S("name"), Json::MakeNull());
            Json::ObjectSet(arena, &result, S("parent"), Json::MakeNull());
            Json::ObjectSet(arena, &result, S("visualParent"), Json::MakeNull());
            Json::Value geometry = Json::MakeObject(arena, 4);
            Json::ObjectSet(arena, &geometry, S("border"), CaptureRect(arena, {}));
            Json::ObjectSet(arena, &geometry, S("content"), CaptureRect(arena, {}));
            Json::ObjectSet(arena, &geometry, S("hit"), CaptureRect(arena, {}));
            Json::ObjectSet(arena, &geometry, S("transform"), CaptureTransform(arena, {}));
            Json::ObjectSet(arena, &result, S("geometry"), geometry);
            Json::ObjectSet(arena, &result, S("layout"), CaptureLayout(arena, {}));
            Json::ObjectSet(arena, &result, S("style"), CaptureStyle(arena, {}));
            Json::ObjectSet(arena, &result, S("behavior"), CaptureBehavior(arena, {}));
            Json::ObjectSet(arena, &result, S("state"), CaptureState(arena, {}));
            Json::ObjectSet(arena, &result, S("scroll"), CaptureScroll(arena, 0, 0, 0, 0, 0, 0));
            Json::ObjectSet(arena, &result, S("diagnostics"), Json::MakeArray(arena, 0));
            Json::ObjectSet(arena, &result, S("data"), Json::MakeObject(arena, 0));
            g_CapturingDefaults = false;
            return result;
        }

        void StripDefaults(Json::Value* data, const Json::Value* defaults, const SChar* type)
        {
            if (!Json::IsObject(data)) return;
            u32 kept = 0;
            for (u32 i = 0; i < data->ObjectValue.Count; ++i)
            {
                Json::Member& member = data->ObjectValue.Members[i];
                const Json::Value* fallback = Json::Get(defaults, member.Key);
                if (!fallback)
                {
                    SChar message[256];
                    SStr_Format(message, S("%s data has a field, %s, that its default data lacks: CaptureData must write every field"),
                        type, member.Key);
                    S_FAIL(message);
                }
                if (Json::IsObject(&member.Value) && Json::IsObject(fallback))
                {
                    StripDefaults(&member.Value, fallback, type);
                    if (!member.Value.ObjectValue.Count) continue;
                }
                else if (Json::Equal(&member.Value, fallback)) continue;
                data->ObjectValue.Members[kept++] = member;
            }
            data->ObjectValue.Count = kept;
        }

        bool ChildrenOverflow(const Element& element)
        {
            const Rect32 box = element.Geometry.PaddingRect;
            for (const Element* child = FirstChildOf(&element); child; child = NextSiblingOf(child))
            {
                if (child->Layout.Position == Position::Absolute) continue;
                const Rect32 rect = child->Geometry.BorderRect;
                if (rect.Left < box.Left || rect.Top < box.Top || rect.Right > box.Right || rect.Bottom > box.Bottom) return true;
            }
            return false;
        }

        Json::Value CaptureElement(SArena* arena, const Element& element, Rect32 viewport, Json::Value data, Json::Value name,
            const Json::Value* dataDefaults)
        {
            Json::Value result = Json::MakeObject(arena, 14);
            auto field = [&](const SChar* key, Json::Value value)
            {
                if (!Json::IsObject(&value) || value.ObjectValue.Count) Json::ObjectSet(arena, &result, key, value);
            };
            field(S("id"), Json::MakeString(arena, element.ID.Text));
            field(S("elementId"), CaptureID(arena, element.ID));
            field(S("type"), Json::MakeString(arena, element.Type->Name));
            if (Json::IsString(&name)) field(S("name"), name);
            const Element* parent = LogicalParentOf(&element);
            const Element* visualParent = VisualParentOf(&element);
            if (parent) field(S("parent"), CaptureID(arena, parent->ID));
            if (visualParent && visualParent != parent) field(S("visualParent"), CaptureID(arena, visualParent->ID));

            const Rect32 border = WindowRect(&element, element.Geometry.BorderRect);
            const Rect32 content = WindowRect(&element, element.Geometry.ContentRect);
            const Rect32 hit = RectIntersection(HitRect(&element), viewport);
            Json::Value geometry = Json::MakeObject(arena, 4);
            Json::ObjectSet(arena, &geometry, S("border"), CaptureRect(arena, border));
            if (!SameRect(content, border)) Json::ObjectSet(arena, &geometry, S("content"), CaptureRect(arena, content));
            if (!SameRect(hit, border)) Json::ObjectSet(arena, &geometry, S("hit"), CaptureRect(arena, hit));
            if (!element.VisualTransform.IsIdentity())
                Json::ObjectSet(arena, &geometry, S("transform"), CaptureTransform(arena, element.VisualTransform));
            field(S("geometry"), geometry);
            field(S("layout"), CaptureLayout(arena, element.Layout));
            field(S("style"), CaptureStyle(arena, element.Style));
            field(S("behavior"), CaptureBehavior(arena, element.Behavior));
            field(S("state"), CaptureState(arena, element.State));
            if (element.Internal.Scrollable)
            {
                field(S("scroll"), CaptureScroll(arena, element.Scroll.PositionX, element.Scroll.PositionY, element.Geometry.OverflowSize.Width,
                    element.Geometry.OverflowSize.Height, element.Scroll.TargetX, element.Scroll.TargetY));
            }

            Json::Value diagnostics = Json::MakeArray(arena, 2);
            auto diagnose = [&](const SChar* code) { Json::ArrayPush(arena, &diagnostics, Json::MakeString(arena, code)); };
            const bool emptyWidth = border.Right <= border.Left;
            const bool emptyHeight = border.Bottom <= border.Top;
            const bool empty = emptyWidth || emptyHeight;
            const bool intentionalWidthZero = element.Layout.Width.Kind == SizeKind::Pixels && element.Layout.Width.Value == 0
                && element.Layout.FlexGrow == 0.0f;
            const bool intentionalHeightZero = element.Layout.Height.Kind == SizeKind::Pixels && element.Layout.Height.Value == 0
                && element.Layout.FlexGrow == 0.0f;
            const bool intentionalZero = empty && (!emptyWidth || intentionalWidthZero) && (!emptyHeight || intentionalHeightZero);
            bool inherited = false;
            if (visualParent)
            {
                const Rect32 parentBorder = WindowRect(visualParent, visualParent->Geometry.BorderRect);
                inherited = parentBorder.Right <= parentBorder.Left || parentBorder.Bottom <= parentBorder.Top
                    || !SameRect(RectIntersection(HitRect(visualParent), viewport), parentBorder);
            }
            if (!inherited)
            {
                if (empty && !intentionalZero) diagnose(S("zeroSize"));
                else if (!empty && hit.Right <= hit.Left) diagnose(S("clipped"));
                else if (!empty && !SameRect(hit, border)) diagnose(S("partiallyClipped"));
            }
            if (!empty && !element.Internal.Scrollable && ChildrenOverflow(element)) diagnose(S("overflow"));
            if (const Json::Value* truncated = Json::Get(&data, S("truncated")); truncated && Json::AsBool(truncated)) diagnose(S("truncated"));
            if (diagnostics.ArrayValue.Count) field(S("diagnostics"), diagnostics);

            StripDefaults(&data, dataDefaults, element.Type->Name);
            field(S("data"), data);
            return result;
        }

        const Json::Value* OwnName(const Json::Value& data)
        {
            constexpr const SChar* keys[] = { S("label"), S("title"), S("text") };
            for (const SChar* key : keys)
            {
                const Json::Value* value = Json::Get(&data, key);
                if (value && Json::IsString(value) && value->StringValue.Length) return value;
            }
            return nullptr;
        }

        const Json::Value* OwnIcon(const Json::Value& data)
        {
            const Json::Value* icon = Json::Get(&data, S("icon"));
            return icon && Json::IsString(icon) ? icon : nullptr;
        }

        struct CapturedElement
        {
            const Element* Source = nullptr;
            u16 Depth = 0;
            Json::Value Data = {};
            const Json::Value* Defaults = nullptr;
        };

        Json::Value AccessibleName(SArena* arena, const CapturedElement* captured, u32 count, u32 index)
        {
            const Element& element = *captured[index].Source;
            if (!element.Behavior.MouseClickable && !element.Behavior.KeyboardFocusable) return Json::MakeNull();
            if (const Json::Value* own = OwnName(captured[index].Data)) return *own;

            constexpr u32 c_maxName = 160;
            SChar* text = (SChar*)SArena_Alloc(arena, (c_maxName + 1) * sizeof(SChar), alignof(SChar));
            u32 length = 0;
            const Json::Value* icon = OwnIcon(captured[index].Data);
            for (u32 i = index + 1; i < count && captured[i].Depth > captured[index].Depth && length < c_maxName;)
            {
                const Json::Value* part = OwnName(captured[i].Data);
                if (!part)
                {
                    if (!icon) icon = OwnIcon(captured[i].Data);
                    ++i;
                    continue;
                }
                if (length) text[length++] = u' ';
                const u32 take = min(part->StringValue.Length, c_maxName - min(length, c_maxName));
                memcpy(text + length, part->StringValue.Chars, take * sizeof(SChar));
                length += take;
                const u16 depth = captured[i].Depth;
                for (++i; i < count && captured[i].Depth > depth; ++i) {}
            }
            if (!length) return icon ? *icon : Json::MakeNull();
            text[length] = 0;
            Json::Value result = {};
            result.Type = Json::Type::String;
            result.StringValue = { text, length };
            return result;
        }
    }

    namespace
    {
        Json::Value CaptureDrop(SArena* arena)
        {
            const auto& drop = g_Context->Drop;
            if (!drop.Active) return Json::MakeNull();
            Json::Value result = Json::MakeObject(arena, 8);
            Json::ObjectSet(arena, &result, S("x"), Json::MakeNumber(drop.Position.X));
            Json::ObjectSet(arena, &result, S("y"), Json::MakeNumber(drop.Position.Y));
            constexpr const SChar* c_kindNames[] = { S("files"), S("virtualFiles"), S("urls"), S("text"), S("html"), S("image") };
            static_assert(::Input::DropKind::Files == 1 && ::Input::DropKind::Image == 1 << 5, "Kind names follow the kinds' bits");
            Json::Value kinds = Json::MakeArray(arena, 6);
            for (u32 i = 0; i < 6; ++i)
                if (drop.Summary.Kinds & (1u << i)) Json::ArrayPush(arena, &kinds, Json::MakeString(arena, c_kindNames[i]));
            Json::ObjectSet(arena, &result, S("kinds"), kinds);
            Json::ObjectSet(arena, &result, S("fileCount"), Json::MakeNumber(drop.Summary.FileCount));
            Json::ObjectSet(arena, &result, S("virtualFileCount"), Json::MakeNumber(drop.Summary.VirtualFileCount));
            Json::ObjectSet(arena, &result, S("target"), CaptureID(arena, drop.TargetID));
            Json::ObjectSet(arena, &result, S("hit"), CaptureID(arena, drop.HitID));
            return result;
        }
    }

    FrameSnapshot CaptureFrame(SArena* destination)
    {
        S_FAIL_IF(!g_Context || !destination || destination == g_Context->FrameContext->Arena,
            S("Frame capture requires a separate destination arena"));
        S_FAIL_IF(SCurrentThreadId() != g_Context->OwnerThread || !g_Context->FrameDataActive || !g_Context->FrameComplete,
            S("Frame capture requires a completed UI frame, on the context's thread"));
        FrameSnapshot snapshot = { g_Context->CurrentFrame, Json::MakeObject(destination, 12) };
        Json::ObjectSet(destination, &snapshot.Root, S("schemaVersion"), Json::MakeNumber(2));
        Json::ObjectSet(destination, &snapshot.Root, S("frame"), Json::MakeNumber(snapshot.Frame));
        Json::ObjectSet(destination, &snapshot.Root, S("width"), Json::MakeNumber(GetWindowSize().Width));
        Json::ObjectSet(destination, &snapshot.Root, S("height"), Json::MakeNumber(GetWindowSize().Height));
        Json::ObjectSet(destination, &snapshot.Root, S("scale"), Json::MakeNumber(g_Context->FrameContext->Scale));
        Json::ObjectSet(destination, &snapshot.Root, S("coordinateSpace"), Json::MakeString(destination, S("logical")));
        Json::ObjectSet(destination, &snapshot.Root, S("hot"), CaptureID(destination, GetHotID()));
        Json::ObjectSet(destination, &snapshot.Root, S("active"), CaptureID(destination, GetActiveID(MouseButton::Left)));
        const KeyboardFocusInfo focus = GetKeyboardFocus();
        Json::ObjectSet(destination, &snapshot.Root, S("focus"), CaptureID(destination, focus.TargetID));
        Json::ObjectSet(destination, &snapshot.Root, S("focusState"), Json::MakeString(destination, FocusName(focus.State)));

        const Point32 mouse = g_Context->MousePosition;
        Json::Value pointer = Json::MakeObject(destination, 6);
        Json::ObjectSet(destination, &pointer, S("x"), Json::MakeNumber(mouse.X));
        Json::ObjectSet(destination, &pointer, S("y"), Json::MakeNumber(mouse.Y));
        Json::Value buttons = Json::MakeObject(destination, 3);
        Json::ObjectSet(destination, &buttons, S("left"), Json::MakeBool(IsMouseButtonDown(MouseButton::Left)));
        Json::ObjectSet(destination, &buttons, S("middle"), Json::MakeBool(IsMouseButtonDown(MouseButton::Middle)));
        Json::ObjectSet(destination, &buttons, S("right"), Json::MakeBool(IsMouseButtonDown(MouseButton::Right)));
        Json::ObjectSet(destination, &pointer, S("buttons"), buttons);
        Json::ObjectSet(destination, &pointer, S("hover"), CaptureID(destination, g_Context->HoverTarget ? g_Context->HoverTarget->ID : ElementID{}));
        Json::ObjectSet(destination, &pointer, S("press"), CaptureID(destination, g_Context->PressTargetID));
        Json::ObjectSet(destination, &pointer, S("scroll"), CaptureID(destination, g_Context->ScrollTargetID));
        Json::ObjectSet(destination, &snapshot.Root, S("pointer"), pointer);
        Json::ObjectSet(destination, &snapshot.Root, S("drop"), CaptureDrop(destination));

        const u32 capacity = SSparseSet_Count(&g_Context->ElementPool);
        auto* captured = (CapturedElement*)SArena_Alloc(destination, (size_t)capacity * sizeof(CapturedElement), alignof(CapturedElement));
        auto* types = (const ElementType**)SArena_Alloc(destination, (size_t)capacity * sizeof(ElementType*), alignof(ElementType*));
        auto* typeDefaults = (Json::Value*)SArena_Alloc(destination, (size_t)capacity * sizeof(Json::Value), alignof(Json::Value));
        u32 typeCount = 0;
        u32 count = 0;
        TraversePreOrder(GetRootElement(), [&](const Element* element, u16 depth)
        {
            S_FAIL_IF(count >= capacity, S("Frame capture found more elements than the pool holds"));
            ValidateElementData(*element, *element->Type);
            u32 type = 0;
            while (type < typeCount && types[type] != element->Type) ++type;
            if (type == typeCount)
            {
                void* initial = nullptr;
                if (element->Type->DataSize > 0)
                {
                    initial = SArena_Alloc(destination, element->Type->DataSize, element->Type->DataAlignment);
                    element->Type->Initialize(initial);
                }
                types[typeCount] = element->Type;
                typeDefaults[typeCount++] = element->Type->Capture(initial, destination);
            }
            captured[count++] = { element, depth, element->Type->Capture(element->Data, destination), &typeDefaults[type] };
            return true;
        });

        const Size32 window = GetWindowSize();
        const Rect32 viewport = { 0, 0, (i32)window.Width, (i32)window.Height };
        Json::Value elements = Json::MakeArray(destination, count);
        for (u32 i = 0; i < count; ++i)
        {
            const Json::Value name = AccessibleName(destination, captured, count, i);
            Json::ArrayPush(destination, &elements,
                CaptureElement(destination, *captured[i].Source, viewport, captured[i].Data, name, captured[i].Defaults));
        }
        Json::ObjectSet(destination, &snapshot.Root, S("elements"), elements);
        snapshot.ElementDefaults = CaptureElementDefaults(destination);
        snapshot.DataDefaults = Json::MakeObject(destination, typeCount);
        for (u32 i = 0; i < typeCount; ++i) Json::ObjectSet(destination, &snapshot.DataDefaults, types[i]->Name, typeDefaults[i]);
        return snapshot;
    }

    namespace
    {
        struct PropertyAlias
        {
            const SChar* Section;
            const SChar* Key;
            const SChar* Target;
        };
        constexpr PropertyAlias c_propertyAliases[] = {
            { nullptr, S("visualParent"), S("parent") },
            { S("geometry"), S("content"), S("border") },
            { S("geometry"), S("hit"), S("border") },
            { S("scroll"), S("targetX"), S("x") },
            { S("scroll"), S("targetY"), S("y") },
        };

        const Json::Value* MemberOf(const Json::Value* object, const SChar* key) { return object ? Json::Get(object, key) : nullptr; }
    }

    PropertyLookup FindProperty(const FrameSnapshot& snapshot, const Json::Value* element, const Json::Value* path)
    {
        const Json::Value* actual = element;
        const Json::Value* known = &snapshot.ElementDefaults;
        const u32 count = path && Json::IsArray(path) ? path->ArrayValue.Count : 0;
        for (u32 i = 0; i < count; ++i)
        {
            const SChar* key = Json::AsString(&path->ArrayValue.Items[i]);
            const Json::Value* knownChild = MemberOf(known, key);
            if (i == 0 && !SStr_Compare(key, S("data")))
            {
                const Json::Value* type = MemberOf(element, S("type"));
                knownChild = type && Json::IsString(type) ? MemberOf(&snapshot.DataDefaults, Json::AsString(type)) : nullptr;
            }
            const Json::Value* actualChild = MemberOf(actual, key);
            for (const PropertyAlias& alias : c_propertyAliases)
            {
                if (actualChild || i > 1 || SStr_Compare(alias.Key, key)) continue;
                if (i == 0 ? !alias.Section : alias.Section && !SStr_Compare(alias.Section, Json::AsString(&path->ArrayValue.Items[0])))
                    actualChild = MemberOf(actual, alias.Target);
            }
            if (!actualChild && !knownChild) return { nullptr, known, i };
            actual = actualChild;
            known = knownChild;
        }
        return { actual ? actual : known, known, count };
    }

    u32 GetElementPoolCount() { return SSparseSet_Count(&g_Context->ElementPool); }

    u32 GetElementPoolCapacity() { return g_Context->ElementPool.DenseCapacity; }

    PhaseTimings GetPhaseTimings() { return g_Context->Phases; }
}
