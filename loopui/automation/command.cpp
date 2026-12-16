#include "loopui/pch.h"
#include "loopui/automation/command_internal.h"
#include "loopui/automation/common_internal.h"
#include "loopui/platform/filesystem/filesystem.h"
#include <algorithm>

namespace Automation
{
    namespace
    {
        enum Option : u32
        {
            OFrame, OWait, OId, OType, OName, OPath, OElement, OButton, OModifiers, ODeltaUs, OMaxFrames, OTimeoutMs,
            OFields, ODepth, OOut, OReference, OOrigin, OTolerance, OFrames, OAt, OReset, OTop, OBy, OCount, OTo, OOffset, OText, OIn,
            OAction, OFiles, OVirtual, OUrl, OPlain, OHtml, OImage, OHold, OLeave, ODiagnostics, OInteractive,
            OUnit, OPhase, ODelta, OIntoView, OMethod, OStatus, OBody, OJson, OHeaders, OTimes, OFrom, OUserIdle, OObserve,
            OptionCount
        };
        constexpr OptionInfo c_options[OptionCount] = {
            { S("--frame"), true }, { S("--wait"), false }, { S("--id"), true }, { S("--type"), true }, { S("--name"), true },
            { S("--path"), true }, { S("--element"), true }, { S("--button"), true },
            { S("--modifiers"), true }, { S("--delta-us"), true }, { S("--max-frames"), true }, { S("--timeout-ms"), true },
            { S("--fields"), true }, { S("--depth"), true }, { S("--out"), true }, { S("--reference"), true },
            { S("--origin"), true }, { S("--tolerance"), true }, { S("--frames"), true }, { S("--at"), true },
            { S("--reset"), false }, { S("--top"), true }, { S("--by"), true }, { S("--count"), true }, { S("--to"), true },
            { S("--offset"), true }, { S("--text"), true }, { S("--in"), true }, { S("--action"), true }, { S("--files"), true },
            { S("--virtual"), true }, { S("--url"), true }, { S("--plain"), true }, { S("--html"), true }, { S("--image"), true },
            { S("--hold"), false }, { S("--leave"), false }, { S("--diagnostics"), false }, { S("--interactive"), false },
            { S("--unit"), true }, { S("--phase"), true }, { S("--delta"), true }, { S("--into-view"), false },
            { S("--method"), true }, { S("--status"), true }, { S("--body"), true }, { S("--json"), true }, { S("--headers"), true },
            { S("--times"), true }, { S("--from"), true }, { S("--user-idle"), false }, { S("--observe"), true },
        };
        static_assert(OptionCount <= 64, "Options are bits of a u64.");
        constexpr u64 Bit(Option option) { return 1ull << option; }
        constexpr u64 c_frame = Bit(OFrame);
        constexpr u64 c_action = c_frame | Bit(OWait) | Bit(OObserve);
        constexpr u64 c_payload = Bit(OFiles) | Bit(OVirtual) | Bit(OUrl) | Bit(OPlain) | Bit(OHtml) | Bit(OImage);
        constexpr u64 c_targetIdentity = Bit(OId) | Bit(OType) | Bit(OName) | Bit(OPath) | Bit(OElement) | Bit(OText);
        constexpr u64 c_target = c_targetIdentity | Bit(OIn);
        constexpr const SChar* c_operators[] = { S("=="), S("!="), S("<"), S("<="), S(">"), S(">="), S("contains") };
        bool IsOperator(const SChar* word)
        {
            for (const SChar* candidate : c_operators)
                if (Is(word, candidate)) return true;
            return false;
        }

        struct Parser
        {
            SArena* Arena = nullptr;
            Command* Out = nullptr;
            Json::Value Error = {};
            const SChar* Positionals[4] = {};
            u32 PositionalCount = 0;
            const SChar* Values[OptionCount] = {};

            Json::Value Text(const SChar* text) { return Json::MakeString(Arena, text); }
            Json::Value Object() { return Json::MakeObject(Arena, 4); }
            void Set(Json::Value* object, const SChar* name, const Json::Value& value) { Json::ObjectSet(Arena, object, name, value); }

            bool Invalid(const SChar* message, const SChar* option = nullptr)
            {
                Error = Object();
                Set(&Error, S("code"), Text(S("invalid_arguments")));
                Set(&Error, S("message"), Text(message));
                if (option) Set(&Error, S("option"), Text(option));
                return false;
            }

            bool Has(Option option) const { return Values[option] != nullptr; }
            bool HasAny(u64 options) const
            {
                for (u32 o = 0; o < OptionCount; ++o)
                    if ((options & Bit((Option)o)) && Values[o]) return true;
                return false;
            }
            const SChar* Value(Option option) const { return Values[option]; }

            bool Arguments(const SChar* const* words, u32 count, u64 allowed, u32 minPositionals, u32 maxPositionals)
            {
                ArgumentSlots slots = { Values, Positionals, 4 };
                const bool read = ReadArguments(words + 1, count - 1, c_options, OptionCount, allowed, minPositionals, maxPositionals, &slots);
                PositionalCount = slots.PositionalCount;
                return read || Invalid(slots.Problem, slots.Option);
            }

            bool OptionInteger(Option option, i64 low, i64 high, i64 fallback, i64* result, const SChar* message)
            {
                *result = fallback;
                return !Has(option) || ParseInteger(Value(option), low, high, result) || Invalid(message);
            }

            const SChar* Slice(const SChar* start, const SChar* end)
            {
                auto* text = SArena_PushArrayRaw<SChar>(Arena, (size_t)(end - start) + 1);
                SStr_CopyCounted(text, (u32)(end - start) + 1, start, (u32)(end - start));
                return text;
            }

            bool SplitText(const SChar* text, SChar separator, Json::Value* parts)
            {
                *parts = Json::MakeArray(Arena, 8);
                for (const SChar* start = text;;)
                {
                    const SChar* end = start;
                    while (*end && *end != separator) ++end;
                    if (end == start) return false;
                    Json::ArrayPush(Arena, parts, Text(Slice(start, end)));
                    if (!*end) return true;
                    start = end + 1;
                }
            }

            bool Target(const SChar* positional)
            {
                Json::Value* selector = &Out->Target;
                const bool identityOptions = HasAny(c_targetIdentity);
                const bool options = HasAny(c_target);
                if (positional && identityOptions) return Invalid(S("Give the target as an id or as options, not both."));
                if (positional)
                {
                    if (!Has(OIn))
                    {
                        *selector = Text(positional);
                        return true;
                    }
                    *selector = Object();
                    Set(selector, S("id"), Text(positional));
                    Set(selector, S("in"), Text(Value(OIn)));
                    return true;
                }
                if (!options) return true;
                if (Has(OPath))
                {
                    if (Has(OId) || Has(OType) || Has(OName) || Has(OElement) || Has(OText) || Has(OIn))
                        return Invalid(S("--path cannot be combined with other target options."));
                    Json::Value path;
                    if (!SplitText(Value(OPath), u'/', &path)) return Invalid(S("--path takes ids separated by '/'."));
                    *selector = Object();
                    Set(selector, S("path"), path);
                    return true;
                }
                if (Has(OIn) && Out->Run != Handlers::QueryCommand && !identityOptions)
                    return Invalid(S("--in narrows a target, such as an id, --text or --type."), S("--in"));
                if (Has(OId) && !Has(OType) && !Has(OName) && !Has(OElement) && !Has(OText) && !Has(OIn))
                {
                    *selector = Text(Value(OId));
                    return true;
                }
                *selector = Object();
                if (Has(OId)) Set(selector, S("id"), Text(Value(OId)));
                if (Has(OType)) Set(selector, S("type"), Text(Value(OType)));
                if (Has(OName)) Set(selector, S("name"), Text(Value(OName)));
                if (Has(OElement)) Set(selector, S("elementId"), Text(Value(OElement)));
                if (Has(OText)) Set(selector, S("text"), Text(Value(OText)));
                if (Has(OIn)) Set(selector, S("in"), Text(Value(OIn)));
                return true;
            }
            bool OptionalTarget() { return Target(PositionalCount ? Positionals[0] : nullptr); }
            bool RequiredTarget()
            {
                return OptionalTarget()
                    && (!Json::IsNull(&Out->Target) || Invalid(S("This command needs a target: an element id or target options.")));
            }

