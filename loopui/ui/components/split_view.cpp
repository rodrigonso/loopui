#include "loopui/pch.h"
#include "loopui/ui/components/split_view.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/divider.h"

namespace UI::SplitView
{
    namespace
    {
        f32 MainExtent(Rect32 rect, bool vertical) { return (f32)(vertical ? rect.Bottom - rect.Top : rect.Right - rect.Left); }

        f32 ClampPosition(const State* state, f32 position)
        {
            const f32 upper = max(state->MinFirst, state->Available - state->MinSecond);
            position = max(state->MinFirst, min(position, upper));
            position = max(0.0f, min(position, state->Available));
            return floorf(position + 0.5f);
        }

        u16 HitThickness() { return max(Sp(Theme::Spacing::M), DividerThickness()); }

        // The hit strip straddles the hairline between the panes, kept inside the view.
        Inset HandleOffset(const State* state, f32 position)
        {
            const f32 gap = (f32)DividerThickness();
            const f32 hit = (f32)HitThickness();
            const f32 extent = state->Available + gap;
            f32 offset = position + (gap - hit) * 0.5f;
            offset = max(0.0f, min(offset, extent - hit));
            const u16 value = (u16)(offset + 0.5f);
            return state->Vertical ? Inset(value, InsetAuto, InsetAuto, 0) : Inset(0, InsetAuto, InsetAuto, value);
        }

        // Drawn from the first pane's laid-out edge rather than the stored position, so the line
        // stays on the seam even in the frame a resize squeezes the pane.
        void RenderHandle(Element* handle)
        {
            const auto& data = handle->DataAs<HandleResult>();
            const Element* root = VisualParentOf(handle);
            const Element* first = FirstChildOf(root);
            if (!first || first == handle) return;

            // The view's size is only known once this frame is laid out. If it has moved, the next
            // frame builds the panes against it.
            const f32 thin = (f32)DividerThickness();
            const f32 available = max(0.0f, MainExtent(root->Geometry.ContentRect, data.Vertical) - thin);
            if (available > 0.0f && available != root->DataAs<Result>().Available) Runtime::RequestNextFrame(Runtime::FrameReason::Layout);

            f32 t = max(handle->State.EngagedT(), handle->State.FocusT);
            if (data.Dragging) t = 1.0f;

            const f32 thickness = thin + (f32)Sp(Theme::Spacing::XXS) * t;
            const Rect32 pane = first->Geometry.BorderRect;
            const Rect32 strip = handle->Geometry.BorderRect;
            const f32 seam = (data.Vertical ? (f32)pane.Bottom : (f32)pane.Right) + thin * 0.5f;
            const i32 lead = (i32)floorf(seam - thickness * 0.5f + 0.5f);
            const i32 trail = lead + (i32)(thickness + 0.5f);

            Rect32 line = strip;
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
            Renderer::FillRect(line, Color::Lerp(Chrome::DividerColor(), Theme::GetColor(Theme::ColorToken::Accent), t));
        }

        ElementOptions HandleOptions(const State* state)
        {
            ElementOptions options = ElementOptions{}
                                         .Position(Position::Absolute)
                                         .Inset(HandleOffset(state, max(0.0f, state->Position)))
                                         .Clickable()
                                         .Draggable()
                                         .Hoverable()
                                         .KeyboardFocusable()
                                         .KeyboardActivatable()
                                         .SuppressHoverOverlay()
                                         .SuppressPressedOverlay()
                                         .SuppressKeyboardFocusRing()
                                         .SetCursor(state->Vertical ? Cursor::SizeNS : Cursor::SizeWE)
                                         .RenderBackground(RenderHandle);
            const u16 hit = HitThickness();
            if (state->Vertical) options.Width(SizePercent(100)).Height(SizePixels(hit));
            else options.Width(SizePixels(hit)).Height(SizePercent(100));
            return options;
        }

        // The arrow keys along the split move the divider by the step, Page Up and Page Down by a
        // larger one, and Home and End send it to either end.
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

    State* MakeState(SArena* arena, f32 initialFraction)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        const f32 fraction = max(0.0f, min(initialFraction, 1.0f));
        state->Position = -1.0f;
        state->Fraction = fraction;
        state->InitialFraction = fraction;
        return state;
    }

    void ReleaseState(State* state) { (void)state; }

    f32 GetPosition(const State* state) { return state->Available > 0.0f ? state->Position : -1.0f; }

    void SetPosition(State* state, f32 position)
    {
        state->Position = max(0.0f, position);
        if (state->Available > 0.0f) state->Fraction = state->Position / state->Available;
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 4);
        Json::ObjectSet(arena, &value, S("position"), Json::MakeNumber(data.Position));
        Json::ObjectSet(arena, &value, S("available"), Json::MakeNumber(data.Available));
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

