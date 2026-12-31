#include "loopui/pch.h"
#include "loopui/ui/components/controls/split_view.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/divider.h"

namespace UI::SplitView
{
    struct State
    {
        f32 Position = 0.0f;
        f32 Fraction = 0.0f;
        f32 InitialFraction = 0.0f;
        f32 RestoreFraction = 0.0f;
        f32 Available = 0.0f;

        Element* Root = nullptr;
        Element* First = nullptr;
        Element* Second = nullptr;
        bool Vertical = false;
        bool Proportional = false;
        bool Collapsible = false;
        i8 CollapsedPane = -1;
        f32 MinFirst = 0.0f;
        f32 MinSecond = 0.0f;
        f32 Step = 0.0f;
        f32 StartPosition = 0.0f;
        u32 PaneIndex = 0;
    };

    namespace
    {
        UI::Internal::StatePool<State> g_statePool("UI::SplitView::State");

        f32 MainExtent(Physical::Rect rect, bool vertical) { return (f32)(vertical ? rect.Bottom - rect.Top : rect.Right - rect.Left); }

        f32 AvailableIn(const Element& root, bool vertical)
        {
            return ToLogical(max(0.0f, MainExtent(root.Geometry.ContentRect, vertical) - (f32)ToPhysical(DividerThickness())));
        }

        i32 PixelPosition(f32 position) { return (i32)RoundToPixel(ToPhysical(position)); }

        f32 ClampPosition(const State* state, f32 position)
        {
            const f32 upper = max(state->MinFirst, state->Available - state->MinSecond);
            position = max(state->MinFirst, min(position, upper));
            position = max(0.0f, min(position, state->Available));
            return ToLogical(PixelPosition(position));
        }

        u16 HitThickness() { return max(Sp(Theme::Spacing::M), DividerThickness()); }

        Physical::Inset HandleOffset(const State* state, f32 position)
        {
            const i32 gap = ToPhysical(DividerThickness());
            const i32 hit = ToPhysical(HitThickness());
            const i32 extent = PixelPosition(state->Available) + gap;
            const i32 offset = max(0, min(PixelPosition(position) - (hit - gap) / 2, extent - hit));
            return state->Vertical ? Physical::Inset{ offset, InsetAuto, InsetAuto, 0 } : Physical::Inset{ 0, InsetAuto, InsetAuto, offset };
        }

        void RenderHandle(Element* handle)
        {
            const auto& data = handle->DataAs<HandleResult>();
            const Element* root = VisualParentOf(handle);
            const Element* first = FirstChildOf(root);
            if (!first || first == handle) return;

            const f32 thin = (f32)ToPhysical(DividerThickness());
            const f32 available = AvailableIn(*root, data.Vertical);
            if (available > 0.0f && available != root->DataAs<Result>().Available) UI::RequestNextFrame(UI::FrameReason::Layout);

            f32 t = max(handle->State.EngagedT(), handle->State.SampleFocusT());
            if (data.Dragging) t = 1.0f;

            const f32 thickness = thin + (f32)ToPhysical(Sp(Theme::Spacing::XXS)) * t;
            const Physical::Rect pane = first->Geometry.BorderRect;
            const Physical::Rect strip = handle->Geometry.BorderRect;
            const f32 seam = (data.Vertical ? (f32)pane.Bottom : (f32)pane.Right) + thin * 0.5f;
            const i32 lead = (i32)RoundToPixel(seam - thickness * 0.5f);
            const i32 trail = lead + (i32)RoundToPixel(thickness);

            Physical::Rect line = strip;
            if (data.Vertical)
            {
                line.Top = lead;
                line.Bottom = trail;
            }
            else
            {
                line.Left = lead;
                line.Right = trail;
            }
            Renderer::FillRect(line, Color::Lerp(root->DataAs<Result>().DividerColor, Theme::GetColor(Theme::ColorToken::Accent), t));
        }

