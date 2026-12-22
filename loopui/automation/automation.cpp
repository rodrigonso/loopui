#include "loopui/pch.h"
#include "loopui/automation/automation_internal.h"
#include "loopui/automation/command_internal.h"
#include "loopui/automation/common_internal.h"
#include "loopui/core/perf_internal.h"
#include "loopui/core/time.h"
#include "loopui/core/types/synchronization.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/filesystem/filesystem_internal.h"
#include "loopui/runtime/http_internal.h"
#include "loopui/renderer/image.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/platform/input/input_internal.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/runtime/tasks_internal.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/host/host_internal.h"
#include "loopui/ui/components/composites/tabs/tabs.h"
#include "loopui/ui/components/controls/calendar.h"
#include "loopui/ui/components/controls/segmented_button.h"
#include "loopui/ui/components/controls/slider.h"
#include "loopui/ui/components/controls/split_view.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/input/actions.h"
#include "loopui/ui/settings.h"
#include "loopui/ui/ui.h"
#include "loopui/ui/ui_internal.h"
#include <algorithm>
#include <initializer_list>
#include <math.h>

namespace Automation
{
    namespace
    {
        constexpr u32 c_maxPath = FileSystem::MaxPathLength;
        constexpr u32 c_maxHttpRules = 64;
        constexpr u32 c_maxHttpRequests = 1024;
        constexpr u32 c_maxFileChanges = 1024;

        struct HttpRule
        {
            enum Type : u8 { Respond, Fail, Hold };
            Type Kind = Respond;
            const SChar* Pattern = nullptr;
            bool HasMethod = false;
            Http::Method Method = Http::Method::Get;
            u32 Times = 0;
            u32 Used = 0;
            bool Spent = false;
            u32 Status = 200;
            const void* Body = nullptr;
            u64 BodyLength = 0;
            Http::Header* Headers = nullptr;
            u32 HeaderCount = 0;
        };

        struct HttpRequest
        {
            u32 Id = 0;
            Http::Method Method = Http::Method::Get;
            const SChar* Url = nullptr;
            const SChar* Served = nullptr;
            u32 Status = 0;
            Http::Error Error = Http::Error::None;
            bool Done = false;
        };

        struct FileChange
        {
            FileSystem::Internal::Change Kind;
            const SChar* Path;
            const SChar* To;
        };

        struct IndexedElements
        {
            const Json::Value* Items = nullptr;
            u32 Count = 0;
            u64* Keys = nullptr;
            u32* Parents = nullptr;
            u32* Slots = nullptr;
            u32 Mask = 0;

            u32 Slot(u64 key) const
            {
                u32 slot = (u32)((key * 0x9E3779B97F4A7C15ULL) >> 40) & Mask;
                while (Slots[slot] != UINT32_MAX && Keys[Slots[slot]] != key) slot = (slot + 1) & Mask;
                return slot;
            }

            u32 IndexOf(u64 key) const { return key ? Slots[Slot(key)] : UINT32_MAX; }
            const Json::Value* At(u32 index) const { return index < Count ? &Items[index] : nullptr; }
            const Json::Value* Find(u64 key) const { return At(IndexOf(key)); }
        };
    }

    struct Engine
    {
        SArena* Permanent = nullptr;
        Host::Instance* Host = nullptr;
        SChar ImageDirectory[c_maxPath] = {};
        bool HasImageDirectory = false;
        void (*OnFrame)(void* user) = nullptr;
        void* OnFrameUser = nullptr;

        SArena* Arena = nullptr;
        SArena* LineArena = nullptr;
        SArena* SnapshotArena = nullptr;
        SArena* PixelArena = nullptr;
        SArena* DesktopArena = nullptr;
        Desktop::Result DesktopAnswer = { .Outcome = Desktop::Status::Unsupported };

        const SChar* Error = nullptr;
        bool Fatal = false;
        Json::Value Details = {};
        Json::Value Hint = {};
        Json::Value Result = {};
        Json::Value Reply = {};

        bool Dragging = false;
        Input::DropPayload* HeldDrop = nullptr;

        SArena* HttpArena = nullptr;
        HttpRule Rules[c_maxHttpRules] = {};
        u32 RuleCount = 0;
        bool Offline = false;
        SArena* RequestArena = nullptr;
        HttpRequest Requests[c_maxHttpRequests] = {};
        u32 RequestCount = 0;
        u32 RequestsDropped = 0;

        Host::AutomationDriver* Driver = nullptr;

        SChar DataDirectory[c_maxPath] = {};
        SChar Folders[c_maxPath] = {};
        SLock FilesLock = {};
        SArena* FilesArena = nullptr;
        FileChange Changes[c_maxFileChanges] = {};
        u32 ChangeCount = 0;
        u32 ChangesDropped = 0;

        u32 Frame = 0;
        UI::FrameSnapshot Snapshot = {};
        IndexedElements Index = {};
        bool HasRoot = false;
        Json::Value EmptyRoot = {};
    };

    namespace
    {
        using Input::Event;
        using Input::EventKind;
        namespace FrameReason = UI::FrameReason;

        Engine* g = nullptr;

        Json::Value Text(const SChar* text) { return Json::MakeString(g->Arena, text); }
        Json::Value Object() { return Json::MakeObject(g->Arena, 4); }
        void Set(Json::Value* object, const SChar* name, const Json::Value& value)
        {
            if (Json::IsNull(object)) *object = Object();
            Json::ObjectSet(g->Arena, object, name, value);
        }
        void Detail(const SChar* name, const Json::Value& value) { Set(&g->Details, name, value); }
        bool Fail(const SChar* code, const SChar* message = nullptr)
        {
            if (g->Fatal) return false;
            g->Error = code;
            if (message) Detail(S("message"), Text(message));
            return false;
        }
        bool FailFatal(const SChar* code, const SChar* message = nullptr)
        {
            Fail(code, message);
            g->Fatal = true;
            return false;
        }
        bool Invalid(const SChar* message) { return FailFatal(S("invalid_arguments"), message); }

        bool Flag(const Json::Value* object, const SChar* name)
        {
            const auto* value = Field(object, name);
            return value && Json::AsBool(value);
        }
        f64 Number(const Json::Value* object, const SChar* name) { return Json::AsNumber(Field(object, name)); }
        using Json::Equal;
        bool Named(const Json::Value* value, const SChar* name) { return String(value) && Is(Json::AsString(value), name); }

        struct Report
        {
            Host::FrameOutput Output = {};
            bool Events = false;
            Tasks::Internal::Activity Tasks = {};
            u32 Requests = 0;
        };
        Report Current()
        {
            Report report;
            EventQueue::Queue* events = Host::GetEvents(g->Host);
            report.Output = Host::GetLastOutput(g->Host);
            report.Events = !EventQueue::IsEmpty(events);
            report.Tasks = Tasks::Internal::Snapshot(events);
            Http::Internal::Activity requests[Http::Internal::c_maxRequestSlots];
            const u32 count = Http::Internal::Snapshot(events, requests);
            for (u32 i = 0; i < count; ++i)
                if (!requests[i].AwaitingReply) ++report.Requests;
            return report;
        }

        bool Closed() { return Host::GetLastOutput(g->Host).ShutdownRequested; }

        bool UserActive() { return Host::GetAutomationState(g->Host).Activity == Host::AutomationActivity::Yielding; }
        bool NeedsObservation() { return g->Driver->NeedsObservation(Host::GetLastOutput(g->Host).InputRevision); }
        bool Interrupted() { return g->Driver && g->Driver->Acting() && NeedsObservation(); }

        bool Step(u64 deltaUs = DefaultFrameDeltaUs)
        {
            if (Closed()) return FailFatal(S("app_closed"));
            const Host::FrameOutput& output = Host::Step(g->Host, deltaUs);
            g->HasRoot = false;
            if (output.ShutdownRequested) return FailFatal(S("app_closed"));
            g->Frame = output.Frame;
            if (g->OnFrame) g->OnFrame(g->OnFrameUser);
            if (Interrupted())
                return Fail(S("interrupted"), S("User input interrupted this action. Run 'wait --user-idle --observe ID' or "
                    "'wait --user-idle' then 'query --interactive'. Check for partial changes before retrying."));
            return true;
        }

        const Json::Value* Root()
        {
            if (g->HasRoot) return &g->Snapshot.Root;
            g->Index = {};
            if (Closed())
            {
                FailFatal(S("app_closed"));
                return &g->EmptyRoot;
            }
            Host::BindContext(Host::GetContext(g->Host));
            SArena_Reset(g->SnapshotArena);
            const bool counting = Perf::IsEnabled();
            Perf::Enable(false);
            g->Snapshot = UI::CaptureFrame(g->SnapshotArena);
            Perf::Enable(counting);
            g->HasRoot = true;
            return &g->Snapshot.Root;
        }

        bool Push(const Event& event)
        {
            if (Closed()) return FailFatal(S("app_closed"));
            return EventQueue::Post(Host::GetEvents(g->Host), event, true) || Fail(S("queue_full"));
        }

        const Json::Value* Elements()
        {
            static Json::Value s_none = Json::MakeArray(nullptr, 0);
            const auto* elements = Field(Root(), S("elements"));
            return elements && Json::IsArray(elements) ? elements : &s_none;
        }
        const Json::Value* Pointer() { return Field(Root(), S("pointer")); }

        u64 IdentityValue(const Json::Value* identity)
        {
            if (!String(identity)) return 0;
            const SChar* text = Json::AsString(identity);
            if (text[0] != u'0' || text[1] != u'x') return 0;
            u64 value = 0;
            for (const SChar* c = text + 2; *c; ++c)
            {
                const u32 digit = *c >= u'0' && *c <= u'9' ? (u32)(*c - u'0') : *c >= u'a' && *c <= u'f' ? (u32)(*c - u'a' + 10) : 16;
                if (digit == 16) return 0;
                value = value << 4 | digit;
            }
            return value;
        }

        const IndexedElements& IndexElements()
        {
            auto& index = g->Index;
            if (g->HasRoot && index.Slots) return index;
            const auto* elements = Elements();
            index.Items = elements->ArrayValue.Items;
            index.Count = elements->ArrayValue.Count;
            u32 capacity = 16;
            while (capacity < index.Count * 2) capacity <<= 1;
            index.Mask = capacity - 1;
            index.Keys = SArena_PushArrayRaw<u64>(g->SnapshotArena, index.Count);
            index.Parents = SArena_PushArrayRaw<u32>(g->SnapshotArena, index.Count);
            index.Slots = SArena_PushArrayRaw<u32>(g->SnapshotArena, capacity);
            std::fill_n(index.Slots, capacity, UINT32_MAX);
            for (u32 i = 0; i < index.Count; ++i)
            {
                const u64 key = IdentityValue(Field(&index.Items[i], S("elementId")));
                index.Keys[i] = key;
                if (!key) continue;
                u32& slot = index.Slots[index.Slot(key)];
                if (slot == UINT32_MAX) slot = i;
            }
            for (u32 i = 0; i < index.Count; ++i) index.Parents[i] = index.IndexOf(IdentityValue(Field(&index.Items[i], S("parent"))));
            return index;
        }

        void NotifyInput(Host::AutomationAction action, const Json::Value* identity = nullptr)
        {
            // Suppress helper gestures such as the focus click inside a type command.
            if (!g->Driver || g->Driver->InputAction != action.Kind) return;
            g->Driver->LastInputUs = EventQueue::Now(Host::GetEvents(g->Host));
            if (identity) action.Target = UI::ElementID(IdentityValue(identity));
            Host::NotifyAutomationAction(g->Host, action);
        }

        // Snapshot values die with the next frame's snapshot; identities that must outlive one are copied.
        Json::Value Keep(const Json::Value* identity) { return String(identity) ? Text(Json::AsString(identity)) : Json::MakeNull(); }
        const Json::Value* ByIdentity(const Json::Value* identity)
        {
            const u64 key = IdentityValue(identity);
            if (!key) return nullptr;
            return IndexElements().Find(key);
        }
        const Json::Value* Parent(const Json::Value* element)
        {
            const auto& index = IndexElements();
            return index.At(index.Parents[element - index.Items]);
        }
        bool Within(const Json::Value* element, const Json::Value* ancestor)
        {
            for (; element; element = Parent(element))
                if (element == ancestor) return true;
            return false;
        }
        bool IsTextEditor(const Json::Value* element)
        {
            const auto* type = Field(element, S("type"));
            return Named(type, UI::TextInput::Result::TypeName) || Named(type, UI::TextEditor::Result::TypeName);
        }

        bool Shows(const Json::Value* element, const Json::Value* text)
        {
            const auto* data = Field(element, S("data"));
            return Equal(Field(data, S("text")), text) || Equal(Field(data, S("label")), text);
        }
        // With a type, an element also shows the text when it holds an element that does, as a row holds its title.
        bool ShowsText(const Json::Value* element, const Json::Value* text, bool holds)
        {
            if (Shows(element, text)) return true;
            if (!holds) return false;
            const auto* elements = Elements();
            for (u32 i = 0; i < elements->ArrayValue.Count; ++i)
            {
                const auto* candidate = &elements->ArrayValue.Items[i];
                if (candidate != element && Shows(candidate, text) && Within(candidate, element)) return true;
            }
            return false;
        }
        bool Related(const Json::Value* a, const Json::Value* b) { return Within(a, b) || Within(b, a); }
        bool Inside(const Json::Value* element, const Json::Value* containerId)
        {
            for (const auto* parent = Parent(element); parent; parent = Parent(parent))
                if (Equal(Field(parent, S("id")), containerId)) return true;
            return false;
        }

        bool Matches(const Json::Value* element, const Json::Value* selector)
        {
            if (String(selector)) return Equal(Field(element, S("id")), selector);
            if (!selector || !Json::IsObject(selector)) return false;
            if (const auto* path = Field(selector, S("path")))
            {
                const auto* elements = Elements();
                if (!Json::IsArray(path) || !path->ArrayValue.Count || !elements->ArrayValue.Count) return false;
                const auto* current = element;
                for (u32 i = path->ArrayValue.Count; i > 0; --i)
                {
                    if (!current || !Equal(Field(current, S("id")), &path->ArrayValue.Items[i - 1])) return false;
                    current = Parent(current);
                }
                return current && Equal(Field(current, S("elementId")), Field(&elements->ArrayValue.Items[0], S("elementId")));
            }
            const auto* id = Field(selector, S("id"));
            const auto* type = Field(selector, S("type"));
            const auto* identity = Field(selector, S("elementId"));
            const auto* name = Field(selector, S("name"));
            const auto* text = Field(selector, S("text"));
            const auto* in = Field(selector, S("in"));
            return (id || type || identity || name || text || in) && (!id || Equal(Field(element, S("id")), id))
                && (!type || Equal(Field(element, S("type")), type))
                && (!identity || Equal(Field(element, S("elementId")), identity))
                && (!name || Equal(Field(element, S("name")), name))
                && (!in || Inside(element, in))
                && (!text || ShowsText(element, text, type != nullptr));
        }
        Json::Value Copy(const Json::Value* value)
        {
            if (!value) return Json::MakeNull();
            if (String(value)) return Text(Json::AsString(value));
            if (Json::IsArray(value))
            {
                auto result = Json::MakeArray(g->Arena, value->ArrayValue.Count);
                for (u32 i = 0; i < value->ArrayValue.Count; ++i) Json::ArrayPush(g->Arena, &result, Copy(&value->ArrayValue.Items[i]));
                return result;
            }
            if (Json::IsObject(value))
            {
                auto result = Json::MakeObject(g->Arena, value->ObjectValue.Count);
                for (u32 i = 0; i < value->ObjectValue.Count; ++i)
                    Set(&result, value->ObjectValue.Members[i].Key, Copy(&value->ObjectValue.Members[i].Value));
                return result;
            }
            return *value;
        }

        Json::Value Join(const SChar* const* parts, u32 count, SChar separator)
        {
            u32 length = 0;
            for (u32 i = 0; i < count; ++i) length += SStr_Length(parts[i]) + 1;
            SChar* text = SArena_PushArrayRaw<SChar>(g->Arena, (size_t)length + 1);
            u32 at = 0;
            for (u32 i = 0; i < count; ++i)
            {
                if (i) text[at++] = separator;
                const u32 size = SStr_Length(parts[i]);
                memcpy(text + at, parts[i], size * sizeof(SChar));
                at += size;
            }
            text[at] = 0;
            return Text(text);
        }

        Json::Value Describe(const Json::Value* element, bool includePath = true)
        {
            constexpr const SChar* c_keys[] = { S("id"), S("type"), S("name"), S("elementId") };
            auto result = Object();
            for (const SChar* key : c_keys)
                if (const auto* value = Field(element, key); String(value)) Set(&result, key, Copy(value));
            if (!includePath) return result;
            constexpr u32 c_maxDepth = 64;
            const SChar* ids[c_maxDepth];
            u32 depth = 0;
            for (const auto* parent = Parent(element); parent && depth < c_maxDepth; element = parent, parent = Parent(parent))
                ids[c_maxDepth - ++depth] = Json::AsString(Field(element, S("id")));
            Set(&result, S("path"), Join(ids + c_maxDepth - depth, depth, u'/'));
            return result;
        }

        u32 Distance(const SChar* a, const SChar* b)
        {
            constexpr u32 c_max = 128;
            const u32 m = SStr_Length(a), n = SStr_Length(b);
            if (m > c_max || n > c_max) return UINT32_MAX;
            u32 rows[3][c_max + 1];
            for (u32 j = 0; j <= n; ++j) rows[1][j] = j;
            for (u32 i = 1; i <= m; ++i)
            {
                u32* before = rows[(i + 2) % 3];
                u32* above = rows[i % 3];
                u32* row = rows[(i + 1) % 3];
                row[0] = i;
                for (u32 j = 1; j <= n; ++j)
                {
                    const SChar x = SChar_ToLowerAscii(a[i - 1]), y = SChar_ToLowerAscii(b[j - 1]);
                    row[j] = min(min(above[j] + 1, row[j - 1] + 1), above[j - 1] + (x == y ? 0u : 1u));
                    if (i > 1 && j > 1 && x == SChar_ToLowerAscii(b[j - 2]) && SChar_ToLowerAscii(a[i - 2]) == y)
                        row[j] = min(row[j], before[j - 2] + 1);
                }
            }
            return rows[(m + 1) % 3][n];
        }
        bool Near(const SChar* query, const SChar* actual, u32 distance)
        {
            const u32 length = SStr_Length(query);
            return distance <= max(1u, length / 3) || (length >= 3 && (Contains(actual, query) || (SStr_Length(actual) >= 3 && Contains(query, actual))));
        }

