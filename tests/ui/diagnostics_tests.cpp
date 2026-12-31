#include "tests/ui/support.h"
#include "harness/diagnostics.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/toggle.h"
#include "loopui/ui/components/composites/collections/tree_view.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/overlays/tooltip.h"
#include "loopui/ui/components/primitives/text.h"

namespace UiTests
{
    static const SChar* Member(const Json::Value* object, const SChar* name)
    {
        const Json::Value* value = object && Json::IsObject(object) ? Json::Get(object, name) : nullptr;
        return value && Json::IsString(value) ? Json::AsString(value) : S("");
    }

    static u32 MemberNumber(const Json::Value* object, const SChar* name)
    {
        const Json::Value* value = object && Json::IsObject(object) ? Json::Get(object, name) : nullptr;
        return value ? Json::AsUInt(value) : 0;
    }

    static const Json::Value* Item(const Json::Value& array, u32 index)
    {
        return Json::IsArray(&array) && index < array.ArrayValue.Count ? &array.ArrayValue.Items[index] : nullptr;
    }

    void BuildDiagnostics_MixedToolOutput_ExtractsErrorsWarningsAndNotes()
    {
        const char* output = "[1/3] Building CXX object a.obj\n"
                             "FAILED: [code=1] a.obj \n"
                             "C:\\clang-cl.exe -c -- C:\\repo\\src\\a.cpp(1,1): error: in the command line\n"
                             "C:\\repo\\src\\a.cpp(12,5): warning: unused variable 'x' [-Wunused-variable]\r\n"
                             "   12 | int x;\n"
                             "      |     ^\n"
                             "C:\\repo\\src\\a.cpp(14,3): error: call to 'F' is ambiguous\n"
                             "C:\\repo\\src\\a.cpp(3,6): note: candidate function\n"
                             "In file included from /repo/src/b.cpp:1:\n"
                             "/repo/include/c.h:7:10: fatal error: 'd.h' file not found\n"
                             "C:\\repo\\src\\a.cpp(12,5): warning: unused variable 'x' [-Wunused-variable]\n"
                             "C:\\other\\e.cpp(40): error C2065: 'y': undeclared identifier\n"
                             "f.obj : error LNK2019: unresolved external symbol G referenced in function H\n"
                             "LINK : fatal error LNK1120: 1 unresolved externals\n"
                             "lld-link: error: undefined symbol: K\n"
                             ">>> referenced by C:\\repo\\src\\k.cpp:9\n"
                             ">>>               k.obj:(L)\n"
                             "clang: error: linker command failed with exit code 1 (use -v to see invocation)\n"
                             "CMake Error at src/CMakeLists.txt:5 (add_executable):\n"
                             "  Cannot find source file:\n"
                             "\n"
                             "    missing.cpp\n"
                             "\n"
                             "-- Generating done\n"
                             "ninja: build stopped: subcommand failed.\n";
        const SArenaTemp arena = SArena_BeginScratch();
        const u32 length = (u32)strlen(output);
        const Harness::BuildDiagnostics all = Harness::ReadDiagnostics(arena.Arena, output, length, S("C:\\repo"), 20);
        CHECK(all.ErrorCount == 7 && all.Errors.ArrayValue.Count == 7);
        CHECK(all.WarningCount == 1 && all.Warnings.ArrayValue.Count == 1);

        const Json::Value* warning = Item(all.Warnings, 0);
        CHECK(!SStr_Compare(Member(warning, S("file")), S("src/a.cpp")) && MemberNumber(warning, S("line")) == 12 && MemberNumber(warning, S("column")) == 5);
        CHECK(!SStr_Compare(Member(warning, S("message")), S("unused variable 'x'")) && !SStr_Compare(Member(warning, S("flag")), S("-Wunused-variable")));

        const Json::Value* ambiguous = Item(all.Errors, 0);
        const Json::Value* notes = ambiguous ? Json::Get(ambiguous, S("notes")) : nullptr;
        CHECK(MemberNumber(ambiguous, S("line")) == 14 && notes && Json::IsArray(notes) && notes->ArrayValue.Count == 1);
        CHECK(notes && MemberNumber(Item(*notes, 0), S("line")) == 3 && !SStr_Compare(Member(Item(*notes, 0), S("message")), S("candidate function")));

        const Json::Value* header = Item(all.Errors, 1);
        CHECK(!SStr_Compare(Member(header, S("file")), S("/repo/include/c.h")) && MemberNumber(header, S("line")) == 7 && MemberNumber(header, S("column")) == 10);
        CHECK(!SStr_Compare(Member(header, S("message")), S("'d.h' file not found")));

        const Json::Value* msvc = Item(all.Errors, 2);
        CHECK(!SStr_Compare(Member(msvc, S("file")), S("C:/other/e.cpp")) && MemberNumber(msvc, S("line")) == 40 && !MemberNumber(msvc, S("column")));
        CHECK(!SStr_Compare(Member(msvc, S("code")), S("C2065")) && !SStr_Compare(Member(msvc, S("message")), S("'y': undeclared identifier")));

        const Json::Value* unresolved = Item(all.Errors, 3);
        CHECK(!SStr_Compare(Member(unresolved, S("tool")), S("f.obj")) && !SStr_Compare(Member(unresolved, S("code")), S("LNK2019")));
        CHECK(!SStr_Compare(Member(Item(all.Errors, 4), S("tool")), S("LINK")));

        const Json::Value* undefined = Item(all.Errors, 5);
        const Json::Value* detail = undefined ? Json::Get(undefined, S("detail")) : nullptr;
        CHECK(!SStr_Compare(Member(undefined, S("tool")), S("lld-link")) && !SStr_Compare(Member(undefined, S("file")), S("src/k.cpp")));
        CHECK(MemberNumber(undefined, S("line")) == 9 && detail && Json::IsArray(detail) && detail->ArrayValue.Count == 2);

        const Json::Value* cmake = Item(all.Errors, 6);
        CHECK(!SStr_Compare(Member(cmake, S("file")), S("src/CMakeLists.txt")) && MemberNumber(cmake, S("line")) == 5);
        CHECK(!SStr_Compare(Member(cmake, S("message")), S("Cannot find source file: missing.cpp")));

        const Harness::BuildDiagnostics few = Harness::ReadDiagnostics(arena.Arena, output, length, S("C:\\repo"), 2);
        CHECK(few.ErrorCount == 7 && few.Errors.ArrayValue.Count == 2);
        const Harness::BuildDiagnostics none = Harness::ReadDiagnostics(arena.Arena, "ninja: no work to do.\n", 22, nullptr, 20);
        CHECK(!none.ErrorCount && !none.WarningCount);
        SArena_EndScratch(arena);
    }

