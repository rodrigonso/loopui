#include "tests/ui/support.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    struct TouchpadGestureApp
    {
        static inline UI::TextEditor::State* Editor = nullptr;
        static inline u32 MagnifyCount = 0;
        static inline f32 MagnifyTotal = 0.0f;
        static inline Input::GesturePhase LastMagnifyPhase = Input::GesturePhase::None;
        static inline bool SawPreciseScroll = false;
        static inline bool SawLineScroll = false;
        static inline bool SawMomentum = false;
        static inline f32 CanvasScrollX = 0.0f;
        static inline f32 CanvasScrollY = 0.0f;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Editor = UI::TextEditor::MakeState(4096);
            SChar text[512] = {};
            u32 len = 0;
            for (u32 i = 0; i < 40; ++i)
                len += SStr_Format(text + len, (u32)(sizeof(text) / sizeof(text[0])) - len, i + 1 < 40 ? S("row %u\n") : S("row %u"), i);
            UI::TextEditor::SetText(Editor, text, len);
            MagnifyCount = 0;
            MagnifyTotal = 0.0f;
            LastMagnifyPhase = Input::GesturePhase::None;
            SawPreciseScroll = false;
            SawLineScroll = false;
            SawMomentum = false;
            CanvasScrollX = 0.0f;
            CanvasScrollY = 0.0f;
        }

        static void Shutdown() { UI::TextEditor::ReleaseState(Editor); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Gap(UI::Sp(8)));
            {
                UI::BeginContainer(S("outer"),
                    UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(220)).Column().Gap(UI::Sp(6)).Overflow(UI::Overflow::Auto));
                for (u32 i = 0; i < 3; ++i) UI::Text(UI::KeyedID(S("top"), i), SString_Literal(frame, S("Top")));
                UI::BeginContainer(S("inner"),
                    UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(100)).FlexShrink(0).Column().Overflow(UI::Overflow::Auto));
                UI::BeginContainer(S("inner_sheet"), UI::ElementOptions{}.Width(UI::SizePixels(400)).Height(UI::SizePixels(260)).FlexShrink(0));
                UI::EndContainer();
                UI::EndContainer();
                for (u32 i = 0; i < 16; ++i) UI::Text(UI::KeyedID(S("bot"), i), SString_Literal(frame, S("Bot")));
                UI::EndContainer();

                UI::Element& canvas = UI::MakeElement(S("canvas"),
                    UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(220)).Overflow(UI::Overflow::Scroll).HideScrollbar());
                UI::ReportScrollEnds(&canvas, false, false, false, false);
                UI::Event* evt = nullptr;
                while (UI::NextEvent(&evt))
                {
                    if (evt->TargetID != canvas.ID) continue;
                    if (evt->Kind == UI::EventKind::Scroll)
                    {
                        CanvasScrollX += evt->ScrollDeltaX;
                        CanvasScrollY += evt->ScrollDeltaY;
                        if (evt->IsPreciseScroll()) SawPreciseScroll = true;
                        else SawLineScroll = true;
                        if (evt->IsMomentum()) SawMomentum = true;
                        UI::ConsumeEvent(evt);
                    }
                    else if (evt->Kind == UI::EventKind::Magnify)
                    {
                        ++MagnifyCount;
                        MagnifyTotal += evt->MagnifyDelta;
                        LastMagnifyPhase = evt->GesturePhase;
                        UI::ConsumeEvent(evt);
                    }
                }

                UI::TextEditor::Build(S("editor"), Editor,
                    UI::TextEditor::Options{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(220)).RowSnap());
            }
            UI::EndContainer();
        }
    };

    void Automation_LiveGestures_ReportDeltasAndSingleScrollIntoView()
    {
        using Kind = Host::AutomationActionKind;
        using App = AutomationActionsApp<TouchpadGestureApp>;
        App::Count = 0;
        auto* app = OpenAttachedFor<App>();
        const auto& last = App::Last;
        DO(app->Engine, "scroll canvas --by 0,3 --unit line");
        CHECK(last.Kind == Kind::Scroll && last.Scroll.Y == 3 && last.Scroll.Unit == Input::ScrollUnit::Line);
        const auto canvas = last.Target;
        DO(app->Engine, "magnify canvas --delta 0.25 --phase changed");
        CHECK(last.Kind == Kind::Magnify && last.Target == canvas && last.Magnify.Delta == 0.25f && last.Magnify.Phase == Input::GesturePhase::Changed);
        const auto* result = Automation::Result(DO(app->Engine, "scroll --into-view bot:15"));
        CHECK(Json::AsBool(Json::Get(result, S("scrolled"))));
        CHECK(last.Kind == Kind::ScrollIntoView && last.Target != canvas && App::Count == 3);
        Close(app);
    }

    void Touchpad_GesturePhases_LatchScrollAndDeliverMagnification()
    {
        Session* app = OpenFor<TouchpadGestureApp>({ 700, 320 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");
        auto ScrollPos = [&](const SChar* id, const SChar* axis)
        {
            SChar line[64];
            SStr_Format(line, S("query %s --fields scroll"), id);
            return QueryNumber(engine, line, { S("scroll"), axis });
        };

        DO(engine, "scroll inner --by 0,5000 --wait");
        const u64 innerBottom = ScrollPos(S("inner"), S("y"));
        CHECK(innerBottom > 0 && ScrollPos(S("outer"), S("y")) == 0);
        DO(engine, "scroll inner --by 60,60 --wait");
        CHECK(ScrollPos(S("inner"), S("x")) > 0 && ScrollPos(S("outer"), S("y")) == 0);

        DO(engine, "scroll inner --by 0,-5000 --wait");
        CHECK(ScrollPos(S("inner"), S("y")) == 0 && ScrollPos(S("outer"), S("y")) == 0);
        DO(engine, "scroll inner --phase began --by 0,0");
        DO(engine, "scroll inner --phase changed --by 0,40");
        DO(engine, "scroll inner --phase changed --by 0,5000");
        CHECK(ScrollPos(S("inner"), S("y")) == innerBottom && ScrollPos(S("outer"), S("y")) == 0);
        DO(engine, "scroll inner --phase ended --by 0,0");
        DO(engine, "scroll inner --phase momentum --by 0,120");
        CHECK(ScrollPos(S("outer"), S("y")) == 0);
        DO(engine, "scroll inner --phase ended --by 0,0");

        DO(engine, "scroll inner --phase began --by 0,120");
        DO(engine, "scroll inner --phase ended --by 0,0");
        CHECK(ScrollPos(S("outer"), S("y")) > 0);

        DO(engine, "scroll canvas --by 15,25 --unit pixel --phase began");
        DO(engine, "scroll canvas --by 0,10 --unit pixel --phase momentum");
        DO(engine, "scroll canvas --unit pixel --phase ended");
        DO(engine, "scroll canvas --by 0,3 --unit line");
        CHECK(TouchpadGestureApp::SawPreciseScroll && TouchpadGestureApp::SawLineScroll && TouchpadGestureApp::SawMomentum);
        CHECK(TouchpadGestureApp::CanvasScrollX == 15.0f && TouchpadGestureApp::CanvasScrollY == 38.0f);

        DO(engine, "magnify canvas --delta 0 --phase began");
        DO(engine, "magnify canvas --delta 0.25 --phase changed");
        DO(engine, "magnify canvas --delta -0.1 --phase changed");
        DO(engine, "magnify canvas --delta 0 --phase ended");
        CHECK(TouchpadGestureApp::MagnifyCount == 4);
        CHECK(TouchpadGestureApp::MagnifyTotal > 0.14f && TouchpadGestureApp::MagnifyTotal < 0.16f);
        CHECK(TouchpadGestureApp::LastMagnifyPhase == Input::GesturePhase::Ended);

        DO(engine, "scroll editor --by 0,5 --unit pixel --wait");
        const UI::TextEditor::ViewportInfo pixelView = UI::TextEditor::Viewport(TouchpadGestureApp::Editor);
        CHECK(pixelView.FirstVisibleLine == 0 && pixelView.ScrollOffsetY > 0.0f && pixelView.ScrollOffsetY < pixelView.LineHeight);
        DO(engine, "scroll editor --by 0,1 --unit line --wait");
        const auto lineView = UI::TextEditor::Viewport(TouchpadGestureApp::Editor);
        CHECK(lineView.FirstVisibleLine > 0 && lineView.ScrollOffsetY == 0.0f);

        Close(app);
    }

    struct TouchGestureApp
    {
        static inline u32 RowClicks = 0;
        static inline bool RowHovered = false;
        static inline u32 ListMagnifyCount = 0;
        static inline f32 ListMagnifyTotal = 0.0f;
        static inline u32 CanvasPresses = 0;
        static inline u32 CanvasDragStarts = 0;
        static inline u32 CanvasScrollCount = 0;
        static inline u32 CanvasMagnifyCount = 0;
        static inline f32 CanvasMagnifyTotal = 0.0f;
        static inline bool CanvasHovered = false;

        static void Reset()
        {
            RowClicks = 0;
            RowHovered = false;
            ListMagnifyCount = 0;
            ListMagnifyTotal = 0.0f;
            CanvasPresses = 0;
            CanvasDragStarts = 0;
            CanvasScrollCount = 0;
            CanvasMagnifyCount = 0;
            CanvasMagnifyTotal = 0.0f;
            CanvasHovered = false;
        }

        static void Build()
        {
            RowHovered = false;
            CanvasHovered = false;
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Row().Width(UI::SizeFill()).Height(UI::SizeFill()));
            {
                UI::Element& list = UI::BeginContainer(S("list"), UI::ElementOptions{}
                                                                      .Column()
                                                                      .Width(UI::SizePixels(300))
                                                                      .Height(UI::SizePixels(300))
                                                                      .Overflow(UI::Overflow::Scroll));
                {
                    for (u32 i = 0; i < 30; i++)
                    {
                        UI::Element& row = UI::MakeElement(UI::KeyedID(S("row"), i), UI::ElementOptions{}
                                                                                         .Width(UI::SizeFill())
                                                                                         .Height(UI::SizePixels(50))
                                                                                         .Hoverable()
                                                                                         .Clickable());
                        UI::ElementResult rowRes = UI::ResultFromElement(&row);
                        if (rowRes.Activated()) RowClicks++;
                        if (rowRes.Hovering() || rowRes.MouseOver()) RowHovered = true;
                    }
                }
                UI::EndContainer();
                for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
                {
                    if (evt->Kind == UI::EventKind::Magnify && evt->TargetID == list.ID)
                    {
                        ListMagnifyCount++;
                        ListMagnifyTotal += evt->MagnifyDelta;
                        UI::ConsumeEvent(evt);
                    }
                }

                UI::Element& canvas = UI::MakeElement(S("canvas"), UI::ElementOptions{}
                                                                       .Width(UI::SizePixels(300))
                                                                       .Height(UI::SizePixels(300))
                                                                       .Overflow(UI::Overflow::Scroll)
                                                                       .HideScrollbar()
                                                                       .Clickable()
                                                                       .Draggable()
                                                                       .Hoverable()
                                                                       .TouchAction(UI::TouchAction::None));
                UI::ReportScrollEnds(&canvas, false, false, false, false);
                UI::ElementResult canvasRes = UI::ResultFromElement(&canvas);
                if (canvasRes.Flags & UI::LeftPressed) CanvasPresses++;
                if (canvasRes.DragStarted()) CanvasDragStarts++;
                if (canvasRes.ScrollX != 0.0f || canvasRes.ScrollY != 0.0f) CanvasScrollCount++;
                if (canvasRes.Hovering() || canvasRes.MouseOver()) CanvasHovered = true;
                for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
                {
                    if (evt->TargetID != canvas.ID) continue;
                    if (evt->Kind == UI::EventKind::Magnify)
                    {
                        if (evt->MagnifyDelta != 0.0f) { CanvasMagnifyCount++; CanvasMagnifyTotal += evt->MagnifyDelta; }
                        UI::ConsumeEvent(evt);
                    }
                }
            }
            UI::EndContainer();
        }
    };

    void Touch_TouchAction_RoutesTapPanPinchAndMomentum()
    {
        TouchGestureApp::Reset();
        Session* app = OpenFor<TouchGestureApp>({ 640, 320 }, false);
        Automation::Engine* engine = app->Engine;
        EventQueue::Queue* events = Host::GetEvents(app->Host);
        DO(engine, "wait --frames 2");

        auto ListScrollY = [&]()
        {
            return QueryNumber(engine, S("query list --fields scroll"), { S("scroll"), S("y") });
        };

        EventQueue::Sink(events).Touch(Input::EventKind::TouchDown, 1, 100, 25, 0);
        DO(engine, "wait --frames 1");
        EventQueue::Sink(events).Touch(Input::EventKind::TouchUp, 1, 102, 26, 0);
        DO(engine, "wait --frames 2");
        CHECK(TouchGestureApp::RowClicks == 1 && ListScrollY() == 0 && !TouchGestureApp::RowHovered);

        EventQueue::Sink(events).Touch(Input::EventKind::TouchDown, 2, 100, 250, 0);
        DO(engine, "wait --frames 1");
        EventQueue::Sink(events).Touch(Input::EventKind::TouchMove, 2, 100, 190, 0);
        DO(engine, "wait --frames 1");
        EventQueue::Sink(events).Touch(Input::EventKind::TouchMove, 2, 100, 130, 0);
        DO(engine, "wait --frames 1");
        const u64 scrollAtLift = ListScrollY();
        CHECK(TouchGestureApp::RowClicks == 1 && scrollAtLift >= 110);
        EventQueue::Sink(events).Touch(Input::EventKind::TouchUp, 2, 100, 130, 0);
        DO(engine, "wait --frames 10");
        CHECK(ListScrollY() > scrollAtLift + 20);

        DO(engine, "wait --frames 40");

        const u64 scrollBeforePinch = ListScrollY();
        EventQueue::Sink(events).Touch(Input::EventKind::TouchDown, 10, 100, 150, 0);
        EventQueue::Sink(events).Touch(Input::EventKind::TouchDown, 11, 200, 150, 0);
        DO(engine, "wait --frames 1");
        EventQueue::Sink(events).Touch(Input::EventKind::TouchMove, 10, 80, 160, 0);
        EventQueue::Sink(events).Touch(Input::EventKind::TouchMove, 11, 220, 160, 0);
        DO(engine, "wait --frames 1");
        EventQueue::Sink(events).Touch(Input::EventKind::TouchUp, 10, 80, 160, 0);
        EventQueue::Sink(events).Touch(Input::EventKind::TouchUp, 11, 220, 160, 0);
        DO(engine, "wait --frames 1");
        CHECK(TouchGestureApp::ListMagnifyCount >= 1 && TouchGestureApp::ListMagnifyTotal > 0.25f);
        CHECK(ListScrollY() == scrollBeforePinch);

        EventQueue::Sink(events).Touch(Input::EventKind::TouchDown, 20, 450, 150, 0);
        DO(engine, "wait --frames 1");
        CHECK(TouchGestureApp::CanvasPresses == 1);
        EventQueue::Sink(events).Touch(Input::EventKind::TouchMove, 20, 480, 150, 0);
        DO(engine, "wait --frames 1");
        CHECK(TouchGestureApp::CanvasDragStarts == 1);
        EventQueue::Sink(events).Touch(Input::EventKind::TouchUp, 20, 480, 150, 0);
        DO(engine, "wait --frames 1");

        EventQueue::Sink(events).Touch(Input::EventKind::TouchDown, 30, 400, 150, 0);
        EventQueue::Sink(events).Touch(Input::EventKind::TouchDown, 31, 500, 150, 0);
        DO(engine, "wait --frames 1");
        EventQueue::Sink(events).Touch(Input::EventKind::TouchMove, 30, 380, 120, 0);
        EventQueue::Sink(events).Touch(Input::EventKind::TouchMove, 31, 520, 120, 0);
        DO(engine, "wait --frames 1");
        EventQueue::Sink(events).Touch(Input::EventKind::TouchUp, 30, 380, 120, 0);
        EventQueue::Sink(events).Touch(Input::EventKind::TouchUp, 31, 520, 120, 0);
        DO(engine, "wait --frames 1");
        CHECK(TouchGestureApp::CanvasScrollCount >= 1 && TouchGestureApp::CanvasMagnifyCount >= 1 && TouchGestureApp::CanvasMagnifyTotal > 0.25f);
        CHECK(!TouchGestureApp::CanvasHovered);

        DO(engine, "pointer move 450,150");
        DO(engine, "wait --frames 2");
        CHECK(TouchGestureApp::CanvasHovered);

        EventQueue::Sink(events).Touch(Input::EventKind::TouchDown, 40, 100, 40, 0);
        DO(engine, "wait --frames 1");
        EventQueue::Sink(events).Touch(Input::EventKind::TouchMove, 40, 100, 180, 0);
        DO(engine, "wait --frames 1");
        EventQueue::Sink(events).Touch(Input::EventKind::TouchMove, 40, 100, 290, 0);
        DO(engine, "wait --frames 1");
        EventQueue::Sink(events).Touch(Input::EventKind::TouchUp, 40, 100, 290, 0);
        const Json::Value* settle = Automation::Result(Automation::Run(engine, S("wait")));
        const Json::Value* framesVal = settle ? Json::Get(settle, S("frames")) : nullptr;
        CHECK(ListScrollY() == 0 && framesVal && Json::AsUInt(framesVal) < 40);

        Close(app);
    }
}