            bool Modifiers(const SChar* text, u32 length, u16* modifiers)
            {
                *modifiers = 0;
                struct Name
                {
                    const SChar* Given;
                    u16 Bits;
                };
                const Name c_names[] = { { S("primary"), Input::GetPrimaryModifier() }, { S("control"), Input::Modifier::Control },
                    { S("ctrl"), Input::Modifier::Control }, { S("shift"), Input::Modifier::Shift }, { S("alt"), Input::Modifier::Alt },
                    { S("super"), Input::Modifier::Super } };
                for (u32 start = 0; start < length;)
                {
                    u32 end = start;
                    while (end < length && text[end] != u'+') ++end;
                    SChar name[16];
                    if (end == start || end - start >= 16) return false;
                    SStr_CopyCounted(name, 16, text + start, end - start);
                    bool known = false;
                    for (const auto& candidate : c_names)
                    {
                        if (SStr_CompareIgnoreCaseAscii(name, candidate.Given)) continue;
                        *modifiers |= candidate.Bits;
                        known = true;
                    }
                    if (!known) return false;
                    start = end + 1;
                    if (end + 1 == length) return false;
                }
                return true;
            }

            bool Chord(const SChar* chord, Input::Key* key, u16* modifiers)
            {
                const u32 length = SStr_Length(chord);
                if (!length) return false;
                u32 keyStart = length - 1;
                if (chord[keyStart] != u'+')
                    while (keyStart > 0 && chord[keyStart - 1] != u'+') --keyStart;
                if (keyStart && chord[keyStart - 1] != u'+') return false;
                if (!Modifiers(chord, keyStart ? keyStart - 1 : 0, modifiers)) return false;
                SChar name[32];
                if (length - keyStart >= 32) return false;
                SStr_Copy(name, 32, chord + keyStart);
                Input::KeyCode code;
                if (length - keyStart == 1)
                    *key = Input::ParseKeyCodeStableName(name, &code) ? Input::Key::FromCode(code) : Input::Keys::Character(name[0]);
                else
                {
                    SStr_ToLowerAscii(name);
                    if (Is(name, S("left"))) code = Input::KeyCode::ArrowLeft;
                    else if (Is(name, S("right"))) code = Input::KeyCode::ArrowRight;
                    else if (Is(name, S("up"))) code = Input::KeyCode::ArrowUp;
                    else if (Is(name, S("down"))) code = Input::KeyCode::ArrowDown;
                    else if (!Input::ParseKeyCodeStableName(name, &code)) return false;
                    *key = Input::Key::FromCode(code);
                }
                return Input::IsValidKey(*key);
            }

            Json::Value Literal(const SChar* text)
            {
                bool parsed = false;
                const auto value = Json::Parse(Arena, text, SStr_Length(text), &parsed);
                return parsed ? value : Text(text);
            }

            bool Condition()
            {
                const bool options = HasAny(c_targetIdentity);
                const SChar* subject = PositionalCount ? Positionals[0] : nullptr;
                const SChar *id = nullptr, *path = nullptr;
                u32 next = 0;
                if (subject && (!options || subject[0] == u'.'))
                {
                    next = 1;
                    const SChar* dot = subject;
                    while (*dot && *dot != u'.') ++dot;
                    if (*dot) path = dot + 1;
                    if (subject[0] != u'.') id = *dot ? Slice(subject, dot) : subject;
                    else if (!options) return Invalid(S("A .path goes with target options; with an id, write id.path."));
                }
                if (!Target(id)) return false;
                Json::Value* condition = &Out->Condition;
                *condition = Object();
                Set(condition, S("target"), Out->Target);
                const SChar* const* rest = Positionals + next;
                const u32 remaining = PositionalCount - next;
                if (!path)
                {
                    const bool keyword = remaining == 1 && (Is(rest[0], S("missing")) || Is(rest[0], S("exists")));
                    if (remaining && !keyword)
                        return Invalid(options ? S("With target options, a condition is missing, exists, or .path, an operator and a value.")
                                               : S("A condition is missing, exists, or id.path, an operator and a value, such as field.value == Hello."));
                    Set(condition, S("exists"), Json::MakeBool(!keyword || Is(rest[0], S("exists"))));
                    return true;
                }
                Json::Value names;
                if (!SplitText(path, u'.', &names)) return Invalid(S("A property is names separated by '.', such as field.value or field.style.opacity."));
                if (remaining != 2) return Invalid(S("A property takes an operator and a value, such as field.value == Hello."));
                if (!IsOperator(rest[0])) return Invalid(S("The operator is ==, !=, <, <=, >, >= or contains."));
                const Json::Value value = Literal(rest[1]);
                if ((rest[0][0] == u'<' || rest[0][0] == u'>') && !Json::IsNumber(&value)) return Invalid(S("<, <=, > and >= compare with a number."));
                Set(condition, S("property"), names);
                Set(condition, S("operator"), Text(rest[0]));
                Set(condition, S("value"), value);
                Set(condition, S("text"), Text(rest[1]));
                return true;
            }

            bool Fields()
            {
                if (!Has(OFields)) return true;
                const SChar* message = S("--fields takes names separated by ',', such as type,data.value.");
                Json::Value names, path;
                if (!SplitText(Value(OFields), u',', &names)) return Invalid(message);
                auto& fields = Out->Fields;
                fields = Json::MakeArray(Arena, names.ArrayValue.Count);
                for (u32 i = 0; i < names.ArrayValue.Count; ++i)
                {
                    if (!SplitText(Json::AsString(&names.ArrayValue.Items[i]), u'.', &path)) return Invalid(message);
                    Json::ArrayPush(Arena, &fields, path);
                }
                // Keep each parent immediately before its descendants, regardless of argument order.
                auto* begin = fields.ArrayValue.Items;
                auto* end = begin + fields.ArrayValue.Count;
                std::sort(begin, end, [](const Json::Value& a, const Json::Value& b) {
                    const auto& x = a.ArrayValue;
                    const auto& y = b.ArrayValue;
                    return std::lexicographical_compare(x.Items, x.Items + x.Count, y.Items, y.Items + y.Count,
                        [](const Json::Value& l, const Json::Value& r) { return SStr_Compare(Json::AsString(&l), Json::AsString(&r)) < 0; });
                });
                fields.ArrayValue.Count = (u32)(std::unique(begin, end, [](const Json::Value& a, const Json::Value& b) {
                    return Json::Equal(&a, &b);
                }) - begin);
                return true;
            }

            bool Tolerance()
            {
                i64 tolerance = 0;
                if (!OptionInteger(OTolerance, 0, 255, 0, &tolerance, S("--tolerance takes a channel difference from 0 to 255."))) return false;
                Out->Tolerance = (u32)tolerance;
                return true;
            }

