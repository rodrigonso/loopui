#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/composites/internal/filter_core.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/composites/overlays/overlay.h"

namespace UI::PickerCore
{
    Button::Options TriggerOptions(const ElementOptionsData& options, ComponentSize size, FieldStyle style, Size defaultWidth,
        ValidationState status);

    Button::Options FieldTriggerOptions(const ElementOptionsData& options, ComponentSize size, FieldStyle style, Size defaultWidth,
        ValidationState status);
    template <typename TResult>
    Element& BeginTrigger(const SChar* id, const ElementOptionsData& options, ComponentSize size, FieldStyle style, Size defaultWidth,
        ValidationState status)
    {
        Element& trigger = Button::Begin<TResult>(id, FieldTriggerOptions(options, size, style, defaultWidth, status));
        trigger.Behavior.HandlesVerticalArrows = true;
        return trigger;
    }
    void ValueLabel(SString value, SString placeholder);
    bool EndTriggerAffixes(bool clearable, IconId icon);

    u16 FontSize(const ElementOptionsData& options);
    Color TextColor(const ElementOptionsData& options, const Element& trigger);

    void Label(SString text, u16 fontSize, Color color, const ElementOptions& options = {});
    void Placeholder(SString text, u16 fontSize);
    void TrailingIcon(IconId icon, u16 fontSize);
    bool ClearButton(u16 fontSize);

    Overlay::FlyoutParams FlyoutParams(const Element* trigger, Overlay::Anchor anchor);
    inline Overlay::FlyoutParams FlyoutParams(const ElementResult& trigger, Overlay::Anchor anchor) { return FlyoutParams(trigger.Box, anchor); }
    void BeginFlyout(const SChar* id, Overlay::FlyoutState* core, const Overlay::FlyoutParams& params, ComponentSize size, u16 padding);

    struct ListLayout
    {
        i64 Count;
        f32 MaxRows;
        f32 RowHeight;
        bool Searchable;
        i32 ExtraHeight = 0;
        bool ReserveEmptyRow = false;
    };
    Overlay::FlyoutParams ListFlyoutParams(const Element* trigger, Overlay::Anchor anchor, const Overlay::FlyoutOptions& surface,
        ComponentSize size, const ListLayout& layout);

    struct SearchResult
    {
        ElementID FieldID = {};
        SString Query = {};
        KeyboardOps Keyboard = {};
        bool Changed = false;
        bool Submitted = false;
    };

    struct SearchField
    {
        TextInput::State* Input = nullptr;
        FilterCore::Session Session = {};

        SearchResult Build(const SChar* id, const Overlay::FlyoutState& core, ComponentSize size, const SChar* placeholder,
            bool suppressFocusRing = true);
        SString Text() const { return Input ? TextInput::Text(Input) : SString{}; }
        void Clear() { if (Input) TextInput::Clear(Input); }
        void Reset() { Session = {}; Clear(); }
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
        f32 RowHeight;
        ComponentSize Size;
        ListView::LabelFn LabelAt;
        void* LabelContext;
        bool SuppressFocusRing = true;
    };
    void OpenList(Overlay::FlyoutState* core, ListView::State* list, i64 selected = -1);
    void HandleListTrigger(const ElementResult& trigger, Overlay::FlyoutState* core, ListView::State* list, i64 count, i64 selected = -1);
    void BeginList(const SChar* id, ListView::State* list, const Overlay::FlyoutState& core, const SearchResult& search, const ListSetup& setup);
    i64 EndList(ListView::State* list, const ListRows& rows, bool itemClicked);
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
        ComponentSize Size = ComponentSize::Medium;
        f32 RowHeight = 0.0f;
        i64 FirstVisibleRow = 0;
        i64 LastVisibleRow = 0;
        u8 TriggerOpen : 1 = false;
        u8 PopupOpen : 1 = false;
        u8 ListStarted : 1 = false;
        u8 ItemOpen : 1 = false;
        u8 ItemClicked : 1 = false;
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

        TFrame& BeginTrigger()
        {
            const TFrame* active = Current();
            S_FAIL_IF(active && (active->TriggerOpen || active->PopupOpen), LOOPUI_S("Picker: BeginTrigger inside an open trigger or popup"));
            TFrame& frame = Push();
            frame.TriggerOpen = true;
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
