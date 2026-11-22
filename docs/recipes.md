# Recipes

## Show text

```cpp
UI::Text(S("greeting"), SString_Literal(UI::GetArena(), S("Hello!")));
```

## Wrap a paragraph

A `'\n'` always starts a new line. A plain `UI::Text` also wraps between words, as CSS's
`white-space: normal` does, at the width the element is offered, so give it something to wrap
against:

```cpp
UI::Text(S("paragraph"), paragraph, UI::ElementOptions{}
    .Width(UI::SizeFill())
    .TextAlign(Renderer::TextAlign::TopLeft));
```

To keep a label on one line, pass `.TextWrap(UI::TextWrap::NoWrap)`, on the text or on a container
around it, and `.TextOverflow(Renderer::TextOverflow::Ellipsis)` on the text to end it in an
ellipsis when it doesn't fit. A component's own label, and text in a `TableView` or `TreeView`
cell, stays on one line already.

Line breaking is the same portable code `TextInput` and `TextEditor` use (`UI::TextCore`), so a
label breaks where an editor holding the same text would. `TextWrap::Wrap` takes precedence over
`TextOverflow::Ellipsis` — text already being broken to fit is not also truncated to fit.

## Own persistent text

`UI::TextCore` is the single stateful text engine. Its opaque `State` owns content, shaping,
layout, selection and optional editing; there are no separate public layout-cache or editing
state lifecycles. Include `loopui/ui/components/text/text_core.h`.

The UI text subsystem lives in `loopui/ui/components/text/`. `text_core.cpp` combines content,
lifecycle, shaping and range operations; the substantial layout and editing engines remain in
`text_core_layout.cpp` and `text_core_edit.cpp`. `text.cpp` implements labels and the shared
widget helpers declared in `text_internal.h`; inputs and editors retain their own public
headers and implementation files. Renderer backends remain in the platform layer.

```cpp
auto* text = UI::TextCore::MakeState(permanentArena,
    { .Interaction = UI::TextCore::Mode::Selectable });
UI::TextCore::SetText(text, S("Hello"), 5);
const auto* layout = UI::TextCore::ResolveLayout(text, scratchArena,
    availableWidth, nullptr, 14, Renderer::TextStyle_None);
// Use the layout, then eventually release the state before its parent arena.
UI::TextCore::ReleaseState(text);
```

The default mode is `Display`; `Selectable` enables read-only interaction and `Editable`
enables mutation. Editing buffers and undo storage are lazy. Mode transitions preserve content
and selection, and leaving editable mode releases its editing reservations and history.
Widths reflow from compact paragraph metrics without reshaping resident text; edits reuse
unchanged paragraphs. Layout invalidation uses the owned content revision rather than hashing
the whole string. Programmatic changes through `GetText` must use `SString` mutation operations.

Rich-text hosts can use `Retain` and cluster-safe range operations without adopting generic
wrapping. The core copies and deduplicates shaping requests independently of paint colors.
Runs share state-owned storage rather than reserving a separate arena for every inline fragment.
`ShapedRange` is the common borrowed geometry used by all `Draw` overloads. Unleased visual
indices can be overwritten by the next preparation of that run; explicit `PreparedRange` and
`PreparedLines` leases own
stable geometry and keep their runs alive across other preparation, reflow, eviction and state
release. Release each lease explicitly. Prepare ellipsis overflow before painting so drawing
uses a retained ellipsis glyph, never a newly shaped substring. Line geometry is prepared only
on demand; layouts do not retain a second per-line geometry cache or require a preparation arena.
Run metadata shares its shaping generation, paragraph metadata shares its metric generation,
and undo metadata has a right-sized lazy arena. Leases use reusable size-class blocks, with
small allocations sharing generation storage. Empty spill pages are reclaimed except for one
small spare per generation; the last owner releases the generation and its pool. Released run
storage is reset and kept in a small pool for the next one, rather than given back to the OS.

