# UI composition contract

This is the standard for new and migrated core components, not a list of APIs available
in the current SDK. For current usage see [Building UI](ui.md#components) and the
[public headers](../loopui/ui/components/).

## Where to open a scope

**Would an application replace this content while keeping the component's behaviour?**
If so, expose the smallest region that lets it do that. Opening a parent is insufficient
when the application needs to change one child. Don't expose private layout containers.

For example, [#95](https://github.com/rodrigonso/loopui/issues/95) needs a scope inside
one tab, not just the bar or the page. The application can then draw a tinted icon and a
label. Tabs still owns selection, the close button, drag and drop, overflow and transitions.
A colour option can be a useful shortcut, but can't substitute for that boundary.

The application owns presentation **inside** the region. The component owns structural
layout, input, focus, keyboard navigation, accessibility and animation. Expose the context
needed to draw the content (such as selected, disabled or collapsed) during the scope,
not just in the result after it closes.

## Public API

- **Primitives** stay flat: `UI::Text`, `UI::BeginContainer` / `UI::EndContainer`.
- **Controls and composites** use `UI::<Component>::` even when stateless. Offer only
  meaningful forms.
- Name every scope `Begin<Region>` / `End<Region>`, its one-call form `Build<Region>` and
  its types `<Region>Options` / `<Region>Result`. The component itself has no region name:
  `Begin`, `End`, `Build`, `Options`, `Result`. Use `Item` for repeated content and name
  other regions after what they hold: `BeginItem` / `EndItem` / `BuildItem`, `BeginRow`,
  `BeginCell`, `BeginTrigger` / `BuildTrigger`, `BeginHeader`. Use leading and trailing for
  affixes. Reserve the `Build` prefix for one-call forms; a whole-component variant is
  `Build<Variant>`, such as `BuildIcon` or `BuildRange`.
- Order arguments **ID, state, model or value, options**. Omit unused arguments.
  Use `Params` for grouped inputs, `Options` for configuration and `Result` for output.
  Use opaque `State`, `MakeState` and `ReleaseState` only for persistent state. See
  [state lifetime](ui.md#components).
- A `Build*` form calls its public `Begin*` / `End*` pair and shares its options, results
  and behaviour. A private begin is allowed only for a flag the public form can't express,
  such as a fast path for a plain label. Allow default and custom items in the same
  collection. Don't duplicate the rendering path or require a callback to supply children.

## Scope lifecycle

Every `Begin*` requires exactly one matching `End*`, in reverse order, **even when closed**.
Guard only the children of a conditional scope. Target pattern:

```cpp
UI::Modal::Begin(S("details"), state);
if (UI::Modal::AcceptsContent(state))
{
    UI::Text(S("title"), title);
}
auto result = UI::Modal::End(state);
```

`Begin*` returns `Element&` when the scope always has an element, otherwise `void`.
`End*` returns the typed result, or `void` for a region without a result. Neither call
advances an iterator or opens a sibling scope. Use explicit accessors for iteration,
child state and `AcceptsContent`. Diagnose unbalanced or invalid nesting in debug builds.

Keep bookkeeping frame-local. Composition must not require extra persistent state,
heap allocations or layout passes. Preserve stable IDs across reorder, harness inspection,
clipping and virtualization. Only build the rows the collection requests.

## Component inventory

These are **content boundaries**, independent of naming and lifecycle migration. A component
can already expose one region and still need another. Update this inventory when those
boundaries change.

| Existing scopes to retain | Caller owns |
|---|---|
| Container, Card, Button, AppBar, Toolbar, StatusBar | Children |
| FormField, SplitView, Accordion | Field control, pane, accordion header and body respectively |
| ListView, TableView, TreeView | Rows; headers and cells for tables and trees |
| GridView | Each visible tile, using `BeginItem` / `EndItem` or `BuildItem` for a label |
| FilterableListView, CommandPalette | List rows through ListView |
| MenuBar, DropdownMenu, ComboBox | Menu contents and individual menu or picker items |
| Modal, Sheet, Popover, Overlay flyout | Body; footer for Modal and Sheet |
| Toast | Notification content |
| Tabs | Bar, individual tab content and page regions |
| SegmentedButton (single and multi), Breadcrumb, Stepper, RadioGroup | [Individual segment, crumb, step or option content](ui.md#custom-item-content) |
| Chip, Badge, Link, StatusBar items | [Content](ui.md#custom-content), excluding native actions such as chip removal |
| Checkbox, Toggle | Label, not the indicator |
| Alert, Banner, EmptyState | Body and actions |
| FileDropZone, Tooltip | Drop surface content or bubble content |
| FormField | Supporting message |
| TextInput, NumberField | [Leading and trailing content](ui.md#fields-and-pickers) |
| TagInput | Individual tag |
| ComboBox | Trigger content and items |
| MultiSelect, TreeSelect | Trigger, popup rows; selected chips for MultiSelect |

| Boundaries to add or refine | Caller owns |
|---|---|
| MenuBar, DropdownMenu | Menu and submenu trigger content |
| TextEditor | Define the overlay boundary separately from editable text |

| No independent scope required | Reason |
|---|---|
| Text, RichText, Icon, Image, Shader, Avatar | Specialised rendering |
| Divider, Spinner, Scrollbar, ProgressBar, ProgressRing | No application content |
| Slider, RangeSlider, Calendar, Pagination | Generated interaction targets |
| ColorPicker, DatePicker, TimePicker | Specialised editors; evaluate triggers separately |
| Button::BuildIcon, Badge::BuildCount, Badge::BuildHotKey, Card::BuildHeader, StatusBar::Text, Toolbar::Spacer, Toolbar::Separator | Helpers; compose via the underlying control or parent |

## Review checklist

- [ ] Identify the replaceable region or justify why none is needed. Update the inventory.
- [ ] Check namespace, argument order, typed results and balanced scopes, including closed states.
- [ ] Verify default and custom content share behaviour. Test both and mix them where supported.
- [ ] Exercise keyboard, focus, disabled and component-specific behaviour through the
      [harness](harness.md). Check capture, stable IDs and relevant layout or work budgets.
- [ ] Cover invalid scope use in debug tests. Check for added allocations and layout passes.
- [ ] Follow [styling](styling.md#component-defaults): build targets from `UI::Chrome::Control`,
      fields from `FieldFrame` and enclosing surfaces from `Panel`. Check overrides at small
      and large sizes with square and maximum corners. Use `ColorToken` roles and `UI::Motion` tokens.
- [ ] Show all states in the gallery and `tests/controls`. Verify both themes, reduced motion,
      keyboard operation and keyboard-only focus rings.
- [ ] Update examples and SDK documentation for each supported form.
