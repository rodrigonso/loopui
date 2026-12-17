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
        static_cast<ElementOptionsData&>(trigger) = MergeElementOptions(options, Chrome::FieldFrame(size, style, status));
        trigger.Layout.Width = options.Layout.Width.Or(defaultWidth);
        trigger._Variant = Button::Variant::Ghost;
        return trigger;
    }

    Button::Options FieldTriggerOptions(const ElementOptionsData& options, ComponentSize size, FieldStyle style, Size defaultWidth,
        ValidationState status)
    {
        Button::Options trigger = TriggerOptions(options, size, style, defaultWidth, status);
        trigger.Text.FontSize = FontSize(options);
        trigger.Text.FontColor = options.Text.FontColor.Or(Chrome::ContentOn(trigger.Style.BackgroundColor.Or(Color{})));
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

    bool EndTriggerAffixes(bool clearable, IconId icon)
    {
        const u16 fontSize = *GetInheritedStyle().Text.FontSize;
        const bool clicked = clearable && ClearButton(fontSize);
        if (icon != IconId{}) TrailingIcon(icon, fontSize);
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

    void BeginFlyout(const SChar* id, Overlay::FlyoutState* core, const Overlay::FlyoutParams& params, ComponentSize size, u16 padding)
    {
        const Overlay::FlyoutOptions options = Overlay::SurfaceDefaults(size).Padding(Padding(Sp(padding)));
        Overlay::BeginFlyout(Overlay::SuffixedID(id, S("_flyout")), core, params, options);
    }

    Overlay::FlyoutParams ListFlyoutParams(const Element* trigger, Overlay::Anchor anchor, const Overlay::FlyoutOptions& surface,
        ComponentSize size, const ListLayout& layout)
    {
        Overlay::FlyoutParams params = FlyoutParams(trigger, anchor);
        params.Focus.Navigation = FocusScopeNavigation::DismissOnTab;
        const Edges border = surface.Layout.Border.Or(Border(0));
        const Edges padding = surface.Layout.Padding.Or(Padding(0));
        const i32 frame = border.Top + border.Bottom + padding.Top + padding.Bottom + 2 * CollectionSurfaceInset(size);
        const i32 search = layout.Searchable ? (i32)ControlMinHeight(size).Value + 1 : 0;
        // Size for the unfiltered list so typing doesn't move the popup.
        i64 rows = min(layout.Count, (i64)layout.MaxRows);
        if ((layout.Searchable || layout.ReserveEmptyRow) && rows < 1) rows = 1;
        const i32 height = (i32)(rows * layout.RowHeight) + frame + search + layout.ExtraHeight;
        params.Width = (u16)max(1, params.AnchorRect.Right - params.AnchorRect.Left);
        params.MinWidth = Overlay::DefaultMinWidth();
        params.Height = (u16)min(max(1, height), (i32)UINT16_MAX);
        return params;
    }

    SearchResult SearchField::Build(const SChar* id, const Overlay::FlyoutState& core, ComponentSize size, const SChar* placeholder,
        bool suppressFocusRing)
    {
        if (!Input) Input = TextInput::MakeState(128);
        if (Overlay::IsFreshOpen(&core))
        {
            Reset();
            Session.FocusRequested = true;
        }
        const FilterCore::Result bar = FilterCore::Build(id, Input, &Session, {
            .Size = size,
            .Placeholder = placeholder ? placeholder : S("Search..."),
            .LeadingIcon = IconId::Search,
            .Radius = BorderRadius(0),
            .Clearable = true,
            .AutoFocus = true,
            .SuppressKeyboardFocusRing = suppressFocusRing,
        });
        // Close can clear the input before the trigger's snapshot is published.
        return { bar.Input.Box->ID, CopyFrameString(Text()), bar.Input.Keyboard, bar.Input.Changed != 0, bar.Input.Submitted != 0 };
    }

    Overlay::FlyoutResult EndListFlyout(Overlay::FlyoutState* core, SearchField& search)
    {
        const auto result = Overlay::EndFlyout(core);
        // The overlay can dismiss itself without going through the picker's Close.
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

    void BeginList(const SChar* id, ListView::State* list, const Overlay::FlyoutState& core, const SearchResult& search, const ListSetup& setup)
    {
        const bool opening = Overlay::IsFreshOpen(&core);
        if (search.Changed) ListView::SetCursorKey(list, 1);
        const bool searchable = search.FieldID.IsValid();
        ListView::Options options = ListView::Options{}
            .Width(SizeFill())
            .Height(SizeFill())
            .FlexGrow(1)
            .Border(Border(0))
            .BackgroundColor(Color{})
            .BorderRadius(BorderRadius(0))
            .SuppressKeyboardFocusRing(setup.SuppressFocusRing)
            .Size(setup.Size);
        if (searchable) options.KeyboardFocusable(false);
        ListView::Begin(id, list,
            ListView::Params{ .Rows = { .Count = setup.Count, .UniformRowHeight = setup.RowHeight },
                .LabelAt = searchable ? nullptr : setup.LabelAt,
                .LabelContext = searchable ? nullptr : setup.LabelContext,
                .RevealCursor = opening || search.Changed,
                .Submit = search.Submitted,
                .FilterKeyboard = search.Keyboard }, options);
        if (!searchable && opening) SetKeyboardFocus(GetCurrentParent()->ID);
    }

    i64 EndList(ListView::State* list, const ListRows& rows, bool itemClicked)
    {
        const ListView::Result result = ListView::End(list);
        return rows.ItemIndex(itemClicked ? ListView::CursorIndex(list) : result.ActivatedIndex);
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
        if (showing || !trigger.Box->Behavior.HandlesVerticalArrows) return Toggle::None;
        for (const KeyboardOp& op : trigger.Keyboard)
        {
            if (op.Kind != KeyboardOpKind::Navigate || !op.Navigate.DeltaY) continue;
            if (fromEnd) *fromEnd = op.Navigate.DeltaY < 0;
            return Toggle::Opened;
        }
        return Toggle::None;
    }

    bool TakeClear(const ElementResult& trigger, bool required, bool hasValue)
    {
        return !required && hasValue && trigger.Keyboard.HasDelete();
    }

    Ending ResolveEnding(const Overlay::FlyoutState* core, Toggle toggle, bool commit, bool cancel)
    {
        if (commit) return Ending::Commit;
        if (cancel || Overlay::WasCancelled(core)) return Ending::Cancel;
        if (toggle == Toggle::Closed || Overlay::WasDismissed(core)) return Ending::Dismiss;
        return Ending::None;
    }
}
