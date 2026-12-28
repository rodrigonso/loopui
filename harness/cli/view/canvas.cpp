#include "loopui/pch.h"
#include "harness/cli/view/preview.h"
#include "harness/cli/view/state.h"

namespace Harness::Cli::ViewApp
{
    namespace
    {
        constexpr f32 c_zoomSteps[] = { c_minZoom, 0.33f, 0.50f, 0.67f, 0.75f, 1.0f, 1.25f, 1.50f, 2.0f, 3.0f, 4.0f, 6.0f, c_maxZoom };

        void BuildPreviewFrame(UI::Element& canvas, u16 pad, UI::Padding frameInsets, const ViewerPalette& p)
        {
            const Physical::Size window = UI::GetWindowPixels();
            const Physical::Edges insets = UI::ToPhysical(frameInsets);
            const u16 canvasPad = UI::ToPhysical(pad);
            const u32 border = UI::ToPhysical(1u);
            const u32 chromeW = insets.Left + insets.Right + 2u * border;
            const u32 chromeH = insets.Top + insets.Bottom + 2u * border;
            const u32 viewW = window.Width > chromeW ? window.Width - chromeW : 1u;
            const u32 viewH = window.Height > chromeH ? window.Height - chromeH : 1u;
            const u32 margins = 2u * (canvasPad + border);
            const Physical::Size available = { viewW > margins ? viewW - margins : 1u, viewH > margins ? viewH - margins : 1u };
            const Physical::Size frame = { g_view->Width, g_view->Height };
            const f32 fitScale = Preview::FitZoom(frame, available);
            if (g_view->FitToWindow) g_view->EffectiveScale = fitScale;

            const Physical::Rect pr = canvas.Geometry.PaddingRect;
            const Physical::Point origin = { pr.Right > pr.Left ? pr.Left : insets.Left + (i32)border, pr.Bottom > pr.Top ? pr.Top : insets.Top + (i32)border };
            const f32 centerX = (f32)origin.X + (f32)viewW * 0.5f;
            const f32 centerY = (f32)origin.Y + (f32)viewH * 0.5f;

            if (UI::Input::Use(g_view->ActionZoomIn)) StepZoom(g_view, +1);
            if (UI::Input::Use(g_view->ActionZoomOut)) StepZoom(g_view, -1);
            if (UI::Input::Use(g_view->ActionZoomFit))
            {
                FitCanvas(g_view);
                g_view->EffectiveScale = fitScale;
                UI::RequestNextFrame(UI::FrameReason::Input);
            }
            if (UI::Input::Use(g_view->ActionZoomActual))
            {
                ApplyZoomAt(g_view, 1.0f);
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
                        ApplyZoomAt(g_view, g_view->EffectiveScale * powf(2.0f, -delta.Y / UI::ToPhysical(240.0f)),
                            (f32)evt.Position.X - centerX, (f32)evt.Position.Y - centerY);
                    }
                }
                else
                {
                    g_view->PanX -= delta.X;
                    g_view->PanY -= delta.Y;
                }
            });

            const Preview preview(frame, g_view->EffectiveScale);

            auto maxPanFor = [canvasPad](u32 viewDim, u32 boxDim) -> f32
            {
                const f32 keep = (f32)min(boxDim, (u32)UI::ToPhysical(UI::Sp(96)));
                return max((f32)canvasPad, ((f32)viewDim + (f32)boxDim) * 0.5f - keep);
            };
            const f32 maxPanX = maxPanFor(viewW, preview.Box.Width);
            const f32 maxPanY = maxPanFor(viewH, preview.Box.Height);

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
            if (!panPressed && !panHeld) g_view->PanDragging = false;
            if (g_view->PanDragging)
            {
                const Physical::Point mouse = UI::GetMousePosition();
                g_view->PanX = g_view->PanDragStartX + (f32)(mouse.X - g_view->PanDragAnchor.X);
                g_view->PanY = g_view->PanDragStartY + (f32)(mouse.Y - g_view->PanDragAnchor.Y);
            }

            if (canvasResult.MouseDoubleClicked(::Input::PointerButton::Left))
            {
                ResetPan(g_view);
                UI::RequestNextFrame(UI::FrameReason::Input);
            }

            g_view->PanX = max(-maxPanX, min(g_view->PanX, maxPanX));
            g_view->PanY = max(-maxPanY, min(g_view->PanY, maxPanY));
            UI::ReportScrollEnds(&canvas,
                g_view->PanY >= maxPanY - 0.5f,
                g_view->PanY <= -maxPanY + 0.5f,
                g_view->PanX >= maxPanX - 0.5f,
                g_view->PanX <= -maxPanX + 0.5f);

            preview.Build(g_view->FrameImage, p.BorderStrong, origin, centerX + g_view->PanX, centerY + g_view->PanY);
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
                            BuildSessionNameRow(S("pick_name_row"), s, nullptr, p);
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

    void StepZoom(ViewerState* state, i32 dir)
    {
        const f32 current = state->EffectiveScale;
        f32 target = dir > 0 ? c_maxZoom : c_minZoom;
        if (dir > 0)
        {
            for (f32 step : c_zoomSteps)
                if (step > current + 0.01f) { target = step; break; }
        }
        else
        {
            for (f32 step : c_zoomSteps)
            {
                if (step >= current - 0.01f) break;
                target = step;
            }
        }
        ApplyZoomAt(state, target);
        UI::RequestNextFrame(UI::FrameReason::Input);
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
        const f32 newScale = max(c_minZoom, min(targetScale, c_maxZoom));
        const f32 ratio = newScale / oldScale;
        state->PanX = state->PanX * ratio + anchorOffsetX * (1.0f - ratio);
        state->PanY = state->PanY * ratio + anchorOffsetY * (1.0f - ratio);
        state->FitToWindow = false;
        state->EffectiveScale = newScale;
        if (state->PanDragging)
        {
            state->PanDragAnchor = UI::GetMousePosition();
            state->PanDragStartX = state->PanX;
            state->PanDragStartY = state->PanY;
        }
    }

    void BuildCanvas(const ViewerPalette& p, UI::Padding frame)
    {
        const u16 canvasPad = UI::Sp(UI::Theme::Spacing::L);
        const bool hasImage = Image::IsValid(g_view->FrameImage) && g_view->Width && g_view->Height;

        auto canvasOpts = Studio::Workspace(UI::Theme::ColorToken::Background)
            .BorderColor(UI::Theme::GetColor(UI::Theme::ColorToken::ControlTrack))
            .BoxShadow(UI::Theme::Shadow(UI::Theme::Elevation::None)).Padding(UI::Padding(canvasPad));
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
            Studio::Dots(16, 0.15f);
            if (hasImage) BuildPreviewFrame(canvas, canvasPad, frame, p);
            else if (!g_view->Attached && g_view->SessionCount > 0) BuildSessionPickerState(p);
            else BuildEmptyState(p);
        }
        UI::EndParent();
    }
}
