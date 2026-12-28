#include "tests/ui/support.h"
#include "loopui/renderer/renderer_internal.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/ui/components/composites/pickers/color_picker.h"
#include "loopui/ui/components/primitives/text.h"

namespace UiTests
{
    u64 g_seed = 0x5EED;

    void Print(const Json::Value& value)
    {
        const SArenaTemp arena = SArena_BeginScratch();
        u32 length = 0;
        const char* text = Json::ToUtf8(arena.Arena, value, &length, false);
        printf("%.*s", (int)length, text);
        SArena_EndScratch(arena);
    }

    const Json::Value& Do(Automation::Engine* engine, const SChar* line, int sourceLine)
    {
        ++LoopTest::g_checks;
        const Json::Value& reply = Automation::Run(engine, line);
        if (!Automation::Succeeded(reply))
        {
            ++LoopTest::g_failures;
            printf("  FAIL %s, line %d: ", LoopTest::g_currentCase, sourceLine);
            Print(reply);
        }
        return reply;
    }

    const Json::Value& Fails(Automation::Engine* engine, const SChar* line, const SChar* code, int sourceLine)
    {
        ++LoopTest::g_checks;
        const Json::Value& reply = Automation::Run(engine, line);
        const SChar* actual = Automation::ErrorCode(reply);
        if (actual && !SStr_Compare(actual, code)) return reply;
        ++LoopTest::g_failures;
        printf("  FAIL %s, line %d: expected an error; got ", LoopTest::g_currentCase, sourceLine);
        Print(reply);
        return reply;
    }

    const Json::Value* SingleResult(const Json::Value& reply)
    {
        const auto* result = Automation::Result(reply);
        return Json::IsArray(result) && result->ArrayValue.Count == 1 ? &result->ArrayValue.Items[0] : nullptr;
    }

    u32 QueryCount(Automation::Engine* engine, const SChar* line)
    {
        const Json::Value* result = Automation::Result(Automation::Run(engine, line));
        return result && Json::IsArray(result) ? result->ArrayValue.Count : 0;
    }

    Session* OpenApp(const Host::Config& app, Logical::Size size, bool reducedMotion, const SChar* dataDirectory, const SChar* imageDirectory)
    {
        auto* session = new Session();
        session->App = app;
        Host::OffscreenDesc desc = {};
        desc.Size = size;
        desc.ReducedMotion = reducedMotion;
        session->Host = Host::CreateOffscreen(desc);
        session->Engine = Automation::Create({ .Host = session->Host, .ImageDirectory = imageDirectory, .DataDirectory = dataDirectory, .Offline = true, .App = &session->App });
        return session;
    }

    Session* OpenAttachedApp(const Host::Config& app, const SChar* dataDirectory, const SChar* imageDirectory,
        void (*onFrame)(void*), void* user)
    {
        auto* session = new Session();
        session->App = app;
        session->Host = Host::CreateOffscreen({ .App = &session->App, .AppDataDirectory = dataDirectory, .ReducedMotion = true });
        session->Driver.ExpiresUs = UINT64_MAX;
        session->Engine = Automation::Create({ .Host = session->Host, .ImageDirectory = imageDirectory,
            .OnFrame = onFrame, .OnFrameUser = user, .Driver = &session->Driver });
        return session;
    }

    void Close(Session* session)
    {
        Automation::Destroy(session->Engine);
        Host::Destroy(session->Host);
        delete session;
    }

    Input::KeyChord Primary(SChar c) { return Input::PrimaryChord(Input::Keys::Character(c)); }

    void ShowNumber(const SChar* id, u64 value)
    {
        SChar text[32];
        SStr_Format(text, S("%llu"), (unsigned long long)value);
        UI::Text(id, SString_FromCStr(UI::GetArena(), text));
    }

    bool IsText(const Json::Value* value, const SChar* text) { return value && Json::IsString(value) && !SStr_Compare(Json::AsString(value), text); }

    const Json::Value* ErrorDetail(const Json::Value& reply, const SChar* key)
    {
        const Json::Value* error = Json::Get(&reply, S("error"));
        return error && Json::IsObject(error) ? Json::Get(error, key) : nullptr;
    }

    bool Contains(const SChar* text, const SChar* part)
    {
        const u32 length = SStr_Length(part);
        for (; *text; ++text)
        {
            u32 i = 0;
            while (i < length && text[i] == part[i]) ++i;
            if (i == length) return true;
        }
        return false;
    }

    u64 QueryNumber(Automation::Engine* engine, const SChar* line, std::initializer_list<const SChar*> path)
    {
        const auto* value = SingleResult(Automation::Run(engine, line));
        if (!value) return UINT64_MAX;
        for (const SChar* key : path) value = Json::Get(value, key);
        return Json::AsUInt(value);
    }

    u64 QueryBorderDim(Automation::Engine* engine, const SChar* selector, const SChar* dim)
    {
        SChar cmd[128];
        SStr_Format(cmd, S("query %s --fields geometry.border"), selector);
        return QueryNumber(engine, cmd, { S("geometry"), S("border"), dim });
    }

