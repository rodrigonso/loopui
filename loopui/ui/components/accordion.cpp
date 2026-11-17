#include "loopui/pch.h"
#include "loopui/ui/components/accordion.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/divider.h"
#include "loopui/ui/components/text/text.h"

namespace UI::Accordion
{
    namespace
    {
        i32 FindKey(const State* state, u64 key)
        {
            for (u32 i = 0; i < state->KeyCount; ++i)
            {
                if (state->Keys[i] == key) return (i32)i;
            }
            return -1;
        }

        void AddKey(State* state, u64 key)
        {
            if (FindKey(state, key) >= 0) return;
            if (state->KeyCount == state->KeyCapacity)
            {
                const u32 capacity = state->KeyCapacity ? state->KeyCapacity * 2 : 8;
                u64* keys = (u64*)SArena_Alloc(&state->KeyArena, sizeof(u64) * capacity, alignof(u64));
                if (state->KeyCount) memcpy(keys, state->Keys, sizeof(u64) * state->KeyCount);
                state->Keys = keys;
                state->KeyCapacity = capacity;
            }
            state->Keys[state->KeyCount++] = key;
        }

        void RemoveKey(State* state, u64 key)
        {
            const i32 index = FindKey(state, key);
            if (index < 0) return;
            // Keeps the order the sections were opened in, which settles who stays open when the
            // accordion turns out to be single-open.
            const u32 after = state->KeyCount - (u32)index - 1;
            if (after) memmove(&state->Keys[index], &state->Keys[index + 1], sizeof(u64) * after);
            --state->KeyCount;
        }

        // The panel's corner, less the edge it draws inside, so a header's hover fill meets the
        // frame's curve instead of poking past it.
        u16 InnerRadius(const State* state)
        {
            if (state->Bare) return ControlCornerRadius(state->Size);
            const u16 radius = Theme::PanelRadius();
            return radius > c_controlBorderWidth ? (u16)(radius - c_controlBorderWidth) : 0;
        }

        void RenderChevron(Element* element)
        {
            // The chevron may sit anywhere inside a caller's header, so look up past its parent.
            const Element* header = VisualParentOf(element);
            while (header && !header->Is<HeaderResult>()) header = VisualParentOf(header);
            if (!header) return;
            const f32 t = header->DataAs<HeaderResult>().OpenT;

            const Rect32 r = element->Geometry.ContentRect;
            const f32 w = (f32)(r.Right - r.Left);
            const f32 h = (f32)(r.Bottom - r.Top);
            const f32 dim = min(w, h);
            if (dim <= 0.0f) return;

            const f32 cx = (f32)r.Left + w * 0.5f;
            const f32 cy = (f32)r.Top + h * 0.5f;
            // A right-pointing chevron, turned a quarter towards pointing down as the section opens.
            const f32 arm = dim * 0.2f;
            const f32 points[3][2] = { { -arm * 0.5f, -arm }, { arm * 0.5f, 0.0f }, { -arm * 0.5f, arm } };
            constexpr f32 c_quarterTurn = 1.57079633f;
            const f32 c = cosf(t * c_quarterTurn);
            const f32 s = sinf(t * c_quarterTurn);

            Renderer::PathBuilder path(GetArena(), 3);
            for (u32 i = 0; i < 3; ++i)
            {
                const f32 x = cx + points[i][0] * c - points[i][1] * s;
                const f32 y = cy + points[i][0] * s + points[i][1] * c;
                if (i == 0) path.MoveTo(x, y);
                else path.LineTo(x, y);
            }
            const f32 thickness = max(1.0f, (f32)Sp(Theme::Spacing::XXS) * 0.75f);
            Renderer::DrawPath(path.View(), Renderer::PathStyle{}
                                                .Stroke(Chrome::FieldAffixColor(), thickness)
                                                .Join(Renderer::PathStrokeJoin::Round)
                                                .Cap(Renderer::PathStrokeCap::Round));
        }