        struct TargetMatches
        {
            static constexpr u32 Limit = 10;
            const Json::Value* Items[Limit] = {};
            u32 Count = 0;
        };

        TargetMatches Find(const Json::Value* selector, u32 stopAfter = UINT32_MAX)
        {
            TargetMatches matches;
            const auto* elements = Elements();
            for (u32 i = 0; i < elements->ArrayValue.Count; ++i)
            {
                const auto* element = &elements->ArrayValue.Items[i];
                if (!Matches(element, selector)) continue;
                if (matches.Count < TargetMatches::Limit) matches.Items[matches.Count] = element;
                if (++matches.Count == stopAfter) break;
            }
            return matches;
        }

        template <typename T, typename Better>
        void InsertTop(T* best, u32* found, u32 limit, const T& item, Better better)
        {
            u32 at = *found;
            while (at > 0 && better(item, best[at - 1])) --at;
            if (at >= limit) return;
            for (u32 j = min(*found, limit - 1); j > at; --j) best[j] = best[j - 1];
            best[at] = item;
            *found = min(*found + 1, limit);
        }

        // Populates typeSuggestions (close mounted types) or mountedTypes (all unique mounted types)
        // when the requested --type does not match any mounted element.
        void AddTypeHint(const Json::Value* selector, Json::Value* dest)
        {
            if (!selector || !Json::IsObject(selector)) return;
            const auto* typeValue = Field(selector, S("type"));
            if (!String(typeValue)) return;
            const SChar* wanted = Json::AsString(typeValue);
            const auto* elements = Elements();
            constexpr u32 c_maxTypes = 128;
            const SChar* unique[c_maxTypes];
            u32 count = 0;
            for (u32 i = 0; i < elements->ArrayValue.Count; ++i)
            {
                const auto* t = Field(&elements->ArrayValue.Items[i], S("type"));
                if (!String(t)) continue;
                const SChar* name = Json::AsString(t);
                if (Is(name, wanted)) return;
                bool seen = false;
                for (u32 j = 0; j < count; ++j)
                    if (Is(unique[j], name)) { seen = true; break; }
                if (!seen && count < c_maxTypes) unique[count++] = name;
            }
            if (!count) return;
            std::sort(unique, unique + count, [](const SChar* a, const SChar* b) { return SStr_Compare(a, b) < 0; });

            constexpr u32 c_maxSuggestions = 5;
            struct Match { const SChar* Name; u32 Distance; } best[c_maxSuggestions];
            u32 found = 0;
            for (u32 i = 0; i < count; ++i)
            {
                const u32 d = Distance(wanted, unique[i]);
                if (!Near(wanted, unique[i], d)) continue;
                InsertTop(best, &found, c_maxSuggestions, Match{ unique[i], d },
                    [](const Match& a, const Match& b) { return a.Distance < b.Distance; });
            }
            auto arr = Json::MakeArray(g->Arena, found ? found : count);
            if (found)
                for (u32 i = 0; i < found; ++i) Json::ArrayPush(g->Arena, &arr, Text(best[i].Name));
            else
                for (u32 i = 0; i < count; ++i) Json::ArrayPush(g->Arena, &arr, Text(unique[i]));
            Set(dest, found ? S("typeSuggestions") : S("mountedTypes"), arr);
        }

        void Suggest(const Json::Value* selector)
        {
            const SChar* wanted[3] = {};
            constexpr const SChar* c_keys[3] = { S("id"), S("type"), S("name") };
            const Json::Value* in = nullptr;
            if (String(selector)) wanted[0] = Json::AsString(selector);
            else if (selector && Json::IsObject(selector))
            {
                if (Field(selector, S("elementId"))) return;
                in = Field(selector, S("in"));
                const auto* path = Field(selector, S("path"));
                if (path && Json::IsArray(path) && path->ArrayValue.Count)
                    wanted[0] = Json::AsString(&path->ArrayValue.Items[path->ArrayValue.Count - 1]);
                for (u32 k = 0; k < 3; ++k)
                    if (const auto* value = Field(selector, c_keys[k]); String(value)) wanted[k] = Json::AsString(value);
            }
            if (!wanted[0] && !wanted[1] && !wanted[2]) return;
            constexpr u32 c_maxSuggestions = 5;
            struct Candidate
            {
                const Json::Value* Element;
                u32 Inexact;
                u64 Distance;
            } best[c_maxSuggestions];
            u32 found = 0;
            const auto matchField = [&](const SChar* query, const SChar* actual, u32* distance, bool* exact) -> bool
            {
                if (Is(actual, query))
                {
                    *distance = 0;
                    *exact = true;
                    return true;
                }
                *exact = false;
                if (!*actual)
                {
                    *distance = UINT32_MAX;
                    return false;
                }
                *distance = Distance(query, actual);
                return Near(query, actual, *distance);
            };
            const auto* elements = Elements();
            auto scan = [&](bool scoped)
            {
                for (u32 i = 0; i < elements->ArrayValue.Count; ++i)
                {
                    const auto* element = &elements->ArrayValue.Items[i];
                    if (scoped && !Inside(element, in)) continue;
                    Candidate candidate = { element, 0, 0 };
                    bool allNear = true, anyEqual = false;
                    for (u32 k = 0; k < 3; ++k)
                    {
                        if (!wanted[k]) continue;
                        const auto* value = Field(element, c_keys[k]);
                        const SChar* actual = String(value) ? Json::AsString(value) : S("");
                        u32 distance = UINT32_MAX;
                        bool exact = false;
                        if (matchField(wanted[k], actual, &distance, &exact))
                        {
                            if (exact) anyEqual = true;
                            else
                            {
                                ++candidate.Inexact;
                                candidate.Distance += distance;
                            }
                            continue;
                        }
                        const u32 altKey = k == 0 && !wanted[2] ? 2u : (k == 2 && !wanted[0] ? 0u : 3u);
                        if (altKey < 3)
                        {
                            const auto* altValue = Field(element, c_keys[altKey]);
                            const SChar* altActual = String(altValue) ? Json::AsString(altValue) : S("");
                            u32 altDistance = UINT32_MAX;
                            bool altExact = false;
                            if (matchField(wanted[k], altActual, &altDistance, &altExact))
                            {
                                candidate.Inexact += altExact ? 1u : 2u;
                                candidate.Distance += altDistance;
                                continue;
                            }
                        }
                        allNear = false;
                        ++candidate.Inexact;
                        candidate.Distance += distance;
                    }
                    if (!allNear && !anyEqual) continue;
                    InsertTop(best, &found, c_maxSuggestions, candidate, [](const Candidate& a, const Candidate& b)
                    {
                        return a.Inexact < b.Inexact || (a.Inexact == b.Inexact && a.Distance < b.Distance);
                    });
                }
            };
            if (in) scan(true);
            if (!found) scan(false);
            if (found)
            {
                auto suggestions = Json::MakeArray(g->Arena, found);
                for (u32 i = 0; i < found; ++i) Json::ArrayPush(g->Arena, &suggestions, Describe(best[i].Element));
                Detail(S("suggestions"), suggestions);
            }
            AddTypeHint(selector, &g->Details);
        }

        const Json::Value* Resolve(const Json::Value* selector, const SChar* missingError = S("missing_target"))
        {
            const auto matches = Find(selector);
            if (matches.Count == 1) return matches.Items[0];
            if (!matches.Count)
            {
                if (missingError)
                {
                    Suggest(selector);
                    Fail(missingError);
                }
                return nullptr;
            }
            const u32 shown = min(matches.Count, TargetMatches::Limit);
            auto list = Json::MakeArray(g->Arena, shown);
            for (u32 i = 0; i < shown; ++i) Json::ArrayPush(g->Arena, &list, Describe(matches.Items[i]));
            Detail(S("count"), Json::MakeNumber(matches.Count));
            Detail(S("matches"), list);
            Fail(S("ambiguous_target"));
            return nullptr;
        }

        constexpr char c_shiftPairs[] = "`~1!2@3#4$5%6^7&8*9(0)-_=+[{]}\\|;:'\",<.>/?";

        u32 Translate(Input::Key& key, u16& modifiers)
        {
            u32 text = 0;
            if (key.IsCharacter())
            {
                u32 c = key.AsCharacter();
                if (c >= u'A' && c <= u'Z')
                {
                    c += u'a' - u'A';
                    modifiers |= Input::Modifier::Shift;
                }
                text = c >= u'a' && c <= u'z' && (modifiers & Input::Modifier::Shift) ? c - (u'a' - u'A') : c;
                for (u32 i = 0; i + 1 < sizeof(c_shiftPairs) - 1; i += 2)
                {
                    if (c == (u32)c_shiftPairs[i + 1])
                    {
                        modifiers |= Input::Modifier::Shift;
                        c = (u32)c_shiftPairs[i];
                        break;
                    }
                    if (c == (u32)c_shiftPairs[i] && (modifiers & Input::Modifier::Shift))
                    {
                        text = (u32)c_shiftPairs[i + 1];
                        break;
                    }
                }
                key = Input::Keys::Character(c);
            }
            else
            {
                text = Input::Internal::KeyCodeCharacter(key.AsKeyCode());
            }
            return text;
        }

        bool PointerReleased()
        {
            const auto* buttons = Field(Pointer(), S("buttons"));
            if (Flag(buttons, S("left")) || Flag(buttons, S("middle")) || Flag(buttons, S("right"))) return Fail(S("pointer_busy"));
            return true;
        }
        bool ResolvePointerTarget(const Json::Value* selector, Json::Value* identity)
        {
            if (!PointerReleased()) return false;
            const auto* target = Resolve(selector);
            if (!target) return false;
            *identity = Keep(Field(target, S("elementId")));
            return true;
        }
        Point32 Physical(Point32 logical)
        {
            const f64 scale = Number(Root(), S("scale"));
            return { (i32)(logical.X * scale), (i32)(logical.Y * scale) };
        }
        bool Move(Point32 logical)
        {
            Event event = {};
            event.Kind = EventKind::MouseMove;
            event.Position = Physical(logical);
            return Push(event);
        }
        bool Button(Input::PointerButton button, bool down, u16 modifiers)
        {
            Event event = {};
            event.Kind = down ? EventKind::PointerDown : EventKind::PointerUp;
            event.PointerButton = button;
            event.Modifiers = modifiers;
            return Push(event);
        }
        void ReportActivated(bool activated) { Set(&g->Result, S("activated"), Json::MakeBool(activated)); }
        bool Follow()
        {
            for (u32 i = 0; i < 8 && (Current().Output.Reasons & FrameReason::Input); ++i)
                if (!Step()) return false;
            return true;
        }

        Json::Value Point(Point32 point)
        {
            Json::Value value = Object();
            Set(&value, S("x"), Json::MakeNumber(point.X));
            Set(&value, S("y"), Json::MakeNumber(point.Y));
            return value;
        }

        bool Transparent(const Json::Value* element)
        {
            const auto* opacity = Field(Field(element, S("style")), S("opacity"));
            return opacity && Json::IsNumber(opacity) && opacity->NumberValue <= 0;
        }
        const Json::Value* VisualParent(const Json::Value* element)
        {
            const auto* visual = Field(element, S("visualParent"));
            return visual ? ByIdentity(visual) : Parent(element);
        }
        const Json::Value* GeometryBox(const Json::Value* element, const SChar* name)
        {
            const auto* geometry = Field(element, S("geometry"));
            const auto* box = Field(geometry, name);
            return box ? box : Field(geometry, S("border"));
        }
        i32 ScrollDeltaAxis(f64 elMin, f64 elMax, f64 clipMin, f64 clipMax, f64 pos, f64 overflow)
        {
            if (overflow <= 0 || clipMax <= clipMin) return 0;
            if (elMax > clipMax && elMin > clipMin)
            {
                const f64 need = fmin(elMax - clipMax, elMin - clipMin);
                const f64 room = fmax(0.0, overflow - pos);
                return room > 0 ? (i32)ceil(fmin(need, room)) : 0;
            }
            if (elMin < clipMin && elMax < clipMax)
            {
                const f64 need = fmax(elMin - clipMin, elMax - clipMax);
                const f64 room = fmax(0.0, pos);
                return room > 0 ? (i32)floor(fmax(need, -room)) : 0;
            }
            return 0;
        }
        struct ScrollAdjustment
        {
            const Json::Value* Ancestor = nullptr;
            i32 DeltaX = 0;
            i32 DeltaY = 0;
        };

        bool FindScrollAdjustment(const Json::Value* element, ScrollAdjustment* out)
        {
            const auto* border = Field(Field(element, S("geometry")), S("border"));
            if (!border) return false;
            const f64 elW = Number(border, S("width"));
            const f64 elH = Number(border, S("height"));
            if (elW <= 0 || elH <= 0) return false;
            const f64 elL = Number(border, S("x"));
            const f64 elT = Number(border, S("y"));
            const f64 elR = elL + elW;
            const f64 elB = elT + elH;
            for (const auto* ancestor = VisualParent(element); ancestor; ancestor = VisualParent(ancestor))
            {
                const auto* scroll = Field(ancestor, S("scroll"));
                if (!scroll) continue;
                const auto* box = GeometryBox(ancestor, S("content"));
                if (!box) continue;
                f64 clipL = Number(box, S("x")), clipT = Number(box, S("y"));
                f64 clipR = clipL + Number(box, S("width")), clipB = clipT + Number(box, S("height"));
                if (const auto* hit = Field(Field(ancestor, S("geometry")), S("hit")))
                {
                    const f64 hitL = Number(hit, S("x")), hitT = Number(hit, S("y"));
                    clipL = fmax(clipL, hitL);
                    clipT = fmax(clipT, hitT);
                    clipR = fmin(clipR, hitL + Number(hit, S("width")));
                    clipB = fmin(clipB, hitT + Number(hit, S("height")));
                }
                const auto* tx = Field(scroll, S("targetX"));
                const auto* ty = Field(scroll, S("targetY"));
                const f64 posX = tx && Json::IsNumber(tx) ? tx->NumberValue : Number(scroll, S("x"));
                const f64 posY = ty && Json::IsNumber(ty) ? ty->NumberValue : Number(scroll, S("y"));
                const i32 dx = ScrollDeltaAxis(elL, elR, clipL, clipR, posX, Number(scroll, S("overflowWidth")));
                const i32 dy = ScrollDeltaAxis(elT, elB, clipT, clipB, posY, Number(scroll, S("overflowHeight")));
                if (dx == 0 && dy == 0) continue;
                *out = { ancestor, dx, dy };
                return true;
            }
            return false;
        }
        void DescribeClipped(const Json::Value* element)
        {
            const auto* border = Field(Field(element, S("geometry")), S("border"));
            if (!border) return;
            Detail(S("border"), Copy(border));
            ScrollAdjustment adj;
            if (!FindScrollAdjustment(element, &adj)) return;
            Detail(S("scrollTarget"), Describe(adj.Ancestor));
            Detail(S("scrollDelta"), Point({ adj.DeltaX, adj.DeltaY }));
        }
        const SChar* AimPoint(const Json::Value* element, Point32* point, const Point32* offset = nullptr)
        {
            if (Flag(Field(element, S("behavior")), S("disabled"))) return S("disabled_target");
            for (auto* ancestor = element; ancestor; ancestor = VisualParent(ancestor))
            {
                if (Transparent(ancestor)) return S("invisible_target");
                if (Field(Field(ancestor, S("geometry")), S("transform"))) return S("transformed_target");
            }
            const auto* hit = GeometryBox(element, S("hit"));
            const f64 width = Number(hit, S("width"));
            const f64 height = Number(hit, S("height"));
            if (width <= 0 || height <= 0)
            {
                DescribeClipped(element);
                return S("clipped_target");
            }
            if (offset && (offset->X >= width || offset->Y >= height))
            {
                Detail(S("hit"), Copy(hit));
                return S("outside_target");
            }
            const Point32 within = offset ? *offset : Point32{ (i32)width / 2, (i32)height / 2 };
            *point = { (i32)Number(hit, S("x")) + within.X, (i32)Number(hit, S("y")) + within.Y };
            return nullptr;
        }
        const SChar* Routed(const SChar* purpose, const Json::Value& identity)
        {
            const auto* hit = ByIdentity(Field(Pointer(), purpose));
            const auto* target = ByIdentity(&identity);
            const bool reaches = Is(purpose, S("scroll")) ? Within(hit, target) : Related(hit, target);
            if (Is(purpose, S("hover")) && (!hit || reaches)) return nullptr;
            if (!hit) return S("unsupported_target");
            if (Flag(Field(hit, S("behavior")), S("disabled"))) return S("disabled_target");
            if (reaches) return nullptr;
            Detail(S("blockedBy"), Describe(hit));
            return S("blocked_target");
        }
        bool Aim(const Json::Value& identity, const SChar* purpose, Point32* at = nullptr, const Point32* offset = nullptr)
        {
            Point32 aimed = {};
            u32 restingFrames = 0;
            for (u32 attempt = 0; attempt < 5; ++attempt)
            {
                const auto* target = ByIdentity(&identity);
                if (!target) return Fail(S("missing_target"));
                Point32 point;
                if (const auto* error = AimPoint(target, &point, offset)) return Fail(error);
                if (attempt && point.X == aimed.X && point.Y == aimed.Y)
                {
                    if (++restingFrames == 2)
                    {
                        if (at) *at = aimed;
                        const auto* error = Routed(purpose, identity);
                        return error ? Fail(error) : true;
                    }
                }
                else
                {
                    restingFrames = 0;
                    aimed = point;
                    if (!Move(point)) return false;
                }
                if (!Step()) return false;
            }
            return Fail(S("moving_target"));
        }

