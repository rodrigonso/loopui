#include "tests/ui/support.h"
#include "loopui/platform/icons/icons_internal.h"
#include "loopui/platform/image/image.h"
#include "loopui/ui/components/controls/checkbox.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/pickers/combo_box.h"

namespace UiTests
{
    struct IconCatalogNativeMappingsApp
    {
        static constexpr u32 Columns = 16;
        static constexpr u16 CellSize = 32;

        static void Build()
        {
            UI::BeginContainer(S("icons"), UI::ElementOptions{}.Width(UI::SizeFill()).Row().FlexWrap());
            const auto cell = UI::IconOptions{}.Width(UI::SizePixels(CellSize)).Height(UI::SizePixels(CellSize)).FontSize(18);
            for (u32 i = 1; i < (u32)Icons::Id::Count; ++i)
            {
                const auto id = (Icons::Id)i;
                UI::Icon(Icons::GetName(id), id, cell);
            }
            UI::EndContainer();
        }
    };

    void IconCatalog_NativeMappings_RenderVisibleInk()
    {
        using App = IconCatalogNativeMappingsApp;
        constexpr u32 rows = ((u32)Icons::Id::Count - 1 + App::Columns - 1) / App::Columns;
        Session* app = OpenFor<App>({ App::Columns * App::CellSize, rows * App::CellSize });
        DO(app->Engine, "wait");
        for (u32 i = 1; i < (u32)Icons::Id::Count; ++i)
        {
            const auto id = (Icons::Id)i;
            if (Icons::Resolve(id).Kind == Icons::SymbolKind::None) continue;
            const SChar* name = Icons::GetName(id);
            SChar command[128];
            SStr_Format(command, S("ink %s"), name);
            const auto* ink = Automation::Result(Do(app->Engine, command, __LINE__));
            if (!CHECK(Json::IsObject(Json::Get(ink, S("bounds")))))
            {
                char label[128];
                label[SStr_ToUtf8(name, SStr_Length(name), label, sizeof(label) - 1)] = 0;
                printf("Missing native icon: %s\n", label);
            }
        }
        Close(app);
    }

    struct IconCatalogOverrideApp
    {
        struct Changes
        {
            void (*Begin)();
            void (*Build)();
            void (*End)();
        };

        static inline UI::ComboBox::State* Combo = nullptr;
        static inline Changes Next = {};

        static Font::Family Family() { return Icons::Resolve(Icons::InCatalog(Icons::FirstAppCatalog, 'W')).Glyph.Family; }

        template <u32 Codepoint>
        static Icons::Symbol Chevron(u32 value)
        {
            return value == (u32)Icons::Id::ChevronDown ? Icons::Glyph{ Font::SystemUI, Codepoint } : Icons::Symbol{};
        }

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Combo = UI::ComboBox::MakeState();
            Next = {};
            Icons::RegisterCatalog(Icons::FirstAppCatalog, Font::SystemUI);
        }

