#include "tests/ui/support.h"
#include "loopui/ui/components/controls/accordion.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/components/controls/toolbar.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    struct LayoutPresetApp
    {
        static inline UI::Accordion::State* Multi = nullptr;
        static inline UI::Accordion::State* Single = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Multi = UI::Accordion::MakeState();
            Single = UI::Accordion::MakeState();
            UI::Accordion::SetExpanded(Multi, 1, true);
            UI::Accordion::SetExpanded(Multi, 2, true);
            UI::Accordion::SetExpanded(Single, 3, true);
            UI::Accordion::SetExpanded(Single, 4, true);
        }

        static void Shutdown()
        {
            UI::Accordion::ReleaseState(Multi);
            UI::Accordion::ReleaseState(Single);
        }

        static void BuildAccordion(const SChar* id, UI::Accordion::State* state, u64 firstKey, const UI::Accordion::Options& options)
        {
            SArena* frame = UI::GetArena();
            UI::Accordion::Begin(id, state, options);
            for (u64 key = firstKey; key < firstKey + 2; ++key)
            {
                UI::Accordion::BeginItem(state, key);
                UI::Accordion::BuildHeader(state, SString_Literal(frame, S("Section")));
                if (UI::Accordion::AcceptsContent(state)) UI::Text(S("body"), SString_Literal(frame, S("Body")));
                UI::Accordion::EndItem(state);
            }
            UI::Accordion::End(state);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            {
                BuildAccordion(S("multi"), Multi, 1, UI::Accordion::Options{}.AllowMultiple());
                BuildAccordion(S("single"), Single, 3, {});

                UI::StatusBar::Begin(S("small_bar"));
                UI::StatusBar::BuildItem(S("small_item"), SString_Literal(frame, S("Item")));
                UI::StatusBar::Text(S("ellipsized"), SString_Literal(frame, S("Status")));
                UI::StatusBar::Text(S("clipped"), SString_Literal(frame, S("Status")), UI::TextOptions{}.TextOverflow(Renderer::TextOverflow::Hidden));
                UI::StatusBar::End();

                UI::StatusBar::Begin(S("large_bar"), UI::StatusBar::Options{}.Size(UI::ComponentSize::Large));
                UI::StatusBar::BuildItem(S("large_item"), SString_Literal(frame, S("Item")));
                UI::StatusBar::End();

                UI::BeginContainer(S("tall_view"), UI::ElementOptions{}.Width(UI::SizePixels(100)).Height(UI::SizePixels(40)).FlexShrink(0).Overflow(UI::Overflow::Scroll));
                UI::BeginContainer(S("tall"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFit()).Column().Reverse());
                for (const SChar* id : { S("tall_first"), S("tall_second") })
                {
                    UI::BeginContainer(id, UI::ElementOptions{}.Width(UI::SizePixels(10)).Height(UI::SizePixels(40000)).FlexShrink(0));
                    UI::EndContainer();
                }
                UI::EndContainer();
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void Layout_ControlPresets_ApplyExpansionSpacingAndOverflow()
    {
        Session* app = OpenFor<LayoutPresetApp>();

        DO(app->Engine, "assert multi.expandedCount == 2");
        DO(app->Engine, "assert single.expandedCount == 1");
        DO(app->Engine, "assert __item:3.expanded == false");
        DO(app->Engine, "assert __item:4.expanded == true");
        const u64 contentBorderTop = QueryNumber(app->Engine, S("query --path root/multi/__item:1/__clip/__content --fields geometry.border"), { S("geometry"), S("border"), S("y") });
        const u64 contentInnerTop = QueryNumber(app->Engine, S("query --path root/multi/__item:1/__clip/__content --fields geometry.content"), { S("geometry"), S("content"), S("y") });
        CHECK(contentBorderTop != UINT64_MAX && contentInnerTop != UINT64_MAX && contentInnerTop > contentBorderTop);

        DO(app->Engine, "assert ellipsized.overflow == ellipsis");
        DO(app->Engine, "assert clipped.overflow == hidden");
        const u64 smallGap = QueryNumber(app->Engine, S("query small_item --fields layout.columnGap"), { S("layout"), S("columnGap") });
        const u64 largeGap = QueryNumber(app->Engine, S("query large_item --fields layout.columnGap"), { S("layout"), S("columnGap") });
        CHECK(smallGap != UINT64_MAX && largeGap != UINT64_MAX && largeGap > smallGap);

        const u64 tallTop = QueryBorderDim(app->Engine, S("tall"), S("y"));
        const u64 firstTop = QueryBorderDim(app->Engine, S("tall_first"), S("y"));
        const u64 secondTop = QueryBorderDim(app->Engine, S("tall_second"), S("y"));
        CHECK(firstTop == tallTop + 40000 && secondTop == tallTop);
        Close(app);
    }

    struct AccordionOwnedHeadersApp
    {
        static inline UI::Accordion::State* Owned = nullptr;
        static inline bool Open = false;
        static inline u32 Toggles = 0;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Owned = UI::Accordion::MakeState();
            Open = false;
            Toggles = 0;
        }

        static void Shutdown() { UI::Accordion::ReleaseState(Owned); }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))));
            {
                UI::Accordion::Begin(S("owned"), Owned,
                    UI::Accordion::Options{}.Bare().AllowMultiple().Dividers(false).Instant().Content(UI::ElementOptions{}.Padding(UI::Padding(0)).Gap(0)));
                const UI::ElementOptions header = UI::ElementOptions{}.Height(UI::SizePixels(24)).MinHeight(UI::SizePixels(0)).Padding(UI::Padding(0));

                UI::Accordion::BeginItem(Owned, 1);
                CHECK(!UI::Accordion::AcceptsContent(Owned));
                UI::Accordion::BeginHeader(Owned, UI::Accordion::ItemOptions{ header }.Expanded(Open));
                UI::Text(S("owned_title"), SString_Literal(frame, S("Owned")));
                UI::Accordion::Chevron(Owned);
                UI::Accordion::EndHeader(Owned);
                CHECK(UI::Accordion::AcceptsContent(Owned) == Open);
                if (UI::Accordion::AcceptsContent(Owned)) UI::MakeElement(S("owned_body"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(40)));
                if (UI::Accordion::EndItem(Owned).Toggled)
                {
                    Open = !Open;
                    ++Toggles;
                }

                UI::Accordion::BeginItem(Owned, 2);
                UI::Accordion::BeginHeader(Owned, UI::Accordion::ItemOptions{ header }.Static());
                UI::Text(S("static_title"), SString_Literal(frame, S("Static")));
                UI::Accordion::Chevron(Owned);
                UI::Accordion::EndHeader(Owned);
                if (UI::Accordion::AcceptsContent(Owned)) UI::MakeElement(S("static_body"), UI::ElementOptions{}.Height(UI::SizePixels(40)));
                UI::Accordion::EndItem(Owned);
                UI::Accordion::End(Owned);
            }
            UI::EndContainer();
        }
    };

    void Accordion_ControlledHeaders_ReportOnlyEnabledToggles()
    {
        using App = AccordionOwnedHeadersApp;
        Session* app = OpenFor<App>({ 640, 480 }, false);

        DO(app->Engine, "wait");
        DO(app->Engine, "assert __item:1.expanded == false");
        DO(app->Engine, "assert --path root/owned/__item:2/__header .behavior.clickable == false");
        CHECK(QueryCount(app->Engine, S("query __chevron")) == 1);
        CHECK(QueryCount(app->Engine, S("query static_body")) == 0);
        const u64 headerHeight = QueryNumber(app->Engine, S("query --path root/owned/__item:1/__header --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(headerHeight == 24);
        const u64 itemTop = QueryBorderDim(app->Engine, S("__item:2"), S("y"));
        const u64 staticTop = QueryNumber(app->Engine, S("query --path root/owned/__item:2/__header --fields geometry.border"), { S("geometry"), S("border"), S("y") });
        CHECK(itemTop != UINT64_MAX && itemTop > 0 && itemTop == staticTop);

        DO(app->Engine, "click --path root/owned/__item:1/__header");
        u32 frames = 0;
        while (frames < 4 && QueryCount(app->Engine, S("query owned_body")) == 0)
        {
            DO(app->Engine, "wait --frames 1");
            ++frames;
        }
        CHECK(frames < 4);
        const u64 clipHeight = QueryNumber(app->Engine, S("query --path root/owned/__item:1/__clip --fields geometry.border"), { S("geometry"), S("border"), S("height") });
        CHECK(clipHeight == 40);
        DO(app->Engine, "assert __item:1.expanded == true");
        CHECK(App::Toggles == 1 && App::Open);
        CHECK(!UI::Accordion::IsExpanded(App::Owned, 1));

        FAILS(app->Engine, "click --path root/owned/__item:2/__header", "unsupported_target");
        DO(app->Engine, "wait");
        CHECK(App::Toggles == 1);
        CHECK(QueryCount(app->Engine, S("query static_body")) == 0);
        Close(app);
    }

    struct AccordionNestedFocusApp
    {
        static inline UI::Accordion::State* Outer = nullptr;
        static inline UI::Accordion::State* Inner = nullptr;
        static inline UI::TextInput::State* Field = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Outer = UI::Accordion::MakeState();
            Inner = UI::Accordion::MakeState();
            Field = UI::TextInput::MakeState(64);
            UI::Accordion::SetExpanded(Outer, 1, true);
        }

        static void Shutdown()
        {
            UI::Accordion::ReleaseState(Outer);
            UI::Accordion::ReleaseState(Inner);
            UI::TextInput::ReleaseState(Field);
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Padding(UI::Padding(UI::Sp(16))).Gap(UI::Sp(8)));
            UI::Accordion::Begin(S("outer"), Outer, UI::Accordion::Options{}.Bare().Instant());
            UI::Accordion::BeginItem(Outer, 1);
            UI::Accordion::BuildHeader(Outer, SString_Literal(frame, S("Group")));
            if (UI::Accordion::AcceptsContent(Outer))
            {
                UI::Accordion::Begin(S("inner"), Inner, UI::Accordion::Options{}.Bare().Instant());
                UI::Accordion::BeginItem(Inner, 2);
                UI::Accordion::BuildHeader(Inner, SString_Literal(frame, S("Tool")));
                if (UI::Accordion::AcceptsContent(Inner))
                {
                    UI::MakeElement(S("inner_body"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(40)));
                }
                UI::Accordion::EndItem(Inner);
                UI::Accordion::End(Inner);
            }
            UI::Accordion::EndItem(Outer);
            UI::Accordion::End(Outer);
            UI::TextInput::Build(S("field"), Field, UI::TextInput::Options{}.Width(UI::SizePixels(240)));
            UI::EndContainer();
        }
    };

    void Accordion_NestedContent_ReleasesFocusToOutsideField()
    {
        using App = AccordionNestedFocusApp;
        Session* app = OpenFor<App>();

        DO(app->Engine, "wait");
        DO(app->Engine, "click --path root/outer/__item:1/__clip/__content/inner/__item:2/__header --wait");
        CHECK(QueryCount(app->Engine, S("query inner_body")) == 1);
        DO(app->Engine, "click field --wait");
        DO(app->Engine, "wait --frames 2");
        CHECK(UI::TextInput::IsFocused(App::Field));
        DO(app->Engine, "type field typed --wait");
        CHECK(!SStr_Compare(SString_Cstr(UI::TextInput::Text(App::Field)), S("typed")));
        Close(app);
    }
}
