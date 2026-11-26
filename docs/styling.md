# Styling

How components take their size, paint, type and motion from the theme. The rules behind these
values are in the [design language](design.md).

## Control metrics

Component geometry comes from the shared metrics in `components/component.h`:

| | |
|---|---|
| `GetComponentMetrics(size)` | The resolved padding and gap for a component size |
| `ComponentPadding(size)` | The padding a control of this size is built from |
| `ComponentGap(size)` | The gap between its parts |
| `ComputeControlHeightNoBorder(size)` | The control height minus its border |
| `ComputeControlHeightNoBorder(padding)` | The same, for a part whose inset is not the size's own |
| `ComputeControlHeightNoPadding()` | The control height minus its padding |
| `ComputeControlHeight(size)` | **The** control height — `24`/`28`/`32` design px. Everything is this tall |
| `ControlMinHeight(size, border)` | The floor a control pins as its `MinHeight`, for the frame it draws |
| `RowVerticalPadding(size)` | Half a control's vertical padding, for hand-built row bands |
| `GetCheckboxMetrics(size, fontSize)` | The box a checkbox paints and the checkmark inside it, against the font |
| `CollectionItemPadding()` | Size-independent `6x2` padding for rows and cells |
| `CollectionRowPadding()` | The same horizontal padding, no vertical, for list/tree rows |
| `CollectionSurfaceInset(size)` | How far a child surface sits inside its container surface |
| `ControlCornerRadius(size)` | The theme radius scaled to a control of this size |
| `CornerRadiusForHeight(px)` | The same, for a box whose height is already resolved |
| `ClampCornerRadius(r, w, h)` | A radius capped at half the box's shorter side |
| `SquareCornerRadius(side)` | The radius for a square swatch that rounds against its own side |
| `InnerClipRadii(element)` | The radii a clipping element cuts its children to, one border in |

All resolve through `Theme::Sp`, so they track the user's font size — but the design-pixel values
behind them are framework constants. A theme cannot change them, which is what makes "a button,
a text field and a list row are the same height" true under every theme. The exception is
`GetCheckboxMetrics`, which goes through `Theme::Em`: its box is an inline square set beside a
line of text, not a control box, so it is authored as a multiple of the font rather than as a
design pixel measured against the control height.

The prefixes are load-bearing, so a new metric lands somewhere predictable. `Component*` is a
property of a `ComponentSize` itself — its padding, its gap — and anything with a size reads
those, control or not. `Control*` is a property of *the* canonical control box: its height, its
frame, its corner radius. `Collection*` is a property of a list, tree, table or menu.
`Design*`/`c_*Design` are design pixels and `constexpr`, resolvable with no live state;
`Compute*` are physical pixels measured live, so they need the renderer's text metrics.
`DesignControlHeight` and `ComputeControlHeight` are the same quantity in the two spaces.
`Effective*` means every override has been resolved. Verb-first names do work or mutate; a `Get*`
prefix appears only where the bare noun would collide with its own type.

The padding scale is deliberately compact and linear: horizontal/vertical values are `6/2`,
`8/4` and `10/6` design pixels for Small, Medium and Large; gaps are `4`, `6` and `8`.
Borderless visual variants still reserve the standard border in layout so changing a variant
does not move adjacent content. `ControlBorder()` centralizes that reservation, and because
sizes are border-box, `ComputeControlHeight` can be handed straight to `SizePixels` with no
per-component arithmetic in between.

`CollectionSurfaceInset(size)` is the single answer to how far a child surface sits inside the
surface containing it — half that size's vertical padding, so a child against the container edge
gets the same breathing room it has against its neighbours. List views, tree views, flyouts and the
segmented button's track all inset by it, which is what keeps a segmented track and a list looking
like they were drawn by the same hand. It halves in design pixels and scales once; halving the
scaled value instead truncated the inset to zero below roughly a 14px font, silently flattening rows
against the border on smaller type.

The inset never falls below `c_minSurfaceInsetDesign` (two design pixels). A one-pixel gap cannot
survive the renderer's pixel snapping: `PreparePhysicalRectForDraw` snaps each edge independently,
so at fractional DPI a parent and its child land on different sub-pixel phases and the same
one-pixel gap measures one physical pixel on one edge and two on the opposite one. The error is
±1px regardless of the gap, so the floor is what keeps it from being 100% of the gap.

