#include "loopui/pch.h"
#include "harness/cli/view/state.h"
#include "loopui/core/time.h"
#include "loopui/host/host.h"
#include "loopui_view_icon.h"
#include <atomic>
#include <mutex>
#include <thread>

namespace Harness::Cli::ViewApp
{
    ViewerState* g_view = nullptr;

    namespace
    {
        constexpr u64 c_stoppedGraceUs = 1500000ull;
        constexpr u16 c_barHeight = 38;
        constexpr u16 c_footerHeight = 36;
        ActiveSession g_initialSession;
        u32 g_initialTail = 0;

        bool IsDefaultSessionName(const SChar* name) { return !name[0] || !SStr_CompareIgnoreCaseAscii(name, S("default")); }

        void AppendLogLine(const char* bytes, u32 length, void* user)
        {
            auto* state = static_cast<ViewerState*>(user);
            const auto temp = SArena_BeginTemp(state->ScratchArena);
            state->Log.AppendLine(state->ScratchArena, bytes, length);
            SArena_EndTemp(temp);
        }

        bool SessionsEqual(const ActiveSession* a, u32 aCount, const ActiveSession* b, u32 bCount)
        {
            if (aCount != bCount) return false;
            for (u32 i = 0; i < aCount; ++i)
            {
                if (a[i].Pid != b[i].Pid || a[i].CurrentScope != b[i].CurrentScope
                    || SStr_Compare(a[i].Name, b[i].Name) != 0
                    || SStr_Compare(a[i].App, b[i].App) != 0
                    || SStr_Compare(a[i].Scope, b[i].Scope) != 0
                    || SStr_Compare(a[i].Prefix, b[i].Prefix) != 0)
                    return false;
            }
            return true;
        }

        bool ReadSessionMeta(SArena* scratch, const SChar* path, SChar* appName, u32 appNameCap, u64* pid, bool* alive)
        {
            if (!path || !path[0])
            {
                *alive = false;
                return false;
            }
            byte* data = nullptr;
            u64 size = 0;
            bool exists = false;
            if (FileSystem::ReadEntireFile(path, scratch, &data, &size, 1 << 20))
            {
                exists = true;
                Json::Value value;
                if (Json::FromUtf8(scratch, (const char*)data, (u32)size, &value) && Json::IsObject(&value))
                {
                    const SChar* app = StringField(&value, S("app"));
                    if (app && app[0]) SStr_Copy(appName, appNameCap, app);
                    const auto* pidVal = Field(&value, S("pid"));
                    *pid = pidVal && Json::IsNumber(pidVal) ? (u64)Json::AsNumber(pidVal) : 0;
                }
            }
            else
            {
                *pid = 0;
            }
            *alive = *pid != 0 && ProcessAlive(*pid);
            return exists;
        }

        void RefreshSessionsInitial(ViewerState* state)
        {
            SArena_Reset(state->ScratchArena);
            state->SessionCount = ListActiveSessions(state->ScratchArena, state->Sessions, c_maxSessions);
            memcpy(state->ScannedSessions, state->Sessions, sizeof(ActiveSession) * state->SessionCount);
            state->ScannedSessionCount = state->SessionCount;
        }

        bool IsDisplayAlive(const ViewerState* state)
        {
            if (state->AppAlive) return true;
            if (!state->LastAliveUs) return false;
            return Time::GetTickCountUs() - state->LastAliveUs < c_stoppedGraceUs;
        }

        void OnWake(void*)
        {
            if (!g_view || g_view->Stop.load(std::memory_order_acquire)) return;
            UI::RequestNextFrame(UI::FrameReason::Input);
        }

