#include "loopui/pch.h"
#include "loopui/ui/components/controls/file_drop_zone.h"
#include "loopui/ui/components/controls/button.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI
{
    namespace
    {
        constexpr u16 c_zonePadding[(u32)ComponentSize::Count] = { Theme::Spacing::L, Theme::Spacing::XL, Theme::Spacing::XXL };
        constexpr u16 c_zoneMinHeight[(u32)ComponentSize::Count] = { 96, 128, 160 };

        void DrawDashedLine(Renderer::PathBuilder& builder, f32 x0, f32 y0, f32 x1, f32 y1, f32 dashLen, f32 gapLen)
        {
            const f32 dx = x1 - x0;
            const f32 dy = y1 - y0;
            const f32 total = dx != 0.0f ? (dx > 0.0f ? dx : -dx) : (dy > 0.0f ? dy : -dy);
            if (total <= 0.5f) return;

            const f32 ux = dx / total;
            const f32 uy = dy / total;
            const f32 stride = dashLen + gapLen;
            for (f32 d = 0.0f; d < total; d += stride)
            {
                const f32 end = (d + dashLen < total) ? (d + dashLen) : total;
                builder.MoveTo(x0 + ux * d, y0 + uy * d).LineTo(x0 + ux * end, y0 + uy * end);
            }
        }

        void RenderDropZoneBackground(Element* element)
        {
            DefaultRenderBackground(element);

            const auto& data = element->DataAs<FileDropZoneResult>();
            if (!data.Dashed || data.DashColor.A == 0) return;

            const Rect32 r = element->Geometry.BorderRect;
            const f32 w = (f32)(r.Right - r.Left);
            const f32 h = (f32)(r.Bottom - r.Top);
            if (w <= 2.0f || h <= 2.0f) return;

            const f32 stroke = data.DragOver ? 2.0f : 1.0f;
            const f32 half = stroke * 0.5f;
            const f32 left = (f32)r.Left + half;
            const f32 top = (f32)r.Top + half;
            const f32 right = (f32)r.Right - half;
            const f32 bottom = (f32)r.Bottom - half;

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

            const f32 cr = (f32)ClampCornerRadius(element->Style.BorderRadius.TopLeft, w, h);
            const f32 dash = (f32)Sp(Theme::Spacing::S);
            const f32 gap = (f32)Sp(Theme::Spacing::XS);

            Renderer::PathBuilder builder(GetArena(), 64);
            DrawDashedLine(builder, left + cr, top, right - cr, top, dash, gap);
            DrawDashedLine(builder, right, top + cr, right, bottom - cr, dash, gap);
            DrawDashedLine(builder, right - cr, bottom, left + cr, bottom, dash, gap);
            DrawDashedLine(builder, left, bottom - cr, left, top + cr, dash, gap);

            if (cr > 0.5f)
            {
                constexpr f32 halfPi = 1.57079632679f;
                builder.MoveTo(right - cr, top).Arc(right - cr, top + cr, cr, cr, -halfPi, halfPi);
                builder.MoveTo(right, bottom - cr).Arc(right - cr, bottom - cr, cr, cr, 0.0f, halfPi);
                builder.MoveTo(left + cr, bottom).Arc(left + cr, bottom - cr, cr, cr, halfPi, halfPi);
                builder.MoveTo(left, top + cr).Arc(left + cr, top + cr, cr, cr, 2.0f * halfPi, halfPi);
            }

            Renderer::PathStyle style = {};
            style.Stroke(strokeColor, stroke).Cap(Renderer::PathStrokeCap::Round).AlignStrokeToPixelGrid();
            Renderer::DrawPath(builder.View(), style);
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

    Json::Value FileDropZoneResult::CaptureData(const Data& data, SArena* arena)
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

    FileDropZoneResult FileDropZone(const SChar* id, const FileDropZoneOptions& options)
    {
        const ComponentSize size = EffectiveComponentSize(options._Size);
        const bool disabled = options.Behavior.Disabled.Or(false);
        const u32 dropKinds = options.Behavior.DropKinds.Or(options._DropKinds & ::Input::DropKind::All);
        const bool hasBrowseButton = !SString_IsEmpty(options._BrowseLabel);

        const DropState dropState = GetDropState();
        const bool dragActive = !disabled && dropState.Active && dropKinds != 0 && ((dropState.Summary.Kinds & dropKinds) != 0);

        const SString title = !SString_IsEmpty(options._Title) ? CopyFrameString(options._Title) : SString_Literal(GetArena(), S("Drop files here"));
        const SString description = CopyFrameString(options._Description);
        const Icons::Icon icon = options._Icon ? options._Icon : Icons::Icon(Icons::Id::Upload);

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

        Element& element = BeginContainer<FileDropZoneResult>(id, root);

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
        const Color iconColor = dragOver ? accent : (options._Status != ValidationState::None ? Chrome::ValidationColor(options._Status) : Theme::GetColor(Theme::ColorToken::TextMuted));

        Icon(S("__icon"), icon, IconOptions{}.FontSize(Em(Theme::Type::Title)).FontColor(iconColor));
        Text(S("__title"), title,
            TextOptions{}
                .Bold()
                .FontColor(Theme::GetColor(Theme::ColorToken::Text))
                .TextAlign(Renderer::TextAlign::Center)
                .TextWrap(TextWrap::Wrap));
        if (!SString_IsEmpty(description))
        {
            Text(S("__description"), description,
                TextOptions{}
                    .FontSize(Em(Theme::Type::Small))
                    .FontColor(Theme::GetColor(Theme::ColorToken::TextMuted))
                    .TextAlign(Renderer::TextAlign::Center)
                    .TextWrap(TextWrap::Wrap));
        }

        bool browseClicked = false;
        if (hasBrowseButton)
        {
            ButtonOptions btnOpts = ButtonOptions{}.Outline().Size(size).Disabled(disabled);
            browseClicked = Button(S("__browse"), options._BrowseLabel, btnOpts).Activated();
        }

        const ElementResult containerResult = EndContainer();
        if (!hasBrowseButton && !disabled && containerResult.Activated()) browseClicked = true;

        const ::Input::DropPayload* payload = containerResult.Dropped() ? GetDropPayload(element.ID) : nullptr;
        const SChar* const* files = nullptr;
        u32 fileCount = 0;
        u32 rejectedCount = 0;

        if (payload && payload->FileCount > 0 && payload->Files)
        {
            if (SString_IsEmpty(options._AcceptExtensions))
            {
                files = payload->Files;
                fileCount = payload->FileCount;
            }
            else
            {
                const SChar** accepted = SArena_PushArray<const SChar*>(GetArena(), payload->FileCount);
                for (u32 i = 0; i < payload->FileCount; ++i)
                {
                    if (MatchesExtensionList(payload->Files[i], options._AcceptExtensions))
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

        auto& data = element.DataAs<FileDropZoneResult>();
        data = {
            title,
            description,
            options._Status,
            dropKinds,
            fileCount,
            rejectedCount,
            dashColor,
            (u8)!hasExplicitBorder,
            (u8)dragActive,
            (u8)dragOver,
        };

        FileDropZoneResult result = MakeResult<FileDropZoneResult>(containerResult);
        result.Payload = payload;
        result.Files = files;
        result.FileCount = fileCount;
        result.RejectedCount = rejectedCount;
        result.BrowseClicked = browseClicked;
        result.DragActive = dragActive;
        result.DragOver = dragOver;
        return result;
    }
}