Corner radius is part of that scale rather than a constant beside it. A theme authors `Radii` by
role, in design pixels: `Control` (6), `Panel` (10) and `Surface` (12). The control radius describes
a **Medium** control; `ControlCornerRadius(size)` rescales it by the ratio of that size's height to
Medium's, so roundness stays the same fraction of a control's height at every size. Handing the
authored value to all three made a Small control a third as round as it was tall — a segmented
button read as a pill — and a Large one read square. `Theme::ControlRadius`, `PanelRadius` and
`SurfaceRadius` pass the authored radii through `Theme::Sp`, so they track font size in both
directions like every other metric, and return `0` when rounded corners are off.

Nesting follows the same rule rather than a separate one: a box inside a rounded parent rounds
against **its own** height, capped so it can never read rounder than the parent enclosing it. A
segmented button's active tile is shorter than its track and rounds less for that reason. Strictly
concentric nesting — dropping the inner radius by the inset between the two — is the textbook rule
but not usable at this scale: the track inset is most of a Small radius, so it flattens the tile to
a square corner. Components that paint into a box they measured themselves — a checkbox, a toggle
track — pass through `ClampCornerRadius` so a radius can never exceed half the shorter side; a
square swatch sitting inline with text uses `SquareCornerRadius` for the same reason in one call.
A part that is meant to read as a capsule asks the other way round: a scrollbar thumb takes
`CapsuleRadius`, which rounds its half **up**, because an odd thickness has no whole-pixel half and
flooring it squares the ends off. The renderer clamps every radius to half the shorter side of the
rect it lands on, so overshooting by the odd pixel resolves to the exact capsule at any DPI.
Surfaces that no component size applies to take their role's radius directly: flyouts, menus and
list containers `PanelRadius`, modals `SurfaceRadius`.

A rounded element that clips masks its children to the curve it paints, not to its box. That mask
runs along the padding box, one border in from the corner, so the curve children follow is the
border's **inner** one — `InnerClipRadii` brings each corner in by the thicker of the two edges
meeting at it, squaring the corner off once the border is at least as thick as the radius. Keeping
the corner-to-edge pairing in one function is the point: a child that has to keep clear of the
curve, like a scrollbar track, reads the same radii the mask does instead of re-deriving them.

A **collection row is a control's height**, and that is load-bearing: `ListView`, `TreeView` and
`TableView` return `ComputeControlHeight` from their `DefaultRowHeight`, so any row can seat a
control without squeezing it. A settings list with a toggle or a combo trigger in every row is the
common case, and it gets the right box for free. That is `24`, `28` and `32` design pixels.

`ComputeControlHeight` is **the** height in the framework. A button, a text field, a combo trigger,
a checkbox, a tab and the rows that seat them are all exactly this tall at the same
`ComponentSize`, so anything can sit beside anything else and line up.

A control does not *re-derive* that number. Assembling `line height + padding + border` by hand
reaches the same value only while the content measures exactly the ambient strut, and drifts
silently the moment a component carries its own font size or family — a field with a smaller font
came out shorter than the button next to it. Controls state `Height(SizeFit())` and pin
`ControlMinHeight(size)` as a **floor** instead:

```cpp
if (!options.Layout.Height.Set)
{
    defaults.Layout.MinHeight = ControlMinHeight(size, options.Layout.Border.Or(ControlBorder()));
}
```

A floor rather than a fixed height, so content that genuinely needs more room — a multi-line field,
a wrapped label, an oversized icon — grows instead of clipping. And only when the caller has not
stated a `Height` of its own: a caller that sizes the box has taken it over, and a floor would
fight it. The `border` argument is the frame the control actually reserves rather than always the
standard one: a filter field that drops its top border to butt against the list below it is a
control height *minus that pixel*, and a floor assuming the full frame would push it past the space
its owner reserved for it.

Two things are deliberately not pinned. `Badge` carries a `ComponentSize` but is meant to read
smaller than the control beside it. And an **`IconButton` is square** — its height is its width, so
a floor moving one axis alone would leave it a rectangle. Its square padding already lands a
default-sized one exactly on the control height, and one built smaller on purpose is an *affix*
inside another control rather than a control in its own right.

