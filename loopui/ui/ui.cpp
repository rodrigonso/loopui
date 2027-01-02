#include "loopui/pch.h"
#include "loopui/core/crash_internal.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/materials_internal.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/time.h"

namespace UI
{
    namespace Internal
    {
        Context* g_Context = nullptr;
        void (*g_onTextFrameEnd)() = nullptr;
        void (*g_onTextShutdown)() = nullptr;
        constexpr u32 c_maxOrphanStatePools = 64;
        StatePoolNode g_orphanPoolNodes[c_maxOrphanStatePools] = {};
        u32 g_orphanPoolCount = 0;
        StatePoolNode* g_orphanStatePools = nullptr;

        struct DeferredStateFree
        {
            StatePoolNode* Pool = nullptr;
            void (*Destroy)(void*) = nullptr;
            void* Ptr = nullptr;
        };

        void FinishDeferredStateFree(void* ctx)
        {
            auto* node = (DeferredStateFree*)ctx;
            node->Pool->PendingFrees--;
            if (node->Destroy) node->Destroy(node->Ptr);
            SPool_Free(node->Pool->Slots, node->Ptr);
        }

        StatePoolNode* FindStatePool(StatePoolNode* head, const StatePoolDesc& desc)
        {
            for (StatePoolNode* node = head; node; node = node->Next)
                if (node->Desc == &desc) return node;
            return nullptr;
        }

        StatePoolNode* FindOrCreateStatePool(Context* ctx, const StatePoolDesc& desc)
        {
            StatePoolNode*& head = ctx ? ctx->StatePools : g_orphanStatePools;
            if (StatePoolNode* existing = FindStatePool(head, desc)) return existing;

            StatePoolNode* node = nullptr;
            if (ctx)
            {
                node = SArena_Push<StatePoolNode>(ctx->Arena);
            }
            else
            {
                S_FAIL_IF(g_orphanPoolCount >= c_maxOrphanStatePools, S("Too many context-less state pools"));
                node = &g_orphanPoolNodes[g_orphanPoolCount++];
            }
            *node = { &desc, SPool_Create({ .Name = desc.Name, .SlotSize = desc.SlotSize, .SlotAlignment = desc.SlotAlignment }), 0, head };
            head = node;
            return node;
        }

        static void ResolveShadow(ElementStyle& style, const ElementStyleOptions& options)
        {
            style.HasShadow = options.Shadow.Set;
            style.Shadow = nullptr;
            style.GlassShadow = {};
            if (!style.HasShadow) return;

            const auto& target = *options.Shadow;
            for (u8 i = 0; i < (u8)Theme::Elevation::Count; i++)
            {
                const auto elevation = (Theme::Elevation)i;
                const auto& preset = Theme::Shadow(elevation);
                if (preset != target) continue;
                style.Shadow = &preset;
                if (style.BackgroundColor.A != 255 && (elevation == Theme::Elevation::Raised || elevation == Theme::Elevation::Floating))
                    style.GlassShadow = options.GlassSurface;
                return;
            }
            style.Shadow = SArena_PushCopy(GetArena(), &target, 1);
        }

        Theme::ElevationShadow EffectiveShadow(const ElementStyle& style, Physical::Rect rect)
        {
            if (!style.Shadow) return {};
            if (!style.GlassShadow) return *style.Shadow;

            const f32 thickness = Materials::Internal::GlassThickness(ToLogical(rect.Right - rect.Left), ToLogical(rect.Bottom - rect.Top));
            const f32 depth = 0.45f + 0.55f * thickness;
            const bool clear = *style.GlassShadow == GlassOptics::Clear;
            const f32 regularOpacity = Settings::IsEffectiveThemeDark() ? 0.27f : 1.0f;
            const f32 opacity = depth * (clear ? 0.06f : regularOpacity);
            const f32 ambientFloor = clear ? 8.0f : 0.0f;
            const auto scale = [depth, opacity](Renderer::ShadowStyle shadow, f32 minAlpha = 0) {
                const f32 alpha = shadow.ShadowColor.A;
                shadow.ShadowColor.A = (u8)roundf(max(alpha * opacity, min(alpha, minAlpha)));
                shadow.BlurRadius *= depth;
                shadow.OffsetX *= depth;
                shadow.OffsetY *= depth;
                shadow.Spread *= depth;
                return shadow;
            };
            return { scale(style.Shadow->Key), scale(style.Shadow->Ambient, ambientFloor) };
        }

        void DrainDeferredCleanups(Context* ctx)
        {
            if (!ctx) return;
            DeferredCleanup* node = ctx->DeferredCleanups;
            ctx->DeferredCleanups = nullptr;
            ctx->DeferredCleanupsTail = nullptr;
            while (node)
            {
                DeferredCleanup* next = node->Next;
                if (node->Fn) node->Fn(node->Ctx);
                node = next;
            }
        }

        void ReleaseDeferredArena(void* ctx)
        {
            SArena_Release((SArena*)ctx);
        }

        void CheckStatePoolLeaks(const StatePoolNode* head)
        {
            u32 totalLeaked = 0;
            const char* firstName = nullptr;
            for (const StatePoolNode* node = head; node; node = node->Next)
            {
                const u32 count = SPool_Live(node->Slots);
                if (!count) continue;
                if (!firstName) firstName = node->Desc->Name;
                totalLeaked += count;
                Log::Error("UI state leak: %u unreleased %s instance(s)", count, node->Desc->Name);
            }
            if (totalLeaked > 0)
            {
                SChar msg[256];
                SStr_Format(msg, S("Unreleased UI component state detected at shutdown (%u leaked, e.g. %hs). Call ReleaseState() for every MakeState()."),
                    totalLeaked, firstName ? firstName : "unknown");
                S_FAIL(msg);
            }
        }
    }

    Physical::Corners InnerClipRadii(const Element* element)
    {
        return element ? Internal::InsetCorners(element->Style.BorderRadius, element->Layout.Border) : Physical::Corners{};
    }

    namespace
    {
        constexpr i32 c_focusRingOffset = 3;
        constexpr i32 c_focusRingGap = 1;

        Color FocusedBorderColor()
        {
            const Color focus = Theme::GetColor(Theme::ColorToken::BorderFocus);
            const f32 delta = fabsf((f32)focus.Luminance() - (f32)Theme::GetColor(Theme::ColorToken::Background).Luminance()) / 255.0f;
            const f32 dampen = LoopUI::Min(LoopUI::Max(1.0f - (delta - 0.25f) * 0.75f, 0.50f), 1.0f);
            return focus.ScaleAlpha((Theme::Internal::IsActiveDark() ? 0.38f : 0.32f) * dampen);
        }
    }

    void Internal::ApplyFocusedBorder(Element& element, bool active)
    {
        if (active && !element.Behavior.Disabled && !element.Behavior.SuppressKeyboardFocusRing
            && element.Style.BorderColor == Theme::GetColor(Theme::ColorToken::Border))
        {
            element.Style.BorderColor = FocusedBorderColor();
        }
    }

