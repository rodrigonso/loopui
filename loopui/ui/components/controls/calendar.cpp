#include "loopui/pch.h"
#include "loopui/ui/components/controls/calendar.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text_internal.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/core/time.h"

namespace UI::Calendar
{
    namespace
    {
        constexpr i32 c_minYear = -32768;
        constexpr i32 c_maxYear = 32767;

        constexpr u8 c_daysInMonth[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

        const SChar* const c_monthNames[12] = {
            S("January"),
            S("February"),
            S("March"),
            S("April"),
            S("May"),
            S("June"),
            S("July"),
            S("August"),
            S("September"),
            S("October"),
            S("November"),
            S("December"),
        };

        const SChar* const c_weekdayShortNames[7] = { S("Su"), S("Mo"), S("Tu"), S("We"), S("Th"), S("Fr"), S("Sa") };

        i64 FloorDiv(i64 a, i64 b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0)) ? 1 : 0); }

        i64 FloorMod(i64 a, i64 b) { return a - FloorDiv(a, b) * b; }

        i64 DaysFromCivil(i64 year, i64 month, i64 day)
        {
            year -= month <= 2 ? 1 : 0;
            const i64 era = FloorDiv(year, 400);
            const i64 yearOfEra = year - era * 400;
            const i64 dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
            const i64 dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
            return era * 146097 + dayOfEra - 719468;
        }

        Date CivilFromDays(i64 days)
        {
            days += 719468;
            const i64 era = FloorDiv(days, 146097);
            const i64 dayOfEra = days - era * 146097;
            const i64 yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
            const i64 dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
            const i64 shiftedMonth = (5 * dayOfYear + 2) / 153;
            const i64 day = dayOfYear - (153 * shiftedMonth + 2) / 5 + 1;
            const i64 month = shiftedMonth < 10 ? shiftedMonth + 3 : shiftedMonth - 9;
            const i64 year = yearOfEra + era * 400 + (month <= 2 ? 1 : 0);
            return { (i16)year, (u8)month, (u8)day };
        }

        Date FirstDay() { return { (i16)c_minYear, 1, 1 }; }

        Date LastDay() { return { (i16)c_maxYear, 12, 31 }; }

        u32 AppendDigits(SChar* buffer, u32 at, u32 capacity, i32 value, u32 minDigits)
        {
            SChar digits[12];
            u32 count = 0;
            u32 magnitude = value < 0 ? (u32)(-(i64)value) : (u32)value;
            do
            {
                digits[count++] = (SChar)(u'0' + magnitude % 10);
                magnitude /= 10;
            } while (magnitude && count < 12);
            while (count < minDigits && count < 12) digits[count++] = u'0';
            if (value < 0 && at + 1 < capacity) buffer[at++] = u'-';
            while (count && at + 1 < capacity) buffer[at++] = digits[--count];
            return at;
        }

        u32 AppendText(SChar* buffer, u32 at, u32 capacity, const SChar* text)
        {
            while (*text && at + 1 < capacity) buffer[at++] = *text++;
            return at;
        }
    }

    bool IsLeapYear(i32 year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

    u8 DaysInMonth(i32 year, u8 month)
    {
        if (month < 1 || month > 12) return 0;
        return month == 2 && IsLeapYear(year) ? 29 : c_daysInMonth[month - 1];
    }

    bool IsValid(Date date) { return date.Month >= 1 && date.Month <= 12 && date.Day >= 1 && date.Day <= DaysInMonth(date.Year, date.Month); }

    Weekday DayOfWeek(Date date)
    {
        static constexpr i64 c_monthOffsets[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
        if (!IsValid(date)) return Weekday::Sunday;
        i64 year = date.Year - (date.Month < 3 ? 1 : 0);
        i64 sum = year + FloorDiv(year, 4) - FloorDiv(year, 100) + FloorDiv(year, 400) + c_monthOffsets[date.Month - 1] + date.Day;
        return (Weekday)FloorMod(sum, 7);
    }

    i32 Compare(Date a, Date b)
    {
        if (a.Year != b.Year) return a.Year < b.Year ? -1 : 1;
        if (a.Month != b.Month) return a.Month < b.Month ? -1 : 1;
        if (a.Day != b.Day) return a.Day < b.Day ? -1 : 1;
        return 0;
    }

    Date AddDays(Date date, i32 days)
    {
        if (!IsValid(date)) return date;
        const i64 target = DaysFromCivil(date.Year, date.Month, date.Day) + days;
        if (target < DaysFromCivil(c_minYear, 1, 1)) return FirstDay();
        if (target > DaysFromCivil(c_maxYear, 12, 31)) return LastDay();
        return CivilFromDays(target);
    }

    Date AddMonths(Date date, i32 months)
    {
        if (!IsValid(date)) return date;
        const i64 index = (i64)date.Year * 12 + (date.Month - 1) + months;
        const i64 year = FloorDiv(index, 12);
        if (year < c_minYear) return { (i16)c_minYear, 1, date.Day };
        if (year > c_maxYear) return { (i16)c_maxYear, 12, date.Day };
        const u8 month = (u8)(FloorMod(index, 12) + 1);
        const u8 last = DaysInMonth((i32)year, month);
        return { (i16)year, month, date.Day < last ? date.Day : last };
    }

    Date Today()
    {
        const Time::DateTime now = Time::GetLocalDateTime();
        return { (i16)now.Year, (u8)now.Month, (u8)now.Day };
    }

    const SChar* MonthName(u8 month) { return month >= 1 && month <= 12 ? c_monthNames[month - 1] : S(""); }

    const SChar* WeekdayShortName(Weekday day) { return (u8)day < 7 ? c_weekdayShortNames[(u8)day] : S(""); }

    u32 FormatDateIso(Date date, SChar* buffer, u32 capacity)
    {
        if (!buffer || capacity == 0) return 0;
        buffer[0] = 0;
        if (!IsValid(date)) return 0;
        u32 at = AppendDigits(buffer, 0, capacity, date.Year, 4);
        at = AppendText(buffer, at, capacity, S("-"));
        at = AppendDigits(buffer, at, capacity, date.Month, 2);
        at = AppendText(buffer, at, capacity, S("-"));
        at = AppendDigits(buffer, at, capacity, date.Day, 2);
        buffer[at] = 0;
        return at;
    }

    u32 FormatDateLong(Date date, SChar* buffer, u32 capacity)
    {
        if (!buffer || capacity == 0) return 0;
        buffer[0] = 0;
        if (!IsValid(date)) return 0;
        u32 at = AppendText(buffer, 0, capacity, MonthName(date.Month));
        at = AppendText(buffer, at, capacity, S(" "));
        at = AppendDigits(buffer, at, capacity, date.Day, 1);
        at = AppendText(buffer, at, capacity, S(", "));
        at = AppendDigits(buffer, at, capacity, date.Year, 1);
        buffer[at] = 0;
        return at;
    }

    bool IsComplete(DateRange range) { return IsValid(range.Start) && IsValid(range.End); }

    DateRange Normalize(DateRange range)
    {
        if (IsComplete(range) && Compare(range.Start, range.End) > 0)
        {
            const Date tmp = range.Start;
            range.Start = range.End;
            range.End = tmp;
        }
        return range;
    }

    bool ParseDateIso(const SChar* text, u32 length, Date* outDate)
    {
        if (!text || length != 10 || text[4] != u'-' || text[7] != u'-') return false;
        i32 parts[3] = {};
        const u32 starts[3] = { 0, 5, 8 };
        const u32 widths[3] = { 4, 2, 2 };
        for (u32 part = 0; part < 3; part++)
        {
            for (u32 i = 0; i < widths[part]; i++)
            {
                const SChar c = text[starts[part] + i];
                if (c < u'0' || c > u'9') return false;
                parts[part] = parts[part] * 10 + (c - u'0');
            }
        }
        const Date date = { (i16)parts[0], (u8)parts[1], (u8)parts[2] };
        if (!IsValid(date)) return false;
        if (outDate) *outDate = date;
        return true;
    }

    struct State
    {
        Date Month = {};
        Date Cursor = {};
        Date LastSelected = {};
        Date Hovered = {};
        u8 FocusRequested : 1 = false;
        u8 Keyed : 1 = false;
    };

    namespace
    {
        Date FirstOfMonth(Date date) { return { date.Year, date.Month, 1 }; }

        Date LastOfMonth(Date date) { return { date.Year, date.Month, DaysInMonth(date.Year, date.Month) }; }

        bool SameMonth(Date a, Date b) { return a.Year == b.Year && a.Month == b.Month; }

        struct Range
        {
            Date Min;
            Date Max;
        };

        bool BeforeMin(Date date, const Range& range) { return IsValid(range.Min) && Compare(date, range.Min) < 0; }

        bool AfterMax(Date date, const Range& range) { return IsValid(range.Max) && Compare(date, range.Max) > 0; }

        bool InRange(Date date, const Range& range) { return !BeforeMin(date, range) && !AfterMax(date, range); }

        Date ClampToRange(Date date, const Range& range)
        {
            if (BeforeMin(date, range)) return range.Min;
            if (AfterMax(date, range)) return range.Max;
            return date;
        }

        Json::Value CaptureDate(SArena* arena, Date date)
        {
            if (!IsValid(date)) return Json::MakeNull();
            SChar buffer[16];
            FormatDateIso(date, buffer, 16);
            return Json::MakeString(arena, buffer);
        }

        Json::Value CaptureMonth(SArena* arena, Date date)
        {
            if (!IsValid(date)) return Json::MakeNull();
            SChar buffer[16];
            const u32 length = FormatDateIso(date, buffer, 16);
            if (length >= 3) buffer[length - 3] = 0;
            return Json::MakeString(arena, buffer);
        }

        void ShowCursorMonth(State* state)
        {
            if (!SameMonth(state->Cursor, state->Month)) state->Month = FirstOfMonth(state->Cursor);
        }

        void MoveCursor(State* state, const Input::NavigateInfo& nav, Weekday firstDay, const Range& range)
        {
            if (!nav.Valid) return;
            const Date from = state->Cursor;
            Date to = from;
            switch (nav.DeltaUnit)
            {
            case Input::Unit::Char:
            case Input::Unit::Word: to = AddDays(from, nav.DeltaX + 7 * nav.DeltaY); break;
            case Input::Unit::Line:
            {
                const i32 column = (i32)FloorMod((i32)DayOfWeek(from) - (i32)firstDay, 7);
                if (nav.DeltaX < 0 || nav.DeltaY < 0) to = AddDays(from, -column);
                else if (nav.DeltaX > 0 || nav.DeltaY > 0) to = AddDays(from, 6 - column);
                break;
            }
            case Input::Unit::Page:
            {
                const i32 step = nav.DeltaY != 0 ? nav.DeltaY : nav.DeltaX;
                to = AddMonths(from, step * (nav.KeepMark ? 12 : 1));
                break;
            }
            case Input::Unit::Document:
                if (nav.DeltaX < 0 || nav.DeltaY < 0) to = FirstOfMonth(from);
                else if (nav.DeltaX > 0 || nav.DeltaY > 0) to = LastOfMonth(from);
                break;
            }
            to = ClampToRange(to, range);
            if (to == from) return;
            state->Cursor = to;
            ShowCursorMonth(state);
        }

        constexpr const SChar* c_dayNumbers[] = { S(""), S("1"), S("2"), S("3"), S("4"), S("5"), S("6"), S("7"), S("8"),
            S("9"), S("10"), S("11"), S("12"), S("13"), S("14"), S("15"), S("16"), S("17"), S("18"), S("19"), S("20"),
            S("21"), S("22"), S("23"), S("24"), S("25"), S("26"), S("27"), S("28"), S("29"), S("30"), S("31") };

        Physical::Size MeasureDayCell(LayoutNode* node, Constraints constraints)
        {
            return Internal::MeasureLabel(node, &AsElement(node)->DataAs<DayResult>().LabelText, constraints);
        }

        void RenderDayCell(Element* cell)
        {
            DefaultRenderBackground(cell);
            TextResult::Data& label = cell->DataAs<DayResult>().LabelText;
            const Physical::Rect content = cell->Geometry.ContentRect;
            const i32 cw = max(0, content.Right - content.Left), ch = max(0, content.Bottom - content.Top);
            const i32 w = min((i32)label.Metrics.LineBox.Width, cw), h = min((i32)label.Metrics.LineBox.Height, ch);
            const i32 x = content.Left + (cw - w) / 2, y = content.Top + (ch - h) / 2;
            Internal::DrawLabel(&label, { x, y, x + w, y + h });
        }

        constexpr u16 c_focusRingWidth = 3;

        void RenderGridForeground(Element* grid)
        {
            const GridResult::Data& data = grid->DataAs<GridResult>();
            const f32 focus = data.Keyed && grid->State.KeyboardFocus != KeyboardFocusState::None ? 1.0f : grid->State.SampleFocusT();
            if (focus <= 0.0f) return;
            const Date cursor = data.Cursor;
            for (Element* week = FirstChildOf(grid); week; week = NextSiblingOf(week))
            {
                for (Element* cell = FirstChildOf(week); cell; cell = NextSiblingOf(cell))
                {
                    if (!cell->Is<DayResult>() || cell->DataAs<DayResult>().Day != cursor) continue;
                    UI::DrawFocusRing(cell->Geometry.BorderRect, cell->Style.BorderRadius, focus, ToPhysical(c_focusRingWidth));
                    return;
                }
            }
        }

        void FollowSelection(State* state, Date selected, Date today, const Range& range)
        {
            if (!IsValid(state->Month))
            {
                state->Cursor = ClampToRange(IsValid(selected) ? selected : today, range);
                state->Month = FirstOfMonth(state->Cursor);
                state->LastSelected = selected;
            }
            else if (selected != state->LastSelected)
            {
                state->LastSelected = selected;
                if (IsValid(selected))
                {
                    state->Cursor = ClampToRange(selected, range);
                    state->Month = FirstOfMonth(state->Cursor);
                }
            }
            if (!IsValid(state->Cursor)) state->Cursor = state->Month;
        }

        void BuildHeader(State* state, const Range& range, ComponentSize size, u32 width, u16 fontSize, bool disabled, f32 childDisabledOpacity)
        {
            BeginContainer(S("__header"),
                ElementOptions{}.Row().AlignItems(AlignItems::Center).Width(SizePhysical(width)).Height(SizeFit()).Gap(Sp(Theme::Spacing::XXS)));

            SChar title[32];
            SStr_Format(title, S("%s %d"), MonthName(state->Month.Month), (i32)state->Month.Year);
            Text(S("__title"), SString_FromCStr(GetArena(), title),
                TextOptions{}
                    .Width(SizeFill())
                    .FlexGrow(1)
                    .Padding(Padding(0, Sp(Theme::Spacing::XS)))
                    .FontSize(fontSize)
                    .FontColor(Theme::GetColor(Theme::ColorToken::Text))
                    .Bold().TextWrap(TextWrap::NoWrap));

            const Date previousMonth = AddMonths(state->Month, -1);
            const Date nextMonth = AddMonths(state->Month, 1);
            const bool canGoBack = !disabled && Compare(previousMonth, state->Month) < 0 && !BeforeMin(LastOfMonth(previousMonth), range);
            const bool canGoForward = !disabled && !AfterMax(nextMonth, range) && Compare(nextMonth, state->Month) > 0;

            Button::Options stepper = Button::Options{}.Ghost().Size(size);
            Button::Options back = stepper;
            back.Disabled(!canGoBack).Opacity(canGoBack ? 1.0f : childDisabledOpacity);
            Button::Options forward = stepper;
            forward.Disabled(!canGoForward).Opacity(canGoForward ? 1.0f : childDisabledOpacity);
            if (Button::BuildIcon(S("__previous"), IconId::ChevronLeft, back).Activated() && canGoBack)
            {
                state->Month = FirstOfMonth(previousMonth);
                state->Cursor = ClampToRange(AddMonths(state->Cursor, -1), range);
            }
            if (Button::BuildIcon(S("__next"), IconId::ChevronRight, forward).Activated() && canGoForward)
            {
                state->Month = FirstOfMonth(nextMonth);
                state->Cursor = ClampToRange(AddMonths(state->Cursor, 1), range);
            }
            EndContainer();
        }

        void BuildWeekdays(Weekday firstDay, u16 cell, u16 cellGap)
        {
            BeginContainer(S("__weekdays"), ElementOptions{}.Row().Height(SizeFit()).Gap(cellGap));
            const u16 captionSize = Em(Theme::Type::Caption);
            for (u32 column = 0; column < 7; column++)
            {
                const Weekday day = (Weekday)(((u32)firstDay + column) % 7);
                Text(KeyedID(S("__weekday"), column), SString_FromCStr(GetArena(), WeekdayShortName(day)),
                    TextOptions{}
                        .Width(SizePixels(cell))
                        .TextAlign(Renderer::TextAlign::Center)
                        .FontSize(captionSize)
                        .FontColor(Theme::GetColor(Theme::ColorToken::TextSecondary)));
            }
            EndContainer();
        }

        DateRange ApplyPick(DateRange current, Date picked, bool rangeMode)
        {
            if (!rangeMode) return { picked, {} };
            if (!IsValid(current.Start) || IsValid(current.End)) return { picked, {} };
            return Normalize({ current.Start, picked });
        }

        ElementResult BuildCore(const SChar* id, State* state, DateRange value, bool rangeMode, const Options& options, DateRange* outRange,
            bool* outChanged, bool* outCancelled)
        {
            S_FAIL_IF(!id || !id[0]);
            S_FAIL_IF(!state);

            const ComponentSize size = EffectiveComponentSize(options._Size);
            const bool disabled = options.Behavior.Disabled.Or(false);
            const Range bounds = { options._Min, options._Max };
            const Date today = Today();
            DateRange initial = { IsValid(value.Start) ? value.Start : Date{},
                rangeMode && IsValid(value.End) ? value.End : Date{} };
            if (rangeMode) initial = Normalize(initial);
            FollowSelection(state, initial.Start, today, bounds);

            const u16 cell = Sp(DesignControlHeight(size));
            const u16 cellGap = Sp(Theme::Spacing::XS);
            const u16 cellRadius = CornerRadiusForHeight((f32)cell);
            const u16 fontSize = (u16)Theme::FontSize();
            const Color accent = Theme::GetColor(Theme::ColorToken::Accent);
            const Color spanBg = Theme::GetColor(Theme::ColorToken::Selection);

            ElementOptions rootDefaults = ElementOptions{}.Column().Gap(Sp(Theme::Spacing::S)).Width(SizeFit()).Height(SizeFit());
            ElementOptions rootOptions = options.WithDefaults(rootDefaults);
            rootOptions.Layout.Direction = FlexDirection::Column;
            Element& root = BeginContainer<Result>(id, rootOptions);

            const f32 childDisabledOpacity = disabled ? 1.0f : Theme::DisabledOpacity;

            BuildHeader(state, bounds, size, 7u * ToPhysical(cell) + 6u * ToPhysical(cellGap), fontSize, disabled, childDisabledOpacity);
            BuildWeekdays(options._FirstDayOfWeek, cell, cellGap);

            ElementOptions gridOptions =
                ElementOptions{}.Column().Gap(cellGap).SuppressKeyboardFocusRing().RenderForeground(RenderGridForeground);
            if (!disabled) gridOptions.KeyboardActivatable();
            Element& grid = BeginContainer<GridResult>(S("__grid"), gridOptions);

            if (state->FocusRequested && !disabled)
            {
                SetKeyboardFocus(grid.ID);
                state->Keyed = false;
            }
            state->FocusRequested = false;

            DateRange updated = initial;
            bool pickedAny = false;
            const bool gridFocused = !disabled && grid.State.IsKeyboardActive() && GetKeyboardFocus().TargetID == grid.ID;
            if (!gridFocused) state->Keyed = false;
            if (gridFocused)
            {
                ConsumeKeys(&grid, [&](const KeyboardOp& op) {
                    if (op.Kind == KeyboardOpKind::Navigate)
                    {
                        MoveCursor(state, op.Navigate, options._FirstDayOfWeek, bounds);
                        state->Keyed = true;
                        return true;
                    }
                    const bool pick = op.Kind == KeyboardOpKind::Submit || op.Kind == KeyboardOpKind::Space;
                    if (!pick || !InRange(state->Cursor, bounds)) return false;
                    updated = ApplyPick(updated, state->Cursor, rangeMode);
                    pickedAny = true;
                    return true;
                });
            }

            DateRange span = {};
            if (rangeMode && IsValid(updated.Start))
            {
                if (IsValid(updated.End)) span = updated;
                else if (IsValid(state->Hovered) && InRange(state->Hovered, bounds)) span = Normalize({ updated.Start, state->Hovered });
            }

            const Date first = state->Month;
            const i32 leading = (i32)FloorMod((i32)DayOfWeek(first) - (i32)options._FirstDayOfWeek, 7);
            Date day = AddDays(first, -leading);
            Date clicked = {};
            Date hovered = {};
            for (u32 week = 0; week < 6; week++)
            {
                BeginContainer(KeyedID(S("__week"), week), ElementOptions{}.Row().Height(SizeFit()).Gap(cellGap));
                for (u32 column = 0; column < 7; column++, day = AddDays(day, 1))
                {
                    const bool outside = !SameMonth(day, first);
                    const bool enabled = !disabled && InRange(day, bounds);
                    const bool isEndpoint = (IsValid(updated.Start) && day == updated.Start)
                                            || (rangeMode && IsValid(updated.End) && day == updated.End);
                    const bool inSpan = rangeMode && IsComplete(span) && Compare(day, span.Start) >= 0 && Compare(day, span.End) <= 0;
                    const bool isToday = day == today;

                    Color textColor = Theme::GetColor(outside ? Theme::ColorToken::TextMuted : Theme::ColorToken::Text);
                    ElementOptions cellOptions = ElementOptions{}
                                                     .Width(SizePixels(cell))
                                                     .Height(SizePixels(cell))
                                                     .BorderRadius(BorderRadius(cellRadius))
                                                     .Border(ControlBorder())
                                                     .AlignItems(AlignItems::Center)
                                                     .JustifyContent(JustifyContent::Center)
                                                     .Clickable();
                    if (enabled)
                    {
                        cellOptions.Hoverable().SetCursor(Cursor::Hand);
                    }
                    else
                    {
                        cellOptions.Disabled().Opacity(childDisabledOpacity);
                    }
                    if (isEndpoint)
                    {
                        cellOptions.BackgroundColor(accent).Selected();
                        textColor = Chrome::ContentOn(accent);
                    }
                    else if (inSpan)
                    {
                        cellOptions.BackgroundColor(spanBg);
                    }
                    if (isToday) cellOptions.BorderColor(accent);

                    const u32 dayNumber = day.Day < 32 ? (u32)day.Day : 0u;
                    const u32 labelLength = dayNumber >= 10 ? 2u : dayNumber > 0 ? 1u : 0u;
                    const SString label = SString_Make(GetArena(), labelLength + 1, c_dayNumbers[dayNumber], labelLength);

                    u64 key = (u64)(i64)day.Year * 10000 + (u64)day.Month * 100 + day.Day;
                    Element& cellElement = BeginContainer<DayResult>(KeyedID(id, key), cellOptions);
                    DayResult::Data& cellData = cellElement.DataAs<DayResult>();
                    cellData.Label = label;
                    cellData.Day = day;
                    cellData.Selected = isEndpoint;
                    cellData.InRange = inSpan;
                    cellData.Today = isToday;
                    cellData.Outside = outside;
                    ElementText labelText = {};
                    labelText.FontSize = fontSize;
                    labelText.FontColor = textColor;
                    labelText.Alignment = Renderer::TextAlign::Center;
                    if (Internal::PrepareLabel(&cellData.LabelText, label, labelText))
                    {
                        cellElement.Style.RenderBackground = RenderDayCell;
                        cellElement.Measure = MeasureDayCell;
                        cellElement.ContentMinHeightIsNatural = 1;
                    }
                    else
                    {
                        cellData.LabelText = {};
                        TextOptions labelOptions;
                        labelOptions.Text = labelText;
                        labelOptions.Text.Wrapping = labelOptions.Text.Wrapping.Or(TextWrap::NoWrap);
                        Text(S("__label"), label, labelOptions);
                    }
                    const ElementResult cellResult = EndContainer();
                    if (enabled)
                    {
                        if (cellResult.Hovering()) hovered = day;
                        if (cellResult.Activated()) clicked = day;
                    }
                }
                EndContainer();
            }
            state->Hovered = hovered;

            if (IsValid(clicked))
            {
                updated = ApplyPick(updated, clicked, rangeMode);
                pickedAny = true;
                state->Cursor = clicked;
                state->Keyed = false;
                ShowCursorMonth(state);
                UI::RequestNextFrame(UI::FrameReason::Input);
            }

            grid.DataAs<GridResult>() = { state->Month, state->Cursor, (bool)state->Keyed };
            const ElementResult gridResult = EndContainer();

            const bool changed = pickedAny && updated != initial;
            const DateRange chosen = changed ? updated : initial;
            if (changed) state->LastSelected = chosen.Start;

            root.DataAs<Result>() = { state->Month, chosen.Start, chosen.End, bounds.Min, bounds.Max };
            const ElementResult rootResult = EndContainer();

            *outRange = chosen;
            *outChanged = changed;
            const auto cancel = [](const KeyboardOp& op) { return op.Kind == KeyboardOpKind::Cancel; };
            *outCancelled = ConsumeKeys(rootResult, cancel) || ConsumeKeys(gridResult, cancel);
            return rootResult;
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, S("month"), CaptureMonth(arena, data.Month));
        Json::ObjectSet(arena, &value, S("selected"), CaptureDate(arena, data.Selected));
        Json::ObjectSet(arena, &value, S("selectedEnd"), CaptureDate(arena, data.SelectedEnd));
        Json::ObjectSet(arena, &value, S("min"), CaptureDate(arena, data.Min));
        Json::ObjectSet(arena, &value, S("max"), CaptureDate(arena, data.Max));
        return value;
    }

    Json::Value DayResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("date"), CaptureDate(arena, data.Day));
        Json::ObjectSet(arena, &value, S("selected"), Json::MakeBool(data.Selected));
        Json::ObjectSet(arena, &value, S("inRange"), Json::MakeBool(data.InRange));
        Json::ObjectSet(arena, &value, S("today"), Json::MakeBool(data.Today));
        Json::ObjectSet(arena, &value, S("outside"), Json::MakeBool(data.Outside));
        return value;
    }

    Json::Value GridResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 2);
        Json::ObjectSet(arena, &value, S("month"), CaptureMonth(arena, data.Month));
        Json::ObjectSet(arena, &value, S("cursor"), CaptureDate(arena, data.Cursor));
        return value;
    }

    namespace
    {
        UI::Internal::StatePool<State> g_statePool("UI::Calendar::State");
    }

    State* MakeState() { return g_statePool.Alloc(); }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    Date Cursor(const State* state) { return state ? state->Cursor : Date{}; }

    void SetCursor(State* state, Date date)
    {
        if (!state || !IsValid(date)) return;
        state->Cursor = date;
        state->Month = FirstOfMonth(date);
    }

    Date DisplayedMonth(const State* state) { return state ? state->Month : Date{}; }

    void RequestFocus(State* state)
    {
        if (state) state->FocusRequested = true;
    }

    Result Build(const SChar* id, State* state, Date selected, const Options& options)
    {
        DateRange chosen = {};
        bool changed = false;
        bool cancelled = false;
        const ElementResult rootResult = BuildCore(id, state, { selected, {} }, false, options, &chosen, &changed, &cancelled);
        Result result = MakeResult<Result>(rootResult);
        result.Selected = chosen.Start;
        result.Changed = changed;
        result.Cancelled = cancelled;
        return result;
    }

    Result Build(const SChar* id, State* state, Date* selected, const Options& options)
    {
        Result result = Build(id, state, selected ? *selected : Date{}, options);
        if (selected && result.Changed) *selected = result.Selected;
        return result;
    }

    RangeResult BuildRange(const SChar* id, State* state, DateRange selected, const Options& options)
    {
        DateRange chosen = {};
        bool changed = false;
        bool cancelled = false;
        const ElementResult rootResult = BuildCore(id, state, selected, true, options, &chosen, &changed, &cancelled);
        RangeResult result = {};
        static_cast<ElementResult&>(result) = rootResult;
        result.Range = chosen;
        result.Changed = changed;
        result.Complete = IsComplete(chosen);
        result.Cancelled = cancelled;
        return result;
    }

    RangeResult BuildRange(const SChar* id, State* state, DateRange* selected, const Options& options)
    {
        RangeResult result = BuildRange(id, state, selected ? *selected : DateRange{}, options);
        if (selected && result.Changed) *selected = result.Range;
        return result;
    }
}
