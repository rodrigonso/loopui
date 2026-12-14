#include "loopui/pch.h"
#include "harness/cli/gallery/state.h"

namespace Harness::Cli::GalleryApp
{
    namespace Foundations
    {
        struct State
        {
            GalleryHost* Host = nullptr;

            // Text page
            i32 TextScale = 2;
            i32 TextWeight = 1;
            i32 TextAlign = 0;
            i32 TextFamily = 0;
            i32 TextDecor = 0;
            bool TextItalic = false;
            bool TextEllipsis = false;
            bool TextSelectable = true;

            // Icons page
            UI::TextInput::State* IconSearch = nullptr;
            i32 IconSizeIdx = 1;
            i32 IconToneIdx = 0;
            Icons::Id SelectedIcon = Icons::Id::None;
        };

        State* g = nullptr;

        u32 FindOffset(const SChar* haystack, const SChar* needle)
        {
            const u32 hLen = SStr_Length(haystack);
            const u32 nLen = SStr_Length(needle);
            if (nLen == 0 || nLen > hLen) return 0;
            for (u32 i = 0; i <= hLen - nLen; i++)
            {
                bool match = true;
                for (u32 j = 0; j < nLen; j++)
                {
                    if (haystack[i + j] != needle[j])
                    {
                        match = false;
                        break;
                    }
                }
                if (match) return i;
            }
            return 0;
        }

        void Initialize(SArena* permanentArena, GalleryHost* host)
        {
            g = SArena_Push<State>(permanentArena);
            g->Host = host;
            g->IconSearch = UI::TextInput::MakeState(64);
        }

        void BuildTextPage()
        {
            StoryHeader(S("FOUNDATIONS"), S("Text"),
                S("Type scale, weights, decorations, alignment, overflow, OpenType figures, and selectable rich text."));

            UI::BeginContainer(S("txt_stage"), UI::ElementOptions{}
                                                   .Width(UI::SizeFill())
                                                   .MinHeight(UI::SizePixels(UI::Sp(132)))
                                                   .Column()
                                                   .JustifyContent(UI::JustifyContent::Center)
                                                   .Padding(UI::Padding(UI::Sp(28), UI::Sp(32)))
                                                   .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                                                   .BorderRadius(UI::BorderRadius(UI::Theme::PanelRadius()))
                                                   .Border(UI::Border(1))
                                                   .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle)));
            {
                static constexpr f32 kScales[] = {
                    UI::Theme::Type::Caption,
                    UI::Theme::Type::Small,
                    UI::Theme::Type::Body,
                    UI::Theme::Type::Large,
                    UI::Theme::Type::Title,
                };
                static constexpr Renderer::FontWeight kWeights[] = {
                    Renderer::FontWeight::Light,
                    Renderer::FontWeight::Regular,
                    Renderer::FontWeight::Medium,
                    Renderer::FontWeight::SemiBold,
                    Renderer::FontWeight::Bold,
                };
                static constexpr Renderer::TextAlign kAligns[] = {
                    Renderer::TextAlign::TopLeft,
                    Renderer::TextAlign::TopCenter,
                    Renderer::TextAlign::TopRight,
                };

                UI::TextOptions opts = UI::TextOptions{}
                                           .Width(UI::SizeFill())
                                           .FontSize(UI::Em(kScales[g->TextScale]))
                                           .FontWeight(kWeights[g->TextWeight])
                                           .TextAlign(kAligns[g->TextAlign])
                                           .TextWrap(UI::TextWrap::Wrap)
                                           .Italic(g->TextItalic)
                                           .Selectable(g->TextSelectable);
                if (g->TextFamily == 1) opts = opts.FontFamily(UI::Theme::MonoFontFamily());

                switch (g->TextDecor)
                {
                    case 1: opts = opts.Underline(); break;
                    case 2: opts = opts.WavyUnderline().DecorationColor(UI::Theme::GetColor(UI::Theme::ColorToken::Danger)); break;
                    case 3: opts = opts.DashedUnderline(); break;
                    case 4: opts = opts.DoubleUnderline().DecorationColor(UI::Theme::GetColor(UI::Theme::ColorToken::Accent)); break;
                    case 5: opts = opts.Strikethrough(); break;
                    default: break;
                }
                if (g->TextEllipsis) opts = opts.MaxLines(2).TextOverflow(Renderer::TextOverflow::Ellipsis);

                UI::Text(S("stage_text"),
                    Label(S("The quick brown fox jumps over the lazy dog. Crisp subpixel text shaping adapts automatically to your theme, display scale, and font family across Windows and macOS.")),
                    opts);
            }
            EndStage();

