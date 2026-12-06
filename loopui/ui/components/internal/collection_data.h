#pragma once
#include "loopui/ui/ui.h"

namespace UI::Collections
{
    inline Json::Value CaptureKey(SArena* arena, u64 key)
    {
        SChar text[21] = {};
        SStr_Format(text, LOOPUI_S("%llu"), (unsigned long long)key);
        return Json::MakeString(arena, text);
    }

    struct ViewData
    {
        i64 Count = 0;
        i64 FirstVisibleRow = 0;
        i64 LastVisibleRow = 0;
        u64 CursorKey = 0;
        i64 SelectionCount = 0;
    };

    inline Json::Value CaptureView(const ViewData& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 5);
        Json::ObjectSet(arena, &value, LOOPUI_S("count"), Json::MakeNumber((f64)data.Count));
        Json::ObjectSet(arena, &value, LOOPUI_S("firstVisibleRow"), Json::MakeNumber((f64)data.FirstVisibleRow));
        Json::ObjectSet(arena, &value, LOOPUI_S("lastVisibleRow"), Json::MakeNumber((f64)data.LastVisibleRow));
        Json::ObjectSet(arena, &value, LOOPUI_S("cursorKey"), data.CursorKey ? CaptureKey(arena, data.CursorKey) : Json::MakeNull());
        Json::ObjectSet(arena, &value, LOOPUI_S("selectionCount"), Json::MakeNumber((f64)data.SelectionCount));
        return value;
    }

    struct RowResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("collectionRow");
        struct Data
        {
            u64 Key = 0;
            i64 Index = 0;
            bool Selected = false;
            bool Expanded = false;
            u32 Depth = 0;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena)
        {
            Json::Value value = Json::MakeObject(arena, 5);
            Json::ObjectSet(arena, &value, LOOPUI_S("key"), CaptureKey(arena, data.Key));
            Json::ObjectSet(arena, &value, LOOPUI_S("index"), Json::MakeNumber((f64)data.Index));
            Json::ObjectSet(arena, &value, LOOPUI_S("selected"), Json::MakeBool(data.Selected));
            Json::ObjectSet(arena, &value, LOOPUI_S("expanded"), Json::MakeBool(data.Expanded));
            Json::ObjectSet(arena, &value, LOOPUI_S("depth"), Json::MakeNumber(data.Depth));
            return value;
        }
    };
}
