#include "loopui/pch.h"
#include "harness/cli/view/state.h"
#include "loopui/ui/components/controls/badge.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/controls/app_bar.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/image.h"
#include "loopui/ui/components/primitives/text.h"

namespace Harness::Cli::ViewApp
{
    namespace
    {
        constexpr f32 c_zoomSteps[] = { 0.25f, 0.33f, 0.50f, 0.67f, 0.75f, 1.0f, 1.25f, 1.50f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f };

        void BuildPreviewFrame(UI::Element& canvas, u16 canvasPad, u32 viewW, u32 viewH, const ViewerPalette& p)
        {
            const u32 rawW = viewW > (u32)canvasPad * 2u ? viewW - (u32)canvasPad * 2u : 1u;
            const u32 rawH = viewH > (u32)canvasPad * 2u ? viewH - (u32)canvasPad * 2u : 1u;
            const u32 availW = rawW > 2u ? rawW - 2u : 1u;
            const u32 availH = rawH > 2u ? rawH - 2u : 1u;
            const f32 scaleX = (f32)availW / (f32)g_view->Width;
            const f32 scaleY = (f32)availH / (f32)g_view->Height;
            const f32 fitScale = max(0.05f, scaleX < scaleY ? scaleX : scaleY);
            g_view->EffectiveScale = g_view->FitToWindow ? fitScale : ClampZoom(g_view->Zoom);

            const Rect32 pr = canvas.Geometry.PaddingRect;
            const f32 centerX = (pr.Right > pr.Left ? (f32)pr.Left : 0.0f) + (f32)viewW * 0.5f;
            const f32 centerY = (pr.Bottom > pr.Top ? (f32)pr.Top : (f32)UI::AppBar::Height() + 1.0f) + (f32)viewH * 0.5f;

            if (UI::Input::Use(g_view->ActionZoomIn))
            {
                ApplyZoomAt(g_view, StepZoom(g_view->EffectiveScale, +1), 0.0f, 0.0f);
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
            if (UI::Input::Use(g_view->ActionZoomOut))
            {
                ApplyZoomAt(g_view, StepZoom(g_view->EffectiveScale, -1), 0.0f, 0.0f);
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
            if (UI::Input::Use(g_view->ActionZoomFit))
            {
                FitCanvas(g_view);
                g_view->EffectiveScale = fitScale;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
            if (UI::Input::Use(g_view->ActionZoomActual))
            {
                ApplyZoomAt(g_view, 1.0f, 0.0f, 0.0f);
                UI::RequestNextFrame(UI::FrameReason::Input);
            }

            for (UI::Event* evt = nullptr; UI::NextEvent(&evt);)
            {
                if (evt->Kind != UI::EventKind::Magnify || evt->TargetID != canvas.ID) continue;
                if (evt->MagnifyDelta != 0.0f)
                {
                    ApplyZoomAt(g_view, g_view->EffectiveScale * expf(evt->MagnifyDelta),
                        (f32)evt->Position.X - centerX, (f32)evt->Position.Y - centerY);
                }
                UI::ConsumeEvent(evt);
            }

            UI::ConsumeScrollEvents(canvas.ID, UI::ScrollAxes::Both, [&](const UI::Event& evt, UI::WheelDelta delta)
            {
                const bool zoomMod = ::Input::HasPrimaryModifier(evt.Modifiers)
                                     || (evt.Modifiers & ::Input::Modifier::Control) != 0;
                if (zoomMod)
                {
                    if (delta.Y != 0.0f)
                    {
                        ApplyZoomAt(g_view, g_view->EffectiveScale * powf(2.0f, -delta.Y / 240.0f),
                            (f32)evt.Position.X - centerX, (f32)evt.Position.Y - centerY);
                    }
                }
                else
                {
                    g_view->PanX -= delta.X;
                    g_view->PanY -= delta.Y;
                }
            });

            const f32 scale = g_view->FitToWindow ? fitScale : ClampZoom(g_view->Zoom);
            g_view->EffectiveScale = scale;
            const u32 innerW = max(1u, (u32)((f32)g_view->Width * scale + 0.5f));
            const u32 innerH = max(1u, (u32)((f32)g_view->Height * scale + 0.5f));
            const u16 boxW = (u16)(innerW + 2u > 65535u ? 65535u : innerW + 2u);
            const u16 boxH = (u16)(innerH + 2u > 65535u ? 65535u : innerH + 2u);

            auto maxPanFor = [canvasPad](u32 viewDim, u32 boxDim) -> f32
            {
                const f32 keep = (f32)min(boxDim, (u32)UI::Sp(96));
                return max((f32)canvasPad, ((f32)viewDim + (f32)boxDim) * 0.5f - keep);
            };
            const f32 maxPanX = maxPanFor(viewW, boxW);
            const f32 maxPanY = maxPanFor(viewH, boxH);
            auto clampPan = [](f32 pan, f32 limit) -> f32 { return max(-limit, min(pan, limit)); };

            const UI::ElementResult canvasResult = UI::ResultFromElement(&canvas);
            const bool panPressed = canvasResult.MousePressed(::Input::PointerButton::Left)
                                    || canvasResult.MousePressed(::Input::PointerButton::Middle);
            const bool panHeld = canvasResult.MouseDragging(::Input::PointerButton::Left)
                                 || canvasResult.MouseDragging(::Input::PointerButton::Middle);

            if (panPressed)
            {
                g_view->PanDragging = true;
                g_view->PanDragAnchor = UI::GetMousePosition();
                g_view->PanDragStartX = g_view->PanX;
                g_view->PanDragStartY = g_view->PanY;
            }
            if (g_view->PanDragging)
            {
                if (panHeld || panPressed)
                {
                    const Point32 mouse = UI::GetMousePosition();
                    g_view->PanX = clampPan(g_view->PanDragStartX + (f32)(mouse.X - g_view->PanDragAnchor.X), maxPanX);
                    g_view->PanY = clampPan(g_view->PanDragStartY + (f32)(mouse.Y - g_view->PanDragAnchor.Y), maxPanY);
                }
                else
                {
                    g_view->PanDragging = false;
                }
            }

            if (canvasResult.MouseDoubleClicked(::Input::PointerButton::Left))
            {
                ResetPan(g_view);
                UI::RequestNextFrame(UI::FrameReason::Input);
            }

            g_view->PanX = clampPan(g_view->PanX, maxPanX);
            g_view->PanY = clampPan(g_view->PanY, maxPanY);
            UI::ReportScrollEnds(&canvas,
                g_view->PanY >= maxPanY - 0.5f,
                g_view->PanY <= -maxPanY + 0.5f,
                g_view->PanX >= maxPanX - 0.5f,
                g_view->PanX <= -maxPanX + 0.5f);

            auto clampInset = [](i32 v) -> i16 { return (i16)max((i32)INT16_MIN + 1, min(v, (i32)INT16_MAX)); };
            const i16 left = clampInset((i32)roundf(((f32)viewW - (f32)boxW) * 0.5f + g_view->PanX));
            const i16 top = clampInset((i32)roundf(((f32)viewH - (f32)boxH) * 0.5f + g_view->PanY));

#if S_PLATFORM_MACOS
            const u16 baseRadius = UI::Theme::PanelRadius() ? UI::Sp(10) : (u16)0;
#else
            const u16 baseRadius = UI::Theme::PanelRadius() ? UI::Sp(8) : (u16)0;
#endif
            const u16 maxRadius = (u16)(min(boxW, boxH) / 4u);
            const u16 windowRadius = baseRadius
                ? (u16)min((u32)maxRadius, (u32)roundf((f32)baseRadius * (scale > 1.0f ? scale : 1.0f)))
                : (u16)0;
            const u16 innerRadius = windowRadius > 1u ? (u16)(windowRadius - 1u) : (u16)0;
            const Image::Sampling sampling = scale >= 0.99f ? Image::Sampling::Nearest : Image::Sampling::Linear;

            UI::BeginContainer(S("frame_box"), UI::ElementOptions{}
                                                   .Position(UI::Position::Absolute)
                                                   .Inset(UI::Inset(top, UI::InsetAuto, UI::InsetAuto, left))
                                                   .Width(UI::SizePixels(boxW))
                                                   .Height(UI::SizePixels(boxH))
                                                   .FlexShrink(0)
                                                   .Border(UI::Border(1))
                                                   .BorderColor(p.BorderStrong)
                                                   .BorderRadius(UI::BorderRadius(windowRadius))
                                                   .Overflow(UI::Overflow::Hidden)
                                                   .BoxShadow(UI::Theme::Shadow(UI::Theme::Elevation::Floating)));
            {
                UI::Image(S("live_frame"), g_view->FrameImage,
                    UI::ImageOptions{}
                        .Width(UI::SizeFill())
                        .Height(UI::SizeFill())
                        .Fit(UI::ImageFit::Fill)
                        .BorderRadius(UI::BorderRadius(innerRadius))
                        .Sampling(sampling));
            }
            UI::EndContainer();
        }

        void BuildSessionPickerState(const ViewerPalette& p)
        {
            UI::BeginContainer(S("picker_state"), UI::ElementOptions{}
                                                      .Width(UI::SizePixels(UI::Sp(460)))
                                                      .MaxWidth(UI::SizeFill())
                                                      .Column()
                                                      .Gap(UI::Sp(UI::Theme::Spacing::S)));
            {
                UI::Text(S("picker_title"), Label(S("Select a session to watch")),
                    UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Large)));
                UI::Text(S("picker_hint"), Label(S("Choose an active session below, or switch anytime from the title bar.")),
                    UI::TextOptions{}.FontColor(p.TextMuted).FontSize(UI::Em(UI::Theme::Type::Small)));

                for (u32 i = 0; i < g_view->SessionCount; ++i)
                {
                    const ActiveSession& s = g_view->Sessions[i];
                    SChar shortScope[128];
                    FormatShortScope(s.Scope, shortScope, 128);

                    UI::Button::Begin(UI::KeyedID(S("pick_session"), i),
                        UI::Button::Options{}
                            .Outline()
                            .Width(UI::SizeFill())
                            .Height(UI::SizeFit())
                            .Padding(UI::Padding(UI::Sp(UI::Theme::Spacing::S), UI::Sp(UI::Theme::Spacing::M)))
                            .Row()
                            .AlignItems(UI::AlignItems::Center)
                            .Gap(UI::Sp(UI::Theme::Spacing::S)));
                    {
                        UI::BeginContainer(S("pick_meta"), UI::ElementOptions{}
                                                               .Width(UI::SizeFill())
                                                               .Height(UI::SizeFit())
                                                               .Column()
                                                               .Gap(UI::Sp(2)));
                        {
                            BuildSessionNameRow(S("pick_name_row"), s.App, s.Name, nullptr, p);
                            if (shortScope[0])
                            {
                                UI::Text(S("pick_scope"), Label(shortScope),
                                    UI::TextOptions{}
                                        .FontColor(p.TextMuted)
                                        .FontSize(UI::Em(UI::Theme::Type::Caption))
                                        .TextWrap(UI::TextWrap::NoWrap)
                                        .TextOverflow(Renderer::TextOverflow::Ellipsis));
                            }
                        }
                        UI::EndContainer();

                        SChar pidText[32];
                        SStr_Format(pidText, S("PID %llu"), (unsigned long long)s.Pid);
                        UI::Badge::Build(S("pick_pid"), Label(pidText), UI::Badge::Options{}.Neutral().Small().FlexShrink(0));
                    }
                    if (UI::Button::End().Activated())
                    {
                        AttachSession(g_view, s);
                        break;
                    }
                }
            }
            UI::EndContainer();
        }

        void BuildEmptyState(const ViewerPalette& p)
        {
            SChar heading[128];
            const SChar* hint = nullptr;
            if (g_view->Attached)
            {
                SStr_Format(heading, S("Waiting for frames in session '%s'"), g_view->SessionName);
                hint = S("Run `loopui start` in this session to view the live screen.");
            }
            else
            {
                SStr_Copy(heading, S("No active sessions"));
                hint = S("Start an app with `loopui start`. Active sessions appear here automatically.");
            }
            UI::BeginContainer(S("empty_state"), UI::ElementOptions{}
                                                     .Column()
                                                     .AlignItems(UI::AlignItems::Center)
                                                     .Gap(UI::Sp(UI::Theme::Spacing::S)));
            {
                UI::Text(S("empty_title"), Label(heading), UI::TextOptions{}.FontSize(UI::Em(UI::Theme::Type::Large)));
                UI::Text(S("empty_hint"), Label(hint),
                    UI::TextOptions{}.FontColor(p.TextMuted).FontSize(UI::Em(UI::Theme::Type::Small)));
            }
            UI::EndContainer();
        }
    }

