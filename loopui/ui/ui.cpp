#include "loopui/pch.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/time.h"
#include "loopui/platform/input/drop_internal.h"

namespace UI
{
    namespace Internal
    {
        Context* g_Context = nullptr;
        void (*g_onTextFrameEnd)() = nullptr;
        void (*g_onTextShutdown)() = nullptr;
    }

    Corners InnerClipRadii(const Element* element)
    {
        if (!element) return {};

        const Corners radii = element->Style.BorderRadius;
        const Edges border = element->Layout.Border;

        auto inner = [](u16 radius, u16 edgeA, u16 edgeB) -> u16
        {
            const u16 inset = LoopUI::Max(edgeA, edgeB);
            return radius > inset ? (u16)(radius - inset) : (u16)0;
        };

        return {
            inner(radii.TopLeft, border.Left, border.Top),
            inner(radii.TopRight, border.Right, border.Top),
            inner(radii.BottomRight, border.Right, border.Bottom),
            inner(radii.BottomLeft, border.Left, border.Bottom),
        };
    }

    void DrawFocusRing(Rect32 rect, BorderRadius radius, f32 t, i32 offset)
    {
        if (t <= 0.0f) return;
        const Rect32 ring = { rect.Left - offset, rect.Top - offset, rect.Right + offset, rect.Bottom + offset };
        Renderer::DrawRect(ring, Theme::GetColor(Theme::ColorToken::FocusRing).ScaleAlpha(t), 2, (u16)(radius.TopLeft + offset),
            (u16)(radius.TopRight + offset), (u16)(radius.BottomRight + offset), (u16)(radius.BottomLeft + offset));
    }

    namespace
    {
        using Internal::Context;
        using Internal::InputModality;
        using Internal::ScrollChildren;
        using Internal::FrameContext;
        using Internal::ElementDataPool;
        using Internal::g_Context;
        using Internal::DefersScrollExemptChildren;
        using Internal::ForEachChildInPaintOrder;

        constexpr u32 c_initialStringBuckets = 1024;
        constexpr size_t c_internCompactionFloor = 256u * 1024u;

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
                if (focusT > 0.0f) DrawFocusRing(element->Geometry.BorderRect, element->Style.BorderRadius, opacity * focusT);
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
                    Internal::RetireElementInput(element.ID);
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

        Element& MakeElementImpl(Context* ctx, Element* element, ElementID elementId, const ElementOptionsData& options, const ElementType& type)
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
            const bool captureTab = bo.CaptureTab.Or(false);
            const bool activatable = bo.KeyboardActivatable.Or(false) || captureTab;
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
                .CaptureTab = captureTab,
                .TouchActionNone = bo.TouchAction.Or(TouchAction::Auto) == TouchAction::None,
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