`TextInput` and `TextEditor` each own one core state. Focus, mouse routing, scrolling, submit
policy and widget presentation remain in those hosts. Simple labels shape through one persistent
run cache keyed by the shaping request, not by widget ID, so an unchanged label is shaped once.
The run also keeps the label's face metrics and a full-range view of itself, so a label costs a
lookup per frame. Runs no label used in the last frame are evicted, and the cache's storage is
dropped and rebuilt once the garbage from evicted runs outweighs the live ones, or when the
glyph metrics or the default font change. Wrapped labels reuse the same layout state across
measurement and painting, independently of measurement arena rewinds. Their content and layout
data share frame storage rather than reserving per-label arenas. Temporary `Wrap` layouts use
this same stateful engine and must be released with `ReleaseLayout` before their destination
arena is reset. Short-lived layouts retain complete shaping until release, while persistent
states keep their bounded retention policy. Markdown semantics and cross-message selection
remain application responsibilities.

## Lay out a row

```cpp
UI::BeginContainer(S("row"), UI::ElementOptions{}
    .Row()
    .AlignItems(UI::AlignItems::Center)
    .Gap(UI::Sp(8)));
{
    UI::Text(S("label"), ...);
    UI::Button(...);
}
UI::EndContainer();
```

`UI::Sp(n)` scales a design pixel by the user's font size; `UI::Em(f)` scales by the font size
directly. Prefer them to raw pixels so a layout tracks type scaling. `UI::Theme::Spacing` names
the standard scale — `Sp(Theme::Spacing::M)` rather than `Sp(8)` — so spacing stays on it.

`UI::Theme::Type` does the same for `Em`: `Caption 0.75`, `Small 0.85`, `Compact 0.92`,
`Body 1.0`, `Large 1.15`, `Title 1.25`. Write `Em(Theme::Type::Caption)` rather than `Em(0.75f)`,
so the relationship between two type sizes survives a change to either.

## Handle a button click

```cpp
if (UI::Button(S("save"), SString_Literal(UI::GetArena(), S("Save")),
               UI::ButtonOptions{}.Primary()).Activated())
{
    Save();
}
```

## Edit multi-line text

`TextInput` grows to fit a few lines, up to `MaxLines`, then scrolls with the wheel and an overlay
scrollbar; `TextEditor` owns a viewport, scrolls, and paints only the
lines on screen. Both share one editing core, so keys, selection, undo and clipboard behave
identically. Neither currently supports IME or preedit composition. Line breaking happens in
portable code (`UI::TextCore`) rather than in either renderer backend, so wrapping is the same
on both platforms.

```cpp
// A few lines that grow with the content.
UI::TextInput::Build(S("comment"), commentState,
    UI::TextInput::Options{}.Multiline().MinLines(3).MaxLines(8));

// A document. Enter inserts a newline.
UI::TextEditor::Build(S("body"), bodyState,
    UI::TextEditor::Options{}.WrapText().LineNumbers());

// Output to read, select and copy, which stops scrolling with its last line at the bottom.
UI::TextEditor::Build(S("log"), logState,
    UI::TextEditor::Options{}.ReadOnly().ScrollPastEnd(false));
```

An editor or field with nothing to scroll does not take the wheel, so one nested in a scrolling
page lets the page scroll on past it.

## Use the AppBar

`AppBar` renders the platform-default layout with an optional title. The windowing backend owns
native controls and their safe area; otherwise LoopUI renders its fallback control group.

```cpp
UI::AppBar(S("app_bar"), SString_Literal(UI::GetArena(), S("My App")));
```

For custom content, `BeginAppBar`/`EndAppBar` still establish the height and safe area.
`EndAppBar` makes the remaining empty space draggable unless `AppBarDragArea` registers a
caller-owned replacement. Make that replacement fill the free space so it also keeps platform
controls at the trailing edge.

