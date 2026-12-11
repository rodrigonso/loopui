#include "loopui/pch.h"
#include "loopui/ui/components/composites/pickers/tree_select.h"
#include "loopui/ui/components/composites/internal/filter_core.h"
#include "loopui/ui/components/composites/internal/picker_core.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/internal/state_pool.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI::TreeSelect
{
    struct State
    {
        Overlay::FlyoutState Core = {};
        TreeView::State* Tree = nullptr;
        TextInput::State* Search = nullptr;
        FilterCore::Session SearchSession = {};
        u64 SelectedNodeID = 0;
    };

    namespace
    {
        constexpr f32 c_defaultWidthEm = 16.0f;

        void DestroyState(State* state)
        {
            Overlay::Reset(&state->Core);
            TreeView::ReleaseState(state->Tree);
            if (state->Search) TextInput::ReleaseState(state->Search);
        }

        UI::Internal::StatePool<State, DestroyState> g_statePool("UI::TreeSelect::State");

        i64 FindNodeIndex(const Params& params, u64 nodeID)
        {
            if (nodeID == 0 || !params.Nodes) return -1;
            for (i64 i = 0; i < params.NodeCount; ++i)
            {
                if (params.Nodes[i].ID == nodeID) return i;
            }
            return -1;
        }

        SString ResolveTriggerLabel(const Params& params, u64 selectedID, bool showPath)
        {
            if (selectedID == 0 || !params.LabelAt || !params.Nodes || params.NodeCount <= 0) return {};

            const i64 idx = FindNodeIndex(params, selectedID);
            if (idx < 0) return {};
            if (!showPath) return CopyFrameString(params.LabelAt(idx, params.LabelContext));

            constexpr u32 c_maxDepth = 32;
            i64 chain[c_maxDepth];
            u32 depth = 0;
            i64 cur = idx;
            while (cur >= 0 && depth < c_maxDepth)
            {
                chain[depth++] = cur;
                const u64 parentID = params.Nodes[cur].ParentID;
                if (parentID == 0) break;
                const i64 parentIdx = FindNodeIndex(params, parentID);
                if (parentIdx == cur) break;
                cur = parentIdx;
            }

            u32 totalLen = 0;
            for (u32 k = 0; k < depth; ++k)
            {
                totalLen += SString_Length(params.LabelAt(chain[k], params.LabelContext));
                if (k + 1 < depth) totalLen += 3;
            }

            SString out = SString_MakeEmpty(GetArena(), totalLen + 1);
            for (u32 k = depth; k > 0; --k)
            {
                const SString part = params.LabelAt(chain[k - 1], params.LabelContext);
                if (!SString_IsEmpty(part)) SString_InsertRange(out, SString_Length(out), SString_Cstr(part), SString_Length(part));
                if (k > 1) SString_InsertRange(out, SString_Length(out), S(" / "), 3);
            }
            return out;
        }

        struct FilteredTree
        {
            const Node* Nodes = nullptr;
            const i64* OriginalIndices = nullptr;
            i64 Count = 0;
        };

        FilteredTree FilterNodes(const Params& params, SString query)
        {
            FilteredTree out = {};
            if (!params.Nodes || params.NodeCount <= 0 || !params.LabelAt) return out;

            u8* keep = SArena_PushArray<u8>(GetArena(), (u64)params.NodeCount);
            for (i64 i = 0; i < params.NodeCount; ++i)
            {
                if (!SString_ContainsIgnoreCaseAscii(params.LabelAt(i, params.LabelContext), query)) continue;
                keep[i] = 1;
                u64 parentID = params.Nodes[i].ParentID;
                u32 hops = 0;
                while (parentID != 0 && hops < 64)
                {
                    const i64 parentIdx = FindNodeIndex(params, parentID);
                    if (parentIdx < 0 || keep[parentIdx]) break;
                    keep[parentIdx] = 1;
                    parentID = params.Nodes[parentIdx].ParentID;
                    ++hops;
                }
            }

            i64 count = 0;
            for (i64 i = 0; i < params.NodeCount; ++i)
            {
                if (keep[i]) ++count;
            }
            if (count == 0) return out;

            Node* nodes = SArena_PushArrayRaw<Node>(GetArena(), (u64)count);
            i64* orig = SArena_PushArrayRaw<i64>(GetArena(), (u64)count);
            i64 pos = 0;
            for (i64 i = 0; i < params.NodeCount; ++i)
            {
                if (!keep[i]) continue;
                nodes[pos] = params.Nodes[i];
                orig[pos] = i;
                ++pos;
            }
            out.Nodes = nodes;
            out.OriginalIndices = orig;
            out.Count = count;
            return out;
        }

        struct FilteredLabelCtx
        {
            LabelFn BaseFn = nullptr;
            void* BaseCtx = nullptr;
            const i64* OriginalIndices = nullptr;
        };

        SString FilteredLabelAt(i64 index, void* ctx)
        {
            const auto* c = static_cast<const FilteredLabelCtx*>(ctx);
            return c->BaseFn(c->OriginalIndices[index], c->BaseCtx);
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 6);
        Json::ObjectSet(arena, &value, S("selectedNodeID"), Json::MakeNumber((f64)data.SelectedNodeID));
        Json::ObjectSet(arena, &value, S("count"), Json::MakeNumber((f64)data.Count));
        Json::ObjectSet(arena, &value, S("expanded"), Json::MakeBool(data.Expanded));
        Json::ObjectSet(arena, &value, S("selectedLabel"), CaptureString(arena, data.SelectedLabel));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        Json::ObjectSet(arena, &value, S("searchText"), CaptureString(arena, data.SearchText));
        return value;
    }

    State* MakeState()
    {
        State* state = g_statePool.Alloc();
        state->Tree = TreeView::MakeState();
        return state;
    }

    void ReleaseState(State* state) { g_statePool.Free(state); }

    u64 SelectedNodeID(const State* state) { return state ? state->SelectedNodeID : 0; }

    void SetSelectedNodeID(State* state, u64 nodeID)
    {
        if (!state) return;
        state->SelectedNodeID = nodeID;
        if (nodeID != 0) TreeView::RevealNode(state->Tree, nodeID, true);
        else TreeView::ClearSelection(state->Tree);
    }

    bool IsOpen(const State* state) { return state && Overlay::IsOpen(&state->Core); }

    void Open(State* state)
    {
        if (!state || Overlay::IsShowing(&state->Core)) return;
        Overlay::Open(&state->Core);
        if (state->SelectedNodeID != 0) TreeView::RevealNode(state->Tree, state->SelectedNodeID, true);
    }

    void Close(State* state)
    {
        if (!state) return;
        Overlay::Close(&state->Core);
        state->SearchSession = {};
        if (state->Search) TextInput::Clear(state->Search);
    }

    bool IsExpanded(const State* state, u64 nodeID) { return state && TreeView::IsExpanded(state->Tree, nodeID); }

    void SetExpanded(State* state, u64 nodeID, bool expanded)
    {
        if (state) TreeView::SetExpanded(state->Tree, nodeID, expanded);
    }

    void ExpandAll(State* state)
    {
        if (state) TreeView::ExpandAll(state->Tree);
    }

    void CollapseAll(State* state)
    {
        if (state) TreeView::CollapseAll(state->Tree);
    }

    SString SearchText(const State* state) { return state && state->Search ? TextInput::Text(state->Search) : SString{}; }

    void ClearSearch(State* state)
    {
        if (state && state->Search) TextInput::Clear(state->Search);
    }

    Result Build(const SChar* id, State* state, const Params& params, const Options& options)
    {
        S_FAIL_IF(!id || !id[0]);
        S_FAIL_IF(!state);

        const ComponentSize size = EffectiveComponentSize(options._Size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        const f32 rowHeight = TreeView::DefaultRowHeight(size);

        SString selectedLabel = !SString_IsEmpty(options._SelectedLabel)
                                    ? CopyFrameString(options._SelectedLabel)
                                    : ResolveTriggerLabel(params, state->SelectedNodeID, options._ShowPath != 0);

        const ButtonOptions btnOpts = PickerCore::TriggerOptions(options, size, options._Style, SizePixels(Em(c_defaultWidthEm)), options._Status);
        Element& triggerElement = BeginButton<Result>(id, btnOpts);
        const u16 fontSize = PickerCore::FontSize(btnOpts);
        if (SString_IsEmpty(selectedLabel) && !SString_IsEmpty(options._Placeholder))
        {
            PickerCore::Placeholder(options._Placeholder, fontSize);
        }
        else
        {
            PickerCore::Label(selectedLabel, fontSize, PickerCore::TextColor(btnOpts, triggerElement), btnOpts);
        }
        bool clearClicked = false;
        if (options._Clearable && !disabled && state->SelectedNodeID != 0) clearClicked = PickerCore::ClearButton(fontSize);
        if (options._ShowChevron) PickerCore::TrailingIcon(IconId::ChevronDown, fontSize);
        const ElementResult triggerResult = EndButton();

        Result result = {};
        result.SelectedNodeID = state->SelectedNodeID;

        if (!disabled && (clearClicked || PickerCore::TakeClear(triggerResult, !options._Clearable, state->SelectedNodeID != 0)))
        {
            state->SelectedNodeID = 0;
            TreeView::ClearSelection(state->Tree);
            selectedLabel = {};
            result.SelectedNodeID = 0;
            result.SelectionChanged = true;
            result.Cleared = true;
            Close(state);
        }
        else
        {
            if (PickerCore::TakeToggle(triggerResult, &state->Core, disabled) == PickerCore::Toggle::Opened) Open(state);

            if (!Overlay::IsShowing(&state->Core) && !disabled && triggerResult.Navigate.Valid && triggerResult.Navigate.DeltaY != 0)
            {
                Open(state);
            }
        }

        const bool searchable = options._Searchable && params.LabelAt != nullptr;
        Overlay::FlyoutParams coreParams = PickerCore::FlyoutParams(triggerResult, options._Anchor);
        const Rect32 screenAnchor = coreParams.AnchorRect;
        const u16 flyoutW = (u16)max(1, screenAnchor.Right - screenAnchor.Left);

        i64 visibleRows = params.NodeCount < (i64)params.PopupMaxRows ? params.NodeCount : (i64)params.PopupMaxRows;
        if (visibleRows < 1) visibleRows = 1;
        const i32 listInset = 2 * (i32)CollectionSurfaceInset(size);

        const Overlay::FlyoutOptions flyoutOptions = Overlay::SurfaceDefaults(size).Column().Padding(Padding(0)).Gap(0);
        const Edges surfaceBorder = flyoutOptions.Layout.Border.Or(Border(0));
        const Edges surfacePadding = flyoutOptions.Layout.Padding.Or(Padding(0));
        const i32 surfaceFrame = (i32)surfaceBorder.Top + (i32)surfaceBorder.Bottom + (i32)surfacePadding.Top + (i32)surfacePadding.Bottom;
        const i32 searchHeight = searchable ? (i32)ControlMinHeight(size).Value + 1 : 0;
        const i32 desiredH = max(1, (i32)(visibleRows * rowHeight) + listInset + surfaceFrame + searchHeight);

        coreParams.Width = flyoutW;
        coreParams.MinWidth = Overlay::DefaultMinWidth();
        coreParams.Height = (u16)min(desiredH, (i32)UINT16_MAX);

        SString searchText = {};

        Overlay::BeginFlyout(Overlay::SuffixedID(id, S("_flyout")), &state->Core, coreParams, flyoutOptions);
        if (Overlay::AcceptsContent(&state->Core))
        {
            bool searchActive = false;
            bool searchSubmitted = false;
            Input::NavigateInfo searchNavigate = {};
            FilteredTree filtered = {};
            FilteredLabelCtx filteredCtx = {};

            if (searchable)
            {
                if (!state->Search) state->Search = TextInput::MakeState(128);
                if (Overlay::IsFreshOpen(&state->Core)) state->SearchSession.FocusRequested = true;

                const FilterCore::Result bar = FilterCore::Build(S("__ts_search"), state->Search, &state->SearchSession,
                    {
                        .Size = size,
                        .Placeholder = options._SearchPlaceholder ? options._SearchPlaceholder : S("Search..."),
                        .LeadingIcon = IconId::Search,
                        .Radius = BorderRadius(0),
                        .Clearable = true,
                        .AutoFocus = true,
                        .SuppressKeyboardFocusRing = true,
                    });

                const SString query = TextInput::Text(state->Search);
                searchText = CopyFrameString(query);
                if (!SString_IsEmpty(query))
                {
                    searchActive = true;
                    filtered = FilterNodes(params, query);
                    filteredCtx = { params.LabelAt, params.LabelContext, filtered.OriginalIndices };
                }

                if (bar.Input.Cancelled) Close(state);
                searchNavigate = bar.Navigate;
                if (bar.Input.Submitted) searchSubmitted = true;
            }

            const Node* activeNodes = searchActive ? filtered.Nodes : params.Nodes;
            const i64 activeCount = searchActive ? filtered.Count : params.NodeCount;

            if (activeCount == 0)
            {
                BeginContainer(S("__ts_empty"),
                    ElementOptions{}.Width(SizeFill()).Height(SizeFill()).FlexGrow(1).AlignItems(AlignItems::Center).JustifyContent(JustifyContent::Center));
                Text(S("__label"), SString_Literal(GetArena(), S("No matches")),
                    TextOptions{}.FontColor(Theme::GetColor(Theme::ColorToken::TextMuted)).TextWrap(TextWrap::NoWrap));
                EndContainer();
            }
            else
            {
                TreeView::Params tvParams = {};
                tvParams.Nodes = activeNodes;
                tvParams.NodeCount = activeCount;
                tvParams.NodesRevision = searchActive ? 0 : params.NodesRevision;
                tvParams.RowHeight = rowHeight;
                tvParams.ForceExpanded = searchActive ? 1u : 0u;
                tvParams.LabelAt = searchActive ? FilteredLabelAt : params.LabelAt;
                tvParams.LabelContext = searchActive ? (void*)&filteredCtx : params.LabelContext;

                TreeView::Begin(S("__ts_tree"), state->Tree, tvParams,
                    TreeView::Options{}
                        .Width(SizeFill())
                        .Height(SizeFill())
                        .FlexGrow(1)
                        .Border(Border(0))
                        .BackgroundColor(Color{})
                        .BorderRadius(BorderRadius(0))
                        .SuppressKeyboardFocusRing()
                        .Size(size));

                if (!searchable && Overlay::IsFreshOpen(&state->Core)) TreeView::RequestFocus(state->Tree);
                if (searchNavigate.Valid) TreeView::Navigate(state->Tree, searchNavigate);

                const i64 firstRow = TreeView::FirstVisibleRow(state->Tree);
                const i64 lastRow = TreeView::LastVisibleRow(state->Tree);
                u64 activatedNodeID = 0;
                bool activatedHasChildren = false;
                bool activatedIsExpanded = false;

                for (i64 row = firstRow; row <= lastRow; ++row)
                {
                    const TreeView::RowInfo info = TreeView::Row(state->Tree, row);
                    if (info.NodeID == 0) break;

                    const i64 origIdx = searchActive ? filtered.OriginalIndices[info.NodeIndex] : info.NodeIndex;
                    const SString label = params.LabelAt ? CopyFrameString(params.LabelAt(origIdx, params.LabelContext)) : SString{};

                    TreeView::BeginRow(state->Tree);
                    Text(S("__label"), label,
                        TextOptions{}
                            .Width(SizeFill())
                            .FlexGrow(1)
                            .FontSize(fontSize)
                            .FontColor(Theme::GetColor(Theme::ColorToken::Text))
                            .TextOverflow(Renderer::TextOverflow::Ellipsis)
                            .TextWrap(TextWrap::NoWrap));
                    const ElementResult rowRes = TreeView::EndRow(state->Tree);
                    if (rowRes.Activated() && activatedNodeID == 0)
                    {
                        activatedNodeID = info.NodeID;
                        activatedHasChildren = info.HasChildren != 0;
                        activatedIsExpanded = info.IsExpanded != 0;
                    }
                }

                const TreeView::Result treeResult = TreeView::End(state->Tree);

                u64 commitNodeID = 0;
                if (!treeResult.Toggled)
                {
                    if (activatedNodeID != 0)
                    {
                        if (!options._SelectParents && activatedHasChildren)
                        {
                            TreeView::SetExpanded(state->Tree, activatedNodeID, !activatedIsExpanded);
                        }
                        else
                        {
                            commitNodeID = activatedNodeID;
                        }
                    }
                    else if (searchSubmitted || treeResult.Activated())
                    {
                        const u64 cursorID = TreeView::CursorNodeID(state->Tree);
                        if (cursorID != 0)
                        {
                            const i64 cIdx = FindNodeIndex(params, cursorID);
                            const bool isParent = cIdx >= 0 && params.Nodes[cIdx].HasChildren != 0;
                            if (!options._SelectParents && isParent)
                            {
                                TreeView::SetExpanded(state->Tree, cursorID, !TreeView::IsExpanded(state->Tree, cursorID));
                            }
                            else
                            {
                                commitNodeID = cursorID;
                            }
                        }
                    }
                }

                if (commitNodeID != 0)
                {
                    state->SelectedNodeID = commitNodeID;
                    result.SelectedNodeID = commitNodeID;
                    result.SelectionChanged = true;
                    selectedLabel = !SString_IsEmpty(options._SelectedLabel)
                                        ? CopyFrameString(options._SelectedLabel)
                                        : ResolveTriggerLabel(params, state->SelectedNodeID, options._ShowPath != 0);
                    Close(state);
                }
            }
        }
        const Overlay::FlyoutResult flyoutResult = Overlay::EndFlyout(&state->Core);
        if (flyoutResult.Closed)
        {
            state->SearchSession = {};
            if (state->Search) TextInput::Clear(state->Search);
        }

        result.Closed = flyoutResult.Closed;
        triggerElement.DataAs<Result>() = { state->SelectedNodeID, params.NodeCount, IsOpen(state), selectedLabel, options._Status, searchText };
        static_cast<ElementResult&>(result) = triggerResult;
        return result;
    }
}
