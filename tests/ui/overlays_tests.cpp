#include "tests/ui/interaction_app.h"
#include "loopui/runtime/clipboard.h"
#include "loopui/runtime/event_queue_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/composites/collections/command_palette.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/ui/components/composites/overlays/popover.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/pickers/combo_box.h"
#include "loopui/ui/components/composites/pickers/multi_select.h"
#include "loopui/ui/components/composites/pickers/tree_select.h"
#include "loopui/ui/components/composites/overlays/dropdown_menu.h"
#include "loopui/ui/components/composites/overlays/sheet.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/composites/overlays/toast.h"
#include "loopui/ui/settings.h"

namespace UiTests
{
    void Modal_ReducedMotion_SkipsCloseAnimation()
    {
        Session* full = Open<0>({ 640, 480 }, false);
        Session* reduced = Open<1>();
        for (Session* app : { full, reduced })
        {
            DO(app->Engine, "click open_dialog --wait");
            DO(app->Engine, "key escape");
            DO(app->Engine, "step 2");
        }
        DO(full->Engine, "assert dialog");
        DO(reduced->Engine, "assert dialog missing");
        DO(full->Engine, "wait dialog missing");
        Close(reduced);
        Close(full);
    }

    void Modal_ReopenDuringClose_RemainsVisible()
    {
        Session* app = Open<0>({ 640, 480 }, false);
        DO(app->Engine, "click open_dialog --wait");
        DO(app->Engine, "key escape");
        DO(app->Engine, "step 2");
        DO(app->Engine, "key Primary+o --wait");
        DO(app->Engine, "assert dialog");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "assert dialog missing");
        Close(app);
    }

    struct PopoverReopenApp
    {
        static inline UI::Popover::State* Pop = nullptr;
        static void Initialize(SArena*, SArena*, const SChar*) { Pop = UI::Popover::MakeState(); }
        static void Shutdown() { UI::Popover::ReleaseState(Pop); }
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::Button::Result trigger = UI::Button::Build(S("trigger"), SString_Literal(frame, S("Open")));
            if (trigger.Activated()) UI::Popover::Toggle(Pop);
            UI::Popover::Begin(S("pop"), Pop, trigger);
            if (UI::Popover::AcceptsContent(Pop)) UI::Text(S("inside"), SString_Literal(frame, S("Inside")));
            UI::Popover::End(Pop);
        }
    };

    void Popover_ReopenDuringClose_RestoresContentOpacity()
    {
        Session* app = OpenFor<PopoverReopenApp>({ 640, 480 }, false);
        Automation::Engine* engine = app->Engine;
        DO(engine, "click trigger --wait");
        DO(engine, "assert inside");
        DO(engine, "key escape");
        DO(engine, "step 2");
        UI::Popover::Toggle(PopoverReopenApp::Pop);
        DO(engine, "step 90");
        DO(engine, "assert inside");
        DO(engine, "assert pop open == true");
        DO(engine, "assert inside style.opacity == 1");
        Close(app);
    }

    struct PopoverLowAnchorApp
    {
        static inline UI::Popover::State* Pop = nullptr;
        static inline u32 MaxHeight = 0;
        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Pop = UI::Popover::MakeState();
            UI::Popover::Open(Pop);
        }
        static void Shutdown() { UI::Popover::ReleaseState(Pop); }
        static void Build()
        {
            UI::Popover::Options options = {};
            if (MaxHeight) options.MaxHeight(UI::SizePixels((f32)MaxHeight));
            UI::Popover::Begin(S("pop"), Pop, Physical::Rect{ 100, 340, 120, 360 }, options);
            if (UI::Popover::AcceptsContent(Pop)) UI::MakeElement(S("content"), UI::ElementOptions{}.Width(UI::SizePixels(100)).Height(UI::SizePixels(200)).FlexShrink(0));
            UI::Popover::End(Pop);
        }
    };

    void Popover_LowAnchor_FlipsAboveInsteadOfShrinking()
    {
        for (const u32 maxHeight : { 0u, 120u })
        {
            Session* app = OpenFor<PopoverLowAnchorApp>({ 640, 400 });
            PopoverLowAnchorApp::MaxHeight = maxHeight;
            DO(app->Engine, "step 60");
            const Physical::Rect box = QueryBorderBox(app->Engine, S("pop"));
            CHECK(box.Bottom <= 340);
            CHECK(maxHeight ? box.Bottom - box.Top == (i32)maxHeight : box.Bottom - box.Top > 200);
            Close(app);
        }
    }

    struct PopoverSharedIDApp
    {
        static inline UI::Popover::State* Pops[2] = {};
        static inline UI::ElementID IDs[2] = {};
        static inline u32 Applied[2] = {};
        static void Initialize(SArena*, SArena*, const SChar*)
        {
            for (u32 i = 0; i < 2; ++i)
            {
                Pops[i] = UI::Popover::MakeState();
                IDs[i] = {};
                Applied[i] = 0;
            }
        }
        static void Shutdown()
        {
            for (auto* pop : Pops) UI::Popover::ReleaseState(pop);
        }
        static void Build()
        {
            SArena* frame = UI::GetArena();
            for (u32 i = 0; i < 2; ++i)
            {
                UI::BeginContainer(i ? S("right") : S("left"));
                const UI::Button::Result trigger = UI::Button::Build(S("trigger"), SString_Literal(frame, S("Open")));
                if (trigger.Activated()) UI::Popover::Toggle(Pops[i]);
                IDs[i] = UI::Popover::Begin(S("menu"), Pops[i], trigger).ID;
                if (UI::Popover::AcceptsContent(Pops[i]))
                {
                    UI::BeginContainer(S("list"), UI::ElementOptions{}.Width(UI::SizePixels(100)).Height(UI::SizePixels(60)).Overflow(UI::Overflow::Auto));
                    UI::MakeElement(S("rows"), UI::ElementOptions{}.Width(UI::SizePixels(80)).Height(UI::SizePixels(300)).FlexShrink(0));
                    UI::EndContainer();
                    if (UI::Button::Build(S("apply"), SString_Literal(frame, S("Apply"))).Activated()) ++Applied[i];
                }
                UI::Popover::End(Pops[i]);
                UI::EndContainer();
            }
        }
    };

    static Session* OpenSharedIDPopovers(bool reducedMotion = true)
    {
        Session* app = OpenFor<PopoverSharedIDApp>({ 640, 480 }, reducedMotion);
        for (auto* pop : PopoverSharedIDApp::Pops) UI::Popover::Open(pop);
        DO(app->Engine, "step 2");
        DO(app->Engine, "wait");
        return app;
    }

    void Popover_SharedIDInOtherParent_KeepsIdentityAndScroll()
    {
        using App = PopoverSharedIDApp;
        Session* app = OpenFor<App>();
        Automation::Engine* engine = app->Engine;
        const auto scrolled = [engine](const SChar* query) { return QueryNumber(engine, query, { S("scroll"), S("y") }); };
        DO(engine, "click trigger --in left --wait");
        DO(engine, "scroll list --in left --by 0,40 --wait");
        const UI::ElementID left = App::IDs[0];
        const u64 offset = scrolled(S("query list --in left --fields scroll"));
        CHECK(offset > 0);

        UI::Popover::Open(App::Pops[1]);
        DO(engine, "step 2");
        const UI::ElementID right = App::IDs[1];
        CHECK(right != left);
        DO(engine, "step 5");
        CHECK(App::IDs[0] == left);
        CHECK(App::IDs[1] == right);
        CHECK(scrolled(S("query list --in left --fields scroll")) == offset);
        CHECK(scrolled(S("query list --in right --fields scroll")) == 0);
        Close(app);
    }

    void Popover_SharedIDInOtherParent_ClosesOnlyTopmost()
    {
        using App = PopoverSharedIDApp;
        Session* app = OpenFor<App>({ 640, 480 }, false);
        Automation::Engine* engine = app->Engine;
        DO(engine, "click trigger --in left --wait");
        DO(engine, "key tab --wait");
        DO(engine, "assert --in left --id apply state.keyboardFocus != none");
        UI::Popover::Open(App::Pops[1]);
        DO(engine, "step 2");
        DO(engine, "wait");

        DO(engine, "key escape");
        DO(engine, "step 2");
        DO(engine, "assert --path right/menu style.opacity < 1");
        DO(engine, "assert --path left/menu style.opacity == 1");
        DO(engine, "wait");
        CHECK(!UI::Popover::IsOpen(App::Pops[1]));
        CHECK(UI::Popover::IsOpen(App::Pops[0]));
        DO(engine, "assert --in left --id apply state.keyboardFocus != none");

        DO(engine, "click --in left --id apply --wait");
        CHECK(App::Applied[0] == 1);
        CHECK(App::Applied[1] == 0);
        DO(engine, "key escape --wait");
        CHECK(!UI::Popover::IsOpen(App::Pops[0]));
        Close(app);
    }

    void Popover_SharedIDInOtherParent_ResolvesByScope()
    {
        Session* app = OpenSharedIDPopovers();
        Automation::Engine* engine = app->Engine;
        FAILS(engine, "assert menu open == true", "ambiguous_target");
        DO(engine, "assert --path left/menu open == true");
        DO(engine, "assert --in right --id menu open == true");
        DO(engine, "click --in right --id apply --wait");
        CHECK(PopoverSharedIDApp::Applied[0] == 0);
        CHECK(PopoverSharedIDApp::Applied[1] == 1);
        Close(app);
    }

    void FindChild_OpenOverlay_SearchesDeclaringParent()
    {
        Session* app = OpenSharedIDPopovers();
        const UI::Element* root = UI::GetRootElement();
        const UI::Element* left = UI::FindChild(UI::FindChild(root, S("left")), S("menu"));
        const UI::Element* right = UI::FindChild(UI::FindChild(root, S("right")), S("menu"));
        CHECK(left && left->ID == PopoverSharedIDApp::IDs[0]);
        CHECK(right && right->ID == PopoverSharedIDApp::IDs[1]);
        CHECK(!UI::FindChild(root, S("menu")));
        Close(app);
    }

    struct SheetSharedIDApp
    {
        static inline UI::Sheet::State* Outer = nullptr;
        static inline UI::Sheet::State* Inner = nullptr;
        static inline UI::ElementID IDs[3] = {};
        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Outer = UI::Sheet::MakeState();
            Inner = UI::Sheet::MakeState();
            UI::Sheet::Open(Outer);
            UI::Sheet::Open(Inner);
        }
        static void Shutdown()
        {
            UI::Sheet::ReleaseState(Outer);
            UI::Sheet::ReleaseState(Inner);
        }
        static UI::ElementID IDOf(const UI::ElementResult& result) { return result.Box ? result.Box->ID : UI::ElementID{}; }
        static void Build()
        {
            UI::BeginContainer(S("pane"));
            IDs[0] = IDOf(UI::Button::Build(S("menu"), SString_Literal(UI::GetArena(), S("Menu"))));
            UI::Sheet::Begin(S("menu"), Outer);
            if (UI::Sheet::AcceptsContent(Outer))
            {
                UI::Sheet::Begin(S("menu"), Inner);
                IDs[2] = IDOf(UI::Sheet::End(Inner));
            }
            IDs[1] = IDOf(UI::Sheet::End(Outer));
            UI::EndContainer();
        }
    };

    void Sheet_SharedIDWithSiblingAndNestedSheet_StaysDistinct()
    {
        using App = SheetSharedIDApp;
        Session* app = OpenFor<App>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");
        for (const UI::ElementID id : App::IDs) CHECK(id.IsValid());
        CHECK(App::IDs[0] != App::IDs[1]);
        CHECK(App::IDs[1] != App::IDs[2]);
        CHECK(App::IDs[0] != App::IDs[2]);
        DO(engine, "key escape --wait");
        CHECK(!UI::Sheet::IsOpen(App::Inner));
        CHECK(UI::Sheet::IsOpen(App::Outer));
        DO(engine, "key escape --wait");
        CHECK(!UI::Sheet::IsOpen(App::Outer));
        Close(app);
    }

    void Flyout_CrampedAnchor_FlipsToAvailableSpace()
    {
        UI::Overlay::FlyoutParams params = {};
        params.Gap = 4;
        params.ViewportInset = 8;
        const Physical::Size window = { 800, 600 };
        const Physical::Size measured = { 150, 200 };

        params.Anchor = UI::Overlay::Anchor::Top;
        params.AnchorRect = { 100, 20, 200, 50 };
        UI::Overlay::Placement placement = UI::Overlay::ResolvePlacement(params, measured, window);
        CHECK(placement.PanelOffset.Top == 54);
        CHECK(placement.PanelOffset.Bottom == UI::InsetAuto);
        CHECK(placement.MaxHeight.Value >= 200);

        params.Anchor = UI::Overlay::Anchor::Bottom;
        params.AnchorRect = { 100, 540, 200, 570 };
        placement = UI::Overlay::ResolvePlacement(params, measured, window);
        CHECK(placement.PanelOffset.Bottom == 64);
        CHECK(placement.PanelOffset.Top == UI::InsetAuto);
        CHECK(placement.MaxHeight.Value >= 200);

        params.Anchor = UI::Overlay::Anchor::Top;
        params.AnchorRect = { 100, 300, 200, 330 };
        placement = UI::Overlay::ResolvePlacement(params, measured, window);
        CHECK(placement.PanelOffset.Bottom == 304);

        params.Height = UI::SizePixels(500);
        placement = UI::Overlay::ResolvePlacement(params, measured, window);
        CHECK(placement.PanelOffset.Top == 8);
        CHECK(placement.MaxHeight.Value == 288);
    }

    struct OverlayDismissalApp
    {
        struct State
        {
            UI::Toast::State* Toasts = nullptr;
            UI::Sheet::State* Locked = nullptr;
            u32 Shown = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->Toasts = UI::Toast::MakeState(2);
            g->Locked = UI::Sheet::MakeState();
        }

        static void Shutdown()
        {
            UI::Toast::ReleaseState(g->Toasts);
            UI::Sheet::ReleaseState(g->Locked);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            {
                if (UI::Button::Build(S("show"), SString_Literal(frame, S("Show toast"))).Activated())
                {
                    SChar title[160];
                    u32 length = SStr_Format(title, S("Toast %u"), ++g->Shown);
                    if (g->Shown == 3)
                    {
                        while (length < 150) title[length++] = u'x';
                        title[length] = 0;
                    }
                    UI::Toast::Params params = {};
                    params.Title = SString_FromCStr(frame, title);
                    params.DurationMs = 0;
                    UI::Toast::Show(g->Toasts, params);
                }
                if (UI::Button::Build(S("open_locked"), SString_Literal(frame, S("Open sheet"))).Activated()) UI::Sheet::Open(g->Locked);
            }
            UI::EndContainer();
            UI::Sheet::Begin(S("locked"), g->Locked, UI::Sheet::Options{}.Title(S("Locked")).Dismissable(false));
            if (UI::Sheet::AcceptsContent(g->Locked))
            {
                if (UI::Button::Build(S("done"), SString_Literal(frame, S("Done"))).Activated()) UI::Sheet::Close(g->Locked);
            }
            UI::Sheet::End(g->Locked);
            UI::Toast::Build(S("toasts"), g->Toasts);
        }
    };

    void Overlays_Dismissal_RespectsToastLimitAndSheetLock()
    {
        Session* app = OpenFor<OverlayDismissalApp>();
        DO(app->Engine, "click show --wait");
        DO(app->Engine, "click show --wait");
        DO(app->Engine, "click show --wait");
        DO(app->Engine, "assert toasts count == 2");
        DO(app->Engine, "assert toast:1 missing");
        DO(app->Engine, "assert toast:2 title == \"Toast 2\"");
        SChar truncated[192];
        u32 length = SStr_Format(truncated, S("assert toast:3 title == \"Toast 3"));
        for (u32 i = 0; i < 127 - 7; ++i) truncated[length++] = u'x';
        truncated[length++] = u'"';
        truncated[length] = 0;
        Do(app->Engine, truncated, __LINE__);
        DO(app->Engine, "click toast_close:3 --wait");
        DO(app->Engine, "assert toasts count == 1");

        DO(app->Engine, "click open_locked --wait");
        DO(app->Engine, "key escape --wait");
        DO(app->Engine, "pointer down 20,100");
        DO(app->Engine, "pointer up 20,100");
        DO(app->Engine, "wait");
        DO(app->Engine, "assert locked open == true");
        DO(app->Engine, "click done --wait");
        DO(app->Engine, "assert locked missing");
        Close(app);
    }

    struct ToastCustomContentApp
    {
        struct State
        {
            UI::Toast::State* Toasts = nullptr;
            u32 Dismissed = 0;
        };
        static inline State* g = nullptr;

        static void Initialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g = SArena_Push<State>(permanentArena);
            g->Toasts = UI::Toast::MakeState(4);
        }

        static void Shutdown() { UI::Toast::ReleaseState(g->Toasts); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(16)));
            if (UI::Button::Build(S("show"), SString_Literal(frame, S("Show"))).Activated())
            {
                UI::Toast::Params params = {};
                params.Title = SString_Literal(frame, S("Copied"));
                params.Kind = UI::Toast::Kind::Success;
                params.DurationMs = 200;
                UI::Toast::Show(g->Toasts, params);
            }
            UI::EndContainer();

            UI::Toast::Begin(S("toasts"), g->Toasts,
                UI::Toast::Options{}
                    .Width(UI::SizeFit())
                    .AlignItems(UI::AlignItems::Center)
                    .Gap(UI::Sp(UI::Theme::Spacing::S))
                    .WindowMargins(Logical::Edges(10, 40, 60, 20)));
            for (u32 i = 0; i < UI::Toast::VisibleItemCount(g->Toasts); ++i)
            {
                UI::Toast::Item item;
                UI::Toast::BeginItem(g->Toasts, i, &item);
                UI::Text(S("custom_title"), item.Title);
                if (UI::Button::Build(UI::KeyedID(S("custom_close"), item.Handle.Value), SString_Literal(frame, S("OK")), UI::Button::Options{}.Ghost().Small())
                        .Activated()
                    && !item.Leaving)
                {
                    ++g->Dismissed;
                    UI::Toast::Dismiss(g->Toasts, item.Handle);
                }
                UI::Toast::EndItem(g->Toasts);
            }
            UI::Toast::End(g->Toasts);
        }
    };

    void Toast_CustomItems_RespectMarginsHoverAndDismissal()
    {
        Session* app = OpenFor<ToastCustomContentApp>({ 640, 480 }, false);
        DO(app->Engine, "click show --wait");
        DO(app->Engine, "assert toasts count == 1");
        DO(app->Engine, "assert toast:1 title == Copied");
        DO(app->Engine, "assert toast:1 kind == success");
        DO(app->Engine, "assert custom_title text == Copied");

        const u64 x = QueryBorderDim(app->Engine, S("toast:1"), S("x"));
        const u64 y = QueryBorderDim(app->Engine, S("toast:1"), S("y"));
        const u64 w = QueryBorderDim(app->Engine, S("toast:1"), S("width"));
        const u64 h = QueryBorderDim(app->Engine, S("toast:1"), S("height"));
        CHECK(x + w == 640 - 40);
        CHECK(y + h == 480 - 60);

        DO(app->Engine, "hover toast:1");
        DO(app->Engine, "step 30");
        DO(app->Engine, "assert toasts count == 1");

        DO(app->Engine, "click custom_close:1 --wait");
        DO(app->Engine, "assert toasts count == 0");
        CHECK(ToastCustomContentApp::g->Dismissed == 1);
        Close(app);
    }

    struct OverlayLifecycleApp
    {
        static inline UI::Overlay::State State = {};
        static inline bool ClosedReturnedFalse = false;
        static inline bool PlacementOk = false;
        static inline bool NativeHandleNull = false;
        static inline f32 LastPresence = -1.0f;
        static inline f32 LastOpacity = -1.0f;
        static inline f32 LastScale = -1.0f;

        static void Build()
        {
            NativeHandleNull = Host::GetNativeWindowHandle() == nullptr;

            UI::Overlay::FlyoutParams params = {};
            params.AnchorRect = { 10, 10, 80, 30 };
            params.Anchor = UI::Overlay::Anchor::Bottom;
            params.Gap = 4;
            const UI::Overlay::Placement p = UI::Overlay::ResolvePlacement(params, { 120, 60 });
            PlacementOk = p.Side == UI::Overlay::Anchor::Bottom && p.PanelOffset.Top == 34 && p.PanelOffset.Left == 10;

            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
            if (UI::Button::Build(S("open"), SString_Literal(UI::GetArena(), S("Open"))).Activated()) UI::Overlay::Open(&State);
            if (UI::Button::Build(S("close"), SString_Literal(UI::GetArena(), S("Close"))).Activated()) UI::Overlay::Close(&State);

            f32 presence = -1.0f;
            if (!UI::Overlay::StepPresence(&State, &presence))
            {
                if (presence == 0.0f) ClosedReturnedFalse = true;
            }
            else
            {
                UI::BeginFloatingLayer(UI::Layer::Popup);
                UI::Element& panel = UI::BeginContainer(S("custom_overlay"),
                    UI::ElementOptions{}.Width(UI::SizePixels(100)).Height(UI::SizePixels(50)).Position(UI::Position::Absolute));
                UI::Overlay::ApplyPresence(&panel, presence);
                LastPresence = presence;
                LastOpacity = panel.Style.Opacity;
                LastScale = panel.VisualTransform.ScaleX;
                UI::EndContainer();
                UI::EndFloatingLayer();
            }
            UI::EndContainer();
        }
    };

    void Overlay_HostLifecycle_TracksVisibilityAndNativeHandle()
    {
        OverlayLifecycleApp::State = {};
        OverlayLifecycleApp::ClosedReturnedFalse = false;
        OverlayLifecycleApp::PlacementOk = false;
        OverlayLifecycleApp::NativeHandleNull = false;
        OverlayLifecycleApp::LastPresence = -1.0f;
        OverlayLifecycleApp::LastOpacity = -1.0f;
        OverlayLifecycleApp::LastScale = -1.0f;

        Session* app = OpenFor<OverlayLifecycleApp>({ 320, 200 });
        DO(app->Engine, "step 1");
        CHECK(OverlayLifecycleApp::NativeHandleNull);
        CHECK(OverlayLifecycleApp::PlacementOk);
        CHECK(OverlayLifecycleApp::ClosedReturnedFalse);
        CHECK(!UI::Overlay::IsOpen(&OverlayLifecycleApp::State));

        DO(app->Engine, "click open --wait");
        CHECK(UI::Overlay::IsOpen(&OverlayLifecycleApp::State));
        CHECK(OverlayLifecycleApp::LastPresence > 0.99f);
        CHECK(OverlayLifecycleApp::LastOpacity > 0.99f);
        CHECK(OverlayLifecycleApp::LastScale > 0.99f);

        OverlayLifecycleApp::ClosedReturnedFalse = false;
        DO(app->Engine, "click close --wait");
        CHECK(!UI::Overlay::IsOpen(&OverlayLifecycleApp::State));
        CHECK(OverlayLifecycleApp::ClosedReturnedFalse);
        Close(app);

        static void* s_seenHandle = nullptr;
        s_seenHandle = nullptr;
        int dummyWindow = 0;
        SArena* arena = SArena_Create({ .Name = "native handle test" });
        EventQueue::Queue* events = EventQueue::Create(arena, { nullptr, [](void*) -> u64 { return 0; }, [](void*) {} });
        Host::Config config = {};
        config.AppName = S("NativeHandleTest");
        config.Initialize = [](SArena*, SArena*, const SChar*) { s_seenHandle = Host::GetNativeWindowHandle(); };
        Host::ContextDesc desc = {};
        desc.App = &config;
        desc.Events = events;
        desc.Headless = true;
        desc.Window = { &dummyWindow };
        Host::Context* ctx = Host::CreateContext(desc);
        CHECK(Clipboard::GetText(arena) == nullptr);
        CHECK(s_seenHandle == &dummyWindow);
        CHECK(Host::GetNativeWindowHandle() == &dummyWindow);
        Host::DestroyContext(ctx);
        EventQueue::Destroy(events);
        SArena_Release(arena);
    }

    struct PopupFocusRingApp
    {
        static constexpr const SChar* c_labels[] = { S("Alpha"), S("Beta") };
        static inline UI::DropdownMenu::State* Menu = nullptr;
        static inline UI::ComboBox::State* Combo = nullptr;
        static inline UI::MultiSelect::State* Multi = nullptr;
        static inline UI::TreeSelect::State* Tree = nullptr;
        static inline UI::CommandPalette::State* Palette = nullptr;
        static inline UI::TreeView::Node Nodes[2] = { { 1, 0, true }, { 2, 1, false } };
        static inline UI::ListView::RowInfo Rows[2] = { { .Key = 1, .Height = UI::SizePixels(28), .Selectable = true }, { .Key = 2, .Height = UI::SizePixels(28), .Selectable = true } };
        static inline bool AllowRing = false;
        static inline const SChar* FocusedName = nullptr;
        static inline bool FocusedSuppressed = false;

        static SString LabelAt(i64 index, void*) { return SString_FromCStr(UI::GetArena(), c_labels[index]); }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Menu = UI::DropdownMenu::MakeState();
            Combo = UI::ComboBox::MakeState();
            Multi = UI::MultiSelect::MakeState();
            Tree = UI::TreeSelect::MakeState();
            Palette = UI::CommandPalette::MakeState();
            AllowRing = FocusedSuppressed = false;
            FocusedName = nullptr;
        }

        static void Shutdown()
        {
            UI::DropdownMenu::ReleaseState(Menu);
            UI::ComboBox::ReleaseState(Combo);
            UI::MultiSelect::ReleaseState(Multi);
            UI::TreeSelect::ReleaseState(Tree);
            UI::CommandPalette::ReleaseState(Palette);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(16)).Gap(8));
            const UI::Button::Result menuBtn = UI::Button::Build(S("open_menu"), SString_Literal(frame, S("Menu")));
            if (menuBtn.Activated()) UI::DropdownMenu::Open(Menu);
            UI::ComboBox::BuildTrigger(S("combo"), Combo, { .ItemCount = 2, .LabelAt = LabelAt }, UI::ComboBox::TriggerOptions{}.Width(UI::SizePixels(180)));
            UI::MultiSelect::Build(S("multi"), Multi, { .ItemCount = 2, .LabelAt = LabelAt }, UI::MultiSelect::Options{}.Width(UI::SizePixels(180)));
            UI::TreeSelect::Build(S("tree"), Tree, { .Nodes = Nodes, .NodeCount = 2, .LabelAt = LabelAt }, UI::TreeSelect::Options{}.Width(UI::SizePixels(180)));
            if (UI::Button::Build(S("open_palette"), SString_Literal(frame, S("Palette"))).Activated()) UI::CommandPalette::Open(Palette);
            UI::EndContainer();

            UI::DropdownMenu::Options menuOpts = {};
            if (AllowRing) menuOpts.SuppressKeyboardFocusRing(false);
            UI::DropdownMenu::Begin(S("menu"), Menu, UI::DropdownMenu::Params::FromResult(menuBtn), menuOpts);
            UI::DropdownMenu::BuildItem(S("m1"), Menu, SString_Literal(frame, S("One")));
            UI::DropdownMenu::End(Menu);

            UI::ListPopupOptions comboOpts = {};
            if (AllowRing) comboOpts.SuppressKeyboardFocusRing(false);
            UI::ComboBox::Begin(S("combo_flyout"), Combo, comboOpts);
            for (i64 i = UI::ComboBox::FirstVisibleRow(Combo); i < UI::ComboBox::LastVisibleRow(Combo); ++i) UI::ComboBox::BuildItem(Combo, i, LabelAt(i, nullptr));
            UI::ComboBox::End(Combo);

            UI::CommandPalette::Options paletteOpts = {};
            if (AllowRing) paletteOpts.SuppressKeyboardFocusRing(false);
            UI::CommandPalette::Begin(S("palette"), Palette, { .Rows = { Rows, 2 } }, paletteOpts);
            if (UI::CommandPalette::AcceptsContent(Palette))
            {
                UI::ListView::State* list = UI::CommandPalette::List(Palette);
                for (i64 i = 0; i < UI::ListView::VisibleRowCount(list); ++i)
                {
                    const i64 row = UI::ListView::VisibleRowIndex(list, i);
                    UI::ListView::BeginRow(list, row);
                    UI::Text(S("label"), LabelAt(row, nullptr));
                    UI::ListView::EndRow(list);
                }
            }
            UI::CommandPalette::End(Palette);

            const UI::KeyboardFocusInfo focus = UI::GetKeyboardFocus();
            const UI::Element* target = focus.TargetID.IsValid() ? UI::GetElement(focus.TargetID) : nullptr;
            FocusedName = target ? UI::GetElementIDText(target->ID) : nullptr;
            FocusedSuppressed = target && target->Behavior.SuppressKeyboardFocusRing;
        }
    };

    void PickerFlyouts_LargerPanelRadius_KeepEndRowsInsideCorners()
    {
        Session* app = OpenFor<PopupFocusRingApp>();
        Automation::Engine* engine = app->Engine;
        DO(engine, "prefer theme dark --wait");
        DO(engine, "click combo --wait");
        const auto initial = QueryBox(engine, S("__row:1"));
        const i32 initialInset = initial.X - QueryBox(engine, S("combo_flyout")).X;

        auto theme = UI::Theme::GetBuiltInDark();
        theme.Radii.Panel = 32;
        CHECK(UI::Theme::Set(UI::Theme::Dark, theme, false));
        DO(engine, "step 2");
        auto checkRows = [&](const SChar* popup) {
            const auto panel = QueryBox(engine, popup);
            const auto first = QueryBox(engine, S("__row:1"));
            const auto last = QueryBox(engine, S("__row:2"));
            const i32 inset = first.X - panel.X;
            CHECK(inset == initialInset && first.Radius > initial.Radius);
            CHECK(inset + first.Radius == panel.Radius && last.Radius == first.Radius);
            CHECK(first.Height == initial.Height && last.Height == initial.Height);
            CHECK(first.Y == panel.Y + inset && last.Y + last.Height + inset == panel.Y + panel.Height);
            DO(engine, "key escape --wait");
        };
        checkRows(S("combo_flyout"));
        DO(engine, "click multi --wait");
        checkRows(S("multi_flyout"));
        UI::TreeSelect::ExpandAll(PopupFocusRingApp::Tree);
        DO(engine, "click tree --wait");
        checkRows(S("tree_flyout"));

        CHECK(UI::Theme::Set(UI::Theme::Dark, UI::Theme::GetBuiltInDark(), false));
        CHECK(UI::Settings::SetRoundnessPercent(50));
        DO(engine, "click combo --wait");
        CHECK(QueryBox(engine, S("__row:1")).Radius + initialInset == QueryBox(engine, S("combo_flyout")).Radius);
        UI::Settings::SetRoundedCornersEnabled(false);
        DO(engine, "step 2");
        const auto square = QueryBox(engine, S("__row:1"));
        CHECK(square.Radius == 0 && square.X == QueryBox(engine, S("combo_flyout")).X + initialInset);
        Close(app);
    }

    void Popup_DefaultFocus_SuppressesRingUnlessEnabled()
    {
        Session* app = OpenFor<PopupFocusRingApp>({ 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");

        auto CheckPopup = [&](const SChar* openCmd, const SChar* expectedID, bool supportsOptIn)
        {
            Do(engine, openCmd, __LINE__);
            CHECK(PopupFocusRingApp::FocusedName && !SStr_Compare(PopupFocusRingApp::FocusedName, expectedID));
            CHECK(PopupFocusRingApp::FocusedSuppressed);
            if (supportsOptIn)
            {
                PopupFocusRingApp::AllowRing = true;
                DO(engine, "step 2");
                CHECK(PopupFocusRingApp::FocusedName && !SStr_Compare(PopupFocusRingApp::FocusedName, expectedID));
                CHECK(!PopupFocusRingApp::FocusedSuppressed);
                PopupFocusRingApp::AllowRing = false;
            }
            DO(engine, "key escape --wait");
        };

        CheckPopup(S("click open_menu --wait"), S("__dm_content"), true);
        CheckPopup(S("click combo --wait"), S("__lv_scroll_content"), true);
        CheckPopup(S("click multi --wait"), S("__lv_scroll_content"), false);
        CheckPopup(S("click tree --wait"), S("__tv_scroll_content"), false);
        UI::TreeSelect::Close(PopupFocusRingApp::Tree);
        DO(engine, "step 2");
        DO(engine, "click open_palette --wait");
        const u64 filterX = QueryBorderDim(engine, S("__cp_filter"), S("x"))
            + QueryBorderDim(engine, S("__cp_filter"), S("width")) / 2;
        const u64 filterBottom = QueryBorderDim(engine, S("__cp_filter"), S("y"))
            + QueryBorderDim(engine, S("__cp_filter"), S("height")) - 1;
        auto SampleFilterEdge = [&]()
        {
            SChar cmd[64];
            SStr_Format(cmd, S("ink --at %llu,%llu"), (unsigned long long)filterX, (unsigned long long)filterBottom);
            const Json::Value* c = Json::Get(Automation::Result(Automation::Run(engine, cmd)), S("color"));
            u64 h = 0;
            for (const SChar* s = c && Json::IsString(c) ? Json::AsString(c) : S(""); *s; ++s) h = h * 31 + (u64)*s;
            return h;
        };
        const u64 suppressedEdge = SampleFilterEdge();
        PopupFocusRingApp::AllowRing = true;
        DO(engine, "step 2");
        const u64 focusedEdge = SampleFilterEdge();
        CHECK(suppressedEdge != focusedEdge);
        PopupFocusRingApp::AllowRing = false;
        DO(engine, "step 2");
        CHECK(SampleFilterEdge() == suppressedEdge);
        CheckPopup(S("key tab --wait"), S("__lv_scroll_content"), true);

        Close(app);
    }
}