        bool IsClipped(const Json::Value* element)
        {
            const auto* hit = GeometryBox(element, S("hit"));
            return Number(hit, S("width")) <= 0 || Number(hit, S("height")) <= 0;
        }
        bool PointIn(Point32 point, const Json::Value* box)
        {
            const f64 x = Number(box, S("x")), y = Number(box, S("y"));
            return point.X >= x && point.Y >= y && point.X < x + Number(box, S("width")) && point.Y < y + Number(box, S("height"));
        }
        bool Press(const Json::Value& identity, Input::PointerButton button = Input::PointerButton::Left, u32 count = 1, u16 modifiers = 0,
            const Point32* offset = nullptr, bool* activated = nullptr)
        {
            Point32 at = {};
            if (!Aim(identity, S("press"), &at, offset)) return false;
            NotifyInput({ .Kind = ActionKind::Click, .Modifiers = modifiers, .Click = { at, button, count } }, &identity);
            const Json::Value from = Copy(GeometryBox(ByIdentity(&identity), S("hit")));
            for (u32 i = 0; i < count; ++i)
            {
                if (!Button(button, true, modifiers) || !Step()) return false;
                // Something that landed in the press's frame, such as a completion, can move the target
                // from under the pointer, and the release then misses it.
                const auto* moved = ByIdentity(&identity);
                const auto* to = GeometryBox(moved, S("hit"));
                if (i == 0 && !Equal(to, &from) && (!to || !PointIn(at, to)))
                {
                    Detail(S("from"), from);
                    if (to) Detail(S("to"), Copy(to));
                    if (!Button(button, false, modifiers) || !Step()) return false;
                    return Fail(S("moved_target"));
                }
                const bool reached = Related(IndexElements().Find(UI::GetActiveID(button).Value), moved);
                if (!Button(button, false, modifiers) || !Step()) return false;
                if (activated) *activated = reached && UI::Internal::ClickedElement(button).IsValid();
            }
            return Step() && Follow();
        }

        bool ReadDropFile(const SChar* path, byte** bytes, u64* size)
        {
            if (FileSystem::ReadEntireFile(path, g->PixelArena, bytes, size, Input::MaxDropBytes)) return true;
            Detail(S("path"), Text(path));
            return Fail(S("unreadable_file"));
        }

        bool MakeDropPayload(const Command& c, Input::DropPayload** out)
        {
            namespace Drop = Input::Internal::Drop;
            SArena_Reset(g->PixelArena);
            Input::DropPayload* payload = Drop::Create();
            for (const SChar* list : { c.Files, c.VirtualFiles })
            {
                for (const SChar* start = list; start && *start;)
                {
                    const SChar* end = start;
                    while (*end && *end != u',') ++end;
                    SChar path[c_maxPath];
                    SStr_CopyCounted(path, c_maxPath, start, (u32)(end - start));
                    start = *end ? end + 1 : end;
                    if (list == c.Files)
                    {
                        Drop::AddFile(payload, path, SStr_Length(path));
                        continue;
                    }
                    byte* bytes = nullptr;
                    u64 size = 0;
                    if (!ReadDropFile(path, &bytes, &size))
                    {
                        Drop::Release(payload);
                        return false;
                    }
                    const SChar* name = path;
                    for (const SChar* at = path; *at; ++at)
                        if (*at == u'/' || *at == u'\\') name = at + 1;
                    byte* into = nullptr;
                    if (Drop::AddVirtualFile(payload, name, SStr_Length(name), size, &into) && size) memcpy(into, bytes, (size_t)size);
                }
            }
            if (c.Url) Drop::AddUrl(payload, c.Url, SStr_Length(c.Url));
            if (c.PlainText) Drop::SetText(payload, c.PlainText, SStr_Length(c.PlainText));
            if (c.Html) Drop::SetHtml(payload, c.Html, SStr_Length(c.Html), nullptr, 0);
            if (c.ImagePath)
            {
                byte* bytes = nullptr;
                u64 size = 0;
                const bool read = ReadDropFile(c.ImagePath, &bytes, &size);
                if (!read || size > UINT32_MAX || !Drop::SetImagePng(payload, bytes, (u32)size))
                {
                    Drop::Release(payload);
                    if (!read) return false;
                    Detail(S("path"), Text(c.ImagePath));
                    return Fail(S("invalid_image"));
                }
            }
            *out = payload;
            return true;
        }

        bool LeaveDrag()
        {
            if (!g->Dragging) return true;
            g->Dragging = false;
            Input::Internal::Drop::Release(g->HeldDrop);
            g->HeldDrop = nullptr;
            EventQueue::Sink(Host::GetEvents(g->Host)).DropLeave();
            return Step() && Follow();
        }

        bool DroppableWithin(const Json::Value* element)
        {
            for (; element; element = VisualParent(element))
                if (Flag(Field(element, S("behavior")), S("droppable"))) return true;
            return false;
        }

        bool Key(Input::Key key, u16 modifiers)
        {
            const u32 text = Translate(key, modifiers);
            NotifyInput({ .Kind = ActionKind::Key, .Modifiers = modifiers, .Key = key });
            const Event press = Input::Internal::KeyEvent(key, Input::KeyPhase::Press, modifiers);
            const Event release = Input::Internal::KeyEvent(key, Input::KeyPhase::Release, modifiers);
            return Push(press) && (!text || !press.IsTextKey() || Push(Input::Internal::TextEvent(text)))
                && Step() && Push(release) && Step() && Step() && Follow();
        }
        bool Type(const Json::Value* selector, const SChar* text, u32* completed)
        {
            const u32 length = SStr_Length(text);
            if (!length || length > 8192) return Fail(S("invalid_text"));
            u32 characters = 0;
            for (u32 i = 0; i < length; ++i)
            {
                ++characters;
                const SChar c = text[i];
                if (SChar_IsHighSurrogate(c))
                {
                    if (++i >= length || !SChar_IsLowSurrogate(text[i])) return Fail(S("invalid_text"));
                }
                else if (SChar_IsLowSurrogate(c) || (c < 32 && c != u'\n' && c != u'\t') || c == 127)
                    return Fail(S("invalid_text"));
            }
            if (selector)
            {
                const auto* target = Resolve(selector);
                if (!target) return false;
                if (!IsTextEditor(target))
                {
                    const auto* elements = Elements();
                    auto editors = Json::MakeArray(g->Arena, 4);
                    for (u32 i = 0; i < elements->ArrayValue.Count; ++i)
                    {
                        const auto* candidate = &elements->ArrayValue.Items[i];
                        if (IsTextEditor(candidate) && Within(candidate, target)) Json::ArrayPush(g->Arena, &editors, Describe(candidate));
                    }
                    if (editors.ArrayValue.Count) Detail(S("textTargets"), editors);
                    return Fail(S("not_text_target"));
                }
                if (Flag(Field(target, S("data")), S("readOnly"))) return Fail(S("read_only_target"));
                const Json::Value identity = Keep(Field(target, S("elementId")));
                if (!PointerReleased() || !Press(identity)) return false;
                if (!Within(ByIdentity(Field(Root(), S("focus"))), ByIdentity(&identity))) return Fail(S("focus_failed"));
            }
            const Json::Value focus = Keep(Field(Root(), S("focus")));
            const auto* focused = ByIdentity(&focus);
            const Json::Value* editor = focused;
            while (editor && !IsTextEditor(editor)) editor = Parent(editor);
            const auto* state = Field(Root(), S("focusState"));
            if (!editor || Flag(Field(focused, S("behavior")), S("disabled")) || !Named(state, S("active")))
            {
                Detail(S("keyboardFocus"), Copy(state));
                if (focused) Detail(S("focused"), Describe(focused));
                return Fail(S("not_text_target"), S("Typing needs an active editor. Use 'type ID TEXT' to click it first, "
                    "or 'click ID', 'key Primary+a', then 'type TEXT' to replace its contents."));
            }
            if (Flag(Field(editor, S("data")), S("readOnly"))) return Fail(S("read_only_target"));
            NotifyInput({ .Kind = ActionKind::Type, .Type = { characters } }, Field(editor, S("elementId")));
            auto stillFocused = [&]()
            {
                return (Equal(Field(Root(), S("focus")), &focus) && Named(Field(Root(), S("focusState")), S("active")))
                    || Fail(S("focus_changed"));
            };
            u32 pending = 0;
            auto flush = [&]()
            {
                if (pending && !Step()) return false;
                *completed += pending;
                pending = 0;
                return true;
            };
            for (u32 i = 0; i < length; ++i)
            {
                u32 scalar = text[i];
                if (SChar_IsHighSurrogate(text[i]))
                {
                    scalar = SChar_DecodeSurrogatePair(text[i], text[i + 1]);
                    ++i;
                }
                if (scalar == u'\n' || scalar == u'\t')
                {
                    const auto code = scalar == u'\n' ? Input::KeyCode::Enter : Input::KeyCode::Tab;
                    if (!flush() || !stillFocused() || !Key(Input::Key::FromCode(code), 0)) return false;
                    ++*completed;
                }
                else
                {
                    if (!pending && !stillFocused()) return false;
                    if (!Push(Input::Internal::TextEvent(scalar))) return false;
                    if (++pending == 64 && !flush()) return false;
                }
            }
            return flush() && Step() && Follow();
        }
        bool AimScroll(const Json::Value& identity)
        {
            if (!Aim(identity, S("scroll"))) return false;
            const auto* target = ByIdentity(&identity);
            const auto* routed = Field(Pointer(), S("scroll"));
            if (!target || !Field(target, S("scroll")) || Equal(routed, &identity)) return true;

            // The container's centre landed on a nested scrollable descendant; aim at an
            // unobstructed margin point on the container so wheel events scroll it directly.
            const auto* hit = GeometryBox(target, S("hit"));
            const i32 w = hit ? (i32)Number(hit, S("width")) : 0;
            const i32 h = hit ? (i32)Number(hit, S("height")) : 0;
            if (w <= 0 || h <= 0) return true;
            const i32 mx = w > 8 ? 4 : w / 4;
            const i32 my = h > 8 ? 4 : h / 4;
            const Point32 margins[] = {
                { mx, my }, { mx, h / 2 }, { w / 2, my }, { mx, h - 1 - my },
                { w / 2, h - 1 - my }, { w - 1 - mx, my }, { w - 1 - mx, h / 2 }, { w - 1 - mx, h - 1 - my },
            };
            for (const Point32& offset : margins)
            {
                if (Aim(identity, S("scroll"), nullptr, &offset) && Equal(Field(Pointer(), S("scroll")), &identity))
                    return true;
                if (g->Fatal || Interrupted()) return false;
                g->Error = nullptr;
                g->Details = {};
            }
            return Aim(identity, S("scroll"));
        }
        bool Scroll(const Json::Value& identity, Input::ScrollDelta delta, u16 modifiers)
        {
            if (!AimScroll(identity)) return false;
            NotifyInput({ .Kind = ActionKind::Scroll, .Modifiers = modifiers, .Scroll = delta }, &identity);
            return Push(Input::Internal::ScrollEvent(delta, modifiers)) && Step() && Follow();
        }
        bool ScrollIntoView(const Json::Value& identity)
        {
            Host::AutomationAction action = {};
            action.Kind = ActionKind::ScrollIntoView;
            NotifyInput(action, &identity);
            bool scrolled = false;
            i32 totalX = 0, totalY = 0;
            for (u32 pass = 0; pass < 16; ++pass)
            {
                const auto* el = ByIdentity(&identity);
                if (!el) return Fail(S("missing_target"));
                ScrollAdjustment adj;
                if (!FindScrollAdjustment(el, &adj)) break;

                // If the scrollable ancestor itself is clipped inside an outer scrollable container,
                // scroll the outer container first so Aim() can reach the inner scroller.
                for (u32 depth = 0; depth < 8 && IsClipped(adj.Ancestor); ++depth)
                {
                    ScrollAdjustment outer;
                    if (!FindScrollAdjustment(adj.Ancestor, &outer)) break;
                    adj = outer;
                }

                const Json::Value ancestorId = Keep(Field(adj.Ancestor, S("elementId")));
                const auto* beforeScroll = Field(adj.Ancestor, S("scroll"));
                const f64 beforeX = Number(beforeScroll, S("x"));
                const f64 beforeY = Number(beforeScroll, S("y"));
                if (!Scroll(ancestorId, { (f32)adj.DeltaX, (f32)adj.DeltaY, Input::ScrollUnit::Pixel }, 0))
                    return false;
                const Json::Value* afterScroll = nullptr;
                for (u32 settle = 0; settle <= 60; ++settle)
                {
                    const auto* anc = ByIdentity(&ancestorId);
                    afterScroll = anc ? Field(anc, S("scroll")) : nullptr;
                    if (settle == 60 || (!Field(afterScroll, S("targetX")) && !Field(afterScroll, S("targetY")))) break;
                    if (!Step()) return false;
                }
                const f64 afterX = Number(afterScroll, S("x"));
                const f64 afterY = Number(afterScroll, S("y"));
                if (fabs(afterX - beforeX) < 0.5 && fabs(afterY - beforeY) < 0.5) break;
                scrolled = true;
                totalX += (i32)llround(afterX - beforeX);
                totalY += (i32)llround(afterY - beforeY);
            }

            const auto* finalEl = ByIdentity(&identity);
            if (!finalEl) return Fail(S("missing_target"));
            if (IsClipped(finalEl))
            {
                DescribeClipped(finalEl);
                return Fail(S("clipped_target"));
            }

            Set(&g->Result, S("scrolled"), Json::MakeBool(scrolled));
            Set(&g->Result, S("delta"), Point({ totalX, totalY }));
            return true;
        }

        Json::Value PropertyPath(const Json::Value& given)
        {
            if (Field(&g->Snapshot.ElementDefaults, Json::AsString(given.ArrayValue.Items))) return given;
            auto path = Json::MakeArray(g->Arena, given.ArrayValue.Count + 1);
            Json::ArrayPush(g->Arena, &path, Text(S("data")));
            for (u32 i = 0; i < given.ArrayValue.Count; ++i) Json::ArrayPush(g->Arena, &path, given.ArrayValue.Items[i]);
            return path;
        }

        Json::Value PathText(const Json::Value& path, u32 replace = UINT32_MAX, const SChar* replacement = nullptr)
        {
            auto** names = SArena_PushArrayRaw<const SChar*>(g->Arena, path.ArrayValue.Count);
            for (u32 i = 0; i < path.ArrayValue.Count; ++i)
                names[i] = i == replace ? replacement : Json::AsString(&path.ArrayValue.Items[i]);
            return Join(names, path.ArrayValue.Count, u'.');
        }

        struct PropertySuggestion
        {
            const SChar* Key = nullptr;
            u32 Index = 0;
            u32 Distance = UINT32_MAX;
        };

        void SuggestProperty(const Json::Value& path, const UI::PropertyLookup& lookup, bool implied,
            PropertySuggestion* best, Json::Value* available = nullptr)
        {
            const bool first = implied && lookup.Depth <= 1;
            const u32 index = first ? 1 : lookup.Depth;
            if (index < best->Index) return;
            const Json::Value* levels[] = { first && lookup.Depth == 0 ? nullptr : lookup.Known, first ? &g->Snapshot.ElementDefaults : nullptr };
            const SChar* name = Json::AsString(&path.ArrayValue.Items[index]);
            for (const Json::Value* level : levels)
            {
                if (!Json::IsObject(level)) continue;
                for (u32 i = 0; i < level->ObjectValue.Count; ++i)
                {
                    const SChar* key = level->ObjectValue.Members[i].Key;
                    if (first && level == &g->Snapshot.ElementDefaults && Is(key, S("data"))) continue;
                    if (available) Json::ArrayPush(g->Arena, available, Text(key));
                    const u32 distance = Distance(name, key);
                    if ((index > best->Index || distance < best->Distance) && Near(name, key, distance))
                        *best = { key, index, distance };
                }
            }
        }

        const Json::Value* Property(const Json::Value* element, const Json::Value* given)
        {
            Root();
            const auto path = PropertyPath(*given);
            const UI::PropertyLookup lookup = UI::FindProperty(g->Snapshot, element, &path);
            if (lookup.Value) return lookup.Value;
            Detail(S("property"), PathText(path));
            Detail(S("type"), Copy(Field(element, S("type"))));
            if (Json::IsObject(lookup.Known))
            {
                const bool implied = path.ArrayValue.Count != given->ArrayValue.Count;
                auto available = Json::MakeArray(g->Arena, lookup.Known->ObjectValue.Count);
                PropertySuggestion best;
                SuggestProperty(path, lookup, implied, &best, &available);
                if (best.Key) Detail(S("suggestion"), Text(best.Key));
                Detail(S("available"), available);
            }
            FailFatal(S("unknown_property"));
            return nullptr;
        }

        bool Numeric(const Json::Value* value, f64* number)
        {
            Json::Value parsed = *value;
            if (String(value))
            {
                bool ok = false;
                const SChar* text = Json::AsString(value);
                parsed = Json::Parse(g->Arena, text, SStr_Length(text), &ok);
                if (!ok) return false;
            }
            if (!Json::IsNumber(&parsed)) return false;
            *number = parsed.NumberValue;
            return true;
        }

