#include "loopui/pch.h"
#include "loopui/ui/components/composites/internal/picker_core.h"
#include "loopui/ui/ui_internal.h"
#include "loopui/ui/components/primitives/container.h"
#include "loopui/ui/components/primitives/icon.h"
#include "loopui/ui/components/primitives/text.h"
#include "loopui/ui/components/internal/component.h"

namespace UI::PickerCore
{
    Button::Options TriggerOptions(const ElementOptionsData& options, ComponentSize size, FieldStyle style, Size defaultWidth, ValidationState status)
    {
        Button::Options trigger = {};
        static_cast<ElementOptionsData&>(trigger) = options.WithDefaults(Chrome::FieldFrame(size, style, status, options.Layout).Width(defaultWidth));
        trigger._Variant = Button::Variant::Ghost;
        return trigger;
    }

    void ValueLabel(SString value, SString placeholder)
    {
        const auto& text = GetInheritedStyle().Text;
        if (SString_IsEmpty(value) && !SString_IsEmpty(placeholder)) return Placeholder(placeholder, *text.FontSize);
        ElementOptions options = {};
        options.Text.Overflow = text.Overflow;
        Label(value, *text.FontSize, *text.FontColor, options);
    }

    bool ScopeFrame::EndTriggerAffixes(bool hasValue) const
    {
        const bool clicked = Clearable && hasValue && !Trigger->Behavior.Disabled && ClearButton(ItemFontSize);
        if (ShowChevron) TrailingIcon(IconId::ChevronDown, ItemFontSize);
        return clicked;
    }

    bool IsBuildFrame(u32 frameIndex) { return UI::Internal::IsFrameDataActive() && frameIndex == GetCurrentFrame(); }

    u16 FontSize(const ElementOptionsData& options) { return options.Text.FontSize.Or((u16)Theme::FontSize()); }

    Color TextColor(const ElementOptionsData& options, const Element& trigger)
    {
        return options.Text.FontColor.Or(Chrome::ContentOn(trigger.Style.BackgroundColor));
    }

    void Label(SString text, u16 fontSize, Color color, const ElementOptions& options)
    {
        Text(S("__label"), text,
            TextOptions::Of(options)
                .Width(SizeFill())
                .FlexGrow(1)
                .FontSize(fontSize)
                .FontColor(color)
                .TextOverflow(options.Text.Overflow.Or(Renderer::TextOverflow::Ellipsis))
                .TextWrap(TextWrap::NoWrap));
    }

    void Placeholder(SString text, u16 fontSize) { Label(CopyFrameString(text), fontSize, Theme::GetColor(Theme::ColorToken::TextMuted)); }

    void TrailingIcon(IconId icon, u16 fontSize)
    {
        Icon(S("__icon"), icon, IconOptions{}.FontColor(Chrome::FieldAffixColor()).FontSize(fontSize).FlexShrink(0));
    }

    bool ClearButton(u16 fontSize)
    {
        return Button::BuildIcon(S("__clear"), IconId::Clear,
            Button::Options{}
                .Ghost()
                .Padding(Padding(0))
                .Border(Border(0))
                .FontSize(fontSize)
                .FontColor(Chrome::FieldAffixColor())
                .FlexShrink(0)
                .KeyboardFocusable(false))
            .Activated();
    }

    Overlay::FlyoutParams FlyoutParams(const Element* trigger, Overlay::Anchor anchor)
    {
        Overlay::FlyoutParams params = {};
        params.AnchorRect = Overlay::ScreenRect(trigger);
        params.Anchor = anchor;
        params.Gap = Sp(Theme::Spacing::XS);
        params.ViewportInset = Sp(Theme::Spacing::S);
        return params;
    }

    Element& BeginFlyout(const SChar* id, Overlay::FlyoutState* core, const Overlay::FlyoutParams& params, ComponentSize size, u16 padding)
    {
        Overlay::FlyoutOptions options = Overlay::SurfaceDefaults(size);
        options.Padding(Chrome::SafePadding(Chrome::InnerCorners(options), Padding(Sp(padding))));
        return Overlay::BeginFlyout(Overlay::SuffixedID(id, S("_flyout")), core, params, options);
    }