        void WatcherLoop(ViewerState* state)
        {
            SArena* watcherArena = SArena_Create({ .Name = "viewer_watcher" });
            u32 seenGeneration = 0;
            u32 lastSeq = 0;
            u64 lastLogSize = 0;
            u64 lastHeartbeatUs = 0;
            u64 lastScanUs = Time::GetTickCountUs();
            u64 lastMetaUs = 0;
            u64 lastAliveUs = 0;
            SChar lastMetaApp[128] = {};
            u64 lastMetaPid = 0;
            bool lastMetaAlive = false;
            bool lastDisplayAlive = false;
            bool metaInitialized = false;

            while (!state->Stop.load(std::memory_order_acquire))
            {
                const u64 nowUs = Time::GetTickCountUs();
                bool frameChanged = false;
                bool logChanged = false;
                bool stateChanged = false;

                bool attached = false;
                u32 snapGen = 0;
                SChar sessionFile[c_maxPath] = {};
                {
                    std::lock_guard<std::mutex> guard(state->Lock);
                    if (state->SwitchGeneration != seenGeneration)
                    {
                        seenGeneration = state->SwitchGeneration;
                        lastSeq = 0;
                        lastLogSize = state->LogPath[0] ? FileSystem::GetSize(state->LogPath) : 0;
                        lastHeartbeatUs = 0;
                        lastScanUs = 0;
                        lastMetaUs = 0;
                        lastAliveUs = state->MetaLastAliveUs;
                        SStr_Copy(lastMetaApp, state->MetaAppName);
                        lastMetaPid = state->MetaAppPid;
                        lastMetaAlive = state->MetaAppAlive;
                        lastDisplayAlive = lastMetaAlive || (lastAliveUs && nowUs - lastAliveUs < c_stoppedGraceUs);
                        metaInitialized = false;
                        if (state->Attached) frameChanged = true;
                    }
                    attached = state->Attached;
                    snapGen = seenGeneration;
                    if (attached)
                    {
                        SStr_Copy(sessionFile, state->SessionFilePath);
                        if (!lastHeartbeatUs || nowUs - lastHeartbeatUs >= 250000ull)
                        {
                            state->Subscriber.TouchHeartbeat(nowUs);
                            lastHeartbeatUs = nowUs;
                        }
                        const u32 seq = state->Subscriber.LatestSeq();
                        if (seq != lastSeq) { lastSeq = seq; frameChanged = true; }
                        const u64 logSize = FileSystem::GetSize(state->LogPath);
                        if (logSize != lastLogSize) { lastLogSize = logSize; logChanged = true; }
                    }
                }

                const bool scanNow = state->ScanRequested.exchange(false, std::memory_order_acq_rel);
                if (scanNow || !lastScanUs || nowUs - lastScanUs >= 1000000ull)
                {
                    lastScanUs = nowUs;
                    SArena_Reset(watcherArena);
                    ActiveSession scanned[c_maxSessions] = {};
                    const u32 scannedCount = ListActiveSessions(watcherArena, scanned, c_maxSessions);
                    std::lock_guard<std::mutex> guard(state->Lock);
                    if (!SessionsEqual(scanned, scannedCount, state->ScannedSessions, state->ScannedSessionCount))
                    {
                        memcpy(state->ScannedSessions, scanned, sizeof(ActiveSession) * scannedCount);
                        state->ScannedSessionCount = scannedCount;
                        state->SessionsUpdated = true;
                        stateChanged = true;
                    }
                }

                const u64 metaIntervalUs = lastMetaAlive ? 1000000ull : 250000ull;
                if (attached && (!lastMetaUs || nowUs - lastMetaUs >= metaIntervalUs))
                {
                    lastMetaUs = nowUs;
                    SArena_Reset(watcherArena);
                    SChar appName[128] = {};
                    SStr_Copy(appName, lastMetaApp);
                    u64 pid = lastMetaPid;
                    bool alive = false;
                    const bool sessionExists = ReadSessionMeta(watcherArena, sessionFile, appName, 128, &pid, &alive);
                    if (alive) lastAliveUs = nowUs;
                    if (!sessionExists || alive)
                    {
                        std::lock_guard<std::mutex> guard(state->Lock);
                        if (state->Attached && state->SwitchGeneration == snapGen)
                        {
                            if (!sessionExists && state->Subscriber.IsOpen())
                            {
                                state->Subscriber.Close();
                                lastSeq = 0;
                                lastHeartbeatUs = 0;
                            }
                            else if (alive && !state->Subscriber.IsOpen() && state->LivePrefix[0])
                            {
                                state->Subscriber.Open(state->LivePrefix);
                                lastSeq = 0;
                                lastHeartbeatUs = 0;
                            }
                        }
                    }
                    const bool displayAlive = alive || (lastAliveUs && nowUs - lastAliveUs < c_stoppedGraceUs);
                    if (!metaInitialized || alive != lastMetaAlive || displayAlive != lastDisplayAlive
                        || pid != lastMetaPid || SStr_Compare(appName, lastMetaApp) != 0)
                    {
                        metaInitialized = true;
                        SStr_Copy(lastMetaApp, appName);
                        lastMetaPid = pid;
                        lastMetaAlive = alive;
                        lastDisplayAlive = displayAlive;
                        std::lock_guard<std::mutex> guard(state->Lock);
                        if (state->Attached && state->SwitchGeneration == snapGen)
                        {
                            state->MetaGeneration = snapGen;
                            SStr_Copy(state->MetaAppName, appName);
                            state->MetaAppPid = pid;
                            state->MetaAppAlive = alive;
                            state->MetaLastAliveUs = lastAliveUs;
                            state->MetaUpdated = true;
                            stateChanged = true;
                        }
                    }
                }

                if (frameChanged) state->FrameDirty.store(true, std::memory_order_release);
                if (logChanged) state->LogDirty.store(true, std::memory_order_release);
                if (stateChanged) state->StateDirty.store(true, std::memory_order_release);

                if ((frameChanged || logChanged || stateChanged) && state->Queue && !state->Stop.load(std::memory_order_acquire))
                    EventQueue::Call(state->Queue, OnWake, nullptr);

                SThreadSleep(8);
            }

            SArena_Release(watcherArena);
        }

