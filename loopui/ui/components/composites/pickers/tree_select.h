#pragma once
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/core/types/sstring.h"

namespace UI::TreeSelect
{
    struct State;

    using Node = TreeView::Node;
    using LabelFn = TreeView::LabelFn;

    State* MakeState();
    void ReleaseState(State* state);

    u64 SelectedNodeID(const State* state);
    void SetSelectedNodeID(State* state, u64 nodeID);

    bool IsOpen(const State* state);
    void Open(State* state);
    void Close(State* state);

    bool IsExpanded(const State* state, u64 nodeID);
    void SetExpanded(State* state, u64 nodeID, bool expanded);
    void ExpandAll(State* state);
    void CollapseAll(State* state);

    SString SearchText(const State* state);
    void ClearSearch(State* state);

    struct Params
    {
        const Node* Nodes = nullptr;
        i64 NodeCount = 0;
        u64 NodesRevision = 0;
        f32 PopupMaxRows = 8;
        LabelFn LabelAt = nullptr;
        void* LabelContext = nullptr;
    };

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        SString _SelectedLabel = {};
        SString _Placeholder = {};
        const SChar* _SearchPlaceholder = nullptr;
        Overlay::Anchor _Anchor = Overlay::Anchor::Auto;
        FieldStyle _Style = FieldStyle::Outlined;
        ValidationState _Status = ValidationState::None;
        u8 _ShowChevron : 1 = true;
        u8 _Clearable : 1 = false;
        u8 _Searchable : 1 = false;
        u8 _ShowPath : 1 = false;
        u8 _SelectParents : 1 = true;

        Options& SelectedLabel(SString l)
        {
            _SelectedLabel = l;
            return *this;
        }
        Options& Placeholder(SString p)
        {
            _Placeholder = p;
            return *this;
        }
        Options& Bare(bool v = true)
        {
            _Style = v ? FieldStyle::Bare : FieldStyle::Outlined;
            return *this;
        }
        Options& Status(ValidationState s)
        {
            _Status = s;
            return *this;
        }
        Options& ShowChevron(bool v = true)
        {
            _ShowChevron = v;
            return *this;
        }
        Options& Clearable(bool v = true)
        {
            _Clearable = v;
            return *this;
        }
        Options& Anchor(Overlay::Anchor a)
        {
            _Anchor = a;
            return *this;
        }
        Options& Searchable(bool v = true)
        {
            _Searchable = v;
            return *this;
        }
        Options& SearchPlaceholder(const SChar* p)
        {
            _SearchPlaceholder = p;
            return *this;
        }
        Options& ShowPath(bool v = true)
        {
            _ShowPath = v;
            return *this;
        }
        Options& SelectParents(bool v = true)
        {
            _SelectParents = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("treeSelect");
        struct Data
        {
            u64 SelectedNodeID = 0;
            i64 Count = 0;
            bool Expanded = false;
            SString SelectedLabel = {};
            ValidationState Status = ValidationState::None;
            SString SearchText = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u64 SelectedNodeID = 0;
        u8 SelectionChanged : 1 = false;
        u8 Cleared : 1 = false;
        u8 Closed : 1 = false;
    };

    Element& BeginTrigger(const SChar* id, State* state, const Params& params, const Options& options = {});
    SString SelectedLabel(const State* state);
    ElementResult EndTrigger(State* state);
    ElementResult BuildTrigger(const SChar* id, State* state, const Params& params, const Options& options = {});

    Element& Begin(const SChar* id, State* state);
    bool AcceptsContent(const State* state);
    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    TreeView::RowInfo Row(const State* state, i64 row);
    Element& BeginItem(State* state, i64 row);
    ElementResult EndItem(State* state);
    ElementResult BuildItem(State* state, i64 row, SString label);
    Result End(State* state);

    Result Build(const SChar* id, State* state, const Params& params, const Options& options = {});
}