    void DrawFocusRing(Physical::Rect rect, Physical::Corners radius, f32 t, i32 offset)
    {
        if (t <= 0.0f) return;
        if (offset <= 0) offset = ToPhysical(c_focusRingOffset);
        const i32 width = LoopUI::Max(offset - ToPhysical(c_focusRingGap), 1);
        const i32 slack = ToPhysical(1);
        const Physical::RectF clip = Renderer::Internal::CurrentClipBounds();
        const auto low = [&](i32 edge, f32 limit) {
            return (f32)(edge + slack) < limit ? edge - offset : LoopUI::Max(edge - offset, (i32)ceilf(limit - 0.01f));
        };
        const auto high = [&](i32 edge, f32 limit) {
            return (f32)(edge - slack) > limit ? edge + offset : LoopUI::Min(edge + offset, (i32)floorf(limit + 0.01f));
        };
        const Physical::Rect ring = { low(rect.Left, clip.Left), low(rect.Top, clip.Top), high(rect.Right, clip.Right), high(rect.Bottom, clip.Bottom) };
        const Physical::Corners ringRadius = { (u16)(radius.TopLeft + offset), (u16)(radius.TopRight + offset),
            (u16)(radius.BottomRight + offset), (u16)(radius.BottomLeft + offset) };
        Renderer::DrawRect(ring, Theme::GetColor(Theme::ColorToken::FocusRing).ScaleAlpha(t), (u16)width, ringRadius);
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

        constexpr u64 c_floatingSalt = HashString(S("__floating"));

        u64 FloatingSeed(const Element* declaredIn) { return HashCombine(declaredIn->ID.Value, c_floatingSalt); }

        SArena* StringArena(Context* ctx) { return ctx->Strings.Arenas[ctx->Strings.ArenaIndex]; }

        void ResizeStringBuckets(Context* ctx, u32 bucketCount)
        {
            auto& table = ctx->Strings;
            auto** buckets = SArena_PushArray<Internal::StringTable::Entry*>(StringArena(ctx), bucketCount);
            for (u32 i = 0; i < table.BucketCount; i++)
            {
                for (auto* entry = table.Buckets[i]; entry;)
                {
                    auto* next = entry->Next;
                    auto** bucket = &buckets[entry->Hash & (bucketCount - 1)];
                    entry->Next = *bucket;
                    *bucket = entry;
                    entry = next;
                }
            }
            table.Buckets = buckets;
            table.BucketCount = bucketCount;
        }

        const SChar* InternString(const SChar* text, u64 hash)
        {
            Context* ctx = g_Context;
            auto& table = ctx->Strings;
            for (auto* entry = table.Buckets[hash & (table.BucketCount - 1)]; entry; entry = entry->Next)
                if (entry->Hash == hash && SStr_Compare(entry->Text, text) == 0) return entry->Text;

            if (table.Count >= table.BucketCount) ResizeStringBuckets(ctx, table.BucketCount * 2);

            SArena* arena = StringArena(ctx);
            auto* entry = SArena_Push<Internal::StringTable::Entry>(arena);
            const u32 length = SStr_Length(text);
            SChar* copy = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
            SStr_CopyCounted(copy, length + 1, text, length);
            auto** bucket = &table.Buckets[hash & (table.BucketCount - 1)];
            *entry = { *bucket, hash, copy };
            *bucket = entry;
            table.Count++;
            return copy;
        }

        void CompactInternedStrings()
        {
            Context* ctx = g_Context;
            auto& table = ctx->Strings;
            SArena* previous = StringArena(ctx);
            if (previous->Used < c_internCompactionFloor || previous->Used < table.BytesAfterCompaction * 2) return;

            table.ArenaIndex ^= 1;
            SArena_Reset(StringArena(ctx));
            u32 bucketCount = c_initialStringBuckets;
            while (bucketCount < SSparseSet_Count(&ctx->ElementPool)) bucketCount *= 2;
            table.BucketCount = 0;
            table.Count = 0;
            ResizeStringBuckets(ctx, bucketCount);
            SSparseSet_ForEach(&ctx->ElementPool, [](u64, Element& element)
            {
                if (element.IDText) element.IDText = InternString(element.IDText, HashString(element.IDText));
            });
            SArena_Reset(previous);
            table.BytesAfterCompaction = StringArena(ctx)->Used;
        }

        template <typename Func> S_FORCEINLINE bool VisitPaintChildren(Element* element, Func&& visit)
        {
            const bool scrollable = element->Internal.Scrollable;
            const bool deferExempt = DefersScrollExemptChildren(element);
            if (scrollable) Renderer::PushMatrix(Matrix3x2::Translation(-(f32)element->Scroll.Transform.X, -(f32)element->Scroll.Transform.Y));
            const bool cont = ForEachChildInPaintOrder<false>(element, deferExempt ? ScrollChildren::Scrolled : ScrollChildren::All, visit);
            if (scrollable) Renderer::PopMatrix();
            if (deferExempt && cont) return ForEachChildInPaintOrder<false>(element, ScrollChildren::Exempt, visit);
            return cont;
        }

        bool PushElementVisualTransform(Element* el)
        {
            if (el->VisualTransform.IsIdentity()) return false;
            const Physical::Transform t = el->LocalVisualTransform();
            Renderer::PushMatrix({ t.ScaleX, 0, 0, t.ScaleY, t.TranslateX, t.TranslateY });
            return true;
        }

        bool ElementIsClippedOut(const Element* el)
        {
            const Physical::Rect margin = LayoutMarginRect(el->Geometry);
            Physical::Rect b = margin;
            if (el->Style.Shadow)
            {
                const auto expand = [&](const Renderer::ShadowStyle& s)
                {
                    if (s.ShadowColor.A == 0) return;
                    const f32 e = ToPhysical(s.BlurRadius + s.Spread);
                    const f32 offsetX = ToPhysical(s.OffsetX), offsetY = ToPhysical(s.OffsetY);
                    b.Left = min(b.Left, margin.Left - max(0, (i32)ceilf(e - offsetX)));
                    b.Top = min(b.Top, margin.Top - max(0, (i32)ceilf(e - offsetY)));
                    b.Right = max(b.Right, margin.Right + max(0, (i32)ceilf(e + offsetX)));
                    b.Bottom = max(b.Bottom, margin.Bottom + max(0, (i32)ceilf(e + offsetY)));
                };
                const auto shadow = Internal::EffectiveShadow(el->Style, el->Geometry.BorderRect);
                expand(shadow.Key);
                expand(shadow.Ambient);
            }
            if (el->State.FocusT > 0.0f)
            {
                const i32 ring = ToPhysical(c_focusRingOffset);
                b = { b.Left - ring, b.Top - ring, b.Right + ring, b.Bottom + ring };
            }
            if (b.Right <= b.Left || b.Bottom <= b.Top) return false;
            return !Renderer::RectIntersectsCurrentClip((f32)b.Left, (f32)b.Top, (f32)(b.Right - b.Left), (f32)(b.Bottom - b.Top));
        }

        void SetBackdropInk(Renderer::Internal::BackdropScope& scope)
        {
            scope.Invert = Settings::IsEffectiveThemeDark();
            const auto& alternate = scope.Invert ? Theme::GetBuiltInLight() : Theme::GetBuiltInDark();
            const auto ink = [&](Theme::ColorToken token) -> Renderer::Internal::BackdropScope::Ink {
                return { Theme::GetColor(token), alternate.Colors[(u8)token] };
            };
            scope.Colors[0] = ink(Theme::ColorToken::Text);
            scope.Colors[1] = ink(Theme::ColorToken::TextSecondary);
            scope.Colors[2] = ink(Theme::ColorToken::TextMuted);
        }

        S_FORCEINLINE void RenderElement(Element* element, bool trackOpaqueFills)
        {
            if (!element) return;
            const bool visible = element->Internal.Visible;
            const bool clipChildren = element->Internal.ClipChildren;
            const f32 opacity = element->Style.Opacity;
            const bool hasOpacity = opacity < 1.0f;
            if (opacity <= 0.0f || (!visible && (clipChildren || !element->Hierarchy.First))) return;

            const bool hasTransform = PushElementVisualTransform(element);
            const bool hasPixelSnapping = element->Style.PixelSnapping != 0;
            const bool prevPixelSnapping = hasPixelSnapping ? Renderer::SetPixelSnapping(element->Style.PixelSnapping == 2u) : true;
            const bool paintsSelf = visible && (element->Geometry.CumulativeVisualTransform.IsIdentity() || !ElementIsClippedOut(element));
            if (!paintsSelf && (clipChildren || !element->Hierarchy.First))
            {
                if (hasPixelSnapping) Renderer::SetPixelSnapping(prevPixelSnapping);
                if (hasTransform) Renderer::PopMatrix();
                return;
            }

            Renderer::Internal::OpaqueFillRange previousFill;
            if (trackOpaqueFills) Renderer::Internal::PushOpaqueFillScope(previousFill);
            if (hasOpacity) Renderer::PushOpacity(opacity);
            Renderer::Internal::BackdropScope backdrop;
            Renderer::Internal::BackdropScope* previousBackdrop = nullptr;
            Element* const prevRendering = g_Context->RenderingElement;
            if (paintsSelf && element->Style.RenderBackground)
            {
                Perf::SetScope(element->State.PerfPlace);
                g_Context->RenderingElement = element;
                if (element->Style.Backdrop)
                    Internal::DrawElementShader(element, g_Context->FrameContext->Backdrops.Data[element->Style.Backdrop - 1], &backdrop);
                if (backdrop.Source) SetBackdropInk(backdrop);
                if (element->Style.Backdrop || element->Style.BackgroundColor.A == 255)
                    previousBackdrop = Renderer::Internal::PushBackdropScope(backdrop);
                element->Style.RenderBackground(element);
                g_Context->RenderingElement = prevRendering;
            }
            if (clipChildren)
            {
                Renderer::PushClipRect(element->Geometry.PaddingRect, InnerClipRadii(element));
            }

            bool hasPointerDescendants = false;
            VisitPaintChildren(element, [&](Element* child)
            {
                RenderElement(child, trackOpaqueFills);
                hasPointerDescendants = hasPointerDescendants || Internal::SubtreeParticipatesInPointerRouting(child);
                return true;
            });
            element->MayHavePointerDescendants = hasPointerDescendants;

            if (clipChildren) Renderer::PopClipRect();
            if (paintsSelf && element->Style.RenderForeground)
            {
                Perf::SetScope(element->State.PerfPlace);
                g_Context->RenderingElement = element;
                element->Style.RenderForeground(element);
                g_Context->RenderingElement = prevRendering;
            }
            if (backdrop.Source || previousBackdrop) Renderer::Internal::PopBackdropScope(previousBackdrop);
            if (hasOpacity) Renderer::PopOpacity();
            if (trackOpaqueFills) Renderer::Internal::PopOpaqueFillScope(previousFill);
            if (hasPixelSnapping) Renderer::SetPixelSnapping(prevPixelSnapping);
            if (hasTransform) Renderer::PopMatrix();
        }

        void RenderKeyboardFocusOverlay(Element* focusTarget)
        {
            constexpr u32 c_maxDepth = 128;
            Element* chain[c_maxDepth];
            u32 depth = 0;
            for (Element* el = focusTarget; el && depth < c_maxDepth; el = VisualParentOf(el)) chain[depth++] = el;
            if (depth == 0 || chain[depth - 1] != g_Context->RootElement) return;

            bool hasTransform[c_maxDepth], hasClip[c_maxDepth], hasScroll[c_maxDepth], hasSnap[c_maxDepth], prevSnap[c_maxDepth];
            f32 opacity = 1.0f;
            u32 pushed = 0;
            bool visible = true;
            for (u32 k = 0; k < depth; ++k)
            {
                Element* el = chain[depth - 1 - k];
                if (el->Style.Opacity <= 0.0f || (!el->Internal.Visible && el->Internal.ClipChildren)) { visible = false; break; }
                hasTransform[k] = PushElementVisualTransform(el);
                hasSnap[k] = el->Style.PixelSnapping != 0;
                prevSnap[k] = hasSnap[k] ? Renderer::SetPixelSnapping(el->Style.PixelSnapping == 2u) : true;
                opacity *= el->Style.Opacity;
                hasClip[k] = k + 1 < depth && el->Internal.ClipChildren;
                if (hasClip[k])
                {
                    const Physical::Rect clip = el->Geometry.PaddingRect;
                    const i32 ring = ToPhysical(c_focusRingOffset);
                    Renderer::PushClipRect({ clip.Left - ring, clip.Top - ring, clip.Right + ring, clip.Bottom + ring });
                }
                hasScroll[k] = false;
                if (k + 1 < depth && el->Internal.Scrollable)
                {
                    const Element* next = chain[depth - 2 - k];
                    if (!(next->Layout.IgnoresParentScroll && DefersScrollExemptChildren(el)))
                    {
                        Renderer::PushMatrix(Matrix3x2::Translation(-(f32)el->Scroll.Transform.X, -(f32)el->Scroll.Transform.Y));
                        hasScroll[k] = true;
                    }
                }
                pushed = k + 1;
            }

            if (visible && focusTarget->Internal.Visible && !focusTarget->Behavior.SuppressKeyboardFocusRing
                && RectIntersects(focusTarget->Geometry.BorderRect, focusTarget->Geometry.ClipRect))
            {
                const f32 focusT = focusTarget->State.SampleFocusT();
                if (focusT > 0.0f) DrawFocusRing(focusTarget->Geometry.BorderRect, focusTarget->Style.BorderRadius, opacity * focusT);
            }

            for (u32 k = pushed; k-- > 0;)
            {
                if (hasScroll[k]) Renderer::PopMatrix();
                if (hasClip[k]) Renderer::PopClipRect();
                if (hasSnap[k]) Renderer::SetPixelSnapping(prevSnap[k]);
                if (hasTransform[k]) Renderer::PopMatrix();
            }
        }

        void PruneElementPool()
        {
            if (g_Context->BuiltThisFrame == SSparseSet_Count(&g_Context->ElementPool)) return;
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
            SChar* id = needed <= stackCap ? stackBuf : SArena_PushArrayRaw<SChar>(GetArena(), (size_t)needed);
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
            const Element* declaredIn = ctx->CurrentLogicalParent;
            const u64 seed = ctx->CurrentParent != declaredIn ? FloatingSeed(declaredIn) : declaredIn ? declaredIn->ID.Value : 0;
            const u64 combined = HashCombine(seed, textHash);
            const u64 idValue = combined ? combined : 1;
            *outIdValue = idValue;

            auto& cc = ctx->ChildCursor;
            if (cc.Depth > 0 && cc.Depth <= Internal::ChildCursorState::MAX_DEPTH)
            {
                Element*& cursor = cc.Next[cc.Depth - 1];
                if (cursor && cursor->State.LastFrameUsed == ctx->CurrentFrame) cursor = nullptr;
                if (cursor && cursor->ID.Value == idValue)
                {
                    Element* hit = cursor;
                    Element* next = NextSiblingOf(hit);
                    cursor = (next && next->State.LastFrameUsed != ctx->CurrentFrame) ? next : nullptr;
                    return hit;
                }
            }

            Element* element = SSparseSet_GetOrCreate(&ctx->ElementPool, idValue);
            S_FAIL_IF(!element, S("UI::MakeElement: the element pool has no room for another element."));
            return element;
        }

        Element& MakeElementImpl(Context* ctx, Element* element, ElementID elementId, const SChar* idText, const ElementOptionsData& options,
            const ElementType& type)
        {
            Crash::NoteElement(idText, ctx->CurrentParent ? ctx->CurrentParent->IDText : nullptr);

            const bool wasVisible = element->Internal.Visible;
            const bool wasScrollable = element->Internal.Scrollable;
            const bool wasClipping = element->Internal.ClipChildren;
            const u32 prevFrame = element->State.LastFrameUsed;
            const bool isFirstFrame = (prevFrame == 0) || (ctx->CurrentFrame - prevFrame > 1);
            if (prevFrame == ctx->CurrentFrame)
            {
                SChar message[256];
                SStr_Format(message, S("UI::MakeElement: element id '%s' was used twice in one frame (0x%llx)."),
                    idText ? idText : S("(implicit)"), (unsigned long long)elementId.Value);
                S_FAIL(message);
            }

            if (element->Type != &type || isFirstFrame)
            {
                ReleaseElementData(*element);
                element->Type = &type;
                element->Data = AllocateElementData(type);
            }
            element->ID = elementId;
            element->IDText = idText;
            ctx->BuiltThisFrame++;
            Perf::ElementBuilt(&element->State.PerfPlace, elementId.Value, idText, isFirstFrame);

            Element* oldFirst = isFirstFrame ? nullptr : FirstChildOf(element);
            if (oldFirst && oldFirst->State.LastFrameUsed == ctx->CurrentFrame) oldFirst = nullptr;

            element->Hierarchy = {};
            element->LogicalParent = nullptr;
            element->ChildLayerMask = 0;
            element->HasScrollExemptChild = 0;
            element->MayHavePointerDescendants = true;
            element->OwnsScroll = 0;
            element->ScrollEnds = 0;
            element->State.LastFrameUsed = ctx->CurrentFrame;

            const ElementLayout& lo = options.Layout;
            const FlexDirection dir = lo.Direction.Or(FlexDirection::Column);
            const bool row = dir == FlexDirection::Row;
            const f32 scale = ctx->FrameContext->Scale;
            element->Layout = {
                .Margin = ToPhysical(lo.Margin.Or(Margin{}), scale),
                .Padding = ToPhysical(lo.Padding.Or(Padding{}), scale),
                .Border = ToPhysical(lo.Border.Or(Border{}), scale),
                .Width = ToPhysical(lo.Width.Or(SizeFit()), scale),
                .Height = ToPhysical(lo.Height.Or(SizeFit()), scale),
                .MaxWidth = ToPhysical(lo.MaxWidth.Or(Size{}), scale),
                .MaxHeight = ToPhysical(lo.MaxHeight.Or(Size{}), scale),
                .MinWidth = ToPhysical(lo.MinWidth.Or(SizeFit()), scale),
                .MinHeight = ToPhysical(lo.MinHeight.Or(SizeFit()), scale),
                .Gap = ToPhysical((row ? lo.ColumnGap : lo.RowGap).Or((u16)0), scale),
                .CrossGap = ToPhysical((row ? lo.RowGap : lo.ColumnGap).Or((u16)0), scale),
                .Inset = ToPhysical(lo.Inset.Or(Inset{}), scale),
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
                .ClipChildren = lo.ClipChildren.Or(false),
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
            style.BorderRadius = ToPhysical(so.BorderRadius.Or(BorderRadius{}), scale);
            style.Backdrop = 0;
            if (so.Backdrop)
            {
                auto& backdrops = ctx->FrameContext->Backdrops;
                if (!backdrops.Arena) backdrops = SArray_Make<Renderer::Shader>(GetArena(), 4);
                SArray_Push(&backdrops, so.Backdrop);
                style.Backdrop = backdrops.Count;
            }
            style.PixelSnapping = so.PixelSnapping.Set ? (so.PixelSnapping.Value ? 2u : 1u) : 0u;
            Internal::ResolveShadow(style, so);

            const ElementBehaviorOptions& bo = options.Behavior;
            const u32 dropKinds = bo.DropKinds.Or(0u) & ::Input::DropKind::All;
            const bool disabled = bo.Disabled.Or(false) || (ctx->CurrentParent && ctx->CurrentParent->Behavior.Disabled);
            const bool activatable = !disabled && bo.KeyboardActivatable.Or(false);
            const bool focusable = !disabled && (activatable || bo.KeyboardFocusable.Or(bo.CaptureTab.Or(false)));
            ElementBehavior& flags = element->Behavior;
            flags = {
                .Hoverable = bo.Hoverable.Or(false),
                .Draggable = bo.Draggable.Or(false),
                .DragThreshold = bo.DragThreshold,
                .HideScrollbar = bo.HideScrollbar.Or(false),
                .ScrollChaining = bo.ScrollChaining.Or(true),
                .MouseClickable = bo.MouseClickable.Or(false),
                .Droppable = dropKinds != 0,
                .DropKinds = dropKinds,
                .KeyboardFocusable = focusable,
                .KeyboardActivatable = activatable,
                .ArrowNav = (u32)bo.ArrowNav.Or(ArrowNav::None),
                .FocusScope = bo.FocusScope.Or(false),
                .Disabled = disabled,
                .Selected = bo.Selected.Or(false),
                .SuppressHoverOverlay = bo.SuppressHoverOverlay.Or(false),
                .SuppressPressedOverlay = bo.SuppressPressedOverlay.Or(false),
                .SuppressKeyboardFocusRing = bo.SuppressKeyboardFocusRing.Or(false),
                .SkipTabOrder = bo.SkipTabOrder.Or(false),
                .CaptureTab = focusable && bo.CaptureTab.Or(false),
                .AcceptsText = activatable && bo.AcceptsText.Or(false),
                .TouchActionNone = bo.TouchAction.Or(TouchAction::Auto) == TouchAction::None,
            };

            style.Cursor = flags.Disabled ? Cursor::Arrow : so.Cursor.Or(Cursor::Arrow);
            style.Layer = so.Layer.Or((ctx->Floating.Depth > 0 && ctx->CurrentParent == ctx->RootElement) ? ctx->Floating.CurrentLayer : Layer::Normal);
            S_FAIL_IF((u8)style.Layer >= (u8)Layer::Count, S("Invalid element layer"));
            style.Opacity = so.Opacity.Or(bo.Disabled.Or(false) ? Theme::DisabledOpacity : 1.0f);

            element->Internal = {};
            element->Internal.Visible = isFirstFrame ? false : wasVisible;
            element->Internal.Scrollable = isFirstFrame ? false : wasScrollable;
            element->Internal.ClipChildren = !isFirstFrame && wasClipping;
            element->VisualTransform = {};

            if (ctx->Floating.AwaitingRootClaim)
            {
                ctx->Floating.RootClaimID = elementId;
                ctx->Floating.AwaitingRootClaim = false;
            }
            element->State.FloatingRootID = ctx->Floating.RootClaimID;

            element->Hierarchy.Parent = ctx->CurrentParent;
            element->LogicalParent = ctx->CurrentLogicalParent;
            if (!ctx->CurrentParent)
            {
                ctx->RootElement = ctx->CurrentParent = ctx->CurrentLogicalParent = element;
                ctx->ChildCursor.Next[0] = oldFirst;
                ctx->ChildCursor.Depth = 1;
                Perf::SetScope(element->State.PerfPlace);
            }
            else
            {
                ctx->ChildCursor.PendingParent = element;
                ctx->ChildCursor.PendingFirst = oldFirst;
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
                ctx->CurrentParent->ChildLayerMask |= (u8)(1u << (u8)style.Layer);
            }

            if (ctx->Drop.Active || ctx->Input.Drag.SourceID == element->ID)
                Internal::SyncElementInput(element);
            else
                element->State.IsDropTarget = false;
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
                SStr_Append(message, open[i - 1]->IDText ? open[i - 1]->IDText : S("?"));
                SStr_Append(message, i > 1 ? S("' > ") : S("'"));
            }
            SStr_Append(message, S(". A Begin is missing its End: the innermost may be the one, or may have been closed by an End meant for another."));
            S_FAIL(message);
        }
    }