            bool Pair(const SChar* text, i64 low, i64 high, Point32* point)
            {
                Json::Value parts;
                i64 x = 0, y = 0;
                if (!SplitText(text, u',', &parts) || parts.ArrayValue.Count != 2
                    || !ParseInteger(Json::AsString(&parts.ArrayValue.Items[0]), low, high, &x)
                    || !ParseInteger(Json::AsString(&parts.ArrayValue.Items[1]), low, high, &y))
                    return false;
                *point = { (i32)x, (i32)y };
                return true;
            }

            bool Resize()
            {
                return (PositionalCount == 1 && ParseSize(Positionals[0], &Out->Size))
                    || Invalid(S("resize takes WxH in logical pixels from 1 to 16384."));
            }

            bool Observe()
            {
                Out->Access = Has(OObserve) ? WindowAccess::Snapshot : WindowAccess::Observe;
                return true;
            }

            bool Prefer()
            {
                if (PositionalCount == 0) return Observe();
                constexpr const SChar* usage = S("prefer takes theme light|dark, scale N (1 to 4) or motion full|reduced.");
                if (PositionalCount != 2) return Invalid(usage);
                const SChar* name = Positionals[0];
                const SChar* value = Positionals[1];
                if (Is(name, S("theme")))
                {
                    Out->Preference = Preference::Theme;
                    return ParseTheme(value, &Out->Light) || Invalid(S("prefer theme takes light or dark."));
                }
                if (Is(name, S("scale")))
                {
                    Out->Preference = Preference::Scale;
                    return ParseScale(value, &Out->Scale) || Invalid(S("prefer scale takes a display scale from 1 to 4, such as 1.5 for 150%."));
                }
                if (Is(name, S("motion")))
                {
                    Out->Preference = Preference::Motion;
                    if (Is(value, S("reduced"))) Out->Reduced = true;
                    else if (!Is(value, S("full"))) return Invalid(S("prefer motion takes full or reduced."));
                    return true;
                }
                return Invalid(usage);
            }

            bool DesktopResponse()
            {
                const SChar* action = Positionals[0];
                auto& answer = Out->DesktopAnswer;
                answer.Outcome = Desktop::Status::Accepted;
                i64 button = 0;
                if (PositionalCount == 2 && Is(action, S("files")))
                {
                    Json::Value paths;
                    if (!SplitText(Positionals[1], ',', &paths)) return Invalid(S("Expected comma-separated paths."));
                    answer.PathCount = paths.ArrayValue.Count;
                    auto** files = SArena_PushArray<const SChar*>(Arena, answer.PathCount);
                    for (u32 i = 0; i < answer.PathCount; ++i) files[i] = Json::AsString(&paths.ArrayValue.Items[i]);
                    answer.Paths = files;
                }
                else if (PositionalCount == 2 && Is(action, S("button")) && ParseInteger(Positionals[1], 0, 31, &button)) answer.ButtonIndex = (u32)button;
                else if (PositionalCount == 1 && Is(action, S("cancel"))) answer.Outcome = Desktop::Status::Cancelled;
                else if (PositionalCount == 1 && Is(action, S("fail"))) answer.Outcome = Desktop::Status::Failed;
                else if (PositionalCount != 1 || !Is(action, S("accept"))) return Invalid(S("Expected files PATH[,PATH...], button INDEX, cancel, fail or accept."));
                return true;
            }

            bool Only(u64 allowed, const SChar* message)
            {
                for (u32 o = 0; o < OptionCount; ++o)
                    if (Values[o] && !(allowed & Bit((Option)o))) return Invalid(message, c_options[o].Name);
                return true;
            }

            bool HttpCommand()
            {
                constexpr u64 c_rule = c_frame | Bit(OMethod) | Bit(OTimes);
                constexpr u64 c_response = c_rule | Bit(OStatus) | Bit(OBody) | Bit(OJson) | Bit(OHeaders);
                const SChar* action = Positionals[0];
                constexpr const SChar* c_usage = S("http takes route, fail or hold and a URL pattern, release [ID], offline, live or requests.");
                const bool rule = Is(action, S("route")) || Is(action, S("fail")) || Is(action, S("hold"));
                if (rule)
                {
                    Out->Http = Is(action, S("route")) ? HttpAction::Route : Is(action, S("fail")) ? HttpAction::Fail : HttpAction::Hold;
                    if (PositionalCount != 2) return Invalid(S("http route, fail and hold take a URL pattern, such as https://api.example.com/items*."));
                    if (!Only(Out->Http == HttpAction::Route ? c_response : c_rule, S("Only http route takes a response.")))
                        return false;
                    Out->Pattern = Positionals[1];
                    if (Has(OMethod))
                    {
                        constexpr Http::Method c_methods[] = { Http::Method::Get, Http::Method::Post, Http::Method::Put, Http::Method::Patch,
                            Http::Method::Delete };
                        constexpr const SChar* c_names[] = { S("GET"), S("POST"), S("PUT"), S("PATCH"), S("DELETE") };
                        u32 m = 0;
                        while (m < 5 && SStr_CompareIgnoreCaseAscii(Value(OMethod), c_names[m])) ++m;
                        if (m == 5) return Invalid(S("--method takes GET, POST, PUT, PATCH or DELETE."), S("--method"));
                        Out->HasMethod = true;
                        Out->Method = c_methods[m];
                    }
                    i64 number = 0;
                    if (!OptionInteger(OTimes, 1, 1000000, 0, &number, S("--times takes how many requests the rule answers, from 1."))) return false;
                    Out->Times = (u32)number;
                    if (!OptionInteger(OStatus, 100, 599, 200, &number, S("--status takes an HTTP status from 100 to 599."))) return false;
                    Out->Status = (u32)number;
                    if (Has(OBody) && Has(OJson)) return Invalid(S("Give the body as --body FILE or --json TEXT, not both."));
                    Out->BodyPath = Value(OBody);
                    Out->BodyJson = Value(OJson);
                    bool parsed = true;
                    if (Out->BodyJson) Json::Parse(Arena, Out->BodyJson, SStr_Length(Out->BodyJson), &parsed);
                    if (!parsed) return Invalid(S("--json takes JSON, such as {\"items\":[]}."), S("--json"));
                    if (Has(OHeaders))
                    {
                        Out->Headers = Json::Parse(Arena, Value(OHeaders), SStr_Length(Value(OHeaders)), &parsed);
                        bool strings = parsed && Json::IsObject(&Out->Headers);
                        for (u32 i = 0; strings && i < Out->Headers.ObjectValue.Count; ++i)
                            strings = Json::IsString(&Out->Headers.ObjectValue.Members[i].Value);
                        if (!strings) return Invalid(S("--headers takes a JSON object of names and values, such as {\"ETag\":\"v2\"}."), S("--headers"));
                    }
                    return true;
                }
                if (Is(action, S("release")))
                {
                    Out->Http = HttpAction::Release;
                    i64 id = 0;
                    if (PositionalCount == 2 && !ParseInteger(Positionals[1], 1, UINT32_MAX, &id))
                        return Invalid(S("http release takes the id of a held request, or nothing for all of them."));
                    Out->RequestId = (u32)id;
                    return Only(c_frame | Bit(OWait), S("http release takes only --wait."));
                }
                if (PositionalCount != 1) return Invalid(c_usage);
                if (Is(action, S("offline")) || Is(action, S("live")))
                {
                    Out->Http = Is(action, S("live")) ? HttpAction::Live : HttpAction::Offline;
                    return Only(c_frame, S("http offline and live take no options."));
                }
                if (!Is(action, S("requests"))) return Invalid(c_usage);
                Out->Http = HttpAction::Requests;
                Out->Access = WindowAccess::Observe;
                if (!Only(c_frame | Bit(OUrl) | Bit(OCount) | Bit(OReset), S("http requests takes --url, --count and --reset."))) return false;
                Out->Pattern = Value(OUrl);
                Out->Reset = Has(OReset);
                i64 count = 0;
                if (!OptionInteger(OCount, 0, 1000000, 0, &count, S("--count takes how many requests are expected."))) return false;
                Out->HasExpectedCount = Has(OCount);
                Out->ExpectedCount = (u32)count;
                return true;
            }

