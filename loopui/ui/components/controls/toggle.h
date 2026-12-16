#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/theme.h"
#include "loopui/ui/animations.h"

namespace UI::Toggle
{
    enum class LabelSide : u8
    {
        Left = 0,
        Right
    };

    struct Options : OptionsBase<Options, OptionCap::TextControl>
    {
        Opt<Color> _OnColor = {};
        Opt<Color> _OffColor = {};
        Toggle::LabelSide _LabelSide = Toggle::LabelSide::Right;
        TextOptions _Label;

        Options& OnColor(Color c)
        {
            _OnColor = c;
            return *this;
        }
        Options& OffColor(Color c)
        {
            _OffColor = c;
            return *this;
        }
        Options& LabelSide(Toggle::LabelSide s)
        {
            _LabelSide = s;
            return *this;
        }
        Options& Label(TextOptions l)
        {
            _Label = l;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("toggle");
        struct Data
        {
            Color OnColor = {};
            Color OffColor = {};
            u16 TrackWidth = 0;
            u16 TrackHeight = 0;
            u16 KnobDiameter = 0;
            bool IsOn = false;
            SString Label = {};
            Toggle::LabelSide LabelSide = Toggle::LabelSide::Right;
            Animation::Color TrackColor = {};
            Animation::Float KnobT = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        u8 Toggled : 1 = false;
    };

    Element& Begin(const SChar* id, bool isOn, const Options& options = {});
    Result End();

    Result Build(const SChar* id, bool isOn, const Options& options = {});
    Result Build(const SChar* id, bool isOn, SString label, const Options& options = {});
}