    namespace AppBar
    {
        void AddControlArea(Physical::Rect area)
        {
            auto& bar = g_Context->AppBar;
            if (bar.ControlCount < Windowing::AppBarLayout::MaxAreas) bar.ControlAreas[bar.ControlCount++] = area;
        }

        void AddDragArea(Physical::Rect area)
        {
            auto& bar = g_Context->AppBar;
            if (bar.DragCount < Windowing::AppBarLayout::MaxAreas) bar.DragAreas[bar.DragCount++] = area;
        }
    }

    Internal::Context* Internal::Create(SArena* permanentArena, SArena* frameArena,
        const Environment& initialEnv, const HostCallbacks& host)
    {
        Context* ctx = SArena_Push<Context>(permanentArena);
        ctx->Frame = CreateFrameState(permanentArena, initialEnv, host);
        BindFrameState(ctx->Frame);
        g_Context = ctx;
        ctx->Settings = SArena_Push<Settings::Internal::State>(permanentArena);
        ctx->Theme = Theme::Internal::Create(permanentArena, &ctx->Settings->Appearance);
        Settings::Internal::Bind(ctx->Settings);
        ctx->Actions = Input::Internal::Create(permanentArena, { SaveSettings, RequestSaveSettings, ConsumeActionEvent });
        Input::Internal::Bind(ctx->Actions);
        Input::Internal::RegisterBuiltins();
        InitInput(permanentArena);

        ctx->Arena = permanentArena;
        ctx->OwnerThread = SCurrentThreadId();
        ctx->FrameContext = SArena_Push<FrameContext>(permanentArena);
        ctx->FrameContext->Arena = frameArena;
        ctx->ElementPool = SSparseSet_Make<Element>(512, "element pool", 16ULL << 30);
        ctx->Strings.Arenas[0] = SArena_Create({ .Name = "element ids", .Reserve = 64ull << 20, .Trim = SArenaTrim::Decommit });
        ctx->Strings.Arenas[1] = SArena_Create({ .Name = "element ids", .Reserve = 64ull << 20, .Trim = SArenaTrim::Decommit });
        ResizeStringBuckets(ctx, c_initialStringBuckets);
        Bind(ctx);
        return ctx;
    }

