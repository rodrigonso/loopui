#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    enum class CardVariant : u8
    {
        Outlined = 0, // the panel surface: a quiet edge, no shadow
        Elevated,     // lifted off the window with a shadow, for content that has to stand out
        Filled,       // a muted fill with no visible edge
    };

    // .Clickable() makes the whole card one target: hover and press overlays, a Hand cursor,
    // keyboard focus, and Activated() in the result.
    struct CardOptions : ElementOptions
    {
        S_UI_INHERITED_TEXT_BUILDERS(CardOptions)
        S_UI_BOX_BUILDERS(CardOptions)
        S_UI_PLACE_BUILDERS(CardOptions)
        S_UI_SURFACE_BUILDERS(CardOptions)
        S_UI_DIRECTION_BUILDERS(CardOptions)
        S_UI_ARRANGE_BUILDERS(CardOptions)
        S_UI_INTERACTION_BUILDERS(CardOptions)
        S_UI_SIZE_BUILDERS(CardOptions)

        CardOptions() = default;
        CardOptions(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }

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
        static constexpr const SChar* TypeName = S("card");
        struct Data
        {
            CardVariant Variant = CardVariant::Outlined;
            bool Interactive = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // A framed container for one piece of content. Vertical, full width and padded by default.
    Element& BeginCard(const SChar* id, const CardOptions& options = {});
    CardResult EndCard();

    struct CardHeaderResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("cardHeader");
        struct Data
        {
            SString Title = {};
            SString Subtitle = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // A card header lays out its own two lines, and takes options for each.
    struct CardHeaderOptions : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(CardHeaderOptions)
        S_UI_PLACE_BUILDERS(CardHeaderOptions)
        S_UI_SURFACE_BUILDERS(CardHeaderOptions)
        S_UI_INTERACTION_BUILDERS(CardHeaderOptions)
        S_UI_NO_FLOW_BUILDERS
        S_UI_NO_SIZE_BUILDERS
        TextOptions _Title = {};
        TextOptions _Subtitle = {};

        // How the title and the subtitle are drawn, over the header's own bold title and smaller,
        // quieter subtitle, both cut short with an ellipsis.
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

    // A card's title, with an optional secondary line under it. Its title also names a clickable
    // card.
    CardHeaderResult CardHeader(const SChar* id, SString title, SString subtitle = {}, const CardHeaderOptions& options = {});
}
