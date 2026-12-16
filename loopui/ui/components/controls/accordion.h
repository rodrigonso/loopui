#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/animations.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sstring.h"

namespace UI::Accordion
{
    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        Options() = default;
        Options(const ElementOptionsData& options) : OptionsBase(options) {}

        bool _AllowMultiple = false;
        bool _Bare = false;
        bool _Dividers = true;
        bool _Instant = false;
        ElementOptions _Content = {};

        Options& AllowMultiple(bool v = true)
        {
            _AllowMultiple = v;
            return *this;
        }
        Options& Bare(bool v = true)
        {
            _Bare = v;
            return *this;
        }
        Options& Dividers(bool v = true)
        {
            _Dividers = v;
            return *this;
        }
        Options& Instant(bool v = true)
        {
            _Instant = v;
            return *this;
        }
        Options& Content(const ElementOptions& v)
        {
            _Content = v;
            return *this;
        }
    };

    struct ItemOptions : OptionsBase<ItemOptions, OptionCap::Text | OptionCap::Box | OptionCap::Surface>
    {
        ItemOptions() = default;
        ItemOptions(const ElementOptionsData& options) : OptionsBase(options) {}

        Opt<bool> _Expanded = {};
        bool _Static = false;

        ItemOptions& Expanded(bool v)
        {
            _Expanded = v;
            return *this;
        }
        ItemOptions& Static(bool v = true)
        {
            _Static = v;
            return *this;
        }
    };

    struct State;

    State* MakeState();
    void ReleaseState(State* state);

    bool IsExpanded(const State* state, u64 key);
    void SetExpanded(State* state, u64 key, bool expanded);

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("accordion");
        struct Data
        {
            u32 ItemCount = 0;
            u32 ExpandedCount = 0;
            bool AllowMultiple = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        bool Toggled = false;
        u64 ToggledKey = 0;
    };

    struct HeaderResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("accordionHeader");
        struct Data
        {
            SString Title = {};
            bool Expanded = false;
            f32 OpenT = 0.0f;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    struct ItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("accordionItem");
        struct Data
        {
            u64 Key = 0;
            bool Expanded = false;
            Animation::Float Open = {};
            f32 ContentHeight = 0.0f;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        bool Toggled = false;
        bool Expanded = false;
    };

    Element& Begin(const SChar* id, State* state, const Options& options = {});
    Element& BeginItem(State* state, u64 key);
    Element& BeginHeader(State* state, const ItemOptions& options = {});
    HeaderResult EndHeader(State* state);
    HeaderResult BuildHeader(State* state, SString title, const ItemOptions& options = {});
    bool AcceptsContent(const State* state);
    void Chevron(State* state, const ElementOptions& options = {});
    ItemResult EndItem(State* state);
    Result End(State* state);
}
