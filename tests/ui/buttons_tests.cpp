#include "tests/ui/interaction_app.h"
#include "loopui/ui/components/controls/app_bar.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    void Button_KeyboardAndPointer_ActivateBoundAction()
    {
        Session* app = Open<0>();
        DO(app->Engine, "click increment --wait");
        DO(app->Engine, "assert count text == 1");
        DO(app->Engine, "key enter --wait");
        DO(app->Engine, "assert count text == 2");
        DO(app->Engine, "key numpad-enter --wait");
        DO(app->Engine, "assert count text == 3");
        DO(app->Engine, "key Primary+i --wait");
        DO(app->Engine, "assert count text == 4");
        FAILS(app->Engine, "click missing_button", "missing_target");
        FAILS(app->Engine, "click --wait", "invalid_arguments");
        Close(app);
    }

    struct AppBarContentApp
    {
        static inline UI::TextInput::State* FromBuffer = nullptr;
        static inline UI::TextInput::State* FromLiteral = nullptr;
        static inline u32 RowClicks = 0;
        static inline SChar Placeholder[64] = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            FromBuffer = UI::TextInput::MakeState(64);
            FromLiteral = UI::TextInput::MakeState(64);
            RowClicks = 0;
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(FromBuffer);
            UI::TextInput::ReleaseState(FromLiteral);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::AppBar::Begin(S("bar"));
            {
                UI::Text(S("title"), SString_Literal(frame, S("Title")));
                UI::Element& drag = UI::MakeElement(S("drag"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
                UI::AppBar::DragArea(drag.ID, true);
            }
            UI::AppBar::End();

            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::AppBar::Height(), 0, 0, 0)));
            {
                SStr_Copy(Placeholder, S("A placeholder in a buffer"));
                UI::TextInput::Build(S("from_buffer"), FromBuffer, UI::TextInput::Options{}.Placeholder(Placeholder).Width(UI::SizeFit()));
                SStr_Copy(Placeholder, S("x"));
                UI::TextInput::Build(S("from_literal"), FromLiteral,
                    UI::TextInput::Options{}.Placeholder(S("A placeholder in a buffer")).Width(UI::SizeFit()));

                UI::BeginContainer(S("row"), UI::ElementOptions{}.Row().Clickable().Hoverable().Padding(UI::Padding(UI::Sp(8))));
                UI::Text(S("row_label"), SString_Literal(frame, S("Row label")));
                if (UI::EndContainer().Activated()) ++RowClicks;
            }
            UI::EndContainer();
        }
    };

    struct AppBarPlatformControlsApp
    {
        static inline u16 Height = 0;

        static void Build()
        {
            if (Height)
            {
                UI::AppBar::Build(S("bar"), SString_Literal(UI::GetArena(), S("Title")), UI::AppBar::Options{}.Height(UI::SizePixels(Height)));
                return;
            }
            UI::AppBar::Begin(S("bar"));
            UI::AppBar::End();
        }
    };

    void AppBar_PlatformControls_TracksResolvedHeightAndClearsWhenOmitted()
    {
        AppBarPlatformControlsApp::Height = 46;
        Session* app = OpenFor<AppBarPlatformControlsApp>();
        DO(app->Engine, "prefer scale 2 --wait");
        CHECK(Host::GetLastOutput(app->Host).AppBar.PlatformControlsHeight == 46);
        AppBarPlatformControlsApp::Height = 38;
        DO(app->Engine, "wait --frames 1");
        CHECK(Host::GetLastOutput(app->Host).AppBar.PlatformControlsHeight == 38);
        AppBarPlatformControlsApp::Height = 0;
        DO(app->Engine, "wait --frames 1");
        CHECK(Host::GetLastOutput(app->Host).AppBar.PlatformControlsHeight == 0);
        Close(app);
    }

    struct AppBarSpacerApp
    {
        static inline u32 RightClicks = 0;

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::AppBar::Begin(S("bar"), UI::AppBar::Options{}.JustifyContent(UI::JustifyContent::SpaceBetween));
            {
                UI::BeginContainer(S("left_group"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center));
                UI::Text(S("left_label"), SString_Literal(frame, S("Left")));
                UI::EndContainer();

                UI::BeginContainer(S("right_group"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center));
                if (UI::Button::Build(S("right_btn"), SString_Literal(frame, S("Action"))).Activated()) ++RightClicks;
                UI::EndContainer();
            }
            UI::AppBar::PlatformControls();
            UI::AppBar::End();

            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::AppBar::Height(), 0, 0, 0)));
            {
                UI::BeginContainer(S("toolbar"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Center));
                {
                    UI::Text(S("lead"), SString_Literal(frame, S("Lead")));
                    UI::BeginContainer(S("spacer"), UI::ElementOptions{}.FlexGrow(1));
                    UI::EndContainer();
                    UI::Button::BuildIcon(S("after_spacer"), Icons::Id::Settings);
                }
                UI::EndContainer();

                UI::BeginContainer(S("collapsed"));
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void AppBar_FlexibleSpacer_PreservesHitTestingAndPerfScope()
    {
        AppBarSpacerApp::RightClicks = 0;
        Session* app = OpenFor<AppBarSpacerApp>({ 800, 400 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 3");
        const auto& bar = Host::GetLastOutput(app->Host).AppBar;
        CHECK(bar.PlatformControlsHeight == QueryBorderDim(engine, S("bar"), S("height")));

        const u64 leftX = QueryBorderDim(engine, S("left_group"), S("x"));
        const u64 leftW = QueryBorderDim(engine, S("left_group"), S("width"));
        const u64 rightX = QueryBorderDim(engine, S("right_group"), S("x"));
        CHECK(leftX != UINT64_MAX && rightX != UINT64_MAX && rightX > leftX + leftW + 200);

        Windowing::Internal::WindowState window;
        window.SetDragAreas(bar);
        const i32 centerY = (i32)bar.PlatformControlsHeight / 2;
        CHECK(window.IsDragPoint({ (i32)rightX - 1, centerY }));
        CHECK(!window.IsDragPoint({ (i32)rightX, centerY }));
        window.SetDragAreas({});
        CHECK(!window.IsDragPoint({ (i32)rightX - 1, centerY }));

        DO(engine, "click right_btn --wait");
        CHECK(AppBarSpacerApp::RightClicks == 1);

        CHECK(QueryCount(engine, S("query spacer --diagnostics")) == 0);
        CHECK(QueryCount(engine, S("query collapsed --diagnostics")) == 1);
        CHECK(QueryCount(engine, S("query root --diagnostics")) == 1);
        CHECK(QueryCount(engine, S("query root --diagnostics --depth 0")) == 0);

        DO(engine, "perf --reset");
        DO(engine, "wait --frames 2");
        DO(engine, "perf spacer text.requests == 0");
        Close(app);
    }

    void AppBar_CustomContent_FillsDragRegionAndRoutesRowClicks()
    {
        Session* app = OpenFor<AppBarContentApp>();
        DO(app->Engine, "wait --frames 3");

        const u64 drag = QueryBorderDim(app->Engine, S("drag"), S("width"));
        CHECK(drag != UINT64_MAX && drag > 400);
        const u64 dragHeight = QueryBorderDim(app->Engine, S("drag"), S("height"));
        const u64 barHeight = QueryBorderDim(app->Engine, S("bar"), S("height"));
        CHECK(barHeight != UINT64_MAX && barHeight > 0 && dragHeight == barHeight);

        auto inkWidth = [&](const SChar* line)
        {
            const Json::Value* result = Automation::Result(Automation::Run(app->Engine, line));
            return Json::AsUInt(Json::Get(Json::Get(result, S("bounds")), S("width")), 0);
        };
        const u32 fromBuffer = inkWidth(S("ink from_buffer"));
        const u32 fromLiteral = inkWidth(S("ink from_literal"));
        CHECK(fromLiteral > 40 && fromBuffer == fromLiteral);

        DO(app->Engine, "click row_label --wait");
        CHECK(AppBarContentApp::RowClicks == 1);
        Close(app);
    }

    struct IconButtonPaddingApp
    {
        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Start).Gap(UI::Sp(8)));
            {
                UI::Button::BuildIcon(S("default_btn"), UI::IconId::Add, UI::Button::Options{}.Ghost());
                UI::Button::BuildIcon(S("uniform_pad"), UI::IconId::Search, UI::Button::Options{}.Ghost().Padding(UI::Padding(UI::Sp(4))));
                UI::Button::BuildIcon(S("zero_pad"), UI::IconId::ArrowLeft, UI::Button::Options{}.Ghost().Padding(UI::Padding(0)));
                UI::Button::BuildIcon(S("asym_pad"), UI::IconId::Add, UI::Button::Options{}.Ghost().Padding(UI::Padding(UI::Sp(2), UI::Sp(16))));
                UI::Button::BuildIcon(S("explicit_w"), UI::IconId::Add, UI::Button::Options{}.Ghost().Padding(UI::Padding(UI::Sp(4))).Width(UI::SizePixels(60)));
            }
            UI::EndContainer();
        }
    };

    void IconButton_UniformPadding_KeepsButtonSquare()
    {
        Session* app = OpenFor<IconButtonPaddingApp>({ 400, 200 });
        DO(app->Engine, "wait --frames 2");

        CHECK(QueryBorderDim(app->Engine, S("default_btn"), S("width")) == QueryBorderDim(app->Engine, S("default_btn"), S("height")));
        CHECK(QueryBorderDim(app->Engine, S("uniform_pad"), S("width")) == QueryBorderDim(app->Engine, S("uniform_pad"), S("height")));
        CHECK(QueryBorderDim(app->Engine, S("zero_pad"), S("width")) == QueryBorderDim(app->Engine, S("zero_pad"), S("height")));
        CHECK(QueryBorderDim(app->Engine, S("asym_pad"), S("width")) > QueryBorderDim(app->Engine, S("asym_pad"), S("height")));
        CHECK(QueryBorderDim(app->Engine, S("explicit_w"), S("width")) == 60);
        CHECK(QueryBorderDim(app->Engine, S("explicit_w"), S("width")) > QueryBorderDim(app->Engine, S("explicit_w"), S("height")));

        Close(app);
    }
}
