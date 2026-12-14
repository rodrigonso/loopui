#include "loopui/pch_platform.h"
#include "loopui/platform/text/text.h"
#include <array>
#include <iterator>

namespace Font
{
    namespace
    {
        using Renderer::Typography::FontRole;
        using Renderer::Typography::FamilyName;

        constexpr const SChar* c_generic[] = { S("system-ui"), S("emoji"), S("monospace"), S("serif") };
        constexpr u32 c_firstCustomId = 1 + std::size(c_generic);

        const SChar* NativeName(const SChar* token)
        {
            if (!SStr_CompareIgnoreCaseAscii(token, S("sans-serif"))) return FamilyName(FontRole::UI);
            for (u32 i = 0; i < std::size(c_generic); ++i)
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
            u32 count = 1;
            for (const SChar* p = entry.Name; *p; ++p)
                if (*p == ',') ++count;
            entry.Names = SArena_PushArrayRaw<const SChar*>(arena, count);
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
                u32& head = Buckets[Hash64Chars(name, length) % std::size(Buckets)];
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

    Family::Family(const SChar* name)
    {
        if (!name || !*name) return;
        for (u32 i = 0; i < std::size(c_generic); ++i)
            if (!SStr_Compare(name, c_generic[i]))
            {
                Id = i + 1;
                return;
            }
        Families& pool = Pool();
        SLockAcquire(&pool.Lock);
        Id = pool.Intern(name);
        SLockRelease(&pool.Lock);
    }

    const SChar* Family::Name() const
    {
        if (!Id) return S("");
        return Id < c_firstCustomId ? c_generic[Id - 1] : Pool().Get(Id).Name;
    }

    FamilyNames Family::Names() const
    {
        if (!Id) return {};
        if (Id < c_firstCustomId)
        {
            static const auto names = [] {
                std::array<const SChar*, std::size(c_generic)> result;
                for (u32 i = 0; i < result.size(); ++i) result[i] = FamilyName((FontRole)i);
                return result;
            }();
            return { &names[Id - 1], 1 };
        }
        const Entry& entry = Pool().Get(Id);
        return { entry.Names, entry.Count };
    }
}
