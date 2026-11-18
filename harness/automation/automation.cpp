#include "loopui/pch.h"
#include "harness/automation/automation.h"
#include "harness/automation/command.h"
#include "harness/common.h"
#include "harness/platform.h"
#include "loopui/core/perf.h"
#include "loopui/core/time.h"
#include "loopui/platform/filesystem/filesystem.h"
#include "loopui/platform/http/http.h"
#include "loopui/platform/image/image.h"
#include "loopui/platform/input/input.h"
#include "loopui/platform/renderer/renderer.h"
#include "loopui/platform/tasks/tasks.h"
#include "loopui/runtime/event_queue.h"
#include "loopui/runtime/offscreen_host.h"
#include "loopui/runtime/runtime.h"
#include "loopui/ui/components/text/text_editor.h"
#include "loopui/ui/components/text/text_input.h"
#include "loopui/ui/ui.h"
#include <algorithm>
#include <math.h>

namespace Harness::Automation
{
    namespace
    {
        constexpr u32 c_maxPath = FileSystem::MaxPathLength;
    }

    struct Engine
    {
        SArena Permanent = {};
        Runtime::Offscreen::Host* Host = nullptr;
        SChar ImageDirectory[c_maxPath] = {};
        bool HasImageDirectory = false;

        // Reset before each command; the reply lives in it.
        SArena Arena = {};
        // Reset before each script line Run splits.
        SArena LineArena = {};
        // Reset before each snapshot; snapshot values die at the next one.
        SArena SnapshotArena = {};
        // Reset before each read of the frame's pixels.
        SArena PixelArena = {};

        const SChar* Error = nullptr;
        bool Fatal = false;
        Json::Value Details = {};
        Json::Value Result = {};
        Json::Value Reply = {};

        u32 Frame = 0;
        UI::FrameSnapshot Snapshot = {};
        bool HasRoot = false;
        Json::Value EmptyRoot = {};
    };

    namespace
    {
        using Runtime::EventQueue::Event;
        using Runtime::EventQueue::EventKind;
        namespace FrameReason = Runtime::FrameReason;

        // The engine running a command.
        Engine* g = nullptr;

        bool Fail(const SChar* code)
        {
            if (!g->Fatal) g->Error = code;
            return false;
        }
        bool FailFatal(const SChar* code)
        {
            if (!g->Fatal) g->Error = code;
            g->Fatal = true;
            return false;
        }

        Json::Value Text(const SChar* text) { return Json::MakeString(&g->Arena, text); }
        Json::Value Object() { return Json::MakeObject(&g->Arena, 4); }
        void Set(Json::Value* object, const SChar* name, const Json::Value& value) { Json::ObjectSet(&g->Arena, object, name, value); }
        void Detail(const SChar* name, const Json::Value& value)
        {
            if (Json::IsNull(&g->Details)) g->Details = Object();
            Set(&g->Details, name, value);
        }
        bool Invalid(const SChar* message)
        {
            Detail(S("message"), Text(message));
            return FailFatal(S("invalid_arguments"));
        }

        bool Flag(const Json::Value* object, const SChar* name)
        {
            const auto* value = Field(object, name);
            return value && Json::AsBool(value);
        }
        f64 Number(const Json::Value* object, const SChar* name)
        {
            const auto* value = Field(object, name);
            return value && Json::IsNumber(value) ? value->NumberValue : 0;
        }
        using Json::Equal;
        bool Named(const Json::Value* value, const SChar* name) { return String(value) && Is(Json::AsString(value), name); }

        // ── Frames ───────────────────────────────────────────────────────

        // What keeps the app from being idle after the last completed frame.
        struct Report
        {
            u32 Reasons = 0;
            bool Events = false;
            u32 Tasks = 0;
            u32 Requests = 0;
        };
        Report Current()
        {
            Report report;
            Runtime::EventQueue::Queue* events = Runtime::Offscreen::GetEvents(g->Host);
            report.Reasons = Runtime::Offscreen::GetLastOutput(g->Host).Reasons;
            report.Events = !Runtime::EventQueue::IsEmpty(events);
            report.Tasks = Tasks::InFlight(events);
            report.Requests = Http::InFlight(events);
            return report;
        }

        bool Closed() { return Runtime::Offscreen::GetLastOutput(g->Host).ShutdownRequested; }

        bool Step(u64 deltaUs = DefaultFrameDeltaUs)
        {
            if (Closed()) return FailFatal(S("app_closed"));
            const Runtime::FrameOutput& output = Runtime::Offscreen::Step(g->Host, deltaUs);
            g->HasRoot = false;
            if (output.ShutdownRequested) return FailFatal(S("app_closed"));
            g->Frame = output.Frame;
            return true;
        }

        // The snapshot of the last completed frame, captured once per frame.
        const Json::Value* Root()
        {
            if (g->HasRoot) return &g->Snapshot.Root;
            if (Closed())
            {
                FailFatal(S("app_closed"));
                return &g->EmptyRoot;
            }
            Runtime::MakeCurrent(Runtime::Offscreen::GetContext(g->Host));
            SArena_Reset(&g->SnapshotArena);
            // The capture is the engine's work, not the app's, so the perf counters leave it out.
            const bool counting = Perf::IsEnabled();
            Perf::Enable(false);
            g->Snapshot = UI::CaptureFrame(&g->SnapshotArena);
            Perf::Enable(counting);
            g->HasRoot = true;
            return &g->Snapshot.Root;
        }

        bool Push(const Event& event)
        {
            if (Closed()) return FailFatal(S("app_closed"));
            return Runtime::EventQueue::Post(Runtime::Offscreen::GetEvents(g->Host), event) || Fail(S("queue_full"));
        }

        // ── Elements ─────────────────────────────────────────────────────