        bool Holds(const Json::Value* actual, const Predicate& condition)
        {
            const auto* op = condition.Operator;
            const auto* text = condition.Text;
            auto equal = [&](const Json::Value* item) { return Equal(item, &condition.Value) || Named(item, text); };
            if (Is(op, S("=="))) return equal(actual);
            if (Is(op, S("!="))) return !equal(actual);
            if (Is(op, S("contains")))
            {
                if (String(actual)) return !text[0] || Contains(Json::AsString(actual), text, true);
                for (u32 i = 0; Json::IsArray(actual) && i < actual->ArrayValue.Count; ++i)
                    if (equal(&actual->ArrayValue.Items[i])) return true;
                return false;
            }
            f64 number = 0;
            if (!Numeric(actual, &number)) return false;
            const f64 bound = condition.Value.NumberValue;
            if (Is(op, S("<"))) return number < bound;
            if (Is(op, S("<="))) return number <= bound;
            if (Is(op, S(">"))) return number > bound;
            return number >= bound;
        }

        void DescribeMismatch(const Predicate& condition, const Json::Value* actual)
        {
            Detail(S("actual"), Copy(actual));
            Detail(S("operator"), Text(condition.Operator));
            Detail(S("expected"), String(actual) ? Text(condition.Text) : condition.Value);
        }

        bool MatchesCondition(const Command& c)
        {
            const auto& condition = c.Condition;
            const bool asserting = c.Kind == ActionKind::Assert;
            const SChar* missingError = nullptr;
            if (asserting && !condition.Missing) missingError = condition.Operator ? S("missing_target") : S("assertion_failed");
            const auto* target = Resolve(&c.Target, missingError);
            if (!target) return condition.Missing && !g->Error;
            if (!condition.Operator) return !condition.Missing;
            const auto* actual = Property(target, &condition.Property);
            if (!actual) return false;
            if (Holds(actual, condition)) return true;
            if (asserting) DescribeMismatch(condition, actual);
            return false;
        }

        Json::Value ReasonNames(u32 reasons)
        {
            auto list = Json::MakeArray(g->Arena, 5);
            auto add = [&](bool present, const SChar* name)
            {
                if (present) Json::ArrayPush(g->Arena, &list, Text(name));
            };
            add(reasons & FrameReason::Input, S("input"));
            add(reasons & FrameReason::Animation, S("animation"));
            add(reasons & FrameReason::Layout, S("layout"));
            add(reasons & FrameReason::Window, S("window"));
            add(reasons & FrameReason::Decorative, S("decorative"));
            return list;
        }

        Json::Value DescribeRequesters(const Host::FrameOutput& output, u32 mask, bool includeReasons)
        {
            auto list = Json::MakeArray(g->Arena, output.RequesterCount);
            for (u32 i = 0; i < output.RequesterCount; ++i)
            {
                const u32 reasons = output.Requesters[i].Reasons & mask;
                if (!reasons) continue;
                Json::Value entry = Object();
                if (output.Requesters[i].ElementID.IsValid())
                {
                    SChar idText[19];
                    SStr_Format(idText, S("0x%016llx"), (unsigned long long)output.Requesters[i].ElementID.Value);
                    const Json::Value key = Text(idText);
                    if (const auto* element = ByIdentity(&key)) entry = Describe(element);
                    else Set(&entry, S("elementId"), key);
                }
                else Set(&entry, S("source"), Text(S("app")));
                if (includeReasons) Set(&entry, S("reasons"), ReasonNames(reasons));
                Json::ArrayPush(g->Arena, &list, entry);
            }
            return list;
        }

        void DescribeBusy(Json::Value* out, const Report& report)
        {
            auto reasons = ReasonNames(report.Output.Reasons);
            auto reason = [&](bool present, const SChar* name)
            {
                if (present) Json::ArrayPush(g->Arena, &reasons, Text(name));
            };
            reason(report.Events, S("events"));
            reason(report.Tasks.InFlight, S("tasks"));
            reason(report.Tasks.NamedCount, S("work"));
            reason(report.Requests, S("requests"));
            reason(report.Tasks.Waiting, S("timers"));
            Set(out, S("reasons"), reasons);
            if (report.Tasks.NamedCount)
            {
                auto work = Json::MakeArray(g->Arena, report.Tasks.NamedCount);
                for (u32 i = 0; i < report.Tasks.NamedCount; ++i) Json::ArrayPush(g->Arena, &work, Text(report.Tasks.Named[i]));
                Set(out, S("work"), work);
            }
            if (report.Output.RequesterCount) Set(out, S("requesters"), DescribeRequesters(report.Output, ~0u, true));
        }

        const Json::Value* Target(const Command& c) { return Json::IsNull(&c.Target) ? nullptr : &c.Target; }
        const Point32* AimOffset(const Command& c) { return c.HasAimOffset ? &c.AimOffset : nullptr; }

        bool UserActiveError()
        {
            return Fail(S("user_active"), S("The user is active. Run 'wait --user-idle --observe ID' or "
                "'wait --user-idle' then 'query --interactive' before continuing."));
        }

        bool ReportWait(const Command& c, const Report& report, u32 frames, bool matches)
        {
            // A timeout after an action describes its result; it must not invite a retry.
            const bool afterAction = c.Wait;
            if (afterAction) Set(&g->Result, S("settled"), Json::MakeBool(matches));
            if (matches || afterAction) Set(&g->Result, S("frames"), Json::MakeNumber(frames));
            if (matches)
            {
                if (!afterAction && !c.UserIdle && !Target(c) && (report.Output.Reasons & FrameReason::Decorative))
                    Set(&g->Result, S("decorative"), DescribeRequesters(report.Output, FrameReason::Decorative, false));
                return true;
            }
            if (c.UserIdle) return UserActiveError();
            DescribeBusy(afterAction ? &g->Result : &g->Details, report);
            return afterAction || Fail(Target(c) ? S("condition_timeout") : S("settle_timeout"));
        }

        // Waits for c's condition, or after an action (c.Wait) for the app to settle.
        bool WaitFor(const Command& c)
        {
            // Virtual time runs flat out for ten seconds of frames, then at the clock's pace, so a long
            // wait on real work doesn't race through the app's own timers.
            constexpr u32 c_fastFrames = 600;
            const bool condition = !c.Wait && Target(c);
            const bool virtualTime = !c.UserIdle && EventQueue::HasVirtualTime(Host::GetEvents(g->Host));
            // An animation that never ends shouldn't hold every settle for the full default timeout.
            const u32 maxFrames = virtualTime && !condition && !c.TimeoutMs ? c_fastFrames : UINT32_MAX;
            const u64 deadline = Time::GetTickCountUs() + (u64)(c.TimeoutMs ? c.TimeoutMs : DefaultTimeoutMs) * 1000;
            for (u32 frames = 0;;)
            {
                const Report report = Current();
                const u32 blocking = report.Output.Reasons & ~FrameReason::Decorative;
                const bool background = report.Tasks.InFlight || report.Tasks.NamedCount || report.Requests;
                const bool idle = !blocking && !report.Events;
                bool matches = false;
                if (c.UserIdle) matches = !UserActive();
                else if (condition)
                {
                    matches = MatchesCondition(c);
                    if (g->Error) return false;
                }
                else matches = idle && !background && !report.Tasks.Waiting;
                if (matches || frames == maxFrames || Time::GetTickCountUs() >= deadline) return ReportWait(c, report, frames, matches);
                u64 deltaUs = DefaultFrameDeltaUs;
                if (virtualTime)
                {
                    if (idle && background)
                    {
                        SThreadSleep(1);
                        continue;
                    }
                    const bool paced = background || frames >= c_fastFrames;
                    if (paced) SThreadSleep(DefaultFrameDeltaUs / 1000);
                    // Nothing moves until a delayed task is due, so skip straight to it.
                    const u64 nowUs = EventQueue::Now(Host::GetEvents(g->Host));
                    const u64 next = report.Tasks.NextDueUs;
                    if (idle && !paced && next != UINT64_MAX && next > nowUs + deltaUs) deltaUs = next - nowUs;
                }
                if (!Step(deltaUs)) return false;
                ++frames;
            }
        }

        bool SettleWindow()
        {
            for (u32 i = 0; i < 8; ++i)
            {
                const Report report = Current();
                if (!report.Events && !(report.Output.Reasons & FrameReason::Window)) break;
                if (!Step()) return false;
            }
            return true;
        }

        bool Region(const Json::Value* selector, const SChar* box, Rect32* region)
        {
            *region = { 0, 0, 1 << 30, 1 << 30 };
            if (!selector) return true;
            const auto* target = Resolve(selector);
            if (!target) return false;
            const f64 scale = Number(Root(), S("scale"));
            const auto* rect = GeometryBox(target, box);
            const f64 x = Number(rect, S("x"));
            const f64 y = Number(rect, S("y"));
            const i32 frameWidth = (i32)(Number(Root(), S("width")) * scale + 0.5);
            const i32 frameHeight = (i32)(Number(Root(), S("height")) * scale + 0.5);
            i32 left = (i32)floor(x * scale), top = (i32)floor(y * scale);
            i32 right = (i32)ceil((x + Number(rect, S("width"))) * scale), bottom = (i32)ceil((y + Number(rect, S("height"))) * scale);
            if (left < 0) left = 0;
            if (top < 0) top = 0;
            if (right > frameWidth) right = frameWidth;
            if (bottom > frameHeight) bottom = frameHeight;
            if (right <= left || bottom <= top)
            {
                DescribeClipped(target);
                return Fail(S("clipped_target"));
            }
            *region = { left, top, right, bottom };
            return true;
        }

        bool Capture(Rect32* region, Image::Pixels* pixels)
        {
            if (Closed()) return FailFatal(S("app_closed"));
            SArena_Reset(g->PixelArena);
            *pixels = Host::ReadFrame(g->Host, *region, g->PixelArena);
            if (!pixels->Data) return Fail(S("outside_frame"));
            region->Right = region->Left + (i32)pixels->Width;
            region->Bottom = region->Top + (i32)pixels->Height;
            return true;
        }

        const byte* PixelAt(const Image::Pixels& pixels, u32 x, u32 y) { return pixels.Data + (size_t)y * pixels.Stride + x * 4; }

        Json::Value ColorText(const byte* bgra)
        {
            const u32 alpha = bgra[3];
            auto straight = [&](u32 channel) { return alpha ? (channel * 255 + alpha / 2) / alpha : 0; };
            SChar text[10];
            SStr_Format(text, S("#%02x%02x%02x%02x"), straight(bgra[2]), straight(bgra[1]), straight(bgra[0]), alpha);
            return Text(text);
        }

        bool Similar(const byte* a, const byte* b, i32 tolerance)
        {
            for (u32 i = 0; i < 4; ++i)
                if (abs((i32)a[i] - (i32)b[i]) > tolerance) return false;
            return true;
        }

        void Include(Rect32* bounds, i32 x, i32 y)
        {
            if (bounds->Right <= bounds->Left)
            {
                *bounds = { x, y, x + 1, y + 1 };
                return;
            }
            if (x < bounds->Left) bounds->Left = x;
            if (y < bounds->Top) bounds->Top = y;
            if (x >= bounds->Right) bounds->Right = x + 1;
            if (y >= bounds->Bottom) bounds->Bottom = y + 1;
        }

        bool WritePng(const Image::Pixels& pixels, const SChar* path)
        {
            byte* png = nullptr;
            u32 size = 0;
            return Image::EncodePng(g->PixelArena, pixels, &png, &size)
                && FileSystem::Internal::NativeWriteEntireFileAtomic(path, png, size);
        }

        Json::Value LogicalBounds(const Rect32& bounds)
        {
            if (bounds.Right <= bounds.Left) return Json::MakeNull();
            const f64 scale = Number(Root(), S("scale"));
            const f64 left = floor(bounds.Left / scale);
            const f64 top = floor(bounds.Top / scale);
            auto result = Object();
            Set(&result, S("x"), Json::MakeNumber(left));
            Set(&result, S("y"), Json::MakeNumber(top));
            Set(&result, S("width"), Json::MakeNumber(ceil(bounds.Right / scale) - left));
            Set(&result, S("height"), Json::MakeNumber(ceil(bounds.Bottom / scale) - top));
            return result;
        }

        Json::Value FieldSuggestion(const Json::Value& given, const Json::Value& path, const Json::Value& elements)
        {
            const bool implied = path.ArrayValue.Count != given.ArrayValue.Count;
            if (implied)
            {
                const auto* name = Json::AsString(given.ArrayValue.Items);
                if (Is(name, S("bounds")) || Is(name, S("rect"))) return PathText(given, 0, S("geometry.border"));
                if (Is(name, S("element"))) return Text(S("elementId"));
                if (Is(name, S("text")))
                {
                    for (u32 i = 0; i < elements.ArrayValue.Count; ++i)
                        if (!IsTextEditor(&elements.ArrayValue.Items[i])) return Text(S("name"));
                    return Text(S("value"));
                }
            }
            // Mixed queries can span many instances of the same component. Check each schema once.
            auto seen = Object();
            PropertySuggestion best;
            for (u32 i = 0; i < elements.ArrayValue.Count; ++i)
            {
                const auto* element = &elements.ArrayValue.Items[i];
                const auto* type = Json::AsString(Field(element, S("type")));
                if (Field(&seen, type)) continue;
                Set(&seen, type, Json::MakeBool(true));
                SuggestProperty(path, UI::FindProperty(g->Snapshot, element, &path), implied, &best);
                if (!Named(path.ArrayValue.Items, S("data"))) break;
            }
            return best.Key ? PathText(given, best.Index - (implied ? 1 : 0), best.Key) : Json::MakeNull();
        }

        void SetProjected(Json::Value* into, const Json::Value& path, const Json::Value& value)
        {
            for (u32 i = 0; i + 1 < path.ArrayValue.Count; ++i)
            {
                const auto& name = path.ArrayValue.Items[i].StringValue;
                if (!Json::IsObject(Field(into, name.Chars))) Set(into, name.Chars, Object());
                into = &Json::FindMember(into, name.Chars, name.Length)->Value;
            }
            Set(into, Json::AsString(&path.ArrayValue.Items[path.ArrayValue.Count - 1]), value);
        }

        void ReportUnknownFields(const Json::Value& unknown, const Json::Value& suggestions)
        {
            if (!unknown.ArrayValue.Count) return;
            Set(&g->Hint, S("unknownFields"), unknown);
            if (suggestions.ObjectValue.Count) Set(&g->Hint, S("suggestions"), suggestions);
            if (suggestions.ObjectValue.Count == unknown.ArrayValue.Count) return;
            const auto& own = g->Snapshot.ElementDefaults.ObjectValue;
            auto valid = Json::MakeArray(g->Arena, own.Count);
            for (u32 i = 0; i < own.Count; ++i) Json::ArrayPush(g->Arena, &valid, Text(own.Members[i].Key));
            Set(&g->Hint, S("availableFields"), valid);
        }

        Json::Value Project(const Json::Value& elements, const Json::Value& fields)
        {
            const u32 count = elements.ArrayValue.Count;
            if (!count) return elements;
            auto result = Json::MakeArray(g->Arena, count);
            for (u32 i = 0; i < count; ++i)
            {
                auto row = Object();
                for (const auto* id : { S("id"), S("elementId") }) Set(&row, id, *Field(&elements.ArrayValue.Items[i], id));
                Json::ArrayPush(g->Arena, &result, row);
            }

            auto unknown = Json::MakeArray(g->Arena, 0);
            auto suggestions = Json::MakeObject(g->Arena, 0);
            for (u32 f = 0; f < fields.ArrayValue.Count; ++f)
            {
                const auto& given = fields.ArrayValue.Items[f];
                const auto* next = f + 1 < fields.ArrayValue.Count ? &fields.ArrayValue.Items[f + 1] : nullptr;
                // A child projection can add stripped defaults. Never write them into the snapshot.
                const bool mayExtend = next && next->ArrayValue.Count > given.ArrayValue.Count
                    && std::equal(given.ArrayValue.Items, given.ArrayValue.Items + given.ArrayValue.Count, next->ArrayValue.Items,
                        [](const Json::Value& a, const Json::Value& b) { return Equal(&a, &b); });
                const auto path = PropertyPath(given);
                bool found = false;
                for (u32 i = 0; i < count; ++i)
                {
                    const auto* value = UI::FindProperty(g->Snapshot, &elements.ArrayValue.Items[i], &path).Value;
                    if (!value) continue;
                    found = true;
                    SetProjected(&result.ArrayValue.Items[i], given, mayExtend && Json::IsObject(value) ? Copy(value) : *value);
                }
                if (found) continue;
                const auto name = PathText(given);
                Json::ArrayPush(g->Arena, &unknown, name);
                const auto suggestion = FieldSuggestion(given, path, elements);
                if (!Json::IsNull(&suggestion)) Set(&suggestions, Json::AsString(&name), suggestion);
            }
            ReportUnknownFields(unknown, suggestions);
            return result;
        }

        bool MatchesWithin(const Json::Value* element, const Json::Value* target, u32 depth)
        {
            if (!target && depth == UINT32_MAX) return true;
            for (u32 level = 0; element; element = Parent(element))
            {
                if (target ? Matches(element, target) : !Field(element, S("parent"))) return true;
                if (level++ == depth) return false;
            }
            return false;
        }

        Json::Value View(const Json::Value& elements)
        {
            const auto* snapshot = Root();
            auto result = Json::MakeObject(g->Arena, snapshot->ObjectValue.Count);
            for (u32 i = 0; i < snapshot->ObjectValue.Count; ++i)
            {
                const auto& member = snapshot->ObjectValue.Members[i];
                if (!Is(member.Key, S("elements"))) Set(&result, member.Key, member.Value);
            }
            Set(&result, S("elements"), elements);
            return result;
        }

        bool HasScrollOverflow(const Json::Value* element)
        {
            const auto* scroll = Field(element, S("scroll"));
            return scroll && (Number(scroll, S("overflowWidth")) > 0 || Number(scroll, S("overflowHeight")) > 0);
        }

        struct InteractiveSummary
        {
            const SChar* Type;
            bool Group;
            std::initializer_list<const SChar*> Fields;
        };

