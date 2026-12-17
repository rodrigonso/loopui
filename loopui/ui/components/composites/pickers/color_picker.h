#pragma once
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/composites/overlays/overlay.h"

namespace UI::ColorPicker
{
    struct Hsv
    {
        f32 H = 0.0f;
        f32 S = 0.0f;
        f32 V = 0.0f;
    };

    Hsv RgbToHsv(Color color);
    Color HsvToRgb(Hsv hsv, u8 alpha = 255);

    u32 FormatColorHex(Color color, bool withAlpha, SChar* buffer, u32 capacity);
    bool ParseColorHex(const SChar* text, u32 length, Color* outColor);

    struct State;

    State* MakeState();
    void ReleaseState(State* state);

    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        const Color* _Presets = nullptr;
        u32 _PresetCount = 0;
        u8 _ShowAlpha : 1 = false;
        u8 _SwatchOnly : 1 = false;
        Overlay::Anchor _Anchor = Overlay::Anchor::Auto;
        FieldStyle _Style = FieldStyle::Outlined;
        ValidationState _Status = ValidationState::None;

        Options& Presets(const Color* colors, u32 count)
        {
            _Presets = colors;
            _PresetCount = colors ? count : 0;
            return *this;
        }
        Options& ShowAlpha(bool v = true)
        {
            _ShowAlpha = v;
            return *this;
        }
        Options& SwatchOnly(bool v = true)
        {
            _SwatchOnly = v;
            return *this;
        }
        Options& Anchor(Overlay::Anchor a)
        {
            _Anchor = a;
            return *this;
        }
        Options& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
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
        static constexpr const SChar* TypeName = LOOPUI_S("colorPicker");
        struct Data
        {
            Color Value = {};
            bool Expanded = false;
            ValidationState Status = ValidationState::None;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        Color Value = {};
        u8 Changed : 1 = false;
        u8 Committed : 1 = false;
        u8 Open : 1 = false;
    };

    struct AreaResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("colorArea");
        struct Data
        {
            Hsv Value = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct SliderResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("colorSlider");
        struct Data
        {
            f32 Value = 0.0f;
            f32 Max = 1.0f;
            Color Base = {};
            bool Hue = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct SwatchResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("colorSwatch");
        struct Data
        {
            Color Value = {};
            bool Selected = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Result Build(const SChar* id, State* state, Color* value, const Options& options = {});
    Result Build(const SChar* id, State* state, Color value, const Options& options = {});
}