            bool FilesCommand()
            {
                const SChar* action = Positionals[0];
                if (Is(action, S("changes")) && PositionalCount == 1)
                {
                    Out->Reset = Has(OReset);
                    return Only(c_frame | Bit(OReset), S("files changes takes only --reset.")) && Observe();
                }
                if (!Is(action, S("put")) || PositionalCount != 2 || !Has(OFrom))
                    return Invalid(S("files takes changes [--reset], or put PATH --from FILE."));
                if (!Only(c_frame | Bit(OFrom), S("files put takes only --from."))) return false;
                Out->PutFile = true;
                Out->Path = Positionals[1];
                Out->From = Value(OFrom);
                for (const SChar* part = Out->Path;;)
                {
                    const SChar* end = part;
                    while (*end && *end != u'/' && *end != u'\\') ++end;
                    const u32 length = (u32)(end - part);
                    const bool dots = (length == 1 && part[0] == u'.') || (length == 2 && part[0] == u'.' && part[1] == u'.');
                    bool colon = false;
                    for (const SChar* c = part; c < end; ++c) colon = colon || *c == u':';
                    if (!length || dots || colon)
                        return Invalid(S("files put takes a path inside the data directory, such as folders/Documents/notes.txt."));
                    if (!*end) return true;
                    part = end + 1;
                }
            }

            bool Clock()
            {
                if (PositionalCount == 0) return Observe();
                if (PositionalCount != 2 || !Is(Positionals[0], S("set")))
                    return Invalid(S("clock takes nothing, to report the app's local time, or set and a time: clock set 2026-01-15T09:30."));
                Out->SetClock = true;
                return ParseClock(Positionals[1], &Out->Clock)
                    || Invalid(S("clock set takes a local date and time, such as 2026-01-15T09:30 or 2026-01-15."));
            }

            bool Query()
            {
                if (!OptionalTarget()) return false;
                i64 depth = 0;
                const i64 fallback = Json::IsNull(&Out->Target) || Has(OInteractive) || Has(ODiagnostics) ? UINT32_MAX : 0;
                if (!OptionInteger(ODepth, 0, 1000, fallback, &depth, S("--depth takes a level count from 0 to 1000."))) return false;
                Out->Depth = (u32)depth;
                Out->OnlyDiagnostics = Has(ODiagnostics);
                Out->OnlyInteractive = Has(OInteractive);
                return Fields();
            }

            bool Screenshot()
            {
                if (!OptionalTarget() || !Tolerance()) return false;
                Out->Out = Value(OOut);
                Out->Reference = Value(OReference);
                if (!Has(OReference) && HasAny(Bit(OOrigin) | Bit(OTolerance))) return Invalid(S("--origin and --tolerance go with --reference."));
                Out->HasOrigin = Has(OOrigin);
                return !Has(OOrigin) || Pair(Value(OOrigin), 0, 1 << 20, &Out->Origin) || Invalid(S("--origin takes X,Y in the reference's pixels."));
            }

            bool Ink()
            {
                if (!OptionalTarget() || !Tolerance()) return false;
                Out->HasPoint = Has(OAt);
                if (!Has(OAt)) return true;
                if (!Json::IsNull(&Out->Target) || Has(OTolerance)) return Invalid(S("--at reads one pixel, so it takes no target or --tolerance."));
                return Pair(Value(OAt), 0, 32767, &Out->Point) || Invalid(S("--at takes X,Y in logical pixels from 0 to 32767."));
            }

            bool PointerButton()
            {
                const SChar* button = Has(OButton) ? Value(OButton) : S("left");
                if (Is(button, S("left"))) Out->Button = Input::PointerButton::Left;
                else if (Is(button, S("right"))) Out->Button = Input::PointerButton::Right;
                else if (Is(button, S("middle"))) Out->Button = Input::PointerButton::Middle;
                else return Invalid(S("--button takes left, right or middle."));
                return true;
            }

            bool PointerModifiers()
            {
                return !Has(OModifiers) || Modifiers(Value(OModifiers), SStr_Length(Value(OModifiers)), &Out->Modifiers)
                    || Invalid(S("--modifiers takes names such as Primary+Shift."));
            }

            bool AimOffset()
            {
                Out->HasAimOffset = Has(OOffset);
                return !Has(OOffset) || Pair(Value(OOffset), 0, 32767, &Out->AimOffset)
                    || Invalid(S("--offset takes X,Y in logical pixels from the target's top-left."));
            }

            bool Click()
            {
                i64 count = 1;
                if (!RequiredTarget() || !AimOffset() || !PointerButton() || !PointerModifiers()
                    || !OptionInteger(OCount, 1, 3, 1, &count, S("--count takes 1, 2 for a double-click, or 3 for a triple-click.")))
                    return false;
                Out->Count = (u32)count;
                return true;
            }

            bool Hover() { return RequiredTarget() && AimOffset(); }

            bool Drag()
            {
                if (!RequiredTarget() || !AimOffset() || !PointerModifiers()) return false;
                if (Has(OTo) == Has(OBy)) return Invalid(S("drag takes --to ID, to drop on an element, or --by DX,DY, to move that far."));
                if (Has(OTo))
                {
                    Out->Destination = Text(Value(OTo));
                    return true;
                }
                if (!Pair(Value(OBy), -32767, 32767, &Out->Offset))
                    return Invalid(S("--by takes DX,DY in logical pixels, such as 0,-40."));
                if (!Out->Offset.X && !Out->Offset.Y) return Invalid(S("--by 0,0 drags nowhere."));
                return true;
            }

            bool Drop()
            {
                Out->Leave = Has(OLeave);
                if (Out->Leave)
                    return (!PositionalCount && !HasAny(c_target | c_payload | Bit(OHold) | Bit(OOffset)))
                        || Invalid(S("drop --leave carries the held drag away, so it takes nothing else."));
                if (!RequiredTarget() || !AimOffset()) return false;
                Out->Files = Value(OFiles);
                Out->VirtualFiles = Value(OVirtual);
                Out->Url = Value(OUrl);
                Out->PlainText = Value(OPlain);
                Out->Html = Value(OHtml);
                Out->ImagePath = Value(OImage);
                Out->Hold = Has(OHold);
                return true;
            }

            bool Type()
            {
                Out->Text = Positionals[PositionalCount - 1];
                return Target(PositionalCount == 2 ? Positionals[0] : nullptr);
            }

