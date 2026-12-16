#include "loopui/pch.h"
#include "harness/cli/view/state.h"
#include "loopui/core/time.h"
#include "loopui/host/host.h"
#include "loopui/platform/logging/logger.h"
#include "loopui/ui/components/composites/overlays/tooltip.h"
#include "loopui/ui/components/controls/app_bar.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/toolbar.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"
#if defined(__APPLE__)
#include "loopui_view_icon.h"
#endif

namespace Harness::Cli::ViewApp
{
    LaunchContext g_launch = {};
    ViewerState* g_view = nullptr;

    namespace
    {
        constexpr u64 c_stoppedGraceUs = 1500000ull;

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
                if (Protocol::Decode(scratch, (const char*)data, (u32)size, &value) && Json::IsObject(&value))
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

                Platform::Pause(8);
            }

            SArena_Release(watcherArena);
        }

        ViewerPalette ReadPalette()
        {
            return {
                .Surface = UI::Theme::GetColor(UI::Theme::ColorToken::Surface),
                .SurfaceRaised = UI::Theme::GetColor(UI::Theme::ColorToken::SurfaceRaised),
                .Background = UI::Theme::GetColor(UI::Theme::ColorToken::Background),
                .Border = UI::Theme::GetColor(UI::Theme::ColorToken::BorderSubtle),
                .BorderStrong = UI::Theme::GetColor(UI::Theme::ColorToken::BorderStrong),
                .Accent = UI::Theme::GetColor(UI::Theme::ColorToken::Accent),
                .AccentSubtle = UI::Theme::GetColor(UI::Theme::ColorToken::AccentSubtle),
                .TextMuted = UI::Theme::GetColor(UI::Theme::ColorToken::TextMuted),
                .TextSecondary = UI::Theme::GetColor(UI::Theme::ColorToken::TextSecondary),
                .Success = UI::Theme::GetColor(UI::Theme::ColorToken::Success),
                .Danger = UI::Theme::GetColor(UI::Theme::ColorToken::Danger),
                .Warning = UI::Theme::GetColor(UI::Theme::ColorToken::Warning),
                .Info = UI::Theme::GetColor(UI::Theme::ColorToken::Info),
            };
        }

        UI::ElementResult BuildAppBar(bool hasFrame, const ViewerPalette& p)
        {
            SChar title[192];
            const SChar* sessionSubtitle = nullptr;
            if (g_view->Attached)
            {
                if (g_view->AppName[0])
                {
                    SStr_Copy(title, g_view->AppName);
                    if (!IsDefaultSessionName(g_view->SessionName)) sessionSubtitle = g_view->SessionName;
                }
                else
                {
                    SStr_Copy(title, g_view->SessionName[0] ? g_view->SessionName : S("Session"));
                }
            }
            else if (g_view->SessionCount > 0)
            {
                SStr_Format(title, S("Select session (%u)"), g_view->SessionCount);
            }
            else
            {
                SStr_Copy(title, S("LoopUI View"));
            }

            const bool live = g_view->Attached && hasFrame && IsDisplayAlive(g_view);
            const u16 barHeight = UI::AppBar::Height();
            const u16 pickerHeight = SmallButtonHeight();
            const u16 barInset = barHeight > pickerHeight ? (u16)((barHeight - pickerHeight) / 2u) : 0u;

            UI::ElementResult pickerBtn = {};
            UI::AppBar::Begin(S("app_bar"), UI::AppBar::Options{}.ContentPadding(UI::Padding(0, barInset)));
            {
                UI::Button::Begin(S("session_picker"),
                    UI::Button::Options{}
                        .Ghost()
                        .Small()
                        .Row()
                        .AlignItems(UI::AlignItems::Center)
                        .Gap(UI::Sp(UI::Theme::Spacing::XS)));
                {
                    if (g_view->Attached)
                    {
                        const UI::Margin dotMargin = UI::Margin(0, UI::Sp(UI::Theme::Spacing::XS), 0, 0);
                        UI::Badge::Build(S("status_dot"), Label(S("")),
                            live ? UI::Badge::Options{}.Success().Dot().Small().Margin(dotMargin)
                                 : UI::Badge::Options{}.Neutral().Dot().Small().BackgroundColor(p.TextMuted).Margin(dotMargin));
                    }
                    UI::Text(S("title"), Label(title));
                    if (sessionSubtitle)
                    {
                        UI::Text(S("session_subtitle"), Label(sessionSubtitle),
                            UI::TextOptions{}.FontColor(p.TextMuted).Margin(UI::Margin(0, 0, 0, UI::Sp(UI::Theme::Spacing::XXS))));
                    }
                    UI::Icon(S("session_chevron"), Icons::Id::ChevronDownSmall,
                        UI::IconOptions{}.FontColor(p.TextMuted).FontSize(UI::Em(UI::Theme::Type::Small)));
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

                UI::AppBar::PlatformControls();
            }
            UI::AppBar::End();
            return pickerBtn;
        }

        void BuildSessionMenu(const UI::ElementResult& anchor, const ViewerPalette& p)
        {
            UI::DropdownMenu::Begin(S("session_menu"), g_view->SessionMenu,
                UI::DropdownMenu::Params::FromResult(anchor),
                UI::DropdownMenu::Options{}.PanelMinWidth(UI::Sp(280)).PanelMaxHeight(UI::Sp(360)));
            {
                if (UI::DropdownMenu::AcceptsContent(g_view->SessionMenu))
                {
                    if (g_view->SessionCount == 0)
                    {
                        UI::DropdownMenu::BuildItem(S("no_sessions"), g_view->SessionMenu, Label(S("No active sessions")),
                            UI::DropdownMenu::ItemOptions{}.Disabled());
                    }
                    else
                    {
                        for (u32 i = 0; i < g_view->SessionCount; ++i)
                        {
                            const ActiveSession& s = g_view->Sessions[i];
                            SChar itemId[32];
                            SStr_Format(itemId, S("session_%u"), i);
                            SChar shortScope[128];
                            FormatShortScope(s.Scope, shortScope, 128);
                            const SChar* app = s.App[0] ? s.App : S("App");
                            const bool active = g_view->Attached && !SStr_CompareIgnoreCaseAscii(g_view->LivePrefix, s.Prefix);
                            UI::Element& item = UI::DropdownMenu::BeginItem(itemId, g_view->SessionMenu,
                                UI::DropdownMenu::ItemOptions{}.Checked(active));
                            item.DataAs<UI::DropdownMenu::ItemResult>().Label = Label(app);
                            {
                                BuildSessionNameRow(S("session_row"), app, s.Name, !s.CurrentScope ? shortScope : nullptr, p);
                            }
                            if (UI::DropdownMenu::EndItem(g_view->SessionMenu).Activated())
                                AttachSession(g_view, s);
                        }
                    }

                    if (g_view->Attached)
                    {
                        UI::DropdownMenu::Separator(g_view->SessionMenu);
                        if (UI::DropdownMenu::BuildItem(S("detach_session"), g_view->SessionMenu, Label(S("Detach")),
                                UI::DropdownMenu::ItemOptions{}.Icon(Icons::Id::Eject))
                                .Activated())
                            DetachSession(g_view);
                    }
                }
            }
            UI::DropdownMenu::End(g_view->SessionMenu);
        }

        void BuildFooter(bool hasFrame, const ViewerPalette& p)
        {
            UI::StatusBar::Begin(S("footer"), UI::StatusBar::Options{}.Small().Border(UI::Border(0)).MinHeight(UI::SizePixels(UI::Sp(28))));
            {
                if (hasFrame)
                {
                    SChar frameText[48];
                    SStr_Format(frameText, S("Frame %u"), g_view->FrameNumber);
                    UI::StatusBar::Text(S("frame_info"), Label(frameText));

                    UI::Toolbar::Separator(S("sep_theme"));
                    UI::StatusBar::Text(S("theme_info"), Label(g_view->AppDark ? S("Dark") : S("Light")));

                    UI::Toolbar::Separator(S("sep_res"));
                    const u32 logicalW = g_view->Scale > 0.0f ? (u32)(g_view->Width / g_view->Scale + 0.5f) : g_view->Width;
                    const u32 logicalH = g_view->Scale > 0.0f ? (u32)(g_view->Height / g_view->Scale + 0.5f) : g_view->Height;
                    SChar res[64];
                    SStr_Format(res, S("%ux%u @%.2gx"), logicalW, logicalH, g_view->Scale);
                    UI::StatusBar::Text(S("res_info"), Label(res));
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
                            Label(S("Recenter")), Icons::Id::Bullseye);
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

                    const UI::StatusBar::ItemResult zoomOutBtn = UI::StatusBar::BuildItem(S("zoom_out"), SString{}, Icons::Id::ZoomOut,
                        UI::StatusBar::ItemOptions{}.Disabled(atMin));
                    UI::Tooltip::Build(S("zoom_out_tip"), zoomOutBtn, Label(S("Zoom out")), UI::Tooltip::Options{}.Top());
                    if (zoomOutBtn.Activated())
                    {
                        ApplyZoomAt(g_view, StepZoom(g_view->EffectiveScale, -1), 0.0f, 0.0f);
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }

                    SChar pct[16];
                    SStr_Format(pct, S("%u%%"), (u32)roundf(g_view->EffectiveScale * 100.0f));
                    const bool isActual = !g_view->FitToWindow && fabsf(g_view->Zoom - 1.0f) < 0.005f;
                    const UI::StatusBar::ItemResult zoomPctBtn = UI::StatusBar::BuildItem(S("zoom_pct"), Label(pct), {},
                        UI::StatusBar::ItemOptions{}.Width(UI::SizePixels(UI::Sp(48))).TabularNums());
                    UI::Tooltip::Build(S("zoom_pct_tip"), zoomPctBtn,
                        Label(isActual ? S("Fit to window") : S("Zoom to 100% (1:1)")), UI::Tooltip::Options{}.Top());
                    if (zoomPctBtn.Activated())
                    {
                        if (isActual) FitCanvas(g_view);
                        else ApplyZoomAt(g_view, 1.0f, 0.0f, 0.0f);
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }

                    const UI::StatusBar::ItemResult zoomInBtn = UI::StatusBar::BuildItem(S("zoom_in"), SString{}, Icons::Id::ZoomIn,
                        UI::StatusBar::ItemOptions{}.Disabled(atMax));
                    UI::Tooltip::Build(S("zoom_in_tip"), zoomInBtn, Label(S("Zoom in")), UI::Tooltip::Options{}.Top());
                    if (zoomInBtn.Activated())
                    {
                        ApplyZoomAt(g_view, StepZoom(g_view->EffectiveScale, +1), 0.0f, 0.0f);
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }

                    const bool showFit = !g_view->FitToWindow || panned;
                    const UI::StatusBar::ItemResult zoomBtn = UI::StatusBar::BuildItem(S("zoom_toggle"),
                        Label(showFit ? S("Fit") : S("1:1")), Icons::Id::FitPage,
                        UI::StatusBar::ItemOptions{}.Width(UI::SizePixels(UI::Sp(52))));
                    UI::Tooltip::Build(S("zoom_tip"), zoomBtn,
                        Label(showFit ? S("Fit to window") : S("Zoom to 100% (1:1)")), UI::Tooltip::Options{}.Top());
                    if (zoomBtn.Activated())
                    {
                        if (showFit) FitCanvas(g_view);
                        else { g_view->FitToWindow = false; g_view->Zoom = 1.0f; ResetPan(g_view); }
                        UI::RequestNextFrame(UI::FrameReason::Input);
                    }
                }
            }
            UI::StatusBar::End();
        }

        void ViewInitialize(SArena* permanentArena, SArena*, const SChar*)
        {
            g_view = new (SArena_AllocRaw(permanentArena, sizeof(ViewerState), alignof(ViewerState))) ViewerState();
            g_view->PixelArena = SArena_Create({ .Name = "viewer_pixels" });
            g_view->ScratchArena = SArena_Create({ .Name = "viewer_scratch" });
            g_view->ActivityList = UI::ListView::MakeState();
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
            if (g_launch.LivePrefix[0])
            {
                ActiveSession target = {};
                SStr_Copy(target.Name, g_launch.SessionName);
                SStr_Copy(target.Prefix, g_launch.LivePrefix);
                AttachSession(g_view, target);
            }
            else if (g_view->SessionCount == 1)
            {
                AttachSession(g_view, g_view->Sessions[0]);
            }

            g_view->Watcher = std::thread(WatcherLoop, g_view);
        }

        bool SetFramePixels(const LiveFrame::Frame& frame)
        {
            const Image::PixelView pixels = { frame.Width, frame.Height, frame.Stride, frame.Pixels };
            if (Image::IsValid(g_view->FrameImage) && g_view->Width == frame.Width && g_view->Height == frame.Height)
            {
                const auto error = Image::UpdatePixels(g_view->FrameImage, pixels);
                if (error == Image::Error::None) return true;
                Log::Warn("Live frame update failed (code %u), reloading image", (u32)error);
            }

            const auto loaded = Image::LoadFromPixels(pixels, { .GenerateMipmaps = false });
            if (!loaded.Succeeded())
            {
                Log::Error("Live frame load failed (code %u)", (u32)loaded.Error);
                return false;
            }
            Image::Release(&g_view->FrameImage);
            g_view->FrameImage = loaded.Image;
            return true;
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
                    g_view->AppPid = g_view->MetaAppPid;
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
                    LiveFrame::Frame frame = {};
                    bool gotFrame = false;
                    {
                        std::lock_guard<std::mutex> guard(g_view->Lock);
                        gotFrame = g_view->Subscriber.Read(&frame, g_view->PixelArena);
                    }
                    if (gotFrame && SetFramePixels(frame))
                    {
                        g_view->FrameNumber = frame.FrameNumber;
                        g_view->Width = frame.Width;
                        g_view->Height = frame.Height;
                        g_view->Scale = frame.Scale;
                        g_view->AppDark = frame.Dark;
                        g_view->AppPid = frame.Pid;
                    }
                }

                if (logDirty) PollLog(g_view);
            }
        }

        void ViewBuild()
        {
            const bool hasFrame = Image::IsValid(g_view->FrameImage);
            const ViewerPalette p = ReadPalette();

            const UI::ElementResult pickerBtn = BuildAppBar(hasFrame, p);
            BuildSessionMenu(pickerBtn, p);

            UI::BeginContainer(S("root"), UI::ElementOptions{}
                                              .Width(UI::SizeFill())
                                              .Height(UI::SizeFill())
                                              .Column()
                                              .Padding(UI::Padding(UI::AppBar::Height(), 0, 0, 0))
                                              .BackgroundColor(p.Surface));
            {
                UI::BeginContainer(S("body"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Row());
                {
                    BuildCanvas(p);
                    BuildActivitySidebar(p);
                }
                UI::EndContainer();

                BuildFooter(hasFrame, p);
            }
            UI::EndContainer();
        }

        void ResetSessionState(ViewerState* state)
        {
            if (Image::IsValid(state->FrameImage)) Image::Release(&state->FrameImage);
            state->FrameNumber = 0;
            state->Width = 0;
            state->Height = 0;
            state->Scale = 1.0f;
            state->AppDark = true;
            state->AppPid = 0;
            state->AppAlive = false;
            state->LastAliveUs = 0;
            state->Zoom = 1.0f;
            FitCanvas(state);
            state->SessionName[0] = 0;
            state->AppName[0] = 0;
            ClearLog(state, true);
        }

        void ViewShutdown()
        {
            if (!g_view) return;
            g_view->Stop.store(true, std::memory_order_release);
            if (g_view->Watcher.joinable()) g_view->Watcher.join();
            if (Image::IsValid(g_view->FrameImage)) Image::Release(&g_view->FrameImage);
            g_view->Subscriber.Close();
            FreeAllEntryDetails(g_view);
            UI::ListView::ReleaseState(g_view->ActivityList);
            g_view->ActivityList = nullptr;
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
        const u32 len = end - start;
        SStr_CopyCounted(out, capacity, scope + start, len < capacity ? len : capacity - 1);
        for (SChar* c = out; *c; ++c)
            if (*c == u'\\') *c = u'/';
    }

    void AttachSession(ViewerState* state, const ActiveSession& session)
    {
        if (!session.Prefix[0]) return;
        if (state->Attached && !SStr_CompareIgnoreCaseAscii(state->LivePrefix, session.Prefix)) return;

        ResetSessionState(state);
        state->AppPid = session.Pid;
        state->AppAlive = session.Pid != 0;
        state->LastAliveUs = state->AppAlive ? Time::GetTickCountUs() : 0;
        SStr_Copy(state->SessionName, session.Name);
        SStr_Copy(state->AppName, session.App);

        SChar sessionFile[c_maxPath] = {};
        SStr_Format(sessionFile, S("%s.json"), session.Prefix);
        if (!session.Pid)
        {
            SArena_Reset(state->ScratchArena);
            ReadSessionMeta(state->ScratchArena, sessionFile, state->AppName, 128, &state->AppPid, &state->AppAlive);
            if (state->AppAlive) state->LastAliveUs = Time::GetTickCountUs();
        }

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
            state->MetaAppPid = state->AppPid;
            state->MetaAppAlive = state->AppAlive;
            state->MetaLastAliveUs = state->LastAliveUs;
            state->MetaUpdated = false;
        }

        LoadInitialLog(state);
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

    void BuildSessionNameRow(const SChar* id, const SChar* app, const SChar* session, const SChar* scopeSuffix, const ViewerPalette& p)
    {
        const SChar* primary = app && app[0] ? app : S("App");
        UI::BeginContainer(id, UI::ElementOptions{}
                                   .Width(UI::SizeFit())
                                   .Height(UI::SizeFit())
                                   .Row()
                                   .AlignItems(UI::AlignItems::Center)
                                   .Gap(UI::Sp(UI::Theme::Spacing::S)));
        {
            UI::Text(S("app"), Label(primary),
                UI::TextOptions{}.TextWrap(UI::TextWrap::NoWrap).TextOverflow(Renderer::TextOverflow::Ellipsis));
            if (!IsDefaultSessionName(session))
            {
                UI::Text(S("session"), Label(session),
                    UI::TextOptions{}.FontColor(p.TextMuted).TextWrap(UI::TextWrap::NoWrap).TextOverflow(Renderer::TextOverflow::Ellipsis));
            }
            if (scopeSuffix && scopeSuffix[0])
            {
                SChar scopeLabel[140];
                SStr_Format(scopeLabel, S("(%s)"), scopeSuffix);
                UI::Text(S("scope"), Label(scopeLabel),
                    UI::TextOptions{}
                        .FontColor(p.TextMuted)
                        .FontSize(UI::Em(UI::Theme::Type::Caption))
                        .TextWrap(UI::TextWrap::NoWrap)
                        .TextOverflow(Renderer::TextOverflow::Ellipsis));
            }
        }
        UI::EndContainer();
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

        g_launch = {};
        g_launch.InitialTail = (u32)tail;
        if (g_session.Name && g_session.Name[0])
        {
            SStr_Copy(g_launch.SessionName, g_session.Name);
            if (!SessionFile(g_session.Name, S(""), g_launch.LivePrefix))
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
