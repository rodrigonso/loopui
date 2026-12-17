#include "loopui/pch.h"
#include "harness/cli/view/activity.h"
#include "loopui/ui/components/composites/overlays/tooltip.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/rich_text.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/divider.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"

namespace Harness::Cli::ViewApp
{
    namespace
    {
        constexpr u16 c_nodeSize = 28;
        constexpr u16 c_rowInset = 8;
        constexpr f32 c_itemRevealMs = 100.0f;

        struct ActivityRow
        {
            RunMeta* Run = nullptr;
            LogEntry* Entry = nullptr;
            bool HasErrors = false;
        };

        bool MatchesFilter(const LogEntry& e, LogFilter filter)
        {
            return e.Failed || filter == LogFilter::All
                || (filter == LogFilter::Actions && e.Action.Category != LogCategory::Probe);
        }

        void BuildFilterMenu(ActivityLog& log, const UI::ElementResult& button, u32 errors)
        {
            if (button.Activated()) UI::DropdownMenu::Open(log.FilterMenu);
            UI::DropdownMenu::Begin(S("log_filter_menu"), log.FilterMenu, UI::DropdownMenu::Params::FromResult(button));
            if (UI::DropdownMenu::AcceptsContent(log.FilterMenu))
            {
                auto item = [&](const SChar* id, const SChar* label, LogFilter filter) {
                    if (UI::DropdownMenu::BuildItem(id, log.FilterMenu, Label(label),
                        UI::DropdownMenu::ItemOptions{}.Checked(log.Filter == filter)).Activated())
                    {
                        log.Filter = filter;
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }
                };
                item(S("filter_all"), S("All"), LogFilter::All);
                item(S("filter_actions"), S("Actions"), LogFilter::Actions);
                SChar errLabel[32];
                if (errors) SStr_Format(errLabel, S("Errors (%u)"), errors);
                item(S("filter_errors"), errors ? errLabel : S("Errors"), LogFilter::Errors);
            }
            UI::DropdownMenu::End(log.FilterMenu);
        }