    Physical::Rect ShownRect(UI::ElementID id)
    {
        const UI::Element* element = UI::GetElement(id);
        if (!element) return {};
        const i32 scrolled = element->Geometry.CumulativeScrollTransform.Y;
        const Physical::Rect box = element->Geometry.BorderRect;
        return { box.Left, box.Top - scrolled, box.Right, box.Bottom - scrolled };
    }

    Physical::Rect QueryBorderBox(Automation::Engine* engine, const SChar* selector)
    {
        const auto box = QueryBox(engine, selector);
        return { box.X, box.Y, box.X + box.Width, box.Y + box.Height };
    }

    Color JsonColor(const Json::Value* value)
    {
        const auto* hex = Json::AsString(value);
        Color color = {};
        CHECK(UI::ColorPicker::ParseColorHex(hex, SStr_Length(hex), &color));
        return color;
    }

    Color InkAt(Automation::Engine* engine, i32 x, i32 y)
    {
        SChar cmd[64];
        SStr_Format(cmd, S("ink --at %g,%g"), UI::ToLogical((f32)x), UI::ToLogical((f32)y));
        return JsonColor(Json::Get(Automation::Result(Do(engine, cmd, __LINE__)), S("color")));
    }

    BoxGeometry QueryBox(Automation::Engine* engine, const SChar* selector)
    {
        SChar line[160];
        SStr_Format(line, S("query %s --fields geometry.border,style.borderRadius"), selector);
        const auto* element = SingleResult(Do(engine, line, __LINE__));
        const auto* border = Json::Get(Json::Get(element, S("geometry")), S("border"));
        if (!CHECK(border)) return {};
        auto dim = [&](const SChar* key) { return (i32)RoundToPixel(UI::ToPhysical((f32)Json::AsNumber(Json::Get(border, key)))); };
        const f32 radius = UI::ToPhysical((f32)Json::AsNumber(Json::Get(Json::Get(element, S("style")), S("borderRadius")), -1));
        return { dim(S("x")), dim(S("y")), dim(S("width")), dim(S("height")), (i32)RoundToPixel(radius) };
    }

    void Pointer(Automation::Engine* engine, const SChar* action, Physical::Point at, const SChar* button)
    {
        const Logical::Point point = UI::ToLogical(at);
        SChar line[96];
        if (!SStr_Compare(action, S("move"))) SStr_Format(line, S("pointer move %g,%g"), point.X, point.Y);
        else SStr_Format(line, S("pointer %s %g,%g --button %s"), action, point.X, point.Y, button);
        Do(engine, line, __LINE__);
    }

    bool FrameBoxesEqual(Automation::Engine* engine, const Image::Pixels& frame, const SChar* aId, const SChar* bId)
    {
        const u64 ax = QueryBorderDim(engine, aId, S("x")), ay = QueryBorderDim(engine, aId, S("y"));
        const u64 aw = QueryBorderDim(engine, aId, S("width")), ah = QueryBorderDim(engine, aId, S("height"));
        const u64 bx = QueryBorderDim(engine, bId, S("x")), by = QueryBorderDim(engine, bId, S("y"));
        const u64 bw = QueryBorderDim(engine, bId, S("width")), bh = QueryBorderDim(engine, bId, S("height"));
        if (aw != bw || ah != bh) return false;
        for (u64 dy = 0; dy < ah; ++dy)
        {
            const byte* ra = frame.Data + (ay + dy) * frame.Stride + ax * 4;
            const byte* rb = frame.Data + (by + dy) * frame.Stride + bx * 4;
            if (memcmp(ra, rb, (size_t)aw * 4) != 0) return false;
        }
        return true;
    }

    bool RenderedBoxesEqual(Session* app, const SChar* aId, const SChar* bId)
    {
        const SArenaTemp pixels = SArena_BeginScratch();
        const Image::Pixels frame = Host::ReadFrame(app->Host, { 0, 0, 1 << 30, 1 << 30 }, pixels.Arena);
        const bool equal = FrameBoxesEqual(app->Engine, frame, aId, bId);
        SArena_EndScratch(pixels);
        return equal;
    }

    void DragBurst(Session* app, const SChar* id, i32 dx, i32 dy, bool returnToOrigin)
    {
        auto* queue = Host::GetEvents(app->Host);
        const i32 x = (i32)(QueryBorderDim(app->Engine, id, S("x")) + QueryBorderDim(app->Engine, id, S("width")) / 2);
        const i32 y = (i32)(QueryBorderDim(app->Engine, id, S("y")) + QueryBorderDim(app->Engine, id, S("height")) / 2);
        EventQueue::Sink(queue).PointerMove(x, y);
        EventQueue::Sink(queue).PointerButton(Input::PointerButton::Left, true, 0);
        EventQueue::Sink(queue).PointerMove(x + dx, y + dy);
        if (returnToOrigin) EventQueue::Sink(queue).PointerMove(x, y);
        EventQueue::Sink(queue).PointerButton(Input::PointerButton::Left, false, 0);
        DO(app->Engine, "step 1");
    }
}
