#pragma once
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/renderer/icons/icons.h"
#include "loopui/ui/input/actions.h"
#include "loopui/core/types/sstring.h"

namespace UI::DropdownMenu
{
    struct State;

    State* MakeState();
    void ReleaseState(State* state);

    bool IsOpen(const State* state);
    bool IsShowing(const State* state);
    void Open(State* state);
    void Close(State* state);
    void Reset(State* state);

    bool ContainsPoint(const State* state, Physical::Point point);

    void OpenAtMouse(State* state);
    void HandleContextMenu(State* state, const ElementResult& trigger);

    struct Params
    {
        Physical::Rect AnchorRect = {};
        Overlay::Anchor Direction = Overlay::Anchor::Auto;

        static Params FromElement(const Element* element, Overlay::Anchor direction = Overlay::Anchor::Auto);
        static Params FromResult(const ElementResult& result, Overlay::Anchor direction = Overlay::Anchor::Auto);
    };

    struct Options : OptionsBase<Options, OptionCap::Box | OptionCap::Surface | OptionCap::Interaction | OptionCap::Size>
    {
        Opt<UI::Size> _PanelMinWidth = {};
        Opt<UI::Size> _PanelMaxWidth = {};
        Opt<UI::Size> _PanelMaxHeight = {};
        u8 _FocusContent : 1 = true;

        Options& PanelMinWidth(UI::Size w)
        {
            _PanelMinWidth = w;
            return *this;
        }
        Options& PanelMaxWidth(UI::Size w)
        {
            _PanelMaxWidth = w;
            return *this;
        }
        Options& PanelMaxHeight(UI::Size h)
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
        static constexpr const SChar* TypeName = LOOPUI_S("dropdownMenu");
        struct Data
        {
            bool Open = false;
            i32 Count = 0;
            i32 CursorIndex = -1;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 IsOpen : 1 = false;
        u8 Closed : 1 = false;
        i8 NavigateOut = 0;
        i32 CursorIndex = -1;
        i32 ActivatedIndex = -1;
    };

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options = {});
    Result End(State* state);

    bool AcceptsContent(const State* state);
    i32 Cursor(const State* state);
    void SetCursor(State* state, i32 index);

    enum class ItemRole : u8
    {
        Normal = 0,
        Danger
    };

    struct ItemOptions : OptionsBase<ItemOptions, OptionCap::Text | OptionCap::Box | OptionCap::Surface | OptionCap::Interaction | OptionCap::Size>
    {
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
        static constexpr const SChar* TypeName = LOOPUI_S("dropdownMenuItem");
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

    ItemResult BuildItem(const SChar* id, State* state, SString label, const ItemOptions& options = {});

    Element& BeginItem(const SChar* id, State* state, const ItemOptions& options = {});
    ItemResult EndItem(State* state);

    void BeginSubmenu(const SChar* id, State* state, SString label, const ItemOptions& options = {});
    Result EndSubmenu(State* state);

    void Separator(State* state);
    void SectionHeader(State* state, SString label);
}
