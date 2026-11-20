#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/flyouts/flyout_core.h"

namespace UI
{
    // Hue in degrees, 0 to 360; saturation and value 0 to 1.
    struct Hsv
    {
        f32 H = 0.0f;
        f32 S = 0.0f;
        f32 V = 0.0f;
    };

    Hsv RgbToHsv(Color color); // ignores alpha; a grey has hue 0
    Color HsvToRgb(Hsv hsv, u8 alpha = 255);

    // "#RRGGBB", or "#RRGGBBAA" with withAlpha. Writes a terminated string and returns its length.
    u32 FormatColorHex(Color color, bool withAlpha, SChar* buffer, u32 capacity);
    // Accepts RGB, RGBA, RRGGBB and RRGGBBAA in either case, with or without a leading '#'.
    // Leading and trailing spaces are ignored. Without alpha digits the colour is opaque.
    bool ParseColorHex(const SChar* text, u32 length, Color* outColor);
}

namespace UI::ColorPicker
{
    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state); // frees the picker's own reservations; optional

    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);

    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_PLACE_BUILDERS(Options)
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_SIZE_BUILDERS(Options)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS

        const Color* _Presets = nullptr; // read during Build only
        u32 _PresetCount = 0;
        u8 _ShowAlpha : 1 = false;
        u8 _SwatchOnly : 1 = false;
        FlyoutCore::Anchor _Anchor = FlyoutCore::Anchor::Auto;
        FieldStyle _Style = FieldStyle::Outlined;

        // Swatches under the editor that pick a colour in one click.
        Options& Presets(const Color* colors, u32 count)
        {
            _Presets = colors;
            _PresetCount = colors ? count : 0;
            return *this;
        }
        // An opacity strip, and eight hex digits rather than six. Without it, picks are opaque.
        Options& ShowAlpha(bool v = true)
        {
            _ShowAlpha = v;
            return *this;
        }
        // A square swatch alone, without the hex label beside it.
        Options& SwatchOnly(bool v = true)
        {
            _SwatchOnly = v;
            return *this;
        }
        Options& Anchor(FlyoutCore::Anchor a)
        {
            _Anchor = a;
            return *this;
        }
        // No fill or edge until the pointer reaches it, for a picker set into a toolbar.
        Options& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
    };

    // The swatch button. Its flyout, "<id>_flyout", holds the saturation/value square "__area",
    // the hue strip "__hue", the opacity strip "__alpha", the hex field "__hex" and the presets
    // "__preset:<index>". Every change applies at once: there is nothing to confirm.
    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("colorPicker");
        struct Data
        {
            Color Value = {};
            bool Expanded = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        Color Value = {};
        u8 Changed : 1 = false;
        u8 Open : 1 = false;
    };

    // The saturation/value square: saturation left to right, value top to bottom.
    struct AreaResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("colorArea");
        struct Data
        {
            Hsv Value = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // The hue or opacity strip. Value is in degrees for hue and 0 to 1 for opacity.
    struct SliderResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("colorSlider");
        struct Data
        {
            f32 Value = 0.0f;
            f32 Max = 1.0f;
            Color Base = {}; // the opaque colour the opacity strip fades
            bool Hue = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // A colour sample: the trigger's, the preview beside the hex field, and each preset.
    struct SwatchResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("colorSwatch");
        struct Data
        {
            Color Value = {};
            bool Selected = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    // The pointer form writes the picked colour back through value.
    Result Build(const SChar* id, State* state, Color* value, const Options& options = {});
    Result Build(const SChar* id, State* state, Color value, const Options& options = {});
}