        const Json::Value* Elements()
        {
            static Json::Value s_none = Json::MakeArray(nullptr, 0);
            const auto* elements = Field(Root(), S("elements"));
            return elements && Json::IsArray(elements) ? elements : &s_none;
        }
        const Json::Value* Pointer() { return Field(Root(), S("pointer")); }
        // Snapshot values die with the next frame's snapshot; identities that must outlive one are copied.
        Json::Value Keep(const Json::Value* identity) { return String(identity) ? Text(Json::AsString(identity)) : Json::MakeNull(); }
        const Json::Value* ByIdentity(const Json::Value* identity)
        {
            if (!String(identity)) return nullptr;
            const auto* elements = Elements();
            for (u32 i = 0; i < elements->ArrayValue.Count; ++i)
            {
                const auto* element = &elements->ArrayValue.Items[i];
                if (Equal(Field(element, S("elementId")), identity)) return element;
            }
            return nullptr;
        }
        // The number of logical parents between element and its ancestor with identity, or the top of its
        // tree when identity is null; -1 when it is not within that ancestor or is deeper than maxDepth.
        i32 Depth(const Json::Value* element, const Json::Value* identity, u32 maxDepth)
        {
            for (u32 depth = 0; element && depth <= maxDepth; ++depth)
            {
                if (identity && Equal(Field(element, S("elementId")), identity)) return (i32)depth;
                element = ByIdentity(Field(element, S("parent")));
                if (!element && !identity) return (i32)depth;
            }
            return -1;
        }
        bool Within(const Json::Value* element, const Json::Value& identity) { return Depth(element, &identity, UINT32_MAX) >= 0; }
        bool IsTextEditor(const Json::Value* element)
        {
            const auto* type = Field(element, S("type"));
            return Named(type, UI::TextInput::Result::TypeName) || Named(type, UI::TextEditor::Result::TypeName);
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
                    current = ByIdentity(Field(current, S("parent")));
                }
                return current && Equal(Field(current, S("elementId")), Field(&elements->ArrayValue.Items[0], S("elementId")));
            }
            const auto* id = Field(selector, S("id"));
            const auto* type = Field(selector, S("type"));
            const auto* identity = Field(selector, S("elementId"));
            const auto* name = Field(selector, S("name"));
            return (id || type || identity || name) && (!id || Equal(Field(element, S("id")), id))
                && (!type || Equal(Field(element, S("type")), type))
                && (!identity || Equal(Field(element, S("elementId")), identity))
                && (!name || Equal(Field(element, S("name")), name));
        }
        // A copy of a snapshot value that outlives the snapshot.
        Json::Value Copy(const Json::Value* value)
        {
            if (!value) return Json::MakeNull();
            if (String(value)) return Text(Json::AsString(value));
            if (Json::IsArray(value))
            {
                auto result = Json::MakeArray(&g->Arena, value->ArrayValue.Count);
                for (u32 i = 0; i < value->ArrayValue.Count; ++i) Json::ArrayPush(&g->Arena, &result, Copy(&value->ArrayValue.Items[i]));
                return result;
            }
            if (Json::IsObject(value))
            {
                auto result = Json::MakeObject(&g->Arena, value->ObjectValue.Count);
                for (u32 i = 0; i < value->ObjectValue.Count; ++i)
                    Set(&result, value->ObjectValue.Members[i].Key, Copy(&value->ObjectValue.Members[i].Value));
                return result;
            }
            return *value;
        }

        // Text joined from parts, with a separator between each two.
        Json::Value Join(const SChar* const* parts, u32 count, SChar separator)
        {
            u32 length = 0;
            for (u32 i = 0; i < count; ++i) length += SStr_Length(parts[i]) + 1;
            SChar* text = (SChar*)SArena_Alloc(&g->Arena, ((size_t)length + 1) * sizeof(SChar), alignof(SChar));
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

        // An element named enough to pick it out: its id, type, name and identity, and its path, the
        // ids from below the root down to it joined with "/" as --path takes them.
        Json::Value Describe(const Json::Value* element)
        {
            constexpr const SChar* c_keys[] = { S("id"), S("type"), S("name"), S("elementId") };
            auto result = Object();
            for (const SChar* key : c_keys)
                if (const auto* value = Field(element, key); String(value)) Set(&result, key, Copy(value));
            constexpr u32 c_maxDepth = 64;
            const SChar* ids[c_maxDepth];
            u32 depth = 0;
            for (const auto* parent = ByIdentity(Field(element, S("parent"))); parent && depth < c_maxDepth;
                 element = parent, parent = ByIdentity(Field(element, S("parent"))))
                ids[c_maxDepth - ++depth] = Json::AsString(Field(element, S("id")));
            Set(&result, S("path"), Join(ids + c_maxDepth - depth, depth, u'/'));
            return result;
        }

        // The case-insensitive edit distance between two strings, where swapping two neighbouring
        // characters is one edit, or UINT32_MAX when either is too long to compare.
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
        // Whether a name was likely meant to be another: a few edits away, or one within the other.
        bool Near(const SChar* query, const SChar* actual, u32 distance)
        {
            const u32 length = SStr_Length(query);
            return distance <= max(1u, length / 3) || (length >= 3 && (Contains(actual, query) || (SStr_Length(actual) >= 3 && Contains(query, actual))));
        }

        // The single element a selector matches; count is how many it matches, up to two.
        const Json::Value* Find(const Json::Value* selector, u32* count)
        {
            const Json::Value* result = nullptr;
            *count = 0;
            const auto* elements = Elements();
            for (u32 i = 0; i < elements->ArrayValue.Count && *count < 2; ++i)
            {
                const auto* element = &elements->ArrayValue.Items[i];
                if (!Matches(element, selector)) continue;
                result = element;
                ++*count;
            }
            return *count == 1 ? result : nullptr;
        }

        // Elements close to a selector that matched none, closest first: those with each given field
        // equal or near, or with at least one equal.
        void Suggest(const Json::Value* selector)
        {
            const SChar* wanted[3] = {};
            constexpr const SChar* c_keys[3] = { S("id"), S("type"), S("name") };
            if (String(selector)) wanted[0] = Json::AsString(selector);
            else if (selector && Json::IsObject(selector))
            {
                if (Field(selector, S("elementId"))) return;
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
            const auto* elements = Elements();
            for (u32 i = 0; i < elements->ArrayValue.Count; ++i)
            {
                const auto* element = &elements->ArrayValue.Items[i];
                Candidate candidate = { element, 0, 0 };
                bool allNear = true, anyEqual = false;
                for (u32 k = 0; k < 3; ++k)
                {
                    if (!wanted[k]) continue;
                    const auto* value = Field(element, c_keys[k]);
                    const SChar* actual = String(value) ? Json::AsString(value) : S("");
                    if (Is(actual, wanted[k]))
                    {
                        anyEqual = true;
                        continue;
                    }
                    const u32 distance = Distance(wanted[k], actual);
                    allNear = allNear && *actual && Near(wanted[k], actual, distance);
                    ++candidate.Inexact;
                    candidate.Distance += distance;
                }
                if (!allNear && !anyEqual) continue;
                u32 at = found;
                while (at > 0 && (best[at - 1].Inexact > candidate.Inexact
                                     || (best[at - 1].Inexact == candidate.Inexact && best[at - 1].Distance > candidate.Distance)))
                    --at;
                if (at >= c_maxSuggestions) continue;
                for (u32 j = min(found, c_maxSuggestions - 1); j > at; --j) best[j] = best[j - 1];
                best[at] = candidate;
                found = min(found + 1, c_maxSuggestions);
            }
            if (!found) return;
            auto suggestions = Json::MakeArray(&g->Arena, found);
            for (u32 i = 0; i < found; ++i) Json::ArrayPush(&g->Arena, &suggestions, Describe(best[i].Element));
            Detail(S("suggestions"), suggestions);
        }

        // The element a selector matches, failing when it matches none or several. The failure
        // lists the elements it may have meant or every one it matched.
        const Json::Value* Resolve(const Json::Value* selector)
        {
            u32 count = 0;
            if (const auto* target = Find(selector, &count)) return target;
            if (!count)
            {
                Suggest(selector);
                Fail(S("missing_target"));
                return nullptr;
            }
            constexpr u32 c_maxMatches = 10;
            auto matches = Json::MakeArray(&g->Arena, c_maxMatches);
            const auto* elements = Elements();
            count = 0;
            for (u32 i = 0; i < elements->ArrayValue.Count; ++i)
            {
                const auto* element = &elements->ArrayValue.Items[i];
                if (!Matches(element, selector) || count++ >= c_maxMatches) continue;
                Json::ArrayPush(&g->Arena, &matches, Describe(element));
            }
            Detail(S("count"), Json::MakeNumber(count));
            Detail(S("matches"), matches);
            Fail(S("ambiguous_target"));
            return nullptr;
        }

        // ── Input ────────────────────────────────────────────────────────

        // Each US-layout key's character followed by the character it gives with Shift.
        constexpr char c_shiftPairs[] = "`~1!2@3#4$5%6^7&8*9(0)-_=+[{]}\\|;:'\",<.>/?";

        // Translates a key the way a native backend does with a US layout, and returns the text the
        // key types, or 0. A shifted character implies Shift; Shift on a symbol gives the shifted
        // symbol with Shift consumed; letters stay lowercase with Shift left for shortcuts.
        u32 Translate(Event* event)
        {
            u32 text = 0;
            if (event->Key.IsCharacter())
            {
                u32 c = event->Key.AsCharacter();
                if (c >= u'A' && c <= u'Z')
                {
                    c += u'a' - u'A';
                    event->Modifiers |= Input::Modifier::Shift;
                }
                for (u32 i = 0; i + 1 < sizeof(c_shiftPairs) - 1; i += 2)
                {
                    if (c == (u32)c_shiftPairs[i + 1]) event->Modifiers |= Input::Modifier::Shift;
                    else if (c == (u32)c_shiftPairs[i] && (event->Modifiers & Input::Modifier::Shift)) c = (u32)c_shiftPairs[i + 1];
                    else continue;
                    event->ConsumedModifiers = Input::Modifier::Shift;
                    break;
                }
                event->Key = Input::Keys::Character(c);
                text = c >= u'a' && c <= u'z' && (event->Modifiers & Input::Modifier::Shift) ? c - (u'a' - u'A') : c;
            }
            else
            {
                const auto code = event->Key.AsKeyCode();
                if (code == Input::KeyCode::Space) text = u' ';
                else if (code >= Input::KeyCode::Numpad0 && code <= Input::KeyCode::Numpad9)
                    text = u'0' + ((u32)code - (u32)Input::KeyCode::Numpad0);
                else if (code == Input::KeyCode::NumpadAdd) text = u'+';
                else if (code == Input::KeyCode::NumpadSubtract) text = u'-';
                else if (code == Input::KeyCode::NumpadMultiply) text = u'*';
                else if (code == Input::KeyCode::NumpadDivide) text = u'/';
                else if (code == Input::KeyCode::NumpadDecimal) text = u'.';
            }
            if (event->KeyPhase == Input::KeyPhase::Release) return 0;
            event->IsText = Input::IsTextKey(event->Key, event->Modifiers, event->ConsumedModifiers);
            const u16 remaining = (u16)(event->Modifiers & ~event->ConsumedModifiers & ~Input::Modifier::Shift);
            return remaining ? 0 : text;
        }

        Event TextEvent(u32 codePoint)
        {
            Event event = {};
            event.Kind = EventKind::Text;
            event.CodePoint = codePoint;
            return event;
        }

        bool PointerReleased()
        {
            const auto* buttons = Field(Pointer(), S("buttons"));
            if (Flag(buttons, S("left")) || Flag(buttons, S("middle")) || Flag(buttons, S("right"))) return Fail(S("pointer_busy"));
            return true;
        }
        bool Move(Point32 logical)
        {
            const f64 scale = Number(Root(), S("scale"));
            Event event = {};
            event.Kind = EventKind::PointerMove;
            event.PointerPosition = { (i32)(logical.X * scale), (i32)(logical.Y * scale) };
            return Push(event);
        }
        bool Button(Input::PointerButton button, bool down, u16 modifiers)
        {
            Event event = {};
            event.Kind = EventKind::PointerButton;
            event.PointerButton = button;
            event.PointerDown = down;
            event.Modifiers = modifiers;
            return Push(event);
        }
        bool Follow()
        {
            for (u32 i = 0; i < 8 && (Current().Reasons & FrameReason::Input); ++i)
                if (!Step()) return false;
            return true;
        }

        // A logical position as {x, y}.
        Json::Value Point(Point32 point)
        {
            Json::Value value = Object();
            Set(&value, S("x"), Json::MakeNumber(point.X));
            Set(&value, S("y"), Json::MakeNumber(point.Y));
            return value;
        }

        // Snapshots omit default values: an absent opacity is fully opaque.
        bool Transparent(const Json::Value* element)
        {
            const auto* opacity = Field(Field(element, S("style")), S("opacity"));
            return opacity && Json::IsNumber(opacity) && opacity->NumberValue <= 0;
        }
        const Json::Value* VisualParent(const Json::Value* element)
        {
            const auto* visual = Field(element, S("visualParent"));
            return ByIdentity(visual ? visual : Field(element, S("parent")));
        }
        // The centre of the element's hit area, or offset from its top-left when given.
        const SChar* AimPoint(const Json::Value* element, Point32* point, const Point32* offset = nullptr)
        {
            if (Flag(Field(element, S("behavior")), S("disabled"))) return S("disabled_target");
            for (auto* ancestor = element; ancestor; ancestor = VisualParent(ancestor))
            {
                if (Transparent(ancestor)) return S("invisible_target");
                if (Field(Field(ancestor, S("geometry")), S("transform"))) return S("transformed_target");
            }
            const auto* geometry = Field(element, S("geometry"));
            const auto* hit = Field(geometry, S("hit"));
            if (!hit) hit = Field(geometry, S("border"));
            const f64 width = Number(hit, S("width"));
            const f64 height = Number(hit, S("height"));
            if (width <= 0 || height <= 0) return S("clipped_target");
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
            // The pointer over an element is what a hover is, whether or not the element takes the
            // hover itself: a tooltip's anchor or a cell reads it from geometry. So the hover may
            // land on the target, inside it, on what holds it, or on nothing, but not elsewhere.
            if (Is(purpose, S("hover")))
            {
                const auto* target = ByIdentity(&identity);
                if (!hit || Within(hit, identity) || (target && Within(target, *Field(hit, S("elementId"))))) return nullptr;
            }
            if (!hit) return S("unsupported_target");
            if (Flag(Field(hit, S("behavior")), S("disabled"))) return S("disabled_target");
            if (Within(hit, identity)) return nullptr;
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
                    // The router reads the previous frame's layout, so the pointer rests for two frames
                    // before its routed target reflects anything the hover itself changed.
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

        // count presses a frame apart, well inside the double-click time, so 2 is a double-click.
        bool Press(const Json::Value& identity, Input::PointerButton button = Input::PointerButton::Left, u32 count = 1, u16 modifiers = 0,
            const Point32* offset = nullptr)
        {
            if (!Aim(identity, S("press"), nullptr, offset)) return false;
            for (u32 i = 0; i < count; ++i)
                if (!Button(button, true, modifiers) || !Step() || !Button(button, false, modifiers) || !Step()) return false;
            return Step() && Follow();
        }
        bool Click(const Json::Value* selector, Input::PointerButton button, u32 count, u16 modifiers, const Point32* offset)
        {
            if (!PointerReleased()) return false;
            const auto* target = Resolve(selector);
            return target && Press(Keep(Field(target, S("elementId"))), button, count, modifiers, offset);
        }
        bool Hover(const Json::Value* selector, const Point32* offset)
        {
            if (!PointerReleased()) return false;
            const auto* target = Resolve(selector);
            return target && Aim(Keep(Field(target, S("elementId"))), S("hover"), nullptr, offset) && Follow();
        }

        // Moves this many steps between press and release: enough to pass any drag threshold
        // before the end, and to let what follows the pointer, a reordered row, see it on the way.
        constexpr i32 c_dragSteps = 8;

        // Presses on the source, moves to the end in steps, rests there a frame, and releases.
        // destination, when given, is an element whose hit area's centre is the end; otherwise the end
        // is offset from where the source was pressed.
        bool Drag(const Json::Value* selector, const Json::Value* destination, Point32 offset, u16 modifiers, const Point32* grip)
        {
            if (!PointerReleased()) return false;
            const auto* source = Resolve(selector);
            if (!source) return false;
            const Json::Value sourceIdentity = Keep(Field(source, S("elementId")));
            Point32 to = {};
            if (destination)
            {
                const auto* target = Resolve(destination);
                if (!target) return false;
                if (const auto* error = AimPoint(target, &to)) return Fail(error);
            }
            Point32 from = {};
            if (!Aim(sourceIdentity, S("press"), &from, grip)) return false;
            if (!destination) to = { from.X + offset.X, from.Y + offset.Y };
            if (to.X < 0 || to.Y < 0 || to.X >= (i32)Number(Root(), S("width")) || to.Y >= (i32)Number(Root(), S("height")))
            {
                Detail(S("to"), Point(to));
                return Fail(S("outside_frame"));
            }
            if (!Button(Input::PointerButton::Left, true, modifiers) || !Step()) return false;
            for (i32 i = 1; i <= c_dragSteps; ++i)
                if (!Move({ from.X + (to.X - from.X) * i / c_dragSteps, from.Y + (to.Y - from.Y) * i / c_dragSteps }) || !Step()) return false;
            if (!Step() || !Button(Input::PointerButton::Left, false, modifiers) || !Step() || !Step() || !Follow()) return false;
            g->Result = Object();
            Set(&g->Result, S("from"), Point(from));
            Set(&g->Result, S("to"), Point(to));
            return true;
        }
        // Presses and releases a key, with the text a native backend posts for it.
        bool Key(Input::Key key, u16 modifiers)
        {
            Event press = {};
            press.Kind = EventKind::Key;
            press.Key = key;
            press.KeyPhase = Input::KeyPhase::Press;
            press.Modifiers = modifiers;
            Event release = press;
            release.KeyPhase = Input::KeyPhase::Release;
            const u32 text = Translate(&press);
            Translate(&release);
            return Push(press) && (!text || Push(TextEvent(text))) && Step() && Push(release) && Step() && Step() && Follow();
        }
        bool Type(const Json::Value* selector, const SChar* text)
        {
            const u32 length = SStr_Length(text);
            if (!length || length > 8192) return Fail(S("invalid_text"));
            for (u32 i = 0; i < length; ++i)
            {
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
                if (!IsTextEditor(target)) return Fail(S("not_text_target"));
                if (Flag(Field(target, S("data")), S("readOnly"))) return Fail(S("read_only_target"));
                const Json::Value identity = Keep(Field(target, S("elementId")));
                if (!PointerReleased() || !Press(identity)) return false;
                if (!Within(ByIdentity(Field(Root(), S("focus"))), identity)) return Fail(S("focus_failed"));
            }
            const Json::Value focus = Keep(Field(Root(), S("focus")));
            const auto* focused = ByIdentity(&focus);
            if (!focused || Flag(Field(focused, S("behavior")), S("disabled")) || !Named(Field(Root(), S("focusState")), S("active")))
                return Fail(S("not_text_target"));
            const Json::Value* editor = focused;
            while (editor && !IsTextEditor(editor)) editor = ByIdentity(Field(editor, S("parent")));
            if (!editor) return Fail(S("not_text_target"));
            if (Flag(Field(editor, S("data")), S("readOnly"))) return Fail(S("read_only_target"));
            auto stillFocused = [&]()
            {
                return (Equal(Field(Root(), S("focus")), &focus) && Named(Field(Root(), S("focusState")), S("active")))
                    || Fail(S("focus_changed"));
            };
            u32 pending = 0;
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
                    if (pending && !Step()) return false;
                    pending = 0;
                    const auto code = scalar == u'\n' ? Input::KeyCode::Enter : Input::KeyCode::Tab;
                    if (!stillFocused() || !Key(Input::Key::FromCode(code), 0)) return false;
                }
                else
                {
                    if (!pending && !stillFocused()) return false;
                    if (!Push(TextEvent(scalar))) return false;
                    if (++pending == 64)
                    {
                        if (!Step()) return false;
                        pending = 0;
                    }
                }
            }
            return (!pending || Step()) && Step() && Follow();
        }
        bool Scroll(const Json::Value* selector, f32 x, f32 y)
        {
            if (!PointerReleased()) return false;
            const auto* target = Resolve(selector);
            if (!target || !Aim(Keep(Field(target, S("elementId"))), S("scroll"))) return false;
            Event event = {};
            event.Kind = EventKind::Scroll;
            event.Scroll.Unit = Input::ScrollUnit::Pixel;
            event.Scroll.X = x;
            event.Scroll.Y = y;
            return Push(event) && Step() && Follow();
        }
        // A raw pointer move, optionally with a button press or release, in logical pixels.
        bool PointerAt(i32 x, i32 y, const Input::PointerButton* button, bool down, u16 modifiers)
        {
            return Move({ x, y }) && (!button || Button(*button, down, modifiers)) && Step() && Follow();
        }

        // ── Conditions ───────────────────────────────────────────────────

        // An element's property at a path of names, its default when the snapshot leaves it out. A
        // first name that isn't one of the element's own fields is read from its data, so value is
        // data.value. A path that no element of its type has fails with what the level it broke at
        // does have.
        const Json::Value* Property(const Json::Value* element, const Json::Value* given)
        {
            Root();
            const Json::Value* own = &g->Snapshot.ElementDefaults;
            const bool implied = !Field(own, Json::AsString(&given->ArrayValue.Items[0]));
            const u32 count = given->ArrayValue.Count + (implied ? 1 : 0);
            Json::Value path = Json::MakeArray(&g->Arena, count);
            if (implied) Json::ArrayPush(&g->Arena, &path, Text(S("data")));
            for (u32 i = 0; i < given->ArrayValue.Count; ++i) Json::ArrayPush(&g->Arena, &path, given->ArrayValue.Items[i]);
            const UI::PropertyLookup lookup = UI::FindProperty(g->Snapshot, element, &path);
            if (lookup.Value) return lookup.Value;
            auto** names = (const SChar**)SArena_Alloc(&g->Arena, (size_t)count * sizeof(SChar*), alignof(SChar*));
            for (u32 i = 0; i < count; ++i) names[i] = Json::AsString(&path.ArrayValue.Items[i]);
            Detail(S("property"), Join(names, count, u'.'));
            Detail(S("type"), Copy(Field(element, S("type"))));
            if (lookup.Known && Json::IsObject(lookup.Known))
            {
                // Where data was implied, the name given first could also have been one of the
                // element's own fields; a type without data has only those.
                const bool first = implied && lookup.Depth <= 1;
                const Json::Value* levels[] = { first && lookup.Depth == 0 ? nullptr : lookup.Known, first ? own : nullptr };
                const SChar* name = names[first ? 1 : lookup.Depth];
                auto available = Json::MakeArray(&g->Arena, lookup.Known->ObjectValue.Count);
                const SChar* nearest = nullptr;
                u32 nearestDistance = UINT32_MAX;
                for (const Json::Value* level : levels)
                {
                    for (u32 i = 0; level && i < level->ObjectValue.Count; ++i)
                    {
                        const SChar* key = level->ObjectValue.Members[i].Key;
                        if (first && level == own && Is(key, S("data"))) continue;
                        Json::ArrayPush(&g->Arena, &available, Text(key));
                        const u32 distance = Distance(name, key);
                        if (distance < nearestDistance && Near(name, key, distance))
                        {
                            nearest = key;
                            nearestDistance = distance;
                        }
                    }
                }
                if (nearest) Detail(S("suggestion"), Text(nearest));
                Detail(S("available"), available);
            }
            FailFatal(S("unknown_property"));
            return nullptr;
        }

        // A number, or a string that holds one.
        bool Numeric(const Json::Value* value, f64* number)
        {
            Json::Value parsed = *value;
            if (String(value))
            {
                bool ok = false;
                const SChar* text = Json::AsString(value);
                parsed = Json::Parse(&g->Arena, text, SStr_Length(text), &ok);
                if (!ok) return false;
            }
            if (!Json::IsNumber(&parsed)) return false;
            *number = parsed.NumberValue;
            return true;
        }

        // Whether a property's value satisfies a condition's operator and value. A string also
        // compares with the value's text as given, so == 9 matches "9" as well as 9, and the ordering
        // operators read the number a string holds.
        bool Holds(const Json::Value* actual, const Json::Value* condition)
        {
            const SChar* op = Json::AsString(Field(condition, S("operator")));
            const auto* value = Field(condition, S("value"));
            const SChar* text = Json::AsString(Field(condition, S("text")));
            auto equal = [&](const Json::Value* item) { return Equal(item, value) || (String(item) && Is(Json::AsString(item), text)); };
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
            const f64 bound = value->NumberValue;
            if (Is(op, S("<"))) return number < bound;
            if (Is(op, S("<="))) return number <= bound;
            if (Is(op, S(">"))) return number > bound;
            return number >= bound;
        }

        // A condition is {exists}, or {property, operator, value, text}, on the element a target resolves to.
        bool Condition(const Json::Value* condition, bool* matches)
        {
            *matches = false;
            const auto* exists = Field(condition, S("exists"));
            const auto* selector = Field(condition, S("target"));
            u32 count = 0;
            const auto* target = Find(selector, &count);
            if (!target)
            {
                if (!count)
                {
                    *matches = exists && !exists->BoolValue;
                    return true;
                }
                Resolve(selector);
                return false;
            }
            if (exists)
            {
                *matches = exists->BoolValue;
                return true;
            }
            const auto* value = Property(target, Field(condition, S("property")));
            if (!value) return false;
            *matches = Holds(value, condition);
            return true;
        }

        enum class Waited
        {
            Done,
            TimedOut,
            Failed,
        };

        // What kept the app busy, by name.
        Json::Value Busy(const Report& report)
        {
            auto reasons = Json::MakeArray(&g->Arena, 7);
            auto reason = [&](bool present, const SChar* name)
            {
                if (present) Json::ArrayPush(&g->Arena, &reasons, Text(name));
            };
            reason(report.Reasons & FrameReason::Input, S("input"));
            reason(report.Reasons & FrameReason::Animation, S("animation"));
            reason(report.Reasons & FrameReason::Layout, S("layout"));
            reason(report.Reasons & FrameReason::Window, S("window"));
            reason(report.Events, S("events"));
            reason(report.Tasks, S("tasks"));
            reason(report.Requests, S("requests"));
            return reasons;
        }

        // Steps until the condition holds, or with no condition until the app is idle. On a timeout,
        // busy is what was still going on.
        Waited Until(const Json::Value* condition, u32 maxFrames, u32 timeoutMs, u32* frames, Report* busy)
        {
            const u64 deadline = Time::GetTickCountUs() + (u64)timeoutMs * 1000;
            for (u32 i = 0;;)
            {
                const Report report = Current();
                const bool background = report.Tasks || report.Requests;
                bool matches = false;
                if (condition)
                {
                    if (!Condition(condition, &matches)) return Waited::Failed;
                }
                else matches = !report.Reasons && !report.Events && !background;
                *frames = i;
                if (matches) return Waited::Done;
                if (i == maxFrames || Time::GetTickCountUs() >= deadline)
                {
                    *busy = report;
                    return Waited::TimedOut;
                }
                // Background work finishes by posting an event, so there is nothing to step until it does.
                if (!report.Reasons && !report.Events && background)
                {
                    Platform::Pause(1);
                    continue;
                }
                // Something animates while background work runs, as a spinner does during a
                // request. Virtual frames would use up maxFrames in a moment of real time, long
                // before the work is done, so each frame waits about as long as a frame lasts.
                if (background) Platform::Pause(16);
                if (!Step()) return Waited::Failed;
                ++i;
            }
        }

        bool Wait(const Json::Value* condition, u32 maxFrames, u32 timeoutMs, u32* frames)
        {
            Report busy;
            switch (Until(condition, maxFrames, timeoutMs, frames, &busy))
            {
            case Waited::Done: return true;
            case Waited::Failed: return false;
            default: break;
            }
            // What was still going on says whether the condition was waiting on work that hadn't
            // finished, or on something that won't happen.
            Detail(S("reasons"), Busy(busy));
            return Fail(condition ? S("condition_timeout") : S("settle_timeout"));
        }

        // Steps until the window has settled after a change of size.
        bool SettleWindow()
        {
            for (u32 i = 0; i < 8; ++i)
            {
                const Report report = Current();
                if (!report.Events && !(report.Reasons & FrameReason::Window)) break;
                if (!Step()) return false;
            }
            return true;
        }

        // Resizes the viewport, in logical pixels.
        bool Resize(Size32 size)
        {
            Runtime::Offscreen::Resize(g->Host, size, Runtime::Offscreen::GetScale(g->Host));
            return Step() && SettleWindow();
        }

        // ── Pixels ───────────────────────────────────────────────────────

        // The region of the last completed frame that a target's box covers, in physical pixels and
        // clipped to the frame; with no target, the whole frame.
        bool Region(const Json::Value* selector, const SChar* box, Rect32* region)
        {
            *region = { 0, 0, 1 << 30, 1 << 30 };
            if (!selector) return true;
            const auto* target = Resolve(selector);
            if (!target) return false;
            const f64 scale = Number(Root(), S("scale"));
            const auto* geometry = Field(target, S("geometry"));
            const auto* rect = Field(geometry, box);
            if (!rect) rect = Field(geometry, S("border"));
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
            if (right <= left || bottom <= top) return Fail(S("clipped_target"));
            *region = { left, top, right, bottom };
            return true;
        }

        // Copies a region of the last completed frame, and narrows the region to what was copied.
        bool Capture(Rect32* region, Renderer::FramePixels* pixels)
        {
            if (Closed()) return FailFatal(S("app_closed"));
            SArena_Reset(&g->PixelArena);
            *pixels = Runtime::Offscreen::ReadFrame(g->Host, *region, &g->PixelArena);
            if (!pixels->Pixels) return Fail(S("outside_frame"));
            region->Right = region->Left + (i32)pixels->Width;
            region->Bottom = region->Top + (i32)pixels->Height;
            return true;
        }

        const byte* PixelAt(const Renderer::FramePixels& pixels, u32 x, u32 y) { return pixels.Pixels + (size_t)y * pixels.Stride + x * 4; }

        // A premultiplied BGRA pixel as straight #rrggbbaa.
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

        bool WritePng(const Renderer::FramePixels& pixels, const SChar* path)
        {
            byte* png = nullptr;
            u32 size = 0;
            return Image::EncodePng(&g->PixelArena, pixels.Width, pixels.Height, pixels.Stride, pixels.Pixels,
                       Image::PixelFormat::BGRA8Premultiplied, &png, &size)
                && FileSystem::WriteEntireFileAtomic(path, png, size);
        }

        // Physical bounds as the logical {x, y, width, height} that covers them.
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

        // ── Views ────────────────────────────────────────────────────────

        // Copies the fields of an element that it has; each field is a path of names such as data.value.
        Json::Value Project(const Json::Value* element, const Json::Value& fields)
        {
            auto result = Object();
            for (u32 i = 0; i < fields.ArrayValue.Count; ++i)
            {
                const auto& path = fields.ArrayValue.Items[i];
                const auto* value = element;
                for (u32 j = 0; value && j < path.ArrayValue.Count; ++j) value = Field(value, Json::AsString(&path.ArrayValue.Items[j]));
                if (!value) continue;
                Json::Value* into = &result;
                for (u32 j = 0; j + 1 < path.ArrayValue.Count; ++j)
                {
                    const auto* name = Json::AsString(&path.ArrayValue.Items[j]);
                    if (!Field(into, name)) Set(into, name, Object());
                    into = const_cast<Json::Value*>(Field(into, name));
                }
                Set(into, Json::AsString(&path.ArrayValue.Items[path.ArrayValue.Count - 1]), *value);
            }
            return result;
        }

        // The snapshot, its elements down to maxDepth levels, each projected to fields when given.
        Json::Value View(u32 maxDepth, const Json::Value* fields)
        {
            const auto* snapshot = Root();
            if (maxDepth == UINT32_MAX && !fields) return *snapshot;
            auto result = Json::MakeObject(&g->Arena, snapshot->ObjectValue.Count);
            for (u32 i = 0; i < snapshot->ObjectValue.Count; ++i)
            {
                const auto& member = snapshot->ObjectValue.Members[i];
                if (!Is(member.Key, S("elements"))) Set(&result, member.Key, member.Value);
            }
            auto elements = Json::MakeArray(&g->Arena, 16);
            const auto* all = Elements();
            for (u32 i = 0; i < all->ArrayValue.Count; ++i)
            {
                const auto* element = &all->ArrayValue.Items[i];
                if (Depth(element, nullptr, maxDepth) >= 0) Json::ArrayPush(&g->Arena, &elements, fields ? Project(element, *fields) : *element);
            }
            Set(&result, S("elements"), elements);
            return result;
        }

        // Whether an element matches a target, or is a logical descendant of one at most depth levels below it.
        bool MatchesWithin(const Json::Value* element, const Json::Value* target, u32 depth)
        {
            for (u32 level = 0; element; element = ByIdentity(Field(element, S("parent"))))
            {
                if (Matches(element, target)) return true;
                if (level++ == depth) return false;
            }
            return false;
        }

        // ── Commands ─────────────────────────────────────────────────────

        const Json::Value* Target(const Command& c) { return Json::IsNull(&c.Target) ? nullptr : &c.Target; }

        // After an action given --wait, steps until the app is idle, and adds to the result whether it
        // got there. An app still busy after the budget is not an error: the action happened.
        bool Settle(const Command& c)
        {
            if (!c.Wait) return true;
            u32 frames = 0;
            Report busy;
            const Waited waited = Until(nullptr, 600, 5000, &frames, &busy);
            if (waited == Waited::Failed) return false;
            if (!Json::IsObject(&g->Result)) g->Result = Object();
            Set(&g->Result, S("settled"), Json::MakeBool(waited == Waited::Done));
            Set(&g->Result, S("frames"), Json::MakeNumber(frames));
            if (waited == Waited::TimedOut) Set(&g->Result, S("reasons"), Busy(busy));
            return true;
        }

        // Without a target, the snapshot. With one, the elements it matches, any number of them, and
        // their logical descendants down to --depth levels.
        void QueryCommand(const Command& c)
        {
            const Json::Value* fields = Json::IsNull(&c.Fields) ? nullptr : &c.Fields;
            if (!Target(c))
            {
                g->Result = View(c.Depth, fields);
                return;
            }
            g->Result = Json::MakeArray(&g->Arena, 4);
            const auto* elements = Elements();
            for (u32 i = 0; i < elements->ArrayValue.Count; ++i)
            {
                const auto* element = &elements->ArrayValue.Items[i];
                if (MatchesWithin(element, &c.Target, c.Depth)) Json::ArrayPush(&g->Arena, &g->Result, fields ? Project(element, *fields) : *element);
            }
        }

        void ClickCommand(const Command& c)
        {
            if (Click(&c.Target, c.Button, c.Count, c.Modifiers, c.HasAimOffset ? &c.AimOffset : nullptr)) Settle(c);
        }

        void HoverCommand(const Command& c)
        {
            if (Hover(&c.Target, c.HasAimOffset ? &c.AimOffset : nullptr)) Settle(c);
        }

        void DragCommand(const Command& c)
        {
            const bool to = !Json::IsNull(&c.Destination);
            if (Drag(&c.Target, to ? &c.Destination : nullptr, c.Offset, c.Modifiers, c.HasAimOffset ? &c.AimOffset : nullptr)) Settle(c);
        }

        void TypeCommand(const Command& c)
        {
            if (Type(Target(c), c.Text)) Settle(c);
        }

        void KeyCommand(const Command& c)
        {
            if (Key(c.Key, c.Modifiers)) Settle(c);
        }

        void ScrollCommand(const Command& c)
        {
            if (Scroll(&c.Target, c.ScrollX, c.ScrollY)) Settle(c);
        }

        void PointerCommand(const Command& c)
        {
            const bool move = c.Action == PointerAction::Move;
            if (PointerAt(c.Point.X, c.Point.Y, move ? nullptr : &c.Button, c.Action == PointerAction::Down, c.Modifiers)) Settle(c);
        }

        void AssertCommand(const Command& c)
        {
            bool matches = false;
            if (!Condition(&c.Condition, &matches) || matches) return;
            const auto* path = Field(&c.Condition, S("property"));
            u32 count = 0;
            const auto* target = Find(&c.Target, &count);
            if (!target)
            {
                // A property can't be read from a missing element; an existence check names what it may have meant.
                if (path)
                {
                    Resolve(&c.Target);
                    return;
                }
                Suggest(&c.Target);
                Fail(S("assertion_failed"));
                return;
            }
            Fail(S("assertion_failed"));
            if (!path) return;
            const auto* actual = Property(target, path);
            Detail(S("actual"), Copy(actual));
            Detail(S("operator"), *Field(&c.Condition, S("operator")));
            Detail(S("expected"), *Field(&c.Condition, String(actual) ? S("text") : S("value")));
        }

        // Steps a fixed number of frames with --frames; otherwise until a condition holds, or the app is idle.
        void WaitCommand(const Command& c)
        {
            u32 frames = 0;
            if (c.Frames)
            {
                while (frames < c.Frames && Step(c.DeltaUs)) ++frames;
                if (frames < c.Frames) return;
            }
            else if (!Wait(Target(c) ? &c.Condition : nullptr, c.MaxFrames, c.TimeoutMs, &frames)) return;
            g->Result = Object();
            Set(&g->Result, S("frames"), Json::MakeNumber(frames));
        }

        void ResizeCommand(const Command& c)
        {
            if (!Resize(c.Size) || !Settle(c)) return;
            if (!Json::IsObject(&g->Result)) g->Result = Object();
            Set(&g->Result, S("width"), Json::MakeNumber(Number(Root(), S("width"))));
            Set(&g->Result, S("height"), Json::MakeNumber(Number(Root(), S("height"))));
        }

        // Where an image goes: out, or a new numbered file in the image directory.
        bool ImagePath(const SChar* out, const SChar* prefix, SChar* path)
        {
            if (out)
            {
                if (SStr_Length(out) >= c_maxPath) return FailFatal(S("invalid_arguments"));
                SStr_Copy(path, c_maxPath, out);
                return true;
            }
            if (!g->HasImageDirectory)
            {
                Detail(S("message"), Text(S("This engine has no image directory; give --out PATH.")));
                return FailFatal(S("invalid_arguments"));
            }
            if (!FileSystem::MakeDirectory(g->ImageDirectory)) return Fail(S("screenshot_failed"));
            SChar name[48];
            for (u32 n = 1;; ++n)
            {
                SStr_Format(name, S("%s-%u.png"), prefix, n);
                if (!FileSystem::JoinPath(g->ImageDirectory, name, path, c_maxPath)) return Fail(S("screenshot_failed"));
                if (!FileSystem::Exists(path)) return true;
            }
        }

        // ink --at: the colour of the pixel at a logical position in the last completed frame.
        void InkAt(const Command& c)
        {
            // The physical pixel under the centre of the logical one.
            const f64 scale = Number(Root(), S("scale"));
            const i32 x = (i32)floor((c.Point.X + 0.5) * scale), y = (i32)floor((c.Point.Y + 0.5) * scale);
            Rect32 region = { x, y, x + 1, y + 1 };
            Renderer::FramePixels frame;
            if (!Capture(&region, &frame)) return;
            g->Result = Object();
            Set(&g->Result, S("x"), Json::MakeNumber(c.Point.X));
            Set(&g->Result, S("y"), Json::MakeNumber(c.Point.Y));
            Set(&g->Result, S("color"), ColorText(frame.Pixels));
        }

        // The bounds of what is drawn within a target's content box, or the frame, against its
        // background: the colour most common along the region's edge.
        void InkCommand(const Command& c)
        {
            if (c.HasPoint)
            {
                InkAt(c);
                return;
            }
            Rect32 region;
            Renderer::FramePixels frame;
            if (!Region(Target(c), S("content"), &region) || !Capture(&region, &frame)) return;
            const u32 edgeCount = frame.Width > 2 && frame.Height > 2 ? 2 * (frame.Width + frame.Height) - 4 : frame.Width * frame.Height;
            auto* edge = (u32*)SArena_Alloc(&g->PixelArena, (size_t)edgeCount * sizeof(u32), alignof(u32));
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
            g->Result = Object();
            Set(&g->Result, S("bounds"), LogicalBounds(bounds));
            Set(&g->Result, S("background"), ColorText((const byte*)&background));
            Set(&g->Result, S("scale"), Json::MakeNumber(Number(Root(), S("scale"))));
        }

        // screenshot --reference: compares the last completed frame, or a target's border box within
        // it, with a reference PNG, and writes an image of the differences.
        void CompareScreenshot(const Command& c)
        {
            Rect32 region;
            Renderer::FramePixels frame;
            SChar diffPath[c_maxPath];
            if (!Region(Target(c), S("border"), &region) || !ImagePath(c.Out, S("diff"), diffPath) || !Capture(&region, &frame)) return;
            byte* encoded = nullptr;
            u64 size = 0;
            Image::Pixels expected;
            if (!FileSystem::ReadEntireFile(c.Reference, &g->PixelArena, &encoded, &size, 256u << 20))
            {
                Fail(S("reference_unreadable"));
                return;
            }
            if (!Image::DecodePixels(&g->PixelArena, encoded, (u32)size, &expected))
            {
                Fail(S("reference_invalid"));
                return;
            }
            // A reference the region's size is the region itself; any other is taken to be the whole frame.
            const bool cropped = expected.Width == frame.Width && expected.Height == frame.Height;
            const i64 x = c.HasOrigin ? c.Origin.X : cropped ? 0 : region.Left;
            const i64 y = c.HasOrigin ? c.Origin.Y : cropped ? 0 : region.Top;
            if ((u64)x + frame.Width > expected.Width || (u64)y + frame.Height > expected.Height)
            {
                Fail(S("size_mismatch"));
                return;
            }
            Renderer::FramePixels diff = { frame.Width, frame.Height, frame.Width * 4, nullptr };
            diff.Pixels = (byte*)SArena_Alloc(&g->PixelArena, (size_t)diff.Stride * diff.Height, 16);
            Rect32 bounds = {};
            u32 different = 0;
            for (u32 row = 0; row < frame.Height; ++row)
                for (u32 column = 0; column < frame.Width; ++column)
                {
                    const byte* actual = PixelAt(frame, column, row);
                    const byte* wanted = expected.Data + (size_t)(y + row) * expected.Stride + (size_t)(x + column) * 4;
                    byte* out = diff.Pixels + (size_t)row * diff.Stride + column * 4;
                    if (Similar(actual, wanted, (i32)c.Tolerance))
                    {
                        // Matching pixels are a faint grey copy of the frame, so differences stand out in place.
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
            g->Result = Object();
            Set(&g->Result, S("differentPixels"), Json::MakeNumber(different));
            Set(&g->Result, S("totalPixels"), Json::MakeNumber(total));
            Set(&g->Result, S("ratio"), Json::MakeNumber(total ? different / total : 0));
            Set(&g->Result, S("bounds"), LogicalBounds(bounds));
            if (different) Set(&g->Result, S("diffPath"), Text(diffPath));
            Set(&g->Result, S("scale"), Json::MakeNumber(Number(Root(), S("scale"))));
        }

        // Writes the last completed frame, or the target's border box within it, to a PNG.
        void ScreenshotCommand(const Command& c)
        {
            if (c.Reference)
            {
                CompareScreenshot(c);
                return;
            }
            Rect32 region;
            Renderer::FramePixels frame;
            SChar path[c_maxPath];
            if (!Region(Target(c), S("border"), &region) || !ImagePath(c.Out, S("screenshot"), path) || !Capture(&region, &frame)) return;
            if (!WritePng(frame, path))
            {
                Fail(S("screenshot_failed"));
                return;
            }
            g->Result = Object();
            Set(&g->Result, S("path"), Text(path));
            Set(&g->Result, S("width"), Json::MakeNumber(frame.Width));
            Set(&g->Result, S("height"), Json::MakeNumber(frame.Height));
            Set(&g->Result, S("scale"), Json::MakeNumber(Number(Root(), S("scale"))));
        }

        // ── Perf ─────────────────────────────────────────────────────────

        static_assert(PerfElementCounterCount == (u32)Perf::ElementCounter::Count);

        Json::Value Amount(u64 value) { return Json::MakeNumber((f64)value); }
        Json::Value Milliseconds(f64 value) { return Json::MakeNumber(round(value * 1000.0) / 1000.0); }

        // The snapshot's elements, indexed by their id value, with each one's logical parent.
        struct IndexedElements
        {
            const Json::Value* Items = nullptr;
            u32 Count = 0;
            u64* Keys = nullptr;
            // Each element's logical parent's index, or UINT32_MAX.
            u32* Parents = nullptr;
            // Index + 1 of the element in each slot, or 0.
            u32* Slots = nullptr;
            u32 Mask = 0;
        };

        // The value of an elementId, 0 if it isn't one.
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

        u32 Slot(u64 key, u32 mask) { return (u32)((key * 0x9E3779B97F4A7C15ULL) >> 40) & mask; }

        u32 IndexOf(const IndexedElements& elements, u64 key)
        {
            if (!key) return UINT32_MAX;
            for (u32 slot = Slot(key, elements.Mask);; slot = (slot + 1) & elements.Mask)
            {
                const u32 entry = elements.Slots[slot];
                if (!entry) return UINT32_MAX;
                if (elements.Keys[entry - 1] == key) return entry - 1;
            }
        }

        IndexedElements IndexElements()
        {
            IndexedElements result;
            const auto* elements = Elements();
            result.Items = elements->ArrayValue.Items;
            result.Count = elements->ArrayValue.Count;
            u32 capacity = 16;
            while (capacity < result.Count * 2) capacity <<= 1;
            result.Mask = capacity - 1;
            result.Keys = (u64*)SArena_Alloc(&g->Arena, sizeof(u64) * (result.Count + 1), alignof(u64));
            result.Parents = (u32*)SArena_Alloc(&g->Arena, sizeof(u32) * (result.Count + 1), alignof(u32));
            result.Slots = (u32*)SArena_Alloc(&g->Arena, sizeof(u32) * capacity, alignof(u32));
            memset(result.Slots, 0, sizeof(u32) * capacity);
            for (u32 i = 0; i < result.Count; ++i)
            {
                const u64 key = IdentityValue(Field(&result.Items[i], S("elementId")));
                result.Keys[i] = key;
                if (!key || IndexOf(result, key) != UINT32_MAX) continue;
                u32 slot = Slot(key, result.Mask);
                while (result.Slots[slot]) slot = (slot + 1) & result.Mask;
                result.Slots[slot] = i + 1;
            }
            for (u32 i = 0; i < result.Count; ++i) result.Parents[i] = IndexOf(result, IdentityValue(Field(&result.Items[i], S("parent"))));
            return result;
        }

        // For each element, whether it is the target or one of its logical descendants.
        const bool* Subtree(const IndexedElements& elements, u32 target)
        {
            enum : u8
            {
                Unknown,
                Inside,
                Outside
            };
            u8* state = (u8*)SArena_Alloc(&g->Arena, elements.Count + 1, 1);
            memset(state, Unknown, elements.Count + 1);
            u32* chain = (u32*)SArena_Alloc(&g->Arena, sizeof(u32) * (elements.Count + 1), alignof(u32));
            state[target] = Inside;
            for (u32 i = 0; i < elements.Count; ++i)
            {
                u32 length = 0, at = i;
                while (at != UINT32_MAX && state[at] == Unknown && length < elements.Count)
                {
                    chain[length++] = at;
                    at = elements.Parents[at];
                }
                const u8 found = at != UINT32_MAX && state[at] == Inside ? Inside : Outside;
                while (length) state[chain[--length]] = found;
            }
            bool* inside = (bool*)SArena_Alloc(&g->Arena, elements.Count + 1, 1);
            for (u32 i = 0; i < elements.Count; ++i) inside[i] = state[i] == Inside;
            return inside;
        }

        // Counts kept for each element, added to the groups a report has them under, as elements.built
        // goes under elements. Zero counts are left out unless zeros.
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

        // The elements that did the most of one kind of work, most first: within a subtree, or among
        // every element counted, including those gone since.
        Json::Value Busiest(const IndexedElements& elements, const bool* subtree, u32 by, u32 top)
        {
            auto result = Json::MakeArray(&g->Arena, top);
            if (!top) return result;
            const auto** best = (const Perf::ElementCounts**)SArena_Alloc(&g->Arena, sizeof(void*) * top, alignof(void*));
            u32 found = 0;
            auto before = [by](const Perf::ElementCounts* a, const Perf::ElementCounts* b)
            {
                if (a->Counts[by] != b->Counts[by]) return a->Counts[by] > b->Counts[by];
                const i32 order = SStr_Compare(a->Id ? a->Id : S(""), b->Id ? b->Id : S(""));
                return order ? order < 0 : a->Key < b->Key;
            };
            auto consider = [&](const Perf::ElementCounts* counts)
            {
                if (!counts || !counts->Counts[by]) return;
                u32 at = found;
                while (at > 0 && before(counts, best[at - 1])) --at;
                if (at >= top) return;
                for (u32 j = min(found, top - 1); j > at; --j) best[j] = best[j - 1];
                best[at] = counts;
                found = min(found + 1, top);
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
                const u32 index = IndexOf(elements, counts.Key);
                Json::Value entry;
                if (index != UINT32_MAX) entry = Describe(&elements.Items[index]);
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
                Json::ArrayPush(&g->Arena, &result, entry);
            }
            return result;
        }

        // Every count since the last reset.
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
            Set(&requested, S("layout"), count(Counter::RequestedLayout));
            Set(&requested, S("window"), count(Counter::RequestedWindow));
            Set(&report, S("requested"), requested);

            auto built = Object();
            Set(&built, S("live"), Amount(elements.Count));
            Set(&built, S("built"), count(Counter::ElementsBuilt));
            Set(&built, S("created"), count(Counter::ElementsCreated));
            Set(&built, S("retired"), count(Counter::ElementsRetired));
            Set(&report, S("elements"), built);

            auto layout = Object();
            Set(&layout, S("computed"), count(Counter::LayoutComputed));
            Set(&layout, S("cached"), count(Counter::LayoutCached));
            Set(&report, S("layout"), layout);

            auto text = Object();
            Set(&text, S("requests"), count(Counter::TextRequests));
            Set(&text, S("shaped"), count(Counter::TextShaped));
            Set(&text, S("cacheResets"), count(Counter::TextCacheResets));
            Set(&report, S("text"), text);

            auto glyphs = Object();
            Set(&glyphs, S("rasterized"), count(Counter::GlyphsRasterized));
            Set(&report, S("glyphs"), glyphs);

            auto draw = Object();
            Set(&draw, S("calls"), count(Counter::DrawCalls));
            Set(&draw, S("instances"), count(Counter::DrawInstances));
            Set(&draw, S("pathTriangles"), count(Counter::DrawPathTriangles));
            Set(&report, S("draw"), draw);

            auto memory = Object();
            const u64 committed = Perf::GetCommitted();
            Set(&memory, S("frameArenaPeak"), Amount(Perf::GetFrameArenaPeak()));
            Set(&memory, S("arenaCommitted"), Amount(committed));
            Set(&memory, S("arenaCommittedChange"), Json::MakeNumber((f64)(i64)(committed - Perf::GetCommittedAtReset())));
            Set(&report, S("memory"), memory);

            if (Perf::GetElements().Truncated) Set(&report, S("truncated"), Json::MakeBool(true));
            return report;
        }

        // The counts of the elements now in a target's subtree.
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

        // Frame times, to read rather than assert: the median, 95th percentile, slowest and mean of each.
        Json::Value PerfTimings()
        {
            constexpr u32 c_capacity = 4096;
            auto* samples = (Perf::FrameTiming*)SArena_Alloc(&g->Arena, sizeof(Perf::FrameTiming) * c_capacity, alignof(Perf::FrameTiming));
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
            auto* values = (f32*)SArena_Alloc(&g->Arena, sizeof(f32) * (count + 1), alignof(f32));
            for (const Phase& phase : c_phases)
            {
                // The GPU's time arrives some frames late, so a frame without one yet is left out.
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

        // Fails with unknown_property: the counter named parts[0..count) is not in the report, whose
        // level at holds either no parts[at] or, at count, no number.
        void UnknownCount(const SChar** parts, u32 count, u32 at, const Json::Value* level, const Json::Value& property)
        {
            Detail(S("property"), property);
            const SChar* name = at < count ? parts[at] : nullptr;
            auto available = Json::MakeArray(&g->Arena, 8);
            Json::Value suggestion = Json::MakeNull();
            u32 nearestDistance = UINT32_MAX;
            for (u32 i = 0; Json::IsObject(level) && i < level->ObjectValue.Count; ++i)
            {
                const SChar* key = level->ObjectValue.Members[i].Key;
                if (Is(key, S("target")) || Is(key, S("truncated"))) continue;
                parts[at] = key;
                const Json::Value path = Join(parts, at + 1, u'.');
                Json::ArrayPush(&g->Arena, &available, path);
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
            const auto* names = Field(&c.Condition, S("property"));
            const u32 count = names->ArrayValue.Count;
            // One more, for UnknownCount to name what the last level has.
            auto** parts = (const SChar**)SArena_Alloc(&g->Arena, sizeof(SChar*) * (count + 1), alignof(SChar*));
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
            if (Holds(actual, &c.Condition))
            {
                g->Result = Object();
                Set(&g->Result, S("property"), property);
                Set(&g->Result, S("actual"), *actual);
                return;
            }
            Fail(S("assertion_failed"));
            Detail(S("property"), property);
            Detail(S("actual"), *actual);
            Detail(S("operator"), *Field(&c.Condition, S("operator")));
            Detail(S("expected"), *Field(&c.Condition, S("value")));
            // A count kept for each element as well says where to start looking.
            if (const u32 counter = FindPerfElementCounter(*names); counter < PerfElementCounterCount)
            {
                const Json::Value busiest = Busiest(elements, subtree, counter, 5);
                if (busiest.ArrayValue.Count) Detail(S("busiest"), busiest);
            }
        }

        // A report of the work counted since the last reset, an assertion on one of its counts, or a reset.
        void PerfCommand(const Command& c)
        {
            if (c.Reset)
            {
                const u64 frames = Perf::Get(Perf::Counter::Frames);
                Perf::Reset();
                g->Result = Object();
                Set(&g->Result, S("reset"), Json::MakeBool(true));
                Set(&g->Result, S("frames"), Amount(frames));
                return;
            }
            const IndexedElements elements = IndexElements();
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
            if (Json::IsObject(&c.Condition))
            {
                PerfAssert(c, report, elements, subtree);
                return;
            }
            if (c.Top) Set(&report, S("busiest"), Busiest(elements, subtree, c.By, c.Top));
            if (!subtree) Set(&report, S("timings"), PerfTimings());
            g->Result = report;
        }

        // Leaves the engine's memory out of the app's, or, as the engine goes, puts it back.
        void ExcludeArenas(Engine* engine, bool exclude)
        {
            for (const SArena* arena : { &engine->Permanent, &engine->Arena, &engine->LineArena, &engine->SnapshotArena, &engine->PixelArena })
            {
                if (exclude) Perf::ExcludeArena(arena);
                else Perf::IncludeArena(arena);
            }
        }

        void RunCommand(const Command& c)
        {
            if (Closed())
            {
                FailFatal(S("app_closed"));
                return;
            }
            if (c.HasFrame && c.Frame != g->Frame)
            {
                Fail(S("stale_frame"));
                return;
            }
            switch (c.Verb)
            {
            case Verb::Resize: ResizeCommand(c); break;
            case Verb::Query: QueryCommand(c); break;
            case Verb::Screenshot: ScreenshotCommand(c); break;
            case Verb::Ink: InkCommand(c); break;
            case Verb::Click: ClickCommand(c); break;
            case Verb::Hover: HoverCommand(c); break;
            case Verb::Drag: DragCommand(c); break;
            case Verb::Type: TypeCommand(c); break;
            case Verb::Key: KeyCommand(c); break;
            case Verb::Scroll: ScrollCommand(c); break;
            case Verb::Pointer: PointerCommand(c); break;
            case Verb::Wait: WaitCommand(c); break;
            case Verb::Assert: AssertCommand(c); break;
            case Verb::Perf: PerfCommand(c); break;
            }
        }

        Json::Value MakeReply()
        {
            auto reply = Object();
            Set(&reply, S("ok"), Json::MakeBool(!g->Error));
            if (g->Frame) Set(&reply, S("frame"), Json::MakeNumber(g->Frame));
            if (g->Error)
            {
                auto error = Object();
                Set(&error, S("code"), Text(g->Error));
                for (u32 i = 0; Json::IsObject(&g->Details) && i < g->Details.ObjectValue.Count; ++i)
                    Set(&error, g->Details.ObjectValue.Members[i].Key, g->Details.ObjectValue.Members[i].Value);
                Set(&reply, S("error"), error);
            }
            else Set(&reply, S("result"), g->Result);
            return reply;
        }
    }

    Engine* Create(const EngineDesc& desc)
    {
        S_FAIL_IF(!desc.Host, S("An automation engine drives a host"));
        SArena permanent = SArena_Make();
        Engine* engine = SArena_PushAndZeroStruct(&permanent, Engine);
        *engine = {};
        engine->Permanent = permanent;
        engine->Host = desc.Host;
        if (desc.ImageDirectory)
        {
            S_FAIL_IF(SStr_Length(desc.ImageDirectory) >= c_maxPath, S("The image directory path is too long"));
            SStr_Copy(engine->ImageDirectory, c_maxPath, desc.ImageDirectory);
            engine->HasImageDirectory = true;
        }
        engine->Arena = SArena_Make();
        engine->LineArena = SArena_Make();
        engine->SnapshotArena = SArena_Make();
        engine->PixelArena = SArena_Make();
        engine->EmptyRoot = Json::MakeObject(&engine->Permanent, 1);
        Json::ObjectSet(&engine->Permanent, &engine->EmptyRoot, S("elements"), Json::MakeArray(&engine->Permanent, 0));
        ExcludeArenas(engine, true);

        g = engine;
        // Count the app's work from here, on this thread, which steps the app.
        Perf::Enable(true);
        Perf::Reset();
        const Runtime::FrameOutput& output = Runtime::Offscreen::GetLastOutput(engine->Host);
        engine->Frame = output.Frame;
        if (!output.Frame && !output.ShutdownRequested && Step()) SettleWindow();
        g = nullptr;
        return engine;
    }

    void Destroy(Engine* engine)
    {
        ExcludeArenas(engine, false);
        SArena_Release(&engine->Arena);
        SArena_Release(&engine->LineArena);
        SArena_Release(&engine->SnapshotArena);
        SArena_Release(&engine->PixelArena);
        SArena permanent = engine->Permanent;
        SArena_Release(&permanent);
    }

    const Json::Value& Execute(Engine* engine, const SChar* const* words, u32 count)
    {
        g = engine;
        SArena_Reset(&engine->Arena);
        engine->Error = nullptr;
        engine->Fatal = false;
        engine->Details = Json::MakeNull();
        engine->Result = Json::MakeNull();
        // The host may have been stepped by its owner since the last command.
        engine->HasRoot = false;
        if (Runtime::Offscreen::GetLastOutput(engine->Host).Frame) engine->Frame = Runtime::Offscreen::GetLastOutput(engine->Host).Frame;

        Command command;
        Json::Value error;
        if (Parse(&engine->Arena, words, count, &command, &error)) RunCommand(command);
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
        SArena_Reset(&engine->LineArena);
        const SChar** words = nullptr;
        u32 count = 0;
        if (Split(&engine->LineArena, line, SStr_Length(line), &words, &count)) return Execute(engine, words, count);

        g = engine;
        SArena_Reset(&engine->Arena);
        engine->Error = nullptr;
        engine->Fatal = false;
        engine->Details = Json::MakeNull();
        Invalid(S("A quote is not closed."));
        engine->Reply = MakeReply();
        g = nullptr;
        return engine->Reply;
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
