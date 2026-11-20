#include "loopui/pch.h"
#include "loopui/ui/components/checkbox_button.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/ui/components/icon.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/platform/renderer/renderer.h"

namespace UI
{
    namespace
    {
        void RenderChkBtnBox(Element* element)
        {
            Element* owner = VisualParentOf(element);
            if (!owner) return;
            auto* d = &owner->DataAs<CheckboxButtonResult>();

            Color bg = Animate(&d->BackgroundColor, d->IsChecked ? d->CheckedColor : d->UncheckedColor, Motion::State);
            u16 boxCR = d->BorderRadius;
            Rect32 borderRect = element->Geometry.BorderRect;
            Border bw = element->Layout.Border;

            Color bc = d->IsChecked ? d->CheckedColor : Chrome::EdgeColor(Chrome::Edge::Control);
            Renderer::DrawBorder(borderRect, bg, bc, bw.Left, bw.Top, bw.Right, bw.Bottom, boxCR, boxCR, boxCR, boxCR);

            f32 op = Animate(&d->CheckOpacity, d->IsChecked ? 1.0f : 0.0f, Motion::State);
            if (op > 0.01f)
            {
                Renderer::DrawIcon(IconId::Checkmark, borderRect, Chrome::ContentOn(d->CheckedColor).ScaleAlpha(op), d->IconSize);
            }
        }

    } // namespace

    Json::Value CheckboxButtonResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 7);
        Json::ObjectSet(arena, &value, S("checked"), Json::MakeBool(data.IsChecked));
        Json::ObjectSet(arena, &value, S("label"), CaptureString(arena, data.Label));
        Json::ObjectSet(arena, &value, S("boxSize"), Json::MakeNumber(data.BoxSize));
        Json::ObjectSet(arena, &value, S("iconSize"), Json::MakeNumber(data.IconSize));
        Json::ObjectSet(arena, &value, S("cornerRadius"), Json::MakeNumber(data.BorderRadius));
        Json::ObjectSet(arena, &value, S("checkedColor"), CaptureColor(arena, data.CheckedColor));
        Json::ObjectSet(arena, &value, S("uncheckedColor"), CaptureColor(arena, data.UncheckedColor));
        return value;
    }

    CheckboxButtonResult CheckboxButton(const SChar* id, bool isChecked, SString label, const CheckboxButtonOptions& options)
    {
        Color checkedColor = options._CheckedColor.Or(Theme::GetColor(Theme::ColorToken::Accent));
        Color uncheckedColor = options._UncheckedColor.Or(Color{});

        ComponentSize size = EffectiveComponentSize(options._Size);

        u16 fontSize = options.Text.FontSize.Or((u16)Theme::FontSize());
        CheckboxMetrics checkbox = GetCheckboxMetrics(size, fontSize);

        u16 lineBox = (u16)ComputeControlLineHeight();
        u16 boxSize = min(checkbox.Box, lineBox);
        if (boxSize > 1 && ((lineBox - boxSize) & 1) != 0) boxSize--;

        u16 iconSize = min(checkbox.Glyph, boxSize);

        u16 boxCR = SquareCornerRadius((f32)boxSize);

        // A button's horizontal inset is measured for text, which has no edge of its own to
        // relate to the frame. The box does: it is a square nested inside a rounded rectangle,
        // and a gap beside it that differs from the gaps above and below reads as the box being
        // pushed off the edge it is nearest. Give the leading edge the vertical inset instead,
        // plus the share of the line box left open above and below the box, so all three gaps
        // around it come out equal. The trailing inset is unchanged — that one sits beside the
        // label, which wants the text measure.
        CheckboxButtonOptions boxed = options;
        if (!boxed.Layout.Padding)
        {
            Padding insets = ComponentPadding(size);
            u16 lead = (u16)(insets.Top + (lineBox - boxSize) / 2u);
            boxed.Layout.Padding = Padding(insets.Top, insets.Right, insets.Bottom, lead);
        }

        Element& button = BeginButton<CheckboxButtonResult>(id, static_cast<const ButtonOptions&>(boxed));
        {
            auto& data = button.DataAs<CheckboxButtonResult>();
            data.CheckedColor = checkedColor;
            data.UncheckedColor = uncheckedColor;
            data.BoxSize = boxSize;
            data.IconSize = iconSize;
            data.BorderRadius = boxCR;
            data.IsChecked = isChecked;
            data.Label = CopyFrameString(label);

            ElementOptions boxOpts = {};
            boxOpts.Layout.Width = SizePixels(boxSize);
            boxOpts.Layout.Height = SizePixels(boxSize);
            boxOpts.Layout.Border = ControlBorder();
            boxOpts.Style.BorderRadius = BorderRadius(boxCR);
            boxOpts.Style.RenderBackground = RenderChkBtnBox;
            boxOpts.Behavior.SuppressHoverOverlay = true;
            boxOpts.Behavior.SuppressPressedOverlay = true;
            MakeElement(S("__chkbtn_box"), boxOpts);

            Color fontColor = options._Label.Text.FontColor.Or(options.Text.FontColor).Or(Chrome::ContentOn(button.Style.BackgroundColor));
            Text(S("__label"), label, TextOptions::Of(options, options._Label).FontColor(fontColor).FontSize(options._Label.Text.FontSize.Or(fontSize)));
        }
        ElementResult baseResult = EndButton();

        CheckboxButtonResult result = MakeResult<CheckboxButtonResult>(baseResult);
        result.Toggled = baseResult.Activated();
        return result;
    }
}