An affix takes `FitAffixPadding(iconW, iconH, preferredPadV, contentBox)` instead, which caps its
padding to whatever the host's content box leaves over. A tab's close button is the case that
matters: left to its own square padding it outgrows the tab, the tab outgrows the bar, and
`Tabs::DefaultBarHeight` — which callers reserve their own toolbars from — reads short by the
difference.

What a row must **not** do is add vertical padding on top of that height. `ComputeControlHeight`
already contains a control's vertical padding, so a row that insets its content again reserves the
same space twice and comes out roughly a third taller than the density the padding scale was drawn
for. That is why `CollectionRowPadding()` is horizontal-only, and why an app building its own rows
against `DefaultRowHeight` should inset horizontally and let the height centre the content.

`RowVerticalPadding(size)` — half a control's vertical padding — is for the cases that are not a
fixed-height row: a menu row whose height is intrinsic, or a band stacked inside a taller row. Like
`CollectionSurfaceInset` it halves in design pixels and scales once, because halving the
already-scaled value truncates the inset away entirely below roughly a 14px font.

Collection item edge insets are fixed at 2 design pixels for
every component size, so changing row density does not shift content. `ListView` and `TreeView`
apply the horizontal inset only, while `TableView` puts the full 2px inset on the cell rather
than the row — which is why it is the cell, not the row, that a caller styles. Internal content
gaps remain size-dependent.

A virtual list needs the number before it can decide which rows are on screen, which is why this
is a function a caller calls rather than something layout resolves. A caller that wants a list to
fit its rows should still say `Height(SizeFit())` and leave the arithmetic to the component:
predicting a container's total height means re-deriving what its parts will measure to, and being
a few pixels short shows up as a scrollbar beside a clipped final row.

The same applies wherever a caller must reserve space for something it has not built yet, so those
numbers are queries on the component that owns them rather than arithmetic the caller repeats:
`IconButtonExtent(icon, options)` for the square footprint of an `IconButton`, whether or not one
is ever placed; `Tabs::DefaultBarHeight(size)` for a horizontal tab strip, and `Tabs::TabHeight(size)`
for one tab within it; and `DividerThickness()`
for a rule, which belongs on both sides — the reserved band and the painted stroke — so the two
cannot disagree. An app that re-derives any of these instead is writing a second geometry system
that drifts the first time this one moves.

A tab is a control, so `Tabs::TabHeight(size)` is `ComputeControlHeight(size)` and a tab lines up
with a button beside it. `Bar.Height` does not change that. Pinning a strip to some other chrome's
height — a tab bar that doubles as the window title bar is the case that matters — bottom-aligns the
tabs and banks the difference as the inset above them, so the same tab set is the same size in a
pinned bar and in one that sizes to its tabs. `Bar.Padding`'s own `Top` describes where that residue
lands rather than space taken out of the tab, and yields when the bar is only just tall enough; a
bar too short to seat a tab at all is the one case that squeezes `Tab.Padding`. A caller that wants
shorter tabs states `Tab.Padding`, which is the knob that owns tab height, rather than starving the
bar and letting the clamp find a number.

The list family lives under `loopui/ui/components/collections`. `ListView`, `TreeView` and `TableView`
compose the same internal `ListCore`. The core owns vertical virtualization, scrolling on both axes,
visible-range overscan, row dividers and alternating backgrounds, while the public wrappers retain
their distinct row content. `TableView` and `TreeView` share `GridCore` for columns, resizing,
sorting and frozen columns, and `SelectionCore` for selection: click, Ctrl/Cmd+click, Shift+click,
Shift+arrows, drag and select-all behave the same in both. Tree expansion stays in `TreeView`.
A large list or tree reads every row each build unless told the rows have not changed: give
`ListView::Params::RowsRevision` or `TreeView::Params::NodesRevision` a non-zero value and change it
whenever the rows or their heights change, and a list of a million rows builds in the time a
list of a thousand does. `FilterableListView` remains a wrapper over `ListView`, so callers never depend on the
internal core.

