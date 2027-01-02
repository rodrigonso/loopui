#pragma once
#include "loopui/core/types/sstring.h"
#include "loopui/ui/ui.h"

namespace UI::AppBar
{
    struct Options : OptionsBase<Options, OptionCap::Box | OptionCap::Surface | OptionCap::Arrange | OptionCap::Interaction | OptionCap::Size>
    {
        Options() = default;
        Options(const ElementOptionsData& options) : OptionsBase(options) {}

        ElementOptions Content = {};
        Opt<u16> PlatformControlInset = {};
        TextOptions Title = {};

        Options& ContentPadding(UI::Padding p)
        {
            Content.Layout.Padding = p;
            return *this;
        }
        Options& ControlInset(u16 inset)
        {
            PlatformControlInset = inset;
            return *this;
        }
        Options& TitleColor(Color c)
        {
            Title.Text.FontColor = c;
            return *this;
        }
        Options& TitleSize(u16 s)
        {
            Title.Text.FontSize = s;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("appBar");
        struct Data
        {
            SString Title = {};
            Windowing::AppBarMetrics Metrics = {};
            bool PlatformControlsRequested = false;
            bool DefaultDragAreaReplaced = false;
            UI::JustifyContent Justify = UI::JustifyContent::Start;
            ElementID LeadingDragArea = {};
            bool ContentWidthSet = false;
            Opt<u16> ControlInset = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Size Height();

    Result Build(const SChar* id, SString title = {}, const Options& options = {});
    Element& Begin(const SChar* id, const Options& options = {});
    Result End();
    void PlatformControls();

    void DragArea(ElementID id, bool replaceDefault = false);

    void AddControlArea(Physical::Rect area);

    void AddDragArea(Physical::Rect area);
}
