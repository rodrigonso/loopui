# Input

How wheel, keyboard and shortcut input, and drops from other apps, reach the UI described in
[Building UI](ui.md).

## Wheel routing

Scroll containers route the wheel onto axes automatically; nothing has to be wired up for
Shift+wheel to scroll sideways. `UI::ScrollableAxes` reports which axes an element can absorb, and
`UI::ResolveWheelDelta` turns an event into pixels on those axes:

```cpp
const UI::ScrollAxes axes = UI::ScrollableAxes(element);
const UI::WheelDelta delta = UI::ResolveWheelDelta(*event, axes);
```

Both are public so a surface that scrolls something other than an `Element` — a virtualized list,
a text document, a terminal — routes the wheel the same way the framework does, instead of
re-deriving the rules:

- An axis that is not offered never absorbs a delta.
- With one axis offered, the other axis's delta folds into it. This is one-directional by design:
  a plain mouse only ever reports Y, so a horizontal surface has to accept it or a mouse could not
  drive it at all, while folding X into Y would turn a deliberate sideways swipe into vertical
  motion.
- With both offered, the wheel keeps its own axis and Shift redirects Y onto X. A device that
  already reported sideways is left alone, so a precision touchpad scrolls diagonally.
- A horizontally laid out container that overflows only sideways takes the plain wheel through
  the one-axis fold above; one that overflows both ways scrolls like any other, vertically
  unless Shift is held.