        ElementOptions HandleOptions(const State* state)
        {
            ElementOptions options = ElementOptions{}
                                         .Position(Position::Absolute)
                                         .Clickable()
                                         .Draggable()
                                         .Hoverable()
                                         .KeyboardFocusable()
                                         .KeyboardActivatable()
                                         .SuppressHoverOverlay()
                                         .SuppressPressedOverlay()
                                         .SuppressKeyboardFocusRing()
                                         .TouchAction(TouchAction::None)
                                         .SetCursor(state->Vertical ? Cursor::SizeNS : Cursor::SizeWE)
                                         .RenderBackground(RenderHandle);
            const u16 hit = HitThickness();
            if (state->Vertical) options.Width(SizePercent(100)).Height(SizePixels(hit));
            else options.Width(SizePixels(hit)).Height(SizePercent(100));
            return options;
        }

        f32 CollapsedPosition(const State* state) { return state->CollapsedPane == 0 ? 0.0f : state->Available; }

        void ResolvePaneSizes(const State* state, u32 pane, Size* main, Size* minimum)
        {
            const bool collapsed = state->CollapsedPane == (i8)pane;
            if (collapsed)
            {
                *main = SizePhysical(0);
                *minimum = SizePhysical(0);
                return;
            }
            *main = pane == 0 ? (state->Available > 0.0f ? SizePhysical((u32)PixelPosition(state->Position)) : SizePercent((u16)(state->Fraction * 100.0f + 0.5f))) : SizeFill();
            *minimum = SizePhysical((u32)PixelPosition(pane == 0 ? state->MinFirst : state->MinSecond));
        }

        void ApplyPaneLayout(LayoutSpec* layout, const State* state, u32 pane)
        {
            Size main = {};
            Size minimum = {};
            ResolvePaneSizes(state, pane, &main, &minimum);
            (state->Vertical ? layout->Height : layout->Width) = main;
            (state->Vertical ? layout->MinHeight : layout->MinWidth) = minimum;
        }

        f32 NavigatedPosition(const State* state, const UI::Input::NavigateInfo& nav, f32 position)
        {
            const i32 along = state->Vertical ? nav.DeltaY : nav.DeltaX;
            const i32 any = nav.DeltaX ? nav.DeltaX : nav.DeltaY;
            switch (nav.DeltaUnit)
            {
            case UI::Input::Unit::Char:
            case UI::Input::Unit::Word: return position + (f32)along * state->Step;
            case UI::Input::Unit::Page: return position + (f32)any * max(state->Step * 4.0f, state->Available * 0.1f);
            case UI::Input::Unit::Line:
            case UI::Input::Unit::Document:
                if (any < 0) return state->MinFirst;
                if (any > 0) return state->Available;
                break;
            }
            return position;
        }
    }

    State* MakeState(f32 initialFraction)
    {
        State* state = g_statePool.Alloc();
        const f32 fraction = max(0.0f, min(initialFraction, 1.0f));
        state->Position = -1.0f;
        state->Fraction = fraction;
        state->InitialFraction = fraction;
        state->RestoreFraction = fraction;
        state->CollapsedPane = -1;
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    f32 Position(const State* state) { return (state && state->Available > 0.0f) ? state->Position : -1.0f; }

    void SetPosition(State* state, f32 position)
    {
        if (!state) return;
        state->CollapsedPane = -1;
        state->Position = max(0.0f, position);
        if (state->Available > 0.0f) state->Fraction = state->Position / state->Available;
    }

    bool IsCollapsed(const State* state, u32 pane)
    {
        return state && pane <= 1 && state->CollapsedPane == (i8)pane;
    }

    void SetCollapsed(State* state, u32 pane, bool collapsed)
    {
        if (!state || pane > 1) return;
        if (collapsed)
        {
            if (state->CollapsedPane < 0 && state->Fraction > 0.0f && state->Fraction < 1.0f)
                state->RestoreFraction = state->Fraction;
            state->CollapsedPane = (i8)pane;
            if (state->Available > 0.0f) state->Position = CollapsedPosition(state);
        }
        else if (state->CollapsedPane == (i8)pane)
        {
            state->CollapsedPane = -1;
            state->Fraction = state->RestoreFraction > 0.0f && state->RestoreFraction < 1.0f ? state->RestoreFraction : state->InitialFraction;
            if (state->Available > 0.0f) state->Position = ClampPosition(state, state->Fraction * state->Available);
        }
    }

    void ToggleCollapse(State* state, u32 pane)
    {
        if (!state || pane > 1) return;
        SetCollapsed(state, pane, !IsCollapsed(state, pane));
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("position"), CaptureLength(ToPhysical(data.Position)));
        Json::ObjectSet(arena, &value, S("available"), CaptureLength(ToPhysical(data.Available)));
        Json::ObjectSet(arena, &value, S("collapsedPane"), data.CollapsedPane >= 0 ? Json::MakeNumber(data.CollapsedPane) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("vertical"), Json::MakeBool(data.Vertical));
        Json::ObjectSet(arena, &value, S("dragging"), Json::MakeBool(data.Dragging));
        return value;
    }

