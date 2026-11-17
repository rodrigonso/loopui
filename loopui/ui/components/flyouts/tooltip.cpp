#include "loopui/pch.h"
#include "loopui/ui/components/flyouts/tooltip.h"
#include "loopui/ui/components/flyouts/flyout_core.h"
#include "loopui/ui/components/container.h"
#include "loopui/ui/components/component.h"
#include "loopui/ui/components/chrome.h"
#include "loopui/ui/components/text/text.h"
#include "loopui/runtime/runtime.h"

namespace UI
{
    Json::Value TooltipResult::CaptureData(const Data& data, SArena* arena)
    {
        Json::Value value = Json::MakeObject(arena, 3);
        constexpr const SChar* names[] = { S("bottom"), S("top"), S("right"), S("left") };
        Json::ObjectSet(arena, &value, S("open"), Json::MakeBool(data.Open));
        Json::ObjectSet(arena, &value, S("text"), CaptureString(arena, data.Text));
        Json::ObjectSet(arena, &value, S("placement"), Json::MakeString(arena, names[(u32)data.Placement]));
        return value;
    }

    namespace
    {
        enum : u8
        {
            c_phaseHidden = 0,
            c_phaseMeasuring, // built once, invisibly, so the next frame can place it by its size
            c_phaseShown,
        };

        constexpr u16 c_maxWidthDesign = 280;

        TooltipPlacement Opposite(TooltipPlacement side)
        {
            switch (side)
            {
            case TooltipPlacement::Top: return TooltipPlacement::Bottom;
            case TooltipPlacement::Right: return TooltipPlacement::Left;
            case TooltipPlacement::Left: return TooltipPlacement::Right;
            default: return TooltipPlacement::Top;
            }
        }

        // Centred on the anchor along the cross axis, flipped when the preferred side has no
        // room, and kept inside the window either way.
        Offset PlaceBubble(Rect32 anchor, Size32 size, TooltipPlacement preferred, TooltipPlacement* resolved)
        {
            const Size32 window = GetWindowSize();
            const i32 gap = Sp(Theme::Spacing::XS);
            const i32 inset = Sp(Theme::Spacing::S);
            const i32 w = (i32)size.Width;
            const i32 h = (i32)size.Height;
            const i32 right = (i32)window.Width - inset;
            const i32 bottom = (i32)window.Height - inset;

            auto fits = [&](TooltipPlacement side)
            {
                switch (side)
                {
                case TooltipPlacement::Top: return anchor.Top - gap - h >= inset;
                case TooltipPlacement::Right: return anchor.Right + gap + w <= right;
                case TooltipPlacement::Left: return anchor.Left - gap - w >= inset;
                default: return anchor.Bottom + gap + h <= bottom;
                }
            };

            TooltipPlacement side = preferred;
            if (!fits(side) && fits(Opposite(side))) side = Opposite(side);
            *resolved = side;

            const i32 centreX = (anchor.Left + anchor.Right) / 2;
            const i32 centreY = (anchor.Top + anchor.Bottom) / 2;
            i32 x = centreX - w / 2;
            i32 y = centreY - h / 2;
            switch (side)
            {
            case TooltipPlacement::Top: y = anchor.Top - gap - h; break;
            case TooltipPlacement::Right: x = anchor.Right + gap; break;
            case TooltipPlacement::Left: x = anchor.Left - gap - w; break;
            default: y = anchor.Bottom + gap; break;
            }

            x = clamp(x, inset, max(inset, right - w));
            y = clamp(y, inset, max(inset, bottom - h));
            return Offset((u16)x, (u16)y, OffsetAuto, OffsetAuto);
        }

        // Whether the pointer rests on the anchor or keyboard focus sits on it.
        bool IsEngaged(const ElementResult& anchor)
        {
            const Element* box = anchor.Box;
            if (!box || box->Behavior.Disabled) return false;
            const bool interactive = box->Behavior.MouseClickable || box->Behavior.Hoverable;
            const bool pointerOver = interactive ? anchor.Hovering() : anchor.MouseOver();
            // FocusT only rises for keyboard focus, so a click that leaves focus behind does not count.
            const bool keyboardFocus = anchor.KeyboardFocus != KeyboardFocusState::None && box->State.FocusT > 0.0f;
            return pointerOver || keyboardFocus;
        }

