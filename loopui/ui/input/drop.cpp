#include "loopui/pch.h"
#include "loopui/ui/input/drop.h"

namespace Input
{
    namespace
    {
        bool StartsWithIgnoreCase(const SChar* text, const char* prefix)
        {
            for (; *prefix; ++text, ++prefix)
                if (SChar_ToLowerAscii(*text) != (SChar)*prefix) return false;
            return true;
        }
    }

    const SChar* FindHtmlImageSource(SArena* arena, const SChar* html)
    {
        if (!html) return nullptr;
        for (const SChar* at = html; *at; ++at)
        {
            if (*at != u'<' || !StartsWithIgnoreCase(at + 1, "img") || !(SChar_IsSpaceAscii(at[4]) || at[4] == u'/')) continue;
            const SChar* attribute = at + 4;
            while (*attribute && *attribute != u'>')
            {
                while (SChar_IsSpaceAscii(*attribute) || *attribute == u'/') ++attribute;
                const SChar* name = attribute;
                while (*attribute && *attribute != u'=' && *attribute != u'>' && !SChar_IsSpaceAscii(*attribute)) ++attribute;
                const bool isSource = attribute - name == 3 && StartsWithIgnoreCase(name, "src");
                while (SChar_IsSpaceAscii(*attribute)) ++attribute;
                if (*attribute != u'=') continue;
                ++attribute;
                while (SChar_IsSpaceAscii(*attribute)) ++attribute;
                const SChar quote = (*attribute == u'"' || *attribute == u'\'') ? *attribute++ : 0;
                const SChar* value = attribute;
                while (*attribute && (quote ? *attribute != quote : !SChar_IsSpaceAscii(*attribute) && *attribute != u'>')) ++attribute;
                const u32 length = (u32)(attribute - value);
                if (quote && *attribute) ++attribute;
                if (!isSource) continue;

                SChar* source = SArena_PushArrayRaw<SChar>(arena, (size_t)length + 1);
                u32 written = 0;
                struct Reference
                {
                    const char* Name;
                    SChar Character;
                };
                constexpr Reference c_references[] = { { "&amp;", u'&' }, { "&quot;", u'"' }, { "&#39;", u'\'' }, { "&apos;", u'\'' },
                    { "&lt;", u'<' }, { "&gt;", u'>' } };
                for (u32 i = 0; i < length;)
                {
                    bool replaced = false;
                    if (value[i] == u'&')
                    {
                        for (const Reference& reference : c_references)
                        {
                            const u32 size = (u32)strlen(reference.Name);
                            if (i + size > length || !StartsWithIgnoreCase(value + i, reference.Name)) continue;
                            source[written++] = reference.Character;
                            i += size;
                            replaced = true;
                            break;
                        }
                    }
                    if (!replaced) source[written++] = value[i++];
                }
                source[written] = 0;
                return source;
            }
        }
        return nullptr;
    }
}
