#include "loopui/pch.h"
#include "harness/crash.h"
#include "harness/common.h"
#include "harness/platform.h"
#include "loopui/automation/protocol_internal.h"
#include "loopui/platform/filesystem/filesystem.h"

namespace Harness
{
    namespace
    {
        constexpr u32 c_maxFrames = 64;
        constexpr u32 c_shownFrames = 24;

        bool ParseHex(const SChar* text, u64* value)
        {
            if (!text || text[0] != u'0' || text[1] != u'x' || !text[2]) return false;
            u64 result = 0;
            for (const SChar* c = text + 2; *c; ++c)
            {
                const SChar digit = SChar_ToLowerAscii(*c);
                if (digit >= u'0' && digit <= u'9') result = result * 16 + (u64)(digit - u'0');
                else if (digit >= u'a' && digit <= u'f') result = result * 16 + (u64)(digit - u'a' + 10);
                else return false;
            }
            *value = result;
            return true;
        }

        const SChar* StringField(const Json::Value* object, const SChar* name)
        {
            const auto* value = Field(object, name);
            return String(value) ? Json::AsString(value) : S("");
        }

        bool StartsWith(const SChar* text, const SChar* part)
        {
            for (; *part; ++text, ++part)
                if (*text != *part) return false;
            return true;
        }

        const SChar* LastComponent(const SChar* path)
        {
            const SChar* last = path;
            for (const SChar* c = path; *c; ++c)
                if (*c == u'/' || *c == u'\\') last = c + 1;
            return last;
        }

        struct Text
        {
            SArena* Arena;
            SChar* Chars;
            u32 Capacity;
            u32 Length = 0;

            Text(SArena* arena, u32 capacity) : Arena(arena), Chars(SArena_PushArrayRaw<SChar>(arena, (size_t)capacity + 1)), Capacity(capacity)
            {
                Chars[0] = 0;
            }
            void Add(const SChar* text)
            {
                for (; text && *text && Length < Capacity; ++text) Chars[Length++] = *text;
                Chars[Length] = 0;
            }
            void AddPath(const SChar* path)
            {
                for (; path && *path && Length < Capacity; ++path) Chars[Length++] = *path == u'\\' ? u'/' : *path;
                Chars[Length] = 0;
            }
            void AddNumber(u64 value, bool hex)
            {
                SChar digits[24];
                SStr_Format(digits, hex ? S("0x%llx") : S("%llu"), (unsigned long long)value);
                Add(digits);
            }
            Json::Value Value() const { return Json::MakeString(Arena, Chars); }
        };

        void AddSource(Text& text, const CrashSources& sources, const SChar* file, u32 line)
        {
            const SChar* rest = file;
            if (!Under(file, sources.App, &rest)) Under(file, sources.Root, &rest);
            text.AddPath(rest);
            text.Add(S(":"));
            text.AddNumber(line, false);
        }

        bool IsAppCode(const CrashSources& sources, const SChar* file)
        {
            if (!file || (!Under(file, sources.App, nullptr) && !Under(file, sources.Root, nullptr))) return false;
            for (u32 i = 0; i < sources.FrameworkCount; ++i)
                if (Under(file, sources.Framework[i], nullptr)) return false;
            return true;
        }

        void CopyString(SArena* arena, const Json::Value& report, const SChar* from, Json::Value* crash, const SChar* to)
        {
            const auto* value = Json::Get(&report, from);
            if (String(value) && Json::AsString(value)[0]) Json::ObjectSet(arena, crash, to, *value);
        }
    }

