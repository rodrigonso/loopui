#include "loopui/pch.h"
#include "harness/cli/view/state.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/components/controls/segmented_button.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"

namespace Harness::Cli::ViewApp
{
    namespace
    {
        enum class ActivityRowKind : u8
        {
            RunHeader,
            Entry,
        };

        struct ActivityRow
        {
            ActivityRowKind Kind = ActivityRowKind::Entry;
            u32 RunIndex = 0;
            u32 RunErrors = 0;
            u32 EntryIndex = 0;
            bool RunExpanded = false;
        };

        Color Tint(Color c) { return Color(c.R, c.G, c.B, 28); }

        u16 EstimateDetailHeight(const LogEntry& e)
        {
            u16 h = UI::Sp(72);
            if (e.Subtitle[0]) h += UI::Sp(20);
            if (e.RawDetail && e.RawDetail[0]) h += UI::Sp(110);
            return h;
        }

        void BuildCodeBlock(const SChar* id, const SChar* heading, const SChar* code, const ViewerPalette& p, u16 maxHeight)
        {
            UI::BeginContainer(id, UI::ElementOptions{}
                                       .Width(UI::SizeFill())
                                       .Height(UI::SizeFit())
                                       .Column()
                                       .Gap(UI::Sp(UI::Theme::Spacing::XXS)));
            {
                UI::Text(S("label"), Label(heading),
                    UI::TextOptions{}.FontColor(p.TextMuted).FontSize(UI::Em(UI::Theme::Type::Caption)));

                UI::ElementOptions boxOpts = UI::ElementOptions{}
                                                 .Width(UI::SizeFill())
                                                 .Height(UI::SizeFit())
                                                 .Border(UI::Border(1))
                                                 .BorderColor(p.Border)
                                                 .BorderRadius(UI::BorderRadius(4))
                                                 .BackgroundColor(p.Background);
                if (maxHeight) boxOpts.MaxHeight(UI::SizePixels(maxHeight)).Overflow(UI::Overflow::Scroll);

                UI::BeginContainer(S("box"), boxOpts);
                {
                    UI::RichText::Build(S("code"), Label(code), nullptr, 0,
                        UI::RichText::Options{}
                            .Selectable()
                            .Width(UI::SizeFill())
                            .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS), UI::Sp(UI::Theme::Spacing::S)))
                            .TextWrap(UI::TextWrap::Wrap)
                            .FontFamily(UI::Theme::MonoFontFamily())
                            .FontColor(p.TextSecondary)
                            .FontSize(UI::Em(UI::Theme::Type::Caption)));
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        void BuildLogEntryRowContent(const LogEntry& e, const ViewerPalette& p)
        {
            Color pillBg = p.SurfaceRaised;
            Color pillFg = p.TextSecondary;
            if (e.Exit != 0) { pillBg = Tint(p.Danger); pillFg = p.Danger; }
            else if (e.Category == LogCategory::Lifecycle) { pillBg = p.AccentSubtle; pillFg = p.Accent; }
            else if (e.Category == LogCategory::Input) { pillBg = Tint(p.Info); pillFg = p.Info; }
            else if (e.Category == LogCategory::State) { pillBg = Tint(p.Warning); pillFg = p.Warning; }
            else if (e.Category == LogCategory::Assert) { pillBg = Tint(p.Success); pillFg = p.Success; }

            UI::Badge::Build(S("verb"), Label(e.Verb),
                UI::Badge::Options{}.Small().FlexShrink(0).BackgroundColor(pillBg).FontColor(pillFg));

            UI::Text(S("headline"), Label(e.Headline),
                UI::TextOptions{}
                    .Width(UI::SizeFill())
                    .TextWrap(UI::TextWrap::NoWrap)
                    .TextOverflow(Renderer::TextOverflow::Ellipsis)
                    .FontFamily(UI::Theme::MonoFontFamily())
                    .FontSize(UI::Em(UI::Theme::Type::Small)));

            if (e.Frame)
            {
                SChar fr[24];
                SStr_Format(fr, S("Frame %u"), e.Frame);
                UI::Text(S("frame"), Label(fr),
                    UI::TextOptions{}
                        .FlexShrink(0)
                        .FontFamily(UI::Theme::MonoFontFamily())
                        .FontColor(p.TextMuted)
                        .FontSize(UI::Em(UI::Theme::Type::Caption)));
            }
            SChar tm[24];
            SStr_Format(tm, S("T: %s"), e.Time);
            UI::Text(S("time"), Label(tm),
                UI::TextOptions{}
                    .FlexShrink(0)
                    .FontFamily(UI::Theme::MonoFontFamily())
                    .FontColor(p.TextMuted)
                    .FontSize(UI::Em(UI::Theme::Type::Caption)));
        }

