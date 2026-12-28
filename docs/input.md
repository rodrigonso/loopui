# Input

Components handle their own input. This is for shortcuts, custom components, dragging and drops.

## Keyboard focus

| Option | Does |
|---|---|
| `.KeyboardFocusable()` | A Tab stop. Enter and Space click it. |
| `.KeyboardActivatable()` | A Tab stop for elements that read keys with `ConsumeKeys`. |
| `.AcceptsText()` | Receives typed text while focused. Shortcuts that could type text don't fire. |
| `.SkipTabOrder()` | Leaves the Tab order; clicks and code can still focus it. |
| `.ArrowNav(ArrowNav::Horizontal\|Vertical\|Both)` | Arrow keys move between the children. |
| `.CaptureTab()` | Receives Tab. Escape or F6 releases it. |
| `.SuppressKeyboardFocusRing()` | For components that draw their own. |

`SetKeyboardFocus(id)` and `ClearKeyboardFocus()` move focus. Disabled elements can't have it.
`GetKeyboardFocus()` is where keys go. `GetLogicalFocus()` is what to show as focused while a context menu
is open.

Read a focused element's keys with `ConsumeKeys`. Return `true` for each key you use:

```cpp
ConsumeKeys(result, [&](const KeyboardOp& op) {
    if (op.Kind != KeyboardOpKind::Navigate || !op.Navigate.DeltaX) return false;
    value += op.Navigate.DeltaX;
    return true;
});
```

Keys you don't use go to later `ConsumeKeys` and `Use` calls, then move the focus or scroll the page. Return
`true` at a limit too, such as a slider at its maximum, so the page doesn't start to scroll. While an
`.AcceptsText()` element is focused, only Page Up and Page Down scroll.

A container that needs keys before its children passes its element instead of a result, in `Begin`. Set
`element.Behavior.HandlesCancel` while Escape should cancel an edit instead of closing the dialog.

**Focus scopes.** Overlays keep focus inside with `.FocusScope()` and `PushFocusScope(id, options)` /
`PopFocusScope(id)`, which restores the previous focus. `Overlay::SetDefaultFocus(state, id)` picks the first.
`FocusScopeOptions::Navigation` is `Trap` (dialogs), `DismissOnTab` (menus), `DismissAtBoundary` or
`PassThrough`.

**Context menus.** Call `DropdownMenu::HandleContextMenu(menu, result)` after building the trigger. It opens
on right-click, Shift+F10 and the Menu key.

## Actions and hotkeys

Register actions in `App::Initialize`, then use them wherever they should work:

```cpp
UI::Input::ActionHandle openSettingsAction = UI::Input::RegisterAction(
    S("notes.openSettings"),
    UI::Input::ActionOptions{}
        .Label(S("Open settings"))
        .Default(Input::PrimaryChord(Input::Keys::Character(u','))));

if (UI::Input::Use(openSettingsAction)) OpenSettings();
```

- `PrimaryChord` is Ctrl on Windows and Cmd on macOS. Characters are lowercase: bind `z` with Shift, not `Z`.
- `Use` works only in frames that call it, and also behind a modal. Pass `false` as the second
  argument to disable it.
- Actions fire once per press unless registered with `.AllowRepeat()`.
- A chord belongs to one action. Registering one that is taken fails.
- Shortcuts that could type text don't fire while an `.AcceptsText()` element is focused, such as a field you
  can edit.

Show an action's shortcut with `.Action(handle)` on a menu item or a button. It is display only: still call
`Use`.

### Built-in actions

