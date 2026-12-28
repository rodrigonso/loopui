#include "loopui/pch.h"
#include "loopui/ui/components/composites/fields/number_field.h"
#include "loopui/ui/components/controls/text_input_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/primitives/icon.h"

namespace UI::NumberField
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 7);
        Json::ObjectSet(arena, &value, S("value"), Json::MakeNumber(data.Value));
        Json::ObjectSet(arena, &value, S("min"), data.HasMin ? Json::MakeNumber(data.Min) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("max"), data.HasMax ? Json::MakeNumber(data.Max) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("step"), Json::MakeNumber(data.Step));
        Json::ObjectSet(arena, &value, S("decimals"), Json::MakeNumber(data.Decimals));
        Json::ObjectSet(arena, &value, S("editing"), Json::MakeBool(data.Editing));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        return value;
    }

    struct State
    {
        TextInput::State* Field = nullptr;
        f64 Shown = 0.0;
        u8 ShownDecimals = 0;
        u8 HasShown : 1 = false;
        u8 Dirty : 1 = false;

        struct BuildFrame
        {
            Element* Root = nullptr;
            f64 Value = 0.0;
            f64 Min = 0.0;
            f64 Max = 0.0;
            f64 Step = 1.0;
            f64 PageStep = 10.0;
            f64 WheelDelta = 0.0;
            Padding StepperPadding = {};
            u16 FontSize = 0;
            u8 Decimals = 0;
            ValidationState Status = ValidationState::None;
            u8 HasMin : 1 = false;
            u8 HasMax : 1 = false;
            u8 Disabled : 1 = false;
            u8 WasFocused : 1 = false;
        };
        BuildFrame* Frame = nullptr;
    };

    namespace
    {
        void DestroyState(State* state) { TextInput::ReleaseState(state->Field); }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::NumberField::State");
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->Field = TextInput::MakeState(32);
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    bool IsFocused(const State* state) { return state && TextInput::IsFocused(state->Field); }

    namespace
    {
        constexpr f64 c_limit = 1e15;
        constexpr u8 c_maxDecimals = 6;
        constexpr u16 c_defaultWidthDesign = 140;
        constexpr ComponentSize c_stepperSize = ComponentSize::Small;

        f64 Pow10(u8 n)
        {
            f64 result = 1.0;
            while (n--) result *= 10.0;
            return result;
        }

        u8 StepDecimals(f64 step)
        {
            u8 digits = 0;
            f64 scaled = step;
            while (digits < c_maxDecimals && fabs(scaled - round(scaled)) > 1e-9 * (scaled > 1.0 ? scaled : 1.0))
            {
                scaled *= 10.0;
                ++digits;
            }
            return digits;
        }

        f64 SanitizeValue(f64 value, f64 lo, f64 hi)
        {
            if (!isfinite(value))
            {
                if (isnan(value)) return (lo <= 0.0 && hi >= 0.0) ? 0.0 : lo;
                return value < 0.0 ? lo : hi;
            }
            if (value < -c_limit) return -c_limit;
            if (value > c_limit) return c_limit;
            return value + 0.0;
        }

        f64 Normalize(f64 value, f64 lo, f64 hi, u8 decimals)
        {
            if (!isfinite(value)) return SanitizeValue(value, lo, hi);
            const f64 scale = Pow10(decimals);
            if (value > -c_limit && value < c_limit) value = round(value * scale) / scale;
            if (value < lo) value = lo;
            if (value > hi) value = hi;
            return value + 0.0;
        }

        bool IsSpace(SChar c) { return c == u' ' || c == u'\t' || c == (SChar)0x00A0; }

        bool Parse(SString text, f64* out)
        {
            if (SString_IsEmpty(text)) return false;
            const SChar* s = text.Data->Base;
            u32 end = text.Data->Length;
            u32 i = 0;
            while (i < end && IsSpace(s[i])) ++i;
            while (end > i && IsSpace(s[end - 1])) --end;

            bool negative = false;
            if (i < end && (s[i] == u'-' || s[i] == u'+' || s[i] == (SChar)0x2212)) negative = s[i++] != u'+';

            f64 whole = 0.0;
            f64 fraction = 0.0;
            f64 scale = 1.0;
            bool point = false;
            u32 digits = 0;
            for (; i < end; ++i)
            {
                const SChar c = s[i];
                if (c == u'.' && !point)
                {
                    point = true;
                    continue;
                }
                if (c < u'0' || c > u'9') return false;
                ++digits;
                if (!point) whole = whole * 10.0 + (f64)(c - u'0');
                else if (scale < 1e17)
                {
                    fraction = fraction * 10.0 + (f64)(c - u'0');
                    scale *= 10.0;
                }
            }
            if (!digits) return false;
            const f64 value = whole + fraction / scale;
            if (!isfinite(value)) return false;
            *out = negative ? -value : value;
            return true;
        }

        void ShowValue(State* state, f64 value, u8 decimals)
        {
            const f64 clamped = SanitizeValue(value, -c_limit, c_limit);
            SChar format[8];
            SStr_Format(format, S("%%.%uf"), (u32)decimals);
            SChar text[48];
            const u32 length = SStr_Format(text, 48, format, clamped);
            TextInput::SetText(state->Field, text, length);
            state->Shown = clamped;
            state->ShownDecimals = decimals;
            state->HasShown = true;
        }

        Button::Options StepperOptions(Padding padding, u16 fontSize, bool enabled, bool fieldDisabled)
        {
            Button::Options options = Button::Options{}
                                        .Ghost()
                                        .Size(c_stepperSize)
                                        .FontSize(fontSize)
                                        .Padding(padding)
                                        .FlexShrink(0)
                                        .KeyboardFocusable(false)
                                        .SuppressKeyboardFocusRing();
            options.Behavior.Disabled = !enabled;
            if (fieldDisabled) options.Style.Opacity = 1.0f;
            return options;
        }
    }

    Element& Begin(const SChar* id, State* state, f64 value, const Options& options)
    {
        S_FAIL_IF(!id);
        S_FAIL_IF(!state);

        const ComponentSize size = EffectiveComponentSize(options._Size);
        const u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        const f64 lo = options._Min.Set && isfinite(options._Min.Value) ? fmax(-c_limit, fmin(options._Min.Value, c_limit)) : -c_limit;
        f64 hi = options._Max.Set && isfinite(options._Max.Value) ? fmax(-c_limit, fmin(options._Max.Value, c_limit)) : c_limit;
        if (hi < lo) hi = lo;
        const f64 step = isfinite(options._Step) && options._Step > 0.0 && options._Step <= c_limit ? options._Step : 1.0;
        const f64 pageStep = isfinite(options._PageStep) && options._PageStep > 0.0 && options._PageStep <= c_limit ? options._PageStep : step * 10.0;
        const u8 decimals = (u8)max(min((u32)options._Decimals, (u32)c_maxDecimals), (u32)StepDecimals(step));
        const bool disabled = options.Behavior.Disabled.Or(false);
        const f64 safeValue = SanitizeValue(value, lo, hi);

        if (!state->Dirty && (!state->HasShown || safeValue != state->Shown || decimals != state->ShownDecimals))
        {
            ShowValue(state, safeValue, decimals);
            if (TextInput::IsFocused(state->Field)) TextInput::RequestFocus(state->Field, false);
        }

        const AffixFit fit = FitAffixButton(IconId::Add, fontSize, size, c_stepperSize);
        Padding fieldPadding = ComponentPadding(size);
        fieldPadding.Top = fieldPadding.Right = fieldPadding.Bottom = fit.Field;

        State::BuildFrame& frame = *SArena_Push<State::BuildFrame>(GetArena());
        state->Frame = &frame;
        frame.Value = safeValue;
        frame.Min = lo;
        frame.Max = hi;
        frame.Step = step;
        frame.PageStep = pageStep;
        frame.StepperPadding = Padding(fit.Button);
        frame.FontSize = fontSize;
        frame.Decimals = decimals;
        frame.Status = options._Status;
        frame.HasMin = options._Min.Set;
        frame.HasMax = options._Max.Set;
        frame.WasFocused = TextInput::IsFocused(state->Field);

        ElementOptions defaults = ElementOptions{}.Width(SizePixels(Sp(c_defaultWidthDesign))).Height(SizeFit());
        ElementOptions rootOpts = options.WithDefaults(defaults);
        const auto focus = UI::Internal::TakeFocusOptions(rootOpts.Behavior);
        if (!disabled && frame.WasFocused)
        {
            rootOpts.Overflow(Overflow::Scroll).HideScrollbar();
        }
        frame.Root = &MakeElement<Result>(id, rootOpts);
        frame.Disabled = frame.Root->Behavior.Disabled;
        BeginParent(frame.Root);

        if (!frame.Disabled && frame.WasFocused)
        {
            ReportScrollEnds(frame.Root, false, false, false, false);
            ConsumeScrollEvents(frame.Root->ID, ScrollAxes::Vertical, [&](const Event& evt, WheelDelta wheel)
            {
                if (wheel.Y == 0.0f) return;
                const f64 magnitude = (evt.Modifiers & ::Input::Modifier::Shift) ? pageStep : step;
                frame.WheelDelta += wheel.Y < 0.0f ? magnitude : -magnitude;
            });
        }

        TextInput::Options fieldOptions = TextInput::Options{}
                                              .Placeholder(options._Placeholder)
                                              .Prefix(options._Prefix)
                                              .Suffix(options._Suffix)
                                              .Status(options._Status)
                                              .Size(size)
                                              .Width(SizeFill())
                                              .MinWidth(SizePixels(0))
                                              .Padding(fieldPadding);
        fieldOptions.Text = options.Text;
        fieldOptions.Behavior = focus;
        fieldOptions.Behavior.Disabled = disabled;
        if (disabled) fieldOptions.Style.Opacity = 1.0f;
        return TextInput::Begin(S("__field"), state->Field, fieldOptions);
    }

    Element& BeginLeading(State* state) { S_FAIL_IF(!state); return TextInput::BeginLeading(state->Field); }
    void EndLeading(State* state) { S_FAIL_IF(!state); TextInput::EndLeading(state->Field); }
    Element& BeginTrailing(State* state) { S_FAIL_IF(!state); return TextInput::BeginTrailing(state->Field); }
    void EndTrailing(State* state) { S_FAIL_IF(!state); TextInput::EndTrailing(state->Field); }

    Result End(State* state)
    {
        S_FAIL_IF(!state || !state->Frame || !state->Frame->Root);
        const State::BuildFrame& frame = *state->Frame;
        const f64 value = frame.Value;
        const f64 lo = frame.Min;
        const f64 hi = frame.Max;
        const f64 step = frame.Step;
        const u8 decimals = frame.Decimals;
        const bool disabled = frame.Disabled;
        const Padding stepperPadding = frame.StepperPadding;
        const u16 fontSize = frame.FontSize;

        bool decrement = false;
        bool increment = false;
        TextInput::FinishContent(state->Field);
        BeginContainer(S("__steppers"), ElementOptions{}
                                            .Row()
                                            .Width(SizeFit())
                                            .Height(SizeFit())
                                            .Gap(Sp(Theme::Spacing::XXS))
                                            .FlexShrink(0)
                                            .AlignItems(AlignItems::Center)
                                            .AlignSelf(AlignSelf::Center));
        {
            decrement = Button::BuildIcon(S("__decrement"), IconId::Remove, StepperOptions(stepperPadding, fontSize, !disabled && value > lo, disabled)).Activated();
            increment = Button::BuildIcon(S("__increment"), IconId::Add, StepperOptions(stepperPadding, fontSize, !disabled && value < hi, disabled)).Activated();
        }
        EndContainer();
        const TextInput::Result field = TextInput::End(state->Field);
        Element& root = *frame.Root;
        state->Frame = nullptr;
        EndParent();
        const ElementResult base = ResultFromElement(&root);

        if (field.Changed) state->Dirty = true;

        f64 delta = frame.WheelDelta;
        if (decrement) delta -= step;
        if (increment) delta += step;

        f64 next = value;
        auto commitText = [&]()
        {
            if (!state->Dirty) return;
            f64 typed = 0.0;
            if (Parse(TextInput::Text(state->Field), &typed)) next = Normalize(typed, lo, hi, decimals);
            state->Dirty = false;
            state->HasShown = false;
            UI::RequestNextFrame(UI::FrameReason::Input);
        };
        const bool blurred = frame.WasFocused && !TextInput::IsFocused(state->Field);
        if (field.Submitted || blurred || delta != 0.0) commitText();
        if (delta != 0.0) next = Normalize(next + delta, lo, hi, decimals);
        if (!disabled)
        {
            ConsumeKeys(field, [&](const KeyboardOp& op) {
                if (op.Kind != KeyboardOpKind::Navigate || !op.Navigate.DeltaY) return false;
                commitText();
                const f64 amount = op.Navigate.DeltaUnit == Input::Unit::Page ? frame.PageStep : step;
                next = Normalize(next - op.Navigate.DeltaY * amount, lo, hi, decimals);
                return true;
            });
        }
        if (next != value) UI::RequestNextFrame(UI::FrameReason::Input);

        Result::Data& data = root.DataAs<Result>();
        data.Value = next;
        data.Min = lo;
        data.Max = hi;
        data.Step = step;
        data.Decimals = decimals;
        data.Status = frame.Status;
        data.HasMin = frame.HasMin;
        data.HasMax = frame.HasMax;
        data.Editing = state->Dirty;

        Result result = MakeResult<Result>(base);
        result.Value = next;
        result.Changed = next != value;
        result.Submitted = field.Submitted;
        return result;
    }

    Result Build(const SChar* id, State* state, f64 value, const Options& options)
    {
        Begin(id, state, value, options);
        return End(state);
    }
}