```cpp
UI::BeginAppBar(S("app_bar"));
{
    UI::Text(S("title"), SString_Literal(UI::GetArena(), S("Workspace")));

    UI::Element& dragArea = UI::MakeElement(S("workspace_drag"), UI::ElementOptions{}
        .Width(UI::SizeFill())
        .Height(UI::SizeFill()));
    UI::AppBarDragArea(dragArea.ID, true);

    UI::AppBarPlatformControls();
}
UI::EndAppBar();

UI::BeginContainer(S("content"), UI::ElementOptions{}
    .Padding(UI::Padding(UI::AppBarHeight(), 0, 0, 0)));
```

## Build a settings dialog

`UI::Settings` already persists on write, so a settings screen owns no state beyond the dialog
itself. One way to build it is a modal whose entire body is a filterable list:

```cpp
// The list is the dialog, so the panel keeps only what a modal must own — position, backdrop,
// shadow — and drops the padding, border and fill the list already draws.
modalOptions.Layout.Padding = UI::Padding(0);
modalOptions.Layout.Border = UI::Border(0);
modalOptions.Style.BackgroundColor = Color{};

if (UI::Modal::BeginBuild(id, state->Modal, modalOptions))
{
    // With no title or footer and no padding, the list fills the dialog's body.
    UI::FilterableListView::BeginBuild(S("settings_list"), state->List,
        UI::FilterableListView::Options{}
            .Height(UI::SizeFit())                      // fits its rows exactly
            .MaxHeight(UI::SizePixels((u16)maxHeight))  // ...up to a cap
            .AutoFocus()
            .ShowCloseButton());

    // BeginBuild has already processed this frame's input, so this is the current filter.
    SString filter = UI::FilterableListView::GetFilterText(state->List);
    BuildFilteredRows(filter, rows, &rowCount);
    UI::FilterableListView::BeginList(state->List,
        { .Rows = {
            .Rows = rows,
            .Count = rowCount,
        } });
    UI::FilterableListView::EndList(state->List);
    UI::FilterableListView::Result list = UI::FilterableListView::EndBuild(state->List);

    if (list.CloseClicked || list.Cancelled) UI::Modal::Close(state->Modal);
}
UI::Modal::EndBuild(state->Modal);
```

Three things generalise beyond this dialog:

- **Emit nothing while it is closed.** `Modal::BeginBuild` returns false then, and
  `FilterableListView` seeds its cursor and focus on the first frame it appears after not being
  built, so the filter is re-focused on every open for free.
- **A flyout opened from a row is emitted after the list, not inside it.** Rows are recycled, so a
  `ComboBox` popup anchored to a trigger drawn in one must outlive it — and its `State` belongs to
  the dialog rather than the loop.
- **Rows have stable keys and explicit selectability.** Filtering may insert or remove section headers
  without moving the cursor to an unrelated setting, and structural rows remain observable without
  participating in list activation.
- **The list owns the arrow keys and Enter**, so a control inside a row is not on the keyboard's
  path. `Result::ActivatedIndex` identifies the eligible row activated in the current filtered model.

Register the action during initialization:

```cpp
static constexpr Input::KeyChord OpenSettingsBinding =
    Input::PrimaryChord(Input::Keys::Character(u','));

state->OpenSettingsAction = UI::Input::RegisterAction(
    S("app.openSettings"),
    UI::Input::ActionOptions{}
        .Label(S("Settings"))
        .Description(S("Open application settings"))
        .Default(OpenSettingsBinding));
```

The button and per-frame action use remain independent:

```cpp
if (UI::Input::Use(state->OpenSettingsAction))
{
    Notes::SettingsModal::Open(state->Settings);
}
```

## Build a menu

`UI::DropdownMenu` hangs off a trigger with `Params::FromResult`, or off the pointer with
`OpenAtMouse`:

```cpp
UI::DropdownMenu::BeginBuild(S("file_menu"), state->Menu,
    UI::DropdownMenu::Params::FromResult(trigger));
{
    if (UI::DropdownMenu::Item(S("open"), state->Menu, S("Open")).Activated()) Open();
    UI::DropdownMenu::Separator(state->Menu);
    if (UI::DropdownMenu::Item(S("quit"), state->Menu, S("Quit")).Activated()) Quit();
}
UI::DropdownMenu::EndBuild(state->Menu);
```