    f32 ClampZoom(f32 zoom) { return max(c_minZoom, min(zoom, c_maxZoom)); }

    f32 StepZoom(f32 current, i32 dir)
    {
        const u32 count = (u32)(sizeof(c_zoomSteps) / sizeof(c_zoomSteps[0]));
        if (dir > 0)
        {
            for (u32 i = 0; i < count; ++i)
                if (c_zoomSteps[i] > current + 0.01f) return c_zoomSteps[i];
            return c_maxZoom;
        }
        for (i32 i = (i32)count - 1; i >= 0; --i)
            if (c_zoomSteps[i] < current - 0.01f) return c_zoomSteps[i];
        return c_minZoom;
    }

    void ResetPan(ViewerState* state)
    {
        state->PanX = 0.0f;
        state->PanY = 0.0f;
        state->PanDragging = false;
    }

    void FitCanvas(ViewerState* state)
    {
        state->FitToWindow = true;
        ResetPan(state);
    }

    void ApplyZoomAt(ViewerState* state, f32 targetScale, f32 anchorOffsetX, f32 anchorOffsetY)
    {
        const f32 oldScale = state->EffectiveScale > 0.0f ? state->EffectiveScale : 1.0f;
        const f32 newScale = ClampZoom(targetScale);
        const f32 ratio = newScale / oldScale;
        state->PanX = state->PanX * ratio + anchorOffsetX * (1.0f - ratio);
        state->PanY = state->PanY * ratio + anchorOffsetY * (1.0f - ratio);
        state->FitToWindow = false;
        state->Zoom = newScale;
        state->EffectiveScale = newScale;
        if (state->PanDragging)
        {
            state->PanDragAnchor = UI::GetMousePosition();
            state->PanDragStartX = state->PanX;
            state->PanDragStartY = state->PanY;
        }
    }

