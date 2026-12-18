#pragma once

#include "loopui/renderer/icons/icons.h"
#include "loopui/ui/animations.h"
#include "loopui/ui/components/composites/collections/list_view.h"
#include "loopui/ui/components/composites/overlays/dropdown_menu.h"
#include "loopui/ui/components/controls/split_view.h"
#include "loopui/ui/theme.h"

namespace Harness::Cli::ViewApp
{
    inline SString Label(const SChar* text) { return SString_FromCStr(UI::GetArena(), text); }

    struct ViewerPalette
    {
        Color Background = UI::Theme::GetColor(UI::Theme::ColorToken::Background);
        Color Border = UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle);
        Color BorderStrong = UI::Theme::GetColor(UI::Theme::ColorToken::BorderStrong);
        Color TextMuted = UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted);
        Color TextSecondary = UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary);
        Color Danger = UI::Theme::GetColor(UI::Theme::ColorToken::Danger);
    };

    constexpr u32 c_maxLogEntries = 1000;

    enum class LogCategory : u8 { Action, Start, Stop, Probe };
    enum class LogFilter : u8 { All, Actions, Errors };

    struct LogAction
    {
        Icons::Id Icon = Icons::Id::Code;
        LogCategory Category = LogCategory::Action;
    };

    struct LogEntry
    {
        u64 Id = 0;
        SChar Time[16] = {};
        SChar Verb[24] = {};
        SChar Details[160] = {};
        SChar ResultSummary[160] = {};
        SChar RawCommand[200] = {};
        SChar* RawDetail = nullptr;
        LogAction Action;
        u32 Frame = 0;
        u32 RunIndex = 0;
        UI::Animation::Float Reveal = {};
        u16 DetailHeight = 0;
        bool Failed = false;
        bool Expanded = false;
    };

    struct RunMeta
    {
        u32 RunIndex = 0;
        bool Expanded = false;
        bool UserToggled = false;
        UI::Animation::Float Reveal = {};
    };

    struct ActivityLog
    {
        static constexpr u16 DefaultWidth = 336;
        UI::ListView::State* List = nullptr;
        UI::DropdownMenu::State* FilterMenu = nullptr;
        UI::SplitView::State* Split = nullptr;
        RunMeta Runs[c_maxLogEntries] = {};
        u32 EntryCount = 0;
        u32 CurrentRun = 1;
        u32 LastLoggedFrame = 0;
        u64 NextEntryId = 1;
        LogFilter Filter = LogFilter::All;
        u16 PreferredWidth = DefaultWidth;
        UI::Animation::Float DockReveal = {};

        void Initialize();
        LogEntry& EntryAt(u32 index) { return Entries[(EntryHead + index) % c_maxLogEntries]; }
        void AppendLine(SArena* scratch, const char* bytes, u32 length);
        void Clear();
        void Release();
        void BuildWorkspace(const ViewerPalette& p, bool pinned, bool compact, UI::Padding frame,
            void (*buildCanvas)(const ViewerPalette&, UI::Padding));
        void Build(const ViewerPalette& p, UI::ElementOptions panel = UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()));

    private:
        LogEntry Entries[c_maxLogEntries] = {};
        u32 EntryHead = 0;

        void ReleaseEntries();
    };
}
