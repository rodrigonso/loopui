# Components

The components LoopUI ships, grouped as the Gallery shows them. [Building UI](ui.md) covers the
conventions every one follows: `Build` or `BeginBuild`/`EndBuild`, `Options`, `Result`, `Params`
and `MakeState`/`ReleaseState`. [Styling](styling.md) covers how they look.

## Inputs

Controls that take a value: sliders, radio groups, and number and password fields. Each is a
single keyboard stop (a range slider has two), shows its focus ring only under keyboard focus,
and dims to the disabled opacity as a whole. The caller owns the value: pass it in every frame
and store what the result returns.

### Slider

`loopui/ui/components/slider.h`. A horizontal track with a round thumb that picks a number on
`[Min, Max]`. The filled part of the track runs from the start to the thumb in the accent colour.

```cpp
g->Volume = UI::Slider(S("volume"), g->Volume).Value;

UI::SliderResult opacity =
    UI::Slider(S("opacity"), g->Opacity, UI::SliderOptions{}.Range(0.0f, 1.0f).Step(0.05f).ShowValue().Decimals(2));
if (opacity.Changed) g->Opacity = opacity.Value;
```

- **Options** (`SliderOptions`): `Min`, `Max` or `Range(min, max)` (default 0 to 100); `Step`
  (0, the default, is continuous; otherwise values snap to `Min + k * Step`); `PageStep` (default
  a tenth of the range); `ShowValue()` with `Decimals(n)` to print the value beside the track;
  `FillColor` in place of the accent; and the usual `Size`, `Disabled`, `Width`.
- **Result** (`SliderResult`): `Value`, the new value, already snapped and clamped; `Changed`.
- **Pointer**: a press on the track jumps the thumb there and keeps dragging; dragging the thumb
  follows the pointer. A jump animates over `Motion::State` and lands at once under reduced
  motion; a drag never animates.
- **Keyboard**: arrow keys move a step (a hundredth of the range when continuous); PageUp and
  PageDown move a page; Home and End go to `Min` and `Max`.
- **Harness**: type `slider`; `data.value`, `data.min`, `data.max`, `data.step` (when stepped)
  and `data.dragging` (while dragged).

### RangeSlider

`loopui/ui/components/slider.h`. Two thumbs bounding a span on one track, taking the same
`SliderOptions`.

```cpp
UI::RangeSliderResult price = UI::RangeSlider(S("price"), g->Low, g->High, UI::SliderOptions{}.Step(5.0f).ShowValue());
g->Low = price.Low;
g->High = price.High;
```

- **Result** (`RangeSliderResult`): `Low`, `High` (always `Low <= High`) and `Changed`.
- **Pointer**: a press on the track takes the nearer thumb there; a thumb stops at the other and
  never passes it.
- **Keyboard**: each thumb, `__low` and `__high`, is its own keyboard stop, so Tab moves from one
  to the other; the keys are a Slider's, bounded by the other thumb.
- **Harness**: type `rangeSlider`; `data.low`, `data.high`, `data.min`, `data.max`, `data.step`
  and `data.dragging` (`"low"` or `"high"`). The thumbs are `sliderThumb` with `data.value`.

### RadioGroup

`loopui/ui/components/radio_group.h`. Picks one of a few labelled items. Each item is a circle
with the strong control edge, filled with the accent around a dot when selected.

```cpp
const UI::RadioGroupItem plans[] = { { Label(S("Free")) }, { Label(S("Pro")) }, { Label(S("Enterprise")), true } };
g->Plan = UI::RadioGroup(S("plan"), plans, 3, g->Plan).Selected;
```

- **Items** (`RadioGroupItem`): `Label` and `Disabled`. A disabled item is skipped by the keys
  and ignores clicks.
- **Options** (`RadioGroupOptions`): vertical by default, `.Row()` for a row;
  `SelectedColor` in place of the accent; `Size`, `Disabled`, `Gap`.
- **Result** (`RadioGroupResult`): `Selected`, the new index when `Changed`, otherwise the one
  passed in. Pass -1 for no selection.
- **Keyboard**: the group is one keyboard stop that lands on the selected item. Arrow keys move
  the selection to the next enabled item either way, wrapping; Home and End go to the first and
  last; Space or Enter picks the focused item.