        ElementOptions HeaderOptions(const State* state, const ElementOptions& options, bool first, bool isStatic)
        {
            const ComponentSize size = state->Size;
            const u16 radius = InnerRadius(state);
            const CornerRadius corners = state->Bare ? CornerRadius(radius) : CornerRadius(first ? radius : 0, first ? radius : 0, 0, 0);

            ElementOptions defaults = ElementOptions{}
                                          .Horizontal()
                                          .AlignItems(AlignItems::Center)
                                          .Width(SizeFill())
                                          .Height(SizeFit())
                                          .MinHeight(ControlMinHeight(size, Border(0)))
                                          .Padding(Padding(Sp(Theme::Spacing::L), (u16)(ComponentPadding(size).Top + Sp(Theme::Spacing::XXS))))
                                          .Gap(ComponentGap(size))
                                          .CornerRadius(corners);
            ElementOptions header = MergeElementOptions(options, defaults);
            if (isStatic)
            {
                header.Behavior.MouseClickable = false;
                header.Behavior.Hoverable = false;
                header.Behavior.KeyboardFocusable = false;
                header.Behavior.KeyboardActivatable = false;
                return header;
            }
            header.Behavior.MouseClickable = true;
            header.Behavior.Hoverable = true;
            header.Behavior.KeyboardFocusable = options.Behavior.KeyboardFocusable.Or(true);
            header.Style.Cursor = options.Style.Cursor.Or(Cursor::Hand);
            return header;
        }

