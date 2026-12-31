#include "loopui/pch.h"
#include "loopui/ui/components/composites/pickers/time_picker.h"
#include "loopui/ui/components/composites/internal/picker_core.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/core/time.h"

namespace UI::TimePicker
{
    bool IsValid(TimeOfDay time) { return time.Hour < 24 && time.Minute < 60; }

    TimeOfDay Now()
    {
        const Time::DateTime now = Time::GetLocalDateTime();
        return { (u8)now.Hour, (u8)now.Minute };
    }

    u32 FormatTime24(TimeOfDay time, SChar* buffer, u32 capacity)
    {
        if (!buffer || capacity == 0) return 0;
        buffer[0] = 0;
        if (!IsValid(time)) return 0;
        return SStr_Format(buffer, capacity, S("%02u:%02u"), (u32)time.Hour, (u32)time.Minute);
    }

    u32 FormatTime12(TimeOfDay time, SChar* buffer, u32 capacity)
    {
        if (!buffer || capacity == 0) return 0;
        buffer[0] = 0;
        if (!IsValid(time)) return 0;
        const u32 hour = time.Hour % 12 == 0 ? 12 : time.Hour % 12;
        return SStr_Format(buffer, capacity, S("%u:%02u %s"), hour, (u32)time.Minute, time.Hour < 12 ? S("AM") : S("PM"));
    }

    namespace
    {
        enum class Column : u8
        {
            Hour = 0,
            Minute,
            Period,
            Count
        };

        constexpr u32 c_columnCount = (u32)Column::Count;
        constexpr u32 c_visibleRows = 7;
        constexpr f32 c_columnWidthEm = 3.5f;
        constexpr f32 c_defaultWidthEm = 9.0f;

        u8 ValidStep(u8 step) { return step >= 1 && step <= 60 && 60 % step == 0 ? step : 1; }
    }

    struct State
    {
        Overlay::FlyoutState Core = {};
        TimeOfDay Pending = {};
        TimeOfDay Original = NoTime;
        bool Reveal[c_columnCount] = {};
        i8 FocusColumn = -1;
        u8 NeedsSeed : 1 = false;
        u8 Keyed : 1 = false;
        u8 Touched : 1 = false;
    };

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        SChar buffer[8];
        FormatTime24(data.Value, buffer, 8);
        Json::ObjectSet(arena, &value, S("value"), IsValid(data.Value) ? Json::MakeString(arena, buffer) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        return value;
    }

