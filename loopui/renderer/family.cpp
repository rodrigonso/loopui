#include "loopui/pch_platform.h"
#include "loopui/renderer/family.h"
#include <array>

namespace Font
{
    namespace
    {
        using Typography::FontRole;
        using Typography::FamilyName;

        constexpr const SChar* c_generic[] = { S("system-ui"), S("emoji"), S("monospace"), S("serif") };
        constexpr u32 c_firstCustomId = 1 + LoopUI::ArrayCount(c_generic);

        const SChar* NativeName(const SChar* token)
        {
            if (!SStr_CompareIgnoreCaseAscii(token, S("sans-serif"))) return FamilyName(FontRole::UI);
            for (u32 i = 0; i < LoopUI::ArrayCount(c_generic); ++i)
                if (!SStr_CompareIgnoreCaseAscii(token, c_generic[i])) return FamilyName((FontRole)i);
            return token;
        }

        struct Entry
        {
            const SChar* Name = nullptr;
            const SChar** Names = nullptr;
            u32 Count = 0;
            u32 Next = 0;
        };

        void Parse(SArena* arena, Entry& entry)
        {
            u32 capacity = 1;
            for (const SChar* p = entry.Name; *p; ++p)
                if (*p == ',') ++capacity;
            entry.Names = SArena_PushArrayRaw<const SChar*>(arena, capacity);
            const SChar* p = entry.Name;
            while (*p)
            {
                while (*p == ',' || SChar_IsSpaceAscii(*p)) ++p;
                const SChar* start = p;
                while (*p && *p != ',') ++p;
                const SChar* end = p;
                while (end > start && SChar_IsSpaceAscii(end[-1])) --end;
                if (end - start >= 2 && (*start == '"' || *start == '\'') && *start == end[-1])
                {
                    ++start;
                    --end;
                }
                if (start == end) continue;
                if (*end)
                {
                    const size_t length = (size_t)(end - start);
                    SChar* token = SArena_PushCopy<SChar>(arena, start, length + 1);
                    token[length] = 0;
                    start = token;
                }
                entry.Names[entry.Count++] = NativeName(start);
            }
        }

        struct Families
        {
            SArena* Arena = SArena_Create({ .Name = "font families", .Reserve = 64ull << 20, .Flags = SArenaFlag::Untracked });
            SLock Lock = {};
            u32 Buckets[256] = {};

            ~Families() { SArena_Release(Arena); }

            const Entry& Get(u32 id) const
            {
                return *(const Entry*)((const byte*)Arena->Base + (id - c_firstCustomId));
            }

            u32 Intern(const SChar* name)
            {
                const u32 length = SStr_Length(name);
                u32& head = Buckets[Hash64Chars(name, length) % LoopUI::ArrayCount(Buckets)];
                for (u32 id = head; id;)
                {
                    const Entry& entry = Get(id);
                    if (SStr_Compare(entry.Name, name) == 0) return id;
                    id = entry.Next;
                }

                Entry* entry = SArena_Push<Entry>(Arena);
                entry->Name = SArena_PushCopy<SChar>(Arena, name, (size_t)length + 1);
                Parse(Arena, *entry);
                entry->Next = head;
                head = (u32)((byte*)entry - (byte*)Arena->Base) + c_firstCustomId;
                return head;
            }
        };

        Families& Pool()
        {
            static Families pool;
            return pool;
        }
    }

    Family FamilyOf(const SChar* name)
    {
        if (!name || !*name) return {};
        for (u32 i = 0; i < LoopUI::ArrayCount(c_generic); ++i)
            if (!SStr_Compare(name, c_generic[i])) return Family((FontRole)i);

        Families& pool = Pool();
        Family family;
        SLockAcquire(&pool.Lock);
        family.Id = pool.Intern(name);
        SLockRelease(&pool.Lock);
        return family;
    }

    const SChar* GetName(Family family)
    {
        if (!family) return S("");
        return family.Id < c_firstCustomId ? c_generic[family.Id - 1] : Pool().Get(family.Id).Name;
    }

    FamilyNames GetNames(Family family)
    {
        if (!family) return {};
        if (family.Id < c_firstCustomId)
        {
            static const auto names = [] {
                std::array<const SChar*, LoopUI::ArrayCount(c_generic)> result;
                for (u32 i = 0; i < result.size(); ++i) result[i] = FamilyName((FontRole)i);
                return result;
            }();
            return { &names[family.Id - 1], 1 };
        }
        const Entry& entry = Pool().Get(family.Id);
        return { entry.Names, entry.Count };
    }
}
