#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/composites/internal/filter_core.h"
#include "loopui/ui/components/composites/internal/list_core.h"
#include "loopui/ui/components/composites/pickers/list_picker.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/composites/overlays/overlay.h"

namespace UI::PickerCore
{
    Button::Options TriggerOptions(const ElementOptionsData& options, ComponentSize size, FieldStyle style, Size defaultWidth,
        ValidationState status);

    void ValueLabel(SString value, SString placeholder);

    u16 FontSize(const ElementOptionsData& options);
    Color TextColor(const ElementOptionsData& options, const Element& trigger);

    void Label(SString text, u16 fontSize, Color color, const ElementOptions& options = {});
    void Placeholder(SString text, u16 fontSize);
    void TrailingIcon(IconId icon, u16 fontSize);
    bool ClearButton(u16 fontSize);

    Overlay::FlyoutParams FlyoutParams(const Element* trigger, Overlay::Anchor anchor);
    inline Overlay::FlyoutParams FlyoutParams(const ElementResult& trigger, Overlay::Anchor anchor) { return FlyoutParams(trigger.Box, anchor); }
    Element& BeginFlyout(const SChar* id, Overlay::FlyoutState* core, const Overlay::FlyoutParams& params, ComponentSize size, u16 padding);

    struct ListLayout
    {
        i64 Count;
        const SChar* SearchID;
        bool Actions = false;
        bool ReserveEmptyRow = false;
    };

    struct ListPopup
    {
        Element& Flyout;
        ListCore::Body Body = {};
        Padding ActionPadding = {};
        ElementID SearchID = {};
        FilterCore::Navigation Nav = {};
        bool SuppressFocus = true;
    };

    struct SearchField
    {
        TextInput::State* Input = nullptr;
        FilterCore::Session Session = {};

        FilterCore::Result Build(const SChar* id, const Overlay::FlyoutState* core, const FilterCore::Params& params);
        SString Text() const { return Input ? TextInput::Text(Input) : SString{}; }
        void Clear()
        {
            if (Input) TextInput::Clear(Input);
            Session.ReseedPending = true;
        }
        void Reset() { Clear(); Session = {}; }
        void Release() { if (Input) TextInput::ReleaseState(Input); }
    };

    Overlay::FlyoutResult EndListFlyout(Overlay::FlyoutState* core, SearchField& search);

    // Display rows map to the original items. A null map is the unfiltered list.
    struct ListRows
    {
        i64 Count = 0;
        const i64* Indices = nullptr;
        i64 ItemIndex(i64 row) const { return row < 0 || row >= Count ? -1 : (Indices ? Indices[row] : row); }
    };
    ListRows FilterRows(i64 count, ListView::LabelFn labelAt, void* context, SString query);

    struct ListSetup
    {
        i64 Count;
        ListView::LabelFn LabelAt;
        void* LabelContext;
    };
    void OpenList(Overlay::FlyoutState* core, ListView::State* list, i64 selected = -1);
    void HandleListTrigger(const ElementResult& trigger, Overlay::FlyoutState* core, ListView::State* list, i64 count, i64 selected = -1);
    void NoMatches(const SChar* id, bool grow);

    enum class Toggle : u8
    {
        None = 0,
        Opened,
        Closed,
    };

    Toggle TakeToggle(const ElementResult& trigger, Overlay::FlyoutState* core, bool* fromEnd = nullptr);
    bool TakeClear(const ElementResult& trigger, bool required, bool hasValue);

    enum class Ending : u8
    {
        None = 0,
        Commit,
        Cancel,
        Dismiss,
    };

    Ending ResolveEnding(const Overlay::FlyoutState* core, Toggle toggle, bool commit, bool cancel = false);

    template <typename TResult, typename TValue>
    TResult FinishResult(Element& trigger, const ElementResult& triggerResult, TValue value, bool changed, bool committed, bool open,
        ValidationState status)
    {
        trigger.DataAs<TResult>() = { value, open, status };
        TResult result = MakeResult<TResult>(triggerResult);
        result.Value = value;
        result.Changed = changed;
        result.Committed = committed;
        result.Open = open;
        return result;
    }

    bool IsBuildFrame(u32 frameIndex);

