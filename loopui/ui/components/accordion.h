#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/animations.h"
#include "loopui/core/types/arena.h"
#include "loopui/core/types/sstring.h"

namespace UI::Accordion
{
    // .AllowMultiple() lets several sections stay open at once; by default opening one closes
    // the rest. .Bare() drops the panel frame, for an accordion set into a surface that already
    // frames it. .Dividers(false) drops the rules between sections. .Instant() opens and closes
    // sections at once rather than growing them, for a host that sizes its rows before layout,
    // as a virtualized list does; the chevron still turns. .Content() styles every section's
    // content, over its default inset and gap.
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

    // A section's header. .Expanded(open) leaves whether the section is open to the caller: the
    // accordion shows it as given and only reports a header's activation, for the caller to
    // apply. .Static() makes a header that never opens: it takes no input and has no chevron.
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

    // Which sections are open, by the key the caller gives each item. Everything else is
    // per-frame bookkeeping.
    struct State
    {
        SArena KeyArena;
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

    // Only the sections the accordion owns: one given .Expanded() is the caller's to track.
    bool IsExpanded(const State* state, u64 key);
    // Opening a section closes the others unless the accordion allows several open. Before its
    // first build, several can be opened; a single-open accordion then keeps the last.
    void SetExpanded(State* state, u64 key, bool expanded);

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("accordion");
        struct Data
        {
            u32 ItemCount = 0;
            u32 ExpandedCount = 0;
            bool AllowMultiple = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        bool Toggled = false; // a header was activated this frame
        u64 ToggledKey = 0;
    };

    struct HeaderResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("accordionHeader");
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
        static constexpr const SChar* TypeName = S("accordionItem");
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
    // Builds the section's header, its title and a chevron, and returns whether to build its
    // content, which is while it is open or still closing. Always pair with EndItem.
    bool BeginItem(State* state, u64 key, SString title, const ItemOptions& options = {});
    // A header the caller fills: build its content between BeginHeader and EndHeader, which
    // returns whether to build the section's content, as BeginItem does. The header lays its
    // content out in a row unless its options say otherwise; read its State to follow hover or
    // focus. Always pair with EndItem.
    Element& BeginHeader(State* state, u64 key, const ItemOptions& options = {});
    bool EndHeader(State* state);
    // The open header's chevron, which turns from pointing right to pointing down as its section
    // opens. A static header has none.
    void Chevron(State* state, const ElementOptions& options = {});
    ItemResult EndItem(State* state);
    Result EndBuild(State* state);
}
