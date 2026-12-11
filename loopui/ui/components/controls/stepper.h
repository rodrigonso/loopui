#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"

namespace UI
{
    enum class StepState : u8
    {
        Auto = 0,
        Pending,
        Active,
        Completed,
        Error,
    };

    struct StepperItem
    {
        SString Label = {};
        SString Description = {};
        Icons::Icon Icon = {};
        StepState State = StepState::Auto;
        u8 Disabled : 1 = false;
    };

    struct StepperOptions : OptionsBase<StepperOptions, OptionCap::TextControl | OptionCap::Direction>
    {
        u8 _Interactive : 1 = false;
        u8 _AllowFutureNavigation : 1 = false;

        StepperOptions& Interactive(bool v = true)
        {
            _Interactive = v;
            return *this;
        }
        StepperOptions& AllowFutureNavigation(bool v = true)
        {
            _AllowFutureNavigation = v;
            return *this;
        }
    };

    struct StepperResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("stepper");
        struct Data
        {
            u32 Count = 0;
            u32 ActiveStep = 0;
            bool Vertical = false;
            bool Interactive = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i32 Clicked = -1;
    };

    struct StepperItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("stepperItem");
        struct Data
        {
            SString Label = {};
            SString Description = {};
            u32 Index = 0;
            StepState State = StepState::Pending;
            bool Disabled = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    StepperResult Stepper(const SChar* id, const StepperItem* items, u32 count, u32 activeStep, const StepperOptions& options = {});
}
