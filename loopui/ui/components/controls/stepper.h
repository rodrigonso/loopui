#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/icons/icons.h"

namespace UI::Stepper
{
    enum class StepState : u8
    {
        Auto = 0,
        Pending,
        Active,
        Completed,
        Error,
    };

    struct Item
    {
        SString Label = {};
        SString Description = {};
        Icons::Icon Icon = {};
        Stepper::StepState State = Stepper::StepState::Auto;
        u8 Disabled : 1 = false;
    };

    struct Options : OptionsBase<Options, OptionCap::TextControl | OptionCap::Direction>
    {
        u8 _Interactive : 1 = false;
        u8 _AllowFutureNavigation : 1 = false;

        Options& Interactive(bool v = true)
        {
            _Interactive = v;
            return *this;
        }
        Options& AllowFutureNavigation(bool v = true)
        {
            _AllowFutureNavigation = v;
            return *this;
        }
    };

    struct BuildFrame;

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("stepper");
        struct Data
        {
            u32 Count = 0;
            BuildFrame* Frame = nullptr;
            u32 ActiveStep = 0;
            bool Vertical = false;
            bool Interactive = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        i32 Clicked = -1;
    };

    struct ItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("stepperItem");
        struct Data
        {
            SString Label = {};
            SString Description = {};
            u32 Index = 0;
            Stepper::StepState State = Stepper::StepState::Pending;
            bool Disabled = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& Begin(const SChar* id, const Item* items, u32 count, u32 activeStep, const Options& options = {});
    Element& BeginItem(u32 index);
    ItemResult EndItem();
    ItemResult BuildItem(u32 index);
    Result End();

    Result Build(const SChar* id, const Item* items, u32 count, u32 activeStep, const Options& options = {});
}
