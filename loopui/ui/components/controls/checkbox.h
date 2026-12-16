#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"
#include "loopui/ui/theme.h"
#include "loopui/ui/animations.h"

namespace UI::Checkbox
{
    enum class CheckState : u8
    {
        Unchecked = 0,
        Checked,
        Indeterminate,
    };

    enum class LabelSide : u8
    {
        Left = 0,
        Right
    };

    struct Options : OptionsBase<Options, OptionCap::TextControl>
    {
        Opt<Color> _CheckedColor = {};
        Opt<Color> _UncheckedColor = {};
        Checkbox::LabelSide _LabelSide = Checkbox::LabelSide::Right;
        TextOptions _Label;
        u8 _Framed : 1 = false;

        Options& CheckedColor(Color c)
        {
            _CheckedColor = c;
            return *this;
        }
        Options& UncheckedColor(Color c)
        {
            _UncheckedColor = c;
            return *this;
        }
        Options& LabelSide(Checkbox::LabelSide s)
        {
            _LabelSide = s;
            return *this;
        }
        Options& Label(TextOptions l)
        {
            _Label = l;
            return *this;
        }
        Options& Framed(bool v = true)
        {
            _Framed = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("checkbox");
        struct Data
        {
            Color CheckedColor = {};
            Color UncheckedColor = {};
            u16 BoxSize = 0;
            u16 IconSize = 0;
            Checkbox::CheckState State = Checkbox::CheckState::Unchecked;
            SString Label = {};
            Checkbox::LabelSide LabelSide = Checkbox::LabelSide::Right;
            bool TrailingBox = false;
            Animation::Color BackgroundColor = {};
            Animation::Float CheckOpacity = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        u8 Toggled : 1 = false;
    };

    Element& Begin(const SChar* id, bool isChecked, const Options& options = {});
    Element& Begin(const SChar* id, CheckState state, const Options& options = {});
    Result End();

    Result Build(const SChar* id, bool isChecked, const Options& options = {});
    Result Build(const SChar* id, bool isChecked, SString label, const Options& options = {});
    Result Build(const SChar* id, Checkbox::CheckState state, const Options& options = {});
    Result Build(const SChar* id, Checkbox::CheckState state, SString label, const Options& options = {});
}