        constexpr InteractiveSummary c_summaries[] = {
            { UI::SegmentedButton::Result::TypeName, true, { S("activeIndex") } },
            { UI::Tabs::Result::TypeName, true, { S("activeIndex") } },
            { UI::Calendar::Result::TypeName, true, { S("month"), S("selected"), S("selectedEnd") } },
            { UI::SplitView::Result::TypeName, true, { S("position"), S("available"), S("vertical"), S("collapsedPane") } },
            { UI::Tabs::ItemResult::TypeName, false, { S("reorderable"), S("tearOut") } },
            { UI::Slider::Result::TypeName, false, { S("min"), S("max"), S("step"), S("vertical"), S("travel") } },
            { UI::Slider::RangeResult::TypeName, false, { S("min"), S("max"), S("step"), S("vertical"), S("travel"), S("low"), S("high") } },
        };

        const InteractiveSummary& SummaryFor(const Json::Value* element)
        {
            static constexpr InteractiveSummary common = {};
            const auto* type = Field(element, S("type"));
            for (const auto& candidate : c_summaries)
                if (Named(type, candidate.Type)) return candidate;
            return common;
        }

        const InteractiveSummary* VisibleControlSummary(const Json::Value* element)
        {
            const auto* border = Field(Field(element, S("geometry")), S("border"));
            if (!border || Number(border, S("width")) <= 0 || Number(border, S("height")) <= 0) return nullptr;
            const auto& summary = SummaryFor(element);
            const auto* behavior = Field(element, S("behavior"));
            const bool interactive = summary.Group || Flag(behavior, S("clickable")) || Flag(behavior, S("keyboardFocusable"))
                || Flag(behavior, S("draggable")) || Flag(behavior, S("droppable")) || HasScrollOverflow(element);
            if (!interactive) return nullptr;
            for (const auto* ancestor = element; ancestor; ancestor = VisualParent(ancestor))
                if (Transparent(ancestor)) return nullptr;
            return &summary;
        }

        void DescribeThumbs(Json::Value* result, const Json::Value* element, UI::Internal::SnapshotField data)
        {
            const auto* content = GeometryBox(element, S("content"));
            const auto* hit = GeometryBox(element, S("hit"));
            const bool vertical = Json::AsBool(data.Child(S("vertical")).Value());
            auto thumb = [&](const SChar* position, const SChar* offset)
            {
                const auto* value = data.Child(position).Value();
                if (!value) return;
                const i32 axis = (i32)Json::AsNumber(value);
                const Point32 center = {
                    (i32)Number(content, S("x")) + (vertical ? (i32)Number(content, S("width")) / 2 : axis),
                    (i32)Number(content, S("y")) + (vertical ? axis : (i32)Number(content, S("height")) / 2)
                };
                if (PointIn(center, hit))
                    Set(result, offset, Point({ center.X - (i32)Number(hit, S("x")), center.Y - (i32)Number(hit, S("y")) }));
            };
            thumb(S("thumbPosition"), S("thumbOffset"));
            thumb(S("lowPosition"), S("lowOffset"));
            thumb(S("highPosition"), S("highOffset"));
        }

        Json::Value Preview(const Json::Value& value)
        {
            constexpr u32 c_limit = 120;
            if (!Json::IsString(&value) || value.StringValue.Length <= c_limit) return value;
            const SChar* text = value.StringValue.Chars;
            const u32 length = SChar_IsHighSurrogate(text[c_limit - 1]) ? c_limit - 1 : c_limit;
            SChar truncated[c_limit + 4];
            memcpy(truncated, text, length * sizeof(SChar));
            SStr_Copy(truncated + length, 4, S("..."));
            return Text(truncated);
        }

        struct SummaryOptions
        {
            bool IncludePath = false;
            bool IncludeText = false;
        };

        Json::Value DescribeSummary(const Json::Value* element, const InteractiveSummary& summary, SummaryOptions options)
        {
            auto result = Describe(element, options.IncludePath);
            auto copyFlag = [&](const Json::Value* source, const SChar* key)
            {
                if (Flag(source, key)) Set(&result, key, Json::MakeBool(true));
            };
            const auto* behavior = Field(element, S("behavior"));
            if (summary.Group) Set(&result, S("group"), Json::MakeBool(true));
            copyFlag(behavior, S("disabled"));
            copyFlag(behavior, S("selected"));
            if (IsClipped(element)) Set(&result, S("clipped"), Json::MakeBool(true));
            if (HasScrollOverflow(element)) Set(&result, S("scrollable"), Json::MakeBool(true));
            copyFlag(behavior, S("draggable"));
            copyFlag(behavior, S("droppable"));
            const auto* focus = Field(Field(element, S("state")), S("keyboardFocus"));
            if (focus)
            {
                Set(&result, S("focused"), Json::MakeBool(true));
                Set(&result, S("keyboardFocus"), *focus);
            }
            const auto data = UI::Internal::SnapshotData(g->Snapshot, element);
            auto scalar = [&](const SChar* key)
            {
                const auto* value = data.Child(key).Value();
                if (value && !Json::IsObject(value) && !Json::IsArray(value)) Set(&result, key, Preview(*value));
            };
            for (const auto* key : { S("value"), S("on"), S("checked"), S("expanded"), S("start"), S("end") })
                scalar(key);
            for (const auto* key : summary.Fields) scalar(key);
            copyFlag(data.Actual, S("indeterminate"));
            if (Is(summary.Type, UI::Tabs::ItemResult::TypeName)) copyFlag(data.Actual, S("pinned"));
            if (IsTextEditor(element))
            {
                copyFlag(data.Actual, S("readOnly"));
                if (focus) scalar(S("caret"));
                if (Field(data.Actual, S("selectionStart")))
                {
                    scalar(S("selectionStart"));
                    scalar(S("selectionEnd"));
                }
            }
            if (Is(summary.Type, UI::Slider::Result::TypeName) || Is(summary.Type, UI::Slider::RangeResult::TypeName))
                DescribeThumbs(&result, element, data);
            if (options.IncludeText)
            {
                if (const auto* text = data.Child(S("text")).Value(); String(text)) Set(&result, S("text"), Preview(*text));
            }
            return result;
        }

        bool ObserveTarget(const SChar* id)
        {
            const auto selector = Text(id);
            const bool active = g->Driver && UserActive();
            const auto matches = active ? TargetMatches{} : Find(&selector, 2);
            if (matches.Count == 1)
            {
                const auto* element = matches.Items[0];
                Set(&g->Result, S("observed"), DescribeSummary(element, SummaryFor(element), { .IncludeText = true }));
                return true;
            }

            // The command already succeeded. Report the observation problem without inviting a retry.
            const auto* code = matches.Count ? S("ambiguous_target") : S("missing_target");
            auto problem = Object();
            Set(&problem, S("id"), selector);
            Set(&problem, S("code"), Text(active ? S("user_active") : code));
            Set(&g->Hint, S("observation"), problem);
            Set(&g->Result, S("observed"), Json::MakeNull());
            return false;
        }

        const bool* RepeatedIds(const Json::Value* elements)
        {
            const u32 count = elements->ArrayValue.Count;
            if (!count) return nullptr;
            struct Entry { const SChar* Id; u32 Index; };
            auto* sorted = SArena_PushArrayRaw<Entry>(g->Arena, count);
            for (u32 i = 0; i < count; ++i)
                sorted[i] = { Json::AsString(Field(&elements->ArrayValue.Items[i], S("id"))), i };
            std::sort(sorted, sorted + count, [](const Entry& a, const Entry& b) { return SStr_Compare(a.Id, b.Id) < 0; });
            auto* repeated = SArena_PushArray<bool>(g->Arena, count);
            for (u32 i = 1; i < count; ++i)
                if (Is(sorted[i - 1].Id, sorted[i].Id)) repeated[sorted[i - 1].Index] = repeated[sorted[i].Index] = true;
            return repeated;
        }

        void AnswerDesktop(void* user, const Desktop::Internal::Options& options, SArena*, Desktop::Result* result)
        {
            auto& answer = ((Engine*)user)->DesktopAnswer;
            result->Outcome = answer.Outcome;
            answer.Outcome = Desktop::Status::Unsupported;
            if (!result->Accepted()) return;
            if (options.Target && !answer.PathCount && answer.ButtonIndex == UINT32_MAX) return;
            if (options.Op == Desktop::Internal::Operation::Message && answer.ButtonIndex < LoopUI::Max(1u, options.Message.ButtonCount))
                result->ButtonIndex = answer.ButtonIndex;
            else if (!options.Target && options.Op != Desktop::Internal::Operation::Message && answer.PathCount && (options.Multiple || answer.PathCount == 1))
            {
                result->PathCount = answer.PathCount;
                result->Paths = answer.Paths;
            }
            else result->Outcome = Desktop::Status::Failed;
        }

        bool ImagePath(const SChar* out, const SChar* prefix, SChar* path)
        {
            if (out)
            {
                if (SStr_Length(out) >= c_maxPath) return FailFatal(S("invalid_arguments"));
                SStr_Copy(path, c_maxPath, out);
                return true;
            }
            if (!g->HasImageDirectory) return Invalid(S("This engine has no image directory; give --out PATH."));
            if (!FileSystem::MakeDirectory(g->ImageDirectory)) return Fail(S("screenshot_failed"));
            SChar name[48];
            for (u32 n = 1;; ++n)
            {
                SStr_Format(name, S("%s-%u.png"), prefix, n);
                if (!FileSystem::JoinPath(g->ImageDirectory, name, path, c_maxPath)) return Fail(S("screenshot_failed"));
                if (!FileSystem::Exists(path)) return true;
            }
        }

        void InkAt(const Command& c)
        {
            const f64 scale = Number(Root(), S("scale"));
            const i32 x = (i32)floor((c.Point.X + 0.5) * scale), y = (i32)floor((c.Point.Y + 0.5) * scale);
            Rect32 region = { x, y, x + 1, y + 1 };
            Image::Pixels frame;
            if (!Capture(&region, &frame)) return;
            Set(&g->Result, S("x"), Json::MakeNumber(c.Point.X));
            Set(&g->Result, S("y"), Json::MakeNumber(c.Point.Y));
            Set(&g->Result, S("color"), ColorText(frame.Data));
        }

        void CompareScreenshot(const Command& c)
        {
            Rect32 region;
            Image::Pixels frame;
            SChar diffPath[c_maxPath];
            if (!Region(Target(c), S("border"), &region) || !ImagePath(c.Out, S("diff"), diffPath) || !Capture(&region, &frame)) return;
            byte* encoded = nullptr;
            u64 size = 0;
            Image::Pixels expected;
            if (!FileSystem::ReadEntireFile(c.Reference, g->PixelArena, &encoded, &size, 256u << 20))
            {
                Detail(S("path"), Text(c.Reference));
                Fail(S("unreadable_file"));
                return;
            }
            if (!Image::DecodePixels(g->PixelArena, encoded, (u32)size, &expected))
            {
                Detail(S("path"), Text(c.Reference));
                Fail(S("invalid_image"));
                return;
            }
            const bool cropped = expected.Width == frame.Width && expected.Height == frame.Height;
            const i64 x = c.HasOrigin ? c.Origin.X : cropped ? 0 : region.Left;
            const i64 y = c.HasOrigin ? c.Origin.Y : cropped ? 0 : region.Top;
            if ((u64)x + frame.Width > expected.Width || (u64)y + frame.Height > expected.Height)
            {
                auto expectedSize = Object();
                Set(&expectedSize, S("width"), Json::MakeNumber(expected.Width));
                Set(&expectedSize, S("height"), Json::MakeNumber(expected.Height));
                auto actualSize = Object();
                Set(&actualSize, S("width"), Json::MakeNumber(frame.Width));
                Set(&actualSize, S("height"), Json::MakeNumber(frame.Height));
                Detail(S("expected"), expectedSize);
                Detail(S("actual"), actualSize);
                Fail(S("size_mismatch"));
                return;
            }
            Image::Pixels diff = { frame.Width, frame.Height, frame.Width * 4, nullptr };
            diff.Data = (byte*)SArena_AllocRaw(g->PixelArena, (size_t)diff.Stride * diff.Height, 16);
            Rect32 bounds = {};
            u32 different = 0;
            for (u32 row = 0; row < frame.Height; ++row)
                for (u32 column = 0; column < frame.Width; ++column)
                {
                    const byte* actual = PixelAt(frame, column, row);
                    const byte* wanted = expected.Data + (size_t)(y + row) * expected.Stride + (size_t)(x + column) * 4;
                    byte* out = diff.Data + (size_t)row * diff.Stride + column * 4;
                    if (Similar(actual, wanted, (i32)c.Tolerance))
                    {
                        const u32 luma = (actual[2] * 77 + actual[1] * 150 + actual[0] * 29) >> 8;
                        out[0] = out[1] = out[2] = (byte)(255 - (255 - luma) / 4);
                    }
                    else
                    {
                        out[0] = out[1] = 0;
                        out[2] = 255;
                        ++different;
                        Include(&bounds, region.Left + (i32)column, region.Top + (i32)row);
                    }
                    out[3] = 255;
                }
            if (different && !WritePng(diff, diffPath))
            {
                Fail(S("screenshot_failed"));
                return;
            }
            const f64 total = (f64)frame.Width * frame.Height;
            Set(&g->Result, S("differentPixels"), Json::MakeNumber(different));
            Set(&g->Result, S("totalPixels"), Json::MakeNumber(total));
            Set(&g->Result, S("ratio"), Json::MakeNumber(total ? different / total : 0));
            Set(&g->Result, S("bounds"), LogicalBounds(bounds));
            if (different) Set(&g->Result, S("diffPath"), Text(diffPath));
            Set(&g->Result, S("scale"), Json::MakeNumber(Number(Root(), S("scale"))));
        }

        static_assert(PerfElementCounterCount == (u32)Perf::ElementCounter::Count);

        Json::Value Amount(u64 value) { return Json::MakeNumber((f64)value); }
        Json::Value Milliseconds(f64 value) { return Json::MakeNumber(round(value * 1000.0) / 1000.0); }

        const bool* Subtree(const IndexedElements& elements, u32 target)
        {
            enum : u8
            {
                StateUnknown,
                StateInside,
                StateOutside
            };
            u8* state = SArena_PushArray<u8>(g->Arena, (size_t)elements.Count + 1);
            u32* chain = SArena_PushArrayRaw<u32>(g->Arena, (size_t)elements.Count + 1);
            state[target] = StateInside;
            for (u32 i = 0; i < elements.Count; ++i)
            {
                u32 length = 0, at = i;
                while (at != UINT32_MAX && state[at] == StateUnknown && length < elements.Count)
                {
                    chain[length++] = at;
                    at = elements.Parents[at];
                }
                const u8 found = at != UINT32_MAX && state[at] == StateInside ? StateInside : StateOutside;
                while (length) state[chain[--length]] = found;
            }
            bool* inside = SArena_PushArrayRaw<bool>(g->Arena, (size_t)elements.Count + 1);
            for (u32 i = 0; i < elements.Count; ++i) inside[i] = state[i] == StateInside;
            return inside;
        }

        template <typename T> void SetElementCounts(Json::Value* object, const T* counts, bool zeros)
        {
            for (u32 k = 0; k < PerfElementCounterCount; ++k)
            {
                if (!counts[k] && !zeros) continue;
                const PerfElementCounter& counter = PerfElementCounters[k];
                const Json::Value* existing = Field(object, counter.Group);
                Json::Value group = existing ? *existing : Object();
                Set(&group, counter.Name, Amount(counts[k]));
                Set(object, counter.Group, group);
            }
        }

        Json::Value Busiest(const IndexedElements& elements, const bool* subtree, u32 by, u32 top)
        {
            auto result = Json::MakeArray(g->Arena, top);
            if (!top) return result;
            const auto** best = SArena_PushArrayRaw<const Perf::ElementCounts*>(g->Arena, top);
            u32 found = 0;
            auto before = [by](const Perf::ElementCounts* a, const Perf::ElementCounts* b)
            {
                if (a->Counts[by] != b->Counts[by]) return a->Counts[by] > b->Counts[by];
                const i32 order = SStr_Compare(a->Id ? a->Id : S(""), b->Id ? b->Id : S(""));
                return order ? order < 0 : a->Key < b->Key;
            };
            auto consider = [&](const Perf::ElementCounts* counts)
            {
                if (counts && counts->Counts[by]) InsertTop(best, &found, top, counts, before);
            };
            if (subtree)
            {
                for (u32 i = 0; i < elements.Count; ++i)
                    if (subtree[i]) consider(Perf::FindElement(elements.Keys[i]));
            }
            else
            {
                const Perf::ElementTable table = Perf::GetElements();
                for (u32 i = 0; i < table.Count; ++i) consider(&table.Entries[i]);
            }
            for (u32 i = 0; i < found; ++i)
            {
                const Perf::ElementCounts& counts = *best[i];
                Json::Value entry;
                if (const auto* element = elements.Find(counts.Key)) entry = Describe(element);
                else
                {
                    entry = Object();
                    if (counts.Id) Set(&entry, S("id"), Text(counts.Id));
                    SChar identity[19];
                    SStr_Format(identity, S("0x%016llx"), (unsigned long long)counts.Key);
                    Set(&entry, S("elementId"), Text(identity));
                    Set(&entry, S("live"), Json::MakeBool(false));
                }
                SetElementCounts(&entry, counts.Counts, false);
                Json::ArrayPush(g->Arena, &result, entry);
            }
            return result;
        }