            bool Key()
            {
                if (Has(OAction))
                {
                    if (PositionalCount) return Invalid(S("Give a key or --action, not both."));
                    Out->ActionId = Value(OAction);
                    return !Has(OModifiers) || Modifiers(Value(OModifiers), SStr_Length(Value(OModifiers)), &Out->Modifiers)
                        || Invalid(S("--modifiers takes names joined by '+', such as Shift or Primary+Alt."), S("--modifiers"));
                }
                if (!PositionalCount) return Invalid(S("key needs a key, such as enter or Primary+s, or --action with an action's id."));
                if (Has(OModifiers)) return Invalid(S("Put the modifiers in the chord, such as Primary+Shift+p; --modifiers goes with --action."));
                if (Chord(Positionals[0], &Out->Key, &Out->Modifiers)) return true;
                return Invalid(S("The key is a name such as enter, tab, escape, arrow-down or page-up, or one character, with "
                                 "optional modifiers such as Primary+Shift+p."));
            }

            bool ParseGesturePhase(Input::GesturePhase* result)
            {
                if (!Has(OPhase)) return true;
                const SChar* phase = Value(OPhase);
                if (Is(phase, S("none"))) *result = Input::GesturePhase::None;
                else if (Is(phase, S("began"))) *result = Input::GesturePhase::Began;
                else if (Is(phase, S("changed"))) *result = Input::GesturePhase::Changed;
                else if (Is(phase, S("momentum"))) *result = Input::GesturePhase::Momentum;
                else if (Is(phase, S("ended"))) *result = Input::GesturePhase::Ended;
                else if (Is(phase, S("cancelled"))) *result = Input::GesturePhase::Cancelled;
                else return Invalid(S("--phase takes none, began, changed, momentum, ended or cancelled."));
                return true;
            }

            bool ParseSignedDecimal(const SChar* text, f32 low, f32 high, f32* result)
            {
                if (!text || !text[0]) return false;
                u32 i = text[0] == u'-' ? 1 : 0;
                const bool negative = i == 1;
                if (!text[i]) return false;
                f64 value = 0.0;
                f64 frac = 0.1;
                bool point = false;
                u32 digits = 0;
                for (; text[i]; ++i)
                {
                    const SChar c = text[i];
                    if (c == u'.' && !point && digits > 0) point = true;
                    else if (c >= u'0' && c <= u'9' && digits < 10)
                    {
                        if (!point) value = value * 10.0 + (f64)(c - u'0');
                        else
                        {
                            value += (f64)(c - u'0') * frac;
                            frac *= 0.1;
                        }
                        ++digits;
                    }
                    else return false;
                }
                if (digits == 0 || text[i - 1] == u'.') return false;
                if (negative) value = -value;
                if (value < (f64)low || value > (f64)high) return false;
                *result = (f32)value;
                return true;
            }

            static bool ZeroDeltaPhase(Input::GesturePhase phase)
            {
                return phase == Input::GesturePhase::Began || phase == Input::GesturePhase::Ended || phase == Input::GesturePhase::Cancelled;
            }

            bool Scroll()
            {
                const u32 argIndex = HasAny(c_targetIdentity) ? 0 : 1;
                if (argIndex && !PositionalCount) return Invalid(S("This command needs a target: an element id or target options."));
                if (!Target(argIndex ? Positionals[0] : nullptr)) return false;

                const u32 extra = PositionalCount - argIndex;
                if (Has(OIntoView))
                {
                    if (extra || HasAny(Bit(OBy) | Bit(OUnit) | Bit(OPhase) | Bit(OModifiers)))
                        return Invalid(S("Use scroll --into-view <target> [--wait] [--observe ID]."));
                    Out->Kind = ActionKind::ScrollIntoView;
                    return true;
                }

                auto& scroll = Out->Scroll;
                if (!PointerModifiers() || !ParseGesturePhase(&scroll.Phase)) return false;
                if (Has(OUnit))
                {
                    const SChar* unit = Value(OUnit);
                    if (Is(unit, S("pixel"))) scroll.Unit = Input::ScrollUnit::Pixel;
                    else if (Is(unit, S("line"))) scroll.Unit = Input::ScrollUnit::Line;
                    else return Invalid(S("--unit takes pixel or line."));
                }

                if (extra > 0)
                {
                    if (extra > 2) return Invalid(S("scroll takes an optional direction (up, down, left or right) and amount."));
                    if (Has(OBy)) return Invalid(S("Use either a direction (up, down, left, right) or --by, not both."));
                    i64 amount = scroll.Unit == Input::ScrollUnit::Line ? 3 : 300;
                    if (extra == 2 && !ParseInteger(Positionals[argIndex + 1], 1, 10000, &amount))
                        return Invalid(S("scroll distance takes a positive integer from 1 to 10000."));
                    struct Direction { const SChar* Name; i32 X, Y; };
                    constexpr Direction c_dirs[] = { { S("down"), 0, 1 }, { S("up"), 0, -1 }, { S("right"), 1, 0 }, { S("left"), -1, 0 } };
                    for (const Direction& d : c_dirs)
                    {
                        if (!Is(Positionals[argIndex], d.Name)) continue;
                        scroll.X = (f32)(d.X * amount);
                        scroll.Y = (f32)(d.Y * amount);
                        return true;
                    }
                    return Invalid(S("scroll direction takes up, down, left or right."));
                }

                Point32 delta = {};
                if (Has(OBy) && !Pair(Value(OBy), -10000, 10000, &delta))
                    return Invalid(S("--by takes DX,DY scroll deltas from -10000 to 10000."));
                if (!Has(OBy) && !ZeroDeltaPhase(scroll.Phase))
                    return Invalid(S("scroll needs --by DX,DY, a direction (up/down/left/right), or --into-view."));
                scroll.X = (f32)delta.X;
                scroll.Y = (f32)delta.Y;
                return true;
            }

            bool Magnify()
            {
                auto& magnify = Out->Magnify;
                if (!RequiredTarget() || !PointerModifiers() || !ParseGesturePhase(&magnify.Phase)) return false;
                if (!Has(ODelta))
                    return ZeroDeltaPhase(magnify.Phase) || Invalid(S("magnify needs --delta, such as --delta 0.25."));
                if (!ParseSignedDecimal(Value(ODelta), -10.0f, 10.0f, &magnify.Delta))
                    return Invalid(S("--delta takes a fractional scale change from -10 to 10, such as 0.25."));
                return true;
            }

            bool Pointer()
            {
                const SChar* action = Positionals[0];
                if (Is(action, S("move"))) Out->Action = PointerAction::Move;
                else if (Is(action, S("down"))) Out->Action = PointerAction::Down;
                else if (Is(action, S("up"))) Out->Action = PointerAction::Up;
                else return Invalid(S("pointer takes move, down or up."));
                if (!Pair(Positionals[1], 0, 32767, &Out->Point))
                    return Invalid(S("pointer takes X,Y in logical pixels from 0 to 32767."));
                Out->HasPoint = true;
                if (Out->Action == PointerAction::Move && (Has(OButton) || Has(OModifiers)))
                    return Invalid(S("pointer move takes no --button or --modifiers."));
                return PointerButton() && PointerModifiers();
            }

            bool Touch()
            {
                const SChar* action = Positionals[0];
                if (Is(action, S("down"))) Out->TouchKind = Input::EventKind::TouchDown;
                else if (Is(action, S("move"))) Out->TouchKind = Input::EventKind::TouchMove;
                else if (Is(action, S("up"))) Out->TouchKind = Input::EventKind::TouchUp;
                else if (Is(action, S("cancel"))) Out->TouchKind = Input::EventKind::TouchCancel;
                else return Invalid(S("touch takes down, move, up or cancel."));
                i64 id = 0;
                if (!ParseInteger(Positionals[1], 1, 65535, &id))
                    return Invalid(S("touch takes a contact id from 1 to 65535."));
                if (!Pair(Positionals[2], 0, 32767, &Out->Point))
                    return Invalid(S("touch takes X,Y in logical pixels from 0 to 32767."));
                Out->TouchId = (u32)id;
                Out->HasPoint = true;
                return PointerModifiers();
            }