    void Internal::Destroy(Context* ctx)
    {
        S_FAIL_IF(SCurrentThreadId() != ctx->OwnerThread, S("UI shutdown belongs to the UI thread"));
        Context* previous = g_Context;
        g_Context = ctx;
        ctx->FrameDataActive = ctx->FrameComplete = false;
        Renderer::Internal::TrimBackdropHistory(ctx->FrameContext->BackdropFrame, true);
        DrainDeferredCleanups(ctx);
        CheckStatePoolLeaks(ctx->StatePools);
        SSparseSet_ForEach(&ctx->ElementPool, [](u64, Element& element) { ReleaseElementData(element); });
        DestroyInput(ctx);
        if (previous == ctx) Bind(nullptr);
        else g_Context = previous;
        for (ElementDataPool* pool = ctx->DataPools; pool; pool = pool->Next) SPool_Release(pool->Slots);
        ctx->DataPools = nullptr;
        for (StatePoolNode* pool = ctx->StatePools; pool; pool = pool->Next) SPool_Release(pool->Slots);
        ctx->StatePools = nullptr;
        SArena_Release(ctx->Strings.Arenas[0]);
        SArena_Release(ctx->Strings.Arenas[1]);
        ctx->Strings.Arenas[0] = nullptr;
        ctx->Strings.Arenas[1] = nullptr;
        SArray_ReleaseOwned(&ctx->ScrollHandlers);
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

    void Internal::CompleteInitialization()
    {
        Settings::Internal::CompleteInitialization();
        Input::Internal::CompleteRegistration();
    }

    void Internal::RegisterTextCleanup(void (*onFrameEnd)(), void (*onShutdown)())
    {
        g_onTextFrameEnd = onFrameEnd;
        g_onTextShutdown = onShutdown;
    }

    void* Internal::AllocState(const StatePoolDesc& desc)
    {
        Perf::Count(Perf::Counter::StatesCreated);
        return SPool_Alloc(FindOrCreateStatePool(g_Context, desc)->Slots);
    }

    void Internal::FreeState(const StatePoolDesc& desc, void* ptr)
    {
        if (!ptr) return;
        StatePoolNode* pool = g_Context ? FindStatePool(g_Context->StatePools, desc) : nullptr;
        if (!pool) pool = FindStatePool(g_orphanStatePools, desc);
        S_FAIL_IF(!pool, S("State pool is missing"));
        Perf::Count(Perf::Counter::StatesReleased);
        if (IsFrameDataActive())
        {
            pool->PendingFrees++;
            DeferredStateFree* node = SArena_Push<DeferredStateFree>(GetArena(), pool, desc.Destroy, ptr);
            DeferFrameCleanup(FinishDeferredStateFree, node);
            return;
        }
        if (desc.Destroy) desc.Destroy(ptr);
        SPool_Free(pool->Slots, ptr);
    }

    Internal::MemorySnapshot Internal::SnapshotMemory(SArena* arena)
    {
        MemorySnapshot snapshot = {};
        Context* ctx = g_Context;
        if (!ctx || !arena) return snapshot;

        u32 totalPools = 0;
        for (const StatePoolNode* node = ctx->StatePools; node; node = node->Next) totalPools++;
        for (const ElementDataPool* node = ctx->DataPools; node; node = node->Next) totalPools++;
        if (!totalPools) return snapshot;

        PoolStats* pools = SArena_PushArray<PoolStats>(arena, totalPools);
        u32 count = 0;

        for (const StatePoolNode* node = ctx->StatePools; node; node = node->Next)
        {
            const u32 rawLive = SPool_Live(node->Slots);
            const u32 live = rawLive > node->PendingFrees ? rawLive - node->PendingFrees : 0;
            const u64 committed = (u64)SPool_Committed(node->Slots);
            snapshot.StateLive += live;
            if (!live && !committed) continue;

            const char* ascii = node->Desc && node->Desc->Name ? node->Desc->Name : "state";
            const u32 len = (u32)strlen(ascii);
            SChar* name = SArena_PushArray<SChar>(arena, len + 1);
            SStr_FromUtf8(ascii, len, name, len + 1);
            pools[count++] = { name, S("state"), live, committed };
        }

        for (const ElementDataPool* node = ctx->DataPools; node; node = node->Next)
        {
            const u32 live = SPool_Live(node->Slots);
            const u64 committed = (u64)SPool_Committed(node->Slots);
            if (!live && !committed) continue;

            const SChar* name = node->Type && node->Type->Name ? node->Type->Name : S("element");
            pools[count++] = { name, S("element"), live, committed };
        }

        snapshot.Pools = pools;
        snapshot.PoolCount = count;
        return snapshot;
    }

    void Internal::CheckOrphanStatePoolLeaks() { CheckStatePoolLeaks(g_orphanStatePools); }

    void Internal::ShutdownProcess()
    {
        CheckStatePoolLeaks(g_orphanStatePools);
        for (StatePoolNode* pool = g_orphanStatePools; pool; pool = pool->Next) SPool_Release(pool->Slots);
        g_orphanStatePools = nullptr;
        g_orphanPoolCount = 0;
        if (g_onTextShutdown) g_onTextShutdown();
    }

    void Internal::PrepareFrame(bool systemAppearanceChanged)
    {
        Settings::Internal::SyncMotion();
        if (systemAppearanceChanged && Settings::IsFollowingSystemTheme()) Theme::Internal::Apply();
        Theme::Internal::BeginFrame();
        Renderer::SetDefaultFont(Theme::FontFamily(), (u16)Theme::FontSize());
    }

    Windowing::AppBarLayout Internal::GetAppBarLayout()
    {
        const auto& bar = g_Context->AppBar;
        Windowing::AppBarLayout layout = { bar.DragAreas, bar.DragCount };
        if (bar.PlatformControlsBar)
        {
            const Physical::Rect bounds = bar.PlatformControlsBar->Geometry.BorderRect;
            if (bounds.Top == 0 && bounds.Left == 0 && bounds.Right > 0 && bounds.Bottom > 0)
            {
                layout.PlatformControlsHeight = (u32)bounds.Bottom;
                layout.PlatformControlsInset = bar.PlatformControlsInset;
            }
        }
        return layout;
    }

    Internal::DropAnswer Internal::GetDropAnswer()
    {
        const auto& drop = g_Context->Drop;
        return { drop.Active && drop.TargetID.IsValid() ? drop.TargetKinds : 0u, drop.EventsRead };
    }

    static void RescaleElements(Context* ctx, f32 ratio)
    {
        const auto length = [ratio](auto value) { return (decltype(value))floor((f64)value * ratio + 0.5); };
        const auto size = [&](Physical::Size value) { return Physical::Size{ length(value.Width), length(value.Height) }; };
        const auto rect = [&](Physical::Rect value)
        {
            return Physical::Rect{ length(value.Left), length(value.Top), length(value.Right), length(value.Bottom) };
        };
        SSparseSet_ForEach(&ctx->ElementPool, [&](u64, Element& element)
        {
            LayoutGeometry& geometry = element.Geometry;
            geometry.DesiredSize = size(geometry.DesiredSize);
            geometry.ChildrenSize = size(geometry.ChildrenSize);
            geometry.OverflowSize = size(geometry.OverflowSize);
            geometry.MaxContentSize = size(geometry.MaxContentSize);
            geometry.Origin = { length(geometry.Origin.X), length(geometry.Origin.Y) };
            geometry.Baseline = length(geometry.Baseline);
            geometry.ClipRect = rect(geometry.ClipRect);
            geometry.BorderRect = rect(geometry.BorderRect);
            geometry.PaddingRect = rect(geometry.PaddingRect);
            geometry.ContentRect = rect(geometry.ContentRect);
            geometry.CumulativeScrollTransform = { length(geometry.CumulativeScrollTransform.X), length(geometry.CumulativeScrollTransform.Y) };
            geometry.CumulativeVisualTransform.TranslateX *= ratio;
            geometry.CumulativeVisualTransform.TranslateY *= ratio;

            LayoutScroll& scroll = element.Scroll;
            const f32 targetX = scroll.TargetX * ratio, targetY = scroll.TargetY * ratio;
            scroll.Jump(0, scroll.PositionX * ratio);
            scroll.Jump(1, scroll.PositionY * ratio);
            scroll.TargetX = targetX;
            scroll.TargetY = targetY;
        });
    }

    void Internal::BeginFrame(Physical::Size windowSize, f32 scale, u32 doubleClickTimeMs)
    {
        auto* ctx = g_Context;
        S_FAIL_IF(ctx->FrameDataActive, S("Previous UI frame data was not closed"));
        S_FAIL_IF(SCurrentThreadId() != ctx->OwnerThread, S("UI frames run on the thread that created the context"));
        Input::Internal::BeginFrame();
        ctx->FrameDataActive = true;
        ctx->FrameComplete = false;
        ctx->CurrentFrame++;

        const f32 dt = UI::GetFrameDeltaMs() / 1000.0f;
        const f32 rawRate = (dt > 0.0f && isfinite(dt)) ? 1.0f - powf(2.0f, -60.0f * dt) : 0.0f;
        ctx->AnimRate = Settings::IsMotionReduced() ? 1.0f : max(0.0f, min(rawRate, 1.0f));

        const f32 safeScale = (scale > 0.0f && isfinite(scale)) ? scale : 1.0f;
        if (safeScale != ctx->FrameContext->Scale && ctx->CurrentFrame > 1)
        {
            RescaleElements(ctx, safeScale / ctx->FrameContext->Scale);
            UI::RequestNextFrame(UI::FrameReason::Layout);
        }
        ctx->FrameContext->Scale = safeScale;
        ctx->FrameContext->Backdrops = {};
        ctx->FrameContext->WindowSize = windowSize;

        Internal::BeginFrameInput(doubleClickTimeMs);
        ctx->Floating.Reset();
    }

    void Internal::Build()
    {
        auto* ctx = g_Context;
        Internal::BeginBuildInput();
        ctx->AppBar.Reset();
        ctx->BuiltThisFrame = 0;
        ctx->Styles.Reset();
        ctx->ChildCursor.Reset();
        ctx->CurrentParent = ctx->CurrentLogicalParent = nullptr;

        const Physical::Size win = ctx->FrameContext->WindowSize;
        MakeElement(S("__root"), ElementOptions{}.Width(SizePhysical(win.Width)).Height(SizePhysical(win.Height)).ArrowNav(ArrowNav::Vertical));
    }

    void Internal::EndFrame()
    {
        auto* ctx = g_Context;
        Internal::CheckBalanced(S("The frame's build"));
        S_FAIL_IF(ctx->Styles.Depth != 0);

        Internal::FinishBuildInput();

        const f64 ticksToMs = 1000.0 / (f64)Time::GetHighResTickFrequency();
        const Physical::Size window = ctx->FrameContext->WindowSize;
        Constraints wc;
        wc.MinWidth = wc.MaxWidth = window.Width;
        wc.MinHeight = wc.MaxHeight = window.Height;

        Perf::SetScope(Perf::NoElement);
        u32 (*perfPlace)(LayoutNode*) = Perf::IsEnabled() ? +[](LayoutNode* n) { return AsElement(n)->State.PerfPlace; } : nullptr;
        Crash::NotePhase(Crash::Phase::Layout);
        const u64 measureStart = Time::GetHighResTicks();
        LayoutMeasure(ctx->RootElement, wc, GetArena(), perfPlace);
        const u64 arrangeStart = Time::GetHighResTicks();
        const LayoutResult layout = LayoutArrange(ctx->RootElement, GetArena(), ctx->AnimRate);
        Internal::UpdatePostLayoutDrop();

        Crash::NotePhase(Crash::Phase::Render);
        const u64 renderStart = Time::GetHighResTicks();
        auto& backdrop = ctx->FrameContext->BackdropFrame;
        backdrop = { GetFrameDeltaMs() / Motion::GlassContrast, IsFrameRequested() };
        if (ctx->RootElement)
        {
            RenderElement(ctx->RootElement, Renderer::Internal::TracksOpaqueFills());
            if (Element* focusTarget = Internal::ResolveKeyboardFocusOverlayTarget())
                RenderKeyboardFocusOverlay(focusTarget);
        }
        Renderer::Internal::TrimBackdropHistory(backdrop);
        const u64 renderEnd = Time::GetHighResTicks();
        Perf::SetScope(Perf::NoElement);
        if (layout.NeedsAnotherFrame || (backdrop.Animating && !IsFrameRequested()))
            RequestNextFrame(FrameReason::Animation);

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
        ctx->FrameComplete = true;
    }

    Renderer::ShaderContext Internal::ShaderInputs(Renderer::Shader shader, const Element* element)
    {
        const auto mouse = GetMousePosition();
        Renderer::ShaderContext ctx = { (f32)mouse.X, (f32)mouse.Y };
        ctx.CornerRadii = element->Style.BorderRadius;
        ctx.Hover = !element->Behavior.Disabled && Internal::HitTest(element, mouse) ? 1.0f : 0.0f;
        if (shader.Animated && !Settings::IsMotionReduced())
        {
            RequestNextFrame(FrameReason::Decorative);
            ctx.Time = (f32)(GetFrameTimeUs() / 1000000.0);
            ctx.Delta = GetFrameDeltaMs() * 0.001f;
        }
        return ctx;
    }

    void Internal::DrawElementShader(const Element* element, Renderer::Shader shader, Renderer::Internal::BackdropScope* backdrop)
    {
        const auto rect = backdrop ? element->Geometry.BorderRect : element->Geometry.ContentRect;
        const auto context = ShaderInputs(shader, element);
        Renderer::PushSurfaceClip(rect, context.CornerRadii, backdrop != nullptr);
        if (backdrop)
        {
            if (!IsMotionReduced()) backdrop->Frame = &g_Context->FrameContext->BackdropFrame;
            backdrop->Element = element->ID.Value;
            Renderer::Internal::DrawScopedBackdrop(shader, rect, context, element->Style.BackgroundColor.A == 255 ? nullptr : backdrop);
        }
        else Renderer::DrawShader(shader, rect, context);
        Renderer::PopClipRect();
    }

    void DefaultRenderBackground(Element* element)
    {
        const Physical::Corners cr = element->Style.BorderRadius;
        const Color bg = element->Style.BackgroundColor;

        if (element->Style.Shadow && Settings::IsShadowsEnabled())
        {
            const auto rect = element->Geometry.BorderRect;
            const auto shadow = Internal::EffectiveShadow(element->Style, rect);
            Renderer::DrawShadow(rect, shadow.Ambient, cr, bg.A == 255);
            Renderer::DrawShadow(rect, shadow.Key, cr, bg.A == 255);
        }
        if (bg.A)
            Renderer::FillRect(element->Geometry.BorderRect, bg, cr);
    }

    void DefaultRenderForeground(Element* element)
    {
        const Color bg = element->Style.BackgroundColor;
        const Color styleBorder = element->Style.BorderColor;
        if (bg.A == 0 && styleBorder.A == 0 && !element->Behavior.Hoverable) return;

        const Physical::Corners cr = element->Style.BorderRadius;
        if (bg.A != 0 || styleBorder.A != 0)
        {
            const Physical::Edges bw = element->Layout.Border;
            const bool enabled = !element->Behavior.Disabled;
            const bool kbActive = enabled && !element->Behavior.SuppressKeyboardFocusRing
                                  && element->Behavior.KeyboardActivatable && element->State.IsKeyboardActive();
            const bool mayHover = enabled && !kbActive && element->Behavior.Hoverable
                                  && (element->State.HotT > 0.0f || element->State.HotSettling);
            const Theme::Internal::ForegroundEdge edge =
                Theme::Internal::ResolveForegroundEdge(bg, styleBorder, mayHover);

            Color borderColor = edge.Border;
            if (edge.InteractiveEdge && borderColor.A > 0 && enabled)
            {
                if (kbActive)
                {
                    borderColor = FocusedBorderColor();
                }
                else if (mayHover)
                {
                    const f32 hotT = element->State.SampleHotT();
                    if (hotT > 0.0f) borderColor = Color::Lerp(borderColor, edge.HoverBorder, hotT);
                }
            }

            if (edge.TopHighlight.A > 0)
            {
                const Physical::Rect r = element->Geometry.BorderRect;
                const i32 inset = borderColor.A > 0 ? bw.Top : 0;
                const Physical::Rect inner = { r.Left + inset, r.Top + inset, r.Right - inset, r.Bottom - inset };
                const i32 minSide = ToPhysical(6);
                if (inner.Right - inner.Left >= minSide && inner.Bottom - inner.Top >= minSide)
                {
                    Renderer::DrawBorder(inner, Color{}, edge.TopHighlight, Physical::Edges(ToPhysical((u16)1), 0, 0, 0),
                        Internal::InsetCorners(cr, Physical::Edges((u16)inset)));
                }
            }

            if (borderColor.A > 0 && bw.Any())
                Renderer::DrawBorder(element->Geometry.BorderRect, Color{}, borderColor, bw, cr);
        }

        if (!element->Behavior.Hoverable) return;
        const f32 hotT = !element->Behavior.SuppressHoverOverlay ? element->State.SampleHotT() : 0.0f;
        const f32 activeT = !element->Behavior.SuppressPressedOverlay ? element->State.SampleActiveT() : 0.0f;
        if (hotT <= 0.0f && activeT <= 0.0f) return;

        const Theme::Internal::StateOverlays overlays = Theme::Internal::ResolveStateOverlays(bg);
        if (hotT > 0.0f)
        {
            const f32 hover = hotT * (element->Behavior.Selected ? 0.5f : 1.0f);
            Renderer::FillRect(element->Geometry.BorderRect, overlays.Hover.ScaleAlpha(hover), cr);
        }
        if (activeT > 0.0f)
        {
            Renderer::FillRect(element->Geometry.BorderRect, overlays.Pressed.ScaleAlpha(activeT), cr);
        }
    }

    Element& MakeElement(const SChar* id, const ElementOptionsData& options, const ElementType& type)
    {
        S_FAIL_IF(!id || !id[0], S("An element ID is required"));
        Context* ctx = g_Context;
        const u64 textHash = HashString(id);
        u64 idValue = 0;
        Element* element = AcquireElement(ctx, textHash, &idValue);
        const SChar* internedText = element->IDText;
        if (!internedText) internedText = InternString(id, textHash);
#if defined(_DEBUG)
        else S_FAIL_IF(SStr_Compare(internedText, id) != 0, S("Element ID hash collision"));
#endif
        return MakeElementImpl(ctx, element, ElementID(idValue), internedText, options, type);
    }

    Element& MakeElement(const SChar* prefix, u64 key, const ElementOptionsData& options, const ElementType& type)
    {
        S_FAIL_IF(!prefix || !prefix[0], S("A keyed element ID requires a prefix"));
        Context* ctx = g_Context;
        const u64 textHash = HashKeyed(prefix, key);
        u64 idValue = 0;
        Element* element = AcquireElement(ctx, textHash, &idValue);
        const SChar* internedText = element->IDText;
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
        return MakeElementImpl(ctx, element, ElementID(idValue), internedText, options, type);
    }

    Element* GetElement(ElementID ID) { return g_Context && ID.IsValid() ? SSparseSet_Find(&g_Context->ElementPool, ID.Value) : nullptr; }

    const SChar* GetElementIDText(ElementID ID)
    {
        const Element* el = GetElement(ID);
        return el ? el->IDText : nullptr;
    }

    ElementID Internal::CurrentFrameElementID()
    {
        const Context* ctx = g_Context;
        if (!ctx) return {};
        if (ctx->RenderingElement) return ctx->RenderingElement->ID;
        if (ctx->CurrentParent && ctx->CurrentParent != ctx->RootElement) return ctx->CurrentParent->ID;
        return {};
    }

    const Element* GetRootElement()
    {
        const Element* root = g_Context ? g_Context->RootElement : nullptr;
        return root && root->State.LastFrameUsed == g_Context->CurrentFrame ? root : nullptr;
    }

    const Element* FindChild(const Element* parent, const SChar* id)
    {
        if (!g_Context || !parent || parent->State.LastFrameUsed != g_Context->CurrentFrame || !id) return nullptr;
        const u64 textHash = HashString(id);
        const u64 seeds[] = { parent->ID.Value, FloatingSeed(parent) };
        for (const u64 seed : seeds)
        {
            const u64 childID = HashCombine(seed, textHash);
            const Element* child = GetElement(ElementID(childID ? childID : 1));
            if (child && child->State.LastFrameUsed == g_Context->CurrentFrame && LogicalParentOf(child) == parent) return child;
        }
        return nullptr;
    }

    void Internal::CheckBalanced(const SChar* builder)
    {
        auto* ctx = g_Context;
        if (ctx->Floating.Depth != 0)
        {
            SChar message[160];
            SStr_Format(message, S("%s ended with a floating layer still open: BeginFloatingLayer is missing its EndFloatingLayer."), builder);
            S_FAIL(message);
        }
        if (ctx->CurrentParent != ctx->RootElement) FailUnbalanced(builder);
        S_FAIL_IF(ctx->OverlayScope, S("An overlay is still open: every Begin needs an End, even when closed"));
    }

    static void SyncParentPerfScope(const Context* ctx)
    {
        Perf::SetScope(ctx->CurrentParent ? ctx->CurrentParent->State.PerfPlace : Perf::NoElement);
    }

    void BeginParent(Element* element)
    {
        auto* ctx = g_Context;
        ctx->CurrentParent = ctx->CurrentLogicalParent = element;
        SyncParentPerfScope(ctx);
        auto& cc = ctx->ChildCursor;
        if (cc.Depth < Internal::ChildCursorState::MAX_DEPTH)
        {
            cc.Next[cc.Depth] = (element == cc.PendingParent) ? cc.PendingFirst : nullptr;
        }
        cc.Depth++;
        cc.PendingParent = cc.PendingFirst = nullptr;
    }

    void EndParent()
    {
        auto* ctx = g_Context;
        S_FAIL_IF(!ctx->CurrentParent || ctx->CurrentParent == ctx->RootElement,
            S("An End call has no matching Begin: no element is open. Look for an End called twice, or a Begin that was skipped."));
        ctx->CurrentParent = VisualParentOf(ctx->CurrentParent);
        if (ctx->CurrentLogicalParent) ctx->CurrentLogicalParent = LogicalParentOf(ctx->CurrentLogicalParent);
        SyncParentPerfScope(ctx);
        if (ctx->ChildCursor.Depth > 1) ctx->ChildCursor.Depth--;
    }

    Element* GetCurrentParent() { return g_Context->CurrentParent; }

    void BeginFloatingLayer(Layer layer)
    {
        auto* ctx = g_Context;
        auto& f = ctx->Floating;
        S_FAIL_IF(f.Depth >= Internal::FloatingState::MAX_DEPTH);
        auto& cc = ctx->ChildCursor;
        f.Stack[f.Depth++] = { ctx->CurrentParent, ctx->CurrentLogicalParent, f.RootClaimID, f.CurrentLayer, cc.Depth, f.AwaitingRootClaim };
        ctx->CurrentParent = ctx->RootElement;
        SyncParentPerfScope(ctx);
        f.CurrentLayer = layer;
        f.RootClaimID = {};
        f.AwaitingRootClaim = true;
        if (cc.Depth < Internal::ChildCursorState::MAX_DEPTH) cc.Next[cc.Depth] = nullptr;
        cc.Depth++;
        cc.PendingParent = cc.PendingFirst = nullptr;
    }

    void EndFloatingLayer()
    {
        auto* ctx = g_Context;
        auto& f = ctx->Floating;
        S_FAIL_IF(f.Depth == 0, S("EndFloatingLayer has no matching BeginFloatingLayer"));
        if (ctx->CurrentParent != ctx->RootElement) FailUnbalanced(S("A floating layer"));
        const auto& saved = f.Stack[--f.Depth];
        f.RootClaimID = saved.FloatingRootID;
        f.AwaitingRootClaim = saved.AwaitingRootClaim;
        f.CurrentLayer = saved.FloatingLayer;
        ctx->CurrentParent = saved.Parent;
        ctx->CurrentLogicalParent = saved.LogicalParent;
        SyncParentPerfScope(ctx);
        ctx->ChildCursor.Depth = saved.CursorDepth;
    }

    void PushInheritedStyle(const InheritedStyle& style)
    {
        auto& s = g_Context->Styles;
        S_FAIL_IF(s.Depth >= Internal::StyleState::MAX_DEPTH);
        s.Stack[s.Depth++] = s.Current;
        InheritedStyle& cur = s.Current;
        cur.Size = style.Size.Or(cur.Size);
        if (style.Text.HasInherited(true))
        {
            cur.Text = cur.HasText ? style.Text.WithDefaults(cur.Text) : style.Text;
            cur.HasText = true;
        }
    }

    void PopInheritedStyle()
    {
        auto& s = g_Context->Styles;
        S_FAIL_IF(s.Depth == 0);
        s.Current = s.Stack[--s.Depth];
    }

    const InheritedStyle& GetInheritedStyle() { return g_Context->Styles.Current; }

    Materials::Internal::Presets& Materials::Internal::CurrentPresets()
    {
        S_FAIL_IF(!g_Context, S("Material presets require a UI context"));
        return g_Context->Presets;
    }

    void ElementOptionsData::ApplyMaterial(MaterialVariant variant)
    {
        ApplyMaterial(Settings::GetSurfaceMaterial(), variant);
    }

    void ElementOptionsData::ApplyMaterial(SurfaceMaterial material, MaterialVariant variant)
    {
        const auto* presets = Materials::Internal::FindSurfacePresets(variant);
        if (!presets) return;
        if (material == SurfaceMaterial::Frost) return ApplyMaterial(presets->Frost);
        if (material == SurfaceMaterial::Glass) return ApplyMaterial(presets->Glass);
        if (material != SurfaceMaterial::Solid)
        {
            Log::Error(S("Invalid surface material"));
            return;
        }

        Style.BackgroundColor = Theme::GetColor(Theme::ColorToken::SurfaceRaised);
        Style.Backdrop = {};
        Style.GlassSurface = {};
    }

    void ElementOptionsData::ApplyMaterial(const FrostStyle& frost)
    {
        Style.BackgroundColor = Color{};
        Style.Backdrop = Materials::Frost(frost);
        Style.GlassSurface = {};
    }

    void ElementOptionsData::ApplyMaterial(const GlassStyle& glass)
    {
        Style.BackgroundColor = Color{};
        Style.Backdrop = Materials::Glass(glass);
        Style.GlassSurface = {};
        if (Style.Backdrop && glass.TintOpacity < 1) Style.GlassSurface = glass.Optics;
    }

    ElementOptions ElementOptionsData::WithDefaults(const ElementOptionsData& defaults) const
    {
        ElementOptions result = {};
        result._Size = _Size.Or(defaults._Size);
        result.Text = Text.WithDefaults(defaults.Text);

        result.Layout.Margin = Layout.Margin.Or(defaults.Layout.Margin);
        result.Layout.Padding = Layout.Padding.Or(defaults.Layout.Padding);
        result.Layout.Border = Layout.Border.Or(defaults.Layout.Border);
        result.Layout.Width = Layout.Width.Or(defaults.Layout.Width);
        result.Layout.Height = Layout.Height.Or(defaults.Layout.Height);
        result.Layout.MaxWidth = Layout.MaxWidth.Or(defaults.Layout.MaxWidth);
        result.Layout.MaxHeight = Layout.MaxHeight.Or(defaults.Layout.MaxHeight);
        result.Layout.MinWidth = Layout.MinWidth.Or(defaults.Layout.MinWidth);
        result.Layout.MinHeight = Layout.MinHeight.Or(defaults.Layout.MinHeight);
        result.Layout.RowGap = Layout.RowGap.Or(defaults.Layout.RowGap);
        result.Layout.ColumnGap = Layout.ColumnGap.Or(defaults.Layout.ColumnGap);
        result.Layout.Inset = Layout.Inset.Or(defaults.Layout.Inset);
        result.Layout.FlexGrow = Layout.FlexGrow.Or(defaults.Layout.FlexGrow);
        result.Layout.FlexShrink = Layout.FlexShrink.Or(defaults.Layout.FlexShrink);
        result.Layout.Direction = Layout.Direction.Or(defaults.Layout.Direction);
        result.Layout.JustifyContent = Layout.JustifyContent.Or(defaults.Layout.JustifyContent);
        result.Layout.AlignItems = Layout.AlignItems.Or(defaults.Layout.AlignItems);
        result.Layout.AlignSelf = Layout.AlignSelf.Or(defaults.Layout.AlignSelf);
        result.Layout.AlignContent = Layout.AlignContent.Or(defaults.Layout.AlignContent);
        result.Layout.Overflow = Layout.Overflow.Or(defaults.Layout.Overflow);
        result.Layout.ClipChildren = Layout.ClipChildren.Or(defaults.Layout.ClipChildren);
        result.Layout.Position = Layout.Position.Or(defaults.Layout.Position);
        result.Layout.Wrap = Layout.Wrap.Or(defaults.Layout.Wrap);
        result.Layout.Reverse = Layout.Reverse.Or(defaults.Layout.Reverse);

        result.Style.RenderBackground = Style.RenderBackground ? Style.RenderBackground : defaults.Style.RenderBackground;
        result.Style.RenderForeground = Style.RenderForeground ? Style.RenderForeground : defaults.Style.RenderForeground;
        result.Style.Cursor = Style.Cursor.Or(defaults.Style.Cursor);
        result.Style.Layer = Style.Layer.Or(defaults.Style.Layer);
        result.Style.MeasureContent = Style.MeasureContent ? Style.MeasureContent : defaults.Style.MeasureContent;
        result.Style.BorderColor = Style.BorderColor.Or(defaults.Style.BorderColor);
        result.Style.BorderRadius = Style.BorderRadius.Or(defaults.Style.BorderRadius);
        result.Style.Opacity = Style.Opacity.Or(defaults.Style.Opacity);
        result.Style.PixelSnapping = Style.PixelSnapping.Or(defaults.Style.PixelSnapping);
        const auto& background = (Style.BackgroundColor || Style.Backdrop) ? Style : defaults.Style;
        result.Style.BackgroundColor = background.BackgroundColor;
        result.Style.Backdrop = background.Backdrop;
        result.Style.GlassSurface = background.GlassSurface;
        const bool castsShadow = background.Backdrop || background.BackgroundColor.Or(Color{}).A == 255;
        result.Style.Shadow = castsShadow ? Style.Shadow.Or(defaults.Style.Shadow) : Style.Shadow;

        result.Behavior.Hoverable = Behavior.Hoverable.Or(defaults.Behavior.Hoverable);
        result.Behavior.Draggable = Behavior.Draggable.Or(defaults.Behavior.Draggable);
        result.Behavior.DragThreshold = Behavior.Draggable ? Behavior.DragThreshold : defaults.Behavior.DragThreshold;
        result.Behavior.HideScrollbar = Behavior.HideScrollbar.Or(defaults.Behavior.HideScrollbar);
        result.Behavior.ScrollChaining = Behavior.ScrollChaining.Or(defaults.Behavior.ScrollChaining);
        result.Behavior.MouseClickable = Behavior.MouseClickable.Or(defaults.Behavior.MouseClickable);
        result.Behavior.DropKinds = Behavior.DropKinds.Or(defaults.Behavior.DropKinds);
        result.Behavior.KeyboardFocusable = Behavior.KeyboardFocusable.Or(defaults.Behavior.KeyboardFocusable);
        result.Behavior.KeyboardActivatable = Behavior.KeyboardActivatable.Or(
            Behavior.KeyboardFocusable.Or(true) ? defaults.Behavior.KeyboardActivatable : Opt<bool>(false));
        result.Behavior.AcceptsText = Behavior.AcceptsText.Or(defaults.Behavior.AcceptsText);
        result.Behavior.ArrowNav = Behavior.ArrowNav.Or(defaults.Behavior.ArrowNav);
        result.Behavior.FocusScope = Behavior.FocusScope.Or(defaults.Behavior.FocusScope);
        result.Behavior.Disabled = Behavior.Disabled.Or(defaults.Behavior.Disabled);
        result.Behavior.Selected = Behavior.Selected.Or(defaults.Behavior.Selected);
        result.Behavior.SuppressHoverOverlay = Behavior.SuppressHoverOverlay.Or(defaults.Behavior.SuppressHoverOverlay);
        result.Behavior.SuppressPressedOverlay = Behavior.SuppressPressedOverlay.Or(defaults.Behavior.SuppressPressedOverlay);
        result.Behavior.SuppressKeyboardFocusRing = Behavior.SuppressKeyboardFocusRing.Or(defaults.Behavior.SuppressKeyboardFocusRing);
        result.Behavior.SkipTabOrder = Behavior.SkipTabOrder.Or(defaults.Behavior.SkipTabOrder);
        result.Behavior.CaptureTab = Behavior.CaptureTab.Or(defaults.Behavior.CaptureTab);
        result.Behavior.TouchAction = Behavior.TouchAction.Or(defaults.Behavior.TouchAction);

        return result;
    }

    void ScrollTo(ElementID scrollableID, Physical::Offset target)
    {
        Element* el = GetElement(scrollableID);
        if (!el) return;
        el->Scroll.TargetX = (f32)max(0, min(target.X, (i32)el->Geometry.OverflowSize.Width));
        el->Scroll.TargetY = (f32)max(0, min(target.Y, (i32)el->Geometry.OverflowSize.Height));
    }

    void Internal::RegisterScrollRectHandler(ElementID id, ScrollRectFn fn, void* context)
    {
        if (!g_Context || !id.IsValid() || !fn) return;
        for (u32 i = 0; i < g_Context->ScrollHandlers.Count; ++i)
        {
            if (g_Context->ScrollHandlers.Data[i].ID == id)
            {
                g_Context->ScrollHandlers.Data[i] = { id, fn, context };
                return;
            }
        }
        if (!g_Context->ScrollHandlers.Data) g_Context->ScrollHandlers = SArray_MakeOwned<ScrollRectHandler>(4);
        SArray_Push(&g_Context->ScrollHandlers, ScrollRectHandler{ id, fn, context });
    }

    void Internal::UnregisterScrollRectHandler(ElementID id)
    {
        if (!g_Context || !id.IsValid()) return;
        for (u32 i = 0; i < g_Context->ScrollHandlers.Count; ++i)
        {
            if (g_Context->ScrollHandlers.Data[i].ID != id) continue;
            g_Context->ScrollHandlers.Data[i] = g_Context->ScrollHandlers.Data[g_Context->ScrollHandlers.Count - 1];
            --g_Context->ScrollHandlers.Count;
            return;
        }
    }

    bool Internal::ScrollRectIntoView(ElementID id, Physical::Rect rect, ScrollAlignment alignment, ElementID outermost)
    {
        Element* el = GetElement(id);
        if (!el) return false;
        const auto findHandler = [](ElementID scrollerID) -> const ScrollRectHandler*
        {
            for (u32 i = 0; i < g_Context->ScrollHandlers.Count; ++i)
                if (g_Context->ScrollHandlers.Data[i].ID == scrollerID) return &g_Context->ScrollHandlers.Data[i];
            return nullptr;
        };
        for (Element* scroller = VisualParentOf(el); scroller; scroller = VisualParentOf(scroller))
        {
            if (scroller->Internal.Scrollable)
            {
                const Physical::Rect view = scroller->Geometry.ContentRect;
                const i32 viewSize[2] = { view.Right - view.Left, view.Bottom - view.Top };
                if (viewSize[0] <= 0 || viewSize[1] <= 0) return false;

                i32 scrolled[2] = { scroller->Scroll.Transform.X, scroller->Scroll.Transform.Y };
                const Physical::Rect local = { rect.Left - view.Left, rect.Top - view.Top, rect.Right - view.Left, rect.Bottom - view.Top };
                if (scroller->OwnsScroll)
                {
                    scrolled[0] = (i32)RevealScrollOffset(scroller->Scroll.TargetX, (f32)local.Left, (f32)local.Right,
                        (f32)viewSize[0], ScrollAlignment::Nearest);
                    scrolled[1] = (i32)RevealScrollOffset(scroller->Scroll.TargetY, (f32)local.Top, (f32)local.Bottom,
                        (f32)viewSize[1], alignment);
                    ScrollTo(scroller->ID, { scrolled[0], scrolled[1] });
                    scrolled[0] = (i32)scroller->Scroll.TargetX;
                    scrolled[1] = (i32)scroller->Scroll.TargetY;
                    if (scroller->Geometry.OverflowSize.Height > 0) alignment = ScrollAlignment::Nearest;
                }
                else if (const ScrollRectHandler* handler = findHandler(scroller->ID))
                {
                    Physical::Point target = { scrolled[0], scrolled[1] };
                    if (handler->Fn(handler->Context, local, alignment, &target)) alignment = ScrollAlignment::Nearest;
                    scrolled[0] = target.X;
                    scrolled[1] = target.Y;
                }
                rect = { rect.Left - scrolled[0], rect.Top - scrolled[1], rect.Right - scrolled[0], rect.Bottom - scrolled[1] };
                const Physical::Rect p = scroller->Geometry.PaddingRect;
                rect = { clamp(rect.Left, p.Left, p.Right), clamp(rect.Top, p.Top, p.Bottom),
                    clamp(rect.Right, p.Left, p.Right), clamp(rect.Bottom, p.Top, p.Bottom) };
            }
            if (scroller->ID == outermost) break;
        }
        return true;
    }

    bool ScrollIntoView(ElementID id, ElementID outermost)
    {
        Element* el = GetElement(id);
        if (!el) return false;
        return Internal::ScrollRectIntoView(id, el->Geometry.BorderRect, ScrollAlignment::Nearest, outermost);
    }

    SArena* GetArena() { return g_Context->FrameContext->Arena; }
    SArena* GetPermanentArena() { return g_Context->Arena; }
    Physical::Size GetWindowPixels() { return g_Context->FrameContext->WindowSize; }
    Logical::Size GetWindowSize()
    {
        const Physical::Size window = GetWindowPixels();
        const f32 scale = GetScale();
        return { (u32)(window.Width / scale), (u32)(window.Height / scale) };
    }
    f32 GetScale() { return g_Context ? g_Context->FrameContext->Scale : 1.0f; }

    u32 LineHeight::Resolve(const Renderer::FontSpec& font) const
    {
        if (!IsSet()) return Renderer::MeasureInlineLineHeight(font);
        const f32 fontSize = font.Size > 0 ? font.Size : Theme::FontSize();
        const f32 height = Encoded > 0.0f ? ToPhysical(Encoded) : -Encoded * ToPhysical(fontSize);
        return (u32)max(1.0f, ceilf(height));
    }
    Layer GetCurrentFloatingLayer() { return g_Context->Floating.CurrentLayer; }
    Cursor Internal::GetFrameCursor() { return g_Context->FrameCursor; }
    void Internal::SetElementCursor(Element& element, Cursor cursor)
    {
        element.Style.Cursor = cursor;
        if (g_Context && g_Context->Input.HotID == element.ID) g_Context->FrameCursor = cursor;
    }
    u32 GetCurrentFrame() { return g_Context->CurrentFrame; }
    bool Internal::IsFrameRendering() { return g_Context && g_Context->FrameDataActive && !g_Context->FrameComplete; }
    bool Internal::IsFrameDataActive() { return g_Context && g_Context->FrameDataActive; }

    void Internal::DeferFrameCleanup(void (*fn)(void*), void* ctx)
    {
        if (!fn) return;
        if (!IsFrameDataActive())
        {
            fn(ctx);
            return;
        }
        DeferredCleanup* node = SArena_Push<DeferredCleanup>(GetArena(), fn, ctx, nullptr);
        if (g_Context->DeferredCleanupsTail) g_Context->DeferredCleanupsTail->Next = node;
        else g_Context->DeferredCleanups = node;
        g_Context->DeferredCleanupsTail = node;
    }

    void Internal::DeferArenaRelease(SArena*& arena)
    {
        SArena* doomed = arena;
        arena = nullptr;
        if (!doomed) return;
        if (!IsFrameDataActive())
        {
            SArena_Release(doomed);
            return;
        }
        DeferFrameCleanup(ReleaseDeferredArena, doomed);
    }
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
                type.Name, element.IDText ? element.IDText : S("?"), element.Type ? element.Type->Name : S("?"));
            S_FAIL(message);
        }
    }

    void Internal::EndFrameData()
    {
        S_FAIL_IF(!g_Context || SCurrentThreadId() != g_Context->OwnerThread, S("UI frames run on the thread that created the context"));
        g_Context->FrameDataActive = g_Context->FrameComplete = false;
        DrainDeferredCleanups(g_Context);
        if (g_onTextFrameEnd) g_onTextFrameEnd();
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
        return SArena_PushCopy<SChar>(GetArena(), text, (size_t)len + 1);
    }
}
