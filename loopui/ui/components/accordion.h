#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/animations.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sstring.h"

namespace UI::Accordion
{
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

        Options() = default;
        Options(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }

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

    struct ItemOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(ItemOptions)
        S_UI_NO_PLACE_BUILDERS
        S_UI_SURFACE_BUILDERS(ItemOptions)
        S_UI_TEXT_BUILDERS(ItemOptions)
        S_UI_NO_INTERACTION_BUILDERS
        S_UI_NO_SIZE_BUILDERS
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS

        ItemOptions() = default;
        ItemOptions(const ElementOptions& options) { static_cast<ElementOptions&>(*this) = options; }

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

    struct State
    {
        SArena* KeyArena; // holds only Keys, made on the first expansion
        u64* Keys;
        u32 KeyCount;
        u32 KeyCapacity;

        bool AllowMultiple;
        bool Built;
        bool Bare;
        bool Dividers;
        bool Instant;
        ComponentSize Size;
        ElementOptions Content;
        u32 ItemIndex;
        u32 ExpandedCount;
        bool ItemOpen;
        bool ContentOpen;
        bool ItemToggled;
        bool ItemStatic;
        Opt<bool> ItemExpanded;
        u64 ItemKey;
        Element* Item;
        Element* Header;
        Element* LastHeader;
        bool LastHeaderOpen;
        bool Toggled;
        u64 ToggledKey;
    };

    State* MakeState(SArena* arena);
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
            AnimFloat Open = {};
            f32 ContentHeight = 0.0f;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        bool Toggled = false;
        bool Expanded = false;
    };

    Element& BeginBuild(const SChar* id, State* state, const Options& options = {});
    bool BeginItem(State* state, u64 key, SString title, const ItemOptions& options = {});
    Element& BeginHeader(State* state, u64 key, const ItemOptions& options = {});
    bool EndHeader(State* state);
    void Chevron(State* state, const ElementOptions& options = {});
    ItemResult EndItem(State* state);
    Result EndBuild(State* state);
}