    struct ScopeFrame
    {
        Element* Trigger = nullptr;
        SString SearchText = {};
        ComponentSize Size = ComponentSize::Medium;
        ValidationState Status = ValidationState::None;
        u16 ItemFontSize = 0;
        f32 RowHeight = 0.0f;
        i64 FirstVisibleRow = 0;
        i64 LastVisibleRow = 0;
        u8 TriggerOpen : 1 = false;
        u8 PopupOpen : 1 = false;
        u8 ListStarted : 1 = false;
        u8 ItemOpen : 1 = false;
        u8 Clearable : 1 = false;
        u8 ShowChevron : 1 = false;

        bool EndTriggerAffixes(bool hasValue) const;
        ListPopup BeginListFlyout(const SChar* id, Overlay::FlyoutState* core, SearchField& search, const ListPopupOptions& options,
            const ListLayout& layout, const ElementType& type = ElementTypeOf<Overlay::FlyoutResult>);
        void BeginList(const SChar* id, ListView::State* list, const Overlay::FlyoutState& core, const ListPopup& popup, const ListSetup& setup);
    };

    template <typename TFrame>
    struct FrameSlot
    {
        TFrame* Frame = nullptr;
        u32 Index = 0;

        TFrame* Current() const { return Frame && IsBuildFrame(Index) ? Frame : nullptr; }

        TFrame& Require(const SChar* message) const
        {
            TFrame* frame = Current();
            S_FAIL_IF(!frame, message);
            return *frame;
        }

        TFrame& Push()
        {
            Frame = SArena_Push<TFrame>(GetArena());
            Index = GetCurrentFrame();
            return *Frame;
        }

        template <typename TResult, typename TOptions>
        TFrame& BeginTrigger(const SChar* id, const TOptions& options, Size defaultWidth)
        {
            const TFrame* active = Current();
            S_FAIL_IF(active && (active->TriggerOpen || active->PopupOpen), LOOPUI_S("Picker: BeginTrigger inside an open trigger or popup"));
            TFrame& frame = Push();
            frame.TriggerOpen = true;
            frame.Size = EffectiveComponentSize(options._Size);
            frame.Status = options._Status;
            frame.ItemFontSize = FontSize(options);
            frame.Clearable = options._Clearable;
            frame.ShowChevron = options._ShowChevron;
            auto trigger = TriggerOptions(options, frame.Size, options._Style, defaultWidth, frame.Status);
            trigger._HandlesVerticalArrows = true;
            trigger.Text.FontSize = frame.ItemFontSize;
            trigger.Text.FontColor = options.Text.FontColor.Or(Chrome::ContentOn(trigger.Style.BackgroundColor.Or(Color{})));
            frame.Trigger = &Button::Begin<TResult>(id, trigger);
            return frame;
        }

        TFrame& EndTrigger()
        {
            TFrame& frame = Require(LOOPUI_S("Picker: EndTrigger without BeginTrigger"));
            S_FAIL_IF(!frame.TriggerOpen, LOOPUI_S("Picker: EndTrigger without BeginTrigger"));
            frame.TriggerOpen = false;
            return frame;
        }

        TFrame& BeginPopup()
        {
            TFrame& frame = Require(LOOPUI_S("Picker: Begin without a frame"));
            S_FAIL_IF(frame.TriggerOpen || frame.PopupOpen, LOOPUI_S("Picker: Begin inside an open trigger or popup"));
            frame.PopupOpen = true;
            return frame;
        }

        TFrame& EndPopup()
        {
            TFrame& frame = Require(LOOPUI_S("Picker: End without Begin"));
            S_FAIL_IF(!frame.PopupOpen || frame.ItemOpen, LOOPUI_S("Picker: End needs an open popup and no open item"));
            frame.PopupOpen = false;
            return frame;
        }

        bool AcceptsContent() const
        {
            const TFrame* frame = Current();
            return frame && frame->ListStarted;
        }

        i64 FirstVisibleRow() const { return AcceptsContent() ? Frame->FirstVisibleRow : 0; }
        i64 LastVisibleRow() const { return AcceptsContent() ? Frame->LastVisibleRow : 0; }

        TFrame& BeginItem()
        {
            S_FAIL_IF(!AcceptsContent() || Frame->ItemOpen, LOOPUI_S("Picker: BeginItem requires an open list and no active item"));
            Frame->ItemOpen = true;
            return *Frame;
        }

        TFrame& EndItem()
        {
            TFrame& frame = Require(LOOPUI_S("Picker: EndItem without BeginItem"));
            S_FAIL_IF(!frame.ItemOpen, LOOPUI_S("Picker: EndItem without BeginItem"));
            frame.ItemOpen = false;
            return frame;
        }
    };
}
