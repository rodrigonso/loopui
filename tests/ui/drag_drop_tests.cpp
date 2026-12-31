#include "tests/ui/interaction_app.h"
#include "loopui/platform/input/drop_internal.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/slider.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/overlays/modal.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    struct DropRoutingApp
    {
        struct State
        {
            UI::Modal::State* Dialog = nullptr;
            SChar Last[512] = {};
            u32 Drops = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->Dialog = UI::Modal::MakeState();
        }

        static void Shutdown() { UI::Modal::ReleaseState(g->Dialog); }

        static void Record(const SChar* where, const UI::ElementResult& result)
        {
            const Input::DropPayload* payload = UI::GetDropPayload(result.Box->ID);
            if (!result.Dropped() || !payload) return;
            ++g->Drops;
            if (payload->Has(Input::DropKind::Files)) SStr_Format(g->Last, S("%s files %u %s"), where, payload->FileCount, payload->Files[0]);
            else if (payload->Has(Input::DropKind::Urls)) SStr_Format(g->Last, S("%s url %s"), where, payload->Urls[0]);
            else if (payload->Has(Input::DropKind::Text)) SStr_Format(g->Last, S("%s text %s"), where, payload->Text);
            else SStr_Format(g->Last, S("%s kinds %u"), where, payload->Kinds);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            const UI::ElementOptions fill = UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill());
            UI::BeginContainer(S("root"), UI::ElementOptions(fill).Padding(UI::Padding(16)).Gap(8));
            {
                UI::BeginContainer(S("zone"), UI::ElementOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(200)).Padding(UI::Padding(16)).Gap(8).Droppable());
                {
                    UI::Button::Build(S("zone_button"), SString_Literal(frame, S("Inside")));
                    UI::BeginContainer(S("inner"), UI::ElementOptions{}.Width(UI::SizePixels(120)).Height(UI::SizePixels(60)).Droppable());
                    UI::Text(S("inner_label"), SString_Literal(frame, S("Inner")));
                    const UI::ElementResult inner = UI::EndContainer();
                    Record(S("inner"), inner);
                    if (inner.DropHovering()) UI::Text(S("hovering"), SString_Literal(frame, S("inner")));
                }
                const UI::ElementResult zone = UI::EndContainer();
                Record(S("zone"), zone);
                if (zone.DropHovering()) UI::Text(S("hovering"), SString_Literal(frame, S("zone")));
                UI::BeginContainer(S("files_only"),
                    UI::ElementOptions{}.Width(UI::SizePixels(300)).Height(UI::SizePixels(80)).Padding(UI::Padding(8)).Droppable(Input::DropKind::Files));
                {
                    UI::BeginContainer(S("urls_only"),
                        UI::ElementOptions{}.Width(UI::SizePixels(120)).Height(UI::SizePixels(48)).Droppable(Input::DropKind::Urls));
                    UI::Text(S("urls_label"), SString_Literal(frame, S("URLs")));
                    const UI::ElementResult urls = UI::EndContainer();
                    Record(S("urls_only"), urls);
                }
                const UI::ElementResult filesOnly = UI::EndContainer();
                Record(S("files_only"), filesOnly);

                const UI::DropState drop = UI::GetDropState();
                UI::BeginContainer(S("dynamic_text"),
                    UI::ElementOptions{}.Width(UI::SizePixels(200)).Height(UI::SizePixels(48)).Droppable(drop.Summary.Has(Input::DropKind::Text)));
                UI::Text(S("dynamic_label"), SString_Literal(frame, S("Dynamic text")));
                const UI::ElementResult dynamicText = UI::EndContainer();
                Record(S("dynamic_text"), dynamicText);
                if (dynamicText.DropHovering()) UI::Text(S("hovering"), SString_Literal(frame, S("dynamic_text")));

                if (UI::Button::Build(S("open_dialog"), SString_Literal(frame, S("Open dialog"))).Activated()) UI::Modal::Open(g->Dialog);
                UI::Text(S("plain"), SString_Literal(frame, S("Not a drop target")));
                UI::Text(S("last"), SString_FromCStr(frame, g->Last));
                SChar dragging[64] = {};
                if (drop.Active) SStr_Format(dragging, S("kinds %u files %u"), drop.Summary.Kinds, drop.Summary.FileCount);
                UI::Text(S("dragging"), SString_FromCStr(frame, dragging));
            }
            UI::EndContainer();
            if (UI::Modal::IsOpen(g->Dialog))
                UI::Modal::Build(S("dialog"), g->Dialog, UI::Modal::Options{}.Title(S("Dialog")).Message(S("Press escape to close.")));
        }
    };

    struct DragModeApp
    {
        static inline UI::ElementResult Result = {};
        static inline UI::DragState Drag = {};
        static inline bool Disabled = false, Visible = true;
        static inline bool Threshold = false;

        static void Build()
        {
            Result = {};
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            if (Visible)
            {
                auto options = UI::ElementOptions{}.Width(UI::SizePixels(120)).Height(UI::SizePixels(80)).Clickable().Disabled(Disabled);
                if (Threshold) options.KeyboardFocusable().Draggable(UI::DragMode::Threshold);
                else options.Draggable();
                Result = UI::ResultFromElement(&UI::MakeElement(S("source"), options));
            }
            UI::EndContainer();
            Drag = UI::GetDragState();
        }
    };

    void Drag_ImmediateMode_StartsOnPressAndActivatesOnRelease()
    {
        Session* app = OpenFor<DragModeApp>();
        DO(app->Engine, "wait");
        auto* queue = Host::GetEvents(app->Host);
        EventQueue::Sink(queue).PointerMove(20, 20);
        EventQueue::Sink(queue).PointerButton(Input::PointerButton::Left, true, 0);
        DO(app->Engine, "step 1");
        CHECK(DragModeApp::Result.DragStarted() && DragModeApp::Drag.DragID.IsValid());
        CHECK(DragModeApp::Drag.PressPosition.X == 20 && DragModeApp::Drag.Position.X == 20);
        EventQueue::Sink(queue).PointerMove(40, 20);
        DO(app->Engine, "step 1");
        CHECK(!DragModeApp::Result.DragStarted() && DragModeApp::Drag.Position.X == 40);
        EventQueue::Sink(queue).PointerButton(Input::PointerButton::Left, false, 0);
        DO(app->Engine, "step 1");
        CHECK(DragModeApp::Result.DragEnded() && DragModeApp::Drag.Released && DragModeApp::Result.Activated());
        Close(app);
    }

    void Automation_NativeInputDuringDrag_CancelsWithoutReleasing()
    {
        auto* app = OpenAttachedFor<DragModeApp>([](void*) {
            const auto& drag = DragModeApp::Drag;
            if (drag.DragID.IsValid() && drag.Position.X > drag.PressPosition.X && !drag.Cancelled)
                EventQueue::Sink(EventQueue::Current()).Scroll({ .Y = 1 }, 0);
        });
        FAILS(app->Engine, "drag source --by 80,0", "interrupted");
        CHECK(DragModeApp::Drag.Cancelled && !DragModeApp::Drag.Released);
        CHECK(!DragModeApp::Result.Activated() && !UI::GetActiveID(Input::PointerButton::Left).IsValid());
        Close(app);
    }

    void Drag_ThresholdMode_DistinguishesClicksFromDrags()
    {
        using App = DragModeApp;
        constexpr auto left = Input::PointerButton::Left;
        App::Threshold = true;
        Session* app = OpenFor<App>();
        auto* queue = Host::GetEvents(app->Host);
        auto step = [&] { DO(app->Engine, "step 1"); };
        auto move = [&](i32 x, i32 y = 20) { EventQueue::Sink(queue).PointerMove(x, y); };
        auto down = [&] { move(20); EventQueue::Sink(queue).PointerButton(left, true, 0); };
        auto up = [&] { EventQueue::Sink(queue).PointerButton(left, false, 0); };
        auto escape = [&] { EventQueue::Sink(queue).Key(Input::Keys::Escape, Input::KeyPhase::Press, 0); };
        DO(app->Engine, "wait");
        down(); step();
        CHECK(UI::GetActiveID(left) == App::Result.Box->ID && App::Result.MousePressed(left));
        CHECK(!App::Drag.SourceID.IsValid() && !App::Result.DragStarted() && !App::Result.MouseDragging(left));
        move(24, 16); step();
        CHECK(!App::Result.DragStarted() && !App::Drag.SourceID.IsValid());
        up(); step();
        CHECK(App::Result.Activated() && !App::Result.DragEnded());
        down(); up(); step();
        CHECK(App::Result.MouseDoubleClicked(left));

        down(); move(18); move(15); step();
        CHECK(App::Result.DragStarted() && App::Result.MouseDragging(left));
        CHECK(App::Drag.PressPosition.X == 20 && App::Drag.Position.X == 15);
        CHECK(App::Drag.Samples && App::Drag.Samples->Position.X == 15 && !App::Drag.Samples->Next);
        move(20); step();
        CHECK(!App::Result.DragStarted() && App::Drag.DragID.IsValid());
        up(); step();
        CHECK(App::Result.MouseReleased(left) && !App::Result.Activated() && !App::Result.MouseDoubleClicked(left));
        CHECK(App::Result.DragEnded() && App::Drag.Released && !App::Drag.Cancelled);
        down(); up(); step();
        CHECK(App::Result.Activated() && !App::Result.MouseDoubleClicked(left));

        down(); move(20, 25); move(20); up(); step();
        CHECK(App::Result.DragStarted() && App::Result.DragEnded() && !App::Result.Activated());
        down(); move(35); up(); down(); up(); step();
        CHECK(App::Result.DragEnded() && App::Result.Activated());
        down(); move(35); step();
        up();
        EventQueue::Sink(queue).Key(Input::Keys::Space, Input::KeyPhase::Press, 0);
        step();
        CHECK(!App::Result.MouseClicked(left) && App::Result.Activated() && (App::Result.Flags & UI::KeyboardPressed));
        down(); move(250); up(); step();
        CHECK(App::Result.DragEnded() && !App::Result.Activated() && App::Drag.Position.X == 250);

        down(); up(); step();
        down(); escape(); up(); step();
        CHECK(!App::Result.Activated() && !App::Result.DragEnded() && !UI::GetActiveID(left).IsValid());
        down(); up(); step();
        CHECK(App::Result.Activated() && !App::Result.MouseDoubleClicked(left));
        down(); step();
        escape(); step();
        CHECK(!App::Result.DragEnded() && !UI::GetActiveID(left).IsValid());
        up(); step();
        CHECK(!App::Result.Activated());
        down(); move(30); escape(); step();
        CHECK(App::Result.DragEnded() && App::Drag.Cancelled && !App::Drag.Released);
        up(); step();
        CHECK(!App::Result.Activated());
        down(); move(30); step();
        EventQueue::Sink(queue).InputReset(); step();
        CHECK(App::Drag.Cancelled && !UI::GetActiveID(left).IsValid());
        down(); step();
        App::Disabled = true; step();
        CHECK(!App::Result.DragEnded() && !UI::GetActiveID(left).IsValid());
        App::Disabled = false; up(); step();
        CHECK(!App::Result.Activated());
        down(); move(30); step();
        App::Visible = false; step(); step();
        CHECK(!UI::GetActiveID(left).IsValid() && !App::Drag.DragID.IsValid());
        App::Visible = true; up(); step();
        CHECK(!App::Result.Activated());

        DO(app->Engine, "prefer scale 2");
        DO(app->Engine, "wait");
        down(); move(28); step();
        CHECK(!App::Result.DragStarted());
        move(30); step();
        CHECK(App::Result.DragStarted() && App::Drag.PressPosition.X == 20 && App::Drag.Position.X == 30);
        up(); step();
        CHECK(!App::Result.Activated());
        Close(app);
        App::Threshold = false;
    }

    void Pointer_WindowExit_ClearsHotState()
    {
        Session* app = Open<0>();
        DO(app->Engine, "hover increment --wait");
        DO(app->Engine, "assert increment state.hot == true");

        EventQueue::Sink(Host::GetEvents(app->Host)).PointerMove(-32768, -32768);
        DO(app->Engine, "wait");
        DO(app->Engine, "assert increment state.hot == false");
        Close(app);
    }

    void Drop_NestedTargets_DeliversToDeepestMatch()
    {
        Session* app = OpenFor<DropRoutingApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "drop inner --files C:/photos/a.png,C:/photos/b.png");
        DO(engine, "assert last text == \"inner files 2 C:/photos/a.png\"");
        DO(engine, "drop zone_button --url https://example.com/cat.png");
        DO(engine, "assert last text == \"zone url https://example.com/cat.png\"");
        DO(engine, "drop inner_label --plain hello");
        DO(engine, "assert last text == \"inner text hello\"");
        DO(engine, "drop zone --offset 4,190 --plain corner");
        DO(engine, "assert last text == \"zone text corner\"");
        FAILS(engine, "drop plain --plain nowhere", "not_drop_target");
        FAILS(engine, "drop open_dialog --plain nowhere", "not_drop_target");
        FAILS(engine, "drop zone", "invalid_arguments");
        CHECK(DropRoutingApp::g->Drops == 4);
        const u32 live = SArena_LiveCount();
        DO(engine, "drop zone --plain again");
        DO(engine, "step 2");
        CHECK(SArena_LiveCount() == live);
        Close(app);
    }

    void Drop_HeldPayload_TracksHoverUntilLeave()
    {
        Session* app = OpenFor<DropRoutingApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "drop inner --files C:/a.png --hold");
        DO(engine, "assert hovering text == inner");
        DO(engine, "assert inner state.dropTarget == true");
        DO(engine, "assert zone state.dropTarget == false");
        DO(engine, "assert dragging text == \"kinds 1 files 1\"");
        CHECK(Host::GetLastOutput(app->Host).DropAcceptedKinds == Input::DropKind::All);
        DO(engine, "drop zone --offset 4,190 --hold");
        DO(engine, "assert hovering text == zone");
        FAILS(engine, "drop plain", "not_drop_target");
        DO(engine, "assert hovering missing");
        DO(engine, "assert dragging text == \"\"");
        CHECK(Host::GetLastOutput(app->Host).DropAcceptedKinds == 0);
        DO(engine, "drop inner --plain held --hold");
        DO(engine, "drop --leave");
        DO(engine, "assert hovering missing");
        DO(engine, "assert inner state.dropTarget == false");
        DO(engine, "assert last text == \"\"");
        DO(engine, "drop inner --plain held --hold");
        DO(engine, "drop zone --offset 4,190");
        DO(engine, "assert last text == \"zone text held\"");
        DO(engine, "assert hovering missing");
        Close(app);
    }

    void Drop_ModalOpen_RejectsCoveredTargets()
    {
        Session* app = OpenFor<DropRoutingApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "click open_dialog --wait");
        const Json::Value& reply = FAILS(engine, "drop zone --plain behind", "blocked_target");
        const Json::Value* error = Json::Get(&reply, S("error"));
        CHECK(error && Json::Get(error, S("blockedBy")));
        DO(engine, "assert hovering missing");
        DO(engine, "key escape --wait");
        DO(engine, "drop zone --plain front");
        DO(engine, "assert last text == \"zone text front\"");
        Close(app);
    }

    void Drop_QueuedEvents_UpdateAcceptanceAndDeliverFiles()
    {
        Session* app = OpenFor<DropRoutingApp>();
        EventQueue::Queue* events = Host::GetEvents(app->Host);
        DO(app->Engine, "wait");
        Input::DropPayload* payload = Input::Internal::Drop::Create();
        CHECK(Input::Internal::Drop::AddFile(payload, S("C:/raw.png"), 10));
        EventQueue::Sink(events).DropEnter(60, 60, Input::Internal::Drop::Summarize(payload));
        DO(app->Engine, "wait");
        DO(app->Engine, "assert zone state.dropTarget == true");
        EventQueue::Sink(events).DropMove(500, 400);
        DO(app->Engine, "wait");
        DO(app->Engine, "assert zone state.dropTarget == false");
        CHECK(Host::GetLastOutput(app->Host).DropAcceptedKinds == 0);
        EventQueue::Sink(events).DropMove(60, 60);
        EventQueue::Sink(events).Drop(60, 60, payload);
        DO(app->Engine, "wait");
        DO(app->Engine, "assert last text == \"zone files 1 C:/raw.png\"");
        EventQueue::Sink(events).Drop(60, 60, Input::Internal::Drop::Create());
        Close(app);
    }

    void Drop_KindFilters_ChooseCompatibleTarget()
    {
        Session* app = OpenFor<DropRoutingApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "drop urls_only --files C:/photos/a.png --hold");
        DO(engine, "assert files_only state.dropTarget == true");
        DO(engine, "assert urls_only state.dropTarget == false");
        CHECK(Host::GetLastOutput(app->Host).DropAcceptedKinds == Input::DropKind::Files);
        DO(engine, "drop urls_only");
        DO(engine, "assert last text == \"files_only files 1 C:/photos/a.png\"");

        DO(engine, "drop urls_only --url https://example.com/x --hold");
        DO(engine, "assert urls_only state.dropTarget == true");
        CHECK(Host::GetLastOutput(app->Host).DropAcceptedKinds == Input::DropKind::Urls);
        DO(engine, "drop urls_only");
        DO(engine, "assert last text == \"urls_only url https://example.com/x\"");

        FAILS(engine, "drop files_only --plain nope", "not_drop_target");

        DO(engine, "drop dynamic_text --plain hello --hold");
        DO(engine, "assert dynamic_text state.dropTarget == true");
        DO(engine, "assert hovering text == dynamic_text");
        CHECK(Host::GetLastOutput(app->Host).DropAcceptedKinds == Input::DropKind::All);
        DO(engine, "drop dynamic_text");
        DO(engine, "assert last text == \"dynamic_text text hello\"");
        FAILS(engine, "drop dynamic_text --files C:/a.png", "not_drop_target");
        Close(app);
    }

    struct PointerSubtreeApp
    {
        static inline bool Clickable = false;
        static inline bool BlockPan = false;
        static inline f32 CellOpacity = 1.0f;
        static inline bool Offscreen = false;
        static inline u32 RowClicks = 0, ChildClicks = 0;

        static void Build()
        {
            UI::BeginContainer(S("row"), UI::ElementOptions{}.Width(UI::SizePixels(160)).Height(UI::SizePixels(40)).Clickable().ClipChildren());
            UI::BeginContainer(S("cell"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Opacity(CellOpacity)
                .ClipChildren().Position(UI::Position::Absolute).Inset(UI::Inset(Offscreen ? 50 : 0, UI::InsetAuto, UI::InsetAuto, 0)));
            UI::BeginContainer(S("child"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill())
                .Clickable(Clickable).TouchAction(BlockPan ? UI::TouchAction::None : UI::TouchAction::Auto));
            ChildClicks += UI::EndContainer().MouseClicked(Input::PointerButton::Left);
            UI::EndContainer();
            RowClicks += UI::EndContainer().MouseClicked(Input::PointerButton::Left);
        }
    };

    void Pointer_ChangingDescendants_PrunesOnlyInertContent()
    {
        using App = PointerSubtreeApp;
        App::Clickable = App::BlockPan = App::Offscreen = false;
        App::CellOpacity = 1.0f;
        App::RowClicks = App::ChildClicks = 0;
        Session* app = OpenFor<App>();
        auto checkPointerDescendants = [&](bool expected)
        {
            DO(app->Engine, "step 1");
            const auto* row = UI::FindChild(UI::GetRootElement(), S("row"));
            CHECK(row && row->MayHavePointerDescendants == expected);
        };

        checkPointerDescendants(false);
        DO(app->Engine, "click row");
        CHECK(App::RowClicks == 1 && App::ChildClicks == 0);

        App::Clickable = true;
        checkPointerDescendants(true);
        DO(app->Engine, "click child");
        CHECK(App::RowClicks == 1 && App::ChildClicks == 1);

        App::Clickable = false;
        App::BlockPan = true;
        checkPointerDescendants(true);
        App::BlockPan = false;
        checkPointerDescendants(false);

        App::CellOpacity = 0.0f;
        App::Clickable = true;
        checkPointerDescendants(true);
        Pointer(app->Engine, S("down"), { 10, 10 });
        Pointer(app->Engine, S("up"), { 10, 10 });
        CHECK(App::RowClicks == 1 && App::ChildClicks == 2);

        App::CellOpacity = 1.0f;
        App::Offscreen = true;
        checkPointerDescendants(false);
        App::Offscreen = false;
        checkPointerDescendants(true);
        DO(app->Engine, "click child");
        CHECK(App::ChildClicks == 3);
        Close(app);
    }

    struct PointerGestureApp
    {
        static inline u32 Left = 0, Right = 0, Middle = 0, Double = 0, Triple = 0, Shifted = 0;
        static inline bool Hovered = false;
        static inline f32 Value = 0.0f;

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(16)).Gap(16));
            const UI::Button::Result target = UI::Button::Build(S("target"), SString_Literal(UI::GetArena(), S("Target")));
            Left += target.MouseClicked(Input::PointerButton::Left);
            Right += target.MouseClicked(Input::PointerButton::Right);
            Middle += target.MouseClicked(Input::PointerButton::Middle);
            Double += target.MouseDoubleClicked(Input::PointerButton::Left);
            Triple += target.MouseTripleClicked(Input::PointerButton::Left);
            Shifted += target.MouseClicked(Input::PointerButton::Left) && (target.Modifiers & ::Input::Modifier::Shift);
            Hovered = target.Hovering();
            Value = UI::Slider::Build(S("slider"), Value, UI::Slider::Options{}.Width(UI::SizePixels(200))).Value;
            UI::BeginContainer(S("marker"), UI::ElementOptions{}.Width(UI::SizePixels(10)).Height(UI::SizePixels(10)).Margin(UI::Margin(0, 0, 0, 145)));
            UI::EndContainer();
            UI::EndContainer();
        }
    };

    void Pointer_ClickAndDrag_RespectButtonsCountsAndOffsets()
    {
        using App = PointerGestureApp;
        Session* app = OpenFor<App>();

        DO(app->Engine, "hover target");
        CHECK(App::Hovered);
        DO(app->Engine, "click target --button right");
        DO(app->Engine, "click target --button middle");
        CHECK(App::Right == 1 && App::Middle == 1 && App::Left == 0);
        DO(app->Engine, "click target --count 2");
        CHECK(App::Left == 2 && App::Double == 1 && App::Triple == 0);
        DO(app->Engine, "step 60");
        DO(app->Engine, "click target --count 3");
        CHECK(App::Double == 3 && App::Triple == 1);
        DO(app->Engine, "step 60");
        DO(app->Engine, "click target --modifiers Shift");
        CHECK(App::Shifted == 1);

        DO(app->Engine, "step 60");
        const u32 doubles = App::Double;
        DO(app->Engine, "click target --offset 2,2");
        DO(app->Engine, "click target --offset 40,2");
        CHECK(App::Double == doubles);
        DO(app->Engine, "prefer scale 2");
        DO(app->Engine, "step 60");
        DO(app->Engine, "click target --offset 10,2");
        DO(app->Engine, "click target --offset 17,2");
        CHECK(App::Double == doubles + 1);
        DO(app->Engine, "prefer scale 1 --wait");

        const Json::Value& to = DO(app->Engine, "drag slider --to marker");
        CHECK(App::Value > 70.0f && App::Value < 85.0f);
        CHECK(Automation::Result(to) && Json::Get(Automation::Result(to), S("to")));
        DO(app->Engine, "drag slider --by -80,0");
        CHECK(App::Value < 15.0f);

        FAILS(app->Engine, "drag slider --by -5000,0", "outside_frame");
        FAILS(app->Engine, "click target --offset 4000,2", "outside_target");
        FAILS(app->Engine, "drag slider --to nowhere", "missing_target");
        FAILS(app->Engine, "drag slider", "invalid_arguments");
        FAILS(app->Engine, "drag slider --to marker --by 1,1", "invalid_arguments");
        FAILS(app->Engine, "click target --count 4", "invalid_arguments");
        FAILS(app->Engine, "hover target --button right", "invalid_arguments");
        Close(app);
    }

    struct PointerEngagementApp
    {
        static inline f32 Engaged = 0.0f;

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))));
            Engaged = UI::Button::Build(S("target"), SString_Literal(UI::GetArena(), S("Target"))).Box->State.EngagedT();
            UI::EndContainer();
        }
    };

    void Pointer_Press_HoldsEngagementUntilLeave()
    {
        using App = PointerEngagementApp;
        Session* app = OpenFor<App>({ 640, 480 }, false);

        DO(app->Engine, "hover target --wait");
        CHECK(App::Engaged == 1.0f);
        const SChar* border = S("query target --fields geometry.border");
        const u64 x = QueryNumber(app->Engine, border, { S("geometry"), S("border"), S("x") });
        const u64 y = QueryNumber(app->Engine, border, { S("geometry"), S("border"), S("y") });
        const u64 width = QueryNumber(app->Engine, border, { S("geometry"), S("border"), S("width") });
        const u64 height = QueryNumber(app->Engine, border, { S("geometry"), S("border"), S("height") });
        CHECK(x != UINT64_MAX && y != UINT64_MAX && width != UINT64_MAX && height != UINT64_MAX);
        const unsigned long long cx = x + width / 2, cy = y + height / 2;
        SChar down[64], up[64];
        SStr_Format(down, S("pointer down %llu,%llu"), cx, cy);
        SStr_Format(up, S("pointer up %llu,%llu"), cx, cy);

        f32 lowest = 1.0f;
        for (const SChar* press : { (const SChar*)down, (const SChar*)up })
        {
            Do(app->Engine, press, __LINE__);
            for (u32 frame = 0; frame < 30; ++frame)
            {
                if (App::Engaged < lowest) lowest = App::Engaged;
                DO(app->Engine, "step 1");
            }
        }
        CHECK(lowest > 0.99f);

        DO(app->Engine, "pointer move 620,460");
        DO(app->Engine, "step 2");
        CHECK(App::Engaged > 0.0f && App::Engaged < 1.0f);
        DO(app->Engine, "wait");
        CHECK(App::Engaged == 0.0f);
        Close(app);
    }
}