    Json::Value ColumnResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("value"), CaptureString(arena, data.Value));
        return value;
    }

    namespace
    {
        void DestroyState(State* state) { Overlay::Reset(&state->Core); }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::TimePicker::State");
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->FocusColumn = -1;
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    bool IsOpen(const State* state) { return state && Overlay::IsOpen(&state->Core); }

    void Open(State* state)
    {
        if (!state || Overlay::IsShowing(&state->Core)) return;
        Overlay::Open(&state->Core);
        state->NeedsSeed = true;
        state->Keyed = false;
        state->FocusColumn = 0;
        for (u32 column = 0; column < c_columnCount; column++) state->Reveal[column] = true;
    }

    void Close(State* state)
    {
        if (!state) return;
        Overlay::Close(&state->Core);
    }

    namespace
    {
        struct Clock
        {
            bool Use12Hour;
            u8 MinuteStep;
        };

        u32 RowCount(Column column, const Clock& clock)
        {
            switch (column)
            {
            case Column::Hour: return clock.Use12Hour ? 12 : 24;
            case Column::Minute: return 60 / clock.MinuteStep;
            default: return 2;
            }
        }

        i32 RowOf(Column column, TimeOfDay time, const Clock& clock)
        {
            switch (column)
            {
            case Column::Hour: return clock.Use12Hour ? time.Hour % 12 : time.Hour;
            case Column::Minute: return time.Minute % clock.MinuteStep == 0 ? time.Minute / clock.MinuteStep : -1;
            default: return time.Hour >= 12 ? 1 : 0;
            }
        }

        TimeOfDay WithRow(Column column, i32 row, TimeOfDay time, const Clock& clock)
        {
            switch (column)
            {
            case Column::Hour: time.Hour = (u8)(clock.Use12Hour ? (time.Hour >= 12 ? 12 : 0) + row : row); break;
            case Column::Minute: time.Minute = (u8)(row * clock.MinuteStep); break;
            default: time.Hour = (u8)(time.Hour % 12 + 12 * row); break;
            }
            return time;
        }

        u32 RowNumber(Column column, u32 row, const Clock& clock)
        {
            if (column == Column::Hour) return clock.Use12Hour && row == 0 ? 12 : row;
            return row * clock.MinuteStep;
        }

        SString RowLabel(Column column, u32 row, const Clock& clock)
        {
            if (column == Column::Period) return SString_FromCStr(GetArena(), row ? S("PM") : S("AM"));
            SChar buffer[4];
            const bool padded = column == Column::Minute || !clock.Use12Hour;
            SStr_Format(buffer, padded ? S("%02u") : S("%u"), RowNumber(column, row, clock));
            return SString_FromCStr(GetArena(), buffer);
        }

        const SChar* RowID(Column column, u32 row, const Clock& clock)
        {
            switch (column)
            {
            case Column::Hour: return KeyedID(S("__hour"), RowNumber(column, row, clock));
            case Column::Minute: return KeyedID(S("__minute"), RowNumber(column, row, clock));
            default: return row ? S("__pm") : S("__am");
            }
        }

        const SChar* ColumnID(Column column)
        {
            switch (column)
            {
            case Column::Hour: return S("__hours");
            case Column::Minute: return S("__minutes");
            default: return S("__period");
            }
        }

        i32 SteppedRow(const Input::NavigateInfo& nav, Column column, TimeOfDay time, const Clock& clock)
        {
            const i32 count = (i32)RowCount(column, clock);
            i32 row = RowOf(column, time, clock);
            const bool between = row < 0;
            if (between) row = time.Minute / clock.MinuteStep;
            switch (nav.DeltaUnit)
            {
            case Input::Unit::Char:
            case Input::Unit::Word:
            {
                if (nav.DeltaY == 0) return -1;
                const i32 delta = between && nav.DeltaY < 0 ? 0 : nav.DeltaY;
                return ((row + delta) % count + count) % count;
            }
            case Input::Unit::Page:
            {
                const i32 step = (i32)c_visibleRows - 1;
                return clamp(row + (nav.DeltaY < 0 || nav.DeltaX < 0 ? -step : step), 0, count - 1);
            }
            case Input::Unit::Line:
            case Input::Unit::Document: return nav.DeltaX < 0 || nav.DeltaY < 0 ? 0 : count - 1;
            }
            return -1;
        }

        struct Outcome
        {
            bool Commit = false;
            bool Cancel = false;
            i32 FocusNeighbour = 0;
        };

        void RenderColumnForeground(Element* column)
        {
            DefaultRenderForeground(column);
            const bool keyed = column->DataAs<ColumnResult>().Keyed && column->State.KeyboardFocus != KeyboardFocusState::None;
            UI::DrawFocusRing(column->Geometry.BorderRect, column->Style.BorderRadius, keyed ? 1.0f : column->State.SampleFocusT());
        }

        Outcome HandleColumnKeys(State* state, Element& element, Column column, const Clock& clock)
        {
            Outcome outcome = {};
            if (!element.State.IsKeyboardActive() || GetKeyboardFocus().TargetID != element.ID) return outcome;
            ConsumeKeys(&element, [&](const KeyboardOp& op) {
                if (op.Kind == KeyboardOpKind::Submit) return outcome.Commit = true;
                if (op.Kind != KeyboardOpKind::Navigate) return false;
                state->Keyed = true;
                if (op.Navigate.DeltaUnit == Input::Unit::Char && op.Navigate.DeltaX)
                {
                    outcome.FocusNeighbour = op.Navigate.DeltaX;
                    return true;
                }
                const i32 row = SteppedRow(op.Navigate, column, state->Pending, clock);
                if (row < 0) return false;
                state->Pending = WithRow(column, row, state->Pending, clock);
                state->Reveal[(u32)column] = true;
                state->Touched = true;
                return true;
            });
            return outcome;
        }

        Outcome BuildColumn(State* state, Column column, const Clock& clock, ComponentSize size, u16 radius)
        {
            const Size rowHeight = ControlMinHeight(size);
            const u16 rowGap = Sp(Theme::Spacing::XXS);
            const u16 inset = Sp(Theme::Spacing::XXS);
            const u32 count = RowCount(column, clock);
            const u32 visible = min(count, c_visibleRows);
            const i32 rowExtent = (i32)rowHeight.Value;
            const i32 rowStride = rowExtent + ToPhysical(rowGap);
            const i32 columnInset = ToPhysical(inset);
            const i32 height = (i32)visible * rowStride - ToPhysical(rowGap) + 2 * columnInset;

            Element& element = BeginContainer<ColumnResult>(ColumnID(column),
                ElementOptions{}
                    .Column()
                    .Width(SizeFill())
                    .FlexGrow(1)
                    .MinWidth(SizePixels(Em(c_columnWidthEm)))
                    .Height(SizePhysical((u32)height))
                    .Padding(Padding(inset))
                    .Gap(rowGap)
                    .Overflow(Overflow::Scroll)
                    .HideScrollbar()
                    .BorderRadius(BorderRadius(radius))
                    .SuppressKeyboardFocusRing()
                    .RenderForeground(RenderColumnForeground)
                    .KeyboardActivatable());

            if (state->FocusColumn == (i8)column)
            {
                SetKeyboardFocus(element.ID);
                state->FocusColumn = -1;
            }

            Outcome outcome = HandleColumnKeys(state, element, column, clock);

            if (state->Reveal[(u32)column])
            {
                const i32 viewHeight = element.Geometry.BorderRect.Bottom - element.Geometry.BorderRect.Top;
                if (viewHeight > 0)
                {
                    const i32 row = RowOf(column, state->Pending, clock);
                    const i32 centre = columnInset + max(row, 0) * rowStride + rowExtent / 2;
                    ScrollTo(element.ID, { .Y = centre - viewHeight / 2 });
                    state->Reveal[(u32)column] = false;
                }
                else
                {
                    UI::RequestNextFrame(UI::FrameReason::Layout);
                }
            }

            const Color accent = Theme::GetColor(Theme::ColorToken::Accent);
            const i32 picked = RowOf(column, state->Pending, clock);
            const u16 fontSize = (u16)Theme::FontSize();
            const u16 rowRadius = Chrome::ContentRadius(element);
            SString pickedLabel = {};
            i32 clicked = -1;
            for (u32 row = 0; row < count; row++)
            {
                const bool selected = (i32)row == picked;
                const SString label = RowLabel(column, row, clock);
                if (selected) pickedLabel = label;
                ElementOptions rowOptions = ElementOptions{}
                                                .Width(SizeFill())
                                                .Height(rowHeight)
                                                .AlignItems(AlignItems::Center)
                                                .JustifyContent(JustifyContent::Center)
                                                .BorderRadius(BorderRadius(rowRadius))
                                                .Clickable()
                                                .Hoverable()
                                                .SetCursor(Cursor::Hand);
                Color textColor = Theme::GetColor(Theme::ColorToken::Text);
                if (selected)
                {
                    rowOptions.BackgroundColor(accent).Selected();
                    textColor = Chrome::ContentOn(accent);
                }
                BeginContainer(RowID(column, row, clock), rowOptions);
                Text(S("__label"), label, TextOptions{}.FontSize(fontSize).FontColor(textColor).TextAlign(Renderer::TextAlign::Center).TextWrap(TextWrap::NoWrap));
                if (EndContainer().Activated()) clicked = (i32)row;
            }

            if (clicked >= 0)
            {
                state->Pending = WithRow(column, clicked, state->Pending, clock);
                state->Keyed = false;
                state->Touched = true;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }

            element.DataAs<ColumnResult>() = { pickedLabel, (bool)state->Keyed };
            EndContainer();
            return outcome;
        }

        Outcome BuildContent(State* state, const Clock& clock, ComponentSize size, u16 radius)
        {
            Outcome outcome = {};
            BeginContainer(S("__content"), ElementOptions{}.Column().Gap(Sp(Theme::Spacing::S)));
            {
                BeginContainer(S("__columns"), ElementOptions{}.Row().Width(SizeFill()).Height(SizeFit()).AlignItems(AlignItems::Center).Gap(Sp(Theme::Spacing::XS)));
                const u32 columns = clock.Use12Hour ? 3 : 2;
                i32 focusTarget = -1;
                for (u32 column = 0; column < columns; column++)
                {
                    const Outcome built = BuildColumn(state, (Column)column, clock, size, radius);
                    outcome.Commit |= built.Commit;
                    if (built.FocusNeighbour) focusTarget = (i32)column + built.FocusNeighbour;
                }
                if (focusTarget >= 0 && focusTarget < (i32)columns)
                {
                    state->FocusColumn = (i8)focusTarget;
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }
                EndContainer();

                BeginContainer(S("__actions"), ElementOptions{}.Row().Width(SizeFill()).Height(SizeFit()).Gap(Sp(Theme::Spacing::XS)));
                const Button::Options action = Button::Options{}.Size(size).Width(SizeFill()).FlexGrow(1).BorderRadius(BorderRadius(radius));
                if (Button::BuildIcon(S("__cancel"), IconId::Close, Button::Options(action).Secondary()).Activated()) outcome.Cancel = true;
                if (Button::BuildIcon(S("__ok"), IconId::Checkmark, Button::Options(action).Primary()).Activated()) outcome.Commit = true;
                EndContainer();
            }
            EndContainer();
            return outcome;
        }

        Result BuildImpl(const SChar* id, State* state, TimeOfDay value, const Options& options)
        {
            S_FAIL_IF(!id || !id[0]);
            S_FAIL_IF(!state);

            const ComponentSize size = EffectiveComponentSize(options._Size);
            const Clock clock = { (bool)options._Use12Hour, ValidStep(options._MinuteStep) };
            if (!IsValid(value)) value = NoTime;
            const bool hasValue = IsValid(value);

            const Button::Options buttonOptions =
                PickerCore::TriggerOptions(options, size, options._Style, SizePixels(Em(c_defaultWidthEm)), options._Status);
            Element& trigger = Button::Begin<Result>(id, buttonOptions);
            {
                const u16 fontSize = PickerCore::FontSize(buttonOptions);
                if (hasValue)
                {
                    SChar formatted[16];
                    if (clock.Use12Hour) FormatTime12(value, formatted, 16);
                    else FormatTime24(value, formatted, 16);
                    PickerCore::Label(SString_FromCStr(GetArena(), formatted), fontSize, PickerCore::TextColor(buttonOptions, trigger));
                }
                else
                {
                    PickerCore::Placeholder(options._Placeholder, fontSize);
                }
                PickerCore::TrailingIcon(IconId::Clock, fontSize);
            }
            const ElementResult triggerResult = Button::End<Result>();

            const PickerCore::Toggle toggle = PickerCore::TakeToggle(triggerResult, &state->Core);
            if (toggle == PickerCore::Toggle::Opened) Open(state);
            if (IsOpen(state) && state->NeedsSeed)
            {
                const TimeOfDay now = Now();
                if (!state->Touched) state->Original = value;
                state->Pending = hasValue ? value : TimeOfDay{ now.Hour, (u8)(now.Minute - now.Minute % clock.MinuteStep) };
                state->NeedsSeed = false;
            }

            const bool closing = Overlay::IsClosing(&state->Core);
            const bool abandoned = closing && state->Touched;
            TimeOfDay chosen = value;
            bool changed = false;
            bool committed = false;
            if (PickerCore::TakeClear(triggerResult, options._Required, hasValue))
            {
                chosen = NoTime;
                changed = committed = true;
            }

            Overlay::FlyoutParams params = PickerCore::FlyoutParams(triggerResult, options._Anchor);
            params.MinWidth = SizePhysical((u32)max(0, params.AnchorRect.Right - params.AnchorRect.Left));
            const Element& flyout = PickerCore::BeginFlyout(id, &state->Core, params, size, Theme::Spacing::XS);
            Outcome outcome = {};
            if (Overlay::AcceptsContent(&state->Core)) outcome = BuildContent(state, clock, size, Chrome::ContentRadius(flyout));
            if (closing)
            {
                outcome = {};
                state->Touched = false;
            }

            if (state->Touched && state->Pending != chosen)
            {
                chosen = state->Pending;
                changed = true;
            }
            switch (PickerCore::ResolveEnding(&state->Core, abandoned ? PickerCore::Toggle::Closed : toggle, outcome.Commit, outcome.Cancel))
            {
            case PickerCore::Ending::Commit:
                if (state->Pending != value)
                {
                    chosen = state->Pending;
                    changed = true;
                }
                committed = true;
                state->Touched = false;
                Close(state);
                break;
            case PickerCore::Ending::Cancel:
            case PickerCore::Ending::Dismiss:
                chosen = state->Original;
                changed = chosen != value;
                state->Touched = false;
                Close(state);
                break;
            default: break;
            }
            Overlay::EndFlyout(&state->Core);

            return PickerCore::FinishResult<Result>(trigger, triggerResult, chosen, changed, committed, IsOpen(state), options._Status);
        }
    }

    Result Build(const SChar* id, State* state, TimeOfDay* value, const Options& options)
    {
        Result result = BuildImpl(id, state, value ? *value : TimeOfDay{}, options);
        if (value && result.Changed) *value = result.Value;
        return result;
    }

    Result Build(const SChar* id, State* state, TimeOfDay value, const Options& options) { return BuildImpl(id, state, value, options); }
}