        void BuildLogDetailContent(const LogEntry& e, const ViewerPalette& p)
        {
            SChar inputText[204];
            SStr_Format(inputText, S("$ %s"), e.RawCommand);

            if (e.Subtitle[0])
            {
                UI::Text(S("subtitle"), Label(e.Subtitle),
                    UI::TextOptions{}
                        .Selectable()
                        .Width(UI::SizeFill())
                        .TextWrap(UI::TextWrap::Wrap)
                        .FontColor(p.TextSecondary)
                        .FontSize(UI::Em(UI::Theme::Type::Caption)));
            }
            BuildCodeBlock(S("command_block"), S("Command"), inputText, p, 0);
            if (e.RawDetail && e.RawDetail[0])
                BuildCodeBlock(S("result_block"), e.Exit != 0 ? S("Error") : S("Result"), e.RawDetail, p, UI::Sp(300));
        }

        i64 FlattenActivityRows(u16 headerH, u16 rowH, ActivityRow* rows, UI::ListView::RowInfo* rowInfos)
        {
            const f32 rowGap = (f32)UI::Sp(UI::Theme::Spacing::XS);
            const f32 sectionGap = (f32)UI::Sp(UI::Theme::Spacing::L);
            i64 rowCount = 0;

            for (u32 n = 0; n < g_view->EntryCount;)
            {
                const u32 firstIdx = (g_view->EntryHead + g_view->EntryCount - 1 - n) % c_maxLogEntries;
                const u32 runIdx = g_view->Entries[firstIdx].RunIndex;
                u32 end = n;
                u32 runVisible = 0;
                u32 runErrors = 0;
                while (end < g_view->EntryCount)
                {
                    const u32 candIdx = (g_view->EntryHead + g_view->EntryCount - 1 - end) % c_maxLogEntries;
                    const LogEntry& candidate = g_view->Entries[candIdx];
                    if (candidate.RunIndex != runIdx) break;
                    if (MatchesFilter(candidate, g_view->Filter))
                    {
                        ++runVisible;
                        if (candidate.Exit != 0) ++runErrors;
                    }
                    ++end;
                }
                if (runVisible == 0) { n = end; continue; }

                const RunMeta& meta = g_view->Runs[runIdx % c_maxLogEntries];
                const bool runExpanded = (meta.RunIndex == runIdx) ? meta.Expanded : (runIdx == g_view->CurrentRun);

                rows[rowCount] = {
                    .Kind = ActivityRowKind::RunHeader,
                    .RunIndex = runIdx,
                    .RunErrors = runErrors,
                    .RunExpanded = runExpanded,
                };
                rowInfos[rowCount] = {
                    .Key = (1ULL << 62) | (u64)runIdx,
                    .Height = (f32)headerH,
                    .SpacingBefore = rowCount == 0 ? 0.0f : sectionGap,
                    .Selectable = true,
                    .DividerBefore = rowCount > 0,
                };
                ++rowCount;

                if (runExpanded)
                {
                    for (u32 k = n; k < end; ++k)
                    {
                        const u32 idx = (g_view->EntryHead + g_view->EntryCount - 1 - k) % c_maxLogEntries;
                        const LogEntry& e = g_view->Entries[idx];
                        if (!MatchesFilter(e, g_view->Filter)) continue;

                        const u16 entryH = e.Expanded
                            ? (e.ExpandedHeight ? e.ExpandedHeight : (u16)(rowH + EstimateDetailHeight(e)))
                            : rowH;
                        rows[rowCount] = {
                            .Kind = ActivityRowKind::Entry,
                            .RunIndex = runIdx,
                            .EntryIndex = idx,
                        };
                        rowInfos[rowCount] = {
                            .Key = e.Id,
                            .Height = (f32)entryH,
                            .SpacingBefore = rowGap,
                            .Selectable = true,
                        };
                        ++rowCount;
                    }
                }
                n = end;
            }
            return rowCount;
        }

