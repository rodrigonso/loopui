#include "loopui/pch.h"
#include "loopui/ui/components/composites/internal/filter_core.h"
#include "loopui/ui/components/internal/component.h"

namespace UI::FilterCore
{
    static constexpr Border c_border(0, 0, c_controlBorderWidth, 0);

    Metrics Measure(ComponentSize size, Logical::Corners corners)
    {
        const Padding safe = Chrome::SafePadding({ corners.TopLeft, corners.TopRight, 0, 0 }, {});
        const u16 extra = (u16)max(0, safe.Top - ComponentPadding(size).Top);
        return { corners, extra, SizePhysical(ControlMinHeight(size, c_border).Value + ToPhysical(extra)) };
    }

    Result Build(const SChar* id, TextInput::State* input, Session* session, const Params& params)
    {
        const u32 currentFrame = GetCurrentFrame();
        if (session->LastFrameBuilt + 1 < currentFrame) session->AppearanceApplied = false;
        session->LastFrameBuilt = currentFrame;

        TextInput::Options inputOpts = {};
        inputOpts._Size = params.Size;
        inputOpts.Layout.Width = SizeFill();
        inputOpts.Layout.FlexShrink = 0;
        inputOpts._Style = FieldStyle::Bare;
        inputOpts.Style.BorderRadius = BorderRadius{};
        inputOpts.Layout.Border = c_border;
        inputOpts.Style.BorderColor = Chrome::EdgeColor(Chrome::Edge::Quiet);
        inputOpts.Behavior.SuppressKeyboardFocusRing = params.SuppressKeyboardFocusRing;
        if (params.CaptureTab) inputOpts.Behavior.CaptureTab = true;
        if (params.Placeholder) inputOpts._Placeholder = params.Placeholder;
        if (params.LeadingButton) inputOpts._LeadingButton = params.LeadingButton;
        else if (params.LeadingIcon) inputOpts._LeadingIcon = params.LeadingIcon;
        if (params.ShowCloseButton)
        {
            inputOpts._TrailingButton = IconId::Close;
            inputOpts._TrailingButtonDivider = true;
        }
        else if (params.Clearable)
        {
            inputOpts._Clearable = true;
        }

        Result out = {};
        out.Input = TextInput::Build(id, input, inputOpts);
        auto& field = out.Input.Box->Layout;
        const Physical::Corners corners = ToPhysical(params.Bar.PanelCorners);
        field.Padding.Top += ToPhysical(params.Bar.ExtraTop);
        field.Padding.Left = max(field.Padding.Left, Chrome::CornerClearance(corners.TopLeft, field.Padding.Top));
        field.Padding.Right = max(field.Padding.Right, Chrome::CornerClearance(corners.TopRight, field.Padding.Top));
        field.MinHeight = params.Bar.Height;

        const bool firstAppearance = !session->AppearanceApplied;
        const bool requestFocus = session->FocusRequested || (firstAppearance && params.AutoFocus);
        session->AppearanceApplied = true;
        session->FocusRequested = false;
        if (requestFocus && out.Input.Box)
        {
            SetKeyboardFocus(out.Input.Box->ID);
        }

        if ((firstAppearance && params.ReseedOnOpen) || out.Input.Changed) session->ReseedPending = true;
        auto keys = SArray_Make<KeyboardOp>(GetArena());
        ConsumeKeys(out.Input, [&](const KeyboardOp& op) {
            if (op.Kind == KeyboardOpKind::Navigate) SArray_Push(&keys, op);
            else if (op.Kind == KeyboardOpKind::Tab) out.TabDirection = op.TabDirection;
            else return false;
            return true;
        });
        out.Nav = { session, { keys.Data, (u32)keys.Count }, out.Input.Submitted != 0 };
        return out;
    }

    bool Navigation::TakeReseed() const
    {
        if (!Source || !Source->ReseedPending) return false;
        Source->ReseedPending = false;
        return true;
    }

    void Navigation::ApplyToList(ListView::State* list, ListView::Params& params, bool deferReseed) const
    {
        params.FilterKeyboard = Keyboard;
        params.Submit = Submitted;
        if (Source && Source->ReseedPending && !deferReseed && ListView::SelectFirstRow(list, params.Rows))
        {
            Source->ReseedPending = false;
            params.RevealCursor = true;
        }
    }
}