    struct HarnessLayoutDiagnosticsApp
    {
        static inline bool IncludeBroken = false;
        static inline UI::TreeView::State* Tree = nullptr;

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            IncludeBroken = false;
            Tree = UI::TreeView::MakeState();
        }

        static void Shutdown()
        {
            UI::TreeView::ReleaseState(Tree);
            Tree = nullptr;
        }

        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Padding(UI::Padding(16)).Gap(8));
            {
                const UI::Button::Result btn = UI::Button::Build(S("action"), SString_Literal(frame, S("Action")));
                UI::Tooltip::Build(S("action_tip"), btn, SString_Literal(frame, S("Helpful tip")));

                static UI::TreeView::Node nodes[] = {
                    { 1, 0, true },
                    { 2, 1, false },
                    { 3, 0, false },
                };
                UI::TreeView::Params params = {};
                params.Nodes = nodes;
                params.NodeCount = 3;
                params.NodesRevision = 1;
                params.ForceExpanded = true;
                UI::TreeView::Begin(S("tree"), Tree, params, UI::TreeView::Options{}.Width(UI::SizePixels(240)).Height(UI::SizePixels(120)));
                for (i64 row = UI::TreeView::FirstVisibleRow(Tree); row < UI::TreeView::LastVisibleRow(Tree); ++row)
                {
                    UI::TreeView::BeginRow(Tree, row);
                    SChar label[24];
                    SStr_Format(label, S("Node %llu"), (unsigned long long)UI::TreeView::Row(Tree, row).NodeID);
                    UI::Text(S("label"), SString_FromCStr(frame, label));
                    UI::TreeView::EndRow(Tree);
                }
                UI::TreeView::End(Tree);

                if (IncludeBroken)
                {
                    UI::BeginContainer(S("fit_parent"), UI::ElementOptions{}.Width(UI::SizeFit()).Height(UI::SizeFit()));
                    UI::MakeElement(S("collapsed"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));
                    UI::EndContainer();

                    UI::BeginContainer(S("hidden_box"),
                        UI::ElementOptions{}.Width(UI::SizePixels(120)).Height(UI::SizePixels(40)).Column().Overflow(UI::Overflow::Hidden));
                    UI::MakeElement(S("hidden_clipped"), UI::ElementOptions{}.Width(UI::SizePixels(100)).Height(UI::SizePixels(90)));
                    UI::EndContainer();

                    UI::BeginContainer(S("vscroll_only"),
                        UI::ElementOptions{}.Width(UI::SizePixels(100)).Height(UI::SizePixels(60)).Column().Overflow(UI::Overflow::Auto));
                    UI::BeginContainer(S("vscroll_col"), UI::ElementOptions{}.Width(UI::SizePixels(80)).Height(UI::SizePixels(160)).Column());
                    UI::MakeElement(S("vscroll_zero"), UI::ElementOptions{}.Width(UI::SizeFit()).Height(UI::SizeFit()));
                    UI::EndContainer();
                    UI::MakeElement(S("x_clipped"),
                        UI::ElementOptions{}.Position(UI::Position::Absolute).Inset(UI::Inset(0, UI::InsetAuto, UI::InsetAuto, -40)).Width(UI::SizePixels(80)).Height(UI::SizePixels(20)));
                    UI::EndContainer();
                }
            }
            UI::EndContainer();
        }
    };

    void Harness_LayoutDiagnostics_IgnoreIntentionalZeroSizes()
    {
        Session* app = OpenFor<HarnessLayoutDiagnosticsApp>({ 640, 480 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");
        CHECK(QueryCount(engine, S("query --diagnostics")) == 0);

        HarnessLayoutDiagnosticsApp::IncludeBroken = true;
        DO(engine, "step 2");
        const Json::Value* flagged = Automation::Result(Automation::Run(engine, S("query --diagnostics --fields diagnostics")));
        CHECK(flagged && Json::IsArray(flagged) && flagged->ArrayValue.Count >= 4);
        bool foundCollapsed = false, foundHiddenClip = false, foundCrossAxisClip = false, foundScrolledZero = false;
        for (u32 i = 0; flagged && Json::IsArray(flagged) && i < flagged->ArrayValue.Count; ++i)
        {
            const Json::Value* id = Json::Get(&flagged->ArrayValue.Items[i], S("id"));
            if (!id || !Json::IsString(id)) continue;
            if (!SStr_Compare(Json::AsString(id), S("fit_parent"))) foundCollapsed = true;
            if (!SStr_Compare(Json::AsString(id), S("hidden_clipped"))) foundHiddenClip = true;
            if (!SStr_Compare(Json::AsString(id), S("x_clipped"))) foundCrossAxisClip = true;
            if (!SStr_Compare(Json::AsString(id), S("vscroll_zero"))) foundScrolledZero = true;
        }
        CHECK(foundCollapsed && foundHiddenClip && foundCrossAxisClip && foundScrolledZero);
        Close(app);
    }

    struct HarnessTargetGuidanceApp
    {
        static inline bool On = true;
        static inline u32 TopClicks = 0;
        static inline u32 BottomClicks = 0;
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column().Gap(8).Padding(UI::Padding(8)));
            {
                UI::Text(S("plain_label"), SString_Literal(frame, S("Non-interactive heading")));
                UI::Button::Build(S("nav_tab_0"), SString_Literal(frame, S("Controls")));
                UI::Button::Build(S("disabled_btn"), SString_Literal(frame, S("Disabled")), UI::Button::Options{}.Disabled(true));
                UI::Button::Build(S("hidden_btn"), SString_Literal(frame, S("Hidden")), UI::Button::Options{}.Opacity(0.0f));
                UI::Toggle::Build(S("toggle_sw"), On, SString_Literal(frame, S("On")));

                UI::BeginContainer(S("scroller"),
                    UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(120)).Column().Gap(8).Padding(UI::Padding(12)).Overflow(UI::Overflow::Auto));
                {
                    if (UI::Button::Build(S("top_btn"), SString_Literal(frame, S("Top Action"))).Activated()) ++TopClicks;
                    UI::BeginContainer(S("inner_scroller"),
                        UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(90)).FlexShrink(0.0f).Column().Overflow(UI::Overflow::Auto));
                    {
                        UI::BeginContainer(S("inner_spacer"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(300)));
                        UI::EndContainer();
                    }
                    UI::EndContainer();
                    UI::BeginContainer(S("spacer"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(360)));
                    UI::EndContainer();
                    if (UI::Button::Build(S("bottom_btn"), SString_Literal(frame, S("Bottom Action"))).Activated()) ++BottomClicks;
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }
    };

    void Harness_InteractiveQueries_ReportTargetAndScrollGuidance()
    {
        HarnessTargetGuidanceApp::On = true;
        HarnessTargetGuidanceApp::TopClicks = 0;
        HarnessTargetGuidanceApp::BottomClicks = 0;
        Session* app = OpenFor<HarnessTargetGuidanceApp>({ 480, 360 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "step 2");

        {
            const Json::Value& exactName = FAILS(engine, "click Controls", "missing_target");
            const Json::Value* sug = ErrorDetail(exactName, S("suggestions"));
            CHECK(sug && Json::IsArray(sug) && sug->ArrayValue.Count >= 1
                && IsText(Json::Get(&sug->ArrayValue.Items[0], S("id")), S("nav_tab_0"))
                && IsText(Json::Get(&sug->ArrayValue.Items[0], S("name")), S("Controls")));

            const Json::Value& fuzzyName = FAILS(engine, "click nav_controls", "missing_target");
            const Json::Value* fuzzySug = ErrorDetail(fuzzyName, S("suggestions"));
            bool foundNav = false;
            for (u32 i = 0; fuzzySug && Json::IsArray(fuzzySug) && i < fuzzySug->ArrayValue.Count; ++i)
                if (IsText(Json::Get(&fuzzySug->ArrayValue.Items[i], S("id")), S("nav_tab_0"))) foundNav = true;
            CHECK(foundNav);

            const Json::Value& nearType = DO(engine, "query --type butt");
            const Json::Value* nearResult = Automation::Result(nearType);
            const Json::Value* nearHint = Json::Get(&nearType, S("hint"));
            const Json::Value* nearSugs = nearHint ? Json::Get(nearHint, S("typeSuggestions")) : nullptr;
            CHECK(nearResult && Json::IsArray(nearResult) && nearResult->ArrayValue.Count == 0
                && nearSugs && Json::IsArray(nearSugs) && nearSugs->ArrayValue.Count >= 1
                && IsText(&nearSugs->ArrayValue.Items[0], S("button")));

            const Json::Value& unknownType = DO(engine, "query --type nonexistent_widget_xyz");
            const Json::Value* unknownHint = Json::Get(&unknownType, S("hint"));
            const Json::Value* mounted = unknownHint ? Json::Get(unknownHint, S("mountedTypes")) : nullptr;
            bool hasButton = false, hasToggle = false;
            for (u32 i = 0; mounted && Json::IsArray(mounted) && i < mounted->ArrayValue.Count; ++i)
            {
                if (IsText(&mounted->ArrayValue.Items[i], S("button"))) hasButton = true;
                if (IsText(&mounted->ArrayValue.Items[i], S("toggle"))) hasToggle = true;
            }
            CHECK(hasButton && hasToggle);

            const Json::Value& exactType = DO(engine, "query --type button");
            CHECK(!Json::Get(&exactType, S("hint")));

            const Json::Value& missingType = FAILS(engine, "click --type butt", "missing_target");
            const Json::Value* missingTypeSug = ErrorDetail(missingType, S("typeSuggestions"));
            CHECK(missingTypeSug && Json::IsArray(missingTypeSug) && missingTypeSug->ArrayValue.Count >= 1
                && IsText(&missingTypeSug->ArrayValue.Items[0], S("button")));

            const Json::Value& missingUnknownType = FAILS(engine, "click --type nonexistent_widget_xyz", "missing_target");
            const Json::Value* missingMounted = ErrorDetail(missingUnknownType, S("mountedTypes"));
            CHECK(missingMounted && Json::IsArray(missingMounted) && missingMounted->ArrayValue.Count >= 2);

            CHECK(QueryCount(engine, S("query --diagnostics")) == 0);
        }

        {
            const Json::Value* items = Automation::Result(DO(engine, "query --interactive"));
            CHECK(items && Json::IsArray(items) && items->ArrayValue.Count >= 5);
            bool foundPlain = false, foundHidden = false, foundNav = false, foundDisabled = false;
            bool foundClipped = false, foundScroller = false, foundToggle = false;
            for (u32 i = 0; i < items->ArrayValue.Count; ++i)
            {
                const Json::Value& item = items->ArrayValue.Items[i];
                const Json::Value* id = Json::Get(&item, S("id"));
                if (IsText(id, S("plain_label"))) foundPlain = true;
                if (IsText(id, S("hidden_btn"))) foundHidden = true;
                if (IsText(id, S("nav_tab_0"))) foundNav = IsText(Json::Get(&item, S("name")), S("Controls"));
                if (IsText(id, S("disabled_btn"))) foundDisabled = Json::AsBool(Json::Get(&item, S("disabled")));
                if (IsText(id, S("bottom_btn"))) foundClipped = Json::AsBool(Json::Get(&item, S("clipped")));
                if (IsText(id, S("scroller"))) foundScroller = Json::AsBool(Json::Get(&item, S("scrollable")));
                if (IsText(id, S("toggle_sw"))) foundToggle = Json::AsBool(Json::Get(&item, S("on")));
            }
            CHECK(!foundPlain && !foundHidden && foundNav && foundDisabled && foundClipped && foundScroller && foundToggle);

            const Json::Value* scoped = Automation::Result(DO(engine, "query scroller --interactive"));
            bool scopedHasBottom = false, scopedHasNav = false;
            for (u32 i = 0; scoped && Json::IsArray(scoped) && i < scoped->ArrayValue.Count; ++i)
            {
                const Json::Value* id = Json::Get(&scoped->ArrayValue.Items[i], S("id"));
                if (IsText(id, S("bottom_btn"))) scopedHasBottom = true;
                if (IsText(id, S("nav_tab_0"))) scopedHasNav = true;
            }
            CHECK(scopedHasBottom && !scopedHasNav);

            const Json::Value* projected = Automation::Result(DO(engine, "query scroller --interactive --fields type"));
            CHECK(projected && Json::IsArray(projected) && projected->ArrayValue.Count >= 2
                && Json::Get(&projected->ArrayValue.Items[0], S("type"))
                && !Json::Get(&projected->ArrayValue.Items[0], S("path")));
        }

        {
            const Json::Value& clippedDown = FAILS(engine, "click bottom_btn", "clipped_target");
            const Json::Value* border = ErrorDetail(clippedDown, S("border"));
            const Json::Value* scrollTarget = ErrorDetail(clippedDown, S("scrollTarget"));
            const Json::Value* scrollDelta = ErrorDetail(clippedDown, S("scrollDelta"));
            CHECK(border && Json::IsObject(border) && Json::AsNumber(Json::Get(border, S("height"))) > 0);
            CHECK(scrollTarget && IsText(Json::Get(scrollTarget, S("id")), S("scroller")));
            const i32 dyDown = scrollDelta ? (i32)Json::AsNumber(Json::Get(scrollDelta, S("y"))) : 0;
            CHECK(dyDown > 0);

            SChar scrollCmd[128];
            SStr_Format(scrollCmd, S("scroll scroller --by 0,%d --unit pixel --wait"), dyDown);
            CHECK(Automation::Succeeded(Automation::Run(engine, scrollCmd)));
            DO(engine, "click bottom_btn");
            CHECK(HarnessTargetGuidanceApp::BottomClicks == 1);

            const Json::Value& clippedUp = FAILS(engine, "click top_btn", "clipped_target");
            const Json::Value* scrollTargetUp = ErrorDetail(clippedUp, S("scrollTarget"));
            const Json::Value* scrollDeltaUp = ErrorDetail(clippedUp, S("scrollDelta"));
            CHECK(scrollTargetUp && IsText(Json::Get(scrollTargetUp, S("id")), S("scroller")));
            const i32 dyUp = scrollDeltaUp ? (i32)Json::AsNumber(Json::Get(scrollDeltaUp, S("y"))) : 0;
            CHECK(dyUp < 0);

            SStr_Format(scrollCmd, S("scroll scroller --by 0,%d --unit pixel --wait"), dyUp);
            CHECK(Automation::Succeeded(Automation::Run(engine, scrollCmd)));
            DO(engine, "click top_btn");
            CHECK(HarnessTargetGuidanceApp::TopClicks == 1);

            const Json::Value* intoDown = Automation::Result(DO(engine, "scroll --into-view bottom_btn --wait"));
            CHECK(intoDown && Json::AsBool(Json::Get(intoDown, S("scrolled")))
                && Json::AsNumber(Json::Get(Json::Get(intoDown, S("delta")), S("y"))) > 0);
            DO(engine, "assert inner_scroller scroll.y == 0");
            DO(engine, "click bottom_btn");
            CHECK(HarnessTargetGuidanceApp::BottomClicks == 2);

            const Json::Value* alreadyVisible = Automation::Result(DO(engine, "scroll --into-view bottom_btn"));
            CHECK(alreadyVisible && !Json::AsBool(Json::Get(alreadyVisible, S("scrolled")))
                && Json::AsNumber(Json::Get(Json::Get(alreadyVisible, S("delta")), S("y"))) == 0);

            const Json::Value* intoUp = Automation::Result(DO(engine, "scroll --into-view top_btn --wait"));
            CHECK(intoUp && Json::AsBool(Json::Get(intoUp, S("scrolled")))
                && Json::AsNumber(Json::Get(Json::Get(intoUp, S("delta")), S("y"))) < 0);
            DO(engine, "click top_btn");
            CHECK(HarnessTargetGuidanceApp::TopClicks == 2);

            DO(engine, "scroll scroller down 300 --wait");
            DO(engine, "assert scroller scroll.y >= 300");
            DO(engine, "scroll scroller up 300 --wait");
            DO(engine, "assert scroller scroll.y == 0");
            DO(engine, "scroll scroller down --wait");
            DO(engine, "assert scroller scroll.y > 0");
            DO(engine, "scroll scroller up 1000 --wait");
            DO(engine, "assert scroller scroll.y == 0");

            DO(engine, "prefer scale 1.9 --wait");
            const i32 clipBottom = QueryBorderBox(engine, S("scroller")).Bottom - UI::ToPhysical(12);
            SStr_Format(scrollCmd, S("scroll scroller --by 0,%g --wait"),
                UI::ToLogical((f32)(QueryBorderBox(engine, S("inner_scroller")).Bottom - clipBottom)));
            Do(engine, scrollCmd, __LINE__);
            CHECK(QueryBorderBox(engine, S("inner_scroller")).Bottom == clipBottom);
            const Json::Value* flush = Automation::Result(DO(engine, "scroll --into-view inner_scroller"));
            CHECK(flush && !Json::AsBool(Json::Get(flush, S("scrolled"))));
            DO(engine, "prefer scale 1 --wait");

            FAILS(engine, "scroll --into-view bottom_btn --by 0,10", "invalid_arguments");
            FAILS(engine, "scroll scroller down --by 0,10", "invalid_arguments");
            FAILS(engine, "scroll scroller sideways", "invalid_arguments");
            FAILS(engine, "scroll scroller down -5", "invalid_arguments");

            const Json::Value* resized = Automation::Result(DO(engine, "resize 480x360 --wait"));
            CHECK(resized && Json::AsNumber(Json::Get(resized, S("width"))) == 480
                && Json::AsNumber(Json::Get(resized, S("height"))) == 360);
            DO(engine, "pointer move 10,20");
            DO(engine, "pointer down 10,20");
            DO(engine, "pointer up 10,20");
            DO(engine, "touch down 1 20,30");
            DO(engine, "touch move 1 25,35");
            DO(engine, "touch up 1 25,35");
            FAILS(engine, "resize 480", "invalid_arguments");
            FAILS(engine, "resize 480 360", "invalid_arguments");
            FAILS(engine, "resize 480.5x360", "invalid_arguments");
            FAILS(engine, "screenshot --reference missing.png --origin 1.5,2", "invalid_arguments");
            DO(engine, "pointer move 10.25,0.5");
            for (const SChar* line : { S("pointer move 1.,2"), S("pointer move .5,2"), S("pointer move 1e3,2"),
                     S("pointer move nan,2"), S("pointer move +1,2"), S("pointer move 1.5x,2") })
                Fails(engine, line, S("invalid_arguments"), __LINE__);
            FAILS(engine, "pointer move 10", "invalid_arguments");
            FAILS(engine, "pointer move 10 20", "invalid_arguments");
            FAILS(engine, "touch down 1 20", "invalid_arguments");
            FAILS(engine, "touch down 1 20 30", "invalid_arguments");
            FAILS(engine, "scroll scroller --y 10", "invalid_arguments");
            FAILS(engine, "scroll scroller --x 10", "invalid_arguments");

            const Json::Value* prefWait = Automation::Result(DO(engine, "prefer --wait"));
            CHECK(prefWait && Json::AsBool(Json::Get(prefWait, S("settled"))));
            const Json::Value* clockWait = Automation::Result(DO(engine, "clock --wait"));
            CHECK(clockWait && Json::AsBool(Json::Get(clockWait, S("settled"))));

            LoopTest::TempDir shotDir(S("ref_err"));
            CHECK(shotDir.Ready);
            SChar outPng[FileSystem::MaxPathLength];
            SChar missingPng[FileSystem::MaxPathLength];
            SChar badPng[FileSystem::MaxPathLength];
            shotDir.Join(S("out.png"), outPng, FileSystem::MaxPathLength);
            shotDir.Join(S("missing.png"), missingPng, FileSystem::MaxPathLength);
            shotDir.Join(S("bad.png"), badPng, FileSystem::MaxPathLength);
            const u8 garbage[] = { 'n', 'o', 't', 'p', 'n', 'g' };
            CHECK(FileSystem::WriteEntireFileAtomic(badPng, garbage, sizeof(garbage)));

            SChar shotCmd[FileSystem::MaxPathLength * 3];
            SStr_Format(shotCmd, S("screenshot --out '%s' --reference '%s'"), outPng, missingPng);
            const Json::Value& missingRef = Fails(engine, shotCmd, S("unreadable_file"), __LINE__);
            CHECK(ErrorDetail(missingRef, S("path")) != nullptr);

            SStr_Format(shotCmd, S("screenshot --out '%s' --reference '%s'"), outPng, badPng);
            const Json::Value& badRef = Fails(engine, shotCmd, S("invalid_image"), __LINE__);
            CHECK(ErrorDetail(badRef, S("path")) != nullptr);

            const Json::Value& badFields = DO(engine, "query scroller --depth 0 --fields id,rect,visible");
            const Json::Value* fieldHint = Json::Get(&badFields, S("hint"));
            const Json::Value* unknownFields = fieldHint ? Json::Get(fieldHint, S("unknownFields")) : nullptr;
            const Json::Value* availFields = fieldHint ? Json::Get(fieldHint, S("availableFields")) : nullptr;
            CHECK(unknownFields && Json::IsArray(unknownFields) && unknownFields->ArrayValue.Count == 2);
            CHECK(availFields && Json::IsArray(availFields) && availFields->ArrayValue.Count >= 10);
            const Json::Value& goodFields = DO(engine, "query scroller --depth 0 --fields id,geometry.border");
            CHECK(!Json::Get(&goodFields, S("hint")));

            const Json::Value* scopedInteractive = Automation::Result(DO(engine, "query --interactive --in scroller"));
            CHECK(scopedInteractive && Json::IsArray(scopedInteractive) && scopedInteractive->ArrayValue.Count >= 2);

            const Json::Value& scopedMiss = FAILS(engine, "click --in scroller bottom_b", "missing_target");
            const Json::Value* scopedSugs = ErrorDetail(scopedMiss, S("suggestions"));
            CHECK(scopedSugs && Json::IsArray(scopedSugs) && scopedSugs->ArrayValue.Count == 1
                && IsText(Json::Get(&scopedSugs->ArrayValue.Items[0], S("id")), S("bottom_btn")));
            DO(engine, "assert --in scroller bottom_btn");
            DO(engine, "assert --in scroller bottom_btn type == button");
            DO(engine, "scroll --in scroller --into-view bottom_btn");
            DO(engine, "perf --in scroller bottom_btn text.shaped >= 0");
            FAILS(engine, "assert --in scroller", "invalid_arguments");
            FAILS(engine, "click --in scroller --id bottom_btn bottom_btn", "invalid_arguments");

            const Json::Value& badResize = FAILS(engine, "resize 800 600", "invalid_arguments");
            const Json::Value* badResizeMsg = ErrorDetail(badResize, S("message"));
            CHECK(badResizeMsg && Json::IsString(badResizeMsg) && Contains(Json::AsString(badResizeMsg), S("WxH")));
        }

        Close(app);
    }
}