        UI::ElementResult BuildHeader(ActivityLog& log, const ViewerPalette& p)
        {
            UI::BeginContainer(S("log_header"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(36)))
                .Row().FlexShrink(0).AlignItems(UI::AlignItems::Center)
                .Border(UI::Border(0, 0, 1, 0)).BorderColor(p.Border)
                .Gap(UI::Sp(6)).Padding(UI::Padding(0, UI::Sp(10), 0, UI::Sp(16))));
            UI::Text(S("log_title"), Label(S("Timeline")), UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Title))
                .FontWeight(Renderer::FontWeight::SemiBold).Width(UI::SizeFill()));
            const auto filter = UI::Button::BuildIcon(S("log_filter"), Icons::Id::Filter,
                UI::Button::Options{}.Small().Toggled(log.Filter != LogFilter::All));
            const SChar* tip = log.Filter == LogFilter::Actions ? S("Filter timeline: Actions")
                : log.Filter == LogFilter::Errors ? S("Filter timeline: Errors") : S("Filter timeline: All");
            UI::Tooltip::Build(S("log_filter_tip"), filter, Label(tip));
            if (log.EntryCount)
            {
                const auto clear = UI::Button::BuildIcon(S("log_clear"), Icons::Id::Delete, UI::Button::Options{}.Small());
                UI::Tooltip::Build(S("log_clear_tip"), clear, Label(S("Clear timeline")));
                if (clear.Activated())
                {
                    log.Clear();
                    UI::RequestNextFrame(UI::FrameReason::Input);
                }
            }
            UI::EndContainer();
            return filter;
        }

        f32 AnimateReveal(UI::Animation::Float& animation, bool expanded, f32 durationMs = c_itemRevealMs)
        {
            return UI::Animation::To(&animation, expanded ? 1.0f : 0.0f, durationMs, UI::Animation::Easing::SmoothStep);
        }

        // Reveal a run as one block, clipping only the last visible command.
        i64 ClipRun(UI::ListView::RowInfo* infos, i64 first, i64 end, f32 reveal)
        {
            f32 height = 0.0f;
            for (i64 i = first; i < end; ++i) height += infos[i].Height;
            f32 remaining = roundf(height * reveal);
            i64 i = first;
            for (; i < end && remaining > 0.0f; ++i)
            {
                infos[i].Height = min(infos[i].Height, remaining);
                remaining -= infos[i].Height;
            }
            return i;
        }

        i64 FlattenRows(ActivityLog& log, u16 rowHeight, ActivityRow* rows, UI::ListView::RowInfo* infos, u32& errors)
        {
            i64 count = 0;
            u32 n = log.EntryCount;
            while (n)
            {
                const u32 runIndex = log.EntryAt(n - 1).RunIndex;
                RunMeta& run = log.Runs[runIndex % c_maxLogEntries];
                const f32 reveal = AnimateReveal(run.Reveal, run.Expanded, run.UserToggled ? c_itemRevealMs : 0.0f);
                const i64 header = count;
                while (n && log.EntryAt(n - 1).RunIndex == runIndex)
                {
                    LogEntry& e = log.EntryAt(--n);
                    if (e.Failed) ++errors;
                    if (!MatchesFilter(e, log.Filter)) continue;
                    if (count == header)
                    {
                        const bool divider = count > 0;
                        rows[count] = { .Run = &run };
                        infos[count++] = { .Key = (1ULL << 62) | runIndex, .Height = (f32)UI::Sp(30),
                            .SpacingBefore = divider ? (f32)UI::Sp(12) : 0.0f, .DividerBefore = divider };
                    }
                    if (e.Failed) rows[header].HasErrors = true;
                    if (reveal == 0.0f) continue;
                    const f32 detail = AnimateReveal(e.Reveal, e.Expanded) * e.DetailHeight;
                    rows[count] = { .Entry = &e };
                    infos[count++] = { .Key = e.Id, .Height = rowHeight + roundf(detail) };
                }
                if (count > header && reveal > 0.0f && reveal < 1.0f)
                    count = ClipRun(infos, header + 1, count, reveal);
            }
            return count;
        }

        void BuildRunHeader(const ActivityRow& row, const ViewerPalette& p, bool current)
        {
            SChar title[48];
            if (current) SStr_Copy(title, S("Current run"));
            else SStr_Format(title, S("Run %u"), row.Run->RunIndex);
            const auto small = UI::Em(UI::Theme::Type::Small);
            UI::Text(S("run_title"), Label(title), UI::TextOptions{}.FontSize(small).FontWeight(Renderer::FontWeight::SemiBold));
            UI::MakeElement(S("run_spacer"), UI::ElementOptions{}.Width(UI::SizeFill()));
            if (row.HasErrors)
                UI::Icon(S("run_err_icon"), Icons::Id::Error, UI::IconOptions{}.FontColor(p.Danger).FontSize(small));
            UI::Icon(S("run_chev"), row.Run->Expanded ? Icons::Id::ChevronDownSmall : Icons::Id::ChevronRightSmall,
                UI::IconOptions{}.FontColor(p.TextMuted).FontSize(small));
        }

        void BuildNode(const LogEntry& e, const ViewerPalette& p)
        {
            using Token = UI::Theme::ColorToken;
            const auto icon = e.Failed ? Icons::Id::Error : e.Action.Icon;
            Color color = p.TextSecondary;
            if (e.Failed) color = p.Danger;
            else if (e.Action.Category == LogCategory::Start) color = UI::Theme::GetColor(Token::Success);
            else if (e.Action.Category == LogCategory::Stop) color = UI::Theme::GetColor(Token::Warning);
            const auto size = UI::SizePixels(UI::Sp(c_nodeSize));
            UI::Icon(S("event_icon"), icon, UI::IconOptions{}.FontColor(color).FontSize(UI::Sp(15))
                .Width(size).Height(size).FlexShrink(0).Border(UI::Border(1)).BorderColor(p.Border)
                .BorderRadius(UI::BorderRadius(UI::Sp(c_nodeSize / 2)))
                .BackgroundColor(UI::Theme::GetColor(Token::SurfaceControl)));
        }

        void BuildMetadata(const LogEntry& e, const ViewerPalette& p)
        {
            if (!e.Time[0] && !e.Frame) return;
            UI::BeginContainer(S("metadata"), UI::ElementOptions{}.Column().AlignItems(UI::AlignItems::End)
                .FlexShrink(0).Gap(UI::Sp(2)));
            auto caption = UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Caption)).TabularNums().TextWrap(UI::TextWrap::NoWrap);
            if (e.Time[0]) UI::Text(S("timestamp"), Label(e.Time), caption.FontColor(p.TextSecondary));
            if (e.Frame)
            {
                SChar frame[24];
                SStr_Format(frame, S("Frame %u"), e.Frame);
                UI::Text(S("frame_number"), Label(frame), caption.FontColor(p.TextMuted));
            }
            UI::EndContainer();
        }

        void BuildSummary(const LogEntry& e, const ViewerPalette& p, u16 rowHeight)
        {
            auto header = UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizePixels(rowHeight))
                .FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).JustifyContent(UI::JustifyContent::Center)
                .Gap(UI::Sp(9)).Padding(UI::Padding(0, UI::Sp(c_rowInset)));
            if (e.Expanded)
                header.Hoverable().SetCursor(UI::Cursor::Hand).BorderRadius(UI::BorderRadius(UI::ControlCornerRadius()));
            UI::BeginContainer(S("entry_header"), header);
            {
                BuildNode(e, p);
                UI::BeginContainer(S("summary"), UI::ElementOptions{}.Column().Width(UI::SizeFill()).MinWidth(UI::SizePixels(0)).Gap(UI::Sp(2)));
                const auto line = UI::TextOptions{}.Width(UI::SizeFill()).MinWidth(UI::SizePixels(0))
                    .TextWrap(UI::TextWrap::NoWrap).TextOverflow(Renderer::TextOverflow::Ellipsis);
                auto headline = line;
                UI::Text(S("headline"), Label(e.Verb), headline.FontWeight(Renderer::FontWeight::Medium));
                auto subtitle = line;
                UI::Text(S("subtitle"), Label(e.Details), subtitle.FontSize(UI::Em(UI::Theme::Type::Caption)).FontColor(p.TextSecondary));
                UI::EndContainer();
                BuildMetadata(e, p);
                UI::Icon(S("entry_chevron"), e.Expanded ? Icons::Id::ChevronDownSmall : Icons::Id::ChevronRightSmall,
                    UI::IconOptions{}.FontColor(p.TextMuted).FontSize(UI::Em(UI::Theme::Type::Caption)).FlexShrink(0));
            }
            UI::EndContainer();
        }

        void BuildDetail(LogEntry& e, const ViewerPalette& p)
        {
            auto& detail = UI::BeginContainer(S("detail"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFit())
                .FlexShrink(0).Column().Padding(UI::Padding(UI::Sp(4), UI::Sp(6), UI::Sp(8), UI::Sp(44)))
                .Clickable().SuppressInteractionOverlays().SetCursor(UI::Cursor::Arrow));
            UI::BeginContainer(S("code_block"), UI::ElementOptions{}.Column().Width(UI::SizeFill()).Height(UI::SizeFit())
                .MaxHeight(UI::SizePixels(UI::Sp(340))).Overflow(UI::Overflow::Scroll).ScrollChaining(false).Gap(UI::Sp(6))
                .Padding(UI::Padding(UI::Sp(8))).Border(UI::Border(1)).BorderColor(p.Border)
                .BorderRadius(UI::BorderRadius(UI::ControlCornerRadius())).BackgroundColor(p.Background));
            auto code = UI::RichText::Options{}.Selectable().Width(UI::SizeFill()).TextWrap(UI::TextWrap::Wrap)
                .FontFamily(UI::Theme::MonoFontFamily()).FontSize(UI::Em(UI::Theme::Type::Caption));
            SChar command[208];
            SStr_Format(command, S("$ %s"), e.RawCommand);
            UI::RichText::Build(S("command_block"), Label(command), nullptr, 0, code);
            if (e.ResultSummary[0])
                UI::Text(S("result_summary"), Label(e.ResultSummary), UI::TextOptions{}.Selectable().Width(UI::SizeFill())
                    .TextWrap(UI::TextWrap::Wrap).FontColor(p.TextSecondary).FontSize(UI::Em(UI::Theme::Type::Caption)));
            if (e.RawDetail)
                UI::RichText::Build(S("result_block"), Label(e.RawDetail), nullptr, 0, code.FontColor(p.TextSecondary));
            UI::EndContainer();
            UI::EndContainer();
            const auto rect = detail.Geometry.BorderRect;
            const i32 height = rect.Bottom - rect.Top;
            if (height <= 0 || height != e.DetailHeight)
            {
                if (height > 0) e.DetailHeight = (u16)height;
                UI::RequestNextFrame(UI::FrameReason::Layout);
            }
        }

        void BuildRows(ActivityLog& log, const ViewerPalette& p, const ActivityRow* rows,
            const UI::ListView::RowInfo* infos, i64 count, u16 rowHeight)
        {
            UI::ListView::Params params = {};
            params.Rows = { infos, count, 0.0f };
            params.AnchorScroll = true;
            UI::ListView::Begin(S("log_list"), log.List, params, UI::ListView::Options{}.Bare().Divider(1.0f, p.Border)
                .Width(UI::SizeFill()).Height(UI::SizeFill())
                .Padding(UI::Padding(UI::Sp(6), UI::Sp(8))));
            const i64 buildCount = UI::ListView::VisibleRowCount(log.List);
            const i32 nodeSize = UI::Sp(c_nodeSize);
            const i32 nodeTop = (rowHeight - nodeSize) / 2;
            const i32 centerX = UI::Sp(c_rowInset) + nodeSize / 2;
            auto connector = UI::ElementOptions{}.Position(UI::Position::Absolute).Width(UI::SizePixels(1))
                .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::ControlTrack));
            for (i64 b = 0; b < buildCount; ++b)
            {
                const i64 i = UI::ListView::VisibleRowIndex(log.List, b);
                const auto& item = rows[i];
                auto options = UI::ElementOptions{}.BorderRadius(UI::BorderRadius(UI::ControlCornerRadius())).SetCursor(UI::Cursor::Hand);
                if (!UI::IsKeyboardModality()) options.BackgroundColor(Color{});
                if (!item.Entry)
                {
                    UI::ListView::BeginRow(log.List, i, options.Padding(UI::Padding(0, UI::Sp(c_rowInset))).Gap(UI::Sp(6)));
                    BuildRunHeader(item, p, item.Run->RunIndex == log.CurrentRun);
                }
                else
                {
                    LogEntry& e = *item.Entry;
                    if (e.Expanded) options.SuppressHoverOverlay().SuppressPressedOverlay().SetCursor(UI::Cursor::Arrow);
                    UI::ListView::BeginRow(log.List, i, options.Column().Padding(UI::Padding(0))
                        .AlignItems(UI::AlignItems::Stretch).Overflow(UI::Overflow::Hidden));
                    // SurfaceControl can be translucent, so keep the line outside the icon.
                    if (i > 0 && rows[i - 1].Entry) UI::MakeElement(S("connector_before"), connector.Inset(
                        UI::Inset(0, UI::InsetAuto, max(0, (i32)infos[i].Height - nodeTop), centerX)));
                    if (i + 1 < count && rows[i + 1].Entry) UI::MakeElement(S("connector_after"), connector.Inset(
                        UI::Inset(nodeTop + nodeSize, UI::InsetAuto, 0, centerX)));
                    BuildSummary(e, p, rowHeight);
                    if (e.Expanded || e.Reveal.Value > 0.0f) BuildDetail(e, p);
                }
                UI::ListView::EndRow(log.List);
            }
            const auto activated = UI::ListView::End(log.List).ActivatedIndex;
            if (activated < 0) return;
            const auto& item = rows[activated];
            if (item.Entry) item.Entry->Expanded = !item.Entry->Expanded;
            else
            {
                item.Run->Expanded = !item.Run->Expanded;
                item.Run->UserToggled = true;
            }
            UI::RequestNextFrame(UI::FrameReason::Layout);
        }
    }

    void ActivityLog::Initialize()
    {
        List = UI::ListView::MakeState();
        FilterMenu = UI::DropdownMenu::MakeState();
    }

    void ActivityLog::ReleaseEntries()
    {
        UI::ListView::ReleaseState(List);
        List = nullptr;
        for (u32 i = 0; i < EntryCount; ++i)
        {
            auto& entry = EntryAt(i);
            free(entry.RawDetail);
            entry.RawDetail = nullptr;
        }
    }

    void ActivityLog::Release()
    {
        ReleaseEntries();
        if (Split) UI::SplitView::ReleaseState(Split);
        Split = nullptr;
        UI::DropdownMenu::ReleaseState(FilterMenu);
        FilterMenu = nullptr;
    }

    void ActivityLog::Clear()
    {
        if (!EntryCount) return;
        ReleaseEntries();
        List = UI::ListView::MakeState();
        EntryHead = EntryCount = LastLoggedFrame = 0;
        CurrentRun = 1;
        for (auto& run : Runs) run = {};
    }

    void ActivityLog::BuildWorkspace(const ViewerPalette& p, bool pinned, bool compact, UI::Padding frame,
        void (*buildCanvas)(const ViewerPalette&, UI::Padding))
    {
        const f32 reveal = AnimateReveal(DockReveal, pinned, compact ? 0.0f : UI::Motion::Expand);
        const u32 window = UI::GetWindowSize().Width;
        const u16 maxWidth = (u16)min((u32)UI::Sp(540), window / 2);
        const u16 width = min(UI::Sp(PreferredWidth), maxWidth);
        const u16 gap = UI::DividerThickness();
        const bool docked = !compact && reveal == 1.0f;
        if (!compact) frame.Right = (u16)roundf(frame.Right + (width + gap - frame.Right) * reveal);
        UI::Padding padding = frame;
        if (docked) padding.Right = 0;
        UI::BeginContainer(S("root"), UI::ElementOptions{}.Row().Width(UI::SizeFill()).Height(UI::SizeFill())
            .BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceSubtle)).Padding(padding));
        if (docked)
        {
            // SplitView positions the first pane; View preserves the trailing pane's width.
            const u32 available = window - frame.Left - gap;
            if (!Split) Split = UI::SplitView::MakeState(1.0f - (f32)UI::Sp(DefaultWidth) / available);
            UI::SplitView::SetPosition(Split, (f32)(available - width));
            UI::SplitView::Begin(S("timeline_split"), Split, UI::SplitView::Options{}
                .MinFirst((u16)(available - maxWidth)).MinSecond(UI::Sp(260)).DividerColor(Color{}));
            UI::SplitView::BeginItem(Split, 0);
            buildCanvas(p, frame);
            UI::SplitView::EndItem(Split);
            UI::SplitView::BeginItem(Split, 1);
            Build(p);
            UI::SplitView::EndItem(Split);
            const auto split = UI::SplitView::End(Split);
            if (split.Changed)
            {
                PreferredWidth = (u16)roundf((available - split.Position) * UI::DesignFontSize / UI::Theme::FontSize());
                UI::RequestNextFrame(UI::FrameReason::Layout);
            }
        }
        else
        {
            buildCanvas(p, frame);
            if (!compact && reveal > 0.0f)
            {
                // Slide the full-width timeline without reflowing expanded details.
                const i32 offset = (i32)roundf((reveal - 1.0f) * width);
                Build(p, UI::ElementOptions{}.Position(UI::Position::Absolute)
                    .Inset(UI::Inset(frame.Top, offset, frame.Bottom, UI::InsetAuto)).Width(UI::SizePixels(width)));
            }
        }
        UI::EndContainer();
    }

    void ActivityLog::Build(const ViewerPalette& p, UI::ElementOptions panel)
    {
        UI::BeginContainer(S("log_panel"), panel.Column().FlexShrink(0));
        const auto filter = BuildHeader(*this, p);
        const u16 rowHeight = UI::Sp(54);
        const u32 capacity = EntryCount * 2;
        auto* rows = SArena_PushArrayRaw<ActivityRow>(UI::GetArena(), capacity);
        auto* infos = SArena_PushArrayRaw<UI::ListView::RowInfo>(UI::GetArena(), capacity);
        u32 errors = 0;
        const i64 count = FlattenRows(*this, rowHeight, rows, infos, errors);
        BuildFilterMenu(*this, filter, errors);
        if (count) BuildRows(*this, p, rows, infos, count, rowHeight);
        else
        {
            const SChar* empty = Filter == LogFilter::Errors ? S("No errors")
                : Filter == LogFilter::Actions ? S("No actions yet") : S("No activity yet");
            UI::Text(S("log_empty_text"), Label(empty), UI::TextOptions{}.FontColor(p.TextMuted)
                .FontSize(UI::Em(UI::Theme::Type::Small)).Margin(UI::Margin(UI::Sp(16))));
        }
        UI::EndContainer();
    }
}
