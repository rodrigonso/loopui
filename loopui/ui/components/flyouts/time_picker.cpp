#include "loopui/pch.h"
#include "loopui/ui/components/flyouts/time_picker.h"
#include "loopui/ui/components/flyouts/picker_field.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"

namespace UI
{
    bool IsValid(TimeOfDay time) { return time.Hour < 24 && time.Minute < 60; }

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
}

namespace UI::TimePicker
{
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
        // An odd count, so the picked row can sit in the middle with as many either side.
        constexpr u32 c_visibleRows = 7;
        // Wide enough for "00" or "PM" with room either side.
        constexpr f32 c_columnWidthEm = 3.5f;
        // Wide enough for "12:30 PM" with the icon.
        constexpr f32 c_defaultWidthEm = 9.0f;

        u8 ValidStep(u8 step) { return step >= 1 && step <= 60 && 60 % step == 0 ? step : 1; }
    } // namespace

    struct State
    {
        FlyoutCore::State* Core = nullptr;
        TimeOfDay Pending = {};
        bool Reveal[c_columnCount] = {};
        i8 FocusColumn = -1; // the column to give keyboard focus on the next build
        u8 NeedsSeed : 1 = false;
        u8 Keyed : 1 = false;
    };

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        SChar buffer[8];
        FormatTime24(data.Value, buffer, 8);
        Json::ObjectSet(arena, &value, S("value"), Json::MakeString(arena, buffer));
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        return value;
    }

    Json::Value ColumnResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 1);
        Json::ObjectSet(arena, &value, S("value"), CaptureString(arena, data.Value));
        return value;
    }

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->Core = FlyoutCore::MakeState(arena);
        state->FocusColumn = -1;
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        FlyoutCore::ReleaseState(state->Core);
    }

    bool IsOpen(const State* state) { return state && FlyoutCore::IsOpen(state->Core); }

    void Open(State* state)
    {
        if (!state || IsOpen(state)) return;
        FlyoutCore::Open(state->Core);
        state->NeedsSeed = true;
        state->Keyed = false;
        state->FocusColumn = 0;
        for (u32 column = 0; column < c_columnCount; column++) state->Reveal[column] = true;
    }

    void Close(State* state)
    {
        if (!state) return;
        FlyoutCore::Close(state->Core);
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

        // The row holding the time, or -1 for a minute between steps.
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

        // The number a row shows, which also keys its id: "__hour:14", "__minute:30".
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

        // The row one key press away. Up and down wrap, as a clock face does; the page and
        // end keys stop at the ends.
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
                // From between two steps, down lands on the next one and up on the one before.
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

        // What the keys and buttons in the flyout asked for.
        struct Outcome
        {
            bool Commit = false;
            bool Cancel = false;
            i32 FocusNeighbour = 0; // from a column: -1 or +1, the left or right arrow asked for the next column
        };

        // The framework's ring, but also shown once the arrow keys are used in a flyout opened
        // with the pointer, which leaves the window in pointer mode and would hide which column
        // the arrows step.
        void RenderColumnForeground(Element* column)
        {
            DefaultRenderForeground(column);
            const bool keyed = column->DataAs<ColumnResult>().Keyed && column->State.KeyboardFocus != KeyboardFocusState::None;
            Chrome::DrawFocusRing(column->Geometry.BorderRect, column->Style.BorderRadius, keyed ? 1.0f : column->State.FocusT);
        }

        // Enter commits, up and down step the column's row, and left and right ask for the
        // column beside it.
        Outcome HandleColumnKeys(State* state, const Element& element, Column column, const Clock& clock)
        {
            Outcome outcome = {};
            if (!element.State.IsKeyboardActive() || GetKeyboardFocus().TargetID != element.ID) return outcome;
            for (Event* event = nullptr; NextEvent(&event);)
            {
                if (event->Kind != EventKind::Action || event->ActionScope != Input::ActionScope::ActiveElement) continue;
                if (event->Semantics.Kind == Input::Semantic::Accept)
                {
                    outcome.Commit = true;
                    ConsumeEvent(event);
                }
                else if (event->Semantics.Kind == Input::Semantic::Navigate)
                {
                    const Input::NavigateInfo nav = NavigateFromEvent(*event);
                    ConsumeEvent(event);
                    if (!nav.Valid) continue;
                    state->Keyed = true;
                    if (nav.DeltaUnit == Input::Unit::Char && nav.DeltaY == 0 && nav.DeltaX != 0)
                    {
                        outcome.FocusNeighbour = nav.DeltaX;
                        continue;
                    }
                    const i32 row = SteppedRow(nav, column, state->Pending, clock);
                    if (row >= 0)
                    {
                        state->Pending = WithRow(column, row, state->Pending, clock);
                        state->Reveal[(u32)column] = true;
                    }
                }
            }
            return outcome;
        }

        Outcome BuildColumn(State* state, Column column, const Clock& clock, ComponentSize size)
        {
            const u16 rowHeight = Sp(DesignControlHeight(size));
            const u16 rowGap = Sp(Theme::Spacing::XXS);
            const u16 inset = Sp(Theme::Spacing::XXS);
            const u32 count = RowCount(column, clock);
            const u32 visible = min(count, c_visibleRows);
            const u16 height = (u16)(visible * rowHeight + (visible - 1) * rowGap + 2 * inset);
            const u16 radius = ControlCornerRadius(size);

            Element& element = BeginContainer<ColumnResult>(ColumnID(column),
                ElementOptions{}
                    .Column()
                    .Width(SizeFill())
                    .FlexGrow(1)
                    .MinWidth(SizePixels(Em(c_columnWidthEm)))
                    .Height(SizePixels(height))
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
                SetKeyboardFocus(element.ID, KeyboardFocusState::Active);
                state->FocusColumn = -1;
            }

            Outcome outcome = HandleColumnKeys(state, element, column, clock);

            // Centres the picked row once the column has been laid out, which a column that has
            // just opened has not.
            if (state->Reveal[(u32)column])
            {
                const i32 viewHeight = element.Geometry.BorderRect.Bottom - element.Geometry.BorderRect.Top;
                if (viewHeight > 0)
                {
                    const i32 row = RowOf(column, state->Pending, clock);
                    const i32 centre = (i32)inset + (row < 0 ? 0 : row) * (i32)(rowHeight + rowGap) + rowHeight / 2;
                    ScrollTo(element.ID, { .TranslateY = centre - viewHeight / 2 });
                    state->Reveal[(u32)column] = false;
                }
                else
                {
                    Runtime::RequestNextFrame(Runtime::FrameReason::Layout);
                }
            }

            const Color accent = Theme::GetColor(Theme::ColorToken::Accent);
            const i32 picked = RowOf(column, state->Pending, clock);
            const u16 fontSize = (u16)Theme::FontSize();
            const u16 rowRadius = min(SquareCornerRadius((f32)rowHeight), radius);
            SString pickedLabel = {};
            i32 clicked = -1;
            for (u32 row = 0; row < count; row++)
            {
                const bool selected = (i32)row == picked;
                const SString label = RowLabel(column, row, clock);
                if (selected) pickedLabel = label;
                ElementOptions rowOptions = ElementOptions{}
                                                .Width(SizeFill())
                                                .Height(SizePixels(rowHeight))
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
                // The rows before the click were already built with the old pick.
                Runtime::RequestNextFrame(Runtime::FrameReason::Input);
            }

            element.DataAs<ColumnResult>() = { pickedLabel, (bool)state->Keyed };
            outcome.Cancel = EndContainer().Cancelled;
            return outcome;
        }

        // The flyout's columns, and the buttons under them.
        Outcome BuildContent(State* state, const Clock& clock, ComponentSize size)
        {
            Outcome outcome = {};
            BeginContainer(S("__content"), ElementOptions{}.Column().Gap(Sp(Theme::Spacing::S)));
            {
                BeginContainer(S("__columns"), ElementOptions{}.Row().Width(SizeFill()).Height(SizeFit()).AlignItems(AlignItems::Center).Gap(Sp(Theme::Spacing::XS)));
                const u32 columns = clock.Use12Hour ? 3 : 2;
                i32 focusTarget = -1;
                for (u32 column = 0; column < columns; column++)
                {
                    const Outcome built = BuildColumn(state, (Column)column, clock, size);
                    outcome.Commit |= built.Commit;
                    outcome.Cancel |= built.Cancel;
                    if (built.FocusNeighbour) focusTarget = (i32)column + built.FocusNeighbour;
                }
                if (focusTarget >= 0 && focusTarget < (i32)columns)
                {
                    state->FocusColumn = (i8)focusTarget;
                    Runtime::RequestNextFrame(Runtime::FrameReason::Input);
                }
                EndContainer();

                // Dismiss and accept, as icons so that they fit under two narrow columns.
                BeginContainer(S("__actions"), ElementOptions{}.Row().Width(SizeFill()).Height(SizeFit()).Gap(Sp(Theme::Spacing::XS)));
                const ButtonOptions action = ButtonOptions{}.Size(size).Width(SizeFill()).FlexGrow(1);
                if (IconButton(S("__cancel"), IconId::Close, ButtonOptions(action).Secondary()).Activated()) outcome.Cancel = true;
                if (IconButton(S("__ok"), IconId::Checkmark, ButtonOptions(action).Primary()).Activated()) outcome.Commit = true;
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
            const bool disabled = options.Behavior.Disabled.Or(false);
            const Clock clock = { (bool)options._Use12Hour, ValidStep(options._MinuteStep) };
            if (disabled) Close(state);
            if (!IsValid(value)) value = {};

            const ButtonOptions buttonOptions = PickerField::TriggerOptions(options, size, options._Style, SizePixels(Em(c_defaultWidthEm)));
            Element& trigger = BeginButton<Result>(id, buttonOptions);
            {
                const u16 fontSize = PickerField::FontSize(buttonOptions);
                SChar formatted[16];
                if (clock.Use12Hour) FormatTime12(value, formatted, 16);
                else FormatTime24(value, formatted, 16);
                PickerField::Label(SString_FromCStr(GetArena(), formatted), fontSize, PickerField::TextColor(buttonOptions, trigger));
                PickerField::TrailingIcon(IconId::Clock, fontSize);
            }
            const ElementResult triggerResult = EndButton();

            if (triggerResult.Activated() && !disabled)
            {
                if (IsOpen(state)) Close(state);
                else Open(state);
            }
            if (IsOpen(state) && state->NeedsSeed)
            {
                state->Pending = value;
                state->NeedsSeed = false;
            }

            FlyoutCore::Params params = PickerField::FlyoutParams(triggerResult, options._Anchor);
            params.MinWidth = (u16)max(0, params.AnchorRect.Right - params.AnchorRect.Left);
            PickerField::BeginFlyout(id, state->Core, params, size, Theme::Spacing::S);
            Outcome outcome = {};
            if (FlyoutCore::AcceptsContent(state->Core)) outcome = BuildContent(state, clock, size);

            TimeOfDay chosen = value;
            bool changed = false;
            if (outcome.Commit)
            {
                if (state->Pending != value)
                {
                    chosen = state->Pending;
                    changed = true;
                }
                Close(state);
            }
            else if (outcome.Cancel)
            {
                Close(state);
            }
            FlyoutCore::EndBuild(state->Core);

            return PickerField::FinishResult<Result>(trigger, triggerResult, chosen, changed, IsOpen(state));
        }
    } // namespace

    Result Build(const SChar* id, State* state, TimeOfDay* value, const Options& options)
    {
        Result result = BuildImpl(id, state, value ? *value : TimeOfDay{}, options);
        if (value && result.Changed) *value = result.Value;
        return result;
    }

    Result Build(const SChar* id, State* state, TimeOfDay value, const Options& options) { return BuildImpl(id, state, value, options); }
}