        // The clip grows with the animation while the content inside keeps its natural height,
        // which EndItem measures.
        void BeginContent(const State* state, f32 contentHeight, bool expanded, f32 t)
        {
            // Until the content has been measured once there is no height to grow towards, so the
            // first frame lays it out at zero and the animation picks the height up from the next.
            const bool settled = expanded && t >= 1.0f;
            const Size clipHeight = settled ? SizeFit() : SizePixels((u16)(t * contentHeight + 0.5f));
            BeginContainer(S("__clip"), ElementOptions{}.Vertical().Width(SizeFill()).Height(clipHeight).Overflow(Overflow::Hidden));
            const u16 inset = Sp(Theme::Spacing::L);
            ElementOptions defaults = ElementOptions{}
                                          .Vertical()
                                          .Width(SizeFill())
                                          .Height(SizeFit())
                                          .Gap(Sp(Theme::Spacing::M))
                                          .Padding(Padding(inset, 0, inset, inset));
            ElementOptions content = MergeElementOptions(state->Content, defaults);
            // The clip measures the content's natural height, so it never shrinks to fit.
            content.Layout.FlexShrink = 0;
            // A nav root of its own keeps Up and Down on the headers; Tab still walks into it.
            content.Behavior.KeyboardNavRootX = true;
            content.Behavior.KeyboardNavRootY = true;
            content.Behavior.KeyboardNavRootTransparent = true;
            BeginContainer(S("__content"), content);
        }
    }

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->KeyArena = SArena_MakeSmall();
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        SArena_Release(&state->KeyArena);
        state->Keys = nullptr;
        state->KeyCount = 0;
        state->KeyCapacity = 0;
    }

    bool IsExpanded(const State* state, u64 key) { return FindKey(state, key) >= 0; }

    void SetExpanded(State* state, u64 key, bool expanded)
    {
        if (!expanded)
        {
            RemoveKey(state, key);
            return;
        }
        // Until the first build says whether several may be open, every section opened stays open.
        if (state->Built && !state->AllowMultiple) state->KeyCount = 0;
        AddKey(state, key);
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        Json::ObjectSet(arena, &value, S("itemCount"), Json::MakeNumber(data.ItemCount));
        Json::ObjectSet(arena, &value, S("expandedCount"), Json::MakeNumber(data.ExpandedCount));
        Json::ObjectSet(arena, &value, S("allowMultiple"), Json::MakeBool(data.AllowMultiple));
        return value;
    }

    Json::Value HeaderResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        return value;
    }

    Json::Value ItemResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("key"), Json::MakeNumber((f64)data.Key));
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        return value;
    }

    Element& BeginBuild(const SChar* id, State* state, const Options& options)
    {
        state->AllowMultiple = options._AllowMultiple;
        state->Bare = options._Bare;
        state->Dividers = options._Dividers;
        state->Instant = options._Instant;
        state->Content = options._Content;
        state->Size = EffectiveComponentSize(options._Size);
        state->ItemIndex = 0;
        state->ExpandedCount = 0;
        state->ItemOpen = false;
        state->ContentOpen = false;
        state->Item = nullptr;
        state->Header = nullptr;
        state->LastHeader = nullptr;
        state->LastHeaderOpen = false;
        state->Toggled = false;
        state->ToggledKey = 0;

        // Turning single-open keeps the first section that was open, or before the first build,
        // the last one opened, as if each opening had closed the others.
        if (!state->AllowMultiple && state->KeyCount > 1)
        {
            if (!state->Built) state->Keys[0] = state->Keys[state->KeyCount - 1];
            state->KeyCount = 1;
        }
        state->Built = true;

        ElementOptions defaults = options._Bare ? ElementOptions{} : Chrome::Surface(Chrome::SurfaceRole::Panel);
        defaults.Width(SizeFill()).Height(SizeFit());
        ElementOptions root = MergeElementOptions(static_cast<const ElementOptions&>(options), defaults);
        root.Layout.Direction = Direction::Vertical;
        root.Layout.Gap = 0;
        // Up and Down walk the headers; Tab reaches each one and what is open under it.
        root.Behavior.KeyboardNavRootY = true;
        root.Behavior.KeyboardNavRootTransparent = true;

        Element& element = BeginContainer<Result>(id, root);
        element.DataAs<Result>().AllowMultiple = state->AllowMultiple;
        return element;
    }

    Element& BeginHeader(State* state, u64 key, const ItemOptions& options)
    {
        S_FAIL_IF(state->ItemOpen, S("Accordion: an item was left open; pair BeginItem with EndItem"));
        const bool first = state->ItemIndex == 0;

        ElementOptions itemOptions = ElementOptions{}.Vertical().Width(SizeFill()).Height(SizeFit());
        if (!first && state->Dividers) itemOptions.Border(Border(0, DividerThickness(), 0, 0)).BorderColor(Chrome::DividerColor());
        Element& item = BeginContainer<ItemResult>(KeyedID(S("__item"), key), itemOptions);
        state->Item = &item;
        state->ItemOpen = true;
        state->ItemToggled = false;
        state->ItemKey = key;
        state->ItemStatic = options._Static;
        state->ItemExpanded = options._Expanded;

        Element& header = BeginContainer<HeaderResult>(S("__header"), HeaderOptions(state, options, first, options._Static));
        header.DataAs<HeaderResult>().Title = {};
        state->Header = &header;
        return header;
    }

    void Chevron(State* state, const ElementOptions& options)
    {
        S_FAIL_IF(!state->Header, S("Accordion: Chevron belongs between BeginHeader and EndHeader"));
        if (state->ItemStatic) return;
        const u16 size = Sp(Theme::Spacing::XL);
        ElementOptions chevron = MergeElementOptions(options, ElementOptions{}.Width(SizePixels(size)).Height(SizePixels(size)).FlexShrink(0));
        chevron.RenderBackground(RenderChevron);
        MakeElement(S("__chevron"), chevron);
    }

    bool EndHeader(State* state)
    {
        S_FAIL_IF(!state->Header, S("Accordion: EndHeader without BeginHeader"));
        Element& headerElement = *state->Header;
        state->Header = nullptr;
        const ElementResult headerResult = EndContainer();
        const u64 key = state->ItemKey;

        if (!state->ItemStatic && headerResult.Activated())
        {
            // A section the caller owns opens when the caller says so, on the next frame.
            if (state->ItemExpanded) Runtime::RequestNextFrame(Runtime::FrameReason::Input);
            else SetExpanded(state, key, !IsExpanded(state, key));
            state->Toggled = true;
            state->ToggledKey = key;
            state->ItemToggled = true;
        }

        const bool expanded = !state->ItemStatic && (state->ItemExpanded ? *state->ItemExpanded : IsExpanded(state, key));
        auto& itemData = state->Item->DataAs<ItemResult>();
        itemData.Key = key;
        itemData.Expanded = expanded;
        const f32 t = Animate(&itemData.Open, expanded ? 1.0f : 0.0f, Motion::Expand);
        const bool open = state->Instant ? expanded : (expanded || t > 0.0f);

        auto& headerData = headerElement.DataAs<HeaderResult>();
        headerData.Expanded = expanded;
        headerData.OpenT = t;

        state->LastHeader = &headerElement;
        state->LastHeaderOpen = open;
        if (expanded) state->ExpandedCount++;
        state->ItemIndex++;

        if (!open)
        {
            state->ContentOpen = false;
            return false;
        }

        BeginContent(state, itemData.ContentHeight, expanded, state->Instant ? 1.0f : t);
        state->ContentOpen = true;
        return true;
    }

    bool BeginItem(State* state, u64 key, SString title, const ItemOptions& options)
    {
        // The options' text styles the title rather than the header.
        ItemOptions headerOptions = options;
        headerOptions.Text = {};
        Element& header = BeginHeader(state, key, headerOptions);
        Text(S("__title"), title,
            TextOptions::Of(options)
                .Width(SizeFill())
                .FontColor(options.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::Text)))
                .FontSize(options.Text.FontSize.Or((u16)Theme::FontSize()))
                .TextOverflow(options.Text.Overflow.Or(Renderer::TextOverflow::Ellipsis)));
        Chevron(state);
        header.DataAs<HeaderResult>().Title = CopyFrameString(title);
        return EndHeader(state);
    }

    ItemResult EndItem(State* state)
    {
        S_FAIL_IF(!state->ItemOpen, S("Accordion: EndItem without BeginItem"));
        S_FAIL_IF(state->Header, S("Accordion: a header was left open; pair BeginHeader with EndHeader"));
        Element& item = *state->Item;
        auto& itemData = item.DataAs<ItemResult>();
        if (state->ContentOpen)
        {
            const Element* content = GetCurrentParent();
            const f32 height = (f32)(content->Geometry.BorderRect.Bottom - content->Geometry.BorderRect.Top);
            if (height > 0.0f)
            {
                if (height != itemData.ContentHeight && !itemData.Open.Finished) Runtime::RequestNextFrame(Runtime::FrameReason::Layout);
                itemData.ContentHeight = height;
            }
            else if (!itemData.Open.Finished)
            {
                Runtime::RequestNextFrame(Runtime::FrameReason::Layout);
            }
            EndContainer();
            EndContainer();
        }
        state->ContentOpen = false;
        state->ItemOpen = false;
        state->Item = nullptr;

        ItemResult result = MakeResult<ItemResult>(EndContainer());
        result.Toggled = state->ItemToggled;
        result.Expanded = itemData.Expanded;
        return result;
    }

    Result EndBuild(State* state)
    {
        S_FAIL_IF(state->ItemOpen, S("Accordion: an item was left open; pair BeginItem with EndItem"));
        // The last header rounds its lower corners too, while nothing hangs below it.
        if (state->LastHeader && !state->LastHeaderOpen && !state->Bare)
        {
            const u16 radius = InnerRadius(state);
            state->LastHeader->Style.CornerRadius.BottomLeft = radius;
            state->LastHeader->Style.CornerRadius.BottomRight = radius;
        }

        Element* root = GetCurrentParent();
        auto& data = root->DataAs<Result>();
        data.ItemCount = state->ItemIndex;
        data.ExpandedCount = state->ExpandedCount;

        Result result = MakeResult<Result>(EndContainer());
        result.Toggled = state->Toggled;
        result.ToggledKey = state->ToggledKey;
        return result;
    }
}