        bool BuildRunHeaderRow(i64 rowIdx, const ActivityRow& item, UI::Padding rowPad, const ViewerPalette& p)
        {
            UI::ListView::BeginRow(g_view->ActivityList, rowIdx,
                UI::ElementOptions{}
                    .Padding(rowPad)
                    .Gap(UI::Sp(UI::Theme::Spacing::S))
                    .BackgroundColor(Color(0, 0, 0, 0))
                    .SetCursor(UI::Cursor::Hand));
            {
                SChar runTitle[48];
                if (item.RunIndex == g_view->CurrentRun) SStr_Copy(runTitle, S("Current run"));
                else SStr_Format(runTitle, S("Run %u"), item.RunIndex);
                UI::Text(S("run_title"), Label(runTitle),
                    UI::TextOptions{}.FontColor(p.TextSecondary).FontSize(UI::Em(UI::Theme::Type::Small)).FlexShrink(0));

                UI::BeginContainer(S("run_spacer"), UI::ElementOptions{}.Width(UI::SizeFill()));
                UI::EndContainer();

                if (item.RunErrors > 0)
                {
                    SChar errText[16];
                    SStr_Format(errText, S("%u"), item.RunErrors);
                    UI::BeginContainer(S("run_err"), UI::ElementOptions{}
                                                         .Width(UI::SizeFit())
                                                         .Height(UI::SizeFit())
                                                         .FlexShrink(0)
                                                         .Row()
                                                         .AlignItems(UI::AlignItems::Center)
                                                         .Gap(UI::Sp(UI::Theme::Spacing::XS)));
                    {
                        UI::Icon(S("run_err_icon"), Icons::Id::Error,
                            UI::IconOptions{}.FontColor(p.Danger).FontSize(UI::Em(UI::Theme::Type::Small)).FlexShrink(0));
                        UI::Text(S("run_err_count"), Label(errText),
                            UI::TextOptions{}.FontColor(p.Danger).FontSize(UI::Em(UI::Theme::Type::Small)).TabularNums().FlexShrink(0));
                    }
                    UI::EndContainer();
                }
                UI::Icon(S("run_chev"),
                    item.RunExpanded ? Icons::Id::ChevronDownSmall : Icons::Id::ChevronRightSmall,
                    UI::IconOptions{}.FontColor(p.TextMuted).FontSize(UI::Em(UI::Theme::Type::Small)).FlexShrink(0));
            }
            return UI::ListView::EndRow(g_view->ActivityList).Activated();
        }