            bool Wait()
            {
                i64 frames = 0, delta = 0, maxFrames = 0, timeoutMs = 0;
                if (!OptionInteger(OFrames, 1, 600, 0, &frames, S("--frames takes a count from 1 to 600."))
                    || !OptionInteger(ODeltaUs, 1, 1000000, DefaultFrameDeltaUs, &delta, S("--delta-us takes microseconds from 1 to 1000000."))
                    || !OptionInteger(OMaxFrames, 0, 600, Out->MaxFrames, &maxFrames, S("--max-frames takes a count from 0 to 600."))
                    || !OptionInteger(OTimeoutMs, 1, 60000, Out->TimeoutMs, &timeoutMs, S("--timeout-ms takes milliseconds from 1 to 60000.")))
                    return false;
                Out->Frames = (u32)frames;
                Out->DeltaUs = (u32)delta;
                Out->MaxFrames = (u32)maxFrames;
                Out->TimeoutMs = (u32)timeoutMs;
                const bool condition = PositionalCount || HasAny(c_target);
                if (Has(OUserIdle))
                {
                    if (condition || HasAny(Bit(OFrames) | Bit(ODeltaUs)))
                        return Invalid(S("--user-idle cannot be combined with a condition, --frames or --delta-us."));
                    Out->UserIdle = true;
                    return Observe();
                }
                if (Has(OFrames))
                    return (!condition && !HasAny(Bit(OMaxFrames) | Bit(OTimeoutMs)))
                        || Invalid(S("--frames steps a fixed number of frames, so it takes no condition, --max-frames or --timeout-ms."));
                if (Has(ODeltaUs)) return Invalid(S("--delta-us goes with --frames."));
                return (!condition || Condition()) && Observe();
            }

            bool Assert()
            {
                return Condition() && (!Json::IsNull(&Out->Target) || Invalid(S("assert needs a target: an element id or target options.")));
            }

            bool Perf()
            {
                i64 top = 0;
                if (!OptionInteger(OTop, 0, 100, 5, &top, S("--top takes a count from 0 to 100."))) return false;
                Out->Top = (u32)top;
                if (Has(OBy))
                {
                    Json::Value names;
                    Out->By = SplitText(Value(OBy), u'.', &names) ? FindPerfElementCounter(names) : PerfElementCounterCount;
                    if (Out->By == PerfElementCounterCount)
                        return Invalid(S("--by takes elements.built, elements.created, layout.computed, text.requests or text.shaped."));
                }
                Out->Reset = Has(OReset);
                if (Out->Reset)
                    return (!PositionalCount && !HasAny(c_target | Bit(OTop) | Bit(OBy))) || Invalid(S("perf --reset takes nothing else."));
                if (PositionalCount <= 1) return OptionalTarget();

                const u32 first = PositionalCount == 4 ? 1 : 0;
                if (PositionalCount == 2 || (first && HasAny(c_targetIdentity)))
                    return Invalid(S("A perf assertion is [id] counter operator number, such as perf layout.computed < 500."));
                if (HasAny(Bit(OTop) | Bit(OBy))) return Invalid(S("--top and --by shape a report, not an assertion."));
                if (!Target(first ? Positionals[0] : nullptr)) return false;
                const SChar* path = Positionals[first];
                const SChar* op = Positionals[first + 1];
                const SChar* operand = Positionals[first + 2];
                Json::Value names;
                if (!SplitText(path, u'.', &names)) return Invalid(S("A counter is names separated by '.', such as layout.computed."));
                if (Is(Json::AsString(&names.ArrayValue.Items[0]), S("timings")))
                    return Invalid(S("Timings vary between machines and runs, so perf asserts counts only."));
                if (!IsOperator(op) || Is(op, S("contains"))) return Invalid(S("perf compares counts with ==, !=, <, <=, > or >=."));
                const Json::Value value = Literal(operand);
                if (!Json::IsNumber(&value)) return Invalid(S("perf compares counts with a number."));
                Json::Value* condition = &Out->Condition;
                *condition = Object();
                Set(condition, S("target"), Out->Target);
                Set(condition, S("property"), names);
                Set(condition, S("operator"), Text(op));
                Set(condition, S("value"), value);
                Set(condition, S("text"), Text(operand));
                return true;
            }

            bool CommonOptions()
            {
                i64 frame = 0;
                if (!OptionInteger(OFrame, 0, UINT32_MAX, 0, &frame, S("--frame takes a frame number."))) return false;
                Out->HasFrame = Has(OFrame);
                Out->Frame = (u32)frame;
                Out->Wait = Has(OWait);
                Out->ObserveId = Value(OObserve);
                if (Out->ObserveId && Out->ObserveId[0] == u'-' && Out->ObserveId[1] == u'-')
                    return Invalid(S("--observe needs an element id."), S("--observe"));
                return true;
            }
        };

