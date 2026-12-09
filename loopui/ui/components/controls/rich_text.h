#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI::RichText
{
    struct Span
    {
        u32 Start = 0;
        u32 Length = 0;
        Opt<Color> TextColor = {};
        Opt<Color> BackgroundColor = {};
        Opt<Color> DecorationColor = {};
        Opt<u16> StyleFlags = {};
        const SChar* FontFamily = nullptr;
        u16 FontSize = 0;
        u16 CornerRadius = 0;
        u16 HorizontalPadding = 0;
        Opt<u32> LinkId = {};
    };

    struct Options : OptionsBase<Options,
        OptionCap::Text | OptionCap::Box | OptionCap::Place | OptionCap::Surface | OptionCap::Interaction>
    {
        u8 _Selectable : 1 = false;

        Options& Selectable(bool v = true)
        {
            _Selectable = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("richText");
        struct Data;
        static Json::Value CaptureData(const Data& data, SArena* arena);

        Opt<u32> HoveredLink = {};
        Opt<u32> ClickedLink = {};
        u32 SelectionStart = 0;
        u32 SelectionEnd = 0;

        bool HasSelection() const { return SelectionStart != SelectionEnd; }
    };

    struct State;
    State* MakeState();
    void ReleaseState(State* state);
    void Set(State* state, SString text, const Span* spans = nullptr, u32 spanCount = 0);

    Result Build(const SChar* id, SString text, const Span* spans = nullptr, u32 spanCount = 0, const Options& options = {});
    Result Build(const SChar* id, State* state, const Options& options = {});
}