        UI::ElementResult BuildAppBar(bool hasFrame, const ViewerPalette& p, u16 height)
        {
            SChar title[208];
            if (g_view->Attached && g_view->AppName[0])
                SStr_Format(title, S("%s \u00b7 %s"), g_view->AppName, g_view->SessionName[0] ? g_view->SessionName : S("default"));
            else if (g_view->Attached) SStr_Copy(title, g_view->SessionName[0] ? g_view->SessionName : S("Session"));
            else if (g_view->SessionCount) SStr_Format(title, S("Select session (%u)"), g_view->SessionCount);
            else SStr_Copy(title, S("Select session"));

            const bool live = g_view->Attached && hasFrame && IsDisplayAlive(g_view);
            UI::ElementResult pickerBtn = {};
            Studio::BeginBar(height);
            UI::BeginContainer(S("session"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center)
                .Gap(UI::Sp(6)).FlexShrink(1).MinWidth(UI::SizePixels(0)));
            {
                Studio::Logo(g_view->Logo);
                UI::Button::Begin(S("session_picker"),
                    UI::Button::Options{}
                        .Ghost()
                        .Small()
                        .FlexShrink(1)
                        .MinWidth(UI::SizePixels(0))
                        .MaxWidth(UI::SizePixels(UI::Sp(360)))
                        .Row()
                        .AlignItems(UI::AlignItems::Center)
                        .Gap(UI::Sp(UI::Theme::Spacing::XS)));
                {
                    if (g_view->Attached)
                    {
                        auto dot = UI::Badge::Options{}.Dot().Small().Margin(UI::Margin(0, UI::Sp(UI::Theme::Spacing::XS), 0, 0));
                        UI::Badge::Build(S("status_dot"), {}, live ? dot.Success() : dot.Neutral().BackgroundColor(p.TextMuted));
                    }
                    UI::Text(S("title"), Label(title), UI::TextOptions{}.TextWrap(UI::TextWrap::NoWrap)
                        .FlexShrink(1).MinWidth(UI::SizePixels(0)).TextOverflow(Renderer::TextOverflow::Ellipsis)
                        .FontWeight(Renderer::FontWeight::Medium));
                    UI::Icon(S("session_chevron"), Icons::Id::ChevronDownSmall,
                        UI::IconOptions{}.FlexShrink(0).FontColor(p.TextMuted).FontSize(UI::Em(UI::Theme::Type::Small)));
                }
                pickerBtn = UI::Button::End();
                if (pickerBtn.Box) UI::AppBar::AddControlArea(pickerBtn.Box->Geometry.BorderRect);
                if (g_view->Attached)
                {
                    const SChar* statusTip = live ? S("Live \u00b7 Switch session")
                        : (hasFrame ? S("Stopped \u00b7 Switch session") : S("Waiting for frames \u00b7 Switch session"));
                    UI::Tooltip::Build(S("session_tip"), pickerBtn, Label(statusTip), UI::Tooltip::Options{}.Bottom());
                }
                if (pickerBtn.Activated())
                {
                    g_view->ScanRequested.store(true, std::memory_order_release);
                    UI::DropdownMenu::Open(g_view->SessionMenu);
                }
            }
            UI::EndContainer();
            UI::AppBar::PlatformControls();
            UI::AppBar::End();
            return pickerBtn;
        }