        bool BuildLogEntryRow(i64 rowIdx, LogEntry& e, u16 rowH, UI::Padding rowPad, const ViewerPalette& p)
        {
            if (!e.Expanded)
            {
                UI::ListView::BeginRow(g_view->ActivityList, rowIdx,
                    UI::ElementOptions{}
                        .Padding(rowPad)
                        .Gap(UI::Sp(UI::Theme::Spacing::S))
                        .Border(UI::Border(1))
                        .BorderColor(p.Border)
                        .BorderRadius(UI::BorderRadius(6))
                        .BackgroundColor(Color(0, 0, 0, 0))
                        .SetCursor(UI::Cursor::Hand));
                {
                    BuildLogEntryRowContent(e, p);
                }
                return UI::ListView::EndRow(g_view->ActivityList).Activated();
            }

            bool toggled = false;
            UI::ListView::BeginRow(g_view->ActivityList, rowIdx,
                UI::ElementOptions{}
                    .Column()
                    .AlignItems(UI::AlignItems::Stretch)
                    .Padding(UI::Padding(0))
                    .Border(UI::Border(1))
                    .BorderColor(p.Border)
                    .BorderRadius(UI::BorderRadius(6))
                    .BackgroundColor(Color(0, 0, 0, 0))
                    .Overflow(UI::Overflow::Hidden)
                    .SuppressInteractionOverlays());
            {
                UI::Element& card = UI::BeginContainer(S("entry_card"), UI::ElementOptions{}
                                                                            .Width(UI::SizeFill())
                                                                            .Height(UI::SizeFit())
                                                                            .FlexShrink(0)
                                                                            .Column());
                {
                    UI::BeginContainer(S("entry_header"), UI::ElementOptions{}
                                                              .Width(UI::SizeFill())
                                                              .Height(UI::SizePixels((u16)(rowH - 1)))
                                                              .FlexShrink(0)
                                                              .Row()
                                                              .AlignItems(UI::AlignItems::Center)
                                                              .Padding(rowPad)
                                                              .Gap(UI::Sp(UI::Theme::Spacing::S))
                                                              .Border(UI::Border(0, 0, 1, 0))
                                                              .BorderColor(p.Border)
                                                              .Clickable()
                                                              .Hoverable()
                                                              .SetCursor(UI::Cursor::Hand));
                    {
                        BuildLogEntryRowContent(e, p);
                    }
                    toggled = UI::EndContainer().Activated();

                    UI::BeginContainer(S("detail"), UI::ElementOptions{}
                                                        .Width(UI::SizeFill())
                                                        .Height(UI::SizeFit())
                                                        .FlexShrink(0)
                                                        .Column()
                                                        .Gap(UI::Sp(UI::Theme::Spacing::S))
                                                        .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::S)))
                                                        .Clickable()
                                                        .SuppressInteractionOverlays());
                    {
                        BuildLogDetailContent(e, p);
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();

                const Rect32 br = card.Geometry.BorderRect;
                const i32 measured = br.Bottom - br.Top;
                if (measured > 0)
                {
                    const u16 total = (u16)(measured + 2 > 4096 ? 4096 : measured + 2);
                    if (total != e.ExpandedHeight)
                    {
                        e.ExpandedHeight = total;
                        UI::RequestNextFrame(UI::FrameReason::Layout);
                    }
                }
                else if (e.ExpandedHeight == 0)
                {
                    UI::RequestNextFrame(UI::FrameReason::Layout);
                }
            }
            UI::ListView::EndRow(g_view->ActivityList);
            return toggled;
        }
    }

    void BuildActivitySidebar(const ViewerPalette& p)
    {
        u32 errorCount = 0;
        u32 visibleCount = 0;
        for (u32 n = 0; n < g_view->EntryCount; ++n)
        {
            const LogEntry& e = g_view->Entries[(g_view->EntryHead + n) % c_maxLogEntries];
            if (e.Exit != 0) ++errorCount;
            if (MatchesFilter(e, g_view->Filter)) ++visibleCount;
        }

        UI::BeginContainer(S("log_panel"), UI::ElementOptions{}
                                               .Width(UI::SizePixels((u16)c_sidebarWidth))
                                               .Height(UI::SizeFill())
                                               .Column()
                                               .BackgroundColor(p.Surface));
        {
            const u16 headerPadV = UI::Sp(UI::Theme::Spacing::S);
            UI::BeginContainer(S("log_header"), UI::ElementOptions{}
                                                    .Width(UI::SizeFill())
                                                    .Height(UI::SizeFit())
                                                    .MinHeight(UI::SizePixels((u16)(SmallButtonHeight() + 2u * headerPadV + 1u)))
                                                    .Row()
                                                    .AlignItems(UI::AlignItems::Center)
                                                    .Gap(UI::Sp(UI::Theme::Spacing::S))
                                                    .Padding(UI::Padding(headerPadV, UI::Sp(UI::Theme::Spacing::M)))
                                                    .Border(UI::Border(0, 0, 1, 0))
                                                    .BorderColor(p.Border));
            {
                SChar hdr[64];
                if (visibleCount != g_view->EntryCount)
                    SStr_Format(hdr, S("Activity (%u / %u)"), visibleCount, g_view->EntryCount);
                else
                    SStr_Format(hdr, S("Activity (%u)"), g_view->EntryCount);
                UI::Text(S("log_title"), Label(hdr));

                UI::BeginContainer(S("log_hdr_spacer"), UI::ElementOptions{}.Width(UI::SizeFill()));
                UI::EndContainer();

                if (g_view->EntryCount > 0
                    && UI::Button::Build(S("log_clear"), Label(S("Clear")), UI::Button::Options{}.Ghost().Small()).Activated())
                {
                    ClearLog(g_view, false);
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }
            }
            UI::EndContainer();

            UI::BeginContainer(S("log_filters"), UI::ElementOptions{}
                                                     .Width(UI::SizeFill())
                                                     .Height(UI::SizeFit())
                                                     .Row()
                                                     .AlignItems(UI::AlignItems::Center)
                                                     .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS), UI::Sp(UI::Theme::Spacing::M)))
                                                     .Border(UI::Border(0, 0, 1, 0))
                                                     .BorderColor(p.Border));
            {
                SChar errLabel[32];
                if (errorCount) SStr_Format(errLabel, S("Errors (%u)"), errorCount);
                else SStr_Copy(errLabel, S("Errors"));
                UI::SegmentedButton::Item filterItems[3] = {
                    { Label(S("All")), {} },
                    { Label(S("Actions")), {} },
                    { Label(errLabel), {} },
                };
                const i32 picked = UI::SegmentedButton::Build(S("log_filter"), filterItems, 3, (i32)g_view->Filter,
                    UI::SegmentedButton::Options{}.Small()).ClickedIndex;
                if (picked >= 0)
                {
                    g_view->Filter = (LogFilter)picked;
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }
            }
            UI::EndContainer();

            if (visibleCount == 0)
            {
                const SChar* emptyMsg = g_view->Filter == LogFilter::Errors ? S("No errors")
                    : g_view->Filter == LogFilter::Actions ? S("No actions yet")
                    : S("No activity yet");
                UI::BeginContainer(S("log_list"), UI::ElementOptions{}
                                                      .Width(UI::SizeFill())
                                                      .Height(UI::SizeFill())
                                                      .Column()
                                                      .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::L)))
                                                      .AlignItems(UI::AlignItems::Center));
                {
                    UI::Text(S("log_empty_text"), Label(emptyMsg),
                        UI::TextOptions{}.FontColor(p.TextMuted).FontSize(UI::Em(UI::Theme::Type::Small)));
                }
                UI::EndContainer();
            }
            else
            {
                const u16 headerH = UI::Sp(30);
                const u16 rowH = UI::Sp(34);
                const u32 maxRows = g_view->EntryCount * 2;
                ActivityRow* rows = SArena_PushArray<ActivityRow>(UI::GetArena(), maxRows);
                UI::ListView::RowInfo* rowInfos = SArena_PushArray<UI::ListView::RowInfo>(UI::GetArena(), maxRows);
                const i64 rowCount = FlattenActivityRows(headerH, rowH, rows, rowInfos);

                UI::ListView::Params listParams = {};
                listParams.Rows = { rowInfos, rowCount, 0.0f };
                listParams.DividerThickness = 1.0f;
                listParams.DividerColor = p.Border;
                listParams.AnchorScroll = true;

                const UI::Padding rowPad = UI::Padding(0, UI::Sp(UI::Theme::Spacing::S));
                UI::ListView::Begin(S("log_list"), g_view->ActivityList, listParams,
                    UI::ListView::Options{}
                        .Width(UI::SizeFill())
                        .Height(UI::SizeFill())
                        .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::XS), UI::Sp(UI::Theme::Spacing::L),
                            UI::Sp(UI::Theme::Spacing::XS), UI::Sp(UI::Theme::Spacing::M)))
                        .Border(UI::Border(0))
                        .BorderRadius(UI::BorderRadius(0))
                        .BackgroundColor(Color(0, 0, 0, 0)));
                {
                    i64 toggleRow = -1;
                    const i64 buildCount = UI::ListView::VisibleRowCount(g_view->ActivityList);
                    for (i64 b = 0; b < buildCount; ++b)
                    {
                        const i64 rowIdx = UI::ListView::VisibleRowIndex(g_view->ActivityList, b);
                        const ActivityRow& item = rows[rowIdx];
                        if (item.Kind == ActivityRowKind::RunHeader)
                        {
                            if (BuildRunHeaderRow(rowIdx, item, rowPad, p)) toggleRow = rowIdx;
                        }
                        else if (BuildLogEntryRow(rowIdx, g_view->Entries[item.EntryIndex], rowH, rowPad, p))
                        {
                            toggleRow = rowIdx;
                        }
                    }

                    const UI::ListView::Result listRes = UI::ListView::End(g_view->ActivityList);
                    if (toggleRow < 0 && listRes.ActivatedIndex >= 0 && listRes.ActivatedIndex < rowCount)
                        toggleRow = listRes.ActivatedIndex;

                    if (toggleRow >= 0)
                    {
                        const ActivityRow& item = rows[toggleRow];
                        if (item.Kind == ActivityRowKind::RunHeader)
                        {
                            RunMeta& meta = g_view->Runs[item.RunIndex % c_maxLogEntries];
                            if (meta.RunIndex != item.RunIndex)
                            {
                                meta = {};
                                meta.RunIndex = item.RunIndex;
                                meta.Expanded = (item.RunIndex == g_view->CurrentRun);
                            }
                            meta.Expanded = !meta.Expanded;
                            meta.UserToggled = true;
                        }
                        else
                        {
                            LogEntry& e = g_view->Entries[item.EntryIndex];
                            e.Expanded = !e.Expanded;
                        }
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }
                }
            }
        }
        UI::EndContainer();
    }
}