            Element* owningRoot = Internal::ResolveParentKeyboardNavRoot(element);
            if (owningRoot && owningRoot->State.KeyboardFocusTargetID == element->ID.Value)
            {
                const KeyboardFocusState state = owningRoot->State.KeyboardFocusTargetState;
                const bool valid = (state == KeyboardFocusState::Hot && flags.KeyboardFocusable)
                                   || (state == KeyboardFocusState::Active && (flags.KeyboardActivatable || flags.IsKeyboardNavRoot()));
                if (!valid && !Internal::RestoreSuspendedKeyboardFocus(element, false)) Internal::ClearKeyboardFocusTarget(owningRoot);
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

    Internal::Context* Internal::Create(SArena* permanentArena, SArena* frameArena, const Theme::AppCatalog& themes,
        const Environment& initialEnv, const HostCallbacks& host)
    {
        Context* ctx = SArena_PushAndZeroStruct(permanentArena, Context);
        ctx->Frame = CreateFrameState(permanentArena, initialEnv, host);
        BindFrameState(ctx->Frame);
        g_Context = ctx;
        ctx->Theme = Theme::Internal::Create(permanentArena, themes);
        Theme::Internal::Bind(ctx->Theme);
        ctx->Settings = Settings::Internal::Create(permanentArena);
        Settings::Internal::Bind(ctx->Settings);
        ctx->Actions = Input::Internal::Create(permanentArena, { SaveSettings, RequestSaveSettings, ConsumeActionEvent });
        Input::Internal::Bind(ctx->Actions);
        Input::Internal::RegisterBuiltins();
        ctx->Touch = CreateTouchState(permanentArena);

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

    void Internal::Destroy(Context* ctx)
    {
        S_FAIL_IF(SCurrentThreadId() != ctx->OwnerThread, S("UI shutdown belongs to the UI thread"));
        Context* previous = g_Context;
        g_Context = ctx;
        SSparseSet_ForEach(&ctx->ElementPool, [](u64, Element& element) { ReleaseElementData(element); });
        for (u32 i = 0; i < ctx->FrameDropCount; ++i) ::Input::Internal::Drop::Release(ctx->FrameDrops[i]);
        ctx->FrameDropCount = 0;
        if (previous == ctx) Bind(nullptr);
        else g_Context = previous;
        for (ElementDataPool* pool = ctx->DataPools; pool; pool = pool->Next) SPool_Release(pool->Slots);
        ctx->DataPools = nullptr;
        SArena_Release(&ctx->StringArenas[0]);
        SArena_Release(&ctx->StringArenas[1]);
        SSparseSet_Release(&ctx->ElementPool);
    }

    void Internal::Bind(Context* ctx)
    {
        g_Context = ctx;
        BindFrameState(ctx ? ctx->Frame : nullptr);
        Theme::Internal::Bind(ctx ? ctx->Theme : nullptr);
        Settings::Internal::Bind(ctx ? ctx->Settings : nullptr);
        Input::Internal::Bind(ctx ? ctx->Actions : nullptr);
        if (ctx) Renderer::SetDefaultFont(Theme::FontFamily(), (u16)Theme::FontSize());
    }

    void Internal::CompleteInitialization() { Input::Internal::CompleteRegistration(); }

    void Internal::RegisterTextCleanup(void (*onFrameEnd)(), void (*onShutdown)())
    {
        g_onTextFrameEnd = onFrameEnd;
        g_onTextShutdown = onShutdown;
    }

    void Internal::ShutdownProcess()
    {
        if (g_onTextShutdown) g_onTextShutdown();
    }

    Color Internal::PrepareFrame(bool systemAppearanceChanged)
    {
        Settings::Internal::SyncMotion();
        if (systemAppearanceChanged && Settings::IsFollowingSystemTheme()) Settings::Internal::RefreshTheme();
        Theme::Internal::UpdateTransitions();
        Renderer::SetDefaultFont(Theme::FontFamily(), (u16)Theme::FontSize());
        return Theme::GetColor(Theme::ColorToken::Background);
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

    void Internal::BeginFrame(Size32 windowSize, f32 scale, u32 doubleClickTimeMs)
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->FrameDataActive, S("Previous UI frame data was not closed"));
        S_FAIL_IF(SCurrentThreadId() != ctx->OwnerThread, S("UI frames run on the thread that created the context"));
        Input::Internal::BeginFrame();
        ctx->FrameDataActive = true;
        ctx->FrameComplete = false;
        ctx->CurrentFrame++;
        ctx->DoubleClickTimeUs = (u64)doubleClickTimeMs * 1000;

        const f32 dt = UI::GetFrameDeltaMs() / 1000.0f;
        const f32 rawRate = (dt > 0.0f && isfinite(dt)) ? 1.0f - powf(2.0f, -60.0f * dt) : 0.0f;
        ctx->AnimRate = Settings::IsMotionReduced() ? 1.0f : max(0.0f, min(rawRate, 1.0f));

        const f32 safeScale = (scale > 0.0f && isfinite(scale)) ? scale : 1.0f;
        ctx->FrameContext->Scale = safeScale;
        ctx->FrameContext->WindowSize = { (u32)(windowSize.Width / safeScale), (u32)(windowSize.Height / safeScale) };
        ctx->FrostEnabled = Settings::IsFrostedLayersEnabled();

        Internal::ResetFrameInput();

        ctx->FloatingStackDepth = 0;
        ctx->FloatingRootClaimID = 0;
        ctx->CurrentFloatingLayer = Layer::Normal;
    }

    void Internal::Build()
    {
        auto* ctx = g_Context;
        Internal::RouteFrameInput();
        ctx->AppBarControlAreaCount = ctx->AppBarDragAreaCount = ctx->BuiltThisFrame = 0;
        ctx->PreviousKeyboardNavRootID = ctx->KeyboardNavRootID;
        ctx->KeyboardNavRootID = 0;
        ctx->KeyboardNavRootExplicitlyChanged = false;
        ctx->StyleStackDepth = 0;
        ctx->CurrentStyle = {};
        ctx->CurrentParent = ctx->CurrentLogicalParent = nullptr;

        const Size32 win = ctx->FrameContext->WindowSize;
        MakeElement(S("__root"), ElementOptions{}.Width(SizePixels(win.Width)).Height(SizePixels(win.Height)).KeyboardNavRootY());
    }

    void Internal::EndFrame()
    {
        auto* ctx = g_Context;
        Internal::CheckBalanced(S("The frame's build"));
        S_FAIL_IF(ctx->StyleStackDepth != 0);

        Internal::ApplyKeyboardScroll();

        if (ctx->Mouse[0].Pressed && ctx->ActiveID[0] == 0)
        {
            Element* root = SSparseSet_Find(&ctx->ElementPool, ctx->KeyboardNavRootID.Value);
            if (!root) root = ctx->RootElement;
            if (root && root->Behavior.IsKeyboardNavRoot()) Internal::ClearKeyboardFocusTarget(root);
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
        if (ctx->Drop.Active && Internal::UpdateDropTarget(true) != ctx->Drop.TargetID)
            UI::RequestNextFrame(UI::FrameReason::Input);

        Crash::NotePhase(Crash::Phase::Render);
        const u64 renderStart = Time::GetHighResTicks();
        if (ctx->RootElement)
        {
            RenderElement(ctx->RootElement);
            if (ctx->CurrentInputModality == InputModality::Keyboard)
                if (Element* focusTarget = Internal::ResolveKeyboardFocusTarget())
                    RenderKeyboardFocusOverlayElement(ctx->RootElement, focusTarget, 1.0f);
        }
        const u64 renderEnd = Time::GetHighResTicks();
        Perf::SetScope(Perf::NoElement);
        if (layout.NeedsAnotherFrame) UI::RequestNextFrame(UI::FrameReason::Animation);

        const f32 measureMs = (f32)((arrangeStart - measureStart) * ticksToMs);
        const f32 arrangeMs = (f32)((renderStart - arrangeStart) * ticksToMs);
        const f32 renderMs = (f32)((renderEnd - renderStart) * ticksToMs);
        Perf::RecordUiPhases(measureMs + arrangeMs, renderMs);
        constexpr f32 c_smoothing = 0.1f;
        ctx->Phases.MeasureMs += (measureMs - ctx->Phases.MeasureMs) * c_smoothing;
        ctx->Phases.ArrangeMs += (arrangeMs - ctx->Phases.ArrangeMs) * c_smoothing;
        ctx->Phases.RenderMs += (renderMs - ctx->Phases.RenderMs) * c_smoothing;

        Internal::PruneKeyboardNavFocus();
        PruneElementPool();
        CompactInternedStrings();
        if (g_onTextFrameEnd) g_onTextFrameEnd();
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

    Element& MakeElement(const SChar* id, const ElementOptionsData& options, const ElementType& type)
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

    Element& MakeElement(const SChar* prefix, u64 key, const ElementOptionsData& options, const ElementType& type)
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

    void Internal::RequestStateAnimation() { UI::RequestNextFrame(UI::FrameReason::Animation); }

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

    SArena* GetArena() { return g_Context->FrameContext->Arena; }
    SArena* GetPermanentArena() { return g_Context->Arena; }
    Size32 GetWindowSize() { return g_Context->FrameContext->WindowSize; }
    Layer GetCurrentFloatingLayer() { return g_Context->CurrentFloatingLayer; }
    bool IsFrostEnabled() { return g_Context->FrostEnabled; }
    Cursor Internal::GetFrameCursor() { return g_Context->FrameCursor; }
    u32 GetCurrentFrame() { return g_Context->CurrentFrame; }
    bool Internal::IsFrameRendering() { return g_Context && g_Context->FrameDataActive && !g_Context->FrameComplete; }
    f32 GetAnimationRate() { return g_Context->AnimRate; }
    u32 GetElementPoolCount() { return SSparseSet_Count(&g_Context->ElementPool); }
    u32 GetElementPoolCapacity() { return g_Context->ElementPool.DenseCapacity; }
    PhaseTimings GetPhaseTimings() { return g_Context->Phases; }

    void Internal::ValidateElementData(const Element& element, const ElementType& type)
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

    void Internal::EndFrameData()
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
}
