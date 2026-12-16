#include "loopui/pch.h"
#include "loopui/ui/components/composites/overlays/tooltip.h"
#include "loopui/ui/components/composites/overlays/overlay.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/internal/component.h"
#include "loopui/ui/components/primitives/text.h"

namespace UI::Tooltip
{
    Json::Value Result::CaptureData(const Data& data, SArena* arena)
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
            c_phaseMeasuring,
            c_phaseShown,
        };

        constexpr u16 c_maxWidthDesign = 280;

        Inset PlaceBubble(Rect32 anchor, Size32 size, Tooltip::Placement preferred, Tooltip::Placement* resolved)
        {
            constexpr Overlay::Anchor c_sides[] = { Overlay::Anchor::Bottom, Overlay::Anchor::Top, Overlay::Anchor::Right, Overlay::Anchor::Left };
            Overlay::FlyoutParams params = {};
            params.AnchorRect = anchor;
            params.Anchor = c_sides[(u8)preferred];
            if (size.Height > 0) params.Height = (u16)size.Height;
            params.Gap = Sp(Theme::Spacing::XS);
            params.ViewportInset = Sp(Theme::Spacing::S);
            params.Centered = true;
            const Overlay::Placement placement = Overlay::ResolvePlacement(params, size);
            for (u8 side = 0; side < 4; side++)
            {
                if (c_sides[side] == placement.Side) *resolved = (Tooltip::Placement)side;
            }
            return placement.PanelOffset;
        }

        bool IsEngaged(const ElementResult& anchor)
        {
            const Element* box = anchor.Box;
            if (!box || box->Behavior.Disabled) return false;
            const bool interactive = box->Behavior.MouseClickable || box->Behavior.Hoverable;
            const bool pointerOver = interactive ? anchor.Hovering() : anchor.MouseOver();
            const bool keyboardFocus = anchor.KeyboardFocus != KeyboardFocusState::None && box->State.SampleFocusT() > 0.0f;
            return pointerOver || keyboardFocus;
        }

        ElementOptions ResolveBubbleOptions(const Options& options, Inset offset)
        {
            const i32 inset = Sp(Theme::Spacing::S);
            const u16 maxWidth = (u16)max(1, min((i32)Sp(c_maxWidthDesign), (i32)GetWindowSize().Width - 2 * inset));
            ElementOptions defaults = Chrome::Surface(Chrome::SurfaceRole::Floating)
                                                .BorderRadius(BorderRadius(Theme::ControlRadius()))
                                                .Padding(Padding(Sp(Theme::Spacing::XS), Sp(Theme::Spacing::S)))
                                                .Width(SizeFit())
                                                .Height(SizeFit())
                                                .MaxWidth(SizePixels(maxWidth));
            defaults.Text.FontSize = Em(Theme::Type::Small);
            defaults.Text.FontColor = Theme::GetColor(Theme::ColorToken::Text);
            ElementOptions resolved = MergeElementOptions(options, defaults);
            resolved.Layout.Position = Position::Absolute;
            resolved.Layout.Inset = offset;
            resolved.Behavior.MouseClickable = false;
            resolved.Behavior.Hoverable = false;
            resolved.Behavior.KeyboardFocusable = false;
            resolved.Behavior.KeyboardActivatable = false;
            return resolved;
        }
    }

    static Element& BeginTooltip(const SChar* id, const ElementResult& anchor, SString text, const Options& options, bool custom)
    {
        Element& sink = MakeElement<Result>(id,
            ElementOptions{}.Width(SizePixels(0)).Height(SizePixels(0)).Position(Position::Absolute).Overflow(Overflow::Hidden));
        Result::Data& data = sink.DataAs<Result>();
        data.Text = CopyFrameString(text);

        const Element* anchorBox = anchor.Box;
        const bool engaged = (custom || !SString_IsEmpty(text)) && IsEngaged(anchor);

        if (!engaged)
        {
            data.Engaged = false;
            data.Suppressed = false;
        }
        else if (anchor.MousePressed(::Input::PointerButton::Left) || anchor.Activated() || CancelPressed())
        {
            data.Suppressed = true;
        }

        const u64 now = UI::GetFrameTimeUs();
        bool visible = false;
        if (engaged && !data.Suppressed)
        {
            if (!data.Engaged)
            {
                data.Engaged = true;
                data.EngagedAtUs = now;
            }
            const u64 delayUs = (u64)options._DelayMs.Or(TooltipDelayMs) * 1000;
            const u64 elapsedUs = now - data.EngagedAtUs;
            visible = data.Phase != c_phaseHidden || elapsedUs >= delayUs;
            if (!visible) UI::RequestFrameAfter(delayUs - elapsedUs);
        }

        if (visible && data.Phase == c_phaseHidden) data.Phase = c_phaseMeasuring;
        if (!anchorBox) data.Phase = c_phaseHidden;
        if (!visible && data.Phase == c_phaseMeasuring) data.Phase = c_phaseHidden;

        BeginParent(&sink);
        if (data.Phase != c_phaseHidden)
        {
            const Element* measured = GetElement(data.BubbleID);
            const Size32 size = measured ? measured->Geometry.DesiredSize : Size32{};
            Tooltip::Placement placement = options._Placement;
            const ElementOptions bubbleOptions =
                ResolveBubbleOptions(options, PlaceBubble(Overlay::ScreenRect(anchorBox), size, options._Placement, &placement));

            Layer layer = GetCurrentFloatingLayer();
            BeginFloatingLayer(layer == Layer::Normal ? Layer::Popup : layer);

            Element& bubble = BeginContainer(KeyedID(S("__tooltip"), sink.ID.Value), bubbleOptions);
            data.BubbleID = bubble.ID;

            if (data.Phase == c_phaseMeasuring)
            {
                bubble.Style.Opacity = 0.0f;
                data.Phase = c_phaseShown;
                data.FreshOpen = true;
                UI::RequestNextFrame(UI::FrameReason::Layout);
            }
            else
            {
                data.Placement = placement;
                if (data.FreshOpen) Animation::Snap(&data.Presence, 0.0f);
                const bool wantClose = !visible;
                const f32 presence = Animation::To(&data.Presence, wantClose ? 0.0f : 1.0f, wantClose ? Motion::Exit : Motion::Hover);
                Overlay::ApplyPresence(&bubble, presence);
                data.FreshOpen = false;
                if (wantClose && data.Presence.Finished)
                {
                    UI::RequestNextFrame(UI::FrameReason::Animation);
                    data.Phase = c_phaseHidden;
                }
            }
        }

        data.Open = visible && data.Phase == c_phaseShown && !data.FreshOpen;
        if (data.Phase == c_phaseHidden) data.Placement = options._Placement;

        return sink;
    }

    void Begin(const SChar* id, const ElementResult& anchor, const Options& options)
    {
        BeginTooltip(id, anchor, {}, options, true);
    }

    bool AcceptsContent()
    {
        Element* current = GetCurrentParent();
        if (current->Is<Result>()) return false;
        Element* sink = LogicalParentOf(current);
        S_FAIL_IF(!sink || sink->DataAs<Result>().BubbleID != current->ID);
        return true;
    }

    Result End()
    {
        if (AcceptsContent())
        {
            EndContainer();
            EndFloatingLayer();
        }
        Element* sink = GetCurrentParent();
        const auto& data = sink->DataAs<Result>();
        EndParent();
        Result result = MakeResult<Result>(ResultFromElement(sink));
        result.Open = data.Open;
        return result;
    }

    Result Build(const SChar* id, const ElementResult& anchor, SString text, const Options& options)
    {
        BeginTooltip(id, anchor, text, options, false);
        if (AcceptsContent())
        {
            const auto& style = GetInheritedStyle().Text;
            Text(S("__text"), text, TextOptions::Of(options).FontSize(*style.FontSize).FontColor(*style.FontColor).TextWrap(TextWrap::Wrap));
        }
        return End();
    }
}
