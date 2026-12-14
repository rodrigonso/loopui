#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI::Card
{
    enum class Variant : u8
    {
        Outlined = 0,
        Elevated,
        Filled,
    };

    struct Options : OptionsBase<Options, OptionCap::Element>
    {
        Options() = default;
        Options(const ElementOptionsData& options) : OptionsBase(options) {}

        Card::Variant _Variant = Card::Variant::Outlined;

        Options& Variant(Card::Variant v)
        {
            _Variant = v;
            return *this;
        }
        Options& Outlined()
        {
            _Variant = Card::Variant::Outlined;
            return *this;
        }
        Options& Elevated()
        {
            _Variant = Card::Variant::Elevated;
            return *this;
        }
        Options& Filled()
        {
            _Variant = Card::Variant::Filled;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("card");
        struct Data
        {
            Card::Variant Variant = Card::Variant::Outlined;
            bool Interactive = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& Begin(const SChar* id, const Options& options = {});
    Result End();

    struct HeaderResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("cardHeader");
        struct Data
        {
            SString Title = {};
            SString Subtitle = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct HeaderOptions : OptionsBase<HeaderOptions, OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Interaction>
    {
        TextOptions _Title = {};
        TextOptions _Subtitle = {};

        HeaderOptions& Title(const TextOptions& options)
        {
            _Title = options;
            return *this;
        }
        HeaderOptions& Subtitle(const TextOptions& options)
        {
            _Subtitle = options;
            return *this;
        }
    };

    HeaderResult BuildHeader(const SChar* id, SString title, SString subtitle = {}, const HeaderOptions& options = {});
}