Each event goes to the deepest container under the pointer that can still move in its direction,
so an inner list at its end hands the wheel on to the page around it; see
[Scrolling from code](ui.md#scrolling-from-code) for how a custom scroller reports its ends.

## Keyboard focus

A window starts without focus unless a control requests it. Tab visits the first eligible stop;
Shift+Tab starts at the last. Raw elements are not focusable by default. `.SkipTabOrder()` removes
a stop from sequential navigation, not from clicks, arrow navigation or programmatic focus.
Disabled elements and their descendants cannot take focus or receive edits. Disabling a picker
or its parent closes its popup. Read-only fields remain focusable for selection and copying.

`.KeyboardFocusable()` makes a focused control `Hot`: Enter (including keypad Enter) or Space
invokes it. `.KeyboardActivatable()` makes it `Active` as soon as it receives focus, so a text
field accepts typing immediately. The target determines the state regardless of how focus arrived.
Use `SetKeyboardFocus(id)` to focus an eligible target or `ClearKeyboardFocus()` to clear it.
`ListView`, `GridView`, `TreeView` and `TableView` apply focus, Tab order and capture options to the
scrollable body. The surrounding frame is not a second Tab stop.

Tab normally moves focus. `.CaptureTab()` opts into receiving Tab and Shift+Tab as `KeyboardOpKind::Tab`
with `TabDirection` of `1` or `-1`. It doesn't turn a button into a text target: Enter and Space
still invoke it. Escape or F6 releases capture without deactivating the control;
`GetKeyboardFocus().TabCaptured` reports this separately from focus. Escape has one owner: first
Tab capture, then a local edit, then the innermost scope. Set `element.Behavior.HandlesCancel`
on a field or its container while a local edit needs `KeyboardOpKind::Cancel`. Otherwise the
scope handles dismissal; child controls need not close their popup on Escape.

Focused controls expose ordered keyboard operations for the current frame on
`ElementResult::Keyboard` (`KeyboardOps`, a frame-owned `SpanView<KeyboardOp>`). Containers that
need keyboard input before emitting their children can call `TakeKeyboardInput(element)` during
`Begin*`; it is idempotent within that frame and returns the same `KeyboardOps`. Every active
control receives bursts of text, edits, and navigation in order in a single frame. A submit,
cancel, or focus change separates runs: if you type `a`, Tab, `b` in one burst, `a` reaches the
original field before focus moves and `b` reaches the next field. This also applies to buttons:
Enter followed by Tab invokes the original button, and each queued Tab moves focus once.

### Raw keys and shortcuts

A shortcut annotates a `Key` event instead of replacing it. Inspect unconsumed events in `App::Begin`
before normal UI dispatch. Reading an event doesn't claim it; `UI::ConsumeEvent` removes the key
and its action together. Shortcut capture runs before `App::Begin`.

```cpp
for (UI::Event* event = nullptr; UI::NextEvent(&event);)
{
    if (event->Kind != UI::EventKind::Key) continue;
    if (event->Action == UI::Input::Builtins::Copy) { /* inspect event->Key and event->Modifiers */ }
}
```

`event->IsTextKey()` is a classification, not proof of text delivery. Use `Text` events for
committed Unicode scalars. A key can produce no text or several scalars; text can arrive without a key.

A newly entered focus scope focuses its first Tab stop. `Overlay::SetDefaultFocus(state, id)`
nominates the element to focus instead. It applies only while the modal holds no focus target of
its own, so it seeds focus on open and re-seeds when the focused element stops being built,
without pulling focus back from wherever the user has since moved it.

`.ArrowNav(ArrowNav::Horizontal|Vertical|Both)` enables spatial arrow-key navigation within a
container while letting Tab cross its boundary. An arrow moves to the nearest candidate on screen in
its direction, preferring candidates in the scrolling container that holds the focused element, so a
list or tab strip is walked to its end before focus leaves it. Modal overlays and flyouts mark their
container `.FocusScope()` and push it with `PushFocusScope(id, options)` / `PopFocusScope(id)`.
Each scope owns its focus and capture. Popping resumes the previous scope if its target is still
valid. Pass `{ .HoldsCancel = true }` to handle Escape yourself. `FocusScopeOptions::Navigation`
defaults to `FocusScopeNavigation::Trap` for dialogs. Menus and simple list pickers use
`DismissOnTab`: Tab or Shift+Tab closes the popup chain and continues from the trigger.
`DismissAtBoundary` visits the popup's own stops first, then continues outside without wrapping.
A keyboard-activated menu bar uses `PassThrough` so clicks and navigation can leave it.

Up or Down opens a focused `ComboBox`, `MultiSelect` or `TreeSelect`. A searchable list takes
arrow input from its search field instead of adding a second Tab stop. In `TreeSelect`, Left and
Right navigate branches when the field is empty and move the caret otherwise. Filtering highlights
the first direct match, not its ancestors. Enter takes the highlighted row. Clicking a `MultiSelect`
row returns focus to search. With `MultiSelect::Params::ShowSelectAll` enabled, Tab visits **Select all** and **Clear** before
leaving the popup.

Use `GetKeyboardFocus()` for input and caret visibility. `GetLogicalFocus()` is for presentation,
such as painting a selection while the keyboard navigates a context menu. Independent scopes
(the default) start their own context. A `FocusScopeMode::Transient` scope inherits the logical
focus underneath it, or uses its `Origin` element's nearest focusable ancestor (including itself).
Call `DropdownMenu::HandleContextMenu(menu, result)` after building the trigger to support both
right-click and `nav.contextMenu` (Shift+F10 or the Menu key). Keyboard invocation anchors to the
focused control and selects the first enabled item. `OpenAtMouse` remains available for custom
pointer gestures. Only the originating pane shows its selection, even if another pane will regain
focus on dismissal. Submenus inherit that origin; ordinary dropdowns and dialogs do not.

The generic focus ring renders after normal content for both hot and active focus. Use
`.SuppressKeyboardFocusRing()` only when a component deliberately supplies its own visual.

## Actions and hotkeys

Every keyboard binding in the framework lives in one catalog: the platform's text-editing
conventions, focus navigation, and application shortcuts alike. There is no second table and no
privileged set of keys that bypasses it, so a collision between an app shortcut and `Ctrl+C` or
`Tab` is a diagnostic at registration rather than a shortcut that validates, persists, and then
silently never fires.

Register app actions during `App::Initialize`, after runtime settings have loaded and before
LoopUI closes registration:

```cpp
UI::Input::ActionHandle openSettingsAction = UI::Input::RegisterAction(
    S("notes.openSettings"),
    UI::Input::ActionOptions{}
        .Label(S("Open settings"))
        .Description(S("Show the application settings"))
        .Default(Input::PrimaryChord(Input::Keys::Character(u','))));
```

`RegisterAction` returns an opaque `ActionHandle`. Keep that handle in app state and use it for
dispatch, rebinding, capture and queries; the string id remains the durable persistence key.
Use `.Defaults(staticArray)` when an action has several default chords.

Then activate and query the action where it applies:

```cpp
if (UI::Input::Use(openSettingsAction))
{
    OpenSettings();
}
```

`PrimaryChord` uses `Ctrl` on Windows and Command on macOS. Printable bindings store the logical
Unicode character produced by the active layout (with top-row digits `0`–`9` resolving directly
across shifted number rows like AZERTY, and non-Latin layouts falling back to Latin letter positions
so shortcuts like `Ctrl+C` still fire in Cyrillic, Greek, Arabic, or CJK). A binding to `z` follows
`z` across QWERTY, AZERTY and Dvorak layouts. Cased characters are lowercase plus a separate Shift
modifier, so a binding to an uppercase letter is rejected (`RegisterAction` fails, `SetBindings`
returns `InvalidBinding`): bind `z` with Shift instead of `Z`. Non-printable keys use
`Input::KeyCode`; pointer buttons are not keyboard keys.

### Built-in actions

The framework defines built-ins in a static table, with handles in `UI::Input::Builtins`
(such as `UI::Input::Builtins::Copy`): caret movement,
word and document navigation, delete, clipboard, undo and redo, confirm and cancel, and focus
navigation. It also owns browser-style tab management: next/previous, select tab 1 through 9,
new tab and close tab. Their default chords depend on the platform, so
`edit.moveLineStart` is `Home` on Windows and `Cmd+Left` on macOS, where `Home` and `End` go to
the start and end of the document, as Cocoa has them. Either way, `Home` and `End` send a slider,
a split view or a list to its ends.

Core editing and focus actions are **locked**: enumerated by `GetActions` and reserving their chords
against the rest of the catalog, but not rebindable. `SetBindings`, `ClearBindings` and
`ResetBindings` on one return `BindingChangeStatus::Locked`, and `BeginCapture` refuses. The
remaining built-ins are rebindable like an app's own: `nav.releaseKeyboardCapture` (F6),
`item.reorderPrevious` and `item.reorderNext` (Alt+Up and Alt+Down), `nav.focusMenuBar`, `nav.contextMenu`, and all
`tabs.*` actions (`UI::Input::Builtins::TabActions`).

`UI::Tabs::BeginBar`/`EndBar` consume the tab actions only in the active keyboard-navigation scope,
and the nearest nested tab set to keyboard focus wins. On Windows that includes `Ctrl+Tab`,
`Ctrl+Shift+Tab`, `Ctrl+1..9`, `Ctrl+T` and `Ctrl+W`; macOS uses its Command-based conventions.
Tab 9 means the last tab. New and close fire only when the tab control shows the corresponding
button, and `Tabs::Options::HotKeys.Enabled(false)` opts a control out. A caller that draws its own
tab buttons can reach the same index math without a bar through `UI::Tabs::ConsumeHotkeys`, or
consume individual built-ins directly with `UI::Input::Use(UI::Input::Builtins::CloseTab)`. To
claim an unlocked built-in's default chord for an app action, call
`UI::Input::ClearDefaultBindings(...)` during `App::Initialize` before `RegisterAction` (for
example `ClearDefaultBindings(UI::Input::Builtins::CloseTab)` or
`ClearDefaultBindings(UI::Input::Builtins::TabActions)`).

Attach one to a menu row with `.Action(...)` and the row displays the chord that will actually
fire:

```cpp
UI::DropdownMenu::BuildItem(S("copy"), menu, S("Copy"),
    UI::DropdownMenu::ItemOptions{}.Action(UI::Input::Builtins::Copy));
```

### Showing a chord on a button

`UI::Button::Build` takes the same `.Action(...)`, and renders the bound chord as a trailing
`Badge::BuildHotKey`. It is **display only**: the button does not consume the action and does not report
it through `Activated()`, so the two stay independent and the action still fires only where `Use` is
called. An action whose bindings the user cleared draws no badge rather than a stale one.

```cpp
if (UI::Button::Build(S("create_note"), SString_Literal(frame, S("Create new note")),
        UI::Button::Options{}
            .Leading(UI::Button::Affix{}.Icon(UI::IconId::Add))
            // The label takes the free space, so the badge trails against the edge.
            .Label(UI::TextOptions{}.Width(UI::SizeFill()).TextOverflow(Renderer::TextOverflow::Ellipsis))
            .Action(state->CreateAction)).Activated())
{
    CreateNote();
}

if (UI::Input::Use(state->CreateAction)) CreateNote();
```

The badge sits behind an auto margin, so a content-sized button is laid out exactly as it was
without one and only a stretched button pushes the badge to its trailing edge. `Button::BuildIcon`
ignores `.Action(...)`: a badge would cost it the squareness its padding exists to guarantee.

### The scope ladder

Every action declares an `ActionScope`, and the frame runs the scopes in order:

| Scope | Consumed by | When |
|---|---|---|
| `ActiveElement` | the element that owns keyboard input, via `ElementResult::Keyboard` / `TakeKeyboardInput` | first |
| `NavRoot` | focus navigation and scoped components such as `UI::Tabs` | only in the active keyboard scope |
| `Global` | `Use()` callers, when they run | application fallback |

A bare arrow is a single `ActiveElement` action. Focus navigation consumes it when nothing is
active, which is how the same key moves focus in one context and the caret in another.

| Concern | Rule |
|---|---|
| **Resolution** | Before `App::Begin`, one pass matches key presses and repeats against the catalog and sets `UI::Event::Action`. An empty handle means no match. |
| **Precedence** | The scope ladder governs ownership. Global shortcuts on text-capable keys are suppressed while keyboard focus is active. |
| **Eligibility** | Global app actions are fallbacks. Register them once, then call `Use` on every frame where each action should be eligible to fire. Framework-scoped actions are consumed by their owning UI component instead. |
| **Suppression** | A modal is a focus boundary, not an input sink: it scopes focus navigation and `NavRoot` actions, and a `Global` action behind it stays eligible. Withdraw it for the frame with `UI::Input::Use(action, false)`, or stop building the component that calls `Use` at all. When several places call `Use` on one action in a frame, it is eligible if any of them enables it. |
| **Uniqueness** | Bindings are globally unique across the catalog, built-ins included. Registering or rebinding onto a chord another action already owns is rejected; UI position and current eligibility do not create exceptions. |
| **Repeat** | App actions fire once by default. Register with `.AllowRepeat()` only when holding the shortcut should repeat it. Built-ins repeat. |
| **Bindings** | An action supports up to eight chords. Modifiers match exactly except those in `Binding::OptionalModifiers`. `GetBindings`, `GetDefaultBindings` and `GetBindingLabel` read the effective catalog state used for dispatch by `ActionHandle`. |
| **Persistence** | `SetBindings`, `ClearBindings`, `ResetBindings` and `ResetAllBindings` persist through LoopUI's `hotkeys` settings section, which maps each rebound action's id to its chords. Locked actions never write an override, and a saved rebind for an id nothing registers is dropped once `App::Initialize` returns. |

Saved bindings never stop an app from starting. A saved set that is malformed, or collides with
the catalog, is dropped for the action's defaults. A default that a user has since rebound another
action to is left unbound, with a warning in the log, and comes back at a later launch once
nothing holds it. Only defaults that collide with each other fail `RegisterAction`.

`SetBindings` validates the whole replacement before saving. A collision anywhere in the catalog
returns `BindingChangeStatus::Conflict` with the existing action handle, id and chord. It never
silently unbinds the existing action.

`BeginCapture` consumes the next eligible chord before normal dispatch; `GetCaptureResult` reports
whether it was applied, cancelled with Escape, or rejected by validation. By default the captured
chord replaces all of the action's bindings; `BeginCapture(action, slot)` replaces only binding
`slot`, or adds one when `slot` is the action's binding count. `GetActions` enumerates
the complete catalog, including each action's handle, scope, lock state and persistence id, for a
shortcut settings UI.

`Use(action)` consumes a matching key from the frame's event queue.
When the same shortcut arrives twice in one frame, `Use` consumes the first press and defers the
second with the keyboard input that follows it. Both presses run before a subsequent Tab moves focus.
The runtime debug overlay is a normal catalog
action under `runtime.toggleDebugOverlay`, bound by default to Primary+Alt+` (Ctrl+Alt+` on Windows,
Cmd+Option+` on macOS, where Cmd+` belongs to the system's window switching), and can be rebound
through the same API.

Scroll events carry floating-point X/Y deltas with an explicit `Input::ScrollUnit` and
`Input::GesturePhase` (`None` for discrete mouse wheels; `Began`, `Changed`, `Momentum`, `Ended`,
`Cancelled` for precision touchpads on Windows via DirectManipulation and macOS via AppKit). `Line`
input uses LoopUI's UI-owned wheel step and easing; `Pixel` input (`evt->IsPreciseScroll()`) is
applied directly in logical pixels so 2D diagonal touchpad panning and native momentum are retained
without OS rail-locking. Active touchpad scroll gestures stay latched to the container that accepted
the gesture through momentum until `Ended`/`Cancelled`, so hitting a nested scroll edge mid-swipe
does not bleed into an ancestor container. Positive deltas increase the corresponding content scroll
offset.

By default, wheel events and new gestures at a scroll boundary can scroll an ancestor.
Set [`.ScrollChaining(false)`](ui.md#scrolling-from-code) on the inner container to keep
them there on axes with overflow. This does not change the target of an active gesture.

Two-finger pinch-to-zoom gestures arrive as `UI::EventKind::Magnify` events carrying `MagnifyDelta`
(fractional scale change matching macOS `NSEvent.magnification`, e.g. `+0.1` for +10%),
`GesturePhase`, and logical pointer `Position`.

## Presses and dragging

Use `.Clickable().Draggable()` for direct manipulation (splitters, sliders and canvases). A left
press starts the drag immediately. `.Draggable(false)` and `.Draggable(UI::DragMode::None)`
disable it. For an item that opens on click but can also be dragged, opt in to a threshold:

```cpp
auto& item = UI::MakeElement(S("item"), UI::ElementOptions{}
    .Width(UI::SizePixels(160)).Height(UI::SizePixels(32))
    .Clickable().Draggable(UI::DragMode::Threshold));
const auto result = UI::ResultFromElement(&item);
const auto drag = UI::GetDragState(item.ID);
if (result.Activated()) { /* open item */ }
if (result.DragStarted()) { /* start preview at drag.PressPosition */ }
if (result.DragEnded()) { /* remove preview; commit only if drag.Released */ }
```

- Press captures the pointer and gives pressed feedback. Until recognition, `DragStarted()`,
  `MouseDragging(Left)` and `GetDragState()` don't report a drag for that press.
- Movement must exceed the distance from the original press on **either** axis. The boundary
  itself is inside. Windows uses the system drag metrics at 96 DPI; macOS and the offscreen
  harness use four logical units per axis. Small movements don't accumulate.
- Crossing the boundary starts the drag once. Returning to the item doesn't restore the click.
  The original press remains available; movement samples begin at recognition. A complete
  drag between frames can report both `DragStarted()` and `DragEnded()` in one result.
- Release inside before recognition is a normal click. Escape or capture loss cancels without
  clicking. Only a recognized drag reports an end; check `drag.Cancelled` before committing.
  Keyboard activation is independent. Internal drags don't automatically deliver OS drop payloads.

Reorderable list rows, grid column headers, and tabs with reorder or tear-out enabled use
threshold recognition. Small movements still select or sort. Crossing the threshold suppresses
that click even if the item ends up in its original slot. The threshold recognizes the gesture;
passing a neighboring item's midpoint determines the reorder destination.

For application-owned drags, pass `.Draggable(UI::DragMode::Threshold)` in the options to
`ListView::BeginRow` or `TreeView::BeginRow`, and read the result from `EndRow`. Leave built-in
list reordering off to handle row movement yourself.

## Touch input

Touch contacts (`Input::EventKind::TouchDown`, `TouchMove`, `TouchUp`, `TouchCancel` on Windows
`WM_POINTER*`) are resolved on the UI thread against element hit targets:

- **Default (`UI::TouchAction::Auto`):** A 1-finger tap synthesizes a primary pointer click without
  leaving sticky hover (`HoverSuppressed` clears on the next real mouse move or press). Dragging
  past the touch slop threshold scrolls scrollable containers 1:1 with `ScrollUnit::Pixel`, followed
  by bounds-aware exponential deceleration momentum on release. Two fingers resolve to either
  `Magnify` (pinch) or 2-finger `Scroll` (pan).
- **Direct manipulation (`ElementOptions::TouchAction(UI::TouchAction::None)`):** Opts an element
  out of 1-finger scroll interception so dragging delivers immediate pointer press/move/release
  events (used by sliders, splitters, scrollbars, color pickers, and custom canvases), while two
  fingers emit simultaneous pan (`Scroll`) and pinch (`Magnify`) events.

## Dropping from other apps

Files from a file manager, and a link, text or an image from a browser, can be dropped on an
element marked `Droppable`. A drop lands on the deepest `Droppable` element holding what a click
at that point would reach, so an overlay or a modal's scrim keeps it from what is behind, and a
disabled element takes none. Elsewhere the OS shows the drag refused.

```cpp
UI::BeginContainer(S("library"), UI::ElementOptions{}
                                     .Width(UI::SizeFill())
                                     .Height(UI::SizeFill())
                                     .BackgroundColor(state->LibraryHovered ? highlight : background)
                                     // Take only files and images, and a browser's links to them.
                                     .Droppable(Input::DropKind::Files | Input::DropKind::Image | Input::DropKind::Urls));
// ...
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

| Call | Gives |
|---|---|
| `.Droppable()` / `.Droppable(kinds)` | An element that takes drops: all kinds by default, or an `Input::DropKind` bitmask. A drag offering none of those kinds falls through to an enclosing `Droppable` element, or is refused; the OS backend reads only the accepted kinds on drop. |
| `UI::GetDropState()` | While a drag is over the window: `Active`, its logical `Position`, its `Summary` (the `Kinds` it offers and its `FileCount` and `VirtualFileCount`, before any data is read) and the `TargetID` that would take it. |
| `ElementResult::DropHovering()` | The element would take the drag if it were let go now. Style it from the result, as the example does: when the target changes, the UI runs another frame, so the look follows. |
| `ElementResult::Dropped()`, `UI::GetDropPayload(id)` | A drop landed on the element this frame, and what it carries. The payload lasts until the next frame begins, as frame memory does: copy what must last. |

A payload holds what the other app offered, as `Kinds` says: `Files` (paths), `VirtualFiles`
(each a `Name` and its `Bytes`, as a browser offers a dragged image or a mail app an
attachment), `Urls`, `Text`, `Html` with its `HtmlSourceUrl`, and an `Image` as PNG bytes with its
`Width` and `Height`, whatever form it came in. A browser's image usually comes as several of
these at once; `Input::FindHtmlImageSource` finds the `<img src>` in its HTML when nothing else
says where it came from. One drop keeps to `Input::MaxDropFiles` paths (4096),
`MaxDropUrls` (64), `MaxDropVirtualFiles` (64) and `MaxDropBytes` (256 MB) in all; past a cap the
rest is left out and `Truncated` is set.

Escape cancels a drag, and leaving the window ends it, as the OS has it; the state clears either
way. The OS's drop feedback follows the UI: the window answers with what the UI found in its last
frame, a copy, or a link where the other app allows only that, never a move, which would have a
file manager delete what it moved.

| Platform | Reads |
|---|---|
| Windows | An OLE drop target: `CF_HDROP` paths; `FileGroupDescriptorW` with `FileContents` in memory or as a stream; `UniformResourceLocatorW` and Firefox's `text/x-moz-url`; `CF_UNICODETEXT`; `HTML Format`; and `PNG`, or else `CF_DIBV5` or `CF_DIB` encoded as PNG. The shell draws the drag's image over the window. |
| macOS | A dragging destination: file and web URLs, text, HTML, and PNG, or TIFF encoded as PNG. File promises are not read, so a browser's image comes as its link, HTML and pixels, without a virtual file. |

`Droppable` names a drop target whatever the drag's source; drags within the app
(`Draggable`, `GetDragState`) route themselves and don't read it. Under the harness,
[`loopui drop`](harness.md#drops-from-other-apps) drags things in, and `state.dropTarget` marks
the element that would take the drag.