    void BuildCanvas(const ViewerPalette& p)
    {
        const u16 canvasPad = UI::Sp(UI::Theme::Spacing::L);
        const Size32 win = UI::GetWindowSize();
        const bool hasImage = Image::IsValid(g_view->FrameImage) && g_view->Width && g_view->Height;

        UI::ElementOptions canvasOpts = UI::ElementOptions{}
                                            .Width(UI::SizeFill())
                                            .Height(UI::SizeFill())
                                            .Padding(UI::Padding(canvasPad))
                                            .BackgroundColor(p.Background)
                                            .Border(UI::Border(1, 1, 1, 0))
                                            .BorderColor(p.Border)
                                            .BorderRadius(UI::BorderRadius(0, 8, 8, 0));
        if (hasImage)
        {
            canvasOpts.Overflow(UI::Overflow::Scroll)
                .HideScrollbar()
                .Clickable()
                .SuppressInteractionOverlays()
                .SetCursor(g_view->PanDragging ? UI::Cursor::SizeAll : UI::Cursor::Arrow);
        }
        else
        {
            canvasOpts.JustifyContent(UI::JustifyContent::Center)
                .AlignItems(UI::AlignItems::Center)
                .Overflow(UI::Overflow::Hidden);
        }

        UI::Element& canvas = UI::MakeElement(S("canvas"), canvasOpts);
        UI::BeginParent(&canvas);
        {
            const Rect32 pr = canvas.Geometry.PaddingRect;
            const i32 prevW = pr.Right - pr.Left;
            const i32 prevH = pr.Bottom - pr.Top;
            if (prevW > 0 && prevH > 0
                && g_view->LastWindowSize.Width > (u32)prevW
                && g_view->LastWindowSize.Height > (u32)prevH)
            {
                const Size32 measuredChrome = {
                    g_view->LastWindowSize.Width - (u32)prevW,
                    g_view->LastWindowSize.Height - (u32)prevH,
                };
                if (measuredChrome.Width != g_view->ChromeSize.Width || measuredChrome.Height != g_view->ChromeSize.Height)
                {
                    g_view->ChromeSize = measuredChrome;
                    UI::RequestNextFrame(UI::FrameReason::Layout);
                }
            }
            const u32 chromeW = g_view->ChromeSize.Width ? g_view->ChromeSize.Width : (c_sidebarWidth + 1u);
            const u32 chromeH = g_view->ChromeSize.Height
                ? g_view->ChromeSize.Height
                : ((u32)UI::AppBar::Height() + (u32)UI::Sp(28) + 2u);
            const u32 viewW = win.Width > chromeW ? win.Width - chromeW : 1u;
            const u32 viewH = win.Height > chromeH ? win.Height - chromeH : 1u;
            g_view->LastWindowSize = win;

            if (hasImage) BuildPreviewFrame(canvas, canvasPad, viewW, viewH, p);
            else if (!g_view->Attached && g_view->SessionCount > 0) BuildSessionPickerState(p);
            else BuildEmptyState(p);
        }
        UI::EndParent();
    }
}
