#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/flyouts/flyout_core.h"

namespace UI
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
}

namespace UI::ColorPicker
{
    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state);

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

        const Color* _Presets = nullptr;
        u32 _PresetCount = 0;
        u8 _ShowAlpha : 1 = false;
        u8 _SwatchOnly : 1 = false;
        FlyoutCore::Anchor _Anchor = FlyoutCore::Anchor::Auto;
        FieldStyle _Style = FieldStyle::Outlined;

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
        Options& Anchor(FlyoutCore::Anchor a)
        {
            _Anchor = a;
            return *this;
        }
        Options& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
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