While the menu is closed, `Item`, `Separator`, `SectionHeader` and submenus build nothing, so the
block above can run every frame. A row built by hand with `BeginItem`/`EndItem` goes inside
`if (UI::DropdownMenu::AcceptsContent(state->Menu))`; `BeginItem` on a closed menu stops the app
with a message saying so.

A row can open a nested menu with `BeginSubmenu`/`EndSubmenu`; its rows use the same state:

```cpp
UI::DropdownMenu::BeginSubmenu(S("file_menu_open_in"), state->Menu, S("Open in"));
{
    for (u32 i = 0; i < editorCount; i++)
    {
        if (UI::DropdownMenu::Item(editors[i].Id, state->Menu, editors[i].Name).Activated())
        {
            OpenIn(editors[i]);
        }
    }
}
UI::DropdownMenu::EndSubmenu(state->Menu);
```

Submenu ids must be unique. Hover or click opens them; Right and Enter open the cursored submenu,
Left and Escape close one level, and a command or a click outside closes the whole menu. Typing
moves the cursor to the next enabled row whose label starts with the typed letters; typing one
letter again goes on to the next row starting with it.

Opening a menu from the keyboard puts the cursor on its first row. The arrows skip disabled rows
and wrap around, Home and End go to the first and last rows, and a long menu scrolls to keep the
cursor in view. Enter or Space activates the cursored row; Space is typed instead while a label is
being typed. Tab closes the menu and returns focus to its trigger. `Separator` draws nothing at the
top or bottom of a menu or next to another one, so rows built conditionally need no extra checks
around it.

A menu opened while a mouse button is held (from the press on its trigger, or a context menu
opened on `MousePressed(MouseButton::Right)`) also takes press-drag-release: drag onto a row and
let go to pick it, or hover a submenu row on the way to open it. Letting go without moving leaves
the menu open; letting go away from the menu and its trigger after a drag closes it.

### Menu bar

`UI::MenuBar` (`flyouts/menu_bar.h`) is a row of menu titles, each opening a `DropdownMenu`.
`BeginMenu` returns the menu's state for the usual `Item`, `Separator` and submenu calls:

```cpp
UI::MenuBar::BeginBuild(S("menu_bar"), state->Bar);
{
    UI::DropdownMenu::State* file = UI::MenuBar::BeginMenu(S("file"), state->Bar, S("File"));
    if (UI::DropdownMenu::Item(S("open"), file, S("Open")).Activated()) Open();
    UI::MenuBar::EndMenu(state->Bar);

    UI::DropdownMenu::State* edit = UI::MenuBar::BeginMenu(S("edit"), state->Bar, S("Edit"));
    if (UI::DropdownMenu::Item(S("copy"), edit, S("Copy"), UI::DropdownMenu::ItemOptions{}.Action(copy)).Activated()) Copy();
    UI::MenuBar::EndMenu(state->Bar);
}
UI::MenuBar::EndBuild(state->Bar);
```

- **Pointer:** pressing a title opens its menu, so press-drag-release works from the bar. While a
  menu is open, moving onto another title switches to its menu, and clicking the open title closes
  it.
- **Keyboard:** the titles are out of the Tab order. The `nav.focusMenuBar` action (F10 on Windows,
  Control+F2 on macOS), or tapping Alt on Windows, focuses the first title; the same again, or
  Escape, returns focus to where it was. Left and Right move between titles, and Enter, Space or
  Down opens one with its first row under the cursor. In an open menu, Left on the top level and
  Right on a row without a submenu open the neighbouring menu, wrapping around the ends.
- **Result:** `OpenIndex`, the open menu's position, or -1.
- **Harness:** the bar is `menuBar` with `data.count` and `data.openIndex`; each title is a button
  with the id given to `BeginMenu`, and its menu is `<id>_menu`.

`DropdownMenu::Result::NavigateOut` is the Left (-1) or Right (+1) a menu didn't use itself, which
is how the bar moves between its menus.