        void BuildSessionMenu(const UI::ElementResult& anchor, const ViewerPalette& p)
        {
            auto* menu = g_view->SessionMenu;
            UI::DropdownMenu::Begin(S("session_menu"), menu, UI::DropdownMenu::Params::FromResult(anchor),
                UI::DropdownMenu::Options{}.PanelMinWidth(UI::Sp(280)).PanelMaxHeight(UI::Sp(360)));
            if (UI::DropdownMenu::AcceptsContent(menu))
            {
                if (!g_view->SessionCount)
                    UI::DropdownMenu::BuildItem(S("no_sessions"), menu, Label(S("No active sessions")), UI::DropdownMenu::ItemOptions{}.Disabled());
                for (u32 i = 0; i < g_view->SessionCount; ++i)
                {
                    const ActiveSession& s = g_view->Sessions[i];
                    SChar itemId[32];
                    SStr_Format(itemId, S("session_%u"), i);
                    SChar shortScope[128] = {};
                    if (!s.CurrentScope) FormatShortScope(s.Scope, shortScope, 128);
                    const bool active = g_view->Attached && !SStr_CompareIgnoreCaseAscii(g_view->LivePrefix, s.Prefix);
                    auto& item = UI::DropdownMenu::BeginItem(itemId, menu, UI::DropdownMenu::ItemOptions{}.Checked(active));
                    item.DataAs<UI::DropdownMenu::ItemResult>().Label = BuildSessionNameRow(S("session_row"), s, shortScope, p);
                    if (UI::DropdownMenu::EndItem(menu).Activated()) AttachSession(g_view, s);
                }
                if (g_view->Attached)
                {
                    UI::DropdownMenu::Separator(menu);
                    if (UI::DropdownMenu::BuildItem(S("detach_session"), menu, Label(S("Detach")),
                        UI::DropdownMenu::ItemOptions{}.Icon(Icons::Id::Eject)).Activated())
                        DetachSession(g_view);
                }
            }
            UI::DropdownMenu::End(menu);
        }