List reordering is opt-in through `ListView::Params::AllowReorder`. Rows have stable, nonzero,
unique `Key` values and independent `Reorderable` / `ReorderDropTarget` eligibility.
Drag a row, or use Alt+Up/Down while the list itself owns keyboard input. Embedded controls
retain their ordinary input behavior. `EndBuild` reports `Reorder` (`SourceKey`, `AnchorKey`,
`After`, `Valid`) without mutating the caller's model; apply it after building.
`ReorderActive` includes press/release/cancellation frames so callers can gate competing actions.
Reorder-enabled builders must enumerate `BuildRowCount` / `BuildRowIndex` and call
`BeginRow(state, rowIndex, options)`: the sequence contains baseline and projected-visible rows
plus the captured source, in model order, without increasing scroll extent or building the
intervening offscreen rows. Projection uses the same displayed scroll position as that frame's layout.
`FilterableListView` forwards this same sequence and result. Keep reordering disabled for
sorted or filtered projections unless the caller explicitly defines how to apply those moves.

The rebindable `item.reorderPrevious` / `item.reorderNext` actions can also serve contextual
editor line movement. Focused editors can consume `Builtins::Get().ReorderPrevious` and
`ReorderNext` directly rather than registering duplicate shortcuts.

Tabs and list adapters share the allocation-free `ReorderCore`: stable-key gestures, contiguous
source spans, threshold/hysteresis, no-op normalization, and projected displacement are independent
of themes, elements, and runtime state. Tab-specific drag helpers and frame state are private to
`tabs.cpp`. Adapters own scrolling and presentation policy; input
capture belongs to the existing engine drag API. `UI::GetDragState(sourceID)` is a filtered,
read-only snapshot, resolved from routed, enabled `Draggable` presses before widgets build.
It preserves logical-window `PressPosition`, `Position`, and frame-owned ordered `DragSample`s
through release, even after controls consume the events. Post-release motion is excluded, while
out-and-back held motion is retained for adapter thresholds. `Started` and `Released` may both
be true in one frame; `SourceID` survives that frame while active-only `DragID` is zero.
Escape, native input reset, and a disappeared or disabled source cancel without synthesizing
a release or click. Cancellation is recorded before keyboard navigation consumes Escape;
ordinary focused editors still receive their usual Cancel action. `CancelDrag(sourceID)` clears
only that drag's capture (or cleans up an already released drag), and `SetDragStartValue(sourceID,
value)` updates only the scrollbar scalar without overwriting sampled facts. Click-selection
controls use `ElementResult::PressPosition`, the last accepted pointer press in that element's
scroll space, without requiring a draggable element or global press-origin state.
Tree policies may explicitly set `Destination::AllowUnchangedOrder` when a parent change is
meaningful despite unchanged flattened order; ordinary geometry-driven moves still reject no-ops.

`FilterableListView` and `CommandPalette` are peers, not one configured as the other. Both put a
filter field over an embedded `ListView`, but a palette also owns a modal shell, a page stack a
caller can drill into, and a dismissal cascade that reads Escape and backspace-on-empty as "go up
one page" before they mean "close". Routing a palette's page changes through a list's options would
put a mode on every filter field in the toolkit, so the palette keeps its own surface and shares the
pieces underneath.

## Component chrome

A component takes its paint from `components/chrome.h` rather than choosing tokens one at a time,
so two components that mean the same thing look the same. The rules behind it are in
the [design language](design.md).

| | |
|---|---|
| `Chrome::EdgeColor(edge)` | `Quiet` for buttons, chips, panels and menus; `Control` for fields and checkboxes; both use `BorderSubtle` |
| `Chrome::FillFor(emphasis)` | The fill, content colour and edge of a `Neutral`, `Accent`, `Danger`, `Outline` or `Quiet` control; buttons and badges share it |
| `Chrome::ContentOn(fill)` | Text and glyphs on a fill: the accent's tuned foreground on the accent, and on anything else black or white, whichever contrasts more |
| `Chrome::FieldFrame(size, style)` | The frame text inputs, the text editor and picker triggers share |
| `Chrome::Surface(role)` | `Panel` for lists and cards (an edge, no shadow); `Floating` for flyouts and menus and `Dialog` for modals, which are raised, cast the floating shadow and frost on request |
| `Chrome::DividerColor()` | A hairline between regions or rows |
| `Chrome::DrawStateOverlays(host, rect, radius)` | The hover and press overlays, over a part a component paints by hand |

Focus and hover need no chrome: the framework draws the focus ring, for keyboard focus only, and
the hover and press overlays over every interactive element.

`FieldStyle` is the piece callers see. `TextInput::Options::Bare()` and
`ComboBox::TriggerOptions::Bare()` drop a field's fill and edge, for a search box set into a list's
header or a picker in a toolbar, and keep its border width so the content does not move. A bare
`TextInput` also draws no hover or press overlay, since what holds it shows its state; turn them
back on with `.SuppressHoverOverlay(false).SuppressPressedOverlay(false)`.
`ComboBox::TriggerOptions::ShowChevron(false)` drops the trigger's trailing chevron too. Modals
dim the window behind them with `ColorToken::Scrim`; `Modal::Options::Scrim(false)` opts out, as
the command palette does.

## Icons and native typography

Built-in themes use the reserved `system-ui` font-family token. `Text::Typography` owns both the
token and its resolution — themes and theme JSON carry it as an ordinary family name, and
`Text::Typography::ResolveFamily` turns it into the native UI family at lookup time. Explicit
custom names round-trip through theme JSON unchanged.
`Text::Typography::GetInstalledFamilies` returns the machine's installed families, sorted and
flagged for monospace; it is lazily cached and excludes fonts registered only through
`Renderer::RegisterFontData`.

Framework UI uses semantic icons for portable behaviour:

```cpp
UI::Icon(S("settings_icon"), UI::IconId::Settings);
UI::IconButton(S("add"), UI::IconId::Add);
```

`UI::IconId` is the portable app-facing vocabulary; the active platform maps it to a font glyph
or named system symbol (Segoe Fluent Icons on Windows, SF Symbols on macOS).

### The inline box

Inline content has two sizes, and conflating them is the usual source of rows that jitter on
their content instead of on their typography. `Renderer::InlineMetrics` keeps them apart:

| Field | Meaning |
| --- | --- |
| `Natural` | what the content actually paints |
| `LineBox` | the room it takes in a line of text at the same font size |
| `Baseline` | from the line box top to the baseline the content is painted on |

`Renderer::MeasureInlineText` and `Renderer::MeasureIcon` both derive it from the default UI
face's strut at the requested font size:

- **Text** floors at the strut — `max(natural.Height, strutLineHeight)`. Text can only grow,
  so different faces share a line box and empty labels do not collapse.
- **Icons** normalise to the strut. Oversized symbols overflow instead of inflating the row;
  `.Height(SizePixels(n))` overrides the box when needed.

`Renderer::MeasureString` remains the raw run primitive. `MeasureInlineLineHeight`,
`ComputeControlLineHeight` and text-field rows use the same strut rule.

An app needing icons beyond that vocabulary registers its own catalog. LoopUI ships no
platform-specific glyph data: which font exists, and which codepoints it has, is an application
decision, so it lives in the application.

```cpp
namespace AppIcons::Fluent
{
    inline constexpr Icons::CatalogId Catalog = Icons::FirstAppCatalog;

