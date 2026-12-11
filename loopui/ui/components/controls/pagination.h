#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI
{
    struct PaginationOptions : OptionsBase<PaginationOptions, OptionCap::TextControl>
    {
        u32 _SiblingCount = 1;
        u32 _BoundaryCount = 1;
        u8 _ShowEdges : 1 = false;
        u8 _Compact : 1 = false;

        PaginationOptions& SiblingCount(u32 count)
        {
            _SiblingCount = count;
            return *this;
        }
        PaginationOptions& BoundaryCount(u32 count)
        {
            _BoundaryCount = count;
            return *this;
        }
        PaginationOptions& ShowEdges(bool v = true)
        {
            _ShowEdges = v;
            return *this;
        }
        PaginationOptions& Compact(bool v = true)
        {
            _Compact = v;
            return *this;
        }
    };

    struct PaginationResult : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("pagination");
        struct Data
        {
            u32 Page = 1;
            u32 PageCount = 1;
            bool Compact = false;
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u32 Page = 1;
        u8 Changed : 1 = false;
    };

    PaginationResult Pagination(const SChar* id, u32 currentPage, u32 pageCount, const PaginationOptions& options = {});
}