        void BuildActivityToggle(const ViewerPalette& p)
        {
            const bool open = g_view->Activity.IsOpen();
            const SString label = Label(open ? S("Hide timeline") : S("Show timeline"));
            auto options = UI::StatusBar::ItemOptions{}.Selected(open).Padding(UI::Padding(UI::Sp(5), UI::Sp(6))).FlexShrink(0);
            if (open) options.BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::AccentSubtle));
            UI::StatusBar::BeginItem(S("toggle_activity"), options).DataAs<UI::StatusBar::ItemResult>().Label = label;
            Studio::DockIcon(UI::Sheet::Side::Right, p.TextSecondary);
            const auto toggle = UI::StatusBar::EndItem();
            UI::Tooltip::Build(S("panel_tip"), toggle, label, UI::Tooltip::Options{}.Top());
            if (toggle.Activated()) g_view->Activity.Toggle();
        }

        void BuildFooter(bool hasFrame, const ViewerPalette& p, u16 height)
        {
            const bool compact = UI::GetWindowSize().Width < UI::Sp(620);
            UI::StatusBar::Begin(S("footer"), UI::StatusBar::Options{}.Small().Border(UI::Border(0))
                .Position(UI::Position::Absolute).Inset(UI::Inset(UI::InsetAuto, 0, 0, 0))
                .BackgroundColor(Color{}).Padding(UI::Padding(0, Studio::Rim())).Height(UI::SizePixels(height)));
            {
                if (hasFrame)
                {
                    SChar frameText[48];
                    SStr_Format(frameText, S("Frame %u"), g_view->FrameNumber);
                    UI::StatusBar::Text(S("frame_info"), Label(frameText));

                    if (!compact)
                    {
                        UI::Toolbar::Separator(S("sep_res"));
                        const u32 logicalW = g_view->Scale > 0.0f ? (u32)(g_view->Width / g_view->Scale + 0.5f) : g_view->Width;
                        const u32 logicalH = g_view->Scale > 0.0f ? (u32)(g_view->Height / g_view->Scale + 0.5f) : g_view->Height;
                        SChar res[64];
                        SStr_Format(res, S("%u \u00d7 %u @%.2gx"), logicalW, logicalH, g_view->Scale);
                        UI::StatusBar::Text(S("res_info"), Label(res));
                        UI::Toolbar::Separator(S("sep_theme"));
                        UI::StatusBar::Text(S("theme_info"), Label(g_view->AppDark ? S("Dark") : S("Light")));
                    }
                }
                else if (g_view->Attached)
                {
                    SChar waiting[128];
                    if (IsDefaultSessionName(g_view->SessionName)) SStr_Copy(waiting, S("Waiting for frames"));
                    else SStr_Format(waiting, S("Waiting for frames in '%s'"), g_view->SessionName);
                    UI::StatusBar::Text(S("frame_info"), Label(waiting), UI::TextOptions{}.FontColor(p.TextMuted));
                }
                else
                {
                    UI::StatusBar::Text(S("frame_info"), Label(S("No session selected")), UI::TextOptions{}.FontColor(p.TextMuted));
                }

                UI::Toolbar::Spacer(S("footer_spacer"));

                if (hasFrame)
                {
                    const bool panned = fabsf(g_view->PanX) >= 0.5f || fabsf(g_view->PanY) >= 0.5f;
                    if (panned)
                    {
                        const UI::StatusBar::ItemResult resetBtn = UI::StatusBar::BuildItem(S("pan_reset"),
                            compact ? SString{} : Label(S("Recenter")), Icons::Id::Bullseye);
                        UI::Tooltip::Build(S("pan_reset_tip"), resetBtn, Label(S("Reset pan (or double-click preview)")),
                            UI::Tooltip::Options{}.Top());
                        if (resetBtn.Activated())
                        {
                            ResetPan(g_view);
                            UI::RequestNextFrame(UI::FrameReason::Input);
                        }
                        UI::Toolbar::Separator(S("pan_sep"));
                    }

                    const bool atMin = !g_view->FitToWindow && g_view->EffectiveScale <= c_minZoom + 0.001f;
                    const bool atMax = !g_view->FitToWindow && g_view->EffectiveScale >= c_maxZoom - 0.001f;
                    const auto zoomOut = UI::StatusBar::BuildItem(S("zoom_out"), {}, Icons::Id::Remove, UI::StatusBar::ItemOptions{}.Disabled(atMin));
                    UI::Tooltip::Build(S("zoom_out_tip"), zoomOut, Label(S("Zoom out")), UI::Tooltip::Options{}.Top());
                    if (zoomOut.Activated()) StepZoom(g_view, -1);

                    SChar pct[16];
                    SStr_Format(pct, S("%u%%"), (u32)roundf(g_view->EffectiveScale * 100.0f));
                    const bool isActual = !g_view->FitToWindow && fabsf(g_view->EffectiveScale - 1.0f) < 0.005f;
                    const UI::StatusBar::ItemResult zoomPctBtn = UI::StatusBar::BuildItem(S("zoom_pct"), Label(pct), {},
                        UI::StatusBar::ItemOptions{}.Width(UI::SizePixels(UI::Sp(48))).TabularNums());
                    UI::Tooltip::Build(S("zoom_pct_tip"), zoomPctBtn,
                        Label(isActual ? S("Fit to window") : S("Zoom to 100% (1:1)")), UI::Tooltip::Options{}.Top());
                    if (zoomPctBtn.Activated())
                    {
                        if (isActual) FitCanvas(g_view);
                        else ApplyZoomAt(g_view, 1.0f);
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }

                    const auto zoomIn = UI::StatusBar::BuildItem(S("zoom_in"), {}, Icons::Id::Add, UI::StatusBar::ItemOptions{}.Disabled(atMax));
                    UI::Tooltip::Build(S("zoom_in_tip"), zoomIn, Label(S("Zoom in")), UI::Tooltip::Options{}.Top());
                    if (zoomIn.Activated()) StepZoom(g_view, +1);

                    UI::Toolbar::Separator(S("zoom_sep"));
                    const auto zoomMode = [](const SChar* id, const SChar* label, bool active) {
                        auto options = UI::StatusBar::ItemOptions{};
                        if (active) options.BackgroundColor(UI::Theme::GetColor(UI::Theme::ColorToken::AccentSubtle)).Selected();
                        return UI::StatusBar::BuildItem(id, Label(label), {}, options).Activated();
                    };
                    if (zoomMode(S("zoom_fit"), S("Fit"), g_view->FitToWindow && !panned))
                    {
                        FitCanvas(g_view);
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }
                    if (zoomMode(S("zoom_actual"), S("1:1"), isActual))
                    {
                        ApplyZoomAt(g_view, 1.0f);
                        ResetPan(g_view);
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }
                    UI::Toolbar::Separator(S("activity_sep"));
                }
                BuildActivityToggle(p);
            }
            UI::StatusBar::End();
        }

        void ViewInitialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g_view = new (SArena_AllocRaw(permanentArena, sizeof(ViewerState), alignof(ViewerState))) ViewerState();
            g_view->PixelArena = SArena_Create({ .Name = "viewer_pixels" });
            g_view->ScratchArena = SArena_Create({ .Name = "viewer_scratch" });
            g_view->Log.Initialize();
            g_view->Activity.Flyout = UI::Popover::MakeState();
            const auto logo = Image::LoadFromMemory(g_loopui_view_icon_png, sizeof(g_loopui_view_icon_png));
            S_FAIL_IF(!logo.Succeeded(), S("Cannot decode the View icon"));
            g_view->Logo = logo.Image;
            g_view->SessionMenu = UI::DropdownMenu::MakeState();
            g_view->Queue = EventQueue::Current();

            UI::Input::ClearDefaultBindings(UI::Input::Builtins::SelectTab[0]);
            g_view->ActionZoomIn = UI::Input::RegisterAction(S("view.zoomIn"),
                UI::Input::ActionOptions{}.Label(S("Zoom in")).Default(::Input::PrimaryChord(::Input::Keys::Character(u'='))));
            g_view->ActionZoomOut = UI::Input::RegisterAction(S("view.zoomOut"),
                UI::Input::ActionOptions{}.Label(S("Zoom out")).Default(::Input::PrimaryChord(::Input::Keys::Character(u'-'))));
            g_view->ActionZoomFit = UI::Input::RegisterAction(S("view.zoomFit"),
                UI::Input::ActionOptions{}.Label(S("Fit to window")).Default(::Input::PrimaryChord(::Input::Keys::Character(u'0'))));
            g_view->ActionZoomActual = UI::Input::RegisterAction(S("view.zoomActual"),
                UI::Input::ActionOptions{}.Label(S("Actual size (100%)")).Default(::Input::PrimaryChord(::Input::Keys::Character(u'1'))));

            RefreshSessionsInitial(g_view);
            if (g_initialSession.Prefix[0]) AttachSession(g_view, g_initialSession);
            else if (g_view->SessionCount == 1) AttachSession(g_view, g_view->Sessions[0]);

            g_view->Watcher = std::thread(WatcherLoop, g_view);
        }

        void ViewBegin()
        {
            if (!g_view) return;
            const bool frameDirty = g_view->FrameDirty.exchange(false, std::memory_order_acq_rel);
            const bool logDirty = g_view->LogDirty.exchange(false, std::memory_order_acq_rel);
            const bool stateDirty = g_view->StateDirty.exchange(false, std::memory_order_acq_rel);
            if (!frameDirty && !logDirty && !stateDirty) return;

            if (stateDirty)
            {
                std::lock_guard<std::mutex> guard(g_view->Lock);
                if (g_view->SessionsUpdated)
                {
                    memcpy(g_view->Sessions, g_view->ScannedSessions, sizeof(ActiveSession) * g_view->ScannedSessionCount);
                    g_view->SessionCount = g_view->ScannedSessionCount;
                    g_view->SessionsUpdated = false;
                }
                if (g_view->MetaUpdated && g_view->Attached && g_view->MetaGeneration == g_view->SwitchGeneration)
                {
                    if (g_view->MetaAppName[0]) SStr_Copy(g_view->AppName, g_view->MetaAppName);
                    g_view->AppAlive = g_view->MetaAppAlive;
                    g_view->LastAliveUs = g_view->MetaLastAliveUs;
                    g_view->MetaUpdated = false;
                }
            }

            if (g_view->Attached)
            {
                if (frameDirty)
                {
                    SArena_Reset(g_view->PixelArena);
                    Automation::LiveFrame::Frame frame = {};
                    bool gotFrame = false;
                    {
                        std::lock_guard<std::mutex> guard(g_view->Lock);
                        gotFrame = g_view->Subscriber.Read(&frame, g_view->PixelArena);
                    }
                    if (gotFrame)
                    {
                        const Image::LoadResult loaded = Image::LoadFromPixels(
                            { frame.Width, frame.Height, frame.Stride, frame.Pixels },
                            { .GenerateMipmaps = false, .DiscardPixels = true });
                        if (loaded.Succeeded())
                        {
                            if (Image::IsValid(g_view->FrameImage)) Image::Release(&g_view->FrameImage);
                            g_view->FrameImage = loaded.Image;
                            g_view->FrameNumber = frame.FrameNumber;
                            g_view->Width = frame.Width;
                            g_view->Height = frame.Height;
                            g_view->Scale = frame.Scale;
                            g_view->AppDark = frame.Dark;
                        }
                    }
                }

                if (logDirty)
                {
                    SArena_Reset(g_view->ScratchArena);
                    PollActivityLog(g_view->LogPath, g_view->ScratchArena, &g_view->LogOffset, AppendLogLine, g_view);
                }
            }
        }

        void ViewBuild()
        {
            const bool hasFrame = Image::IsValid(g_view->FrameImage);
            const ViewerPalette p;

            const u16 top = Studio::BarHeight(c_barHeight);
            const u16 bottom = UI::Sp(c_footerHeight);
            const auto picker = BuildAppBar(hasFrame, p, top);
            BuildSessionMenu(picker, p);

            g_view->Log.BuildWorkspace(p, g_view->Activity.Pinned, g_view->Activity.Compact(),
                UI::Padding(top, Studio::Rim(), bottom), BuildCanvas);

            // Keep the footer toggle reachable above the narrow panel's light-dismiss backdrop.
            UI::BeginFloatingLayer(UI::Layer::Overlay);
            g_view->Activity.BuildFlyout(UI::Sp(ActivityLog::DefaultWidth), top, bottom, UI::Sheet::Side::Right,
                [&] { g_view->Log.Build(p); });
            UI::EndFloatingLayer();
            UI::BeginFloatingLayer(UI::Layer::Chrome);
            BuildFooter(hasFrame, p, bottom);
            UI::EndFloatingLayer();
        }

        void ResetSessionState(ViewerState* state)
        {
            if (Image::IsValid(state->FrameImage)) Image::Release(&state->FrameImage);
            state->FrameNumber = 0;
            state->Width = 0;
            state->Height = 0;
            state->Scale = 1.0f;
            state->AppDark = true;
            state->AppAlive = false;
            state->LastAliveUs = 0;
            state->EffectiveScale = 1.0f;
            FitCanvas(state);
            state->SessionName[0] = 0;
            state->AppName[0] = 0;
            state->Log.Clear();
            state->LogOffset = 0;
        }

        void ViewShutdown()
        {
            if (!g_view) return;
            g_view->Stop.store(true, std::memory_order_release);
            if (g_view->Watcher.joinable()) g_view->Watcher.join();
            Image::Release(&g_view->Logo);
            if (Image::IsValid(g_view->FrameImage)) Image::Release(&g_view->FrameImage);
            g_view->Subscriber.Close();
            g_view->Log.Release();
            UI::Popover::ReleaseState(g_view->Activity.Flyout);
            UI::DropdownMenu::ReleaseState(g_view->SessionMenu);
            g_view->SessionMenu = nullptr;
            SArena_Release(g_view->PixelArena);
            SArena_Release(g_view->ScratchArena);
            g_view->~ViewerState();
            g_view = nullptr;
        }
    }

    void FormatShortScope(const SChar* scope, SChar* out, u32 capacity)
    {
        if (!capacity) return;
        out[0] = 0;
        if (!scope || !scope[0]) return;
        u32 end = SStr_Length(scope);
        while (end > 1 && (scope[end - 1] == u'/' || scope[end - 1] == u'\\')) --end;
        u32 slashes = 0;
        u32 start = end;
        while (start > 0)
        {
            const SChar c = scope[start - 1];
            if ((c == u'/' || c == u'\\') && ++slashes == 2) break;
            --start;
        }
        SStr_CopyCounted(out, capacity, scope + start, end - start);
        for (SChar* c = out; *c; ++c)
            if (*c == u'\\') *c = u'/';
    }

    void AttachSession(ViewerState* state, const ActiveSession& session)
    {
        if (!session.Prefix[0]) return;
        if (state->Attached && !SStr_CompareIgnoreCaseAscii(state->LivePrefix, session.Prefix)) return;

        ResetSessionState(state);
        u64 pid = session.Pid;
        state->AppAlive = pid != 0;
        SStr_Copy(state->SessionName, session.Name);
        SStr_Copy(state->AppName, session.App);

        SChar sessionFile[c_maxPath] = {};
        SStr_Format(sessionFile, S("%s.json"), session.Prefix);
        if (!pid)
        {
            SArena_Reset(state->ScratchArena);
            ReadSessionMeta(state->ScratchArena, sessionFile, state->AppName, 128, &pid, &state->AppAlive);
        }
        if (state->AppAlive) state->LastAliveUs = Time::GetTickCountUs();

        {
            std::lock_guard<std::mutex> guard(state->Lock);
            SStr_Copy(state->LivePrefix, session.Prefix);
            SStr_Format(state->LogPath, S("%s.log"), session.Prefix);
            SStr_Copy(state->SessionFilePath, sessionFile);
            state->Subscriber.Open(state->LivePrefix);
            state->Attached = true;
            ++state->SwitchGeneration;
            state->MetaGeneration = state->SwitchGeneration;
            SStr_Copy(state->MetaAppName, state->AppName);
            state->MetaAppPid = pid;
            state->MetaAppAlive = state->AppAlive;
            state->MetaLastAliveUs = state->LastAliveUs;
            state->MetaUpdated = false;
        }

        SArena_Reset(state->ScratchArena);
        ReadActivityTail(state->LogPath, g_initialTail, state->ScratchArena, &state->LogOffset, AppendLogLine, state);
        state->FrameDirty.store(true, std::memory_order_release);
        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    void DetachSession(ViewerState* state)
    {
        if (!state->Attached) return;

        ResetSessionState(state);
        {
            std::lock_guard<std::mutex> guard(state->Lock);
            state->Subscriber.Close();
            state->LivePrefix[0] = 0;
            state->LogPath[0] = 0;
            state->SessionFilePath[0] = 0;
            state->Attached = false;
            ++state->SwitchGeneration;
            state->MetaGeneration = state->SwitchGeneration;
            state->MetaAppName[0] = 0;
            state->MetaAppPid = 0;
            state->MetaAppAlive = false;
            state->MetaLastAliveUs = 0;
            state->MetaUpdated = false;
        }

        UI::RequestNextFrame(UI::FrameReason::Input);
    }

    SString BuildSessionNameRow(const SChar* id, const ActiveSession& session, const SChar* scopeSuffix, const ViewerPalette& p)
    {
        const SString primary = Label(session.App[0] ? session.App : S("App"));
        UI::BeginContainer(id, UI::ElementOptions{}
                                   .Width(UI::SizeFit())
                                   .Height(UI::SizeFit())
                                   .Row()
                                   .AlignItems(UI::AlignItems::Center)
                                   .Gap(UI::Sp(UI::Theme::Spacing::S)));
        {
            auto text = UI::TextOptions{}.TextWrap(UI::TextWrap::NoWrap).TextOverflow(Renderer::TextOverflow::Ellipsis);
            UI::Text(S("app"), primary, text);
            text.FontColor(p.TextMuted);
            if (!IsDefaultSessionName(session.Name)) UI::Text(S("session"), Label(session.Name), text);
            if (scopeSuffix && scopeSuffix[0])
            {
                SChar scopeLabel[140];
                SStr_Format(scopeLabel, S("(%s)"), scopeSuffix);
                UI::Text(S("scope"), Label(scopeLabel), text.FontSize(UI::Em(UI::Theme::Type::Caption)));
            }
        }
        UI::EndContainer();
        return primary;
    }

    int RunView(const Platform::Arguments& arguments)
    {
        Reset();
        i64 tail = 0;
        if (!Parse(arguments, Bit(OTail) | Bit(OForeground), 0, 0)
            || !OptionInteger(OTail, 0, (i64)c_maxLogEntries, 50, &tail, S("--tail takes an entry count from 0 to 1000.")))
            return Usage();

        if (!Has(OForeground))
            return RelaunchDetached(arguments, true);

        g_initialSession = {};
        g_initialTail = (u32)tail;
        if (g_session.Name && g_session.Name[0])
        {
            SStr_Copy(g_initialSession.Name, g_session.Name);
            if (!SessionFile(g_session.Name, S(""), g_initialSession.Prefix))
            {
                FailTransport(S("session_failed"));
                return Emit(0);
            }
        }

        Host::Config config = {};
        config.AppName = S("LoopUI View");
        config.LogName = S("loopui-view");
#if defined(_WIN32)
        config.AppIconResource = S("LOOPUI_APP_ICON");
#elif defined(__APPLE__)
        config.AppIconPng = g_loopui_view_icon_png;
        config.AppIconPngSize = (u32)sizeof(g_loopui_view_icon_png);
#endif
        config.Initialize = ViewInitialize;
        config.Begin = ViewBegin;
        config.Build = ViewBuild;
        config.Shutdown = ViewShutdown;
        return Host::RunWindow(config);
    }
}

namespace Harness::Cli
{
    int View(const Platform::Arguments& arguments) { return ViewApp::RunView(arguments); }
}