        Json::Value PerfReport(const IndexedElements& elements)
        {
            using Perf::Counter;
            auto count = [](Counter counter) { return Amount(Perf::Get(counter)); };
            auto report = Object();
            Set(&report, S("frames"), count(Counter::Frames));

            auto requested = Object();
            Set(&requested, S("any"), count(Counter::Requested));
            Set(&requested, S("input"), count(Counter::RequestedInput));
            Set(&requested, S("animation"), count(Counter::RequestedAnimation));
            Set(&requested, S("decorative"), count(Counter::RequestedDecorative));
            Set(&requested, S("layout"), count(Counter::RequestedLayout));
            Set(&requested, S("window"), count(Counter::RequestedWindow));
            Set(&report, S("requested"), requested);

            auto built = Object();
            Set(&built, S("live"), Amount(elements.Count));
            Set(&built, S("built"), count(Counter::ElementsBuilt));
            Set(&built, S("created"), count(Counter::ElementsCreated));
            Set(&built, S("retired"), count(Counter::ElementsRetired));
            Set(&report, S("elements"), built);

            UI::Internal::MemorySnapshot memSnapshot = {};
            if (!Closed())
            {
                Host::BindContext(Host::GetContext(g->Host));
                memSnapshot = UI::Internal::SnapshotMemory(g->Arena);
            }

            const u64 statesCreated = Perf::Get(Counter::StatesCreated);
            const u64 statesReleased = Perf::Get(Counter::StatesReleased);
            auto states = Object();
            Set(&states, S("live"), Amount(memSnapshot.StateLive));
            Set(&states, S("created"), Amount(statesCreated));
            Set(&states, S("released"), Amount(statesReleased));
            Set(&states, S("change"), Json::MakeNumber((f64)((i64)statesCreated - (i64)statesReleased)));
            Set(&report, S("states"), states);

            auto layout = Object();
            Set(&layout, S("computed"), count(Counter::LayoutComputed));
            Set(&layout, S("cached"), count(Counter::LayoutCached));
            Set(&report, S("layout"), layout);

            auto text = Object();
            Set(&text, S("requests"), count(Counter::TextRequests));
            Set(&text, S("shaped"), count(Counter::TextShaped));
            Set(&text, S("cacheResets"), count(Counter::TextCacheResets));
            Set(&text, S("indexed"), count(Counter::TextIndexed));
            Set(&text, S("paragraphs"), count(Counter::TextParagraphs));
            Set(&text, S("widthProbes"), count(Counter::TextWidthProbes));
            Set(&text, S("widthUnits"), count(Counter::TextWidthUnits));
            Set(&text, S("runHits"), count(Counter::TextRunHits));
            Set(&text, S("runMisses"), count(Counter::TextRunMisses));
            Set(&text, S("runEvictions"), count(Counter::TextRunEvictions));
            Set(&report, S("text"), text);

            auto glyphs = Object();
            Set(&glyphs, S("rasterized"), count(Counter::GlyphsRasterized));
            Set(&report, S("glyphs"), glyphs);

            auto draw = Object();
            Set(&draw, S("calls"), count(Counter::DrawCalls));
            Set(&draw, S("instances"), count(Counter::DrawInstances));
            Set(&draw, S("pathTriangles"), count(Counter::DrawPathTriangles));
            Set(&report, S("draw"), draw);

            auto shader = Object();
            Set(&shader, S("passes"), count(Counter::ShaderPasses));
            Set(&shader, S("snapshots"), count(Counter::ShaderSnapshots));
            Set(&shader, S("pixels"), count(Counter::ShaderPixels));
            Set(&shader, S("pipelineCreates"), count(Counter::ShaderPipelineCreates));
            Set(&shader, S("surfaceCreates"), count(Counter::ShaderSurfaceCreates));
            Set(&shader, S("surfaceReuses"), count(Counter::ShaderSurfaceReuses));
            Set(&shader, S("surfaceReleases"), count(Counter::ShaderSurfaceReleases));
            Set(&report, S("shader"), shader);

            auto memory = Object();
            const u64 committed = Perf::GetCommitted();
            Set(&memory, S("framePeak"), Amount(Perf::GetFrameArenaPeak()));
            Set(&memory, S("shaderTextures"), Amount(Perf::GetShaderTextureBytes()));
            Set(&memory, S("shaderTexturesPeak"), Amount(Perf::GetShaderTextureBytesPeak()));
            Set(&memory, S("committed"), Amount(committed));
            Set(&memory, S("committedChange"), Json::MakeNumber((f64)(i64)(committed - Perf::GetCommittedAtReset())));
            if (memSnapshot.PoolCount > 1)
            {
                std::sort(memSnapshot.Pools, memSnapshot.Pools + memSnapshot.PoolCount, [](const UI::Internal::PoolStats& a, const UI::Internal::PoolStats& b)
                {
                    if (a.Committed != b.Committed) return a.Committed > b.Committed;
                    if (a.Live != b.Live) return a.Live > b.Live;
                    return SStr_Compare(a.Name, b.Name) < 0;
                });
            }
            auto pools = Json::MakeArray(g->Arena, memSnapshot.PoolCount);
            for (u32 i = 0; i < memSnapshot.PoolCount; ++i)
            {
                const UI::Internal::PoolStats& p = memSnapshot.Pools[i];
                auto entry = Object();
                Set(&entry, S("name"), Text(p.Name));
                Set(&entry, S("kind"), Text(p.Kind));
                Set(&entry, S("live"), Amount(p.Live));
                Set(&entry, S("committed"), Amount(p.Committed));
                Json::ArrayPush(g->Arena, &pools, entry);
            }
            Set(&memory, S("pools"), pools);
            Set(&report, S("memory"), memory);

            if (Perf::GetElements().Truncated) Set(&report, S("truncated"), Json::MakeBool(true));
            return report;
        }

        Json::Value PerfTargetReport(const IndexedElements& elements, const bool* subtree, const Json::Value* target)
        {
            u64 sums[PerfElementCounterCount] = {};
            u64 live = 0;
            for (u32 i = 0; i < elements.Count; ++i)
            {
                if (!subtree[i]) continue;
                ++live;
                if (const Perf::ElementCounts* counts = Perf::FindElement(elements.Keys[i]))
                    for (u32 k = 0; k < PerfElementCounterCount; ++k) sums[k] += counts->Counts[k];
            }
            auto report = Object();
            Set(&report, S("target"), Describe(target));
            auto built = Object();
            Set(&built, S("live"), Amount(live));
            Set(&report, S("elements"), built);
            SetElementCounts(&report, sums, true);
            if (Perf::GetElements().Truncated) Set(&report, S("truncated"), Json::MakeBool(true));
            return report;
        }

        Json::Value PerfTimings()
        {
            constexpr u32 c_capacity = 4096;
            auto* samples = SArena_PushArrayRaw<Perf::FrameTiming>(g->Arena, c_capacity);
            const u32 count = Perf::GetTimings(samples, c_capacity);
            auto timings = Object();
#ifdef _DEBUG
            Set(&timings, S("config"), Text(S("debug")));
#else
            Set(&timings, S("config"), Text(S("release")));
#endif
            Set(&timings, S("samples"), Amount(count));
            struct Phase
            {
                const SChar* Name;
                f32 Perf::FrameTiming::*Member;
            };
            constexpr Phase c_phases[] = { { S("cpuMs"), &Perf::FrameTiming::CpuMs }, { S("buildMs"), &Perf::FrameTiming::BuildMs },
                { S("layoutMs"), &Perf::FrameTiming::LayoutMs }, { S("renderMs"), &Perf::FrameTiming::RenderMs },
                { S("gpuMs"), &Perf::FrameTiming::GpuMs } };
            auto* values = SArena_PushArrayRaw<f32>(g->Arena, (size_t)count + 1);
            for (const Phase& phase : c_phases)
            {
                const bool gpu = phase.Member == &Perf::FrameTiming::GpuMs;
                u32 n = 0;
                f64 total = 0;
                for (u32 i = 0; i < count; ++i)
                {
                    const f32 value = samples[i].*phase.Member;
                    if (gpu && value <= 0.0f) continue;
                    values[n++] = value;
                    total += value;
                }
                if (!n) continue;
                std::sort(values, values + n);
                auto rank = [&](f64 fraction) { return values[max(1u, (u32)ceil(fraction * n)) - 1]; };
                auto stats = Object();
                Set(&stats, S("p50"), Milliseconds(rank(0.5)));
                Set(&stats, S("p95"), Milliseconds(rank(0.95)));
                Set(&stats, S("max"), Milliseconds(values[n - 1]));
                Set(&stats, S("mean"), Milliseconds(total / n));
                Set(&timings, phase.Name, stats);
            }
            return timings;
        }

        void UnknownCount(const SChar** parts, u32 count, u32 at, const Json::Value* level, const Json::Value& property)
        {
            Detail(S("property"), property);
            const SChar* name = at < count ? parts[at] : nullptr;
            auto available = Json::MakeArray(g->Arena, 8);
            Json::Value suggestion = Json::MakeNull();
            u32 nearestDistance = UINT32_MAX;
            for (u32 i = 0; Json::IsObject(level) && i < level->ObjectValue.Count; ++i)
            {
                const SChar* key = level->ObjectValue.Members[i].Key;
                if (Is(key, S("target")) || Is(key, S("truncated"))) continue;
                parts[at] = key;
                const Json::Value path = Join(parts, at + 1, u'.');
                Json::ArrayPush(g->Arena, &available, path);
                const u32 distance = name ? Distance(name, key) : UINT32_MAX;
                if (name && distance < nearestDistance && Near(name, key, distance))
                {
                    suggestion = path;
                    nearestDistance = distance;
                }
            }
            if (!Json::IsNull(&suggestion)) Detail(S("suggestion"), suggestion);
            Detail(S("available"), available);
            FailFatal(S("unknown_property"));
        }

        void PerfAssert(const Command& c, const Json::Value& report, const IndexedElements& elements, const bool* subtree)
        {
            const auto* names = &c.Condition.Property;
            const u32 count = names->ArrayValue.Count;
            auto** parts = SArena_PushArrayRaw<const SChar*>(g->Arena, (size_t)count + 1);
            for (u32 i = 0; i < count; ++i) parts[i] = Json::AsString(&names->ArrayValue.Items[i]);
            const Json::Value property = Join(parts, count, u'.');

            const Json::Value* actual = &report;
            u32 at = 0;
            for (; at < count; ++at)
            {
                const Json::Value* next = Json::IsObject(actual) && !Is(parts[at], S("target")) ? Field(actual, parts[at]) : nullptr;
                if (!next) break;
                actual = next;
            }
            if (at < count || !Json::IsNumber(actual))
            {
                UnknownCount(parts, count, at, actual, property);
                return;
            }
            if (Holds(actual, c.Condition))
            {
                Set(&g->Result, S("property"), property);
                Set(&g->Result, S("actual"), *actual);
                return;
            }
            Fail(S("assertion_failed"));
            Detail(S("property"), property);
            DescribeMismatch(c.Condition, actual);
            if (const u32 counter = FindPerfElementCounter(*names); counter < PerfElementCounterCount)
            {
                const Json::Value busiest = Busiest(elements, subtree, counter, 5);
                if (busiest.ArrayValue.Count) Detail(S("busiest"), busiest);
            }
        }

        bool Glob(const SChar* pattern, const SChar* text)
        {
            const SChar* star = nullptr;
            const SChar* resume = nullptr;
            while (*text)
            {
                if (*pattern == u'*')
                {
                    star = pattern++;
                    resume = text;
                }
                else if (*pattern == *text)
                {
                    ++pattern;
                    ++text;
                }
                else if (star)
                {
                    pattern = star + 1;
                    text = ++resume;
                }
                else return false;
            }
            while (*pattern == u'*') ++pattern;
            return !*pattern;
        }

        HttpRule* FindRule(Engine* engine, Http::Method method, const SChar* url, bool hold)
        {
            for (u32 i = engine->RuleCount; i-- > 0;)
            {
                HttpRule& rule = engine->Rules[i];
                if ((rule.Kind == HttpRule::Hold) != hold || rule.Spent || (rule.HasMethod && rule.Method != method) || !Glob(rule.Pattern, url))
                    continue;
                if (rule.Times && ++rule.Used == rule.Times) rule.Spent = true;
                return &rule;
            }
            return nullptr;
        }

        bool AnswerRequest(Engine* engine, HttpRequest* request, Http::Internal::Reply* response, bool live = true)
        {
            const HttpRule* rule = FindRule(engine, request->Method, request->Url, false);
            if (!rule && !engine->Offline && live)
            {
                request->Served = S("live");
                return false;
            }
            *response = {};
            if (!rule || rule->Kind == HttpRule::Fail)
            {
                response->Error = Http::Error::Transport;
                request->Served = rule ? S("fail") : S("offline");
                return true;
            }
            response->StatusCode = rule->Status;
            response->Headers = rule->Headers;
            response->HeaderCount = rule->HeaderCount;
            response->Body = rule->Body;
            response->BodyLengthBytes = rule->BodyLength;
            request->Served = S("route");
            return true;
        }

        void RecordRequest(Engine* engine, const HttpRequest& request)
        {
            if (engine->RequestCount == c_maxHttpRequests)
            {
                ++engine->RequestsDropped;
                return;
            }
            HttpRequest& entry = engine->Requests[engine->RequestCount++];
            entry = request;
            u32 length = 0;
            while (request.Url[length] && (!engine->Driver || (length < 2048 && request.Url[length] != u'?' && request.Url[length] != u'#'))) ++length;
            auto* copy = SArena_PushArrayRaw<SChar>(engine->RequestArena, (size_t)length + 1);
            SStr_CopyCounted(copy, length + 1, request.Url, length);
            entry.Url = copy;
        }

        bool SendHttp(void* user, Http::RequestId id, const Http::Request& request)
        {
            auto* engine = (Engine*)user;
            HttpRequest entry = { id.Value, request.Method, request.Url, S("hold") };
            const bool held = FindRule(engine, request.Method, request.Url, true) != nullptr;
            Http::Internal::Reply response;
            const bool handled = held || AnswerRequest(engine, &entry, &response);
            RecordRequest(engine, entry);
            if (handled && !held) S_FAIL_IF(!Http::Internal::Deliver(id, response), S("Could not deliver HTTP response"));
            return handled;
        }

        void CompletedHttp(void* user, const Http::Response& response)
        {
            auto* engine = (Engine*)user;
            for (u32 i = engine->RequestCount; i-- > 0;)
            {
                HttpRequest& entry = engine->Requests[i];
                if (entry.Id != response.Id.Value) continue;
                entry.Done = true;
                entry.Status = response.StatusCode;
                entry.Error = response.Error;
                return;
            }
        }

        const SChar* HttpErrorName(Http::Error error)
        {
            switch (error)
            {
            case Http::Error::None: return nullptr;
            case Http::Error::Transport: return S("transport");
            case Http::Error::InvalidResponse: return S("invalidResponse");
            case Http::Error::HttpStatus: return S("httpStatus");
            case Http::Error::Cancelled: return S("cancelled");
            }
            return nullptr;
        }

        bool AddRule(const Command& c)
        {
            if (g->RuleCount == c_maxHttpRules)
            {
                Detail(S("limit"), Json::MakeNumber(c_maxHttpRules));
                return Fail(S("too_many_rules"));
            }
            SArena* arena = g->HttpArena;
            HttpRule rule = {};
            rule.Kind = c.Http == HttpAction::Route ? HttpRule::Respond : c.Http == HttpAction::Fail ? HttpRule::Fail : HttpRule::Hold;
            rule.Pattern = SArena_PushCopy(arena, c.Pattern, (size_t)SStr_Length(c.Pattern) + 1);
            rule.HasMethod = c.HasMethod;
            rule.Method = c.Method;
            rule.Times = c.Times;
            rule.Status = c.Status;
            if (c.BodyPath)
            {
                u8* data = nullptr;
                u64 size = 0;
                if (!FileSystem::ReadEntireFile(c.BodyPath, arena, &data, &size, 32ull << 20))
                {
                    Detail(S("path"), Text(c.BodyPath));
                    return Fail(S("io_failed"));
                }
                rule.Body = data;
                rule.BodyLength = size;
            }
            else if (c.BodyJson)
            {
                const u32 units = SStr_Length(c.BodyJson);
                const u32 bytes = SStr_ToUtf8(c.BodyJson, units, nullptr, 0);
                char* body = SArena_PushArrayRaw<char>(arena, (size_t)bytes + 1);
                SStr_ToUtf8(c.BodyJson, units, body, bytes);
                rule.Body = body;
                rule.BodyLength = bytes;
            }
            const u32 given = Json::IsObject(&c.Headers) ? c.Headers.ObjectValue.Count : 0;
            bool typed = false;
            for (u32 i = 0; i < given; ++i) typed = typed || !SStr_CompareIgnoreCaseAscii(c.Headers.ObjectValue.Members[i].Key, S("Content-Type"));
            const bool json = c.BodyJson && !typed;
            rule.HeaderCount = given + (json ? 1 : 0);
            rule.Headers = rule.HeaderCount ? SArena_PushArray<Http::Header>(arena, rule.HeaderCount) : nullptr;
            for (u32 i = 0; i < given; ++i)
            {
                const auto& member = c.Headers.ObjectValue.Members[i];
                const SChar* value = Json::AsString(&member.Value);
                rule.Headers[i] = { SArena_PushCopy(arena, member.Key, (size_t)SStr_Length(member.Key) + 1),
                    SArena_PushCopy(arena, value, (size_t)SStr_Length(value) + 1) };
            }
            if (json) rule.Headers[given] = { S("Content-Type"), S("application/json") };
            g->Rules[g->RuleCount++] = rule;
            return true;
        }

        void ReleaseRequests(const Command& c)
        {
            Http::Internal::Activity requests[Http::Internal::c_maxRequestSlots];
            const u32 count = Http::Internal::Snapshot(Host::GetEvents(g->Host), requests);
            u32 released = 0;
            for (u32 i = 0; i < count; ++i)
            {
                const auto& pending = requests[i];
                if (!pending.AwaitingReply) continue;
                if (c.RequestId && pending.Id.Value != c.RequestId) continue;
                HttpRequest entry = { pending.Id.Value, pending.Verb, pending.Url };
                Http::Internal::Reply response;
                AnswerRequest(g, &entry, &response, false);
                if (!Http::Internal::Deliver(pending.Id, response)) continue;
                ++released;
                for (u32 j = 0; j < g->RequestCount; ++j)
                    if (g->Requests[j].Id == entry.Id) g->Requests[j].Served = entry.Served;
            }
            if (c.RequestId && !released)
            {
                Detail(S("id"), Json::MakeNumber(c.RequestId));
                Fail(S("unknown_request"));
                return;
            }
            Set(&g->Result, S("released"), Json::MakeNumber(released));
        }

