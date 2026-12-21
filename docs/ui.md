# Building UI

How a frame's UI is built: the components, how elements keep their identity and state between
frames, and how they are sized and laid out.

## Components

Use `Build` for a namespaced component's default presentation, or `Begin` / `End` to
supply children where supported. Some components offer only one form. Controls and composites use namespaces
(`UI::Button::Begin`); primitives stay flat (`UI::BeginContainer`). See the
[composition contract](composition.md) for the scope conventions.

```cpp
// One-shot: the common case.
UI::TextInput::Result r = UI::TextInput::Build(S("search"), input);

// Scoped pair: the caller owns what goes inside.
UI::ListView::RowInfo rows[] = {
    { .Key = note.Id, .Height = rowHeight },
};
UI::ListView::Begin(S("notes"), list,
    { .Rows = {
        .Rows = rows,
        .Count = 1,
    } });
{
    UI::ListView::BeginRow(list, 0);
    // row content
    UI::ListView::EndRow(list);
}
UI::ListView::End(list);
```

`ListView::End` reports a clicked selectable row or a submitted cursor in `ActivatedIndex`
(`-1` if neither). `FilterableListView` and `CommandPalette` forward that index. `TreeView::End`
reports the corresponding `ActivatedRow` (`NodeID == 0` if none). Handle the row once, either
through the collection result or through `EndRow` for pointer-only interactions.