    inline void Register() { Icons::RegisterCatalog(Catalog, S("Segoe Fluent Icons")); }

    inline constexpr Icons::Icon Airplane = Icons::InCatalog(Catalog, 0xE709);
}

AppIcons::Fluent::Register();     // once at startup
UI::Icon(S("airplane_icon"), AppIcons::Fluent::Airplane);
```

Icon constants stay `constexpr`, so call sites read the same as semantic ones, and every
icon-bearing option takes an `Icons::Icon` so the two are interchangeable. For a set backed
differently per platform, register a `CatalogResolveFn` instead of a family name and keep the
choice in one function.

Generated icon data comes from `tools/icon_catalog.txt`. Run
`pwsh -File tools/gen_icon_catalog.ps1` after editing it; `-FontPath` also checks the font cmap,
and `-EmitMacOS` validates that every semantic icon has an explicit SF Symbols mapping or
`sf=none`. Generated files are checked in, so normal builds never download icon metadata.

`Input::Key` is either a Unicode scalar from the active keyboard layout or a portable
`Input::KeyCode`. Key events preserve Press, Repeat and Release, carry raw modifier state plus the
modifiers already consumed by layout or text interpretation, and keep their key-down identity
through release even if the layout changes. `Input` also owns pointer-button state, pointer
position, scroll units and focus-loss reset. Committed Unicode text is a separate stream; LoopUI
currently has no IME or preedit composition support.

`Input::IsTextKey` reports whether a key-down produced a character with no modifiers beyond Shift.
That is the whole of the platform layer's opinion about meaning: it states what the device
produced, and the action catalog decides what it *means*, once, where focus is known. The platform
thread stores the classification on queued key events, and a focused editor consumes text by it
rather than re-deriving typing rules from modifiers.

`Input::Modifier` is the single modifier vocabulary. Raw event masks contain physical
Shift/Control/Alt/Super state; consumed-modifier masks mark which of those were already used to
produce the key. Stored `Input::KeyChord` bindings use the same flags and replace the platform
accelerator with `Primary`. `Input::GetPrimaryModifier` and `Input::GetMultiSelectModifier` name
the two conventions that vary by platform. An event's or a result's `Modifiers` never holds
`Primary`, so `Modifiers & Input::Modifier::Primary` is always false: test Ctrl/Cmd with
`Input::HasPrimaryModifier(modifiers)`, as `Input::HasMultiSelectModifier` tests for a multi-select
click.

The backend also states the platform's text-editing key conventions as a flat table keyed by
action id, which `UI::Input` registers as ordinary locked catalog actions. The backend says what
the OS convention is; what a binding means — the navigation delta, the edit operation, the routing
scope — belongs to the catalog and is declared there. Focused widgets consume the resulting
semantics without knowing whether Windows or macOS produced them.

## Themes

LoopUI ships two themes, `Dark` and `Light`, and colours both with one accent: `Neutral`, `Blue`,
`Violet`, `Green`, `Amber`, `Orange` (the default), `Coral` or `Rose`. `UI::Settings::SetAccent`
applies and saves it. Each accent is tuned per palette, so the text on an accent fill keeps 4.5:1
contrast in both. `UI::Settings::SetCustomAccent` takes any other colour, untuned, until a preset
is chosen again. `UI::Settings` is the only way to change the theme or accent: it applies the
choice and saves it.

A theme is a set of roles rather than colours: a component asks for `ColorToken::Surface` or
`TextSecondary`, never a literal, so every theme and accent reaches it. The roles, the radii, the
elevations and the rules for spending them are in the [design language](design.md).

Apps can replace the standard Dark and Light themes during `App::Configure`. The `System`
selection resolves to these overrides based on the OS app-theme setting, and the persisted IDs
remain `Dark` and `Light`. An app theme, override or additional, is used as authored unless it
sets `Definition::FollowsAccent`: then the user's accent replaces its `Accent`, `AccentSubtle`,
`AccentForeground` and `FocusRing`, for a theme that tunes its frost, shadows or radii but leaves
its colours to the user. The built-in themes always follow the accent, but `GetBuiltInDark()` and
`GetBuiltInLight()` return `FollowsAccent = false`, so a copy keeps the accent it is given.
`UI::Settings::IsAccentApplied` says whether the active theme follows the accent, so an accent
picker can disable itself when choosing one would change nothing.

```cpp
const UI::Theme::Definition& AppDarkTheme()
{
    static const UI::Theme::Definition theme = [] {
        UI::Theme::Definition result = UI::Theme::GetBuiltInDark();
        result.Colors[(u8)UI::Theme::ColorToken::Accent] = Color{0xe94560};
        return result;
    }();
    return theme;
}

