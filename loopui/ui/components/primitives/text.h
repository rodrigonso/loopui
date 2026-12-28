#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI::TextCore
{
    struct State;
    struct Run;
    struct PreparedRange;
    struct CachedLayout;
}

namespace UI
{
    struct TextResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("text");
        struct Data
        {
            SString String = {};
            union
            {
                TextCore::Run* LabelRun = nullptr;
                TextCore::State* RetainedLines;
            };
            union
            {
                TextCore::PreparedRange* Prepared = nullptr;
                struct
                {
                    u32 Cursor;
                    u32 Mark;
                } Selection;
            };
            TextCore::CachedLayout* BlockLayout = nullptr;
            Renderer::FontSpec Font = {};
            Color TextColor = {};
            u32 LabelEpoch = 0;
            u32 BlockEpoch = 0;
            Color DecorationColor = {};
            f32 DecorationThickness = 0.0f;
            UI::LineHeight LineHeight = {};
            Renderer::InlineMetrics Metrics = {};
            u16 MaxLines = 0;
            u8 Decorations = Renderer::TextDecoration_None;
            Renderer::TextAlign Align : 4 = Renderer::TextAlign::MiddleLeft;
            Renderer::TextOverflow Overflow : 2 = Renderer::TextOverflow::Hidden;
            TextWrap Wrapping : 1 = TextWrap::Wrap;
            u8 IsRetained : 1 = false;
            u8 MetricsResolved : 1 = false;
            u8 HasHardBreak : 1 = false;
            u8 HasBreakOpportunity : 1 = false;
            u8 HasTrailingSpace : 1 = false;
            u8 Truncated : 1 = false;
            u8 Selectable : 1 = false;
            u8 HasDecorationColor : 1 = false;

            TextCore::Run* GetLabelRun() const { return IsRetained ? nullptr : LabelRun; }
            TextCore::State* GetRetainedLines() const { return IsRetained ? RetainedLines : nullptr; }
            Opt<Color> DecorationColorOpt() const { return HasDecorationColor ? Opt<Color>{ DecorationColor } : Opt<Color>{}; }
        };
        static_assert(sizeof(Data) == 96);
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u32 SelectionStart = 0;
        u32 SelectionEnd = 0;
        bool HasSelection() const { return SelectionStart != SelectionEnd; }
    };

    TextResult Text(const SChar* id, SString string);
    TextResult Text(const SChar* id, SString string, const TextOptions& options);
}