    Element& BeginBuild(const SChar* id, State* state, const Options& options)
    {
        const bool vertical = options.Layout.Direction.Or(FlexDirection::Row) == FlexDirection::Column;
        const u16 gap = DividerThickness();

        ElementOptions root = MergeElementOptions(static_cast<const ElementOptions&>(options), ElementOptions{}.Width(SizeFill()).Height(SizeFill()));
        root.Layout.Direction = vertical ? FlexDirection::Column : FlexDirection::Row;
        if (vertical) root.Layout.RowGap = gap;
        else root.Layout.ColumnGap = gap;
        root.Layout.Overflow = Overflow::Hidden;

        Element& element = BeginContainer<Result>(id, root);
        state->Root = &element;
        state->First = nullptr;
        state->PaneIndex = 0;
        state->Vertical = vertical;
        state->Proportional = options._Proportional;
        state->MinFirst = (f32)options._MinFirst;
        state->MinSecond = (f32)options._MinSecond;
        state->Step = (f32)(options._Step ? options._Step : Sp(Theme::Spacing::M));

        // Last frame's layout is the newest size there is while this one is being built.
        const f32 available = max(0.0f, MainExtent(element.Geometry.ContentRect, vertical) - (f32)gap);
        if (available > 0.0f)
        {
            const bool resized = available != state->Available;
            if (state->Position < 0.0f || (state->Proportional && resized)) state->Position = state->Fraction * available;
            state->Available = available;
            state->Position = ClampPosition(state, state->Position);
            if (resized) Runtime::RequestNextFrame(Runtime::FrameReason::Layout);
        }
        else
        {
            // Not laid out yet: the first pane takes its share as a percentage until it has been.
            Runtime::RequestNextFrame(Runtime::FrameReason::Layout);
        }
        state->StartPosition = state->Position;
        return element;
    }

    Element& BeginItem(State* state, u32 pane, const ElementOptions& options)
    {
        S_FAIL_IF(pane > 1 || pane != state->PaneIndex, S("SplitView: build pane 0, then pane 1, once each"));
        state->PaneIndex++;

        ElementOptions merged = MergeElementOptions(options, ElementOptions{}.Column().Overflow(Overflow::Hidden));
        const bool resolved = state->Available > 0.0f;
        Size main = SizeFill();
        if (pane == 0) main = resolved ? SizePixels((u16)state->Position) : SizePercent((u16)(state->Fraction * 100.0f + 0.5f));
        const Size minimum = SizePixels((u16)(pane == 0 ? state->MinFirst : state->MinSecond));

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
        return element;
    }

    ElementResult EndItem(State* state)
    {
        (void)state;
        return EndContainer();
    }

    Result EndBuild(State* state)
    {
        const bool vertical = state->Vertical;
        const bool resolved = state->Available > 0.0f && state->Position >= 0.0f;

        Element& handle = MakeElement<HandleResult>(S("__handle"), HandleOptions(state));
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
            position = drag.DragStartValue + (f32)delta;
        }
        else if (ours && drag.Cancelled)
        {
            position = drag.DragStartValue;
        }

        if (resolved && handleResult.Navigate.Valid) position = NavigatedPosition(state, handleResult.Navigate, position);

        if (resolved && handleResult.MouseDoubleClicked(MouseButton::Left))
        {
            position = state->InitialFraction * state->Available;
            if (dragging) SetDragStartValue(handle.ID, ClampPosition(state, position));
        }

        if (resolved)
        {
            position = ClampPosition(state, position);
            state->Position = position;
            state->Fraction = position / state->Available;
            if (state->First)
            {
                if (vertical) state->First->Layout.Height = SizePixels((u16)position);
                else state->First->Layout.Width = SizePixels((u16)position);
            }
            handle.Layout.Inset = HandleOffset(state, position);
        }

        auto& handleData = handle.DataAs<HandleResult>();
        handleData.Vertical = vertical;
        handleData.Dragging = dragging && drag.DragID.IsValid();

        auto& data = state->Root->DataAs<Result>();
        data.Position = resolved ? state->Position : 0.0f;
        data.Available = state->Available;
        data.Vertical = vertical;
        data.Dragging = handleData.Dragging;

        Result result = MakeResult<Result>(EndContainer());
        result.Position = data.Position;
        result.Changed = resolved && state->Position != state->StartPosition;
        state->Root = nullptr;
        state->First = nullptr;
        return result;
    }
}
