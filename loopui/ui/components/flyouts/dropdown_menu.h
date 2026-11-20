#pragma once
#include "loopui/ui/components/flyouts/flyout_core.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/input/actions.h"
#include "loopui/core/types/sstring.h"

namespace UI::DropdownMenu
{
    struct State;

    State* MakeState(SArena* arena);
    void ReleaseState(State* state); // frees the menu's own reservations; optional

    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);

    bool ContainsPoint(const State* state, Point32 point);

    void OpenAtMouse(State* state);

    // Where the panel hangs from. Defaults to the pointer position when the menu was opened with
    // OpenAtMouse, so a context menu needs no anchor at all.
    struct Params
    {
        Rect32 AnchorRect = {};
        FlyoutCore::Anchor Direction = FlyoutCore::Anchor::Auto;

        static Params FromElement(const Element* element, FlyoutCore::Anchor direction = FlyoutCore::Anchor::Auto);
        static Params FromResult(const ElementResult& result, FlyoutCore::Anchor direction = FlyoutCore::Anchor::Auto);
    };

    struct Options : ElementOptions
    {
        S_UI_NO_TEXT_BUILDERS
        S_UI_BOX_BUILDERS(Options)
        S_UI_NO_PLACE_BUILDERS
        S_UI_SURFACE_BUILDERS(Options)
        S_UI_INTERACTION_BUILDERS(Options)
        S_UI_SIZE_BUILDERS(Options)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS

        Opt<u16> _PanelMinWidth = {};
        Opt<u16> _PanelMaxWidth = {};
        Opt<u16> _PanelMaxHeight = {};
        u8 _FocusContent : 1 = true;

        Options& PanelMinWidth(u16 w)
        {
            _PanelMinWidth = w;
            return *this;
        }
        Options& PanelMaxWidth(u16 w)
        {
            _PanelMaxWidth = w;
            return *this;
        }
        Options& PanelMaxHeight(u16 h)
        {
            _PanelMaxHeight = h;
            return *this;
        }

        Options& FocusContent(bool v = true)
        {
            _FocusContent = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = S("dropdownMenu");
        struct Data
        {
            bool Open = false;
            i32 Count = 0;
            i32 CursorIndex = -1;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 IsOpen : 1 = false;
        u8 Closed : 1 = false;
        i32 CursorIndex = -1;
        i32 ActivatedIndex = -1;
    };

    // `id` is required: the panel is reparented to the tree root, so menus sharing a literal
    // would all derive the same element id and collide.
    Element& BeginBuild(const SChar* id, State* state, const Params& params, const Options& options = {});
    Result EndBuild(State* state);

    bool AcceptsContent(const State* state);
    i32 GetCursor(const State* state);
    void SetCursor(State* state, i32 index); // -1 clears the highlight

    enum class ItemRole : u8
    {
        Normal = 0,
        Danger
    };

    struct ItemOptions : ElementOptions
    {
        S_UI_BOX_BUILDERS(ItemOptions)
        S_UI_NO_PLACE_BUILDERS
        S_UI_SURFACE_BUILDERS(ItemOptions)
        S_UI_TEXT_BUILDERS(ItemOptions)
        S_UI_INTERACTION_BUILDERS(ItemOptions)
        S_UI_SIZE_BUILDERS(ItemOptions)
        S_UI_NO_DIRECTION_BUILDERS
        S_UI_NO_ARRANGE_BUILDERS

        Icons::Icon _Icon = {};
        ::Input::KeyChord _Shortcut = {};
        Input::ActionHandle _Action = {};
        ItemRole _Role = ItemRole::Normal;
        u8 _Checkable : 1 = false;
        u8 _Checked : 1 = false;

        ItemOptions& Icon(Icons::Icon i)
        {
            _Icon = i;
            return *this;
        }
        ItemOptions& Shortcut(::Input::KeyChord c)
        {
            _Shortcut = c;
            return *this;
        }
        ItemOptions& Action(Input::ActionHandle handle)
        {
            _Action = handle;
            return *this;
        }
        ItemOptions& Role(ItemRole r)
        {
            _Role = r;
            return *this;
        }
        ItemOptions& Danger()
        {
            _Role = ItemRole::Danger;
            return *this;
        }
        ItemOptions& Checkable(bool v = true)
        {
            _Checkable = v;
            return *this;
        }
        ItemOptions& Checked(bool v = true)
        {
            _Checked = v;
            _Checkable = true;
            return *this;
        }
    };

    struct ItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = S("dropdownMenuItem");
        struct Data
        {
            SString Label = {};
            i32 Index = -1;
            bool Checkable = false;
            bool Checked = false;
            bool Submenu = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 IsCursor : 1 = false;
        i32 Index = -1;
    };

    ItemResult Item(const SChar* id, State* state, SString label, const ItemOptions& options = {});

    Element& BeginItem(const SChar* id, State* state, const ItemOptions& options = {});
    ItemResult EndItem(State* state);

    // Builds a nested submenu.
    ItemResult BeginSubmenu(const SChar* id, State* state, SString label, const ItemOptions& options = {});
    void EndSubmenu(State* state);

    void Separator(State* state);
    void SectionHeader(State* state, SString label);
}
