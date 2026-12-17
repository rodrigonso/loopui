#pragma once
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/controls/text_input.h"

namespace UI::NumberField
{
    struct Options : OptionsBase<Options, OptionCap::Control | OptionCap::Glyph | OptionCap::Face>
    {
        Opt<f64> _Min = {};
        Opt<f64> _Max = {};
        f64 _Step = 1.0;
        f64 _PageStep = 0.0;
        const SChar* _Placeholder = nullptr;
        const SChar* _Prefix = nullptr;
        const SChar* _Suffix = nullptr;
        ValidationState _Status = ValidationState::None;
        u8 _Decimals = 0;

        Options& Min(f64 v)
        {
            _Min = v;
            return *this;
        }
        Options& Max(f64 v)
        {
            _Max = v;
            return *this;
        }
        Options& Range(f64 min, f64 max)
        {
            _Min = min;
            _Max = max;
            return *this;
        }
        Options& Step(f64 v)
        {
            _Step = v;
            return *this;
        }
        Options& PageStep(f64 v)
        {
            _PageStep = v;
            return *this;
        }
        Options& Decimals(u8 v)
        {
            _Decimals = v;
            return *this;
        }
        Options& Placeholder(const SChar* p)
        {
            _Placeholder = p;
            return *this;
        }
        Options& Prefix(const SChar* p)
        {
            _Prefix = p;
            return *this;
        }
        Options& Suffix(const SChar* s)
        {
            _Suffix = s;
            return *this;
        }
        Options& Status(ValidationState s)
        {
            _Status = s;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("numberField");
        struct Data
        {
            f64 Value = 0.0;
            f64 Min = 0.0;
            f64 Max = 0.0;
            f64 Step = 1.0;
            u8 Decimals = 0;
            ValidationState Status = ValidationState::None;
            u8 HasMin : 1 = false;
            u8 HasMax : 1 = false;
            u8 Editing : 1 = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        f64 Value = 0.0;
        u8 Changed : 1 = false;
        u8 Submitted : 1 = false;
    };

    struct State;

    State* MakeState();
    void ReleaseState(State* state);

    bool IsFocused(const State* state);

    Result Build(const SChar* id, State* state, f64 value, const Options& options = {});

    Element& Begin(const SChar* id, State* state, f64 value, const Options& options = {});
    Element& BeginLeading(State* state);
    void EndLeading(State* state);
    Element& BeginTrailing(State* state);
    void EndTrailing(State* state);
    Result End(State* state);
}