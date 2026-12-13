#include "loopui/pch.h"
#include "loopui/ui/components/composites/internal/filter_core.h"
#include "loopui/ui/components/internal/component.h"

namespace UI::FilterCore
{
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
        inputOpts.Style.BorderRadius = params.Radius;
        inputOpts.Layout.Border = Border(0, 0, c_controlBorderWidth, 0);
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

        const bool firstAppearance = !session->AppearanceApplied;
        const bool requestFocus = session->FocusRequested || (firstAppearance && params.AutoFocus);
        session->AppearanceApplied = true;
        session->FocusRequested = false;
        if (requestFocus && out.Input.Box)
        {
            SetKeyboardFocus(out.Input.Box->ID, KeyboardFocusState::Active);
        }

        if (firstAppearance || out.Input.Changed) session->ReseedPending = true;
        for (const KeyboardOp& op : TakeKeyboardInput(out.Input.Box))
        {
            if (op.Kind == KeyboardOpKind::Navigate && op.Navigate.DeltaY != 0) out.Navigate = op.Navigate;
            else if (op.Kind == KeyboardOpKind::Tab) out.TabDirection = op.TabDirection;
        }
        return out;
    }

    bool ApplyPendingCursorReseed(Session* session, ListView::State* list, const ListView::Model& rows, bool defer)
    {
        if (!session->ReseedPending || defer) return false;
        if (ListView::SelectFirstRow(list, rows))
        {
            session->ReseedPending = false;
            return true;
        }
        return false;
    }
}