            BeginControls();
            {
                UI::BeginContainer(S("c_row1"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::L)));
                {
                    const SChar* scales[] = { S("Caption"), S("Small"), S("Body"), S("Large"), S("Title") };
                    const i32 ps = Segmented(S("ctrl_txt_scale"), scales, g->TextScale);
                    if (ps >= 0) g->TextScale = ps;

                    const SChar* weights[] = { S("Light"), S("Regular"), S("Medium"), S("SemiBold"), S("Bold") };
                    const i32 pw = Segmented(S("ctrl_txt_weight"), weights, g->TextWeight);
                    if (pw >= 0) g->TextWeight = pw;
                }
                UI::EndContainer();

                UI::BeginContainer(S("c_row2"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::L)));
                {
                    const SChar* aligns[] = { S("Left"), S("Center"), S("Right") };
                    const i32 pa = Segmented(S("ctrl_txt_align"), aligns, g->TextAlign);
                    if (pa >= 0) g->TextAlign = pa;

                    const SChar* families[] = { S("Sans"), S("Mono") };
                    const i32 pf = Segmented(S("ctrl_txt_fam"), families, g->TextFamily);
                    if (pf >= 0) g->TextFamily = pf;

                    const SChar* decors[] = { S("None"), S("Underline"), S("Wavy"), S("Dashed"), S("Double"), S("Strike") };
                    const i32 pd = Segmented(S("ctrl_txt_dec"), decors, g->TextDecor);
                    if (pd >= 0) g->TextDecor = pd;
                }
                UI::EndContainer();

                UI::BeginContainer(S("c_row3"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::L)));
                {
                    if (UI::Toggle::Build(S("ctrl_txt_it"), g->TextItalic, Label(S("Italic"))).Toggled) g->TextItalic = !g->TextItalic;
                    if (UI::Toggle::Build(S("ctrl_txt_el"), g->TextEllipsis, Label(S("Clamp to 2 lines (ellipsis)"))).Toggled) g->TextEllipsis = !g->TextEllipsis;
                    if (UI::Toggle::Build(S("ctrl_txt_sel"), g->TextSelectable, Label(S("Selectable"))).Toggled) g->TextSelectable = !g->TextSelectable;
                }
                UI::EndContainer();
            }
            EndControls();

            // Type scale specimen
            UI::BeginContainer(S("txt_scale_sec"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::M)));
            SectionLabel(S("txt_scale_lbl"), S("TYPE SCALE"));
            UI::BeginContainer(S("txt_scale_card"), UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Column()
                                                        .Gap(UI::Sp(UI::Theme::Spacing::M))
                                                        .Padding(UI::Padding(UI::Sp(20)))
                                                        .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                                                        .BorderRadius(UI::BorderRadius(UI::Theme::PanelRadius()))
                                                        .Border(UI::Border(1))
                                                        .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle)));
            {
                struct ScaleRow
                {
                    const SChar* Token;
                    f32 Em;
                    Renderer::FontWeight Weight;
                    const SChar* Sample;
                };
                const ScaleRow rows[] = {
                    { S("Title"),   UI::Theme::Type::Title,   Renderer::FontWeight::SemiBold, S("Native desktop interfaces") },
                    { S("Large"),   UI::Theme::Type::Large,   Renderer::FontWeight::Medium,   S("Section headings and lead copy") },
                    { S("Body"),    UI::Theme::Type::Body,    Renderer::FontWeight::Regular,  S("Default body text for controls, forms, and lists") },
                    { S("Small"),   UI::Theme::Type::Small,   Renderer::FontWeight::Regular,  S("Helper descriptions, secondary labels, and badges") },
                    { S("Caption"), UI::Theme::Type::Caption, Renderer::FontWeight::Regular,  S("Metadata, timestamps, and uppercase section eyebrows") },
                };
                for (u32 i = 0; i < 5; i++)
                {
                    if (i > 0) UI::Divider(UI::KeyedID(S("sc_div"), i));
                    UI::BeginContainer(UI::KeyedID(S("sc_row"), i), RowOptions().Gap(UI::Sp(UI::Theme::Spacing::L)));
                    {
                        SChar meta[48];
                        SStr_Format(meta, S("%s  %upx"), rows[i].Token, (u32)UI::Em(rows[i].Em));
                        UI::Text(S("meta"), Label(meta),
                            MutedText()
                                .Width(UI::SizePixels(UI::Sp(136)))
                                .FlexShrink(0)
                                .FontFamily(UI::Theme::MonoFontFamily())
                                .FontSize(UI::Em(UI::Theme::Type::Small)));
                        UI::Text(S("val"), Label(rows[i].Sample),
                            UI::TextOptions{}.FontSize(UI::Em(rows[i].Em)).FontWeight(rows[i].Weight));
                    }
                    UI::EndContainer();
                }
            }
            UI::EndContainer();
            UI::EndContainer();

            // Weights & semantic colors
            UI::BeginGrid(S("txt_spec_grid"), UI::GridOptions{}.Columns(2).Gap(UI::Sp(UI::Theme::Spacing::M)).Width(UI::SizeFill()));
            {
                UI::BeginContainer(S("txt_weights_card"), UI::ElementOptions{}
                                                              .Width(UI::SizeFill())
                                                              .Column()
                                                              .Gap(UI::Sp(UI::Theme::Spacing::S))
                                                              .Padding(UI::Padding(UI::Sp(20)))
                                                              .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                                                              .BorderRadius(UI::BorderRadius(UI::Theme::PanelRadius()))
                                                              .Border(UI::Border(1))
                                                              .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle)));
                {
                    SectionLabel(S("w_lbl"), S("FONT WEIGHTS"));
                    struct WeightRow
                    {
                        const SChar* Code;
                        const SChar* Name;
                        Renderer::FontWeight Weight;
                    };
                    const WeightRow weights[] = {
                        { S("100"), S("Thin"),       Renderer::FontWeight::Thin },
                        { S("300"), S("Light"),      Renderer::FontWeight::Light },
                        { S("400"), S("Regular"),    Renderer::FontWeight::Regular },
                        { S("500"), S("Medium"),     Renderer::FontWeight::Medium },
                        { S("600"), S("SemiBold"),   Renderer::FontWeight::SemiBold },
                        { S("700"), S("Bold"),       Renderer::FontWeight::Bold },
                        { S("800"), S("ExtraBold"),  Renderer::FontWeight::ExtraBold },
                        { S("900"), S("Black"),      Renderer::FontWeight::Black },
                    };
                    for (u32 i = 0; i < 8; i++)
                    {
                        UI::BeginContainer(UI::KeyedID(S("w_row"), i), RowOptions().Gap(UI::Sp(UI::Theme::Spacing::M)));
                        UI::Text(S("c"), Label(weights[i].Code),
                            MutedText().Width(UI::SizePixels(UI::Sp(36))).FontFamily(UI::Theme::MonoFontFamily()).FontSize(UI::Em(UI::Theme::Type::Small)));
                        UI::Text(S("n"), Label(weights[i].Name),
                            UI::TextOptions{}.FontWeight(weights[i].Weight).FontSize(UI::Em(UI::Theme::Type::Large)));
                        UI::EndContainer();
                    }
                }
                UI::EndContainer();

                UI::BeginContainer(S("txt_colors_card"), UI::ElementOptions{}
                                                             .Width(UI::SizeFill())
                                                             .Column()
                                                             .Gap(UI::Sp(UI::Theme::Spacing::S))
                                                             .Padding(UI::Padding(UI::Sp(20)))
                                                             .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                                                             .BorderRadius(UI::BorderRadius(UI::Theme::PanelRadius()))
                                                             .Border(UI::Border(1))
                                                             .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle)));
                {
                    SectionLabel(S("tc_lbl"), S("SEMANTIC TONES"));
                    struct ToneRow
                    {
                        const SChar* Name;
                        UI::Theme::ColorToken Token;
                    };
                    const ToneRow tones[] = {
                        { S("Text"),          UI::Theme::ColorToken::Text },
                        { S("TextSecondary"), UI::Theme::ColorToken::TextSecondary },
                        { S("TextMuted"),     UI::Theme::ColorToken::TextMuted },
                        { S("Accent"),        UI::Theme::ColorToken::Accent },
                        { S("Success"),       UI::Theme::ColorToken::Success },
                        { S("Warning"),       UI::Theme::ColorToken::Warning },
                        { S("Danger"),        UI::Theme::ColorToken::Danger },
                    };
                    for (u32 i = 0; i < 7; i++)
                    {
                        UI::Text(UI::KeyedID(S("tone"), i), Label(tones[i].Name),
                            UI::TextOptions{}.FontColor(UI::Theme::GetColor(tones[i].Token)));
                    }

                    UI::Divider(S("tc_div"));
                    SectionLabel(S("ot_lbl"), S("NUMERIC & MONO FEATURES"));
                    UI::Text(S("ot_tab1"), Label(S("Tabular:  1,111.11  /  8,888.88")),
                        UI::TextOptions{}.TabularNums().FontSize(UI::Em(UI::Theme::Type::Small)));
                    UI::Text(S("ot_tab2"), Label(S("Tabular:  0,420.09  /  9,012.34")),
                        UI::TextOptions{}.TabularNums().FontSize(UI::Em(UI::Theme::Type::Small)));
                    UI::Text(S("ot_zero"), Label(S("Slashed zero: 0x004F80  O0")),
                        SecondaryText().FontFamily(UI::Theme::MonoFontFamily()).SlashedZero().FontSize(UI::Em(UI::Theme::Type::Small)));
                }
                UI::EndContainer();
            }
            UI::EndGrid();

            // RichText showcase
            UI::BeginContainer(S("txt_rich_sec"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(UI::Sp(UI::Theme::Spacing::M)));
            SectionLabel(S("txt_rich_lbl"), S("RICH TEXT & INLINE SPANS"));
            UI::BeginContainer(S("txt_rich_card"), UI::ElementOptions{}
                                                       .Width(UI::SizeFill())
                                                       .Column()
                                                       .Gap(UI::Sp(UI::Theme::Spacing::S))
                                                       .Padding(UI::Padding(UI::Sp(20)))
                                                       .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                                                       .BorderRadius(UI::BorderRadius(UI::Theme::PanelRadius()))
                                                       .Border(UI::Border(1))
                                                       .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle)));
            {
                const SChar* richCopy = S(
                    "LoopUI supports bold, italic, UI::RichText::Build(), interactive links, wavy diagnostics, and deprecated text in a single selectable paragraph.");
                const SChar* sBold = S("bold");
                const SChar* sItalic = S("italic");
                const SChar* sCode = S("UI::RichText::Build()");
                const SChar* sLink = S("interactive links");
                const SChar* sWavy = S("wavy diagnostics");
                const SChar* sStrike = S("deprecated text");

                const UI::RichText::Span spans[] = {
                    {
                        .Start = FindOffset(richCopy, sBold),
                        .Length = SStr_Length(sBold),
                        .FontWeight = Renderer::FontWeight::SemiBold,
                    },
                    {
                        .Start = FindOffset(richCopy, sItalic),
                        .Length = SStr_Length(sItalic),
                        .FontStyle = (u8)Renderer::FontStyle_Italic,
                    },
                    {
                        .Start = FindOffset(richCopy, sCode),
                        .Length = SStr_Length(sCode),
                        .BackgroundColor = UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceSunken),
                        .FontFamily = UI::Theme::MonoFontFamily(),
                        .FontSize = UI::Em(UI::Theme::Type::Small),
                        .CornerRadius = UI::Sp(4),
                        .HorizontalPadding = UI::Sp(5),
                    },
                    {
                        .Start = FindOffset(richCopy, sLink),
                        .Length = SStr_Length(sLink),
                        .TextColor = UI::Theme::GetColor(UI::Theme::ColorToken::Accent),
                        .Decorations = (u8)Renderer::TextDecoration_Underline,
                        .LinkId = 1u,
                    },
                    {
                        .Start = FindOffset(richCopy, sWavy),
                        .Length = SStr_Length(sWavy),
                        .DecorationColor = UI::Theme::GetColor(UI::Theme::ColorToken::Danger),
                        .Decorations = (u8)Renderer::TextDecoration_WavyUnderline,
                    },
                    {
                        .Start = FindOffset(richCopy, sStrike),
                        .Length = SStr_Length(sStrike),
                        .TextColor = UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted),
                        .Decorations = (u8)Renderer::TextDecoration_Strikethrough,
                    },
                };

                const UI::RichText::Result rr = UI::RichText::Build(
                    S("stage_rich"), Label(richCopy), spans, 6,
                    UI::RichText::Options{}.Selectable().Width(UI::SizeFill()).LineHeight(1.5f));
                if (rr.ClickedLink.Or(0u) == 1u)
                {
                    UI::Toast::Show(g->Host->Toasts,
                        { .Title = Label(S("Inline link clicked")), .Message = Label(S("Handled via RichText::Result::ClickedLink")), .Kind = UI::Toast::Kind::Info });
                }
            }
            UI::EndContainer();
            UI::EndContainer();
        }

        void BuildIconsPage()
        {
            const u32 totalIcons = (u32)Icons::Id::Count - 1;
            SChar sub[128];
            SStr_Format(sub, S("%u built-in semantic icons resolved from native platform symbol catalogs. Click any tile to copy its ID."), totalIcons);
            StoryHeader(S("FOUNDATIONS"), S("Icons"), sub);

            // Search + size + color bar
            UI::BeginContainer(S("icons_bar"), WrapRowOptions().Gap(UI::Sp(UI::Theme::Spacing::M)));
            {
                UI::BeginContainer(S("icon_search_wrap"), UI::ElementOptions{}.MinWidth(UI::SizePixels(UI::Sp(220))).Width(UI::SizeFill()));
                UI::TextInput::Build(S("icon_search"), g->IconSearch,
                    UI::TextInput::Options{}
                        .Width(UI::SizeFill())
                        .LeadingIcon(UI::IconId::Search)
                        .Placeholder(S("Filter icons by name..."))
                        .Clearable());
                UI::EndContainer();

                const SChar* sizes[] = { S("16px"), S("20px"), S("24px"), S("32px") };
                const i32 ps = Segmented(S("ctrl_ic_size"), sizes, g->IconSizeIdx);
                if (ps >= 0) g->IconSizeIdx = ps;

                const SChar* tones[] = { S("Primary"), S("Secondary"), S("Muted"), S("Accent") };
                const i32 pt = Segmented(S("ctrl_ic_tone"), tones, g->IconToneIdx);
                if (pt >= 0) g->IconToneIdx = pt;
            }
            UI::EndContainer();

            const SString query = UI::TextInput::Text(g->IconSearch);
            u32 matchCount = 0;
            for (u32 i = 1; i < (u32)Icons::Id::Count; i++)
            {
                const SChar* name = Icons::GetName((Icons::Id)i);
                if (ContainsCI(name, query)) matchCount++;
            }

            // Meta bar: count + selected snippet
            UI::BeginContainer(S("icons_meta"), RowOptions().JustifyContent(UI::JustifyContent::SpaceBetween));
            {
                SChar countBuf[64];
                if (SString_Length(query) > 0) SStr_Format(countBuf, S("%u of %u icons"), matchCount, totalIcons);
                else SStr_Format(countBuf, S("%u icons"), totalIcons);
                UI::Text(S("icons_count"), Label(countBuf), MutedText().FontSize(UI::Em(UI::Theme::Type::Small)));

                if (g->SelectedIcon != Icons::Id::None)
                {
                    const SChar* selName = Icons::GetName(g->SelectedIcon);
                    SChar codeBuf[96];
                    SStr_Format(codeBuf, S("UI::IconId::%s"), selName);
                    UI::BeginContainer(S("icon_sel_pill"),
                        UI::ElementOptions{}
                            .Row()
                            .AlignItems(UI::AlignItems::Center)
                            .Gap(UI::Sp(UI::Theme::Spacing::S))
                            .Padding(UI::Padding(UI::Sp(4), UI::Sp(10)))
                            .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::Surface))
                            .BorderRadius(UI::BorderRadius(UI::Theme::ControlRadius()))
                            .Border(UI::Border(1))
                            .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle)));
                    UI::Icon(S("sel_ic"), g->SelectedIcon, UI::IconOptions{}.FontColor(UI::Theme::GetColor(UI::Theme::ColorToken::Accent)));
                    UI::Text(S("sel_code"), Label(codeBuf),
                        UI::TextOptions{}.FontFamily(UI::Theme::MonoFontFamily()).FontSize(UI::Em(UI::Theme::Type::Small)));
                    UI::EndContainer();
                }
            }
            UI::EndContainer();

            if (matchCount == 0)
            {
                BeginStage(S("icons_empty_stage"), 240);
                const UI::EmptyState::Result er = UI::EmptyState::Build(S("icons_empty"),
                    Label(S("No matching icons")),
                    Label(S("Try a broader term such as Arrow, Folder, Media, or Check.")),
                    UI::EmptyState::Options{}.Icon(UI::IconId::Search).ActionLabel(Label(S("Clear filter"))));
                if (er.ActionActivated) UI::TextInput::Clear(g->IconSearch);
                EndStage();
                return;
            }

            static constexpr u16 kIconSizes[] = { 16, 20, 24, 32 };
            static constexpr UI::Theme::ColorToken kToneTokens[] = {
                UI::Theme::ColorToken::Text,
                UI::Theme::ColorToken::TextSecondary,
                UI::Theme::ColorToken::TextMuted,
                UI::Theme::ColorToken::Accent,
            };
            const u16 iconPx = UI::Sp(kIconSizes[g->IconSizeIdx]);
            const Color iconColor = UI::Theme::GetColor(kToneTokens[g->IconToneIdx]);

            UI::BeginGrid(S("icons_grid"), UI::GridOptions{}.Columns(5).Gap(UI::Sp(UI::Theme::Spacing::S)).Width(UI::SizeFill()));
            for (u32 i = 1; i < (u32)Icons::Id::Count; i++)
            {
                const auto id = (Icons::Id)i;
                const SChar* name = Icons::GetName(id);
                if (!ContainsCI(name, query)) continue;

                const bool selected = g->SelectedIcon == id;
                UI::Card::Options cardOpts = UI::Card::Options{}
                                               .Clickable()
                                               .Width(UI::SizeFill())
                                               .Column()
                                               .AlignItems(UI::AlignItems::Center)
                                               .JustifyContent(UI::JustifyContent::Center)
                                               .Gap(UI::Sp(UI::Theme::Spacing::S))
                                               .Padding(UI::Padding(UI::Sp(14), UI::Sp(8)));
                if (selected) cardOpts = cardOpts.BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::Accent));

                UI::Card::Begin(UI::KeyedID(S("ic_tile"), i), cardOpts);
                {
                    UI::BeginContainer(S("glyph_box"), UI::ElementOptions{}
                                                           .Height(UI::SizePixels(UI::Sp(36)))
                                                           .Row()
                                                           .AlignItems(UI::AlignItems::Center)
                                                           .JustifyContent(UI::JustifyContent::Center));
                    UI::Icon(S("ic"), id, UI::IconOptions{}.FontSize(iconPx).FontColor(iconColor));
                    UI::EndContainer();

                    UI::Text(S("nm"), Label(name),
                        SecondaryText()
                            .Width(UI::SizeFill())
                            .FontSize(UI::Em(UI::Theme::Type::Caption))
                            .TextWrap(UI::TextWrap::NoWrap)
                            .TextOverflow(Renderer::TextOverflow::Ellipsis)
                            .TextAlign(Renderer::TextAlign::TopCenter));
                }
                if (UI::Card::End().Activated())
                {
                    g->SelectedIcon = id;
                    SChar clip[96];
                    SStr_Format(clip, S("UI::IconId::%s"), name);
                    Clipboard::SetText(clip, SStr_Length(clip));
                    SChar toastMsg[128];
                    SStr_Format(toastMsg, S("Copied %s"), clip);
                    UI::Toast::Show(g->Host->Toasts, { .Title = Label(toastMsg), .Kind = UI::Toast::Kind::Info });
                }
            }
            for (u32 pad = matchCount; pad < 5; pad++)
            {
                UI::BeginContainer(UI::KeyedID(S("ic_pad"), pad), UI::ElementOptions{}.Width(UI::SizeFill()));
                UI::EndContainer();
            }
            UI::EndGrid();
        }

        void BuildPage(PageId page)
        {
            switch (page)
            {
                case PageId::Text:  BuildTextPage();  break;
                case PageId::Icons: BuildIconsPage(); break;
                default: BuildTextPage(); break;
            }
        }

        void Shutdown()
        {
            UI::TextInput::ReleaseState(g->IconSearch);
        }
    }

    const DomainModule FoundationsModule = {
        .Initialize = Foundations::Initialize,
        .BuildPage = Foundations::BuildPage,
        .Shutdown = Foundations::Shutdown,
    };
}
