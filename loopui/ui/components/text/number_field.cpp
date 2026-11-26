#include "loopui/pch.h"
#include "loopui/ui/components/text/number_field.h"
#include "loopui/ui/components/text/text_internal.h"
#include "loopui/ui/components/button.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/icon.h"
#include "loopui/runtime/runtime.h"

namespace UI::NumberField
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("value"), Json::MakeNumber(data.Value));
        Json::ObjectSet(arena, &value, S("min"), data.HasMin ? Json::MakeNumber(data.Min) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("max"), data.HasMax ? Json::MakeNumber(data.Max) : Json::MakeNull());
        Json::ObjectSet(arena, &value, S("step"), Json::MakeNumber(data.Step));
        Json::ObjectSet(arena, &value, S("decimals"), Json::MakeNumber(data.Decimals));
        Json::ObjectSet(arena, &value, S("editing"), Json::MakeBool(data.Editing));
        return value;
    }

    struct State
    {
        TextInput::State* Field = nullptr;
        f64 Shown = 0.0;
        u8 ShownDecimals = 0;
        u8 HasShown : 1 = false;
        u8 Dirty : 1 = false;

        Element* _FrameRoot = nullptr;
        f64 _FrameValue = 0.0;
        f64 _FrameMin = 0.0;
        f64 _FrameMax = 0.0;
        f64 _FrameStep = 1.0;
        f64 _FramePageStep = 10.0;
        Padding _FrameStepperPadding = {};
        u16 _FrameFontSize = 0;
        u8 _FrameDecimals = 0;
        u8 _FrameHasMin : 1 = false;
        u8 _FrameHasMax : 1 = false;
        u8 _FrameDisabled : 1 = false;
        u8 _FrameWasFocused : 1 = false;
    };

    State* MakeState(SArena* arena)
    {
        State* state = SArena_PushAndZeroStruct(arena, State);
        state->Field = TextInput::MakeState(arena, 32);
        return state;
    }

    void ReleaseState(State* state)
    {
        if (!state) return;
        TextInput::ReleaseState(state->Field);
    }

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

        ButtonOptions StepperOptions(Padding padding, u16 fontSize, bool enabled, bool fieldDisabled)
        {
            ButtonOptions options = ButtonOptions{}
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

    Element& BeginBuild(const SChar* id, State* state, f64 value, const Options& options)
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

        const TextInternal::AffixFit fit = TextInternal::FitAffixButton(IconId::Add, fontSize, size, c_stepperSize);
        Padding fieldPadding = ComponentPadding(size);
        fieldPadding.Top = fieldPadding.Right = fieldPadding.Bottom = fit.FieldPadV;

        state->_FrameValue = safeValue;
        state->_FrameMin = lo;
        state->_FrameMax = hi;
        state->_FrameStep = step;
        state->_FramePageStep = pageStep;
        state->_FrameStepperPadding = fit.Button;
        state->_FrameFontSize = fontSize;
        state->_FrameDecimals = decimals;
        state->_FrameHasMin = options._Min.Set;
        state->_FrameHasMax = options._Max.Set;
        state->_FrameDisabled = disabled;
        state->_FrameWasFocused = TextInput::IsFocused(state->Field);

        ElementOptions defaults = ElementOptions{}.Width(SizePixels(Sp(c_defaultWidthDesign))).Height(SizeFit());
        state->_FrameRoot = &BeginContainer<Result>(id, MergeElementOptions(static_cast<const ElementOptions&>(options), defaults));

        TextInput::Options fieldOptions = TextInput::Options{}
                                              .Placeholder(options._Placeholder)
                                              .Size(size)
                                              .Width(SizeFill())
                                              .MinWidth(SizePixels(0))
                                              .Padding(fieldPadding);
        fieldOptions.Text = options.Text;
        fieldOptions.Behavior.Disabled = disabled;
        if (disabled) fieldOptions.Style.Opacity = 1.0f;
        return TextInput::BeginBuild(S("__field"), state->Field, fieldOptions);
    }

    Result EndBuild(State* state)
    {
        S_FAIL_IF(!state || !state->_FrameRoot);
        const f64 value = state->_FrameValue;
        const f64 lo = state->_FrameMin;
        const f64 hi = state->_FrameMax;
        const f64 step = state->_FrameStep;
        const u8 decimals = state->_FrameDecimals;
        const bool disabled = state->_FrameDisabled;
        const Padding stepperPadding = state->_FrameStepperPadding;
        const u16 fontSize = state->_FrameFontSize;

        bool decrement = false;
        bool increment = false;
        BeginContainer(S("__steppers"), ElementOptions{}
                                            .Row()
                                            .Width(SizeFit())
                                            .Height(SizeFit())
                                            .Gap(Sp(Theme::Spacing::XXS))
                                            .FlexShrink(0)
                                            .AlignItems(AlignItems::Center)
                                            .AlignSelf(AlignSelf::Center));
        {
            decrement = IconButton(S("__decrement"), IconId::Remove, StepperOptions(stepperPadding, fontSize, !disabled && value > lo, disabled)).Activated();
            increment = IconButton(S("__increment"), IconId::Add, StepperOptions(stepperPadding, fontSize, !disabled && value < hi, disabled)).Activated();
        }
        EndContainer();
        const TextInput::Result field = TextInput::EndBuild(state->Field);
        const ElementResult base = EndContainer();
        Element& root = *state->_FrameRoot;
        state->_FrameRoot = nullptr;

        if (field.Changed) state->Dirty = true;

        f64 delta = 0.0;
        if (decrement) delta -= step;
        if (increment) delta += step;
        if (!disabled && field.Navigate.Valid && field.Navigate.DeltaY != 0)
        {
            delta -= (f64)field.Navigate.DeltaY * (field.Navigate.DeltaUnit == Input::Unit::Page ? state->_FramePageStep : step);
        }

        f64 next = value;
        const bool blurred = state->_FrameWasFocused && !TextInput::IsFocused(state->Field);
        if (state->Dirty && (field.Submitted || blurred || delta != 0.0))
        {
            f64 typed = 0.0;
            if (Parse(TextInput::GetText(state->Field), &typed)) next = Normalize(typed, lo, hi, decimals);
            state->Dirty = false;
            state->HasShown = false;
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        }
        if (delta != 0.0)
        {
            next = Normalize(next + delta, lo, hi, decimals);
            Runtime::RequestNextFrame(Runtime::FrameReason::Input);
        }

        Result::Data& data = root.DataAs<Result>();
        data.Value = next;
        data.Min = lo;
        data.Max = hi;
        data.Step = step;
        data.Decimals = decimals;
        data.HasMin = state->_FrameHasMin;
        data.HasMax = state->_FrameHasMax;
        data.Editing = state->Dirty;

        Result result = MakeResult<Result>(base);
        result.Value = next;
        result.Changed = next != value;
        result.Submitted = field.Submitted;
        return result;
    }

    Result Build(const SChar* id, State* state, f64 value, const Options& options)
    {
        BeginBuild(id, state, value, options);
        return EndBuild(state);
    }
}