    FilterCore::Result SearchField::Build(const SChar* id, const Overlay::FlyoutState* core, const FilterCore::Params& params)
    {
        if (!Input) Input = TextInput::MakeState(128);
        if (Overlay::IsFreshOpen(core))
        {
            Reset();
            Session.FocusRequested = true;
        }
        return FilterCore::Build(id, Input, &Session, params);
    }

    ListPopup ScopeFrame::BeginListFlyout(const SChar* id, Overlay::FlyoutState* core, SearchField& search, const ListPopupOptions& options,
        const ListLayout& layout, const ElementType& type)
    {
        S_FAIL_IF(!options._MaxRows, S("ListPopupOptions: MaxRows must be positive"));
        SearchText = {};
        if (!Overlay::IsOpen(core)) return { .Flyout = Overlay::BeginFlyout(id, core, {}, {}, type) };

        Overlay::FlyoutOptions surface = options.WithDefaults(Overlay::SurfaceDefaults(Size).Column().Gap(0).ClipChildren());
        auto params = FlyoutParams(Trigger, options._Anchor);
        params.Focus.Navigation = layout.Actions ? FocusScopeNavigation::DismissAtBoundary : FocusScopeNavigation::DismissOnTab;
        params.Width = SizePhysical((u32)max(1, params.AnchorRect.Right - params.AnchorRect.Left));
        params.MinWidth = SizePixels(Overlay::DefaultMinWidth());
        const Physical::Edges border = ToPhysical(surface.Layout.Border.Or(Border{}));
        const Logical::Corners corners = Chrome::InnerCorners(surface);

        const bool searchable = options._Searchable && layout.SearchID;
        RowHeight = (i32)ControlMinHeight(Size).Value;
        i64 rows = min(layout.Count, (i64)options._MaxRows);
        if ((searchable || layout.ReserveEmptyRow) && rows < 1) rows = 1;
        const auto filter = searchable ? FilterCore::Measure(Size, corners) : FilterCore::Metrics{};
        i32 height = (i32)rows * RowHeight + (i32)filter.Height.Value;
        Padding actionPadding = {};
        if (layout.Actions)
        {
            const Logical::Corners top = searchable ? Logical::Corners{} : Logical::Corners(corners.TopLeft, corners.TopRight, 0, 0);
            actionPadding = Chrome::SafePadding(top, Padding(Sp(Theme::Spacing::XS), Sp(Theme::Spacing::S)));
            const Physical::Edges insets = ToPhysical(actionPadding);
            height += (i32)ControlMinHeight(ComponentSize::Small).Value + insets.Top + insets.Bottom + ToPhysical(c_controlBorderWidth);
        }
        const auto bounds = Overlay::ResolvePlacement(params, { 0, (u32)max(0, height) });
        const auto region = Chrome::InsetRegion(surface, (u16)ToLogical(bounds.Width->Value), (u16)ToLogical(bounds.MaxHeight.Value), (i32)ToLogical(height));
        surface.Layout.Padding = Padding{};
        const Physical::Edges insets = ToPhysical(region.Insets);
        height += border.Top + border.Bottom + insets.Top + insets.Bottom;
        params.Height = SizePhysical((u32)max(1, height));

        ListPopup popup = {
            .Flyout = Overlay::BeginFlyout(id, core, params, surface, type),
            .Body = { .Region = region },
            .ActionPadding = actionPadding,
            .SuppressFocus = options.Behavior.SuppressKeyboardFocusRing.Or(true),
        };
        if (!searchable || !Overlay::AcceptsContent(core)) return popup;

        const auto bar = search.Build(layout.SearchID, core, {
            .Size = Size,
            .Placeholder = options._SearchPlaceholder ? options._SearchPlaceholder : S("Search..."),
            .LeadingIcon = IconId::Search,
            .Bar = filter,
            .Clearable = true,
            .AutoFocus = true,
            .SuppressKeyboardFocusRing = popup.SuppressFocus,
            .ReseedOnOpen = false,
        });
        popup.SearchID = bar.Input.Box->ID;
        popup.Nav = bar.Nav;
        SearchText = CopyFrameString(search.Text());
        return popup;
    }

    Overlay::FlyoutResult EndListFlyout(Overlay::FlyoutState* core, SearchField& search)
    {
        const auto result = Overlay::EndFlyout(core);
        if (result.Closed) search.Reset();
        return result;
    }