        static void Begin() { if (Next.Begin) Next.Begin(); }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Start));
            UI::ComboBox::BuildTrigger(S("picker"), Combo, {}, UI::ComboBox::TriggerOptions{}.Width(UI::SizePixels(160)));
            UI::ComboBox::Begin(S("popup"), Combo);
            UI::ComboBox::End(Combo);
            if (Next.Build) Next.Build();
            UI::Icon(S("fallback"), Icons::Id::Save);
            UI::Icon(S("custom"), Icons::InCatalog(Icons::FirstAppCatalog, 'W'));
            const auto box = UI::IconOptions{}.Width(UI::SizePixels(48)).Height(UI::SizePixels(48)).FontSize(32);
            UI::Icon(S("sample"), Icons::Id::ChevronDown, box);
            UI::Icon(S("reference"), Icons::Glyph{ Font::SystemUI, 'W' }, box);
            UI::EndContainer();
        }

        static void End()
        {
            if (Next.End) Next.End();
            Next = {};
        }

        static void Shutdown() { UI::ComboBox::ReleaseState(Combo); }
    };

    void IconCatalog_SemanticOverrides_InvalidateLayoutOnChange()
    {
        using App = IconCatalogOverrideApp;
        Session* app = OpenFor<App>();
        auto width = [&](const SChar* id) { return QueryBorderDim(app->Engine, id, S("width")); };
        auto matchesReference = [&] { return RenderedBoxesEqual(app, S("sample"), S("reference")); };
        constexpr const SChar* chevron = S("__icon --in picker");
        DO(app->Engine, "wait");
        const u64 native = width(chevron);
        const u64 save = width(S("fallback"));
        const u64 wide = width(S("custom"));
        CHECK(native && save && wide);
        DO(app->Engine, "assert reference.icon == glyph:0x57");

        DO(app->Engine, "perf --reset");
        App::Next.Build = [] { Icons::RegisterCatalog(Icons::SemanticCatalog, App::Chevron<'i'>); };
        DO(app->Engine, "wait --frames 1");
        CHECK(width(chevron) == native);
        DO(app->Engine, "perf requested.layout == 1");
        DO(app->Engine, "wait");
        const u64 narrow = width(chevron);
        CHECK(narrow > 0 && narrow < wide);
        CHECK(width(S("fallback")) == save && width(S("custom")) == wide);
        DO(app->Engine, "assert --in picker --id __icon .icon == ChevronDown");

        DO(app->Engine, "perf --reset");
        App::Next.Build = []
        {
            Icons::RegisterCatalog(Icons::SemanticCatalog, nullptr);
            Icons::RegisterCatalog(Icons::SemanticCatalog, App::Chevron<'i'>);
        };
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "perf requested.layout == 0");
        CHECK(width(chevron) == narrow);

        App::Next.Build = [] { Icons::RegisterCatalog(Icons::SemanticCatalog, Font::SystemUI); };
        DO(app->Engine, "wait --frames 2");
        DO(app->Engine, "perf requested.layout == 0");
        CHECK(width(chevron) == narrow);

        App::Next.Begin = [] { Icons::RegisterCatalog(Icons::SemanticCatalog, App::Chevron<'W'>); };
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "perf requested.layout == 0");
        CHECK(width(chevron) == wide);
        CHECK(Json::IsObject(Json::Get(Automation::Result(DO(app->Engine, "ink sample")), S("bounds"))));
        CHECK(matchesReference());

        App::Next.End = [] { Icons::RegisterCatalog(Icons::SemanticCatalog, App::Chevron<'i'>); };
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "perf requested.layout == 1");
        CHECK(width(chevron) == wide && matchesReference());
        DO(app->Engine, "wait");
        CHECK(width(chevron) == narrow && !matchesReference());

        App::Next.Build = [] { Icons::RegisterCatalog(Icons::SemanticCatalog, nullptr); };
        DO(app->Engine, "wait --frames 2");
        CHECK(width(chevron) == native);
        Close(app);
    }

    void IconCatalog_FamilyChanges_ApplyAfterBuild()
    {
        using App = IconCatalogOverrideApp;
        Session* app = OpenFor<App>();
        DO(app->Engine, "wait");
        const u64 wide = QueryBorderDim(app->Engine, S("custom"), S("width"));

        Icons::RegisterCatalog(Icons::FirstAppCatalog, Font::Monospace);
        App::Next.Build = []
        {
            SChar name[] = S("MissingIconFamily, system-ui");
            Icons::RegisterCatalog(Icons::FirstAppCatalog, Font::FamilyOf(name));
            name[0] = 0;
            CHECK(App::Family() == Font::Monospace);
        };
        DO(app->Engine, "wait --frames 1");
        CHECK(App::Family() == Font::FamilyOf(S("MissingIconFamily, system-ui")));
        DO(app->Engine, "wait");
        CHECK(QueryBorderDim(app->Engine, S("custom"), S("width")) == wide);

        DO(app->Engine, "perf --reset");
        App::Next.Build = []
        {
            Icons::RegisterCatalog(Icons::FirstAppCatalog, Font::FamilyOf(S("MissingIconFamily, system-ui")));
            Icons::RegisterCatalog(Icons::FirstAppCatalog, Font::Family{});
        };
        DO(app->Engine, "wait --frames 1");
        DO(app->Engine, "perf requested.layout == 0");
        CHECK(App::Family() == Font::FamilyOf(S("MissingIconFamily, system-ui")));

        App::Next.Build = [] { Icons::RegisterCatalog(Icons::FirstAppCatalog, nullptr); };
        DO(app->Engine, "wait --frames 2");
        CHECK(QueryBorderDim(app->Engine, S("custom"), S("width")) == 0);
        App::Next.Build = [] { Icons::RegisterCatalog(Icons::FirstAppCatalog, Font::SystemUI); };
        DO(app->Engine, "wait --frames 2");
        CHECK(QueryBorderDim(app->Engine, S("custom"), S("width")) == wide);
        Close(app);
    }

    struct IconImageSourceApp
    {
        static inline Image::Handle Bitmap = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            const byte pixels[] = { 255, 0, 0, 255, 255, 0, 0, 255, 0, 0, 255, 255, 0, 0, 255, 255 };
            Bitmap = Image::LoadFromPixels({ 4, 1, 16, pixels, Image::PixelFormat::RGBA8Premultiplied }).Image;
            CHECK(Image::IsValid(Bitmap));
            Icons::RegisterCatalog(Icons::SemanticCatalog, [](u32 value) -> Icons::Symbol
            {
                if (value == (u32)Icons::Id::Save || value == (u32)Icons::Id::Remove) return Icons::Image{ Bitmap };
                return {};
            });
        }

        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Start).FontSize(20));
            UI::Icon(S("direct"), Icons::Image{ Bitmap });
            UI::Icon(S("semantic"), Icons::Id::Save);
            const auto sample = UI::ElementOptions{}.Width(UI::SizePixels(96)).Height(UI::SizePixels(48))
                .AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center);
            UI::BeginContainer(S("indicator"), sample);
            UI::Checkbox::Build(S("mixed"), UI::Checkbox::CheckState::Indeterminate);
            UI::EndContainer();
            UI::BeginContainer(S("constrained"), sample);
            UI::Icon(S("short"), Icons::Id::Save, UI::IconOptions{}.Width(UI::SizePixels(32)).Height(UI::SizePixels(6)));
            UI::EndContainer();
            UI::EndContainer();
        }

        static void Shutdown() { Image::Release(&Bitmap); }
    };

    void Icon_ImageSource_PreservesAspectRatioAndInk()
    {
        Session* app = OpenFor<IconImageSourceApp>();
        DO(app->Engine, "wait");
        DO(app->Engine, "assert direct.icon == image");
        DO(app->Engine, "assert semantic.icon == Save");
        CHECK(QueryBorderDim(app->Engine, S("semantic"), S("width")) == 80);
        CHECK(Json::IsObject(Json::Get(Automation::Result(DO(app->Engine, "ink semantic")), S("bounds"))));
        CHECK(RenderedBoxesEqual(app, S("direct"), S("semantic")));

        const u64 boxSize = QueryNumber(app->Engine, S("query mixed --fields data"), { S("data"), S("boxSize") });
        const auto* indicator = Json::Get(Automation::Result(DO(app->Engine, "ink indicator")), S("bounds"));
        CHECK(boxSize > 0 && Json::AsUInt(Json::Get(indicator, S("width"))) == boxSize);
        const auto* constrained = Json::Get(Automation::Result(DO(app->Engine, "ink constrained")), S("bounds"));
        CHECK(Json::AsUInt(Json::Get(constrained, S("width"))) == 24);
        CHECK(Json::AsUInt(Json::Get(constrained, S("height"))) == 6);
        Close(app);
    }

    struct IconDisplayScaleApp
    {
        static void Build()
        {
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().AlignItems(UI::AlignItems::Start).Padding(UI::Padding(20)).FontSize(16));
            UI::Icon(S("glyph"), Icons::Icon(Icons::Id::Save));
            UI::EndContainer();
        }
    };

    void Icon_DisplayScaleChange_PreservesLogicalSize()
    {
        Session* app = OpenFor<IconDisplayScaleApp>();
        DO(app->Engine, "wait --frames 2");
        auto Measure = [&](u64* boxWidth, u64* inkWidth)
        {
            *boxWidth = QueryBorderDim(app->Engine, S("glyph"), S("width"));
            const Json::Value* ink = Automation::Result(Automation::Run(app->Engine, S("ink glyph")));
            *inkWidth = Json::AsUInt(Json::Get(Json::Get(ink, S("bounds")), S("width")), 0);
        };
        u64 box1 = 0, ink1 = 0, box2 = 0, ink2 = 0;
        Measure(&box1, &ink1);
        DO(app->Engine, "prefer scale 2 --wait");
        Measure(&box2, &ink2);
        CHECK(box1 > 0 && box1 <= 24 && ink1 > 0 && ink1 <= 24);
        CHECK(box2 + 1 >= box1 && box2 <= box1 + 1);
        CHECK(ink2 + 1 >= ink1 && ink2 <= ink1 + 1);
        Close(app);
    }

    struct IconCenteringApp
    {
        static void Build()
        {
            UI::BeginContainer(S("root"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Padding(UI::Padding(16)).Gap(16));
            {
                UI::Icon(S("close_icon"), UI::IconId::Close, UI::IconOptions{}.Width(UI::SizePixels(64)).Height(UI::SizePixels(64)).FontSize(48));
                UI::Icon(S("info_icon"), UI::IconId::Info, UI::IconOptions{}.Width(UI::SizePixels(64)).Height(UI::SizePixels(64)).FontSize(48));
                UI::Icon(S("remove_icon"), UI::IconId::Remove, UI::IconOptions{}.Width(UI::SizePixels(64)).Height(UI::SizePixels(64)).FontSize(48));
            }
            UI::EndContainer();
        }
    };

    void Icon_LargeGlyphs_CenterInkWithinOnePixel()
    {
        Session* app = OpenFor<IconCenteringApp>({ 320, 120 });
        DO(app->Engine, "wait --frames 2");

        const SChar* ids[] = { S("close_icon"), S("info_icon"), S("remove_icon") };
        for (const SChar* id : ids)
        {
            SChar q[64], inkCmd[64];
            SStr_Format(q, S("query %s --fields geometry.border"), id);
            SStr_Format(inkCmd, S("ink %s"), id);
            const i64 boxX = (i64)QueryNumber(app->Engine, q, { S("geometry"), S("border"), S("x") });
            const i64 boxY = (i64)QueryNumber(app->Engine, q, { S("geometry"), S("border"), S("y") });
            const i64 boxW = (i64)QueryNumber(app->Engine, q, { S("geometry"), S("border"), S("width") });
            const i64 boxH = (i64)QueryNumber(app->Engine, q, { S("geometry"), S("border"), S("height") });

            const Json::Value* bounds = Json::Get(Automation::Result(Automation::Run(app->Engine, inkCmd)), S("bounds"));
            CHECK(Json::IsObject(bounds));
            const i64 inkX = (i64)Json::AsUInt(Json::Get(bounds, S("x")), 0);
            const i64 inkY = (i64)Json::AsUInt(Json::Get(bounds, S("y")), 0);
            const i64 inkW = (i64)Json::AsUInt(Json::Get(bounds, S("width")), 0);
            const i64 inkH = (i64)Json::AsUInt(Json::Get(bounds, S("height")), 0);
            CHECK(inkW > 0 && inkH > 0);

            const i64 leftMargin = inkX - boxX;
            const i64 rightMargin = (boxX + boxW) - (inkX + inkW);
            const i64 topMargin = inkY - boxY;
            const i64 bottomMargin = (boxY + boxH) - (inkY + inkH);
            CHECK(leftMargin - rightMargin >= -1 && leftMargin - rightMargin <= 1);
            CHECK(topMargin - bottomMargin >= -1 && topMargin - bottomMargin <= 1);
        }

        Close(app);
    }
}