        struct VerbInfo
        {
            const SChar* Name;
            Handler* Run;
            WindowAccess Access;
            ActionKind Kind;
            bool (Parser::*Parse)();
            u64 Options;
            u32 MinPositionals;
            u32 MaxPositionals;
            void (*Report)() = nullptr;
        };
        constexpr VerbInfo c_verbs[] = {
            { S("resize"), Handlers::ResizeCommand, WindowAccess::Unsupported, ActionKind::None, &Parser::Resize, c_action, 0, 2, Handlers::ReportSize },
            { S("query"), Handlers::QueryCommand, WindowAccess::Snapshot, ActionKind::Query, &Parser::Query,
                c_frame | c_target | Bit(OFields) | Bit(ODepth) | Bit(ODiagnostics) | Bit(OInteractive), 0, 1 },
            { S("screenshot"), Handlers::ScreenshotCommand, WindowAccess::Snapshot, ActionKind::Screenshot, &Parser::Screenshot,
                c_frame | c_target | Bit(OOut) | Bit(OReference) | Bit(OOrigin) | Bit(OTolerance), 0, 1 },
            { S("ink"), Handlers::InkCommand, WindowAccess::Observe, ActionKind::Ink, &Parser::Ink, c_frame | c_target | Bit(OTolerance) | Bit(OAt), 0, 1 },
            { S("click"), Handlers::ClickCommand, WindowAccess::Act, ActionKind::Click, &Parser::Click,
                c_action | c_target | Bit(OButton) | Bit(OCount) | Bit(OModifiers) | Bit(OOffset), 0, 1 },
            { S("hover"), Handlers::HoverCommand, WindowAccess::Act, ActionKind::Hover, &Parser::Hover, c_action | c_target | Bit(OOffset), 0, 1 },
            { S("drag"), Handlers::DragCommand, WindowAccess::Act, ActionKind::Drag, &Parser::Drag,
                c_action | c_target | Bit(OTo) | Bit(OBy) | Bit(OModifiers) | Bit(OOffset), 0, 1 },
            { S("drop"), Handlers::DropCommand, WindowAccess::Unsupported, ActionKind::None, &Parser::Drop,
                c_action | c_target | c_payload | Bit(OOffset) | Bit(OHold) | Bit(OLeave), 0, 1 },
            { S("type"), Handlers::TypeCommand, WindowAccess::Act, ActionKind::Type, &Parser::Type, c_action | c_target, 1, 2 },
            { S("key"), Handlers::KeyCommand, WindowAccess::Act, ActionKind::Key, &Parser::Key, c_action | Bit(OAction) | Bit(OModifiers), 0, 1 },
            { S("scroll"), Handlers::ScrollCommand, WindowAccess::Act, ActionKind::Scroll, &Parser::Scroll,
                c_action | c_target | Bit(OBy) | Bit(OUnit) | Bit(OPhase) | Bit(OModifiers) | Bit(OIntoView), 0, 3 },
            { S("magnify"), Handlers::MagnifyCommand, WindowAccess::Act, ActionKind::Magnify, &Parser::Magnify,
                c_action | c_target | Bit(ODelta) | Bit(OPhase) | Bit(OModifiers), 0, 1 },
            { S("pointer"), Handlers::PointerCommand, WindowAccess::Unsupported, ActionKind::None, &Parser::Pointer,
                c_action | Bit(OButton) | Bit(OModifiers), 2, 2 },
            { S("touch"), Handlers::TouchCommand, WindowAccess::Unsupported, ActionKind::None, &Parser::Touch, c_action | Bit(OButton) | Bit(OModifiers), 3, 3 },
            { S("wait"), Handlers::WaitCommand, WindowAccess::Unsupported, ActionKind::Wait, &Parser::Wait,
                c_frame | c_target | Bit(OMaxFrames) | Bit(OTimeoutMs) | Bit(OFrames) | Bit(ODeltaUs) | Bit(OUserIdle) | Bit(OObserve), 0, 3 },
            { S("assert"), Handlers::AssertCommand, WindowAccess::Observe, ActionKind::Assert, &Parser::Assert, c_frame | c_target, 0, 3 },
            { S("perf"), Handlers::PerfCommand, WindowAccess::Observe, ActionKind::Perf, &Parser::Perf,
                c_frame | c_target | Bit(OReset) | Bit(OTop) | Bit(OBy), 0, 4 },
            { S("prefer"), Handlers::PreferCommand, WindowAccess::Unsupported, ActionKind::Preferences, &Parser::Prefer,
                c_frame | Bit(OWait), 0, 2, Handlers::ReportPreferences },
            { S("desktop"), Handlers::DesktopCommand, WindowAccess::Unsupported, ActionKind::None, &Parser::DesktopResponse, c_frame, 1, 2 },
            { S("clock"), Handlers::ClockCommand, WindowAccess::Unsupported, ActionKind::Clock, &Parser::Clock, c_frame | Bit(OWait), 0, 2, Handlers::ReportClock },
            { S("http"), Handlers::HttpCommand, WindowAccess::Unsupported, ActionKind::HttpRequests, &Parser::HttpCommand,
                c_frame | Bit(OWait) | Bit(OMethod) | Bit(OStatus) | Bit(OBody) | Bit(OJson) | Bit(OHeaders) | Bit(OTimes) | Bit(OUrl)
                    | Bit(OCount) | Bit(OReset), 1, 2 },
            { S("files"), Handlers::FilesCommand, WindowAccess::Unsupported, ActionKind::FileChanges, &Parser::FilesCommand, c_frame | Bit(OReset) | Bit(OFrom), 1, 2 },
        };

        const VerbInfo* FindVerb(const SChar* name)
        {
            for (const auto& verb : c_verbs)
                if (Is(name, verb.Name)) return &verb;
            return nullptr;
        }
    }

    bool Parse(SArena* arena, const SChar* const* words, u32 count, Command* command, Json::Value* error)
    {
        *command = {};
        Parser parser;
        parser.Arena = arena;
        parser.Out = command;
        const VerbInfo* verb = count ? FindVerb(words[0]) : nullptr;
        bool parsed = false;
        if (!verb) parser.Invalid(count ? S("Unknown command.") : S("No command given."));
        else
        {
            command->Run = verb->Run;
            command->Access = verb->Access;
            command->Kind = verb->Kind;
            command->Report = verb->Report;
            parsed = parser.Arguments(words, count, verb->Options, verb->MinPositionals, verb->MaxPositionals)
                && (parser.*verb->Parse)() && parser.CommonOptions();
        }
        *error = parsed ? Json::MakeNull() : parser.Error;
        return parsed;
    }

    bool ParseInteger(const SChar* text, i64 low, i64 high, i64* result)
    {
        u32 i = text[0] == u'-' ? 1 : 0;
        if (!text[i]) return false;
        i64 value = 0;
        for (; text[i]; ++i)
        {
            if (text[i] < u'0' || text[i] > u'9' || value > 100000000000) return false;
            value = value * 10 + (text[i] - u'0');
        }
        if (text[0] == u'-') value = -value;
        if (value < low || value > high) return false;
        *result = value;
        return true;
    }

    bool ParseSize(const SChar* text, Size32* size)
    {
        SChar width[16];
        u32 split = 0;
        while (text[split] && text[split] != u'x') ++split;
        if (!text[split] || split == 0 || split >= 16) return false;
        SStr_CopyCounted(width, 16, text, split);
        i64 w = 0, h = 0;
        if (!ParseInteger(width, 1, 16384, &w) || !ParseInteger(text + split + 1, 1, 16384, &h)) return false;
        *size = { (u32)w, (u32)h };
        return true;
    }

    bool ParseScale(const SChar* text, f32* scale)
    {
        // Hundredths, so 1.25 is exact and nothing finer than a real display scale gets through.
        u32 hundredths = 0, i = 0, decimals = 0;
        bool point = false;
        if (!text || !text[0]) return false;
        for (; text[i]; ++i)
        {
            const SChar c = text[i];
            if (c == u'.' && !point && i > 0) point = true;
            else if (c >= u'0' && c <= u'9' && i < 8 && (!point || decimals < 2))
            {
                hundredths = hundredths * 10 + (u32)(c - u'0');
                if (point) ++decimals;
            }
            else return false;
        }
        if (text[i - 1] == u'.') return false;
        for (; decimals < 2; ++decimals) hundredths *= 10;
        if (hundredths < 100 || hundredths > 400) return false;
        *scale = hundredths / 100.0f;
        return true;
    }

    bool ParseTheme(const SChar* text, bool* light)
    {
        if (Is(text, S("light"))) *light = true;
        else if (Is(text, S("dark"))) *light = false;
        else return false;
        return true;
    }

    bool ParseClock(const SChar* text, Time::DateTime* time)
    {
        // Fixed-width fields: YYYY-MM-DD, then THH:MM and :SS.
        auto digits = [&](u32 at, u32 count, u32* value)
        {
            *value = 0;
            for (u32 i = at; i < at + count; ++i)
            {
                if (text[i] < u'0' || text[i] > u'9') return false;
                *value = *value * 10 + (u32)(text[i] - u'0');
            }
            return true;
        };
        if (!text) return false;
        const u32 length = SStr_Length(text);
        if (length != 10 && length != 16 && length != 19) return false;
        u32 year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
        if (!digits(0, 4, &year) || text[4] != u'-' || !digits(5, 2, &month) || text[7] != u'-' || !digits(8, 2, &day)) return false;
        if (length >= 16 && (text[10] != u'T' || !digits(11, 2, &hour) || text[13] != u':' || !digits(14, 2, &minute))) return false;
        if (length == 19 && (text[16] != u':' || !digits(17, 2, &second))) return false;
        constexpr u8 c_days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
        if (year < 1970 || month < 1 || month > 12 || day < 1 || day > c_days[month - 1] + (u32)(month == 2 && leap)) return false;
        if (hour > 23 || minute > 59 || second > 59) return false;
        *time = { (u16)year, (u16)month, (u16)day, (u16)hour, (u16)minute, (u16)second, 0 };
        return true;
    }