    Json::Value HandleResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("vertical"), Json::MakeBool(data.Vertical));
        Json::ObjectSet(arena, &value, S("dragging"), Json::MakeBool(data.Dragging));
        return value;
    }

    Element& Begin(const SChar* id, State* state, const Options& options)
    {
        const bool vertical = options.Layout.Direction.Or(FlexDirection::Row) == FlexDirection::Column;
        const u16 gap = DividerThickness();

        ElementOptions root = options.WithDefaults(ElementOptions{}.Width(SizeFill()).Height(SizeFill()));
        root.Layout.Direction = vertical ? FlexDirection::Column : FlexDirection::Row;
        if (vertical) root.Layout.RowGap = gap;
        else root.Layout.ColumnGap = gap;
        root.Layout.Overflow = Overflow::Hidden;

        Element& element = BeginContainer<Result>(id, root);
        element.DataAs<Result>().DividerColor = options._DividerColor.Or(Chrome::DividerColor());
        state->Root = &element;
        state->First = nullptr;
        state->Second = nullptr;
        state->PaneIndex = 0;
        state->Vertical = vertical;
        state->Proportional = options._Proportional;
        state->Collapsible = options._Collapsible;
        state->MinFirst = (f32)options._MinFirst;
        state->MinSecond = (f32)options._MinSecond;
        state->Step = (f32)(options._Step ? options._Step : Sp(Theme::Spacing::M));

        const f32 available = AvailableIn(element, vertical);
        if (available > 0.0f)
        {
            const bool resized = available != state->Available;
            state->Available = available;
            if (state->CollapsedPane >= 0)
            {
                state->Position = CollapsedPosition(state);
            }
            else
            {
                if (state->Position < 0.0f || (state->Proportional && resized)) state->Position = state->Fraction * available;
                state->Position = ClampPosition(state, state->Position);
            }
            if (resized) UI::RequestNextFrame(UI::FrameReason::Layout);
        }
        else
        {
            UI::RequestNextFrame(UI::FrameReason::Layout);
        }
        state->StartPosition = state->Position;
        return element;
    }

    Element& BeginItem(State* state, u32 pane, const ElementOptions& options)
    {
        S_FAIL_IF(pane > 1 || pane != state->PaneIndex, S("SplitView: build pane 0, then pane 1, once each"));
        state->PaneIndex++;

        ElementOptions merged = options.WithDefaults(ElementOptions{}.Column().Overflow(Overflow::Hidden));
        Size main = {};
        Size minimum = {};
        ResolvePaneSizes(state, pane, &main, &minimum);
        if (state->Vertical)
        {
            merged.Layout.Height = main;
            merged.Layout.MinHeight = minimum;
            merged.Layout.Width = SizeFill();
        }
        else
        {
            merged.Layout.Width = main;
            merged.Layout.MinWidth = minimum;
            merged.Layout.Height = SizeFill();
        }

        Element& element = BeginContainer(pane == 0 ? S("__first") : S("__second"), merged);
        if (pane == 0) state->First = &element;
        else state->Second = &element;
        return element;
    }

    ElementResult EndItem(State* state)
    {
        (void)state;
        return EndContainer();
    }

    Result End(State* state)
    {
        const bool vertical = state->Vertical;
        const bool resolved = state->Available > 0.0f && state->Position >= 0.0f;

        Element& handle = MakeElement<HandleResult>(S("__handle"), HandleOptions(state));
        handle.Layout.Inset = HandleOffset(state, max(0.0f, state->Position));
        const ElementResult handleResult = ResultFromElement(&handle);

        f32 position = state->Position;
        DragState drag = GetDragState(handle.ID);
        if (resolved && handleResult.DragStarted() && !drag.Cancelled)
        {
            SetDragStartValue(handle.ID, position);
            drag = GetDragState(handle.ID);
        }
        const bool ours = resolved && drag.SourceID == handle.ID;
        const bool dragging = ours && !drag.Cancelled && (drag.DragID.IsValid() || drag.Released);
        if (dragging)
        {
            const i32 delta = vertical ? drag.Position.Y - drag.PressPosition.Y : drag.Position.X - drag.PressPosition.X;
            position = drag.DragStartValue + ToLogical(delta);
        }
        else if (ours && drag.Cancelled)
        {
            position = drag.DragStartValue;
        }

        const bool navigated = resolved && ConsumeKeys(handleResult, [&](const KeyboardOp& op) {
            if (op.Kind != KeyboardOpKind::Navigate) return false;
            const auto& nav = op.Navigate;
            const bool step = nav.DeltaUnit == UI::Input::Unit::Char || nav.DeltaUnit == UI::Input::Unit::Word;
            if (step && !(vertical ? nav.DeltaY : nav.DeltaX)) return false;
            position = NavigatedPosition(state, nav, position);
            return true;
        });

        if (resolved && handleResult.MouseDoubleClicked(::Input::PointerButton::Left))
        {
            if (state->CollapsedPane >= 0)
            {
                SetCollapsed(state, (u32)state->CollapsedPane, false);
                position = state->Position;
            }
            else
            {
                position = state->InitialFraction * state->Available;
            }
            if (dragging) SetDragStartValue(handle.ID, ClampPosition(state, position));
        }

        if (resolved)
        {
            if (state->Collapsible && (dragging || navigated))
            {
                const f32 firstThresh = state->MinFirst > 0.0f ? state->MinFirst * 0.5f : 0.0f;
                const f32 secondThresh = state->MinSecond > 0.0f ? state->Available - state->MinSecond * 0.5f : state->Available;
                if (firstThresh > 0.0f && position < firstThresh)
                {
                    SetCollapsed(state, 0, true);
                    position = 0.0f;
                }
                else if (state->MinSecond > 0.0f && position > secondThresh)
                {
                    SetCollapsed(state, 1, true);
                    position = state->Available;
                }
                else
                {
                    state->CollapsedPane = -1;
                    position = ClampPosition(state, position);
                }
            }
            else if (state->CollapsedPane >= 0)
            {
                position = CollapsedPosition(state);
            }
            else
            {
                position = ClampPosition(state, position);
            }

            state->Position = position;
            if (state->CollapsedPane < 0 && state->Available > 0.0f) state->Fraction = position / state->Available;

            if (state->First) ApplyPaneLayout(&state->First->Layout, state, 0);
            if (state->Second) ApplyPaneLayout(&state->Second->Layout, state, 1);
            handle.Layout.Inset = HandleOffset(state, position);
        }

        auto& handleData = handle.DataAs<HandleResult>();
        handleData.Vertical = vertical;
        handleData.Dragging = dragging && drag.DragID.IsValid();

        auto& data = state->Root->DataAs<Result>();
        data.Position = resolved ? state->Position : 0.0f;
        data.Available = state->Available;
        data.CollapsedPane = state->CollapsedPane;
        data.Vertical = vertical;
        data.Dragging = handleData.Dragging;

        Result result = MakeResult<Result>(EndContainer());
        result.Position = data.Position;
        result.Changed = resolved && state->Position != state->StartPosition;
        state->Root = nullptr;
        state->First = nullptr;
        state->Second = nullptr;
        return result;
    }
}