        void ReportDropped(u32 count)
        {
            if (!count) return;
            Set(&g->Hint, S("dropped"), Json::MakeNumber(count));
        }

        void ListRequests(const Command& c)
        {
            auto list = Json::MakeArray(g->Arena, g->RequestCount);
            for (u32 i = 0; i < g->RequestCount; ++i)
            {
                const HttpRequest& entry = g->Requests[i];
                if (c.Pattern && !Glob(c.Pattern, entry.Url)) continue;
                auto item = Object();
                Set(&item, S("id"), Json::MakeNumber(entry.Id));
                Set(&item, S("method"), Text(Http::Internal::MethodName(entry.Method)));
                Set(&item, S("url"), Text(entry.Url));
                Set(&item, S("served"), Text(entry.Served));
                if (!entry.Done && Is(entry.Served, S("hold"))) Set(&item, S("held"), Json::MakeBool(true));
                if (entry.Done && entry.Status) Set(&item, S("status"), Json::MakeNumber(entry.Status));
                if (entry.Done && HttpErrorName(entry.Error)) Set(&item, S("error"), Text(HttpErrorName(entry.Error)));
                Json::ArrayPush(g->Arena, &list, item);
            }
            ReportDropped(g->RequestsDropped);
            if (c.HasExpectedCount && list.ArrayValue.Count != c.ExpectedCount)
            {
                Detail(S("expected"), Json::MakeNumber(c.ExpectedCount));
                Detail(S("actual"), Json::MakeNumber(list.ArrayValue.Count));
                Detail(S("requests"), list);
                Fail(S("assertion_failed"));
                return;
            }
            g->Result = list;
            if (!c.Reset) return;
            g->RequestCount = g->RequestsDropped = 0;
            SArena_Reset(g->RequestArena);
            Http::Internal::Activity requests[Http::Internal::c_maxRequestSlots];
            const u32 count = Http::Internal::Snapshot(Host::GetEvents(g->Host), requests);
            for (u32 i = 0; i < count; ++i)
                if (requests[i].AwaitingReply) RecordRequest(g, { requests[i].Id.Value, requests[i].Verb, requests[i].Url, S("hold") });
        }

        const SChar* ChangeName(FileSystem::Internal::Change change)
        {
            switch (change)
            {
            case FileSystem::Internal::Change::Write: return S("write");
            case FileSystem::Internal::Change::Delete: return S("delete");
            case FileSystem::Internal::Change::Rename: return S("rename");
            }
            return nullptr;
        }

        const SChar* ShownPath(Engine* engine, const SChar* path)
        {
            const SChar* rest = path;
            const bool inside = engine->DataDirectory[0] && Under(path, engine->DataDirectory, &rest);
            const u32 length = SStr_Length(rest);
            SChar* copy = SArena_PushCopy(engine->FilesArena, rest, (size_t)length + 1);
            for (u32 i = 0; inside && i < length; ++i)
                if (copy[i] == u'\\') copy[i] = u'/';
            return copy;
        }

        const SChar* SandboxDirectory(void* user, SArena* arena, FileSystem::Directory directory)
        {
            static constexpr const SChar* names[] = {
                S("Home"), S("Desktop"), S("Documents"), S("Downloads"), S("Pictures"),
                S("Music"), S("Videos"), S("AppData"), S("Cache"), S("Temporary"),
            };
            if ((u32)directory >= LoopUI::ArrayCount(names)) return nullptr;
            const SChar* root = static_cast<Engine*>(user)->Folders;
            const SChar* path = FileSystem::JoinPath(arena, root, names[(u32)directory]);
            return path && FileSystem::MakeDirectory(root) && FileSystem::MakeDirectory(path) ? path : nullptr;
        }

        void ObserveFile(void* user, FileSystem::Internal::Change change, const SChar* path, const SChar* to)
        {
            auto* engine = (Engine*)user;
            SLockAcquire(&engine->FilesLock);
            if (engine->ChangeCount < c_maxFileChanges)
                engine->Changes[engine->ChangeCount++] = { change, ShownPath(engine, path), to ? ShownPath(engine, to) : nullptr };
            else ++engine->ChangesDropped;
            SLockRelease(&engine->FilesLock);
        }

        void ListChanges(const Command& c)
        {
            SLockAcquire(&g->FilesLock);
            auto list = Json::MakeArray(g->Arena, g->ChangeCount);
            for (u32 i = 0; i < g->ChangeCount; ++i)
            {
                const FileChange& change = g->Changes[i];
                auto item = Object();
                Set(&item, S("change"), Text(ChangeName(change.Kind)));
                Set(&item, S("path"), Text(change.Path));
                if (change.To) Set(&item, S("to"), Text(change.To));
                Json::ArrayPush(g->Arena, &list, item);
            }
            ReportDropped(g->ChangesDropped);
            if (c.Reset)
            {
                g->ChangeCount = 0;
                g->ChangesDropped = 0;
                SArena_Reset(g->FilesArena);
            }
            SLockRelease(&g->FilesLock);
            g->Result = list;
        }

        void PutFile(const Command& c)
        {
            SChar path[c_maxPath];
            if (!g->DataDirectory[0]) return (void)Fail(S("no_data_directory"));
            if (!FileSystem::JoinPath(g->DataDirectory, c.Path, path, c_maxPath)) return (void)Invalid(S("The path is too long."));
            for (u32 i = SStr_Length(g->DataDirectory) + 1; path[i]; ++i)
            {
                if (path[i] != u'/' && path[i] != u'\\') continue;
                const SChar separator = path[i];
                path[i] = 0;
                FileSystem::Internal::NativeMakeDirectory(path);
                path[i] = separator;
            }
            if (!FileSystem::Internal::CopyFileTo(c.From, path))
            {
                Detail(S("from"), Text(c.From));
                Detail(S("path"), Text(c.Path));
                return (void)Fail(S("io_failed"));
            }
            Set(&g->Result, S("path"), Text(c.Path));
        }

        void ExcludeArenas(Engine* engine, bool exclude)
        {
            for (const SArena* arena : { engine->Permanent, engine->Arena, engine->LineArena, engine->SnapshotArena, engine->PixelArena, engine->DesktopArena,
                     engine->HttpArena, engine->RequestArena, engine->FilesArena })
            {
                if (exclude) Perf::ExcludeArena(arena);
                else Perf::IncludeArena(arena);
            }
        }

        bool PrepareLiveCommand(const Command& c)
        {
            if (c.Access == WindowAccess::Unsupported) return Fail(S("attach_unsupported"), S("This command requires an offscreen session."));
            if (c.Access == WindowAccess::Observe && !c.UserIdle) return true;

            for (;;)
            {
                if (!EventQueue::IsEmpty(Host::GetEvents(g->Host)) && !Step()) return false;
                if (c.Access != WindowAccess::Act) return true;

                u64 waitUs = 0;
                const auto state = Host::GetAutomationState(g->Host, &waitUs);
                if (!state.Authorized) return FailFatal(S("authorization_expired"));
                if (state.Activity == Host::AutomationActivity::Yielding) return UserActiveError();
                if (state.Activity == Host::AutomationActivity::Observing)
                    return Fail(S("observation_required"), S("The user interacted with the window. Run 'query --interactive' before continuing."));
                if (!waitUs) return true;
                // A window wakes earlier for input, animation or a scheduled frame.
                if (!Step(waitUs)) return false;
            }
        }

        void RunCommand(const Command& c)
        {
            if (Closed()) return (void)FailFatal(S("app_closed"));
            auto* driver = g->Driver;
            if (driver && !PrepareLiveCommand(c)) return;
            if (c.UserIdle && !driver) return (void)Invalid(S("wait --user-idle requires an attached window."));

            const bool action = driver && c.Access == WindowAccess::Act;
            if (action) driver->InputAction = c.Kind;
            else if (driver)
            {
                Host::AutomationAction observation = {};
                observation.Kind = c.Kind;
                Host::NotifyAutomationAction(g->Host, observation);
            }
            c.Run(c);
            if (action)
            {
                driver->InputAction = ActionKind::None;
                EventQueue::Wake(Host::GetEvents(g->Host));
            }
            if (g->Error || (c.Wait && !WaitFor(c))) return;
            if (c.Report) c.Report();
            if (c.ObserveId && !ObserveTarget(c.ObserveId)) return;
            if (driver && c.Access == WindowAccess::Snapshot && !g->Error && NeedsObservation() && !UserActive())
            {
                driver->ObservedRevision = Host::GetLastOutput(g->Host).InputRevision;
                EventQueue::Wake(Host::GetEvents(g->Host));
            }
        }

        Json::Value MakeReply()
        {
            auto reply = Object();
            Set(&reply, S("ok"), Json::MakeBool(!g->Error));
            if (g->Fatal) Set(&reply, S("fatal"), Json::MakeBool(true));
            if (g->Driver && !g->Fatal)
            {
                const bool active = UserActive(), observe = NeedsObservation();
                if (g->Error || active || observe)
                {
                    auto& info = g->Error ? g->Details : g->Hint;
                    Set(&info, S("userActive"), Json::MakeBool(active));
                    Set(&info, S("observationRequired"), Json::MakeBool(observe));
                }
            }
            if (g->Frame) Set(&reply, S("frame"), Json::MakeNumber(g->Frame));
            if (g->Error)
            {
                auto error = Object();
                Set(&error, S("code"), Text(g->Error));
                for (u32 i = 0; Json::IsObject(&g->Details) && i < g->Details.ObjectValue.Count; ++i)
                    Set(&error, g->Details.ObjectValue.Members[i].Key, g->Details.ObjectValue.Members[i].Value);
                Set(&reply, S("error"), error);
            }
            else
            {
                Set(&reply, S("result"), g->Result);
                if (!Json::IsNull(&g->Hint)) Set(&reply, S("hint"), g->Hint);
            }
            return reply;
        }
        void BeginExecution(Engine* engine)
        {
            g = engine;
            SArena_Reset(engine->Arena);
            engine->Error = nullptr;
            engine->Fatal = false;
            engine->Details = Json::MakeNull();
            engine->Hint = Json::MakeNull();
            engine->Result = Json::MakeNull();
            engine->HasRoot = false;
        }
    }

    namespace Handlers
    {
        void ResizeCommand(const Command& c)
        {
            Host::Resize(g->Host, c.Size, Host::GetScale(g->Host));
            if (Step()) SettleWindow();
        }

        void QueryCommand(const Command& c)
        {
            const Json::Value* fields = Json::IsNull(&c.Fields) ? nullptr : &c.Fields;
            const auto* target = Target(c);
            const bool tree = !target && !c.OnlyDiagnostics && !c.OnlyInteractive;
            if (tree && !fields && c.Depth == UINT32_MAX)
            {
                g->Result = *Root();
                return;
            }
            const auto* elements = Elements();
            auto matches = Json::MakeArray(g->Arena, tree ? 16 : 4);
            const bool* repeated = c.OnlyInteractive && !fields ? RepeatedIds(elements) : nullptr;
            for (u32 i = 0; i < elements->ArrayValue.Count; ++i)
            {
                const auto* element = &elements->ArrayValue.Items[i];
                if (c.OnlyDiagnostics)
                {
                    const auto* diagnostics = Field(element, S("diagnostics"));
                    if (!Json::IsArray(diagnostics) || !diagnostics->ArrayValue.Count) continue;
                }
                const auto* summary = c.OnlyInteractive ? VisibleControlSummary(element) : nullptr;
                if (c.OnlyInteractive && !summary) continue;
                if (!MatchesWithin(element, target, c.Depth)) continue;
                const auto entry = summary && !fields ? DescribeSummary(element, *summary, { .IncludePath = repeated[i] }) : *element;
                Json::ArrayPush(g->Arena, &matches, entry);
            }
            if (!matches.ArrayValue.Count && target) AddTypeHint(target, &g->Hint);
            if (fields) matches = Project(matches, *fields);
            g->Result = tree ? View(matches) : matches;
        }

        void ScreenshotCommand(const Command& c)
        {
            if (c.Reference)
            {
                CompareScreenshot(c);
                return;
            }
            Rect32 region;
            Image::Pixels frame;
            SChar path[c_maxPath];
            if (!Region(Target(c), S("border"), &region) || !ImagePath(c.Out, S("screenshot"), path) || !Capture(&region, &frame)) return;
            if (!WritePng(frame, path))
            {
                Fail(S("screenshot_failed"));
                return;
            }
            Set(&g->Result, S("path"), Text(path));
            Set(&g->Result, S("width"), Json::MakeNumber(frame.Width));
            Set(&g->Result, S("height"), Json::MakeNumber(frame.Height));
            Set(&g->Result, S("scale"), Json::MakeNumber(Number(Root(), S("scale"))));
        }

        void InkCommand(const Command& c)
        {
            if (c.HasPoint)
            {
                InkAt(c);
                return;
            }
            Rect32 region;
            Image::Pixels frame;
            if (!Region(Target(c), S("content"), &region) || !Capture(&region, &frame)) return;
            const u32 edgeCount = frame.Width > 2 && frame.Height > 2 ? 2 * (frame.Width + frame.Height) - 4 : frame.Width * frame.Height;
            auto* edge = SArena_PushArrayRaw<u32>(g->PixelArena, edgeCount);
            u32 count = 0;
            for (u32 y = 0; y < frame.Height; ++y)
                for (u32 x = 0; x < frame.Width; x += (y == 0 || y + 1 == frame.Height || x + 1 == frame.Width) ? 1 : frame.Width - 1)
                    memcpy(&edge[count++], PixelAt(frame, x, y), 4);
            std::sort(edge, edge + count);
            u32 background = edge[0];
            for (u32 start = 0, best = 0; start < count;)
            {
                u32 end = start;
                while (end < count && edge[end] == edge[start]) ++end;
                if (end - start > best)
                {
                    best = end - start;
                    background = edge[start];
                }
                start = end;
            }
            Rect32 bounds = {};
            for (u32 y = 0; y < frame.Height; ++y)
                for (u32 x = 0; x < frame.Width; ++x)
                    if (!Similar(PixelAt(frame, x, y), (const byte*)&background, (i32)c.Tolerance))
                        Include(&bounds, region.Left + (i32)x, region.Top + (i32)y);
            Set(&g->Result, S("bounds"), LogicalBounds(bounds));
            Set(&g->Result, S("background"), ColorText((const byte*)&background));
            Set(&g->Result, S("scale"), Json::MakeNumber(Number(Root(), S("scale"))));
        }

        void ClickCommand(const Command& c)
        {
            Json::Value identity;
            bool activated = false;
            if (ResolvePointerTarget(&c.Target, &identity) && Press(identity, c.Button, c.Count, c.Modifiers, AimOffset(c), &activated))
                ReportActivated(activated);
        }

        void HoverCommand(const Command& c)
        {
            Json::Value identity;
            Point32 at;
            if (!ResolvePointerTarget(&c.Target, &identity) || !Aim(identity, S("hover"), &at, AimOffset(c))) return;
            NotifyInput({ .Kind = ActionKind::Hover, .Hover = { at } }, &identity);
            Follow();
        }

        void DragCommand(const Command& c)
        {
            constexpr i32 c_dragSteps = 8;
            Json::Value sourceIdentity;
            if (!ResolvePointerTarget(&c.Target, &sourceIdentity)) return;
            Point32 to = {};
            if (!Json::IsNull(&c.Destination))
            {
                const auto* target = Resolve(&c.Destination);
                if (!target) return;
                if (const auto* error = AimPoint(target, &to)) return (void)Fail(error);
            }
            Point32 from = {};
            if (!Aim(sourceIdentity, S("press"), &from, AimOffset(c))) return;
            if (Json::IsNull(&c.Destination)) to = { from.X + c.Offset.X, from.Y + c.Offset.Y };
            if (to.X < 0 || to.Y < 0 || to.X >= (i32)Number(Root(), S("width")) || to.Y >= (i32)Number(Root(), S("height")))
            {
                Detail(S("to"), Point(to));
                return (void)Fail(S("outside_frame"));
            }
            NotifyInput({ .Kind = ActionKind::Drag, .Modifiers = c.Modifiers, .Drag = { from, to } }, &sourceIdentity);
            if (!Button(Input::PointerButton::Left, true, c.Modifiers) || !Step()) return;
            for (i32 i = 1; i <= c_dragSteps; ++i)
                if (!Move({ from.X + (to.X - from.X) * i / c_dragSteps, from.Y + (to.Y - from.Y) * i / c_dragSteps }) || !Step()) return;
            if (!Step() || !Button(Input::PointerButton::Left, false, c.Modifiers) || !Step() || !Step() || !Follow()) return;
            Set(&g->Result, S("from"), Point(from));
            Set(&g->Result, S("to"), Point(to));
        }