`UI::Input::Builtins` has editing, clipboard, focus and tab actions, with each platform's shortcuts. Editing
and focus actions are locked. The rest can be rebound: `tabs.*`, `item.reorder*`, `nav.releaseKeyboardCapture`,
`nav.focusMenuBar`, `nav.contextMenu` and `runtime.toggleDebugOverlay` (Primary+Alt+`).

`UI::Tabs` handles its own shortcuts, unless you set `Tabs::Options::HotKeys.Enabled(false)`. To take a
default for your own action, call
`UI::Input::ClearDefaultBindings(UI::Input::Builtins::CloseTab)` before `RegisterAction`.

### Rebinding

`SetBindings`, `ClearBindings`, `ResetBindings` and `ResetAllBindings` change and save an action's shortcuts, up
to eight each. `SetBindings` returns `BindingChangeStatus::Conflict`, with the owner, if a chord is taken.
`BeginCapture(action)` records the next chord the user presses, and `GetCaptureResult` reports it. `GetActions`
lists everything for a settings page.

### Raw keys

Read events in `App::Begin`, before the UI does:

```cpp
for (UI::Event* event = nullptr; UI::NextEvent(&event);)
{
    if (event->Kind == UI::EventKind::Key && event->Action == UI::Input::Builtins::Copy) { /* ... */ }
}
```

`UI::ConsumeEvent` stops the UI from seeing an event. For typed text, use `Text` events, not keys. Test
modifiers with `HasPrimaryModifier`.

## Presses and dragging

| Option | A press |
|---|---|
| `.Draggable()` | Drags at once, for sliders and splitters. |
| `.Draggable(UI::DragMode::Threshold)` | Clicks, or drags once it has moved far enough. |
| `.Draggable(false)` | Never drags. |

```cpp
const auto result = UI::ResultFromElement(&item);
const auto drag = UI::GetDragState(item.ID);
if (result.Activated()) { /* open the item */ }
if (result.DragStarted()) { /* show a preview at drag.PressPosition */ }
if (result.DragEnded()) { /* hide it; commit only if drag.Released */ }
```

A drag between two frames can report both `DragStarted()` and `DragEnded()`. Escape cancels, setting
`drag.Cancelled`. Lists, trees, tables and tabs reorder by themselves; to handle a row's drag yourself, pass
`UI::DragMode::Threshold` to `BeginRow` and leave reordering off.

## Wheel routing

Containers route the wheel themselves, and Shift scrolls sideways. A custom scroller does the same with:

```cpp
const UI::WheelDelta delta = UI::ResolveWheelDelta(*event, UI::ScrollableAxes(element));
```

The delta is in physical pixels. The scroller also [reports its ends](ui.md#scrolling-from-code), so that the
page scrolls when it can't. Trackpad gestures stay with the container they started in. Pinches arrive as
`UI::EventKind::Magnify`, where a `MagnifyDelta` of 0.1 is 10% larger.

## Touch input

A tap clicks, one finger scrolls, and two fingers pan or pinch. `.TouchAction(UI::TouchAction::None)` gives an
element one-finger drags as pointer input, for canvases and sliders.

## Dropping from other apps

Mark an element `Droppable` to take files, links, text and images from other apps:

```cpp
UI::BeginContainer(S("library"), UI::ElementOptions{}
    .Width(UI::SizeFill()).Height(UI::SizeFill())
    .BackgroundColor(state->LibraryHovered ? highlight : background)
    .Droppable(Input::DropKind::Files | Input::DropKind::Image | Input::DropKind::Urls));
const UI::ElementResult library = UI::EndContainer();
state->LibraryHovered = library.DropHovering();
if (library.Dropped())
{
    const Input::DropPayload* payload = UI::GetDropPayload(library.Box->ID);
    for (u32 i = 0; i < payload->FileCount; i++) Import(payload->Files[i]);
    if (payload->Has(Input::DropKind::Image)) ImportPng(payload->Image.Png, payload->Image.PngSize);
    else if (payload->UrlCount) Download(payload->Urls[0]);
}
```

- The payload lasts until the next frame: copy what you keep. It has `Files`, `VirtualFiles` (name and
  bytes), `Urls`, `Text`, `Html` and `Image` (PNG).
- Browsers offer an image in several of these forms. `Input::FindHtmlImageSource` finds its URL in HTML.
- `Truncated` is set past 4096 files, 64 URLs, 64 virtual files or 256 MB.
- `UI::GetDropState()` describes the drag over the window.
- macOS doesn't give virtual files.

Test drops with [`loopui drop`](harness.md#drops-from-other-apps).
