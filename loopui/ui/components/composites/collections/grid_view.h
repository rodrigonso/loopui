#pragma once
#include "loopui/ui/ui.h"
#include "loopui/ui/components/composites/collections/collections.h"

namespace UI::GridView
{
    struct State;

    State* MakeState();
    void ReleaseState(State* state);
    u64 CursorKey(const State* state);
    i64 CursorIndex(const State* state);
    void SetCursorKey(State* state, u64 key);
    void RevealKey(State* state, u64 key, bool select = true);
    void RequestFocus(State* state);
    bool IsSelected(const State* state, u64 key);
    void SelectOnlyItem(State* state, u64 key);
    i64 SelectionCount(const State* state);
    void ClearSelection(State* state);
    void SelectAll(State* state);

    i64 FirstVisibleRow(const State* state);
    i64 LastVisibleRow(const State* state);
    i64 FirstVisibleItem(const State* state);
    i64 LastVisibleItem(const State* state);
    u32 ColumnCount(const State* state);
    f32 ScrollPixels(const State* state);

    struct ItemInfo
    {
        u64 Key = 0;
        u8 Selectable : 1 = true;
    };

    struct Params
    {
        // Unique nonzero keys. Omit the array for implicit keys 1..ItemCount.
        const ItemInfo* Items = nullptr;
        i64 ItemCount = 0;
        // A nonzero revision lets the view reuse the same array until it changes.
        u64 ItemsRevision = 0;
        // With a width, Columns caps the number that fit. Otherwise it fixes the count.
        u16 Columns = 0;
        u16 MinItemWidth = 0;
        u16 ItemWidth = 0;
        u16 ItemHeight = 0;
        u16 Gap = 0;
        u8 MultiSelect : 1 = false;
        u8 RowSnap : 1 = false;
    };

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        bool _Bare = false;
        Options& Bare(bool v = true) { _Bare = v; return *this; }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("gridView");
        struct Data : Collections::ViewData
        {
            u32 Columns = 0;
            i64 FirstVisibleItem = 0;
            i64 LastVisibleItem = 0;
            i64 CursorIndex = -1;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
        i64 ActivatedIndex = -1;
    };

    struct ItemResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("gridViewItem");
        struct Data
        {
            u64 Key = 0;
            i64 Index = 0;
            bool Current = false;
            bool Selected = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);
    };

    Element& Begin(const SChar* id, State* state, const Params& params, const Options& options = {});
    Result End(State* state);

    // Build [FirstVisibleItem, LastVisibleItem) once, in order.
    Element& BeginItem(State* state, i64 index, const ElementOptions& options = {});
    ItemResult EndItem(State* state);
    ItemResult BuildItem(State* state, i64 index, SString label, const ElementOptions& options = {});
}