- **Harness**: type `radioGroup`, with `data.selected` (the index, -1 for none), `data.value`
  (the selected item's label) and `data.count`. Each item is `__item:N` of type `radioItem`, named
  by its label so `click --name Pro` works, with `data.label` and `data.selected`.

### NumberField

`loopui/ui/components/text/number_field.h`. A text field for a number, with decrement and
increment buttons at its trailing edge, built on TextInput. It keeps a state.

```cpp
// Once:
g->Quantity = UI::NumberField::MakeState(permanentArena);

// Every frame:
UI::NumberField::Result r = UI::NumberField::Build(S("quantity"), g->Quantity, g->Count, UI::NumberField::Options{}.Range(0, 99));
if (r.Changed) g->Count = r.Value;

// Or the scoped pair, with content between the text and the buttons:
UI::NumberField::BeginBuild(S("weight"), g->Weight, g->Kilograms, UI::NumberField::Options{}.Step(0.5));
UI::Text(S("unit"), Label(S("kg")));
UI::NumberField::Result w = UI::NumberField::EndBuild(g->Weight);
```

- **Options** (`NumberField::Options`): `Min`, `Max` or `Range(min, max)` (unset bounds are
  ±1e15); `Step` (default 1); `PageStep` (default ten steps); `Decimals`, the digits shown after
  the point (widened when the step is finer); `Placeholder`; `Size`, `Disabled`, `Width`
  (default 140 design pixels).
- **Result** (`NumberField::Result`): `Value`, `Changed`, and `Submitted` when Enter commits.
- **Editing**: typed text is committed on Enter, on losing focus, or before a step. It is rounded
  to the decimals and clamped to the bounds; text that is not a number (plain decimal notation,
  an optional sign, no exponent) reverts to the previous value.
- **Keyboard**: in the field, Up and Down step the value, PageUp and PageDown take a page. The
  buttons are not keyboard stops, and each is disabled at its bound.
- **Harness**: type `numberField`, with `data.value`, `data.min` and `data.max` (when set),
  `data.step` (when not 1), `data.decimals` (when not 0) and `data.editing` (while typed text is
  uncommitted). The text input is `__field`, so `type --path .../quantity/__field 12` types into
  it; the buttons are `__field/__steppers/__decrement` and `__increment`.

### Password fields

`loopui/ui/components/text/text_input.h`. `TextInput::Options{}.Password()` turns a TextInput into
a password field: it draws a bullet (•) for each UTF-16 code unit while the buffer holds the real
text, which `TextInput::GetText` returns as usual.

```cpp
UI::TextInput::Build(S("password"), g->Password, UI::TextInput::Options{}.Password().Revealable().Placeholder(S("Password")));
```

- **Options**: `Password()`; `Revealable()` adds a trailing eye button that shows the text while
  toggled on. It takes the trailing-button slot, so it is ignored when `TrailingButton` is set. A
  password field is always single-line.
- **Editing**: copy and cut do nothing, even while revealed; paste works. Word motion and deletion
  (Ctrl or Option with the arrows, Backspace or Delete) and double-click treat the whole text as
  one word. Carets and selections map one-to-one onto the bullets.
- **Harness**: `data.password` is true, and while the text is hidden `data.masked` is true and
  `data.value` is the bullets, never the text. Revealed, `data.value` is the text, as shown. The
  reveal button is `__text_input_trailing_cluster/__text_input_trailing_button`.

## Overlays

What floats over the window: tooltips, popovers, toasts and sheets.

### Tooltip

`UI::Tooltip` (`flyouts/tooltip.h`) is a short label that floats beside an element once the
pointer has rested on it, or keyboard focus has reached it, for `c_tooltipDelayMs` (500 ms). It is
stateless: call it straight after the anchor, passing the anchor's result.

```cpp
SArena* frame = UI::GetArena();
UI::IconButtonResult save = UI::IconButton(S("save"), UI::IconId::Save);
UI::Tooltip(S("save_tip"), save, SString_Literal(frame, S("Save (Ctrl+S)")));
UI::Tooltip(S("sync_tip"), UI::Button(S("sync"), SString_Literal(frame, S("Sync"))), SString_Literal(frame, S("Sync now")),
    UI::TooltipOptions{}.Top());
```

- **Options** (`TooltipOptions`): `Placement(TooltipPlacement)` or `Top()`, `Bottom()` (the
  default), `Left()`, `Right()`; `Delay(ms)`. The usual `ElementOptions` style the bubble, a
  Floating surface at the Small type size that wraps at 280 pixels.
- **Result** (`TooltipResult`): `Open`, true while the bubble shows.
- **Behaviour**: the bubble flips to the opposite side when its side has no room, and is clamped
  inside the window. It fades and grows in with `Motion::Hover`, instantly under reduced motion.
  It never takes the pointer. Leaving the anchor, pressing it, or Escape hides it; it stays
  hidden until the pointer leaves and comes back. Disabled anchors and empty text show nothing.
- **Harness**: the tooltip's id is a `tooltip` element with `data.open`, `data.text` and
  `data.placement` (`top`, `left` or `right`; omitted for `bottom`), the side it opened on. The
  bubble's text is its `__text` child. The delay runs on a timer, which `wait` does not wait
  for: hover with `pointer move`, then `wait --frames 40`.

### Popover

`UI::Popover` (`flyouts/popover.h`) is an anchored floating panel holding whatever the caller
builds into it, such as a filter form or a detail card. `DropdownMenu` is the one for a list of
commands. It is built on `FlyoutCore`.

```cpp
SArena* frame = UI::GetArena();
UI::ButtonResult trigger = UI::Button(S("filters"), SString_Literal(frame, S("Filters")));
if (trigger.Activated()) UI::Popover::Toggle(popover);
if (UI::Popover::BeginBuild(S("filters_popover"), popover, trigger, UI::Popover::Options{}.Width(UI::SizePixels(UI::Sp(260)))))
{
    if (UI::Checkbox(S("archived"), showArchived, SString_Literal(frame, S("Show archived"))).Toggled) showArchived = !showArchived;
    if (UI::Button(S("apply"), SString_Literal(frame, S("Apply"))).Activated()) UI::Popover::Close(popover);
}
UI::Popover::EndBuild(popover);
```

- **State**: `MakeState(arena)`, `ReleaseState`, `Open`, `Close`, `Toggle`, `IsOpen` (true until
  the close animation finishes).
- **BeginBuild** takes the anchor's result or an anchor `Rect32`, and returns whether to build
  content. Always call `EndBuild`.
- **Options**: `Side(FlyoutCore::Anchor)` (`Bottom` by default; it flips when that side has no
  room, and `Auto` takes the roomier side); `AnchorGap(px)`. Pixel `Width`, `MinWidth`,
  `MaxWidth` and `MaxHeight` size the panel, which scrolls when the window is too small. The
  rest of `ElementOptions` styles the Floating surface; content is laid out vertically, with
  `Spacing::L` padding.
- **Result**: `IsOpen`, and `Closed` on the frame the close animation finishes.
- **Behaviour**: opening moves keyboard focus to the first focusable element inside. Escape, a
  click outside, or `Close` dismisses it, and focus returns to where it was. It grows in with
  `Motion::EnterScale`, instantly under reduced motion.
- **Harness**: the popover's id is a `popover` element with `data.open`. While it is open, that
  element is the panel and holds the content.

### Toast

`UI::Toast` (`toast.h`) shows transient notifications, stacked in a corner of the window. `Show`
queues one from anywhere; `Build` draws the stack once per frame, after everything it should
float over.

```cpp
UI::Toast::State* toasts = UI::Toast::MakeState(permanentArena); // capacity 6

// The text is copied, so frame strings are fine.
SArena* frame = UI::GetArena();
UI::Toast::Params params = {};
params.Title = SString_Literal(frame, S("Note archived"));
params.Message = SString_Literal(frame, S("It stays until you close it."));
params.Kind = UI::Toast::Kind::Success;
params.DurationMs = 0;            // sticky
params.ActionLabel = SString_Literal(frame, S("Undo"));
UI::Toast::Handle archived = UI::Toast::Show(toasts, params);

// Every frame, after the page:
UI::Toast::Result result = UI::Toast::Build(S("toasts"), toasts);
if (result.ActionToast == archived) Restore();
```

For custom toast card content, use the scoped `BeginBuild` / `BeginItem` / `EndItem` / `EndBuild`
pair — `Toast` still owns stacking, timers, pause-on-hover/focus and enter/exit animations:

```cpp
UI::Toast::BeginBuild(S("toasts"), toasts,
    UI::Toast::Options{}.Width(UI::SizeFit()).AlignItems(UI::AlignItems::Center).WindowMargins(Edges(16, 16, 56, 16)));
UI::Toast::Item item;
while (UI::Toast::BeginItem(toasts, &item))
{
    UI::Text(S("title"), item.Title);
    if (UI::IconButton(UI::KeyedID(S("close"), item.Handle), UI::IconId::Close, UI::ButtonOptions{}.Ghost().Small()).Activated())
        UI::Toast::Dismiss(toasts, item.Handle);
    UI::Toast::EndItem(toasts);
}
UI::Toast::EndBuild(toasts);
```

- **State**: `MakeState(arena, capacity = 6)`, `ReleaseState`, `Show(state, params)` (returns a
  `Handle`), `Dismiss(state, handle)`, `Clear`, `Count`. Showing more than `capacity` toasts
  dismisses the oldest, which animates out like any other.
- **Params**: `Title`, `Message`, `Kind` (`Info`, `Success`, `Warning` or `Danger`, which sets
  the icon and its colour), `DurationMs` (`c_defaultDurationMs`, 4 s; zero keeps the toast until
  it is closed) and `ActionLabel` (adds a button). The text is copied into the state's arena, so
  frame strings are fine. Storage grows with the text shown, up to 127 characters of title, 511
  of message and 47 of action label.
- **Options**: `Corner(Toast::Corner)` (`BottomRight` by default; also `BottomLeft`, `TopRight`
  and `TopLeft`), and `WindowMargins(Edges)`, how far the stack keeps from the window's edges
  (the theme's XL spacing all round by default), to clear an app's own controls in that corner.
  `Width`, flow builders (`Row`, `Column`, `Gap`, `AlignItems`, ...) and the rest of
  `ElementOptions` style each card, a Floating surface 360 pixels wide by default. `BeginItem`
  also accepts per-card `ElementOptions` overrides.
- **Result**: `ActionToast` is the handle whose action button was clicked this frame, or zero.
  The action also dismisses its toast.
- **Behaviour**: each toast has a close button. The timer pauses while the pointer is over the
  toast or keyboard focus is on one of its buttons. Toasts fade and slide in and out with
  `Motion::Enter` and `Motion::Exit`, and the stack closes up as they leave. Under reduced
  motion they appear and vanish at once.
- **Harness**: the host is a `toastHost` element with `data.count`. Each card is a `toast`
  element keyed by its handle (`toast:1`, `toast:2`, ...) with `data.title`, `data.message`,
  `data.action`, `data.kind` (`success`, `warning` or `danger`; omitted for `info`),
  `data.handle` and `data.sticky`. Its buttons are `toast_close:<handle>` and
  `toast_action:<handle>`. Handles count up from 1 per state. Timers do not hold up `wait`:
  use `wait --frames` to let a toast expire (240 frames is 4 s).

### Modal

`UI::Modal` (`modal.h`) is a dialog centred near the top of the window over a scrim. It holds
keyboard focus until it closes, and stacks: a dialog opened from a dialog, a sheet or a menu
closes on its own and gives focus back to what opened it.

```cpp
SArena* frame = UI::GetArena();
if (UI::Button(S("delete"), SString_Literal(frame, S("Delete"))).Activated()) UI::Modal::Open(dialog);

// Every frame, after the page:
UI::Modal::Button buttons[] = { UI::Modal::Button{}.Label(S("Cancel")),
    UI::Modal::Button{}.Label(S("Delete")).Variant(UI::ButtonVariant::Danger) };
UI::Modal::Result result = UI::Modal::Build(S("confirm_delete"), dialog,
    UI::Modal::Options{}.Title(S("Delete note?")).Message(S("This cannot be undone.")).Buttons(buttons, 2));
if (result.ButtonIndex == 1) DeleteNote();
```

For anything other than a message and buttons, build the content yourself:

```cpp
if (UI::Modal::BeginBuild(S("rename"), dialog, UI::Modal::Options{}.Title(S("Rename"))))
{
    UI::TextInput::Build(S("name"), name);
    UI::Modal::BeginFooter(dialog);
    if (UI::Button(S("done"), SString_Literal(frame, S("Done")), UI::ButtonOptions{}.Primary()).Activated()) UI::Modal::Close(dialog);
    UI::Modal::EndFooter(dialog);
}
UI::Modal::EndBuild(dialog);
```

- **State**: `MakeState(arena)`, `ReleaseState`, `Open`, `Close`, `IsOpen` (true until the
  close animation finishes), `IsClosing`, `Reset` (closes at once, without animating),
  `SetDefaultFocus(state, elementID)`.
- **Build** shows `Message` and `Buttons`; clicking a button closes the dialog and reports its
  index as `ButtonIndex`.
- **BeginBuild** returns whether to build content. Content lands in a body under the title that
  scrolls once the dialog reaches its maximum height. `BeginFooter`/`EndFooter` add a row of
  buttons pinned to the bottom, aligned to the end. Always call `EndBuild`.
- **Options**: `Title` (wraps); `Dismissable` (true by default); `LightDismiss` (true by
  default: a click on the scrim closes it); `Scrim` (true by default: dim the window). `Width`
  sizes the panel (420 pixels by default, at most 90% of the window); it is as tall as its
  content, at most the window less its top offset above and below. `Padding` is the inset
  around the title, body and footer. The direction, gap and alignment lay out the body; the rest
  styles the Dialog surface.
- **Result**: `ButtonIndex` from `Build`, and `Closed` on the frame the close animation
  finishes.
- **Behaviour**: opening moves keyboard focus into the dialog, and Tab stays inside it. Escape,
  or a click on the scrim with `LightDismiss`, closes it, and focus returns to where it was. A
  dialog that is not `Dismissable` ignores both, so it must close itself from its own buttons.
  Focus moving elsewhere, as to a toast's button, does not close it; it takes focus back once
  that element is gone. It grows in with `Motion::Dialog` and out with `Motion::Exit`,
  instantly under reduced motion.
- **Harness**: the dialog's id is a `modal` element with `data.open` and `data.title`. Inside it
  are `__header` (with `__title`), `__body` (holding the content in `__content`) and `__footer`;
  `Build`'s buttons are `__button:<index>`. The scrim is a `scrim` element, `<id>:0`.

### Sheet

`UI::Sheet` (`sheet.h`) is a panel that slides in from an edge of the window over a scrim, for
a task that needs more room than a dialog: editing a record, a settings pane, or details beside a
list. Like a `Modal`, it holds keyboard focus until it closes.

```cpp
SArena* frame = UI::GetArena();
if (UI::Button(S("edit"), SString_Literal(frame, S("Edit profile"))).Activated()) UI::Sheet::Open(sheet);

// Every frame, after the page:
if (UI::Sheet::BeginBuild(S("profile"), sheet, UI::Sheet::Options{}.Title(S("Edit profile"))))
{
    UI::TextInput::Build(S("name"), name);
    UI::Sheet::BeginFooter(sheet);
    if (UI::Button(S("save"), SString_Literal(frame, S("Save")), UI::ButtonOptions{}.Primary()).Activated()) UI::Sheet::Close(sheet);
    UI::Sheet::EndFooter(sheet);
}
UI::Sheet::EndBuild(sheet);
```

- **State**: `MakeState(arena)`, `ReleaseState`, `Open`, `Close`, `IsOpen` (true until the
  close animation finishes), `IsClosing`, `Reset` (closes at once, without animating),
  `SetDefaultFocus(state, elementID)`.
- **BeginBuild** returns whether to build content. Content lands in a scrolling body under the
  title row. `BeginFooter`/`EndFooter` add a row of buttons pinned to the bottom, aligned to
  the end. Always call `EndBuild`.
- **Options**: `Side(Sheet::Side)` (`Right` by default; also `Left` and `Bottom`); `Title`;
  `Dismissable`, `LightDismiss` and `Scrim` (all true by default), as for a `Modal`. `Width`
  sizes a side sheet (400 pixels by default, at most 90%
  of the window) and `Height` a bottom one (320 pixels). The direction, gap and alignment lay out
  the body, where the content lands; the rest styles the Dialog surface. Side
  sheets run from below the app bar to the bottom of the window, so the window's title and
  caption buttons stay in reach.
- **Result**: `Closed` on the frame the close animation finishes.
- **Behaviour**: opening moves keyboard focus into the sheet, and Tab stays inside it. Escape,
  a click on the scrim, or the title row's close button closes it, and focus returns to where it
  was. A sheet that is not `Dismissable` has no close button and ignores Escape and the scrim,
  so it must close itself from its own buttons. A dialog opened from a sheet leaves it open. It
  slides in with `Motion::Dialog` and out with `Motion::Exit`, instantly under reduced motion.
- **Harness**: the sheet's id is a `sheet` element with `data.open`, `data.title` and
  `data.side` (`left` or `bottom`; omitted for `right`). Inside it are `__header` (with
  `__title` and the `__close` button), `__body` (holding the content in `__content`) and
  `__footer`.

## Layout

What arranges and frames other content: split views, accordions, cards, toolbars, status bars,
breadcrumbs and links.

### SplitView

Two panes with a draggable divider between them, side by side or stacked. The divider is a
hairline in the divider colour with a wider, invisible hit strip around it. It turns to the
accent colour and thickens while the pointer is over it, while it is dragged, and while it has
keyboard focus. The position is the first pane's extent in logical pixels. It holds as the view
resizes, and is always clamped to both panes' minimums.

```cpp
UI::SplitView::State* split = UI::SplitView::MakeState(arena, 0.3f); // first pane's starting share

UI::SplitView::BeginBuild(S("split"), split, UI::SplitView::Options{}.MinFirst(160).MinSecond(240));
UI::SplitView::BeginItem(split, 0);
// sidebar
UI::SplitView::EndItem(split);
UI::SplitView::BeginItem(split, 1, UI::ElementOptions{}.Overflow(UI::Overflow::Auto));
// content
UI::SplitView::EndItem(split);
UI::SplitView::Result r = UI::SplitView::EndBuild(split);
```

- **Options** (sizeless):
  - `.Column()` stacks the panes.
  - `.MinFirst(px)` and `.MinSecond(px)` set each pane's minimum.
  - `.Step(px)` is how far an arrow key moves the divider. The default comes from the spacing
    scale.
  - `.Proportional()` keeps the split's fraction, rather than the first pane's size, when the
    view resizes.
- **Panes:** the view fills its parent by default. Build pane 0 and then pane 1, once each,
  between `BeginItem` and `EndItem`. A pane is a vertical container that clips. Pass
  `.Overflow(UI::Overflow::Auto)` for one that scrolls.
- **State:**
  - `GetPosition(state)` returns the position, or a negative value before the first layout.
  - `SetPosition(state, px)` moves the divider; the position is clamped on the next build.
  - A double-click restores the fraction given to `MakeState`.
- **Result:** `Position`, and `Changed` when the divider moved this frame.
- **Keyboard:** the divider is focusable.
  - The arrow keys along the split move it by the step.
  - Page Up and Page Down move it by a larger step.
  - Home and End send it to the first or second pane's minimum.
- **Harness:**
  - `splitView` reports `data.position`, `data.available` (the extent shared by the panes),
    `data.vertical` and `data.dragging`.
  - The divider is the `__handle` child, of type `splitViewHandle`. Reach it with `--path`,
    since nested views each have one.
  - The panes are `__first` and `__second`.

### Accordion

A stack of collapsible sections, each a header row over content. A header shows its title and a
chevron, which turns from pointing right to pointing down as the section opens. The content's
height animates open and closed with `Motion::Expand` and is clipped while it moves; under
reduced motion it lands at once. By default opening one section closes the others.

```cpp
UI::Accordion::State* faq = UI::Accordion::MakeState(arena);
UI::Accordion::SetExpanded(faq, 1, true);

UI::Accordion::BeginBuild(S("faq"), faq);
if (UI::Accordion::BeginItem(faq, 1, title))
{
    // content, built while the section is open or still closing
}
UI::Accordion::EndItem(faq);
UI::Accordion::EndBuild(faq);
```

- **Options:**
  - `.AllowMultiple()` lets several sections stay open at once.
  - `.Bare()` drops the panel frame, for an accordion set into a surface that already frames
    it.
  - `.Dividers(false)` drops the rules between sections.
  - `.Instant()` opens and closes sections at once instead of growing them, for a host that
    sizes its rows before layout, such as a virtualized list. The chevron still turns.
  - `.Content(options)` styles every section's content over its default inset and gap, so
    `.Content(UI::ElementOptions{}.Padding(UI::Padding(0)).Gap(0))` leaves the layout to the
    caller.
  - The size sets the headers' height and spacing.
- **Items:** each has a caller-chosen `u64` key. `BeginItem` returns whether to build the
  content. Always pair it with `EndItem`, whatever it returns. Its options style the header, and
  take two more:
  - `.Expanded(open)` makes the caller the owner of whether the section is open. The accordion
    shows it as given, never records it, and only reports a header's activation through
    `Toggled`, for the caller to apply. The change shows on the next frame.
  - `.Static()` makes a row that never opens. Its header takes no clicks or focus and has no
    chevron.
- **Custom headers:** to lay a header out yourself, build it between `BeginHeader` and
  `EndHeader` instead of calling `BeginItem`. `EndHeader` returns whether to build the content,
  as `BeginItem` does, and `EndItem` still closes the item. `Chevron(state)` places the turning
  chevron wherever it belongs in the header. `BeginHeader` returns the header element, whose
  `State.EngagedT()` and `State.FocusT` follow hover and focus, for a header that reveals
  something on hover. `EngagedT()` holds while the header is pressed, where `HotT` alone gives
  way to `ActiveT`.

```cpp
UI::Element& header = UI::Accordion::BeginHeader(tools, call.Id,
    UI::Accordion::ItemOptions{}.Expanded(call.Open).Static(!call.HasOutput));
UI::Icon(S("icon"), call.Icon);
UI::Text(S("label"), call.Label);
UI::Accordion::Chevron(tools);
if (UI::Accordion::EndHeader(tools))
{
    // the call's output
}
if (UI::Accordion::EndItem(tools).Toggled) call.Open = !call.Open;
```

- **State:** `IsExpanded(state, key)` and `SetExpanded(state, key, open)` read and change which
  sections are open, except those given `.Expanded()`. Before the first build, several sections
  can be opened; if the accordion turns out to be single-open, the last one opened stays open.
  `ReleaseState` frees the key storage.
- **Result:**
  - `EndBuild` reports `Toggled`, and `ToggledKey`, when a header was activated this frame.
  - `EndItem` reports that item's `Toggled` and `Expanded`.
- **Keyboard:**
  - Enter or Space on a focused header toggles its section.
  - Up and Down move between the headers.
  - Tab also reaches the focusable controls inside an open section.
- **Harness:**
  - `accordion` reports `data.itemCount`, `data.expandedCount` and `data.allowMultiple`.
  - Each item is `__item:<key>` (`accordionItem`, with `data.key` and `data.expanded`). Its
    header is `__header` (`accordionHeader`, with `data.title` and `data.expanded`); a custom
    header has no title.
  - A header's name is its title, so `click --type accordionHeader --name "Getting started"`
    reaches it.
  - Clicking a static header fails with `unsupported_target`.

### Card

A framed container for one piece of content. It is vertical, fills the width and is padded from
the spacing scale for its size.

```cpp
UI::BeginCard(S("plan"), UI::CardOptions{}.Elevated().Clickable());
UI::CardHeader(S("plan_header"), title, subtitle);
UI::Text(S("plan_body"), body);
if (UI::EndCard().Activated()) OpenPlan();
```

- **Options:**
  - The variant is `.Outlined()` (the default), `.Elevated()` or `.Filled()`. Outlined is the
    panel surface with a quiet edge. Elevated is the raised surface with a shadow. Filled is a
    muted fill with no visible edge.
  - `.Clickable()` makes the whole card one target, with hover and press overlays, the Hand
    cursor and keyboard focus. `.Disabled()` dims a clickable card and takes it out of reach.
  - Caller padding, gap, width and colours override the defaults.
- **Header:** `CardHeader(id, title, subtitle = {})` is an optional title over a smaller
  secondary line. Its title also names a clickable card.
- **Result:** `EndCard` returns a `CardResult`. `Activated()` reports a click on a clickable card.
- **Keyboard:** a clickable card takes focus and activates on Enter or Space.
- **Harness:**
  - `card` reports `data.variant` (`elevated` or `filled`; absent for outlined) and
    `data.interactive`.
  - `cardHeader` reports `data.title` and `data.subtitle`.

### Toolbar and StatusBar

A toolbar is a horizontal strip of icon and ghost buttons. `ToolbarSeparator` puts a short
vertical rule between groups, and `ToolbarSpacer` takes the free width so that what follows sits
at the far end. A status bar is a slim bar for the bottom of a window or panel. It has a hairline
along its top, muted small text, and small clickable items.

```cpp
UI::BeginToolbar(S("tools"));
if (UI::IconButton(S("save"), UI::IconId::Save, UI::ButtonOptions{}.Ghost()).Activated()) Save();
UI::ToolbarSeparator(S("sep"));
UI::IconButton(S("bold"), UI::IconId::Bold, UI::ButtonOptions{}.Ghost());
UI::ToolbarSpacer(S("spacer"));
UI::IconButton(S("more"), UI::IconId::More, UI::ButtonOptions{}.Ghost());
UI::EndToolbar();

UI::BeginStatusBar(S("status"));
UI::StatusBarText(S("words"), wordCount);
UI::ToolbarSpacer(S("status_spacer"));
if (UI::StatusBarItem(S("branch"), branch, UI::IconId::Sync).Activated()) Sync();
UI::EndStatusBar();
```

- **Toolbar options:**
  - `.Framed()` sets the strip on a panel surface; otherwise it is bare.
  - The toolbar's size passes to the buttons inside it.
- **Status bar options:** it is Small by default. The items inside follow its size, while its
  text stays small. Its background is the surface colour.
- **Helpers:**
  - `StatusBarText(id, text)` is secondary, small text that ends in an ellipsis when it runs out
    of room, unless its options set another overflow.
  - `StatusBarItem(id, label, icon = {})` is clickable and reports `Activated()`.
- **Keyboard:** Tab reaches each button and item. Left and Right move between them within a
  toolbar or a status bar.
- **Harness:**
  - `toolbar` reports `data.framed`. `statusBar` has no data of its own.
  - `statusBarItem` reports `data.label` and `data.icon`, and its name is its label.
  - Separators are `divider` elements.

### Breadcrumb

A path of places separated by chevrons. Every item but the last links back to its place. The
last item is the current place, shown in primary text, and is not interactive. Labels truncate
with an ellipsis when the row runs out of width.

```cpp
UI::BreadcrumbItem path[] = { { home, UI::IconId::Home }, { projects }, { current } };
const UI::BreadcrumbResult r = UI::Breadcrumb(S("path"), path, 3);
if (r.Clicked >= 0) NavigateTo(r.Clicked);
```

- **Items:** a `BreadcrumbItem` has a `Label` and an optional `Icon` shown before it.
- **Options:** the size sets the items' height and padding; `.FontSize()` styles the labels.
- **Result:** `Clicked` is the index of the item activated this frame, or -1.
- **Hover:** a link item brightens from secondary to primary text under the pointer.
- **Keyboard:** each link item takes focus and activates on Enter or Space. Left and Right move
  between them.
- **Harness:**
  - `breadcrumb` reports `data.count`.
  - Each item is `__crumb:<index>` (`breadcrumbItem`, with `data.label`, `data.icon`,
    `data.index` and `data.current` on the last).
  - A link item's name is its label. The separators are `__sep:<index>` icons.

### Link

An inline text hyperlink: accent-coloured text with the Hand cursor, underlined while the pointer
is over it. It reports `Activated()` and leaves navigation to the caller.

```cpp
if (UI::Link(S("docs"), label).Activated()) ShowDocs();
```

- **Options:**
  - `.Underline()` keeps the underline on at rest.
  - `.FontColor()`, `.FontSize()` and `.FontFamily()` style the label.
  - `.Disabled()` dims it and takes it out of reach.
- **Result:** `LinkResult`. `Activated()` reports a click, Enter or Space.
- **Keyboard:** a link takes focus, with the focus ring showing on keyboard focus only.
- **Harness:** `link` reports `data.label`, and `data.underlined` while the underline shows. Its
  name is its label.

## Feedback

What reports progress and status: progress bars and rings, alerts and banners, avatars, empty
states and chips, and the tag input built from chips. The Gallery's Feedback page shows each one in
every state.

### Progress bar and ring

`progress.h`. How far along some work is. A bar fills its row's width; a ring is a circular track
with an arc drawn clockwise from the top. Both take a value from 0 to 1, clamped; when it changes,
the fill animates to it with `Motion::State`. Work of unknown length is `Indeterminate()`: the bar
runs a sliding segment and the ring a rotating arc, requesting frames for as long as they are
built. Under reduced motion they hold still, as the spinner does, so `wait` still settles.

```cpp
UI::ProgressBar(S("upload"), uploaded / total);
UI::ProgressRing(S("sync"), 0.0f, UI::ProgressOptions{}.Indeterminate());
UI::ProgressBar(S("quota"), used, UI::ProgressOptions{}.Warning().Width(UI::SizePixels(UI::Sp(240))));
```

- **Options** (`ProgressOptions`): `Indeterminate(bool)`; `Kind(ProgressKind)` or `Success()`,
  `Warning()`, `Danger()` (the fill colour; `Accent` by default); `Thickness(px)` for the bar's
  height or the ring's stroke; `Diameter(px)` for the ring. Both default from the component size.
- **Result**: `ProgressBarResult` and `ProgressRingResult`, with no extra fields. Neither takes
  focus.
- **Harness**: types `progressBar` and `progressRing`. `data.value` is the value asked for (not
  the animated fill), or `data.indeterminate` is `true`; `data.kind` when not `accent`;
  `data.thickness`, the resolved bar height or ring stroke.

### Alert and banner

`alert.h`. A message about the state of something: an icon and tint for its kind, a title and a
message (either may be empty), and optionally an action button and a close button. The tint is the
kind's colour (`ColorToken::Info`, `Success`, `Warning`, `Danger`) mixed into the surface. A banner
is the same thing full width and square, for the top of a page or window: `UI::Banner(...)`, or
`Alert(...)` with `.Banner()`.

```cpp
if (!g->SyncAlertDismissed)
{
    UI::AlertResult alert = UI::Alert(S("sync_failed"), title, message,
        UI::AlertOptions{}.Danger().ActionLabel(SString_Literal(frame, S("Retry"))).Dismissible());
    if (alert.ActionActivated) Retry();
    if (alert.Dismissed) g->SyncAlertDismissed = true;
}
UI::Banner(S("offline"), title, message, UI::AlertOptions{}.Warning());
```

- **Options** (`AlertOptions`): `Kind(AlertKind)` or `Info()` (the default), `Success()`,
  `Warning()`, `Danger()`; `ActionLabel(SString)`; `Dismissible(bool)`; `Banner(bool)`.
- **Result** (`AlertResult`): `ActionActivated` when the action button is pressed; `Dismissed` when
  the close button is. The caller owns whether the alert is shown and stops building it.
- **Keyboard**: the alert itself is not a tab stop; its action and close buttons are, and activate
  with Space or Enter.
- **Harness**: type `alert`. `data.kind` (`info`, `success`, `warning` or `danger`), `data.title`,
  `data.message`, and `data.banner` and `data.dismissible` when true. The buttons are `__action`
  and `__dismiss` under the alert's id.

### Avatar

`avatar.h`. A person (or, square, a team or bot): their picture, or their initials on a colour
picked from a hash of their name among the theme's accent swatches, so the same name always gets
the same colour. The initials are the first letters of the first and last words, upper-cased
(`UI::AvatarInitials` exposes the rule). A blank name shows a person glyph. An optional
presence dot sits on the edge.

```cpp
UI::Avatar(S("owner"), user->Name, UI::AvatarOptions{}.Presence(UI::AvatarPresence::Online));
UI::Avatar(S("bot"), bot->Name, UI::AvatarOptions{}.Square().Image(bot->Picture));
```

- **Options** (`AvatarOptions`): `Image(Image::Handle)`, cropped to fill the shape (an invalid
  handle shows the initials); `Presence(AvatarPresence)`: `Online`, `Away`, `Busy` or `Offline`
  (success, warning, danger and muted dots); `Square(bool)`; `Diameter(px)`. The size follows the
  component size (24, 32 or 40 at Small, Medium and Large) unless given a diameter.
- **Result** (`AvatarResult`): no extra fields. An avatar is not interactive.
- **Harness**: type `avatar`. `data.name`, `data.initials`, `data.presence` (when not `none`),
  `data.image` and `data.square` when true.

### Empty state

`empty_state.h`. What a view shows when it has nothing to show: an illustration icon, a title, why
it is empty, and optionally the one thing to do about it as a primary button. It centres its
content, fills its parent's width, and is as tall as its content unless given a height.

```cpp
if (UI::EmptyState(S("no_projects"), title, description,
        UI::EmptyStateOptions{}.Icon(UI::IconId::Folder).ActionLabel(SString_Literal(frame, S("New project"))))
        .ActionActivated)
    CreateProject();
```

- **Options** (`EmptyStateOptions`): `Icon(Icons::Icon)`; `ActionLabel(SString)`.
- **Result** (`EmptyStateResult`): `ActionActivated` when the button is pressed.
- **Keyboard**: the button is a tab stop.
- **Harness**: type `emptyState`. `data.title`, `data.description`, `data.icon`. Children are
  `__art` (the disc, holding `__icon`), `__title`, `__description` and `__action`.

### Chip

`chip.h`. A compact, interactive pill: a tag, a filter, a choice. It shares the badge's shape, type
scale and quiet fill, but where a badge only labels, a chip is a tab stop that activates, can be
selected like a filter (taking the accent tint), and can carry its own remove button.

```cpp
UI::ChipResult open = UI::Chip(S("filter_open"), label, UI::ChipOptions{}.Selectable(g->ShowOpen));
if (open.Toggled) g->ShowOpen = open.Selected;
if (UI::Chip(S("label_draft"), label, UI::ChipOptions{}.Icon(UI::IconId::Tag).Removable()).Removed)
    RemoveLabel();
```

- **Options** (`ChipOptions`): `Icon(Icons::Icon)`; `Removable(bool)`; `Selectable(bool selected)`,
  where the caller owns the selection and passes it back in, or `Selected(bool)`, which makes the
  chip selectable as well; the base `Disabled`.
- **Result** (`ChipResult`): `Activated()` on a click, Space or Enter; for a selectable chip,
  `Toggled` with `Selected` holding the new selection; `Removed` from the remove button or the
  keyboard.
- **Keyboard**: a tab stop. Space and Enter activate (and toggle a selectable chip); Backspace and
  Delete remove a removable chip. The remove button is not a separate tab stop.
- **Harness**: type `chip`. `data.label`, `data.icon`, `data.selectable`, `data.selected`,
  `data.removable`. The remove button is `__remove` under the chip's id.

### Tag input

`text/tag_input.h`. A field that collects short strings as chips. Typing a tag and pressing Enter
or a comma makes it a chip before the caret; pasted text with commas becomes several tags. Each
chip has a remove button, and the chips wrap onto as many lines as they need. The state owns the
tags, reserved up front from its arena: `MakeState(arena, maxTags, maxTagLength)`. Text longer than
`maxTagLength` is cut to fit; while the state is full, committed text stays in the field. The
editing is the [text input](ui.md)'s.

```cpp
g->Labels = UI::TagInput::MakeState(permanentArena, 16, 32);   // in Initialize
UI::TagInput::Add(g->Labels, S("design"), 6);

UI::TagInput::Result labels = UI::TagInput::Build(S("labels"), g->Labels,
    UI::TagInput::Options{}.Placeholder(S("Add a label")).Width(UI::SizePixels(UI::Sp(420))));
if (labels.Changed) for (u32 i = 0; i < UI::TagInput::Count(g->Labels); i++) Use(UI::TagInput::Get(g->Labels, i));
```

- **Options** (`TagInput::Options`): `Placeholder(const SChar*)`, shown with no tags and no text;
  `AllowDuplicates(bool)`, since by default a tag equal to one already held (ignoring ASCII case)
  is dropped and its text cleared; the base `Width`, `Size` and `Disabled`.
- **Result** (`TagInput::Result`): `Added` and `Removed` when the user committed or removed a tag
  this frame; `Changed` when either happened.
- **State**: `Count`, `Capacity`, `Get(state, index)` (valid until the tags next change),
  `Add(state, text, length, allowDuplicates)` (trims whitespace and returns whether it added),
  `Remove(state, index)`, `Clear` (the tags, not the typed text), `SetText(state, text, length)`
  (the typed text, to start with a draft or empty it) and `ReleaseState`.
- **Keyboard**: Enter or comma commits; Backspace in an empty field removes the last tag. Tab moves
  between the chips and the field; a focused chip removes itself on Backspace or Delete, and the
  field takes focus back.
- **Harness**: type `tagInput`. `data.count` and `data.tags` (an array of strings), both omitted
  with no tags. The editable field is `__tag_input_field` and the chips are `tag:N` under the tag
  input's id, each with its `__remove` button.

## Pickers

Calendars, and the date, time and colour pickers built on flyouts. The pickers are stateful
(`MakeState` once, `Build` every frame) and open a `FlyoutCore` panel with id `<id>_flyout`,
which closes on a click outside it and on Escape, and returns focus to the field it opened from.
Each `Build` has two forms: one takes a pointer and writes a new value back through it, the other
takes the value and reports a change in its `Result`.

The pickers follow the web's form controls, which report an edit as it happens (`input`) and
again when it is committed (`change`):

- **Edits apply at once.** Each change while the flyout is open sets `Result::Changed` and the
  new `Value`, as `input` does: the field shows the time or colour being picked.
- **Committing closes the flyout** and sets `Result::Committed`, as `change` does: picking a day
  or an option, Enter, a time picker's accept button, or a click outside a colour picker.
- **Escape reverts** to the value the picker opened with, and so do a time picker's cancel button
  and a click outside it; `Changed` reports the revert.
- **Delete or Backspace clears** a date or time picker that has focus and a value, unless it is
  `Required()`.

`UI::ComboBox` (`flyouts/combo_box.h`) picks one of a list of options. Give its `Params` a
`LabelAt` callback, and a `LabelContext` for it, and typing in the open list moves the cursor to
the next option whose label starts with the typed letters; typing one letter again goes on to the
next option starting with it. `DropdownMenu` does the same with its rows' labels, and `ListView`
and `TreeView` with the `LabelAt` in their `Params`.

### Calendar

An inline month grid (`loopui/ui/components/calendar.h`). A header names the month and year
between previous- and next-month buttons; under it are the weekday initials and a 6x7 grid of
days. Days from the months either side are muted, today has an Accent ring, the selected day is
filled with Accent, and days outside `Min`..`Max` are disabled.

The same header declares `UI::Date { i16 Year; u8 Month; u8 Day; }`, a proleptic Gregorian date
whose value-initialised form means "no date", with `IsLeapYear`, `DaysInMonth`, `IsValid`,
`DayOfWeek`, `Compare`, `AddDays`, `AddMonths` (which clamps: January 31 plus a month is the last
day of February), `Today`, `MonthName`, `FormatDateIso`, `FormatDateLong` and `ParseDateIso`.

```cpp
// Once:
calendar = UI::Calendar::MakeState(arena);
// Every frame:
UI::Calendar::Result r = UI::Calendar::Build(S("due"), calendar, &dueDate,
    UI::Calendar::Options{}.Min(UI::Today()).FirstDayOfWeek(UI::Weekday::Monday));
if (r.Changed) Schedule(r.Selected);
```

- **Options:** `Min(Date)`, `Max(Date)` (an invalid date leaves that end open),
  `FirstDayOfWeek(Weekday)` (Sunday by default), `Disabled()`.
- **Result:** `Selected` (the selected day after this frame) and `Changed`.
- **State helpers:** `GetCursor`/`SetCursor` (the day the keyboard is on; setting it shows its
  month), `GetDisplayedMonth`, `RequestFocus` (focus the grid on the next build).
- **Keyboard:** the grid is one focus stop. Left and Right move a day and Up and Down a week;
  Page Up and Page Down move a month, and a year with Shift; Home and End go to the start and end
  of the week, and Ctrl+Home and Ctrl+End to the start and end of the month. Enter or Space
  selects the day under the cursor. Moving past either edge shows the next or previous month, and
  the cursor never leaves `Min`..`Max`.
- **Harness:** the root (`calendar`) has `data.month` (`"2024-05"`), `data.selected`, `data.min`
  and `data.max`. The grid, `__grid` (`calendarGrid`), has `data.month` and `data.cursor`. Each
  day (`calendarDay`) has id `<id>:YYYYMMDD` (for example `due:20240517`), its day number as
  `name`, and `data.date` (`"2024-05-17"`), `data.selected`, `data.today` and `data.outside`.

### DatePicker

A field (`flyouts/date_picker.h`) showing the date and a calendar icon. Clicking it, or Enter or
Space while it has focus, opens a flyout holding a Calendar with id `<id>_calendar`; picking a day
closes the flyout and moves focus back to the field.

```cpp
picker = UI::DatePicker::MakeState(arena);

UI::DatePicker::Build(S("start"), picker, &startDate,
    UI::DatePicker::Options{}.Placeholder(placeholder).Format(UI::DatePicker::Format::Long));
```

- **Options:** `Placeholder(SString)` (shown while there is no date), `Min`, `Max`,
  `Format(Format::Iso | Format::Long)` (`2024-05-17` or `May 17, 2024`), `FirstDayOfWeek`,
  `Anchor(FlyoutCore::Anchor)`, `Bare()` (field chrome only on hover, for toolbars),
  `Required()` (Delete does not clear it), `Disabled()`, `Width(...)` and `Size(ComponentSize)`.
- **Result:** `Value`, `Changed`, `Committed`, and `Open` (whether the flyout is showing).
- **State helpers:** `IsOpen`, `Open`, `Close`.
- **Keyboard:** Enter or Space opens; the calendar inside takes focus and its keys apply; Escape
  closes without picking. Delete or Backspace on the field clears it.
- **Harness:** the field (`datePicker`) has `data.value` (ISO, omitted when there is no date) and
  `data.expanded`.

### TimePicker

A field (`flyouts/time_picker.h`) showing a `UI::TimeOfDay { u8 Hour; u8 Minute; }` as `14:30`,
or `2:30 PM` on a 12-hour clock, with a clock icon. `UI::c_noTime` is no time: the field shows its
`Placeholder`, and the flyout opens on the current time. Its flyout has scrolling columns for the
hour, the minute and, on a 12-hour clock, AM or PM, with the picked row of each filled with
Accent, and cancel and accept buttons under them. The field follows the columns as they change;
accept commits, and Escape, the cancel button or a click outside put back the time it opened
with. `FormatTime24` and `FormatTime12` format a time, and `Now()` is the current one.

```cpp
alarm = UI::TimePicker::MakeState(arena);

UI::TimePicker::Build(S("alarm"), alarm, &alarmTime, UI::TimePicker::Options{}.MinuteStep(5).Use12Hour());
```

- **Options:** `Placeholder(SString)`, `MinuteStep(u8)` (1, 5, 15 or another divisor of 60; the
  minute column lists only those minutes), `Use12Hour()`, `Required()`, `Anchor`, `Bare()`,
  `Disabled()`, `Width(...)`, `Size(...)`.
- **Result:** `Value`, `Changed`, `Committed`, `Open`.
- **State helpers:** `IsOpen`, `Open`, `Close`.
- **Keyboard:** Enter or Space on the field opens the flyout with the hour column focused. Up and
  Down step the focused column, wrapping around; Page Up and Page Down jump six rows, Home and End
  go to the first and last rows; Left and Right move between columns. Enter accepts the time and
  Escape cancels it. Delete or Backspace on the field clears it.
- **Harness:** the field (`timePicker`) has `data.value` (24-hour, `"14:30"`, whatever the clock
  shown; null with no time) and `data.expanded`. The columns `__hours`, `__minutes` and `__period`
  (`timePickerColumn`) have `data.value`, the picked row's label; the rows are `__hour:N`,
  `__minute:N`, `__am` and `__pm`; the buttons are `__cancel` and `__ok`.

### ColorPicker

A swatch button (`flyouts/color_picker.h`) showing the colour and its hex code, or the swatch
alone. Its flyout has a saturation/value square to drag in two dimensions, a hue strip, an
optional opacity strip over a checkerboard, a preview with a hex field, and the caller's preset
swatches. Every change applies at once; Escape puts back the colour the picker opened with, and
Enter or a click outside keeps the one picked. The colour is the
framework's `Color`. The header also declares `UI::Hsv` with `RgbToHsv` and `HsvToRgb`, and
`FormatColorHex` and `ParseColorHex` (`RGB`, `RGBA`, `RRGGBB` or `RRGGBBAA`, with or without `#`).

```cpp
static const Color presets[] = { Color(0xE5484D), Color(0x30A46C), Color(0x0090FF) };
accent = UI::ColorPicker::MakeState(arena);

UI::ColorPicker::Build(S("accent"), accent, &accentColor, UI::ColorPicker::Options{}.Presets(presets, 3));
```

- **Options:** `Presets(const Color*, u32 count)` (read during `Build` only), `ShowAlpha()` (the
  opacity strip and eight hex digits; without it picks are opaque), `SwatchOnly()`, `Anchor`,
  `Bare()`, `Disabled()`, `Width(...)`, `Size(...)`.
- **Result:** `Value`, `Changed`, `Committed`, `Open`.
- **State helpers:** `IsOpen`, `Open`, `Close`.
- **Keyboard:** Tab moves between the square, the strips, the hex field and the presets, which
  are one Tab stop (the selected preset, or the first); the arrows move between presets. On the
  square, the arrows move saturation (Left/Right) and value (Up/Down) by 1%, or 10% with Ctrl;
  on a strip, any arrow moves it. Home and End go to the ends. The hex field applies its colour on
  Enter or when focus leaves it, goes back to the current colour if the text isn't one, and
  Escape discards the edit. Enter on the square or a strip keeps the colour and closes the flyout;
  Escape closes it and puts back the colour it opened with.
- **Harness:** the button (`colorPicker`) has `data.value` (`"#rrggbbaa"`) and `data.expanded`.
  In the flyout, `__area` (`colorArea`) has `data.hue`, `data.saturation` and `data.brightness`;
  `__hue` and `__alpha` (`colorSlider`) have `data.value`; `__hex` is a text input; the presets
  are `__preset:<index>` (`colorSwatch`, with `data.value` and `data.selected`).

## Collections

Virtualized lists, trees and tables (`loopui/ui/components/collections`). [Styling](styling.md)
describes how `ListView`, `TreeView` and `TableView` share their scrolling, selection and row
metrics; this section covers the columns that tables and trees share.

### Table and tree columns

`TableView` always has columns; `TreeView` has them when `Params::ColumnCount` is non-zero, and
then its first cell holds the indent and the expand chevron. Both take an array of
`GridCore::Column` (also named `TableView::Column` and `TreeView::Column`), read during
`BeginBuild` only. Build one cell per column, in order:

```cpp
UI::TableView::Column columns[3] = {};
columns[0].Header = S("Name");
columns[0].ColumnKey = 1;
columns[0].Sortable = true;
columns[1].Header = S("Size");
columns[1].ColumnKey = 2;
columns[1].SizeKind = UI::TableView::ColumnSizeKind::Fit;
columns[1].Alignment = Renderer::TextAlign::MiddleRight;
columns[1].Sortable = true;
columns[2].Header = S("Kind");
columns[2].ColumnKey = 3;

UI::TableView::Params params = {};
params.ItemCount = fileCount;
params.RowIDs = fileIDs;
params.Columns = columns;
params.ColumnCount = 3;
params.SortColumnIndex = sortColumn;
params.SortDirection = sortDirection;
UI::TableView::BeginBuild(S("files"), table, params, UI::TableView::Options{}.Height(UI::SizeFill()));
for (i64 row = UI::TableView::FirstVisibleRow(table); row < UI::TableView::LastVisibleRow(table); ++row)
{
    UI::TableView::BeginRow(table, fileIDs[row]);
    UI::TableView::BeginCell(table);
    UI::Text(S("name"), files[row].Name);
    UI::TableView::EndCell(table);
    UI::TableView::BeginCell(table);
    UI::Text(S("size"), files[row].Size);
    UI::TableView::EndCell(table);
    UI::TableView::BeginCell(table);
    UI::Text(S("kind"), files[row].Kind);
    UI::TableView::EndCell(table);
    UI::TableView::EndRow(table);
}
UI::TableView::EndBuild(table);
if (UI::TableView::SortChanged(table))
{
    sortColumn = UI::TableView::SortClickedColumn(table);
    sortDirection = UI::TableView::SortClickedDirection(table);
    SortFiles(sortColumn, sortDirection);
}
```

- **Column**: `Header` text; `SizeKind` and its widths (below); `Alignment`, which the cell's
  text inherits along with one line and an ellipsis; `Resizable` (default true); `Sortable`
  (default false); `ColumnKey`; `HeaderCellOptions`, merged into the default header cell.
- **Sizes**: widths are in design pixels, scaled like `Sp`.
  - `Flex` (the default) shares the table's width. Each column first gets `MinWidth` (30 by
    default), then the room left over in proportion to `FlexWeight` (1 by default).
  - `Pixels` is exactly `PixelWidth`.
  - `Fit` is as wide as the widest content its cells have had, and at least `MinWidth`. It
    grows as wider rows scroll into view and does not shrink.
- **Layout**: `ColumnLayout` is `Flex` by default: the columns fill the width and never scroll
  sideways. `Fixed` gives each `Flex` column a width of its own, starting at `GridWidth` (or
  `PixelWidth`, or `FlexWeight` × 100), and the body and header scroll sideways together when the
  columns are wider than the view. Only `Fixed` honours `FrozenColumnCount`: that many leading
  columns stay put while the rest scroll under them, with a shadow at the edge. At least one
  column always scrolls, and frozen columns are dropped from the end while they would be wider
  than the view.
- **Resizing**: a resizable `Flex` column has a handle on its right edge. Under `Flex` layout the
  column to its right must be `Flex` too, so the last column has none, and dragging moves space
  between the column and the `Flex` columns after it. Under `Fixed` layout only that column
  changes. Double-clicking the handle fits the column to its widest content. The grid keeps a
  resized width for the life of its state: by `ColumnKey` when it is non-zero, so the width
  follows the column when columns are reordered, hidden or shown; otherwise by position, and
  positions start over when the column count changes. Give columns keys when the set can change.
- **Sorting**: the caller sorts. A click on a `Sortable` header sets `SortChanged`, with
  `SortClickedColumn` and `SortClickedDirection`: a new column starts `Ascending`, and clicking
  the sorted column again goes `Descending`, then `None`. Pass the result back in
  `SortColumnIndex` and `SortDirection`, and the header shows the chevron.
- **Header**: shown unless `ShowHeader` is false; `HeaderOptions` styles it. It casts a shadow on
  the rows once the body is scrolled. `HeaderRightClicked` reports a right-click, for a column
  menu. For a header of your own, set `CustomHeader`: `BeginBuild` then stops after the outer
  element, and you build `BeginHeader`, a `BeginHeaderCell(state, col)`/`EndHeaderCell` pair per
  column, and `EndHeader` before the rows.
- **Dividers**: `ColumnDividerThickness` (0, none, by default) and `ColumnDividerColor` draw a
  line between columns, highlighted while its resize handle is hovered or dragged.
- **Harness**: header cells are `__col_hdr:<column>` and body cells `__cell:<column>`, both
  `gridCell` elements with `data.columnIndex`, `data.columnKey` and `data.header`. Resize handles
  are `__col_resize:<column>`: `drag __col_resize:0 --by 40,0` resizes the first column, and
  `click __col_resize:0 --count 2` fits it.

## Tabs

`UI::Tabs` (`loopui/ui/components/tabs`) is a tab strip, across the top or down the side as a
rail, over a content panel that the active tab joins. The caller owns the tabs, their order and
which one is active: pass them in every frame and apply what the bar reports.

```cpp
UI::Tabs::State* tabs = UI::Tabs::MakeState(arena);

UI::Tabs::Item items[8] = {};
for (u32 i = 0; i < count; i++)
{
    items[i].Label = documents[i].Title;
    items[i].StableID = documents[i].ID; // non-zero and unique: it keys the element and the drag
}
UI::Tabs::BeginBuild(S("documents"), tabs, UI::Tabs::Options{}.ShowCloseButtons().ShowNewTabButton().AllowReorder());
UI::Tabs::BeginBar(tabs, items, count, active);
UI::Tabs::BarResult bar = UI::Tabs::EndBar(tabs);
UI::Tabs::BeginContent(tabs, S("page"));
// the active document
UI::Tabs::EndContent(tabs);
UI::Tabs::EndBuild(tabs);

if (bar.ClickedIndex >= 0) active = bar.ClickedIndex;
if (bar.TabsReordered) MoveDocument(bar.ReorderFromIndex, bar.ReorderToIndex);
if (bar.ClosedIndex >= 0) CloseDocument(bar.ClosedIndex);
if (bar.NewTabClicked) OpenDocument();
```

- **Options**:
  - `.Orientation(UI::Tabs::Orientation::Vertical)` makes a rail. `.Collapsed()` narrows it to
    icons (or each label's first letter); it expands while the pointer rests on it, after a short
    delay, unless `.AutoExpandOnHover(false)`.
  - `.ShowCloseButtons()` shows a close button on each `Closable` item, `.ShowNewTabButton()` a
    new-tab button after the tabs, and `.ShowNewTabDivider()` a divider before it.
  - `.AllowReorder()` lets tabs be dragged into a new order, `.CloseOnMiddleClick()` closes on a
    middle-click, and `.BarRightClickable()` reports right-clicks on the empty bar.
  - `.AllowTearOut()` reports a tab dragged off the bar (see Dragging).
  - `.ShowCoverStrip(false)` stops the active tab joining the panel, and
    `.AnimateTransitions(false)` stops the content sliding in when the tab changes.
  - `Bar`, `Tab`, `Content`, `CloseButton` and `NewTabButton` style each part.
    `Tab.HorizontalMinWidth` is a tab's width when there is room, and `Tab.HorizontalShrinkWidth`
    the narrowest it gets before the strip scrolls.
- **Overflow**: tabs shrink to `HorizontalShrinkWidth` (96 at the default scale) and then the
  strip scrolls, with the wheel, without a scrollbar. The new-tab button stays after the visible
  tabs. A rail scrolls the same way. The active tab, and a tab given keyboard focus, are scrolled
  into view, and dragging a tab to either edge scrolls the strip.
- **Result**: `ClickedIndex`, `ClosedIndex`, `RightClickedIndex`, `NewTabClicked` and
  `BarRightClicked`; `TabsReordered` with `ReorderFromIndex` and `ReorderToIndex` (the index the
  tab ends up at). `Geometry` gives the bar and tab list rectangles and `ContentEnd`, where the
  tabs and new-tab button end: the bar from there on is empty, for a window drag area.
- **Dragging**: `Drag.Active` is set while a tab is dragged, with its `StableID`;
  `Drag.OutsideBar` while it is off the bar with tear-out allowed, when the strip closes the gap
  behind it. `Drag.EndedOutside` reports a drop off the bar, to open the tab in a new window.
  `HitTestBar` says which tab, if any, is under a point, for drops from elsewhere.
- **Keyboard**: the strip is one Tab stop, the active tab. The arrow keys along the strip move
  between tabs, Enter or Space selects the focused one, and Delete or Backspace closes it if it is
  closable and close buttons are shown. The tab actions in [Input](input.md) switch, open and
  close tabs while focus is in the tab set's keyboard scope.
- **Content**: `BeginContent`/`EndContent` build the panel, which slides and fades in when the
  active tab changes. `BeginTransition`/`EndTransition` with `SeedTransition` give the same motion
  to content outside a tab set.
- **Harness**: the root is a `tabs` element with `data.count`, `data.activeIndex`,
  `data.activeKey`, `data.collapsed` and `data.vertical`. Each tab is `__tabs_item:<StableID>`,
  a `tab` with `data.label`, `data.key`, `data.selected` and `data.closable`; its close button is
  `__tabs_close`. The bar is `__tabs_bar`, the scrolling list `__tabs_scroll` and the new-tab
  button `__tabs_newtab`. Use `--path` when a window has more than one tab set.