void App::Configure(Runtime::Config& config)
{
    config.AppName = S("MyApp");
    config.Themes.DarkOverride = &AppDarkTheme();
}
```

Additional compile-time themes use an app-owned `UI::Theme::App` array:

```cpp
static const UI::Theme::App appThemes[] = {
    { S("HighContrast"), &HighContrastTheme() },
};
config.Themes.AdditionalThemes = appThemes;
config.Themes.AdditionalThemeCount = _countof(appThemes);
```

A theme owns colours, typography (a UI and a monospace family), corner radii, the shadow of each
`Elevation` and the frost material. It does **not** own layout metrics: control padding, gaps and
heights are framework-wide constants, identical under every theme, so switching themes cannot
change how tall a button is. The control radius describes a Medium control and is rescaled per
component size before it reaches one. See [Control metrics](#control-metrics).

`ColorToken::Hover`, `Pressed` and `Selection` are overlays composited over whatever the element
already paints, so they are authored as 8-bit alpha rather than opaque colours. Over an element
flagged `Selected()` the hover overlay is drawn at half strength, because a full one on top of a
`Selection` fill compounds the two into a state heavier than either alone.

An element's `State` says how far it is into each look as it eases: `HotT` for hover, `ActiveT`
for press and `FocusT` for keyboard focus. Hover and press are exclusive, so a press takes `HotT`
down as `ActiveT` comes up. A look the two share — an icon a row reveals, a handle that thickens
under the pointer — reads `State.EngagedT()`, which holds through a press and release where the
larger of `HotT` and `ActiveT` would dip to about a half. The built-in components draw every
shared look this way.

Theme IDs are persisted in `config.json`, so keep them stable across releases. `System` is
reserved, additional IDs must be unique, and every theme declares
`UI::Theme::Definition::Appearance` so the window's title bar and border match it. A theme needs
a display `Name` and a non-zero `FontSize`; one without is logged and skipped (an override falls
back to the built-in). Start from `GetBuiltInDark()` or `GetBuiltInLight()` rather than an empty
`Definition`, whose colours are all transparent.
Registrations are copied into the permanent arena at startup; static theme data is the simplest
lifetime model.

`UI::Settings` persists every appearance preference on write —
`GetThemeOptionCount` / `GetThemeOptionId` / `GetThemeOptionLabel` /
`GetSelectedThemeOptionIndex` build a picker, and `SetThemeId` applies and saves a selection.
`SetThemeMode` is shorthand for the `System`, `Dark` and `Light` IDs, and `IsEffectiveThemeDark`
says which appearance the selection resolved to. `SetTypography(fontFamily, fontSize)` replaces
every theme's UI family and base font size, which `Em` and `Sp` scale from, so it scales the whole
UI; an empty family or a size of 0 keeps the theme's own, and `GetFontFamilyOverride` and
`GetFontSizeOverride` read the choice back.

## Motion

Every animation names its duration from `UI::Motion` rather than spelling one, so the toolkit moves
at a few shared speeds: `Hover` (100 ms), `State` (120), `Enter` (120), `Dialog` (140), `Exit`
(100) and `Expand` (120, theme crossfades included). Floating layers grow in from
`Motion::EnterScale`. `Animate` measures each transition from the frame time, so a value whose
component goes unbuilt or undrawn for a while lands where it would have been, and a target that
changes every frame is chased rather than restarted.

`UI::Settings::SetMotionPreference` picks `System` (the default), `Full` or `Reduced`; `System`
follows the platform's reduce-motion setting, which the window host reports as
`Environment.ReducedMotion` (Windows: *Show animations in Windows*; macOS: *Reduce motion*). While
motion is reduced, `Animate` lands on its target at once, and so do hover and press fades, smooth
scrolling and layout transitions; a spinner holds still. An offscreen host takes the platform's answer from
`HostDesc.ReducedMotion`.

## Frosted layers

Windows are opaque: the frame clears to `ColorToken::Background`. Floating layers — flyouts,
menus, the command palette and modals — mark their surface `Frost()`. By default that draws their
background colour like any solid element; `UI::Settings::SetFrostedLayers(true)` (persisted as
`frostedLayers`) draws the theme's `FrostMaterial` instead, a blur of what lies beneath tinted with
the theme. The built-in themes use WinUI's `AcrylicInAppFillColorDefaultBrush`: a light tint
(`TintOpacity`) over the tint's lightness (`LuminosityOpacity`, 0.96 dark and 0.85 light), so what
lies beneath shows through as colour rather than contrast, and a 30 DIP blur (`BlurSigma`). A fill
on a frosted surface is capped at `Theme::MaxOverlayOpacity` so the frost shows through it.