    bool ReadCrash(SArena* arena, const SChar* path, const CrashSources& sources, Json::Value* crash)
    {
        byte* data = nullptr;
        u64 size = 0;
        Json::Value report;
        if (!path || !FileSystem::ReadEntireFile(path, arena, &data, &size, 1 << 20)) return false;
        while (size && (data[size - 1] == '\n' || data[size - 1] == '\r')) --size;
        if (!Automation::Protocol::Decode(arena, (const char*)data, (u32)size, &report) || !Json::IsObject(&report)) return false;

        *crash = Json::MakeObject(arena, 16);
        CopyString(arena, report, S("kind"), crash, S("kind"));
        CopyString(arena, report, S("message"), crash, S("message"));
        CopyString(arena, report, S("expression"), crash, S("expression"));
        const auto* file = Json::Get(&report, S("file"));
        const auto* line = Json::Get(&report, S("line"));
        if (String(file) && line && Json::IsNumber(line))
        {
            Text check(arena, 300);
            check.Add(Json::AsString(file));
            check.Add(S(":"));
            check.AddNumber((u64)line->NumberValue, false);
            Json::ObjectSet(arena, crash, S("check"), check.Value());
        }
        const auto* address = Json::Get(&report, S("address"));
        if (String(address))
        {
            const auto* access = Json::Get(&report, S("access"));
            Text detail(arena, 64);
            detail.Add(String(access) ? Json::AsString(access) : S("address"));
            detail.Add(String(access) ? S(" of ") : S(" "));
            detail.Add(Json::AsString(address));
            Json::ObjectSet(arena, crash, S("detail"), detail.Value());
        }
        if (Is(StringField(&report, S("kind")), S("exception"))) CopyString(arena, report, S("code"), crash, S("code"));
        CopyString(arena, report, S("region"), crash, S("memory"));

        Json::ObjectSet(arena, crash, S("at"), Json::MakeNull());
        CopyString(arena, report, S("thread"), crash, S("thread"));
        if (const auto* frame = Json::Get(&report, S("frame")); frame && Json::IsNumber(frame)) Json::ObjectSet(arena, crash, S("frame"), *frame);
        CopyString(arena, report, S("phase"), crash, S("phase"));
        CopyString(arena, report, S("element"), crash, S("element"));
        CopyString(arena, report, S("parent"), crash, S("parent"));
        CopyString(arena, report, S("command"), crash, S("after"));

        const auto* frames = Json::Get(&report, S("frames"));
        const auto* modules = Json::Get(&report, S("modules"));
        const u32 frameCount = frames && Json::IsArray(frames) ? (frames->ArrayValue.Count < c_maxFrames ? frames->ArrayValue.Count : c_maxFrames) : 0;
        const u32 moduleCount = modules && Json::IsArray(modules) ? modules->ArrayValue.Count : 0;
        u64 addresses[c_maxFrames] = {};
        u32 moduleOf[c_maxFrames];
        Platform::Symbol symbols[c_maxFrames] = {};
        for (u32 i = 0; i < frameCount; ++i)
        {
            const auto* frame = &frames->ArrayValue.Items[i];
            ParseHex(StringField(frame, S("address")), &addresses[i]);
            const auto* module = Field(frame, S("module"));
            moduleOf[i] = module && Json::IsNumber(module) && module->NumberValue >= 0 && module->NumberValue < moduleCount ? (u32)module->NumberValue : UINT32_MAX;
        }
        for (u32 m = 0; m < moduleCount; ++m)
        {
            const auto* module = &modules->ArrayValue.Items[m];
            u64 base = 0;
            u64 inModule[c_maxFrames];
            Platform::Symbol named[c_maxFrames];
            u32 count = 0;
            for (u32 i = 0; i < frameCount; ++i)
                if (moduleOf[i] == m) inModule[count++] = addresses[i];
            if (!count || !ParseHex(StringField(module, S("base")), &base)) continue;
            Platform::Symbolize(StringField(module, S("path")), base, inModule, count, arena, named);
            count = 0;
            for (u32 i = 0; i < frameCount; ++i)
                if (moduleOf[i] == m) symbols[i] = named[count++];
        }

        u32 first = 0;
        while (first < frameCount && symbols[first].Function && StartsWith(symbols[first].Function, S("Crash::"))) ++first;

        u32 shown = frameCount - first < c_shownFrames ? frameCount - first : c_shownFrames;
        for (u32 i = first; i < first + shown; ++i)
        {
            const SChar* function = symbols[i].Function;
            constexpr u32 length = sizeof("Host::RunFrame") - 1;
            if (function && StartsWith(function, S("Host::RunFrame")) && (!function[length] || function[length] == u'(')) shown = i - first + 1;
        }

        auto stack = Json::MakeArray(arena, shown + 1);
        bool located = false;
        for (u32 i = first; i < frameCount; ++i)
        {
            const Platform::Symbol& symbol = symbols[i];
            if (!located && symbol.File && IsAppCode(sources, symbol.File))
            {
                Text at(arena, 400);
                AddSource(at, sources, symbol.File, symbol.Line);
                Json::ObjectSet(arena, crash, S("at"), at.Value());
                located = true;
            }
            if (i - first >= shown) continue;
            Text entry(arena, 700);
            if (symbol.Function) entry.Add(symbol.Function);
            else if (moduleOf[i] != UINT32_MAX)
            {
                const auto* module = &modules->ArrayValue.Items[moduleOf[i]];
                u64 base = 0;
                ParseHex(StringField(module, S("base")), &base);
                entry.Add(LastComponent(StringField(module, S("path"))));
                entry.Add(S("+"));
                entry.AddNumber(addresses[i] - base, true);
            }
            else entry.AddNumber(addresses[i], true);
            if (symbol.File)
            {
                entry.Add(S("  "));
                AddSource(entry, sources, symbol.File, symbol.Line);
            }
            Json::ArrayPush(arena, &stack, entry.Value());
        }
        if (frameCount > first + shown)
        {
            Text more(arena, 48);
            more.Add(S("... "));
            more.AddNumber(frameCount - first - shown, false);
            more.Add(S(" more"));
            Json::ArrayPush(arena, &stack, more.Value());
        }
        Json::ObjectSet(arena, crash, S("stack"), stack);
        Json::ObjectSet(arena, crash, S("reportPath"), Json::MakeString(arena, path));

        if (!located)
        {
            auto trimmed = Json::MakeObject(arena, crash->ObjectValue.Count);
            for (u32 i = 0; i < crash->ObjectValue.Count; ++i)
            {
                const auto& member = crash->ObjectValue.Members[i];
                if (!Is(member.Key, S("at"))) Json::ObjectSet(arena, &trimmed, member.Key, member.Value);
            }
            *crash = trimmed;
        }
        return true;
    }
}