    ListRows FilterRows(i64 count, ListView::LabelFn labelAt, void* context, SString query)
    {
        if (count <= 0) return {};
        if (SString_IsEmpty(query)) return { count };
        i64* indices = SArena_PushArrayRaw<i64>(GetArena(), (u64)count);
        i64 matches = 0;
        for (i64 i = 0; i < count; ++i)
            if (SString_ContainsIgnoreCaseAscii(labelAt(i, context), query)) indices[matches++] = i;
        return { matches, indices };
    }

    void OpenList(Overlay::FlyoutState* core, ListView::State* list, i64 selected)
    {
        if (Overlay::IsShowing(core)) return;
        Overlay::Open(core);
        ListView::SetCursorKey(list, selected >= 0 ? (u64)selected + 1 : 1);
    }

    void HandleListTrigger(const ElementResult& trigger, Overlay::FlyoutState* core, ListView::State* list, i64 count, i64 selected)
    {
        bool fromEnd = false;
        if (TakeToggle(trigger, core, &fromEnd) != Toggle::Opened) return;
        if (fromEnd && selected < 0 && count > 0) selected = count - 1;
        OpenList(core, list, selected);
    }

    void ScopeFrame::BeginList(const SChar* id, ListView::State* list, const Overlay::FlyoutState& core, const ListPopup& popup, const ListSetup& setup)
    {
        const bool opening = Overlay::IsFreshOpen(&core);
        const bool searchable = popup.SearchID.IsValid();
        const auto options = ListCore::Embedded(Size, false, popup.SuppressFocus, !searchable);
        ListView::Params params = { .Rows = { .Count = setup.Count, .UniformRowHeight = ToLogical(RowHeight) },
            .LabelAt = searchable ? nullptr : setup.LabelAt,
            .LabelContext = searchable ? nullptr : setup.LabelContext,
            .RevealCursor = opening };
        popup.Nav.ApplyToList(list, params);
        ListView::BeginBody(id, list, params, options, popup.Body);
        if (!searchable && opening) SetKeyboardFocus(GetCurrentParent()->ID);
        ListStarted = true;
        FirstVisibleRow = ListView::FirstVisibleRow(list);
        LastVisibleRow = ListView::LastVisibleRow(list);
    }

    void NoMatches(const SChar* id, bool grow)
    {
        ElementOptions options = ElementOptions{}.Width(SizeFill()).Height(SizeFill()).AlignItems(AlignItems::Center).JustifyContent(JustifyContent::Center);
        if (grow) options.FlexGrow(1);
        BeginContainer(id, options);
        Text(S("__label"), SString_Literal(GetArena(), S("No matches")),
            TextOptions{}.FontColor(Theme::GetColor(Theme::ColorToken::TextMuted)).TextWrap(TextWrap::NoWrap));
        EndContainer();
    }

    Toggle TakeToggle(const ElementResult& trigger, Overlay::FlyoutState* core, bool* fromEnd)
    {
        const bool showing = Overlay::IsShowing(core);
        if (trigger.Box->Behavior.Disabled || (showing && trigger.Activated()))
        {
            Overlay::Close(core);
            return showing ? Toggle::Closed : Toggle::None;
        }
        if (trigger.Activated()) return Toggle::Opened;
        if (showing) return Toggle::None;
        i8 direction = 0;
        ConsumeKeys(trigger, [&](const KeyboardOp& op) {
            if (op.Kind != KeyboardOpKind::Navigate || op.Navigate.DeltaUnit != Input::Unit::Char || !op.Navigate.DeltaY) return false;
            if (!direction) direction = op.Navigate.DeltaY;
            return true;
        });
        if (!direction) return Toggle::None;
        if (fromEnd) *fromEnd = direction < 0;
        return Toggle::Opened;
    }

    bool TakeClear(const ElementResult& trigger, bool required, bool hasValue)
    {
        return !required && hasValue
            && ConsumeKeys(trigger, [](const KeyboardOp& op) { return op.DeletePressed(); });
    }

    Ending ResolveEnding(const Overlay::FlyoutState* core, Toggle toggle, bool commit, bool cancel)
    {
        if (commit) return Ending::Commit;
        if (cancel || Overlay::WasCancelled(core)) return Ending::Cancel;
        if (toggle == Toggle::Closed || Overlay::WasDismissed(core)) return Ending::Dismiss;
        return Ending::None;
    }
}
