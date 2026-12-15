#include "tests/ui/support.h"
#include "loopui/platform/renderer/renderer_internal.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/file_drop_zone.h"
#include "loopui/ui/components/controls/form_field.h"
#include "loopui/ui/components/controls/toggle.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/composites/fields/tag_input.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/controls/text_editor.h"
#include "loopui/ui/components/controls/text_input.h"
#include "loopui/ui/input/actions.h"

namespace UiTests
{
    struct FormUploadApp
    {
        static inline UI::TextInput::State* Email = nullptr;
        static inline bool HasError = false;
        static inline u32 BrowseClicks = 0;
        static inline u32 DirectBrowseClicks = 0;
        static inline u32 LastAccepted = 0;
        static inline u32 LastRejected = 0;
        static inline SChar LastAcceptedFile[64] = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            Email = UI::TextInput::MakeState(64);
            HasError = false;
            BrowseClicks = 0;
            DirectBrowseClicks = 0;
            LastAccepted = 0;
            LastRejected = 0;
            LastAcceptedFile[0] = 0;
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(Email);
            Email = nullptr;
        }

        static void Build()
        {
            using namespace UI;
            SArena* arena = GetArena();
            BeginContainer(S("root"), ElementOptions{}.Column().Width(SizeFill()).Height(SizeFill()).Padding(Padding(16)).Gap(12));

            if (Button::Build(S("toggle_err"), SString_Literal(arena, S("Toggle Error"))).Activated()) HasError = !HasError;

            FormField::Options fOpts = FormField::Options{}
                                         .Label(SString_Literal(arena, S("Email")))
                                         .HelperText(SString_Literal(arena, S("Work address")))
                                         .Required();
            if (HasError) fOpts.Status(ValidationState::Error).Message(SString_Literal(arena, S("Invalid email")));

            FormField::Begin(S("email_field"), fOpts);
            TextInput::Build(S("email_input"), Email,
                TextInput::Options{}.Width(SizeFill()).Status(HasError ? ValidationState::Error : ValidationState::None));
            FormField::End();

            FormField::Begin(S("horiz_field"),
                FormField::Options{}
                    .Label(SString_Literal(arena, S("Theme")))
                    .Horizontal()
                    .LabelWidth(SizePixels(100))
                    .HelperText(SString_Literal(arena, S("Applied immediately"))));
            Text(S("horiz_val"), SString_Literal(arena, S("Dark")));
            FormField::End();

            const FileDropZone::Result dz = FileDropZone::Build(S("drop_zone"),
                FileDropZone::Options{}
                    .Title(SString_Literal(arena, S("Drop images")))
                    .Description(SString_Literal(arena, S("PNG or JPG")))
                    .BrowseLabel(SString_Literal(arena, S("Browse...")))
                    .AcceptExtensions(SString_Literal(arena, S(".png, jpg"))));
            if (dz.BrowseClicked) BrowseClicks++;
            if (dz.Dropped())
            {
                LastAccepted = dz.FileCount;
                LastRejected = dz.RejectedCount;
                if (dz.FileCount > 0 && dz.Files) SStr_Copy(LastAcceptedFile, dz.Files[0]);
            }

            const FileDropZone::Result direct = FileDropZone::Build(S("direct_zone"),
                FileDropZone::Options{}.Title(SString_Literal(arena, S("Click or drop"))));
            if (direct.BrowseClicked) DirectBrowseClicks++;

            EndContainer();
        }
    };

    void FormField_FileUpload_ShowsValidationAndFiltersExtensions()
    {
        Session* app = OpenFor<FormUploadApp>({ 640, 560 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        DO(engine, "assert email_field.label == Email");
        DO(engine, "assert email_field.required == true");
        DO(engine, "assert email_field.status == none");
        DO(engine, "assert email_field.message == \"Work address\"");
        DO(engine, "assert horiz_field.horizontal == true");

        DO(engine, "click toggle_err --wait");
        DO(engine, "assert email_field.status == error");
        DO(engine, "assert email_field.message == \"Invalid email\"");

        DO(engine, "click __browse --in drop_zone --wait");
        CHECK(FormUploadApp::BrowseClicks == 1);
        DO(engine, "click direct_zone --wait");
        CHECK(FormUploadApp::DirectBrowseClicks == 1);

        DO(engine, "drop drop_zone --files C:/img/photo.PNG,C:/docs/readme.txt,C:/img/banner.jpg --hold");
        DO(engine, "assert drop_zone.dragActive == true");
        DO(engine, "assert drop_zone.dragOver == true");
        DO(engine, "drop drop_zone");
        CHECK(FormUploadApp::LastAccepted == 2);
        CHECK(FormUploadApp::LastRejected == 1);
        CHECK(SStr_Compare(FormUploadApp::LastAcceptedFile, S("C:/img/photo.PNG")) == 0);

        Close(app);
    }

    struct FieldSurfaceShadowApp
    {
        static inline UI::TextInput::State* OutlinedInput = nullptr;
        static inline UI::TextInput::State* TransparentInput = nullptr;
        static inline UI::TextEditor::State* BareEditor = nullptr;
        static inline UI::TagInput::State* BareTags = nullptr;
        static inline bool OptionsMergeOk = false;
        static inline bool ElementStylesOk = false;
        static inline Color BareEditorBorder = {};
        static inline Color BareTagsBorder = {};

        static void Initialize(SArena*, SArena*, const SChar*)
        {
            OutlinedInput = UI::TextInput::MakeState(64);
            TransparentInput = UI::TextInput::MakeState(64);
            BareEditor = UI::TextEditor::MakeState(256);
            BareTags = UI::TagInput::MakeState(8, 32);
            OptionsMergeOk = false;
            ElementStylesOk = false;
            BareEditorBorder = {};
            BareTagsBorder = {};
        }

        static void Shutdown()
        {
            UI::TextInput::ReleaseState(OutlinedInput);
            UI::TextInput::ReleaseState(TransparentInput);
            UI::TextEditor::ReleaseState(BareEditor);
            UI::TagInput::ReleaseState(BareTags);
        }

        static void Build()
        {
            const UI::Theme::ElevationShadow ctrlShadow = UI::Theme::Shadow(UI::Theme::Elevation::Control);
            const UI::ElementOptions opaqueDefaults = UI::ElementOptions{}
                                                          .BackgroundColor(Color(0x222229))
                                                          .BoxShadow(ctrlShadow);
            const UI::ElementOptions frostDefaults = UI::ElementOptions{}
                                                         .BackgroundColor(Color(0x1c1c23))
                                                         .Frost()
                                                         .BoxShadow(ctrlShadow);

            const UI::ElementOptions transparentMerged = UI::ElementOptions{}.BackgroundColor(Color{}).WithDefaults(opaqueDefaults);
            const UI::ElementOptions translucentMerged =
                UI::ElementOptions{}.BackgroundColor(Color(255, 255, 255, 40)).WithDefaults(opaqueDefaults);
            const UI::ElementOptions explicitShadowMerged =
                UI::ElementOptions{}.BackgroundColor(Color{}).BoxShadow(ctrlShadow).WithDefaults(opaqueDefaults);
            const UI::ElementOptions frostMerged = UI::ElementOptions{}.BackgroundColor(Color{}).WithDefaults(frostDefaults);
            const UI::ElementOptions opaqueMerged = UI::ElementOptions{}.WithDefaults(opaqueDefaults);

            OptionsMergeOk = !transparentMerged.Style.Shadow.Set
                && !translucentMerged.Style.Shadow.Set
                && explicitShadowMerged.Style.Shadow.Set
                && frostMerged.Style.Shadow.Set
                && opaqueMerged.Style.Shadow.Set;

            SArena* frame = UI::GetArena();
            const UI::Element* sec = nullptr;
            const UI::Element* outlined = nullptr;
            const UI::Element* transparent = nullptr;
            const UI::Element* bareEd = nullptr;
            const UI::Element* bareTg = nullptr;

            UI::BeginContainer(S("root"),
                UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizeFill())
                    .Column()
                    .Padding(UI::Padding(16))
                    .Gap(12)
                    .BackgroundColor(Color(200, 200, 200, 255)));
            {
                sec = UI::Button::Build(S("sec_btn"), SString_Literal(frame, S("Action")), UI::Button::Options{}.Secondary()).Box;
                outlined = UI::TextInput::Build(S("outlined_input"), OutlinedInput, UI::TextInput::Options{}.Width(UI::SizePixels(180))).Box;
                transparent = UI::TextInput::Build(S("transparent_input"), TransparentInput,
                    UI::TextInput::Options{}.Width(UI::SizePixels(180)).BackgroundColor(Color{}).Border(UI::Border(0)))
                                  .Box;
                bareEd = UI::TextEditor::Build(S("bare_editor"), BareEditor,
                    UI::TextEditor::Options{}.Bare().Width(UI::SizePixels(180)).Height(UI::SizePixels(44)))
                             .Box;
                bareTg = UI::TagInput::Build(S("bare_tags"), BareTags,
                    UI::TagInput::Options{}.Bare().Width(UI::SizePixels(180)))
                             .Box;

                UI::BeginContainer(S("shadow_cutout"),
                    UI::ElementOptions{}
                        .Width(UI::SizePixels(100))
                        .Height(UI::SizePixels(40))
                        .BackgroundColor(Color{})
                        .BorderRadius(UI::BorderRadius(6))
                        .BoxShadow(Renderer::ShadowStyle{ Color(0, 0, 0, 200), 8.0f, 0.0f, 4.0f, 0.0f }));
                UI::EndContainer();
            }
            UI::EndContainer();

            const Color surfaceControl = UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceControl);
            const bool expectControlShadow = surfaceControl.A == 255;
            ElementStylesOk = sec && outlined && transparent && bareEd && bareTg
                && sec->Style.BackgroundColor == surfaceControl && sec->Style.HasShadow == expectControlShadow
                && outlined->Style.BackgroundColor == surfaceControl && outlined->Style.HasShadow == expectControlShadow
                && transparent->Style.BackgroundColor.A == 0 && !transparent->Style.HasShadow
                && bareEd->Style.BackgroundColor.A == 0 && !bareEd->Style.HasShadow
                && bareTg->Style.BackgroundColor.A == 0 && !bareTg->Style.HasShadow;

            if (bareEd) BareEditorBorder = bareEd->Style.BorderColor;
            if (bareTg) BareTagsBorder = bareTg->Style.BorderColor;
        }
    };

    void Fields_BareSurfaces_ExcludeBordersAndInteriorShadows()
    {
        Session* app = OpenFor<FieldSurfaceShadowApp>({ 400, 360 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "wait --frames 2");

        CHECK(FieldSurfaceShadowApp::OptionsMergeOk);
        CHECK(FieldSurfaceShadowApp::ElementStylesOk);
        CHECK(FieldSurfaceShadowApp::BareEditorBorder.A == 0);
        CHECK(FieldSurfaceShadowApp::BareTagsBorder.A == 0);

        DO(engine, "click bare_editor --wait");
        CHECK(FieldSurfaceShadowApp::BareEditorBorder.A == 0);
        DO(engine, "click bare_tags --wait");
        CHECK(FieldSurfaceShadowApp::BareTagsBorder.A == 0);

        const u64 sx = QueryBorderDim(engine, S("shadow_cutout"), S("x"));
        const u64 sy = QueryBorderDim(engine, S("shadow_cutout"), S("y"));
        const u64 sw = QueryBorderDim(engine, S("shadow_cutout"), S("width"));
        const u64 sh = QueryBorderDim(engine, S("shadow_cutout"), S("height"));
        {
            const SArenaTemp readArena = SArena_BeginScratch();
            const Renderer::FramePixels frame = Host::Offscreen::ReadFrame(app->Host, { 0, 0, 400, 360 }, readArena.Arena);
            auto sampleR = [&](u64 x, u64 y) { return frame.Pixels[y * frame.Stride + x * 4 + 2]; };
            const u8 interior = sampleR(sx + sw / 2, sy + sh / 2);
            const u8 outsideShadow = sampleR(sx + sw / 2, sy + sh + 3);
            CHECK(interior >= 198 && interior <= 202);
            CHECK(outsideShadow < 170);
            SArena_EndScratch(readArena);
        }

        DO(engine, "prefer theme light --wait");
        CHECK(FieldSurfaceShadowApp::ElementStylesOk);

        Close(app);
    }

    struct ControlsEmphasizedChromeApp
    {
        static void Build()
        {
            SArena* frame = UI::GetArena();
            UI::BeginContainer(S("root"),
                UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row().Padding(UI::Padding(24)).Gap(16));
            {
                UI::Button::Build(S("primary"), SString_Literal(frame, S("Primary")), UI::Button::Options{}.Primary().Width(UI::SizePixels(120)));
                UI::Button::Build(S("danger"), SString_Literal(frame, S("Delete")), UI::Button::Options{}.Danger().Width(UI::SizePixels(120)));
                UI::Button::Build(S("ghost"), SString_Literal(frame, S("Ghost")), UI::Button::Options{}.Ghost().Width(UI::SizePixels(120)));
                UI::Toggle::Build(S("toggle_on"), true, SString_Literal(frame, S("On")));
            }
            UI::EndContainer();
        }
    };

    void Controls_EmphasizedChrome_PreservesContrastAcrossThemes()
    {
        Session* app = OpenFor<ControlsEmphasizedChromeApp>({ 560, 160 });
        Automation::Engine* engine = app->Engine;
        DO(engine, "prefer motion reduced --wait");
        DO(engine, "prefer theme dark --wait");

        auto lumaAt = [](const Renderer::FramePixels& frame, u64 x, u64 y) {
            const u8* px = frame.Pixels + y * frame.Stride + x * 4;
            return (i32)px[0] + (i32)px[1] + (i32)px[2];
        };

        auto boxOf = [&](const SChar* query) {
            struct Box { u64 X, Y, W, H; };
            return Box{
                QueryNumber(engine, query, { S("geometry"), S("border"), S("x") }),
                QueryNumber(engine, query, { S("geometry"), S("border"), S("y") }),
                QueryNumber(engine, query, { S("geometry"), S("border"), S("width") }),
                QueryNumber(engine, query, { S("geometry"), S("border"), S("height") }),
            };
        };

        const auto pBox = boxOf(S("query primary --fields geometry.border"));
        const auto dBox = boxOf(S("query danger --fields geometry.border"));
        const auto tBox = boxOf(S("query --path root/toggle_on/__toggle_track --fields geometry.border"));

        auto withFrame = [&](auto&& fn) {
            const SArenaTemp readArena = SArena_BeginScratch();
            fn(Host::Offscreen::ReadFrame(app->Host, { 0, 0, 560, 160 }, readArena.Arena));
            SArena_EndScratch(readArena);
        };

        i32 pRestMid = 0, dRestMid = 0, dRestEdge = 0, dtRest = 0;
        withFrame([&](const Renderer::FramePixels& frame) {
            pRestMid = lumaAt(frame, pBox.X + 12, pBox.Y + pBox.H / 2);
            CHECK(lumaAt(frame, pBox.X + pBox.W / 2, pBox.Y + 1) > pRestMid + 15);
            dRestMid = lumaAt(frame, dBox.X + 12, dBox.Y + dBox.H / 2);
            dRestEdge = lumaAt(frame, dBox.X + dBox.W / 2, dBox.Y);
            CHECK(dRestEdge > dRestMid + 20);
            CHECK(lumaAt(frame, dBox.X + dBox.W / 2, dBox.Y + 1) > dRestMid + 30);
            dtRest = lumaAt(frame, tBox.X + 6, tBox.Y + tBox.H / 2);
        });

        DO(engine, "hover primary --wait");
        withFrame([&](const Renderer::FramePixels& frame) { CHECK(lumaAt(frame, pBox.X + 12, pBox.Y + pBox.H / 2) < pRestMid - 30); });

        DO(engine, "hover danger --wait");
        withFrame([&](const Renderer::FramePixels& frame) {
            CHECK(lumaAt(frame, dBox.X + 12, dBox.Y + dBox.H / 2) > dRestMid + 15);
            CHECK(lumaAt(frame, dBox.X + dBox.W / 2, dBox.Y) > dRestEdge + 25);
        });

        DO(engine, "hover toggle_on --wait");
        withFrame([&](const Renderer::FramePixels& frame) { CHECK(lumaAt(frame, tBox.X + 6, tBox.Y + tBox.H / 2) < dtRest - 20); });

        DO(engine, "hover ghost --wait");
        DO(engine, "prefer theme light --wait");
        i32 lpRestMid = 0, ltRest = 0;
        withFrame([&](const Renderer::FramePixels& frame) {
            lpRestMid = lumaAt(frame, pBox.X + 12, pBox.Y + pBox.H / 2);
            CHECK(lumaAt(frame, pBox.X + pBox.W / 2, pBox.Y + 1) > lpRestMid + 40);
            const i32 ldRestMid = lumaAt(frame, dBox.X + 12, dBox.Y + dBox.H / 2);
            CHECK(lumaAt(frame, dBox.X + dBox.W / 2, dBox.Y) < ldRestMid - 10);
            CHECK(lumaAt(frame, dBox.X + dBox.W / 2, dBox.Y + 1) > ldRestMid + 40);
            ltRest = lumaAt(frame, tBox.X + 6, tBox.Y + tBox.H / 2);
        });

        DO(engine, "hover primary --wait");
        withFrame([&](const Renderer::FramePixels& frame) { CHECK(lumaAt(frame, pBox.X + 12, pBox.Y + pBox.H / 2) > lpRestMid + 30); });

        DO(engine, "hover toggle_on --wait");
        withFrame([&](const Renderer::FramePixels& frame) { CHECK(lumaAt(frame, tBox.X + 6, tBox.Y + tBox.H / 2) > ltRest + 20); });

        Close(app);
    }
}
