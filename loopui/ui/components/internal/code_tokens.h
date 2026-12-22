#pragma once
#include "loopui/core/types/schar.h"

namespace UI::CodeTokens
{
    enum class Kind : u8 { Keyword, String, Number, Comment, Added, Removed };

    struct Token
    {
        Kind Kind = Kind::Keyword;
        u32 Start = 0;
        u32 End = 0;
    };

    struct Language;
    const Language* Find(const SChar* name, u32 length);

    struct Reader
    {
        const Language* Language = nullptr;
        const SChar* Text = nullptr;
        u32 Position = 0;
        u32 End = 0;
        u32 Column = 0;

        bool AtLineStart = true;
        bool InTag = false;
        SChar Before = 0;
        u32 Unclosed[4] = {};

        bool Next(Token* token);
    };
}