    u32 FindPerfElementCounter(const Json::Value& names)
    {
        if (!Json::IsArray(&names) || names.ArrayValue.Count != 2) return PerfElementCounterCount;
        const SChar* group = Json::AsString(&names.ArrayValue.Items[0]);
        const SChar* name = Json::AsString(&names.ArrayValue.Items[1]);
        u32 k = 0;
        while (k < PerfElementCounterCount && !(Is(PerfElementCounters[k].Group, group) && Is(PerfElementCounters[k].Name, name))) ++k;
        return k;
    }

    bool TakesValue(const SChar* option)
    {
        for (const auto& info : c_options)
            if (Is(option, info.Name)) return info.TakesValue;
        return false;
    }

    bool TakesPath(const SChar* option)
    {
        return Is(option, S("--out")) || Is(option, S("--reference")) || Is(option, S("--files")) || Is(option, S("--virtual"))
            || Is(option, S("--image")) || Is(option, S("--body")) || Is(option, S("--from"));
    }

    const SChar* ResolvePaths(SArena* arena, const SChar* option, const SChar* value,
        bool (*resolve)(const SChar* path, SChar* absolute, u32 capacity, void* user), void* user)
    {
        constexpr u32 c_capacity = FileSystem::MaxPathLength;
        const bool list = Is(option, S("--files")) || Is(option, S("--virtual"));
        const u32 length = SStr_Length(value);
        u32 parts = 1;
        for (u32 i = 0; list && i < length; ++i) parts += value[i] == u',';
        auto* joined = SArena_PushArrayRaw<SChar>(arena, (size_t)parts * c_capacity + 1);
        u32 used = 0;
        for (u32 start = 0; start <= length;)
        {
            u32 end = start;
            while (end < length && !(list && value[end] == u',')) ++end;
            SChar path[c_capacity], absolute[c_capacity];
            if (end == start || end - start >= c_capacity) return nullptr;
            SStr_CopyCounted(path, c_capacity, value + start, end - start);
            if (!resolve(path, absolute, c_capacity, user)) return nullptr;
            if (used) joined[used++] = u',';
            used += SStr_Copy(joined + used, c_capacity, absolute);
            start = end + 1;
        }
        joined[used] = 0;
        return joined;
    }

    const SChar* LaunchOptions::Parse(const SChar* const* values)
    {
        Host::OffscreenDesc desc;
        bool light = false;
        if (values[Size] && !ParseSize(values[Size], &desc.Size)) return S("--size takes WxH in logical pixels from 1 to 16384.");
        if (values[Scale] && !ParseScale(values[Scale], &desc.Scale)) return c_scaleMessage;
        if (values[Theme] && !ParseTheme(values[Theme], &light)) return c_themeMessage;
        if (values[Clock] && !ParseClock(values[Clock], &desc.Clock)) return c_clockMessage;
        desc.SystemDark = !light;
        desc.ReducedMotion = values[ReducedMotion] != nullptr;
        Resolved = desc;
        for (u32 i = 0; i < Count; ++i) Arguments[i] = values[i];
        return nullptr;
    }

    void LaunchOptions::Inherit(const LaunchOptions& other)
    {
        const SChar* merged[Count];
        for (u32 i = 0; i < Count; ++i) merged[i] = Arguments[i] ? Arguments[i] : other.Arguments[i];
        S_FAIL_IF(Parse(merged), S("Inherited launch settings were already validated"));
    }

    bool LaunchOptions::operator==(const LaunchOptions& other) const
    {
        const auto& a = Resolved;
        const auto& b = other.Resolved;
        return a.Size.Width == b.Size.Width && a.Size.Height == b.Size.Height && a.Scale == b.Scale
            && a.SystemDark == b.SystemDark && a.ReducedMotion == b.ReducedMotion
            && a.Clock.Year == b.Clock.Year && a.Clock.Month == b.Clock.Month && a.Clock.Day == b.Clock.Day
            && a.Clock.Hour == b.Clock.Hour && a.Clock.Minute == b.Clock.Minute && a.Clock.Second == b.Clock.Second
            && a.Clock.Milliseconds == b.Clock.Milliseconds && Offline == other.Offline && Preflight == other.Preflight;
    }

    bool ReadArguments(const SChar* const* words, u32 count, const OptionInfo* options, u32 optionCount, u64 allowed,
        u32 minPositionals, u32 maxPositionals, ArgumentSlots* slots)
    {
        auto problem = [&](const SChar* message, const SChar* option = nullptr)
        {
            slots->Problem = message;
            slots->Option = option;
            return false;
        };
        bool literal = false;
        for (u32 i = 0; i < count; ++i)
        {
            const SChar* word = words[i];
            if (!literal && Is(word, S("--")))
            {
                literal = true;
                continue;
            }
            if (literal || word[0] != u'-' || word[1] != u'-')
            {
                if (slots->PositionalCount == slots->Capacity) return problem(S("Too many arguments."));
                slots->Positionals[slots->PositionalCount++] = word;
                continue;
            }
            u32 option = optionCount;
            for (u32 o = 0; o < optionCount; ++o)
                if (Is(word, options[o].Name)) option = o;
            if (option == optionCount || !(allowed & (1ull << option))) return problem(S("This command does not take that option."), word);
            if (slots->Values[option]) return problem(S("An option was given twice."));
            if (!options[option].TakesValue) slots->Values[option] = S("");
            else if (++i < count && words[i][0]) slots->Values[option] = words[i];
            else return problem(S("The option needs a value."), word);
        }
        if (slots->PositionalCount < minPositionals || slots->PositionalCount > maxPositionals) return problem(S("Wrong number of arguments."));
        return true;
    }

    bool Split(SArena* arena, const SChar* line, u32 length, const SChar*** words, u32* count)
    {
        auto* text = SArena_PushArrayRaw<SChar>(arena, (size_t)length * 2 + 2);
        auto** values = SArena_PushArrayRaw<const SChar*>(arena, (size_t)length + 1);
        u32 found = 0, used = 0;
        for (u32 i = 0; i < length;)
        {
            if (line[i] == u' ' || line[i] == u'\t')
            {
                ++i;
                continue;
            }
            values[found++] = text + used;
            while (i < length && line[i] != u' ' && line[i] != u'\t')
            {
                const SChar c = line[i++];
                if (c == u'\'')
                {
                    while (i < length && line[i] != u'\'') text[used++] = line[i++];
                    if (i++ == length) return false;
                }
                else if (c == u'"')
                {
                    for (; i < length && line[i] != u'"'; ++i)
                    {
                        SChar d = line[i];
                        const SChar e = i + 1 < length ? line[i + 1] : 0;
                        if (d == u'\\' && (e == u'"' || e == u'\\' || e == u'n' || e == u't'))
                        {
                            d = e == u'n' ? u'\n' : e == u't' ? u'\t' : e;
                            ++i;
                        }
                        text[used++] = d;
                    }
                    if (i++ == length) return false;
                }
                else text[used++] = c;
            }
            text[used++] = 0;
        }
        *words = values;
        *count = found;
        return true;
    }
}
