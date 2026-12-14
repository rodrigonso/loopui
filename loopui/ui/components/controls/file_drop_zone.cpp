#include "loopui/pch.h"
#include "loopui/ui/components/controls/file_drop_zone.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI::FileDropZone
{
    namespace
    {
        constexpr u16 c_zonePadding[(u32)ComponentSize::Count] = { Theme::Spacing::L, Theme::Spacing::XL, Theme::Spacing::XXL };
        constexpr u16 c_zoneMinHeight[(u32)ComponentSize::Count] = { 96, 128, 160 };

        void DrawHorizontalDashes(i32 x0, i32 x1, i32 y, i32 thickness, i32 dashLen, i32 gapLen, Color color)
        {
            if (x1 <= x0) return;
            const i32 stride = dashLen + gapLen;
            for (i32 x = x0; x < x1; x += stride)
            {
                const i32 end = (x + dashLen < x1) ? (x + dashLen) : x1;
                Renderer::FillRect({ x, y, end, y + thickness }, color);
            }
        }

        void DrawVerticalDashes(i32 x, i32 y0, i32 y1, i32 thickness, i32 dashLen, i32 gapLen, Color color)
        {
            if (y1 <= y0) return;
            const i32 stride = dashLen + gapLen;
            for (i32 y = y0; y < y1; y += stride)
            {
                const i32 end = (y + dashLen < y1) ? (y + dashLen) : y1;
                Renderer::FillRect({ x, y, x + thickness, end }, color);
            }
        }

        void RenderDropZoneBackground(Element* element)
        {
            DefaultRenderBackground(element);

            const auto& data = element->DataAs<Result>();
            if (!data.Dashed || data.DashColor.A == 0) return;

            const Rect32 r = element->Geometry.BorderRect;
            const f32 w = (f32)(r.Right - r.Left);
            const f32 h = (f32)(r.Bottom - r.Top);
            if (w <= 2.0f || h <= 2.0f) return;

            const f32 stroke = data.DragOver ? 2.0f : 1.0f;

            Color strokeColor = data.DashColor;
            if (!data.DragOver && !element->Behavior.Disabled && element->Behavior.Hoverable
                && strokeColor == Theme::GetColor(Theme::ColorToken::Border))
            {
                const f32 hotT = element->State.SampleHotT();
                if (hotT > 0.0f) strokeColor = Color::Lerp(strokeColor, Theme::GetColor(Theme::ColorToken::BorderHover), hotT);
            }

            if (data.DragOver)
            {
                const u16 cr = element->Style.BorderRadius.TopLeft;
                Renderer::DrawRect(r, strokeColor, (i16)stroke, cr, cr, cr, cr);
                return;
            }

            const i32 crPx = (i32)ClampCornerRadius(element->Style.BorderRadius.TopLeft, w, h);
            const i32 dash = (i32)Sp(Theme::Spacing::S);
            const i32 gap = (i32)Sp(Theme::Spacing::XS);
            const i32 t = (i32)stroke;

            // Axis-aligned dashes batch directly into the instanced rect pass instead of CPU path tessellation.
            DrawHorizontalDashes(r.Left + crPx, r.Right - crPx, r.Top, t, dash, gap, strokeColor);
            DrawHorizontalDashes(r.Left + crPx, r.Right - crPx, r.Bottom - t, t, dash, gap, strokeColor);
            DrawVerticalDashes(r.Left, r.Top + crPx, r.Bottom - crPx, t, dash, gap, strokeColor);
            DrawVerticalDashes(r.Right - t, r.Top + crPx, r.Bottom - crPx, t, dash, gap, strokeColor);

            if (crPx > 0)
            {
                const f32 half = stroke * 0.5f;
                const f32 left = (f32)r.Left + half;
                const f32 top = (f32)r.Top + half;
                const f32 right = (f32)r.Right - half;
                const f32 bottom = (f32)r.Bottom - half;
                const f32 cr = (f32)crPx - half;
                if (cr > 0.5f)
                {
                    constexpr f32 halfPi = 1.57079632679f;
                    Renderer::PathBuilder builder(GetArena(), 16);
                    builder.MoveTo(right - cr, top).Arc(right - cr, top + cr, cr, cr, -halfPi, halfPi);
                    builder.MoveTo(right, bottom - cr).Arc(right - cr, bottom - cr, cr, cr, 0.0f, halfPi);
                    builder.MoveTo(left + cr, bottom).Arc(left + cr, bottom - cr, cr, cr, halfPi, halfPi);
                    builder.MoveTo(left, top + cr).Arc(left + cr, top + cr, cr, cr, 2.0f * halfPi, halfPi);

                    Renderer::PathStyle style = {};
                    style.Stroke(strokeColor, stroke).Cap(Renderer::PathStrokeCap::Butt).AlignStrokeToPixelGrid();
                    Renderer::DrawPath(builder.View(), style);
                }
            }
        }

        bool MatchesExtensionList(const SChar* path, SString extensions)
        {
            if (SString_IsEmpty(extensions)) return true;
            if (!path || !path[0]) return false;

            const u32 pathLen = (u32)SStr_Length(path);
            i32 dotPos = -1;
            for (i32 i = (i32)pathLen - 1; i >= 0; --i)
            {
                if (path[i] == u'/' || path[i] == u'\\') break;
                if (path[i] == u'.')
                {
                    dotPos = i;
                    break;
                }
            }
            if (dotPos < 0) return false;

            const SChar* fileExt = path + dotPos;
            const u32 fileExtLen = pathLen - (u32)dotPos;

            const SChar* list = SString_Cstr(extensions);
            const u32 listLen = SString_Length(extensions);
            u32 start = 0;
            while (start < listLen)
            {
                u32 end = start;
                while (end < listLen && list[end] != u',') ++end;

                u32 tokStart = start;
                u32 tokEnd = end;
                while (tokStart < tokEnd && SChar_IsSpaceAscii(list[tokStart])) ++tokStart;
                while (tokEnd > tokStart && SChar_IsSpaceAscii(list[tokEnd - 1])) --tokEnd;

                if (tokEnd > tokStart)
                {
                    const SChar* tok = list + tokStart;
                    u32 tokLen = tokEnd - tokStart;
                    const SChar* cmpExt = fileExt;
                    u32 cmpLen = fileExtLen;
                    if (tok[0] != u'.' && cmpLen > 0 && cmpExt[0] == u'.')
                    {
                        cmpExt++;
                        cmpLen--;
                    }
                    if (tokLen == cmpLen)
                    {
                        bool equal = true;
                        for (u32 k = 0; k < tokLen; ++k)
                        {
                            if (SChar_ToLowerAscii(tok[k]) != SChar_ToLowerAscii(cmpExt[k]))
                            {
                                equal = false;
                                break;
                            }
                        }
                        if (equal) return true;
                    }
                }
                start = end + 1;
            }
            return false;
        }
    }

    Json::Value Result::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 8);
        Json::ObjectSet(arena, &value, S("title"), CaptureString(arena, data.Title));
        Json::ObjectSet(arena, &value, S("description"), CaptureString(arena, data.Description));
        Json::ObjectSet(arena, &value, S("status"), Json::MakeString(arena, Chrome::ValidationName(data.Status)));
        Json::ObjectSet(arena, &value, S("dropKinds"), Json::MakeNumber(data.DropKinds));
        Json::ObjectSet(arena, &value, S("acceptedCount"), Json::MakeNumber(data.AcceptedCount));
        Json::ObjectSet(arena, &value, S("rejectedCount"), Json::MakeNumber(data.RejectedCount));
        Json::ObjectSet(arena, &value, S("dragActive"), Json::MakeBool(data.DragActive != 0));
        Json::ObjectSet(arena, &value, S("dragOver"), Json::MakeBool(data.DragOver != 0));
        return value;
    }

    Element& Begin(const SChar* id, const Options& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        const u32 dropKinds = options.Behavior.DropKinds.Or(options._DropKinds & ::Input::DropKind::All);
        const bool hasBrowseButton = !SString_IsEmpty(options._BrowseLabel);

        const DropState dropState = GetDropState();
        const bool dragActive = !disabled && dropState.Active && dropKinds != 0 && ((dropState.Summary.Kinds & dropKinds) != 0);

        const bool hasExplicitBorder = (bool)options.Layout.Border;
        const Color baseBorderColor = options._Status != ValidationState::None
                                          ? Chrome::ValidationColor(options._Status)
                                          : (dragActive ? Theme::GetColor(Theme::ColorToken::Accent) : Theme::GetColor(Theme::ColorToken::Border));

        ElementOptions defaults = ElementOptions{}
                                      .Column()
                                      .Width(SizeFill())
                                      .Height(SizeFit())
                                      .MinHeight(SizePixels(Sp(c_zoneMinHeight[(u32)size])))
                                      .Padding(Padding(Sp(c_zonePadding[(u32)size])))
                                      .Gap(Sp(Theme::Spacing::S))
                                      .AlignItems(AlignItems::Center)
                                      .JustifyContent(JustifyContent::Center)
                                      .BorderRadius(BorderRadius(Theme::PanelRadius()))
                                      .BackgroundColor(Theme::GetColor(Theme::ColorToken::SurfaceSunken))
                                      .BorderColor(baseBorderColor)
                                      .RenderBackground(RenderDropZoneBackground);

        if (!hasBrowseButton && !disabled)
        {
            defaults.Behavior.MouseClickable = true;
            defaults.Behavior.Hoverable = true;
            defaults.Behavior.KeyboardFocusable = true;
            defaults.Style.Cursor = Cursor::Hand;
        }

        ElementOptions root = MergeElementOptions(options, defaults);
        root.Behavior.DropKinds = disabled ? 0u : dropKinds;

        Element& element = BeginContainer<Result>(id, root);

        const bool dragOver = !disabled && element.State.IsDropTarget != 0;
        const Color accent = Theme::GetColor(Theme::ColorToken::Accent);
        if (dragOver && !options.Style.BackgroundColor)
        {
            element.Style.BackgroundColor = Theme::GetColor(Theme::ColorToken::AccentSubtle);
        }
        else if (dragActive && !options.Style.BackgroundColor)
        {
            element.Style.BackgroundColor = Color::Lerp(Theme::GetColor(Theme::ColorToken::SurfaceSunken), accent, 0.05f);
        }

        const Color dashColor = options.Style.BorderColor.Or(dragOver ? accent : baseBorderColor);
        auto& data = element.DataAs<Result>();
        data = {};
        data.Status = options._Status;
        data.DropKinds = dropKinds;
        data.DashColor = dashColor;
        data.Dashed = !hasExplicitBorder;
        data.DragActive = dragActive;
        data.DragOver = dragOver;
        data.Size = size;
        data.BrowseLabel = CopyFrameString(options._BrowseLabel);
        data.AcceptExtensions = CopyFrameString(options._AcceptExtensions);
        return element;
    }

    Result Build(const SChar* id, const Options& options)
    {
        auto& data = Begin(id, options).DataAs<Result>();
        data.Title = !SString_IsEmpty(options._Title) ? CopyFrameString(options._Title) : SString_Literal(GetArena(), S("Drop files here"));
        data.Description = CopyFrameString(options._Description);
        const Icons::Icon icon = options._Icon ? options._Icon : Icons::Icon(Icons::Id::Upload);
        const Color iconColor = data.DragOver ? Theme::GetColor(Theme::ColorToken::Accent)
            : data.Status != ValidationState::None ? Chrome::ValidationColor(data.Status) : Theme::GetColor(Theme::ColorToken::TextMuted);
        Icon(S("__icon"), icon, IconOptions{}.FontSize(Em(Theme::Type::Title)).FontColor(iconColor));
        Text(S("__title"), data.Title,
            TextOptions{}
                .Bold()
                .FontColor(Theme::GetColor(Theme::ColorToken::Text))
                .TextAlign(Renderer::TextAlign::Center)
                .TextWrap(TextWrap::Wrap));
        if (!SString_IsEmpty(data.Description))
        {
            Text(S("__description"), data.Description,
                TextOptions{}
                    .FontSize(Em(Theme::Type::Small))
                    .FontColor(Theme::GetColor(Theme::ColorToken::TextMuted))
                    .TextAlign(Renderer::TextAlign::Center)
                    .TextWrap(TextWrap::Wrap));
        }

        return End();
    }

    Result End()
    {
        Element& element = *GetCurrentParent();
        auto& data = element.DataAs<Result>();
        const bool disabled = element.Behavior.Disabled;
        const bool hasBrowseButton = !SString_IsEmpty(data.BrowseLabel);
        bool browseClicked = false;
        if (hasBrowseButton)
        {
            Button::Options btnOpts = Button::Options{}.Outline().Size(data.Size).Disabled(disabled);
            browseClicked = Button::Build(S("__browse"), data.BrowseLabel, btnOpts).Activated();
        }

        const ElementResult containerResult = EndContainer();
        if (!hasBrowseButton && !disabled && containerResult.Activated()) browseClicked = true;

        const ::Input::DropPayload* payload = containerResult.Dropped() ? GetDropPayload(element.ID) : nullptr;
        const SChar* const* files = nullptr;
        u32 fileCount = 0;
        u32 rejectedCount = 0;

        if (payload && payload->FileCount > 0 && payload->Files)
        {
            if (SString_IsEmpty(data.AcceptExtensions))
            {
                files = payload->Files;
                fileCount = payload->FileCount;
            }
            else
            {
                const SChar** accepted = SArena_PushArray<const SChar*>(GetArena(), payload->FileCount);
                for (u32 i = 0; i < payload->FileCount; ++i)
                {
                    if (MatchesExtensionList(payload->Files[i], data.AcceptExtensions))
                    {
                        accepted[fileCount++] = payload->Files[i];
                    }
                    else
                    {
                        rejectedCount++;
                    }
                }
                files = fileCount > 0 ? accepted : nullptr;
            }
        }

        data.AcceptedCount = fileCount;
        data.RejectedCount = rejectedCount;
        Result result = MakeResult<Result>(containerResult);
        result.Payload = payload;
        result.Files = files;
        result.FileCount = fileCount;
        result.RejectedCount = rejectedCount;
        result.BrowseClicked = browseClicked;
        result.DragActive = data.DragActive;
        result.DragOver = data.DragOver;
        return result;
    }
}