        ElementOptions ResolveBubbleOptions(const TooltipOptions& options, Offset offset)
        {
            const i32 inset = Sp(Theme::Spacing::S);
            const u16 maxWidth = (u16)max(1, min((i32)Sp(c_maxWidthDesign), (i32)GetWindowSize().Width - 2 * inset));
            ElementOptions defaults = Chrome::Surface(Chrome::SurfaceRole::Floating)
                                                .CornerRadius(CornerRadius(Theme::ControlRadius()))
                                                .Padding(Padding(Sp(Theme::Spacing::S), Sp(Theme::Spacing::XS)))
                                                .Width(SizeFit())
                                                .Height(SizeFit())
                                                .MaxWidth(SizePixels(maxWidth));
            defaults.Text.FontSize = Em(Theme::Type::Small);
            defaults.Text.FontColor = Theme::GetColor(Theme::ColorToken::Text);
            ElementOptions resolved = MergeElementOptions(options, defaults);
            resolved.Layout.Position = Position::Absolute;
            resolved.Layout.Offset = offset;
            // Pointer-transparent: it must never take the hover that keeps it open.
            resolved.Behavior.MouseClickable = false;
            resolved.Behavior.Hoverable = false;
            resolved.Behavior.KeyboardFocusable = false;
            resolved.Behavior.KeyboardActivatable = false;
            return resolved;
        }
    } // namespace

    TooltipResult Tooltip(const SChar* id, const ElementResult& anchor, SString text, const TooltipOptions& options)
    {
        Element& sink = MakeElement<TooltipResult>(id,
            ElementOptions{}.Width(SizePixels(0)).Height(SizePixels(0)).Position(Position::Absolute).Overflow(Overflow::Hidden));
        TooltipResult::Data& data = sink.DataAs<TooltipResult>();
        data.Text = CopyFrameString(text);

        const Element* anchorBox = anchor.Box;
        const bool engaged = !SString_IsEmpty(text) && IsEngaged(anchor);

        if (!engaged)
        {
            data.Engaged = false;
            data.Suppressed = false;
        }
        else if (anchor.MousePressed(MouseButton::Left) || anchor.Activated() || CancelPressed())
        {
            data.Suppressed = true;
        }

        const u64 now = Runtime::GetFrameTimeUs();
        bool visible = false;
        if (engaged && !data.Suppressed)
        {
            if (!data.Engaged)
            {
                data.Engaged = true;
                data.EngagedAtUs = now;
            }
            const u64 delayUs = (u64)options._DelayMs.Or(c_tooltipDelayMs) * 1000;
            const u64 elapsedUs = now - data.EngagedAtUs;
            // Once shown, it stays shown while engaged, whatever the delay says.
            visible = data.Phase != c_phaseHidden || elapsedUs >= delayUs;
            if (!visible) Runtime::RequestFrameAfter(delayUs - elapsedUs);
        }

        if (visible && data.Phase == c_phaseHidden) data.Phase = c_phaseMeasuring;
        // An anchor that is gone leaves nothing to place against, so there is no fade-out either.
        if (!anchorBox) data.Phase = c_phaseHidden;
        if (!visible && data.Phase == c_phaseMeasuring) data.Phase = c_phaseHidden;

        if (data.Phase != c_phaseHidden)
        {
            const Element* measured = data.BubbleID.IsValid() ? GetElement(data.BubbleID) : nullptr;
            const Size32 size = measured ? measured->Geometry.DesiredSize : Size32{};
            TooltipPlacement placement = options._Placement;
            const ElementOptions bubbleOptions =
                ResolveBubbleOptions(options, PlaceBubble(FlyoutCore::ScreenRect(anchorBox), size, options._Placement, &placement));

            BeginParent(&sink);
            Layer layer = GetCurrentFloatingLayer();
            BeginFloatingLayer(layer == Layer::Normal ? Layer::Popup : layer);

            Element& bubble = BeginContainer(KeyedID(S("__tooltip"), sink.ID.Value), bubbleOptions);
            Text(S("__text"), text,
                TextOptions::Of(bubbleOptions)
                    .FontSize(bubbleOptions.Text.FontSize.Or(Em(Theme::Type::Small)))
                    .FontColor(bubbleOptions.Text.FontColor.Or(Theme::GetColor(Theme::ColorToken::Text)))
                    .TextWrap(TextWrap::Wrap));
            EndContainer();
            data.BubbleID = bubble.ID;

            if (data.Phase == c_phaseMeasuring)
            {
                bubble.Style.Opacity = 0.0f;
                data.Phase = c_phaseShown;
                data.FreshOpen = true;
                Runtime::RequestNextFrame(Runtime::FrameReason::Layout);
            }
            else
            {
                data.Placement = placement;
                OverlayAnim anim = { data.Opacity, data.Scale };
                const bool closed = TickOverlayAnim(&anim, &bubble, data.FreshOpen, !visible, Motion::Hover);
                data.Opacity = anim.Opacity;
                data.Scale = anim.Scale;
                data.FreshOpen = false;
                if (closed) data.Phase = c_phaseHidden;
            }

            EndFloatingLayer();
            EndParent();
        }

        data.Open = visible && data.Phase == c_phaseShown && !data.FreshOpen;
        if (data.Phase == c_phaseHidden) data.Placement = options._Placement;

        TooltipResult result = MakeResult<TooltipResult>(ResultFromElement(&sink));
        result.Open = data.Open;
        return result;
    }
}