        void DropCommand(const Command& c)
        {
            if (c.Leave)
            {
                const bool held = g->Dragging;
                if (LeaveDrag()) Set(&g->Result, S("left"), Json::MakeBool(held));
                return;
            }
            const bool carries = c.Files || c.VirtualFiles || c.Url || c.PlainText || c.Html || c.ImagePath;
            if (!carries && !g->Dragging)
                return (void)Invalid(S("drop needs what the drag carries: --files, --virtual, --url, --plain, --html or --image."));

            Input::DropPayload* payload = nullptr;
            if (carries)
            {
                if (!MakeDropPayload(c, &payload)) return;
                if (!LeaveDrag())
                {
                    Input::Internal::Drop::Release(payload);
                    return;
                }
            }
            const auto* aimed = Resolve(&c.Target);
            if (!aimed)
            {
                Input::Internal::Drop::Release(payload);
                return;
            }
            const Json::Value identity = Keep(Field(aimed, S("elementId")));
            Point32 at = {};
            if (const auto* error = AimPoint(aimed, &at, AimOffset(c)))
            {
                Input::Internal::Drop::Release(payload);
                return (void)Fail(error);
            }
            if (carries) g->HeldDrop = payload;
            const Point32 physical = Physical(at);
            EventQueue::Queue* events = Host::GetEvents(g->Host);
            if (!g->Dragging) EventQueue::Sink(events).DropEnter(physical.X, physical.Y, Input::Internal::Drop::Summarize(g->HeldDrop));
            else EventQueue::Sink(events).DropMove(physical.X, physical.Y);
            g->Dragging = true;
            if (!Step() || !Follow()) return;

            const auto* drop = Field(Root(), S("drop"));
            const auto* landing = ByIdentity(Field(drop, S("target")));
            const auto* aimedNow = ByIdentity(&identity);
            const SChar* refusal = nullptr;
            if (!landing)
            {
                const auto* hit = ByIdentity(Field(drop, S("hit")));
                refusal = (!Related(aimedNow, hit) && DroppableWithin(aimedNow)) ? S("blocked_target") : S("not_drop_target");
                if (hit && Is(refusal, S("blocked_target"))) Detail(S("blockedBy"), Describe(hit));
            }
            else if (!Related(aimedNow, landing))
            {
                Detail(S("blockedBy"), Describe(landing));
                refusal = S("blocked_target");
            }
            if (refusal)
            {
                LeaveDrag();
                return (void)Fail(refusal);
            }

            Set(&g->Result, S("target"), Describe(landing));
            Set(&g->Result, S("at"), Point(at));
            Set(&g->Result, S("kinds"), Copy(Field(drop, S("kinds"))));
            if (c.Hold)
            {
                Set(&g->Result, S("held"), Json::MakeBool(true));
                return;
            }
            Input::DropPayload* dropped = g->HeldDrop;
            g->HeldDrop = nullptr;
            g->Dragging = false;
            EventQueue::Sink(events).Drop(physical.X, physical.Y, dropped);
            if (Step()) Follow();
        }

        void TypeCommand(const Command& c)
        {
            u32 completed = 0;
            if (!Type(Target(c), c.Text, &completed) && Is(g->Error, S("interrupted")))
                Detail(S("completedCharacters"), Json::MakeNumber(completed));
        }

        void KeyCommand(const Command& c)
        {
            if (!c.ActionId)
            {
                Key(c.Key, c.Modifiers);
                return;
            }
            UI::Input::ActionInfo* actions = nullptr;
            const u32 count = UI::Input::GetActions(g->Arena, &actions);
            const UI::Input::ActionInfo* action = nullptr;
            for (u32 i = 0; i < count && !action; ++i)
                if (actions[i].Id && Is(actions[i].Id, c.ActionId)) action = &actions[i];
            if (!action)
            {
                Json::Value available = Json::MakeArray(g->Arena, count);
                for (u32 i = 0; i < count; ++i)
                    if (actions[i].Id) Json::ArrayPush(g->Arena, &available, Text(actions[i].Id));
                Detail(S("action"), Text(c.ActionId));
                Detail(S("available"), available);
                FailFatal(S("unknown_action"));
                return;
            }
            if (!action->Bindings.Count)
            {
                Detail(S("action"), Text(c.ActionId));
                Fail(S("unbound_action"));
                return;
            }
            const Input::KeyChord chord = action->Bindings.Items[0].Chord;
            Set(&g->Result, S("chord"), Text(Input::GetKeyChordDisplayName(g->Arena, chord)));
            // Stored chords may say Primary; a key event carries the physical modifier.
            u16 modifiers = (u16)(chord.Modifiers | c.Modifiers);
            if (modifiers & Input::Modifier::Primary) modifiers = (u16)((modifiers & ~Input::Modifier::Primary) | Input::GetPrimaryModifier());
            Key(chord.Key, modifiers);
        }

        void ScrollCommand(const Command& c)
        {
            Json::Value identity;
            if (!ResolvePointerTarget(&c.Target, &identity)) return;
            if (c.Kind == ActionKind::ScrollIntoView) ScrollIntoView(identity);
            else Scroll(identity, c.Scroll, c.Modifiers);
        }

        void MagnifyCommand(const Command& c)
        {
            Json::Value identity;
            if (!ResolvePointerTarget(&c.Target, &identity) || !Aim(identity, S("hover"))) return;
            NotifyInput({ .Kind = ActionKind::Magnify, .Modifiers = c.Modifiers, .Magnify = c.Magnify }, &identity);
            if (Push(Input::Internal::MagnifyEvent(c.Magnify, c.Modifiers)) && Step()) Follow();
        }

        void PointerCommand(const Command& c)
        {
            if (!Move(c.Point)) return;
            if (c.Action != PointerAction::Move && !Button(c.Button, c.Action == PointerAction::Down, c.Modifiers)) return;
            if (!Step()) return;
            if (c.Action == PointerAction::Up) ReportActivated(UI::Internal::ClickedElement(c.Button).IsValid());
            Follow();
        }

        void TouchCommand(const Command& c)
        {
            Event event = {};
            event.Kind = c.TouchKind;
            event.TouchId = c.TouchId;
            event.Position = Physical(c.Point);
            event.Modifiers = c.Modifiers;
            if (!Push(event) || !Step()) return;
            if (c.TouchKind == EventKind::TouchUp) ReportActivated(UI::Internal::ClickedElement(Input::PointerButton::Left).IsValid());
            Follow();
        }

        void WaitCommand(const Command& c) { WaitFor(c); }

        void StepCommand(const Command& c)
        {
            for (u32 i = 0; i < c.Frames; ++i)
                if (!Step(c.DeltaUs)) return;
            Set(&g->Result, S("frames"), Json::MakeNumber(c.Frames));
        }

        void AssertCommand(const Command& c)
        {
            if (!MatchesCondition(c) && !g->Error) Fail(S("assertion_failed"));
        }

        void PerfCommand(const Command& c)
        {
            if (c.Reset)
            {
                const u64 frames = Perf::Get(Perf::Counter::Frames);
                Perf::Reset();
                Set(&g->Result, S("reset"), Json::MakeBool(true));
                Set(&g->Result, S("frames"), Amount(frames));
                return;
            }
            const auto& elements = IndexElements();
            if (g->Error) return;
            const bool* subtree = nullptr;
            Json::Value report;
            if (Target(c))
            {
                const auto* target = Resolve(&c.Target);
                if (!target) return;
                subtree = Subtree(elements, (u32)(target - elements.Items));
                report = PerfTargetReport(elements, subtree, target);
            }
            else report = PerfReport(elements);
            if (c.Condition.Operator)
            {
                PerfAssert(c, report, elements, subtree);
                return;
            }
            if (c.Top) Set(&report, S("busiest"), Busiest(elements, subtree, c.By, c.Top));
            if (!subtree) Set(&report, S("timings"), PerfTimings());
            g->Result = report;
        }

        void PreferCommand(const Command& c)
        {
            Host::Instance* host = g->Host;
            if (c.Preference != Preference::None)
            {
                switch (c.Preference)
                {
                case Preference::Theme: Host::SetSystemDark(host, !c.Light); break;
                case Preference::Scale: Host::Resize(host, Host::GetSize(host), c.Scale); break;
                case Preference::Motion: Host::SetReducedMotion(host, c.Reduced); break;
                default: break;
                }
                if (!Step() || !SettleWindow()) return;
            }
        }

        void DesktopCommand(const Command& c)
        {
            auto& answer = g->DesktopAnswer;
            answer = c.DesktopAnswer;
            SArena_Reset(g->DesktopArena);
            if (!answer.PathCount) return;
            auto** paths = SArena_PushArray<const SChar*>(g->DesktopArena, answer.PathCount);
            for (u32 i = 0; i < answer.PathCount; ++i)
                paths[i] = SArena_PushCopy(g->DesktopArena, answer.Paths[i], (size_t)SStr_Length(answer.Paths[i]) + 1);
            answer.Paths = paths;
        }

        void ClockCommand(const Command& c)
        {
            if (c.SetClock)
            {
                Host::SetClock(g->Host, c.Clock);
                if (!Step()) return;
            }
        }

        void HttpCommand(const Command& c)
        {
            switch (c.Http)
            {
            case HttpAction::Route:
            case HttpAction::Fail:
            case HttpAction::Hold: AddRule(c); break;
            case HttpAction::Release: ReleaseRequests(c); break;
            case HttpAction::Offline:
            case HttpAction::Live:
                g->Offline = c.Http == HttpAction::Offline;
                Set(&g->Result, S("offline"), Json::MakeBool(g->Offline));
                break;
            case HttpAction::Requests: ListRequests(c); break;
            }
        }

        void FilesCommand(const Command& c)
        {
            if (c.PutFile) PutFile(c);
            else ListChanges(c);
        }

        void ReportSize()
        {
            Set(&g->Result, S("width"), Json::MakeNumber(Number(Root(), S("width"))));
            Set(&g->Result, S("height"), Json::MakeNumber(Number(Root(), S("height"))));
        }

        void ReportPreferences()
        {
            Host::Instance* host = g->Host;
            const UI::Environment& environment = Host::GetEnvironment(host);
            const bool followsSystem = UI::Settings::IsFollowingSystemTheme();
            Set(&g->Result, S("systemTheme"), Text(environment.SystemDark ? S("dark") : S("light")));
            Set(&g->Result, S("effectiveTheme"), Text(Host::GetLastOutput(host).Appearance.Dark ? S("dark") : S("light")));
            Set(&g->Result, S("themeOverridden"), Json::MakeBool(!followsSystem));
            if (!followsSystem) Set(&g->Result, S("appTheme"), Text(UI::Theme::GetName(UI::Settings::GetTheme())));
            Set(&g->Result, S("scale"), Json::MakeNumber(environment.Scale));
            Set(&g->Result, S("motion"), Text(environment.ReducedMotion ? S("reduced") : S("full")));
        }

        void ReportClock()
        {
            const Time::DateTime now = Host::GetClock(g->Host);
            SChar text[32];
            SStr_Format(text, S("%04u-%02u-%02uT%02u:%02u:%02u.%03u"), now.Year, now.Month, now.Day, now.Hour, now.Minute, now.Second,
                now.Milliseconds);
            Set(&g->Result, S("now"), Text(text));
        }
    }

    static Host::AppServices Services(Engine* engine, bool enabled)
    {
        Host::AppServices services = {};
        services.Runtime.Http = { engine, enabled ? SendHttp : nullptr, CompletedHttp };
        services.Runtime.Files = { engine->Folders[0] ? SandboxDirectory : nullptr, enabled ? ObserveFile : nullptr, engine };
        services.Runtime.Desktop = engine->Driver ? nullptr : AnswerDesktop;
        services.Runtime.DesktopUser = engine;
        services.Driver = engine->Driver;
        return services;
    }

    void SetConnected(Engine* engine, bool connected)
    {
        engine->Driver->Connected = connected;
        Host::SetAppServices(engine->Host, Services(engine, connected));
        Perf::Enable(connected);
    }

    Engine* Create(const EngineDesc& desc)
    {
        S_FAIL_IF(!desc.Host || (desc.App != nullptr) == (desc.Driver != nullptr), S("Expected either a new app or a live driver"));
        S_FAIL_IF((Host::GetContext(desc.Host) != nullptr) != (desc.Driver != nullptr), S("Only a live driver needs a running host"));
        SArena* permanent = SArena_Create();
        Engine* engine = SArena_Push<Engine>(permanent);
        engine->Permanent = permanent;
        engine->Host = desc.Host;
        engine->OnFrame = desc.OnFrame;
        engine->OnFrameUser = desc.OnFrameUser;
        if (desc.ImageDirectory)
        {
            S_FAIL_IF(SStr_Length(desc.ImageDirectory) >= c_maxPath, S("The image directory path is too long"));
            SStr_Copy(engine->ImageDirectory, c_maxPath, desc.ImageDirectory);
            engine->HasImageDirectory = true;
        }
        engine->Arena = SArena_Create();
        engine->LineArena = SArena_Create();
        engine->SnapshotArena = SArena_Create();
        engine->PixelArena = SArena_Create();
        engine->DesktopArena = SArena_Create({ .Name = "desktop script" });
        engine->HttpArena = SArena_Create({ .Name = "http script" });
        engine->RequestArena = SArena_Create({ .Name = "http requests" });
        engine->FilesArena = SArena_Create({ .Name = "file changes" });
        engine->Offline = desc.Offline;
        engine->Driver = desc.Driver;
        if (desc.DataDirectory)
        {
            SStr_Copy(engine->DataDirectory, c_maxPath, desc.DataDirectory);
            S_FAIL_IF(!FileSystem::JoinPath(desc.DataDirectory, S("folders"), engine->Folders, c_maxPath));
        }
        engine->EmptyRoot = Json::MakeObject(engine->Permanent, 1);
        Json::ObjectSet(engine->Permanent, &engine->EmptyRoot, S("elements"), Json::MakeArray(engine->Permanent, 0));
        ExcludeArenas(engine, true);

        if (desc.App)
        {
            Host::CreateApp(desc.Host, desc.App, desc.DataDirectory, Services(engine, true));
            Perf::Enable(true);
        }
        else SetConnected(engine, true);
        g = engine;
        Perf::Reset();
        const Host::FrameOutput& output = Host::GetLastOutput(engine->Host);
        engine->Frame = output.Frame;
        if (engine->Driver && !UserActive()) engine->Driver->ObservedRevision = output.InputRevision;
        if (!output.Frame && !output.ShutdownRequested && Step()) SettleWindow();
        g = nullptr;
        return engine;
    }

    void Destroy(Engine* engine, const void* moduleBase, u64 moduleSize)
    {
        if (engine->Driver) Host::SetAppServices(engine->Host, {});
        else Host::DestroyApp(engine->Host, moduleBase, moduleSize);
        Input::Internal::Drop::Release(engine->HeldDrop);
        ExcludeArenas(engine, false);
        SArena_Release(engine->Arena);
        SArena_Release(engine->LineArena);
        SArena_Release(engine->SnapshotArena);
        SArena_Release(engine->DesktopArena);
        SArena_Release(engine->HttpArena);
        SArena_Release(engine->RequestArena);
        SArena_Release(engine->FilesArena);
        SArena_Release(engine->PixelArena);
        SArena* permanent = engine->Permanent;
        SArena_Release(permanent);
    }

    const Json::Value& Execute(Engine* engine, const SChar* const* words, u32 count)
    {
        BeginExecution(engine);
        if (Host::GetLastOutput(engine->Host).Frame) engine->Frame = Host::GetLastOutput(engine->Host).Frame;

        Command command;
        Json::Value error;
        if (Parse(engine->Arena, words, count, &command, &error)) RunCommand(command);
        else
        {
            engine->Error = S("invalid_arguments");
            engine->Fatal = true;
            for (u32 i = 0; i < error.ObjectValue.Count; ++i)
                if (!Is(error.ObjectValue.Members[i].Key, S("code"))) Detail(error.ObjectValue.Members[i].Key, error.ObjectValue.Members[i].Value);
        }
        engine->Reply = MakeReply();
        g = nullptr;
        return engine->Reply;
    }

    const Json::Value& Run(Engine* engine, const SChar* line)
    {
        SArena_Reset(engine->LineArena);
        const SChar** words = nullptr;
        u32 count = 0;
        if (Split(engine->LineArena, line, SStr_Length(line), &words, &count)) return Execute(engine, words, count);

        BeginExecution(engine);
        Invalid(S("A quote is not closed."));
        engine->Reply = MakeReply();
        g = nullptr;
        return engine->Reply;
    }

    u64 RunIdle(Engine* engine, u64 elapsedUs)
    {
        g = engine;
        const Report report = Current();
        g = nullptr;
        const u64 lastUs = EventQueue::Now(Host::GetEvents(engine->Host));
        const bool requested = report.Output.Reasons & ~FrameReason::Decorative;
        u64 dueUs = report.Output.WakeAtUs ? report.Output.WakeAtUs : UINT64_MAX;
        if (report.Tasks.NextDueUs < dueUs) dueUs = report.Tasks.NextDueUs;
        if (requested || report.Events || dueUs < lastUs + DefaultFrameDeltaUs) dueUs = lastUs + DefaultFrameDeltaUs;
        if (dueUs == UINT64_MAX) return UINT64_MAX;
        if (dueUs > lastUs + elapsedUs) return dueUs - lastUs - elapsedUs;

        // After a rest the clock jumps, but an animation that starts now begins at its first frame.
        const u64 deltaUs = requested ? elapsedUs : DefaultFrameDeltaUs;
        Host::AdvanceClock(engine->Host, elapsedUs - deltaUs);
        // Perf counts the frames that commands run, so its counts do not depend on how long the caller took.
        const bool counting = Perf::IsEnabled();
        Perf::Enable(false);
        Host::Step(engine->Host, deltaUs);
        Perf::Enable(counting);
        if (engine->OnFrame) engine->OnFrame(engine->OnFrameUser);
        return 0;
    }

    bool Succeeded(const Json::Value& reply)
    {
        const auto* ok = Json::IsObject(&reply) ? Json::Get(&reply, S("ok")) : nullptr;
        return ok && Json::AsBool(ok);
    }

    const SChar* ErrorCode(const Json::Value& reply)
    {
        const auto* error = Json::IsObject(&reply) ? Json::Get(&reply, S("error")) : nullptr;
        const auto* code = error && Json::IsObject(error) ? Json::Get(error, S("code")) : nullptr;
        return code && Json::IsString(code) ? Json::AsString(code) : nullptr;
    }

    const Json::Value* Result(const Json::Value& reply)
    {
        if (!Succeeded(reply)) return nullptr;
        return Json::Get(&reply, S("result"));
    }
}
