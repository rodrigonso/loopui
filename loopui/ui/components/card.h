#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    enum class CardVariant : u8
    {
        Outlined = 0,
        Elevated,
        Filled,
    };

    struct CardOptions : OptionsBase<CardOptions, OptionCap::Element>
    {

        CardOptions() = default;
        CardOptions(const ElementOptionsData& options) : OptionsBase(options) {}

        CardVariant _Variant = CardVariant::Outlined;

        CardOptions& Variant(CardVariant v)
        {
            _Variant = v;
            return *this;
        }
        CardOptions& Outlined()
        {
            _Variant = CardVariant::Outlined;
            return *this;
        }
        CardOptions& Elevated()
        {
            _Variant = CardVariant::Elevated;
            return *this;
        }
        CardOptions& Filled()
        {
            _Variant = CardVariant::Filled;
            return *this;
        }
    };

    struct CardResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("card");
        struct Data
        {
            CardVariant Variant = CardVariant::Outlined;
            bool Interactive = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& BeginCard(const SChar* id, const CardOptions& options = {});
    CardResult EndCard();

    struct CardHeaderResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("cardHeader");
        struct Data
        {
            SString Title = {};
            SString Subtitle = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct CardHeaderOptions : OptionsBase<CardHeaderOptions, OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Interaction>
    {
        TextOptions _Title = {};
        TextOptions _Subtitle = {};

        CardHeaderOptions& Title(const TextOptions& options)
        {
            _Title = options;
            return *this;
        }
        CardHeaderOptions& Subtitle(const TextOptions& options)
        {
            _Subtitle = options;
            return *this;
        }
    };

    CardHeaderResult CardHeader(const SChar* id, SString title, SString subtitle = {}, const CardHeaderOptions& options = {});
}