Nested scopes name the region they open, such as `BeginRow` / `EndRow` above.
Always call the matching `End` in reverse order. Guard **children**, not `End`, with
`AcceptsContent(state)`. This asks whether the current scope accepts children this frame,
not whether a popup is logically open. See the [modal example](composition.md#scope-lifecycle).

Namespaced components use these types and functions as needed:

- **`Options`**, deriving `OptionsBase<Options, OptionCap::...>` with the builder groups it honours. Never raw
  `ElementOptions` in a component's own signature. See [Options](#options-do-something).
- **`Result`**, deriving `ElementResult`, returned by `Build` and `End` — even with no extra
  fields, so `result.Activated()` and `result.Box` are always reachable. Use
  `UI::MakeResult<Result>(UI::EndContainer())` to check the root type and preserve its input.
- **`Params`**, a plain struct, when the component needs per-frame data rather than styling.
- **`MakeState`** and **`ReleaseState`**. Every stateful UI component exposes an opaque
  `struct State;`, an arena-free `MakeState(...)`, and a matching `ReleaseState(State*)`.
  Calling `ReleaseState` during `App::Build()` or `App::End()` on the same frame the component was
  built is safe: frame-bound resources are retired after layout, rendering, and frame capture finish.
  Every `MakeState(...)` must be paired with `ReleaseState(...)` before shutdown; unreleased states
  fail loudly at UI context destruction and process shutdown.

Adjacent-icon slots are named **leading** and **trailing** everywhere, never prefix/suffix.

For exact `#include` paths, option builders, state methods, and result fields of every component,
run `loopui docs api <Component> --raw` (included in packaged SDKs, or generated locally via
`loopui_arch`). A few shared interaction conventions apply across component families:

- **Pickers** (`DatePicker`, `TimePicker`, `ColorPicker`, `ComboBox`) report live edits in
  `Result::Changed` as the user interacts, commit and close the flyout with `Result::Committed`,
  and revert on Escape. Delete/Backspace clears a focused date or time picker unless `Required()`.
- **Overlays** (`Modal`, `Sheet`, `Popover`, `Toast`, `Tooltip`): build top-level floating overlays
  after the page content they float over. Flyouts (`ComboBox`, `Popover`, `DropdownMenu`) opened
  from inside a `Modal` or `Sheet` must call `Begin`/`End` inside that modal/sheet scope
  so they inherit `Layer::Modal` instead of sitting behind it. `Modal` and `Sheet` trap keyboard
  focus and return it on close; `Toast` and `Tooltip` timers do not block `loopui wait` (step them
  with `wait --frames`). Custom floating overlays can embed `UI::Overlay::State` and use
  `UI::Overlay::ResolvePlacement`, `UI::Overlay::StepPresence`, and `UI::Overlay::ApplyPresence`
  for anchored placement and enter/exit presence animation.
- **Virtualized collections** (`ListView`, `TreeView`, `TableView`) build only rows in
  `FirstVisibleRow(state)..LastVisibleRow(state)`; the caller owns sorting and reordering and
  applies changes reported by `SortChanged` / `BarResult`.
  For tiles, use [GridView](#virtualized-grids).

### Virtualized grids

To migrate from `BeginGrid` / `EndGrid` and `UI::GridOptions`, use a `Row().FlexWrap()` container
for static layouts. For collections, create `grid` once with
`UI::GridView::MakeState()` and release it with `UI::GridView::ReleaseState(grid)`.
Give it a bounded viewport and fixed `ItemHeight`. Build each index in the requested range
once, in order, including the small overscan beyond the viewport.

```cpp
UI::GridView::Begin(S("files"), grid,
    { .Items = fileItems, .ItemCount = count, .ItemsRevision = revision,
      .Columns = 4, .MinItemWidth = UI::Sp(120), .ItemHeight = UI::Sp(80), .Gap = UI::Sp(6) },
    UI::GridView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(320))));
for (i64 i = UI::GridView::FirstVisibleItem(grid); i < UI::GridView::LastVisibleItem(grid); ++i)
    UI::GridView::BuildItem(grid, i, files[i].Name);
const auto result = UI::GridView::End(grid);
if (result.ActivatedIndex >= 0) Open(files[result.ActivatedIndex]);
```

- **Sizing:** `Columns` fixes the count or caps it when using `MinItemWidth` (fill available
  width) or `ItemWidth` (fixed tiles). A partial last row keeps the same widths. Use `.Bare()`
  to omit the enclosing panel and its automatic inset without changing the tiles.
- **Identity:** Omit `Items` for `index + 1` keys or supply `ItemInfo` with unique nonzero keys.
  Keep the array stable and bump `ItemsRevision` when keys, order or selectability change;
  zero rechecks every build. `Selectable = false` skips an item. Automation IDs are `__item:<key>`.
- **Navigation:** `RequestFocus(grid)` focuses the grid. Arrows, Home/End and Page Up/Down move
  the cursor; click, Enter or Space activates. `CursorIndex` and `ActivatedIndex` are zero-based
  (`-1` for none). `RevealKey(grid, key)` scrolls to and selects a key; pass `false` as the
  third argument to move the cursor without changing selection.
- **Selection:** `MultiSelect` enables range, toggle and drag selection. For custom tiles use
  `BeginItem` / `EndItem` instead of `BuildItem`, `IsSelected(grid, key)` for the tile and
  `SelectionCount(grid)` for the total. See the [Controls example](../tests/controls/src/collections_page.cpp).

### Building a custom component

Include `loopui/loopui.h`, or `loopui/ui/components/component.h` plus the headers for the
primitives and controls you use. `UI::` provides sizing and typed results. `UI::Chrome`
provides the same surface defaults, colours and nested geometry used by built-in components.

For an individual control, start with `UI::Chrome::Control`. Add only the layout and
interaction specific to the component, then merge the caller's options:

```cpp
UI::ElementOptions ItemOptions(const UI::ElementOptionsData& options)
{
    auto defaults = UI::Chrome::Control(options._Size, options.Layout)
        .Row().Width(UI::SizeFit()).AlignItems(UI::AlignItems::Center)
        .Clickable().Hoverable().KeyboardFocusable();
    return options.WithDefaults(defaults);
}
```

`Control()` inherits the current size. Pass `options.Layout` when accepting overrides so
the default minimum height respects explicit heights and borders. For an input, use
`UI::Chrome::FieldFrame(options._Size, style, status, options.Layout)` instead. Both leave
the width and content up to you. See [component defaults](styling.md#component-defaults).

Start with the surface, apply caller overrides, **then** derive the child geometry. For
example, this panel lets the caller supply rows with the same inset as a picker:

```cpp
namespace Choices
{
    struct Options : UI::OptionsBase<Options, UI::OptionCap::Control> {};
    struct Result : UI::ElementResult
    {
        static constexpr const SChar* TypeName = S("choices");
    };

    UI::Element& Begin(const SChar* id, const Options& options = {})
    {
        auto panel = options.WithDefaults(UI::Chrome::Panel(options._Size).Column().Gap(0));
        const auto region = UI::Chrome::InsetRegion(panel);
        return UI::BeginContainer<Result>(id, panel.Padding(region.Insets));
    }

    Result End() { return UI::MakeResult<Result>(UI::EndContainer()); }
}
```

For compact or mixed-height rows, use `auto region = UI::Chrome::InsetRegion(panel)` and
call `region.FitRows(shortestRowHeight)` before applying `region.Insets`. Use `region.RowRadius(height)`
for each highlight and `UI::Chrome::RowPadding(radius, height)` for its contents. `InsetRegion` honours explicit
padding (including zero), borders and pixel bounds. For a popup, pass the available outer
width and height and, if known, the unpadded content height. See `RoundnessPresets` in
[Gallery's Theme Studio](../harness/cli/gallery/overview.cpp) for a complete interactive example.

### Collection styling

Lists, trees, tables, tile grids, menus and picker flyouts share the [panel radius](styling.md) at
the same component size. Inset highlights follow the enclosing corners minus the border
and padding, up to half the row height. Lists use the shortest row to keep a consistent inset
while scrolling. Explicit `.Padding(...)` replaces the inset, even at zero.
On tables and multi-column trees, `.Padding(...)` moves headers and rows together. `.Bare()` omits the default
collection surface and inset.
Row content gets extra horizontal padding as the highlight rounds. In multi-column rows, the first
and last visible columns share corner clearance between header and body cells. Horizontal
header and row padding overrides the corresponding edge cell's inset without moving the
columns. Explicit cell padding takes precedence.

Keep data in `Params`. For row-based views, use `.Divider(thickness, color)`, `.AlternatingRows()` and
`.Row({ .BorderRadius = UI::BorderRadius(4) })` on `Options`; `BeginRow` overrides win.
`TableView` and `TreeView` also take `.Header(...)`, `.DividerSpacing(...)` and `.ColumnDivider(...)`.
Pass the same options to `FilterableListView::ComputeHeight(options, rows)` and `Begin`.
Set the size of a `CommandPalette` with `.Width(...)` and `.MaxHeight(...)`.

### Options do something

An option a component offers has something to act on. One it has no use for is not offered, so
calling it is a compile error rather than a call that is accepted and ignored: `.Bold()` on a
container, `.Gap()` on a slider and `.AlignSelf()` on a dialog do not compile. Custom app
components can derive their own `Options` from `UI::OptionsBase<Options, OptionCap::...>`, merge
caller options over defaults with `options.WithDefaults(defaults)`, and use `UI::Chrome::Control`
for standard geometry. For custom drawing or measurements, use `UI::GetControlMetrics(size)`. To share a
styling helper across distinct `OptionsBase` types without weakening `OptionCap` checks, parameterize
the helper on the option type (`template <typename Opts> Opts& ApplyPill(Opts& opts)`).

The builders come in groups (`loopui/ui/ui.h`), and what a component is decides which it takes:

| Group | Builders | Taken by |
|---|---|---|
| Box | `Width`, `Height`, `MinWidth`, `MinHeight`, `MaxWidth`, `MaxHeight`, `Opacity`, `Disabled` | Components with their own box. `ListPopupOptions` takes its dimensions from the trigger, rows and viewport. |
| Place | `Margin`, `FlexGrow`, `FlexShrink`, `AlignSelf`, `Position`, `Inset`, `Layer` | A component the caller places in a parent: all but those that float over the window (dialogs, sheets, popovers, menus, toasts, tooltips, the app bar) or are a row of another (accordion and menu items). |
| Surface | `Padding`, `Border`, `BorderColor`, `BackgroundColor`, `Material`, `BorderRadius`, `ClipChildren`, `BoxShadow`, `BackdropShader`, `RenderBackground`, `RenderForeground` | Nearly every component, text and icons included: each draws over its own box. A divider is a stroke and takes none. |
| Flow | Direction (`FlexDirection`, `Row`, `Column`) and Arrange (`Gap`, `RowGap`, `ColumnGap`, `JustifyContent`, `AlignItems`, `AlignContent`, `Overflow`, `FlexWrap`, `Reverse`, `HideScrollbar`, `ScrollChaining`) | A component the caller builds children into: containers, cards, toolbars, `Button::Begin`, popovers, sheets. One that lays out its own parts takes Direction alone when it can run either way, as a split view and a divider do. |
| Text | Glyph (`FontColor`, `FontSize`), Face (`FontFamily`, `FontWeight`, `Bold`, `Italic`, `FontStyle`, `LetterSpacing`, `FontFeatures`, `TabularNums`, `OldstyleNums`, `SmallCaps`, `Ligatures`, `DiscretionaryLigatures`, `SlashedZero`, `TabWidth`, `Underline`, `DoubleUnderline`, `WavyUnderline`, `DashedUnderline`, `Strikethrough`, `TextDecorations`, `DecorationColor`, `DecorationThickness`) and Paragraph (`TextOverflow`, `TextAlign`, `TextWrap`, `MaxLines`, `LineHeight`, `LineHeightPixels`) | A component with exactly one text, whose label they style: `Text`, buttons, checkboxes, toggles, chips, badges, links, radio groups, segmented buttons, breadcrumbs, status bar items, menu items. `FontFamily` takes a [family handle](styling.md#font-families) such as `Font::Monospace` or a fallback chain created with `Font::FamilyOf`. Single-line fields take Glyph and Face. `TextEditor` takes Glyph, Face, and `LineHeight`. `Text` and `RichText` also take `.Selectable()`. Icons and avatars take Glyph. A component with several texts takes options for each by name (below). |
| Interaction | `Hoverable`, `Clickable`, `Draggable`, `Droppable`, `KeyboardFocusable`, `KeyboardActivatable`, `SkipTabOrder`, the keyboard navigation roots and capture, `Selected`, the overlay suppressors, `SetCursor` | Components whose reach the caller may change. A control honours an explicit `Clickable(false)` or `Hoverable(false)`. |
| Size | `Size`, `Small`, `Large` | Components whose metrics follow the component size, or which pass it to what is built inside. |

`UI::ElementOptions`, which `BeginContainer` takes, has every group but Text, and the text style a
container passes down: `FontColor`, `FontSize`, `FontFamily`, `FontWeight`, `Bold`, `Italic`,
`LetterSpacing`, `FontFeatures` (and its shorthands), `TabWidth`, `LineHeight`, `TextAlign` and
`TextWrap`, the ones CSS inherits. The `UI::Text` and `UI::Icon` inside take them, each over
what a further container set, unless they set their own. A component's own text, such as a button's
label, keeps its styling, as a browser's form controls do: ids starting `__` are a component's
parts, and reserved for them. Cards and grids pass the style on to what is built in them too.
`UI::Text` takes `UI::TextOptions` and `UI::Icon` takes `UI::IconOptions`:

```cpp
UI::BeginContainer(S("row"), UI::ElementOptions{}.Row().Gap(8));
UI::Text(S("name"), name, UI::TextOptions{}.Bold().TextOverflow(Renderer::TextOverflow::Ellipsis));
UI::Icon(S("state"), UI::IconId::Checkmark, UI::IconOptions{}.FontColor(color));
UI::EndContainer();
```

A component with one text forwards its Text options to it, so `UI::Button::Options{}.Bold()` makes
the label bold. Those that also take `.Label(UI::TextOptions)` (buttons, checkboxes and toggles)
apply it over their own, and it can size the label as well. A component with several texts takes
no Text options of its own, which could only style them all alike, but takes `UI::TextOptions`
for each text by name, over the component's own styling of it:

```cpp
UI::Alert::Build(S("saved"), title, message, UI::Alert::Options{}.Success().Message(UI::TextOptions{}.Italic()));
UI::Card::BuildHeader(S("head"), name, path, UI::Card::HeaderOptions{}.Subtitle(UI::TextOptions{}.FontFamily(Font::Monospace)));
```

An alert takes `.Title` and `.Message`, an empty state `.Title` and `.Description`, and a card
header `.Title` and `.Subtitle`. `Modal::Build`'s message wraps to the dialog's width, and takes
its `TextOptions` with the text: `.Message(path, UI::TextOptions{}.TextWrap(UI::TextWrap::NoWrap)
.TextOverflow(Renderer::TextOverflow::Ellipsis))` keeps a path on one line. Weight and italic are
independent, so `.Italic()` on an alert's title makes it bold italic while `.FontWeight(...)` or
`.Bold(false)` replaces its weight. A text given an
`AlignSelf` and no `Width` takes its own width rather than the component's, so that it has room
to move in, and still wraps within the component. In a component given a `Height`, a text's
`FlexGrow` takes the room its content leaves.

`tests/options_tests.cpp` holds every component to this. It builds each one plainly and then
with each option it offers, at two values, and fails for any option that changes neither the
frame's geometry, behaviour or data, nor a pixel. The few options that do nothing by a
component's design are listed there, each with its reason, and one that starts to do something
has to leave the list. **A new component goes into that file**, and takes only the groups it
passes with.

### Every Begin needs its End

A scope that is opened must be closed in the same `App::Build`, by the End that belongs to it.
The framework [fails](architecture.md#failing) in the frame an imbalance happens, with the ids
involved, instead of building a tree that is quietly nested wrong:

| Mistake | Fails with | Where |
|---|---|---|
| An End too many | `An End call has no matching Begin: no element is open.` | At the extra End, so the report's `at` is its line. |
| An End too few | `App::Build ended with 1 element still open: 'page'.` The elements are listed from the outermost in. | When `App::Build` returns, so there is no line: find the Begin of the innermost element named. |
| A component's End while another element is open | `Expected a 'listView' element, but 'actions' is a 'container'.` | At that End, when it reads its component's data. |
| A floating layer left open, or an element left open inside one | `... ended with a floating layer still open`, or `A floating layer ended with 1 element still open: ...` | At `EndFloatingLayer`, or when `App::Build` returns. |

With an End too few, the element named may not be the one whose End is missing: an End meant
for an outer element closes the innermost one open, so the name left over is the outer one's.
The missing End is somewhere inside the element named. An End that returns early, from a branch
taken only in some frames, is the usual cause.

## Custom item content

For a default tab bar, use `UI::Tabs::BuildBar(state, items, count, activeIndex)` inside
`Tabs::Begin` / `End`. To customise individual tabs, open the bar and emit each index
once in order. The model still supplies the label, stable ID, icon and behaviour flags.
For example, `tints` below is an application-owned array of `Color` values:

```cpp
UI::Tabs::BeginBar(state, items, count, activeIndex);
for (u32 i = 0; i < count; ++i)
{
    if (!items[i].Icon)
    {
        UI::Tabs::BuildItem(state, i);
        continue;
    }
    UI::Tabs::BeginItem(state, i);
    const auto& ctx = UI::Tabs::GetItemContext(state);
    UI::Icon(S("file"), items[i].Icon,
        UI::IconOptions{}.FontColor(tints[i]).FontSize(ctx.IconSize).FlexShrink(0));
    if (!ctx.IconOnly)
        UI::Text(S("name"), items[i].Label, UI::TextOptions{}.FontColor(ctx.TextColor));
    UI::Tabs::EndItem(state);
}
const auto bar = UI::Tabs::EndBar(state);
```

`GetItemContext` is valid only inside the item. `IconOnly` covers both collapsed rails
and compact pinned tabs. The bar still owns the close button, selection, drag and drop,
scrolling and transitions. Handle those results on `bar` as with `BuildBar`.

Use a unique, nonzero `StableID` per tab and keep it when reordering. Pinned tabs
with icons are compact in a horizontal strip; those without icons fit their labels.
Reorder stays within a contiguous group of pinned or unpinned tabs. `HitTestBar`
follows the visible tabs while they move. The strip reveals the active item on
selection or viewport resize, but otherwise leaves manual scrolling alone.

The active tab shares the page fill and subtle one-pixel outline. `ShowCoverStrip()` joins
it to the panel by default. Use `ShowCoverStrip(false)` for a fully outlined tab
with a 6 design-pixel gap before the page. In this mode, inactive hover and pressed
fills sit one pixel inside the hit area to match the selected tab's interior.
Both modes follow global roundness.
`BeginContent` background and border colours carry through to the selected tab
unless `Tab.ActiveBackgroundColor` or `Tab.ActiveBorderColor` overrides them.

`ShowNewTabButton()` adds a fixed button outside the scrolling list. Handle
`bar.NewTabClicked` even when the list is empty. `ShowNewTabDivider(false)` hides
the divider between the + button and an inactive tab. `ShowInactiveTabDividers(false)`
hides only the lines between adjacent inactive horizontal tabs. Both settings
default to `true`.

Horizontal strips with a + button fade the scrolling tabs over 16 design pixels
at each edge with hidden content. The fade narrows as you reach the end of the
list. `Bar.OverflowFadeWidth` sets the width in logical pixels, including on
strips without a + button. Set it to `0` for a hard clip. The fixed button and
hit targets are unaffected.

In horizontal strips, tabs and the square + button share a height and leave space between targets
and above the page (4 design pixels at medium size). Only the active folder
joins the page. `Bar.Gap` overrides the spacing between targets.

Dragged tabs use a softer version of the theme's raised shadow. `ShowDragShadow(false)`
removes it during lift, drag and settling without affecting reordering or the tear-out fade.
Turning off shadows globally takes precedence.

Horizontal tabs open and close in place, moving their neighbours and the + button
with them. Remove a closed item from the model immediately. Its exit uses the model
label and any leading catalog icon, not the custom item scope or its input targets.
Selection changes blend the label and icon colours supplied by `GetItemContext`.

`BeginContent` switches pages immediately by default (`PageTransition::None`).
To animate the incoming page, set `Content.Transition` before `Tabs::Begin`:

```cpp
UI::Tabs::Options options = {};
options.Content.Transition = UI::Tabs::PageTransition::Fade;
options.Content.DurationMs = 150; // Optional override in milliseconds.
```

`Fade` stays still and fades from 60% to 100% opacity over 100 ms. `SlideFade`
slides along the strip axis and fades from 70% to 100% over 120 ms. Build only
the active page. Switching again uses the remaining fade; closing the active tab
never slides its replacement. A zero duration skips the page animation without
affecting the strip.

Dragged tabs lift with a shadow and track the pointer directly. On drop, the tab
settles from its release point into the new slot. When you click a close button
in a compressed horizontal strip, the next closable neighbour takes its place
without widening. Moving the pointer off the bar lets the tabs expand again.
Keyboard and middle-click closes use normal reflow.

Collapsed rails expand after 200 ms of hover and wait 300 ms before folding back.
Labels fade as the rail changes width. `AnimateTransitions(false)` skips strip,
selection, page and rail transitions. Reduced motion also skips icon press scaling.

`Tabs::Options{}.Disabled()` disables both the bar and the page. `Clickable(false)`
and `Hoverable(false)` apply to the tabs and bar buttons without disabling page
controls. Surface options such as `Opacity` apply to the whole component.

`BuildBar`, `BeginBar` and `BeginContent` can sit inside layout containers. For
example, put the bar and application controls in a row, then close the row before
opening a full-width page. Use the state of the nearest enclosing `Tabs::Begin`
and close each region before opening the next. For [keyboard shortcuts](input.md), let
the bar consume actions rather than calling `ConsumeHotkeys` before building it.

SegmentedButton, RadioGroup, Stepper and Breadcrumb have the same shape without a state
parameter. Pass the same arguments to `Begin` as to `Build` (`BeginMulti` for multi-select
segments). Mix `BuildItem(i)` with `BeginItem(i)` / `EndItem()`, then read the group result
from `End()`. Keep the model and selection arrays valid until `End()`.

```cpp
UI::SegmentedButton::Begin(S("modes"), modes, 2, selected);
UI::SegmentedButton::BuildItem(0);
UI::SegmentedButton::BeginItem(1);
UI::Icon(S("preview"), UI::IconId::Search);
UI::Text(S("name"), modes[1].Label);
UI::SegmentedButton::EndItem();
const auto modesResult = UI::SegmentedButton::End();
```

- For Breadcrumb, loop over `VisibleItemCount()` and pass `VisibleItemIndex(i)` to `BeginItem`
  or `BuildItem`. Hidden crumbs are skipped; the control inserts separators and overflow.
- RadioGroup retains its indicator and keyboard navigation. Stepper retains the native
  step indicator and connectors. Supply the label area, including any description.

## Custom content

These controls keep their behaviour while the application supplies the content between
`Begin` and `End`. `Build` uses the same scope for the default content.

| Component | Scope | Control keeps |
|---|---|---|
| Checkbox, Toggle | `Begin(id, value, options)` / `End()`: the label | Indicator or track, click and keyboard toggle |
| Chip | `Begin` / `End`: the content | Selection, remove button, Delete key |
| Badge | `Begin` / `End`: the content (check `AcceptsContent()`; dots have none) | Variant fill, border and text colour |
| Link | `Begin` / `End`: the clickable content | Activation, hover underline, focus |
| StatusBar | `BeginItem` / `EndItem` inside the bar | Hover, click and focus |
| Alert, Banner | `Begin` / `End`; `BeginBody` / `EndBody` for the text column, then any actions | Status icon, action and dismiss buttons |
| EmptyState | `Begin` / `End`: illustration, text and actions | Centred layout |
| FileDropZone | `Begin` / `End`: the surface content | Drop filtering and feedback, browse button |
| Tooltip | `Begin(id, anchor, options)`, content inside `if (AcceptsContent())`, `End()` | Delay, placement, dismissal and fade |
| FormField | `Begin` / `End`: the control; optionally `BeginMessage` / `EndMessage` after it | Label, layout, required marker, status icon |

Content inherits the control's font size and colour, so plain `UI::Text` and `UI::Icon`
match the default. Pass explicit options to tint individual parts.

```cpp
UI::Checkbox::Begin(S("sync"), sync);
UI::Icon(S("cloud"), UI::IconId::Cloud, UI::IconOptions{}.FontColor(accent));
UI::Text(S("label"), label);
if (UI::Checkbox::End().Toggled) sync = !sync;

UI::Tooltip::Begin(S("tip"), anchor);
if (UI::Tooltip::AcceptsContent()) UI::RichText(S("body"), help);
UI::Tooltip::End();
```

### Fields and pickers

Field and picker scopes are split into a trigger and a popup, so each can be replaced alone.
`Build` (or `BuildTrigger`) composes the defaults.

| Component | Scope | Control keeps |
|---|---|---|
| TextInput, NumberField | Inside `Begin` / `End`: optional `BeginLeading` / `EndLeading`, then `BeginTrailing` / `EndTrailing` | Editing, prefix and suffix, clear and reveal buttons, steppers |
| TagInput | Inside `Begin` / `End`: every tag once, in order, with `BuildItem` or `BeginItem` / `EndItem` | Remove button, Delete key, typing; removals apply at `End` |
| ComboBox | `BeginTrigger` / `EndTrigger`: the trigger content | Open, clear button, chevron |
| MultiSelect | `BeginTrigger` / `EndTrigger`; selected chips with `BuildSelectedItem` or `BeginSelectedItem` / `EndSelectedItem`. Popup: `Begin`, rows `FirstVisibleRow`..`LastVisibleRow` inside `AcceptsContent`, `End` | Chip removal, clear, search, select all, check indicator |
| TreeSelect | `BeginTrigger` / `EndTrigger` (`SelectedLabel` gives the default text). Popup as MultiSelect; `Row(state, row)` reports the node | Indent, disclosure, search, selection |

Popup rows are filtered rows: map them back with `ItemIndex` (MultiSelect, ComboBox) or
`Row(state, row).NodeIndex` (TreeSelect). Build the popup in the same frame as its trigger.
Pass `UI::ListPopupOptions` for search, anchor, row limit and flyout styling to `Begin` or
last in `MultiSelect::Build` and `TreeSelect::Build`. `.MaxRows(count)` takes a positive
whole number (default 8). The viewport can further limit the visible rows.
`MultiSelect::Params::ShowSelectAll` adds bulk actions.

```cpp
UI::MultiSelect::BuildTrigger(S("targets"), targets, params);
UI::MultiSelect::Begin(S("targets_flyout"), targets, UI::ListPopupOptions{}.Searchable().MaxRows(5));
if (UI::MultiSelect::AcceptsContent(targets))
{
    for (i64 row = UI::MultiSelect::FirstVisibleRow(targets); row < UI::MultiSelect::LastVisibleRow(targets); ++row)
    {
        UI::MultiSelect::BeginItem(targets, row);
        UI::Icon(S("icon"), IconFor(UI::MultiSelect::ItemIndex(targets, row)));
        UI::Text(S("label"), LabelFor(UI::MultiSelect::ItemIndex(targets, row)));
        UI::MultiSelect::EndItem(targets);
    }
}
UI::MultiSelect::End(targets);
```

## Scope migration

`Begin*` returns an element when one always exists, otherwise `void`. Read interaction
results from `End*`. The following patterns replace conditional and iterator-style calls:

| Component | How to build content |
|---|---|
| Modal, Sheet, Popover | `Begin`, guard the body and optional footer with `AcceptsContent`, then `End`. Close each footer with `EndFooter`. |
| CommandPalette | `Begin`, then use `List(state)` inside `if (AcceptsContent(state))`. Always call `End`. |
| FilterableListView | Between `BeginList` and `EndList`, use `List(state)` for rows. |
| MenuBar | Between `BeginMenu` and `EndMenu`, get the dropdown with `Menu(state)`. Check `DropdownMenu::AcceptsContent(menu)` before emitting custom items. |
| DropdownMenu | `BeginSubmenu` opens a scope; `EndSubmenu` returns the child menu result. |
| Accordion | `BeginItem(state, key)`, then `BuildHeader(state, title)` or `BeginHeader(state, options)` / `EndHeader(state)`. Guard only the body with `AcceptsContent(state)` and always call `EndItem`. |
| Toast | Loop from zero to `VisibleItemCount(state)` (exclusive), calling `BeginItem(state, i, &item)` / `EndItem(state)`. Unlike `Count`, this includes exiting notifications. |
| ListView, TreeView, TableView | Pass the explicit row to `BeginRow(state, row)` or `TableView::BeginRow(state, row, rowID)`. Pass the column to `BeginCell(state, col)`. `EndRow` and `EndCell` no longer advance a cursor. |
| GridView | Loop over `[FirstVisibleItem, LastVisibleItem)` using `BuildItem` or `BeginItem` / `EndItem`. |
| ComboBox | Pass the filtered **row** to `BeginItem` or `BuildItem`. Use `ItemIndex(state, row)` to look up the source data. |

`DropdownMenu` waits 75 ms before opening the first submenu at each level. Once a
panel is open, moving along the rows or menu bar switches immediately. Moving
diagonally toward the panel protects it for up to 250 ms, even if it opened to
the left or above its trigger. Clicks and keyboard navigation bypass the delay.

## Namespace migration

Keep the same headers, arguments and element IDs. For previously flat controls and Tooltip,
move the component name before `::` and use `Build`, `Begin` or `End`. Move related types
into that namespace too: `UI::SegmentedButtonItem` becomes `UI::SegmentedButton::Item`.
There are no compatibility aliases. These variants and helpers share their parent's namespace:

| Former name (under `UI::`) | Replacement (under `UI::`) |
|---|---|
| `IconButton`, `IconButtonResult`, `ButtonAffix` | `Button::BuildIcon`, `Button::IconResult`, `Button::Affix` |
| `IconButtonExtent`, `ResolveIconButtonPadding` | `Button::IconExtent`, `Button::ResolveIconPadding` |
| `Banner`, `BadgeCount`, `HotKeyBadge` | `Alert::BuildBanner`, `Badge::BuildCount`, `Badge::BuildHotKey` |
| `RangeSlider`, `SegmentedButtonMulti` | `Slider::BuildRange`, `SegmentedButton::BuildMulti` |
| `CardHeader`, `ToolbarSpacer`, `ToolbarSeparator` | `Card::BuildHeader`, `Toolbar::Spacer`, `Toolbar::Separator` |
| `StatusBarText`, `StatusBarItem` | `StatusBar::Text`, `StatusBar::BuildItem` |
| `CheckState`, `StepState`, `RadioItemResult` | `Checkbox::CheckState`, `Stepper::StepState`, `RadioGroup::ItemResult` |
| `AddAppBarControlArea`, `AddAppBarDragArea` | `AppBar::AddControlArea`, `AppBar::AddDragArea` |

## Element identity, state, and frame capture

Every component requires a nonempty element ID, including text, icons, images, and dividers.
IDs are scoped by parent: use `S("title")` in each row, but give sibling rows different model
keys. `UI::KeyedID(S("row"), modelKey)` generates a frame-local name; collections do this
automatically from row keys, so reordering or virtualizing rows does not rename them.

`ElementID` is an 8-byte strong handle wrapping the scoped numeric `Value` (`IsValid()`,
`explicit operator bool()`, `==`, `!=`); raw integers do not convert implicitly to `ElementID`.
The interned UTF-16 name lives on the live `Element` (`IDText`) and is queried safely via
`UI::GetElementIDText(ElementID)`, which returns `nullptr` for invalid or pruned elements.
An `ElementID` kept after its element is pruned still identifies it by `Value` without holding a
pointer into interned string storage; interned text that no live element uses is freed once it
builds up, so ids that come and go (keyed rows scrolling through a list) do not grow memory
without bound. There is no separate automation name or diagnostic-only ID table.

An element exposes:

- `Type` and `Data`: component identity and one persistent, typed payload.
- `Style`: paint, opacity, backdrop shader, cursor, and `UI::Layer`.
- `Behavior`: interaction capabilities, disabled/selected flags, and keyboard capture.
- `State`: current interaction state and framework bookkeeping.
- The existing layout, geometry, scroll, visual-parent, and logical-parent information.

`InheritedStyle` (with `PushInheritedStyle`, `PopInheritedStyle`, and `GetInheritedStyle`) is what a
container passes down: the component size, which reaches into components, and the text style,
which reaches `UI::Text` and `UI::Icon` but not a component's `__` parts. Cursor and layer are
element style, not inherited.

Each component result declares a `TypeName`. Inherit the empty `Data` and `CaptureData` from
`ElementResult` or supply a `Data` type and `static Json::Value CaptureData(const Data&, SArena*)`.
`ElementTypeOf<TResult>` supplies its
descriptor and payload lifecycle; no enum registry, RTTI, or application registration is needed.
`Data` must be trivially copyable, like LoopUI's other arena-owned records, and is initialized
from `Data{}` whenever a slot is acquired. A component owning additional resources can declare
`static void ReleaseData(Data&)`; it runs before replacement, recycling, or shutdown. C++
destructors are not used for payload cleanup.
Component authors construct the actual root with `MakeElement<TResult>` or
`BeginContainer<TResult>` before measurement or rendering, then refresh frame inputs while
preserving retained animation fields. `element.Is<TResult>()` checks identity and
`element.DataAs<TResult>()` provides checked const/mutable access. Returning a result does not
relabel an existing container or button as another component.

Payloads persist across consecutive builds of the same identity and type, and are released on
type changes, pruning, or shutdown. **Persistent storage does not extend the lifetime of borrowed
pointers.** Live payload access is UI-thread-only and current-frame-only; do not retain an
element pointer or read frame strings/caches after the frame closes. Large editor buffers and
application model state keep their existing owners.

Capture a completed frame from `App::End`:

```cpp
// snapshotArena is caller-owned and separate from UI::GetArena().
UI::FrameSnapshot snapshot = UI::CaptureFrame(&snapshotArena);
// snapshot.Root is an owned Json::Value tree; serialize or inspect it later.
```

Capture is synchronous on the UI thread, after layout/rendering and before `EndFrameData`
and the frame arena reset. All strings, arrays, and component values are copied into the
destination arena. The snapshot survives subsequent frames until that arena is reset.
Custom `CaptureData` implementations must also copy their output and exclude pointers/caches.
`CaptureData` writes **every field on every call**, with `null` where there is no value (no icon,
no date; `CaptureIcon` gives `null` for no icon), so that capturing `Data{}` lists every field the type has. `CaptureFrame` captures
`Data{}` once per type, drops the fields that equal it, and fails fast when a capture has a field
that `Data{}`'s lacks: a field written only some of the time.

Schema version 2 contains the frame number, logical viewport and scale, focus/hot/active IDs and
focus state, pointer routing, and a preorder `elements` array. 64-bit identities are strings to
avoid JSON number precision loss. **Fields holding their default value are omitted**: an element
field when it is false, 0, empty, `null` or an enum's first value (1 for opacity and transform
scales), and a `data` field when it equals the type's `Data{}` capture. The snapshot keeps both
sets of defaults (`ElementDefaults`, and `DataDefaults` by type name), and
`UI::FindProperty(snapshot, element, path)` reads a property back with its default filled in, or
reports that the type has no such path. Enums are camelCase names and colours are `#rrggbbaa`.
Each element has:

| Field | Contents |
|---|---|
| `id`, `elementId`, `type` | Local ID text, scoped identity, component type name. |
| `name` | Interactive (clickable or focusable) elements only: the element's own `label`, `title` or `text`, else the names of its descendants in order (a named descendant speaks for its subtree), else the first icon's name. |
| `parent`, `visualParent` | The logical parent; the visual parent only where it differs (floating layers). |
| `geometry` | Window-space `border` rect; `content` and `hit` only where they differ from it; the element's own `transform` when not identity. |
| `layout` | Layout inputs: `width`/`height` (`"fit"`, `"fill"`, `"N%"` or pixels), min/max sizes, `padding`, `margin`, `border` (a number, or `[top, right, bottom, left]`), `rowGap`, `columnGap`, `flexDirection` (`row`, `column`, `rowReverse`, `columnReverse`), alignment, `position`, `inset`, flex values, `flexWrap`. |
| `style` | `backgroundColor`, `borderColor`, `borderRadius`, `opacity`, `boxShadow`, `layer`, `cursor`, `backdropShader`. |
| `behavior` | True capability flags: `disabled`, `selected`, `clickable`, `hoverable`, `draggable`, `droppable`, `keyboardFocusable`, `keyboardActivatable`, `skipTabOrder`, `hideScrollbar`. `scrollChaining` defaults to `true` and is captured when `false`. |
| `state` | `hot`, `active`, `keyboardFocus` (`"hot"` or `"active"`), and `dropTarget` on the element a drag from another app would drop on ([Dropping from other apps](input.md#dropping-from-other-apps)). |
| `scroll` | Scroll containers only: `x`, `y`, `overflowWidth`, `overflowHeight`, and `targetX`/`targetY` while animating. |
| `diagnostics` | Layout findings: `zeroSize`, `clipped` or `partiallyClipped` where visibility is lost outside a scrollable ancestor's scroll axis (not repeated on descendants), `overflow` (in-flow children extend past a non-scrolling element's padding box), `truncated` (text cut off, or a button's label spilling past it). |
| `data` | The component payload, for example current text, checked value, icon name or text style. |

The [harness](harness.md) exposes this state through the `loopui` CLI.

## The box model

Layout is flexbox with CSS's names and defaults: [Coming from CSS](css.md) maps one to the other.

Sizes are **border-box**, matching `box-sizing: border-box` on the web:

```cpp
UI::ElementOptions{}
    .Width(UI::SizePixels(100))
    .Padding(UI::Padding(10))
    .Border(UI::Border(1))
// 100px wide, with 78px of content inside it. Not 122px.
```

`SizePixels` and `SizePercent` include padding and border; only margin sits outside. An element
never resolves smaller than its own padding and border, so a size below that floors its content
box at zero rather than clipping into the frame — again matching CSS.

`SizeFit` is content-driven and `SizeFill` takes what it is offered, so neither is affected. Min
and max bounds follow the same rule as sizes, and percentages resolve against the containing
block's content box on both axes.

This is the one box model in the framework; there is no per-element opt-out. Use
`UI::GetControlMetrics(size).Height` for standard row and tab heights. For a layout
constraint, `UI::ControlMinHeight(size, border)` returns a `Size` including the border.

The one exception is `LayoutMeasureFn`, the hook for content the engine cannot see (text, images).
It measures in content-box units, because it is describing content, not a box.

### Baseline alignment

`AlignItems::Baseline` and `AlignSelf::Baseline` align items on a shared text baseline rather than
on their box edges or centres.

The engine remains font-independent: content records a baseline with `SetContentBaseline`, and
layout resolves `LayoutGeometry::Baseline` from the node's margin-box top. `UI::Text` and
`UI::Icon` supply it from `InlineMetrics::Baseline`.

`BaselineAnchor::Top`, `Center` and `Bottom` describe how that baseline follows a box whose final
height differs from its measured height. Inline content uses `Center`, matching how it is drawn.

The line grows to `maxAscent + maxDescent` across its baseline-aligned items, which can make it
taller than any single item. Containers propagate the baseline painted by their first flex line
or first in-flow child; an empty box synthesises one at the bottom of its border box.

Baseline alignment only applies to horizontal containers. It falls back to `Start` for columns and
for `SizeFill` or `SizePercent` cross sizes. LoopUI centres a baseline-sharing group when its line
is taller, but individual item centres can still differ; fixed-height control rows use `Center`.

## Spinners

`UI::Spinner(S("busy"))` and loading buttons show a thin ring with a rounded accent
that turns once per second. Reduced motion holds the accent at the top. The track
defaults to the accent at 19% opacity. Pass `TrackColor(Color{})` to hide it.

```cpp
UI::Spinner(S("busy"), UI::SpinnerOptions{}.Diameter(24).Thickness(2).Period(1200).Sweep(0.25f));
```

`Period` is in milliseconds and `Sweep` is the fraction of a full turn. The renderer
draws the accent and track together in one quad, without tessellating a path.

## Scrollbars

Scrolling containers, `ListView`, `GridView`, `TreeView`, `TableView` and `TextEditor` all draw the same bar:
an overlay that floats over the content and takes no layout space. It is emitted as an absolutely
positioned child of the element that scrolls, exempted from that element's scroll transform, so it
pins to the viewport while the content moves underneath and needs no gutter, no sibling and no
wrapper element around the content.

Content therefore never shifts, because the bar's thickness is never part of the flow. The classic
behaviour that does shift — reserving a gutter once the content grows past the viewport — is
deliberately not offered: crossing that threshold reflows everything, and it is the problem
`scrollbar-gutter: stable` was added to the web to escape. Overlay is also what macOS and
Windows 11 both ship by default.

The bar stays visible for as long as there is something to scroll; only its thickness changes, from
a 3 design pixel rail at rest to the full 8 while the pointer is over the bar or while it is being
dragged. Scrolling on its own does not thicken it, and neither does a pointer that is over the
content but not over the bar. The element keeps full width in every state, so the hit target does
not change, and the expansion runs over `Motion::Hover`. A container that overflows both ways gets
a bar on each axis, `__scrollbar` down the right edge and `__hscrollbar` along the bottom, each
stopping short of the corner the other one occupies.

As in CSS, the bar sits against the padding box, just inside the border, so it runs over the
padding rather than beside it, and padding never moves it.

Inside a rounded parent the **track** stops short of the corners. A clipping element masks its
children to the curve it paints, so a track that ran corner to corner would have its ends carved
away by that mask. The track therefore stops where the parent's edge stops being straight, by the
parent's inner clip radius. Only the track
shrinks: the element stays full length, so a press anywhere along the edge still pages the view,
and paint, hit-testing and dragging all read the same rect.

`.HideScrollbar()` suppresses the built-in bar. That is the escape hatch for a surface that wants
to place and decorate its own — call `UI::Scrollbar(&element)` wherever you want it, passing the
scrolling element, and it will drive that element's scroll position from anywhere in the tree.

```cpp
Element& log = UI::BeginContainer(S("log"), UI::ElementOptions{}
    .Height(UI::SizeFill())
    .Overflow(UI::Overflow::Scroll)
    .HideScrollbar());
// ... content ...
UI::EndContainer();

UI::Scrollbar(&log);   // placed by the caller, decorated however the caller likes
```

Wheel events are unaffected: scroll routing only considers scrollable elements, and a scrollbar is
not one, so the wheel passes through it to the viewport underneath.

## Scrolling from code

`UI::ScrollTo(id, { x, y })` scrolls a container to an offset, clamped to its overflow, easing
there unless motion is reduced. `UI::ScrollIntoView(id)` scrolls every container that holds the
element, innermost first, by the least that brings it inside each one's content box; an element
larger than a container is aligned to its start. Pass `outermost` to stop at that container,
as a tab strip does to reveal its active tab without moving the page. It returns false when
a container has not been laid out yet, so call it again on a later frame.

Moving keyboard focus with Tab, Shift+Tab or the arrow keys calls `ScrollIntoView` on the newly
focused element, so focus never lands out of sight. Clicking does not scroll. Containers built
with `BeginContainer` follow it; `ListView`, `GridView`, `TreeView`, `TableView`, `TextInput` and `TextEditor`
own their scroll position and reveal their own rows and caret, so it leaves them alone.

Keys that nothing else used scroll too: Page Up and Page Down by most of a view, Space down by one,
Home and End to the ends, and the arrow keys by a wheel line. They move the nearest container
around the focused element, or, with nothing focused, the container under the pointer. A list or
editor that has focus takes these keys for itself first.

Wheel input and new gestures go to the deepest container under the pointer that can move
in that direction, then to an ancestor at either edge. Use `.Overflow(UI::Overflow::Auto).ScrollChaining(false)`
to keep scrolling inside a nested container on axes that overflow. Axes that fit still pass
input to the parent. Keyboard navigation and `ScrollIntoView` are unaffected.

A component that keeps its own scroll position (as lists and text fields do) reports its edges with
`UI::ReportScrollEnds(element, atTop, atBottom, atLeft, atRight)` each frame; one that does not is
treated as always able to scroll, so it keeps the wheel.

## Images

LoopUI decodes PNG, JPEG, BMP, TIFF, ICO and GIF through Windows Imaging Component or ImageIO.
GIF and TIFF use frame 0; ICO selects the largest valid frame. Images load from a file, an encoded
memory buffer, a packaged app resource, or explicit pixel data.

Handles own their source data, survive D3D device loss, and must be released once:

```cpp
#include "loopui/ui/components/primitives/image.h"

Image::Handle logo;

void App::Initialize(SArena*, SArena*, const SChar*)
{
    Image::LoadResult loaded = Image::LoadFromResource(S("logo.png"));
    if (loaded.Succeeded()) logo = loaded.Image;
}

void App::Build()
{
    UI::Image(S("logo"), logo, UI::ImageOptions{}
        .Width(UI::SizePixels(320))
        .Height(UI::SizePixels(180))
        .Fit(UI::ImageFit::Cover)
        .BorderRadius(UI::BorderRadius(8)));
}

void App::Shutdown() { Image::Release(&logo); }
```

`LoadFromFile`, `LoadFromMemory` and `LoadFromResource` are synchronous and thread-safe. For
large images, call them from `Tasks::Submit` and publish the handle in the completion callback; if
work is cancelled after decoding, release the unpublished handle from the worker. The framework
copies encoded data, normalizes pixels to premultiplied BGRA, applies EXIF orientation by default,
and uploads GPU textures lazily on the thread that draws frames.

For encoded images, `Image::LoadOptions::Decode` holds `ApplyOrientation`, `ManageColor`,
`MaxEncodedBytes` and `MaxDecodedBytes`. The same decode settings apply when restoring the
texture after device loss. Encoded images free their decoded pixels after upload.

`Image::GetInfo(handle)` returns a snapshot of `Width`, `Height`, `Status`, `Error` and `Platform`.
Use `info.Status == Image::Status::Ready` to check readiness. An invalid or released handle
returns `Status::Invalid` and zero dimensions. `Image::IsValid` checks only the handle's shape.

`Image::LoadFromPixels` and `Image::EncodePng` borrow an `Image::PixelView` for the duration of
the call. Its stride is in bytes, including row padding. The default format is premultiplied BGRA8.

```cpp
Image::PixelView input{ width, height, stride, bytes, Image::PixelFormat::RGBA8Straight };
auto loaded = Image::LoadFromPixels(input, { .GenerateMipmaps = false });
```

`Image::Pixels` is the writable result of decoding or reading a frame. Its data belongs to the
supplied arena and can be passed directly to either function before that arena is reset.

`Image::PixelOptions` controls `MaxDecodedBytes` and `DiscardPixels` for raw pixel loads.
Both load paths accept `GenerateMipmaps` (on by default). Zero byte limits use framework defaults.
`LoadFromPixels` keeps its CPU pixel copy unless `DiscardPixels` is set; with it set,
the copy is freed after upload, and after device loss the image becomes `Image::Status::Lost` and
draws nothing. Watch `Image::LostCount()` to detect lost images and reload them.

`UI::Image` supports `Fill`, `Contain`, `Cover`, `None` and `ScaleDown`, nine-way alignment,
source rectangles, tint, and linear or nearest-neighbour sampling.

In a custom render callback, pass `Renderer::ImageDrawOptions` to `Renderer::DrawImage`.
`Source` is a rectangle in image pixels, clipped to the image. Omit it to draw the whole image.
`Sampling` defaults to linear and `Tint` to opaque white.

```cpp
Renderer::DrawImage(logo, destination, {
    .Source = Rect32f{ 0, 0, 32, 32 },
    .Sampling = Image::Sampling::Nearest,
    .Tint = Color(255, 255, 255, 180),
});
Renderer::DrawImage(logo, destination, { .Repeat = Renderer::ImageTile{ 0, 0, 32, 32 } });
```

`Repeat` tiles the whole image with nearest-neighbour sampling. Its origin and tile size use
the same logical coordinates as the destination. Do not combine `Repeat` with `Source`.

For non-image files, `Resources::Open(S("data/defaults.json"))` returns a borrowed byte view
valid until `Resources::Close(&view)`. The name must match its `RESOURCES` entry exactly.

## App shaders

For [Frost or Glass](styling.md#floating-surfaces), no shader code is needed.
For a custom effect, register a [WGSL](../tools/loopshader/README.md#language-subset)
file after `loopui_add_app` in `CMakeLists.txt`:

```cmake
loopui_add_shader(MyApp Adjust src/adjust.wgsl)
```

Append `MODULES src/color.wgsl ...` to share helpers. Paths are relative to the
current CMake source directory. Only the main file defines `shade`:

```wgsl
// src/adjust.wgsl
struct Settings { gain: f32 }

fn shade(ctx: ShaderContext, settings: Settings, source: texture_2d<f32>) -> vec4f {
    let pixel = sample_image(source, ctx.uv);
    return vec4f(pixel.rgb * settings.gain, pixel.a);
}
```

Include the generated `loopui_shaders/Adjust.h`. Build the shader each frame in
`App::Build` and keep input images alive through rendering:

```cpp
const auto dim = Shaders::Adjust({ .gain = 0.6f });
UI::Image(S("photo"), photo, UI::ImageOptions{}.Shader(dim));
```

| Use | First texture (`Renderer::ShaderSource()` by default) |
| --- | --- |
| `UI::ImageOptions{}.Shader(dim)` | Fitted image |
| `.BackdropShader(dim)` | Pixels behind the element, before its fill and children |
| `UI::Shader(id, shader, options)` | None. Supply any inputs explicitly and give the element a size. |

`shade` takes `ShaderContext`, an optional flat settings struct, then up to four
`texture_2d<f32>` inputs. Settings and textures become C++ fields in declaration
order. Use distinct C++ names. Settings accept numeric scalars, vectors, float
matrices (column first) and fixed arrays of these. Inputs accept images or shaders:
`Shaders::Adjust({ .gain = 1.2f, .source = dim })` chains two passes.

LoopUI automatically batches direct, single-pass draws of the same program with the
same textures in the same order. Each instance keeps its own settings, context, opacity
and clip. Draws can join across unrelated UI elements when doing so preserves paint order.
Backdrop effects, captures and intermediate passes stay separate.

- **Coordinates:** `ctx.uv` runs from top left `(0, 0)` to bottom right `(1, 1)`.
  `position`, `pointer` and `resolution` use pass pixels; `scale` includes display
  and pass scaling. `hostOrigin`, `hostSize` and `cornerRadii` (clockwise from top
  left) use physical window pixels before clipping or scaling.
- **Animation:** `ctx.hover` is 0 or 1. Reading `ctx.time` or `ctx.delta` (seconds)
  requests looping frames while painted. Reduced motion fixes both at zero.
- **Colour:** `sample_image` reads straight RGBA with linear clamp sampling.
  Raw `textureSample` reads premultiplied RGBA; combine `point_` or `linear_` with
  `clamp`, `repeat` or `mirror`. Return straight RGBA in `[0, 1]` or `discard;`.
- **Passes:** `.AtScale(0.5f)` halves both destination dimensions, not the inputs.
  `.WithFormat(Renderer::ShaderFormat::RGBA16Float)` increases intermediate precision
  from `BGRA8`. For opaque passes, `RGB10A2` gives 10 bits per color channel and only
  2 bits of alpha at the same cost as `BGRA8`, falling back to `RGBA16Float` on
  unsupported devices. Apply either setting to the shader or `Renderer::ShaderSource()` independently.
  Chains allow 64 levels. Textures scale down to fit GPU limits and 128 MiB each.

In render callbacks, use `Renderer::DrawShader`, `Renderer::DrawBackdropShader` or
`Renderer::ImageDrawOptions::Shader`. Supply `Renderer::ShaderContext` (logical pointer
and radii), clipping and frame scheduling yourself.

See [Gallery → Tools → Custom shaders](../harness/cli/gallery/shaders.cpp) and
the [WGSL examples](../harness/cli/gallery/shaders). Photo Studio uses Ken Thomas's
public-domain [St. Mary Lake](https://commons.wikimedia.org/wiki/File:St_Mary_Lake.jpg).

## Text highlights

`UI::TextEditor` and `UI::TextInput` accept a paint-only highlight callback via
`Options::Highlights(fn, userData)`:

```cpp
void Highlight(void* ctx, const UI::TextVisibleRange& range, UI::TextHighlightSink* sink)
{
    sink->AddLineBackground(activeLine, UI::Theme::GetColor(UI::Theme::ColorToken::Hover));
    sink->Add({
        .Start = tokenStart,
        .Length = tokenLen,
        .TextColor = Color(0x569CD6),
        .BackgroundColor = Color::Rgba(0xFFD70040),
        .Decorations = Renderer::TextDecoration_Underline,
        .DecorationColor = Color(0xF14C4C),
    });
}
```

The callback runs synchronously during `Build()` for the visible slice (`range.Start`,
`range.Length`, logical paragraphs `[range.FirstLine, range.LastLine)`), so stack `userData` is
safe. Use `range.Revision` or `TextEditor::Revision(state)` / `TextInput::Revision(state)` to
invalidate cached analysis only when text mutates. Overlapping highlights merge per property in
submission order (last color wins, decorations combine) and paint underneath the selection and
caret without re-shaping glyphs. Masked password `TextInput` fields skip the callback.
`UI::RichText::Span` shares the same flattener and supports `DecorationColor` as well.

### Text editor whitespace

```cpp
UI::TextEditor::Build(S("code"), editor, UI::TextEditor::Options{}
    .TabWidth(4)
    .RenderWhitespace(UI::TextEditor::WhitespaceMode::Boundary));
```

`RenderWhitespace` draws dots for spaces and right arrows for tabs. `None` (default) hides
markers, `All` shows every space and tab, and `Selection` shows only the focused selection.
`Boundary` marks leading and trailing whitespace and runs of two or more spaces or tabs.
`Trailing` marks only whitespace before a newline or the end of the document.
Use `.WhitespaceColor(color)` to override the theme's `TextMuted` color.

Soft wraps are not logical line endings. Markers for whitespace consumed by a wrap appear
at the end of the preceding row, clipped to the editor. They don't change wrapping, caret
positions, hit testing or copied text.

### Text editor edits and geometry

`TextEditor::Text(editor)` returns a read-only `TextEditor::TextView`. `Data` points to
null-terminated UTF-16 and `Length` counts UTF-16 code units, excluding the terminator.
The view is valid until the next edit or `ReleaseState`. Copy it to keep it longer.
Use `ReplaceRange` for undoable changes and `SetText` to load a document and reset history.
Both accept a range from the current view.

The editor maintains logical line boundaries independently of font and wrap width.
With `.WrapText(false)`, each logical line is one visual row. The editor uses the line
index directly instead of storing a second array of visual rows. Drawing, hit testing
and caret queries measure the lines they need. When a horizontal
scroll exceeds the known width, `Viewport(editor).ScrollX` reports the attainable offset
while the editor requests more frames to find a wide enough line or clamp at the end.
A new `SetScrollX` replaces the pending target. Each frame inspects at most 256 paragraph
slots and shapes up to 16,384 UTF-16 units for the seek. A longer paragraph is shaped
in one piece on its own, preserving shaping across character and script boundaries.

The editor retains up to 128 shaped paragraphs within a 2 MiB budget, preferring the
current viewport. Wrapped layout still measures the document to determine row breaks;
its reflow metrics use up to 4 MiB. Horizontal width probes and bulk layout can reuse
shapes from the renderer without adding scan misses to its shared cache. Repeated
paragraphs can share measurements within a scan. These limits exclude the text buffer,
line index, undo history and temporary drawing data. Edits made before the next layout
are tracked in up to eight disjoint paragraph ranges; larger batches can reflow all rows.

`TextEditor::EditsSince(editor, revision, edits, capacity)` returns an `Opt<u32>` containing
the number of `EditDelta` records copied in revision order. A count of zero means the reader
is up to date. An empty `Opt` means resync: the revision is too old, in the future, predates
`SetText`, `Clear` or a successful `ReplaceAll`, or the output buffer is too small. No partial
results are written. Each reader tracks its own revision across up to 64 edits, including undo
and redo.

Each record gives the resulting `Revision`, UTF-16 `StartOffset`, `OldLength` and `NewLength`,
and the zero-based logical `StartLine` before the edit. `OldLineCount` and `NewLineCount`
count removed and inserted newlines. Records do not retain text.

After `TextEditor::Begin` or `Build`, `CaretRect(editor, offset)` returns the unclipped window
rectangle for a UTF-16 offset, including EOF. `OffsetAtPoint(editor, point)` finds the nearest
caret on a visible text row, excluding gutters and gaps. Both return an empty `Opt` without a
valid current frame or after an edit invalidates layout. During build, bounds and ancestor
scroll come from the last completed layout.

