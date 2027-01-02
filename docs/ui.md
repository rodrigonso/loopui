# Building UI

`App::Build` describes the whole UI each frame. LoopUI matches elements to the previous frame by ID,
so their state persists. For signatures, options and results, run `loopui docs <Component> --raw`.

## Components

`Build` makes a component with its default content. `Begin` / `End` let you supply the content.

```cpp
UI::TextInput::Result r = UI::TextInput::Build(S("search"), input);

UI::ListView::RowInfo rows[] = {
    { .Key = note.Id, .Height = UI::ControlMinHeight() },
};
UI::ListView::Begin(S("notes"), list, { .Rows = { .Rows = rows, .Count = 1 } });
{
    UI::ListView::BeginRow(list, 0);
    UI::Text(S("title"), note.Title);
    UI::ListView::EndRow(list);
}
const auto result = UI::ListView::End(list);
```

- **Always call the matching `End`**, in reverse order. If content is conditional, guard the content
  with `AcceptsContent(state)`, not `End`:

  ```cpp
  UI::Modal::Begin(S("details"), modal);
  if (UI::Modal::AcceptsContent(modal)) UI::Text(S("title"), title);
  const auto result = UI::Modal::End(modal);
  ```

  A mismatch [stops the app](architecture.md#failing) and names the open elements. The missing `End` is
  inside the element named.
- **State:** make it with `MakeState` in `App::Initialize` and free it with `ReleaseState` before
  shutdown. Leaked states fail at shutdown. Releasing during `Build` is safe.
- **Borrowed data:** strings and views from a component, such as `TextInput::Text(state)`, last until the
  next edit. Copy them to keep them.
- **Results:** a list's `ActivatedIndex` is the clicked or submitted row (`-1` for none), and a tree's is
  `ActivatedRow`.

Behaviour shared by families:

- **Pickers** report edits in `Changed` and finish with `Committed`. Escape reverts. A date range
  closed before its end is picked also reverts. Delete clears a date or time unless it is `Required()`.
  `MultiSelect` applies each toggle at once, so Escape only closes it.
- **Overlays** go after the content they float over. Open a flyout inside the `Modal` or `Sheet` it belongs
  to, or it appears behind. Custom ones can use `UI::Overlay`.
- **Collections** build only `FirstVisibleRow(state)..LastVisibleRow(state)`. The app sorts and
  reorders its own data in response to the result. For rows as tall as their content, use
  [ChatView](#conversations).
- **Large collections:** set `RowsRevision`, `NodesRevision` or `ItemsRevision`, and change it whenever the
  keys, order or selectability change. Zero compares every row each build.
- **Tables:** set `RowIDs`, unique and nonzero, to keep the selection on the same rows when they are sorted,
  inserted or removed. Without it, the selection stays at the same positions, and `CursorRowID` and the other
  selection functions use `index + 1`.
- **Trees:** nodes can be in any order, linked by `ParentID`. For lazy nodes, rebuild them when
  `ExpansionRevision(state)` changes.

### Virtualized grids

`GridView` shows a collection as tiles. Give it a bounded viewport and an `ItemHeight`.

```cpp
UI::GridView::Begin(S("files"), grid,
    { .Items = fileItems, .ItemCount = count, .ItemsRevision = revision,
      .Columns = 4, .MinItemWidth = UI::SizePixels(UI::Sp(120)),
      .ItemHeight = UI::SizePixels(UI::Sp(80)), .Gap = UI::Sp(6) },
    UI::GridView::Options{}.Width(UI::SizeFill()).Height(UI::SizePixels(UI::Sp(320))));
for (i64 i = UI::GridView::FirstVisibleItem(grid); i < UI::GridView::LastVisibleItem(grid); ++i)
    UI::GridView::BuildItem(grid, i, files[i].Name);
const auto result = UI::GridView::End(grid);
if (result.ActivatedIndex >= 0) Open(files[result.ActivatedIndex]);
```

- `Columns` fixes the count, or caps it with `MinItemWidth` (tiles fill the width) or `ItemWidth`.
- Keys must be unique and nonzero. Without `Items`, they are `index + 1`. Automation IDs are `__item:<key>`.
- `RevealKey(grid, key)` scrolls to an item and selects it. `RequestFocus(grid)` focuses the grid.
- `MultiSelect` adds range, toggle and drag selection. Use `BeginItem` / `EndItem` for custom tiles and
  `IsSelected(grid, key)` for their state.

For a few static tiles, use a `Row().FlexWrap()` container.

### Building a custom component

`UI::Chrome` gives custom components the same metrics, colours and corners as the built-in ones:

| Helper | Gives |
|---|---|
| `Control(size, layout)` | A control's height, padding, gap and radius. |
| `FieldFrame(size, style, status, layout)` | The same, with a field's border and fill. |
| `Panel(size)` | A surface's fill, border and radius. |
| `InsetRegion(panel)` | Insets and row radii that fit inside a panel. Call `FitRows(shortest)` for mixed heights. |

Merge the caller's options over your defaults. Pass `options.Layout` so that their height and border
are respected.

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

A result can also declare `Data`, a trivially copyable payload kept with the element, and
`static Json::Value CaptureData(const Data&, SArena*)` to show it to `loopui query`. Write every field on
every call, using `null` for no value.

See [styling](styling.md) and the [composition contract](composition.md).

### Collection styling

Style rows with `.Row({ ... })`, `.Divider(thickness, color)` and `.AlternatingRows()`; options on
`BeginRow` win. Tables and trees also take `.Header(...)`, `.DividerSpacing(...)` and `.ColumnDivider(...)`.
`.Bare()` removes the surface and inset, and `.Padding(...)` replaces the inset. Pass the same options to
`FilterableListView::ComputeHeight` and `Begin`.

For a column width that follows the font size, use `UI::SizePixels(UI::Sp(130))`.

### Options do something

A component offers only the options it can use, so an option without effect doesn't compile:

| Group | For |
|---|---|
| Box | Size, opacity and `Disabled`. |
| Place | Margin, flex and position. Not on overlays. |
| Surface | Padding, border, fill, material, shadow and custom rendering. |
| Flow | Direction, gap, alignment and overflow, where you supply children. |
| Text | Font, decoration and wrapping, on components with one text. |
| Interaction | Clicking, dragging, focus and the cursor. |
| Size | `Small` and `Large`. |

Containers take every group except Text, but pass font and text settings down to the `UI::Text` and
`UI::Icon` inside. A component's own labels don't inherit them. Components with several texts take
`UI::TextOptions` for each by name:

```cpp
UI::Text(S("name"), name, UI::TextOptions{}.Bold().TextOverflow(Renderer::TextOverflow::Ellipsis));
UI::Alert::Build(S("saved"), title, message, UI::Alert::Options{}.Success().Message(UI::TextOptions{}.Italic()));
```

To share a styling helper between option types, make it a template: `template <typename Opts> Opts& Pill(Opts& opts)`.

## Component scopes

| Component | How to supply content |
|---|---|
| Modal, Sheet, Popover | `Begin`, content and footer inside `AcceptsContent`, `End`. |
| CommandPalette | Rows in `List(state)`, inside `AcceptsContent`. |
| FilterableListView | Rows in `List(state)`, between `BeginList` and `EndList`. |
| MenuBar, DropdownMenu | `BeginMenu` / `EndMenu` with items in `Menu(state)`; `BeginSubmenu` / `EndSubmenu`. |
| Accordion | `BeginItem`, `BuildHeader` or `BeginHeader` / `EndHeader`, the body inside `AcceptsContent`, `EndItem`. |
| Toast | `BeginItem(state, i, &item)` / `EndItem` for each of `VisibleItemCount(state)`. |
| ListView, TreeView, TableView | `BeginRow(state, row)`, `BeginCell(state, col)`. |
| ChatView | `BeginRow(state, row)` / `EndRow` for each row from `NextRow`. |

### Custom item content

Tabs, SegmentedButton, RadioGroup, Stepper and Breadcrumb let you draw some or all of their items. Emit
each item once, in order, with `BuildItem` or `BeginItem` / `EndItem`:

```cpp
UI::Tabs::BeginBar(state, items, count, activeIndex);
for (u32 i = 0; i < count; ++i)
{
    if (!items[i].Icon) { UI::Tabs::BuildItem(state, i); continue; }
    UI::Tabs::BeginItem(state, i);
    const auto& ctx = UI::Tabs::GetItemContext(state);
    UI::Icon(S("file"), items[i].Icon, UI::IconOptions{}.FontColor(tints[i]).FontSize(ctx.IconSize));
    if (!ctx.IconOnly) UI::Text(S("name"), items[i].Label, UI::TextOptions{}.FontColor(ctx.TextColor));
    UI::Tabs::EndItem(state);
}
const auto bar = UI::Tabs::EndBar(state);
```

- The others have no state: `UI::SegmentedButton::Begin(id, items, count, selected)`, items, `End()`.
- For Breadcrumb, loop over `VisibleItemCount()` and pass `VisibleItemIndex(i)`.

**Tabs:**

- Put `BuildBar` (or `BeginBar` / `EndBar`) and `BeginContent` between `Tabs::Begin` and `End`. They can sit
  in your own containers.
- Give each tab a unique, nonzero `StableID` and keep it when reordering. Remove a closed tab from the
  model at once; it animates out by itself.
- `ShowNewTabButton()` adds a + button, reported in `bar.NewTabClicked`.
- `ShowCoverStrip(false)`, `ShowNewTabDivider(false)`, `ShowInactiveTabDividers(false)` and
  `ShowDragShadow(false)` turn off parts of the look. `Bar.OverflowFadeWidth` and `Bar.Gap` size it.
- `Content.Transition` (`None`, `Fade` or `SlideFade`) animates page changes, and
  `AnimateTransitions(false)` turns all animation off. Build only the active page.
- Handle [tab shortcuts](input.md#built-in-actions) through the bar, not `ConsumeHotkeys`.

### Custom content

| Component | You supply |
|---|---|
| Checkbox, Toggle | The label. |
| Chip, Badge, Link | The content. A dot badge has none, so check `AcceptsContent()`. |
| StatusBar | Each item, with `BeginItem` / `EndItem`. |
| Alert, Banner | The text, in `BeginBody` / `EndBody`, then actions. |
| EmptyState, FileDropZone | Everything inside. |
| Tooltip | The bubble, inside `AcceptsContent()`. |
| FormField | The control, then optionally `BeginMessage` / `EndMessage`. |

```cpp
UI::Checkbox::Begin(S("sync"), sync);
UI::Icon(S("cloud"), UI::IconId::Cloud, UI::IconOptions{}.FontColor(accent));
UI::Text(S("label"), label);
if (UI::Checkbox::End().Toggled) sync = !sync;
```

`FileDropZone::AcceptExtensions` takes `".png,.jpg"`.

### Fields and pickers

| Component | You can supply |
|---|---|
| TextInput, NumberField | `BeginLeading` / `EndLeading`, then `BeginTrailing` / `EndTrailing`. |
| TagInput | Every tag, in order. |
| ComboBox | The trigger, with `BeginTrigger` / `EndTrigger`, and the items. |
| MultiSelect | The trigger, its chips with `BeginSelectedItem`, and the popup's rows. |
| TreeSelect | The trigger and the popup's rows. |

Build the popup in the same frame as its trigger. Rows are filtered: map them back with
`ItemIndex(state, row)`, or `Row(state, row).NodeIndex` for TreeSelect. `UI::ListPopupOptions` sets search
and `.MaxRows(count)` (8 by default).

```cpp
UI::MultiSelect::BuildTrigger(S("targets"), targets, params);
UI::MultiSelect::Begin(S("targets_flyout"), targets, UI::ListPopupOptions{}.Searchable().MaxRows(5));
if (UI::MultiSelect::AcceptsContent(targets))
{
    for (i64 row = UI::MultiSelect::FirstVisibleRow(targets); row < UI::MultiSelect::LastVisibleRow(targets); ++row)
    {
        UI::MultiSelect::BeginItem(targets, row);
        UI::Text(S("label"), LabelFor(UI::MultiSelect::ItemIndex(targets, row)));
        UI::MultiSelect::EndItem(targets);
    }
}
UI::MultiSelect::End(targets);
```

## Element identity

Every element needs an ID, unique among its siblings. Collections make row IDs from your keys; elsewhere
use `UI::KeyedID(S("row"), modelKey)`. IDs starting with `__` are reserved for components.

An overlay floats above the page but belongs to the element you open it in, so two open menus can share an
ID when their parents differ.

An `ElementID` can be kept after its element is gone. An `Element*`, frame strings and
`UI::GetArena()` memory last only for the current frame.

### Frame capture

`UI::CaptureFrame(&arena)`, called from `App::End` with an arena of your own, copies the UI into JSON.
`loopui query` returns the same data:

| Field | Contents |
|---|---|
| `id`, `elementId`, `type`, `name` | Local ID, unique identity, component type and accessible name. |
| `parent`, `visualParent` | The logical parent, and the visual one if different. |
| `geometry` | `border`, and `content`, `hit` and `transform` where they differ. |
| `layout`, `style`, `behavior` | The options in effect. |
| `state` | `hot`, `active`, `keyboardFocus` and `dropTarget`. |
| `scroll` | `x`, `y`, `overflowWidth`, `overflowHeight`, `targetX` and `targetY`. |
| `diagnostics` | `zeroSize`, `clipped`, `partiallyClipped`, `overflow` and `truncated`. |
| `data` | The component's values, such as text or a checked state. |

Default values are omitted. `UI::FindProperty(snapshot, element, path)` reads one with its default.

## The box model

Layout is flexbox with border-box sizes: see [Coming from CSS](css.md). `SizePixels` and `SizePercent`
include padding and border, `SizeFit` follows the content and `SizeFill` takes the space offered. Use
`UI::GetControlMetrics(size).Height` for rows that line up with controls.

A `LayoutMeasureFn` measures custom content, without padding or border. It can run several times per frame,
so its result must depend only on its arguments.

`AlignItems::Baseline` aligns text in rows. It acts as `Start` in columns and for items with a fill or
percentage height. Custom content sets its own with `SetContentBaseline`.

### Logical and physical pixels

**Options are logical; elements are physical.** Give sizes, padding, borders and fonts in logical pixels.
LoopUI rounds each one to whole physical pixels before layout, so at 125% or 150% equal sizes stay equal and
neighbours share an edge. Everything it gives back is physical: `element->Geometry`, `Layout`, `Style` and
`Scroll`, `VisualTransform`, event positions, wheel deltas, `UI::GetMousePosition()` and what a `LayoutMeasureFn`
or render callback receives. `Renderer` draws in physical pixels, except for font sizes, text decoration
thickness and shadows.

Widths and heights are a `UI::Size`, which carries its unit, so pass one from `UI::ControlMinHeight()` or
`UI::TableView::RowHeight(table)` straight to an option. Don't read its `Value` to do so.

| To | Use |
|---|---|
| Mix a design value with geometry | `UI::ToPhysical(UI::Sp(8))`. Integers round to at least 1; a `float` isn't rounded. |
| Size an element from geometry | `UI::SizePhysical(rect.Right - rect.Left)` |
| Turn geometry or a `UI::Size` into a plain number for an option | `UI::ToLogical(value)`, or set it on the element after `BeginContainer` |
| Get the height of a line of text | `UI::LineHeight::Multiplier(1.3f).Resolve(font)`, or `Auto()` for the font's own |
| Measure the window | `UI::GetWindowSize()` in logical pixels, `UI::GetWindowPixels()` in physical ones |
| Round a computed position | `RoundToPixel(x)` |

```cpp
void DrawUnderline(UI::Element* element)
{
    const Physical::Rect box = element->Geometry.BorderRect;
    const i32 thickness = UI::ToPhysical(1);
    Renderer::FillRect({ box.Left, box.Bottom - thickness, box.Right, box.Bottom }, accent);
}
```

Add physical values, not logical ones, when the sum has to meet an edge: rounding two parts can differ from
rounding their total.

## Spinners

```cpp
UI::Spinner(S("busy"), UI::SpinnerOptions{}.Diameter(24).Thickness(2).Period(1200).Sweep(0.25f));
```

`Period` is in milliseconds, and `Sweep` is a fraction of a turn. `TrackColor(Color{})` hides the track.

## Scrollbars

Scrolling containers draw a scrollbar over their content, so content never shifts. To place your own,
use `.HideScrollbar()` and call `UI::Scrollbar(&element)` anywhere.

## Scrolling from code

- `UI::ScrollTo(id, { x, y })` scrolls a container.
- `UI::ScrollIntoView(id)` scrolls every container around an element until it is visible, up to an
  optional `outermost`. It returns false if one isn't laid out yet: call it again next frame.
- `.ScrollChaining(false)` stops the wheel reaching ancestors when a container is at its end.
- A component with its own scroll position calls `UI::ReportScrollEnds(...)` each frame.

Moving focus with the keyboard scrolls to the focused element.

## Images

```cpp
Image::Handle logo;

void App::Initialize(SArena*, SArena*, const SChar*)
{
    Image::LoadResult loaded = Image::LoadFromResource(S("logo.png"));
    if (loaded.Succeeded()) logo = loaded.Image;
}

void App::Build()
{
    UI::Image(S("logo"), logo, UI::ImageOptions{}
        .Width(UI::SizePixels(320)).Height(UI::SizePixels(180))
        .Fit(UI::ImageFit::Cover).BorderRadius(UI::BorderRadius(8)));
}

void App::Shutdown() { Image::Release(&logo); }
```

- Formats: PNG, JPEG, BMP, TIFF, ICO and GIF (the first frame).
- Colours are converted from an embedded profile to sRGB. On Windows, a profile that can't be used is ignored.
- `LoadFromFile`, `LoadFromMemory`, `LoadFromResource` and `LoadFromPixels` are synchronous and
  thread-safe: load large images in `Tasks::Submit`. Release each handle once, even if the work was cancelled.
- `Image::GetInfo(handle)` gives the size, `Status` and `Error`.
- `LoadFromPixels` and `EncodePng` borrow a `PixelView`, whose stride is in bytes. The default format is
  premultiplied BGRA8. With `DiscardPixels`, the image can be lost with the graphics device:
  watch `Image::LostCount()` and reload.
- In a render callback, use `Renderer::DrawImage` with `Renderer::ImageDrawOptions`.
- `Resources::Open(S("data/defaults.json"))` reads any packaged file until `Resources::Close(&view)`.

## App shaders

[Frost and Glass](styling.md#floating-surfaces) need no shader. For your own effect, add a
[WGSL](../tools/loopshader/README.md#language-subset) file after `loopui_add_app`:

```cmake
loopui_add_shader(MyApp Adjust src/adjust.wgsl)
```

```wgsl
struct Settings { gain: f32 }

fn shade(ctx: ShaderContext, settings: Settings, source: texture_2d<f32>) -> vec4f {
    let pixel = sample_image(source, ctx.uv);
    return vec4f(pixel.rgb * settings.gain, pixel.a);
}
```

Include `loopui_shaders/Adjust.h` and make the shader each frame:

```cpp
const auto dim = Shaders::Adjust({ .gain = 0.6f });
UI::Image(S("photo"), photo, UI::ImageOptions{}.Shader(dim));
```

| Use | The first texture is |
|---|---|
| `UI::ImageOptions{}.Shader(dim)` | The image. |
| `.BackdropShader(dim)` | What is behind the element. |
| `UI::Shader(id, shader, options)` | None: supply inputs, and give the element a size. |

- `shade` takes the context, optional flat settings and up to four textures. They become C++ fields in
  order. An input can be another shader, which chains passes. `MODULES a.wgsl ...` adds shared files.
- `ctx.uv` runs from the top left. `position`, `pointer` and `resolution` are in pass pixels, and
  `hostOrigin`, `hostSize` and `cornerRadii` in physical window pixels. `ctx.hover` is 0 or 1.
- Reading `ctx.time` or `ctx.delta` animates the shader. Both are 0 under reduced motion.
- `sample_image` reads straight RGBA; `textureSample` reads premultiplied. Return straight RGBA in
  `[0, 1]`, or `discard;`.
- `.AtScale(0.5f)` renders at a lower resolution, and
  `.WithFormat(Renderer::ShaderFormat::RGBA16Float)` or `RGB10A2` at a higher precision.

See the [examples](../harness/cli/gallery/shaders).

## Markdown

`UI::Markdown` shows Markdown as formatted text, to read, edit as source or edit in WYSIWYG mode.

```cpp
UI::Markdown::State* notes = UI::Markdown::MakeState();
UI::Markdown::SetText(notes, text, length);

const auto result = UI::Markdown::Build(S("notes"), notes, UI::Markdown::Options{}.Mode(UI::Markdown::Mode::Wysiwyg));
if (result.ClickedUrl) OpenLink(result.ClickedUrl);
```

- `Options::Mode` selects `Mode::ReadOnly` (default), `Mode::Source` or `Mode::Wysiwyg`.
- In `Mode::ReadOnly` it is as tall as its content, so put it in a scrolling container. In `Mode::Source` and
  `Mode::Wysiwyg` it fills its parent and scrolls by itself.
- `SetText` parses and lays out only what changed. For text that is still arriving, call `Append` for each
  chunk and `Finish` at the end.
- Links are reported, not opened. Check `ClickedUrl` before you follow it: documents can come from anywhere.
- `ScrollToOffset` scrolls an ancestor container (including `UI::ChatView` and virtualized lists, or the editor
  while editing) to reveal a source offset with `UI::ScrollAlignment` (`Nearest`, `Start`, `Center` or `End`).
  `OffsetRect` returns that offset's rectangle in window coordinates.
- Copying gives the text as shown. `CopyMarkdown` copies its source instead.
- `SelectAll`, `ClearSelection`, `SelectedText` and `SelectedMarkdown` are for your own menus and buttons. The
  text they return lasts until the end of the frame.
- `CodeHeaders` adds a row above code blocks with the language and a copy button. `CodeFontSize` sets the font
  size of inline code and code blocks instead of the default 92% of body text.
- HTML and tables with more than 32 columns show as text.
- Only the 32 documents read last keep their layout, so many documents cost little more than their text.

### Images in Markdown

Images on a line of their own come from a callback. Images within a line show their description. Clicking or
hovering an image that is not inside a link reports its URL in `Result::ClickedImageUrl` and
`Result::HoveredImageUrl`; linked images report the link in `ClickedUrl` and `HoveredUrl`.

```cpp
UI::Markdown::ImageSource FindImage(void* userData, const SChar* url)
{
    const Photo* photo = FindOrStartLoading((Photos*)userData, url);
    return { .Handle = photo->Handle, .Width = photo->Width, .Height = photo->Height };
}

UI::Markdown::Build(S("notes"), notes, UI::Markdown::Options{}.Images(FindImage, &photos));
```

It is called on every build until the image is ready, so return at once and keep what you loaded. Return the
size as soon as you know it, so that nothing moves when the image arrives.

### Editing Markdown

In `Mode::Wysiwyg` and `Mode::Source`, `Result::Changed` reports edits and `Text` returns Markdown source.

- `Mode::Wysiwyg` looks like `Mode::ReadOnly` and edits the document without syntax markers. Typing `# `, `- `,
  `1. `, `- [ ] `, `> `, ```` ``` ```` or `---` converts the block; Enter continues lists and quotes; Tab and
  Shift+Tab nest list items or step through table cells; clicking a task's box checks it.
- `Mode::Source` edits raw Markdown in a syntax-highlighted `UI::TextEditor`, returned by `Editor`.
- Ctrl+click (Cmd+click on macOS) reports a link or image. Link and image popovers open from `ToggleFormat(..., Link)`,
  `EditLink`, `EditImage`, or double-clicking an image.
- `Active` reports active marks, block kind, heading level, indent and table state for toolbars.
- `ToggleFormat`, `SetHeading`, `ToggleBlock`, `Indent`, `InsertRule`, `InsertTable`, `InsertImage`, table row/column
  commands, `Undo` and `Redo` edit the document programmatically.
- `SetText` clears undo history. Switching `Mode` keeps the document text in sync across modes.
- A WYSIWYG edit rewrites only the blocks it changes. The rest of the source stays exactly as written, including blank
  lines, link definitions and line endings. Edited blocks keep syntax the editor doesn't know, such as `[^1]`,
  `[!NOTE]` and `$math$`, while text you type is escaped.
- YAML front matter is hidden in `Mode::Wysiwyg` and kept in the source. Edit it in `Mode::Source`.
- HTML shows as text while editing too, and edits keep it as HTML. HTML you type in `Mode::Wysiwyg` is plain text;
  paste it or use `Mode::Source` to add HTML.

Keyboard shortcuts are optional:

```cpp
formatting = UI::Markdown::RegisterActions();

UI::Markdown::Build(S("notes"), notes, UI::Markdown::Options{}.Shortcuts(formatting));
```

| Format | Windows | macOS |
|---|---|---|
| Bold, italic, inline code | Ctrl+B, Ctrl+I, Ctrl+E | Cmd+B, Cmd+I, Cmd+E |
| Strikethrough, link | Ctrl+Shift+X, Ctrl+Shift+K | Cmd+Shift+X, Cmd+Shift+K |
| Heading 1 to 6, plain text | Ctrl+Shift+1 to 6, Ctrl+Shift+0 | Cmd+Option+1 to 6, Cmd+Option+0 |

If the app already uses one of these, register your own actions and put them in `UI::Markdown::Actions`.

## Conversations

`UI::ChatView` scrolls a transcript of messages that are as tall as their content. Only those in view are built.

```cpp
UI::ChatView::Begin(S("chat"), chat,
    { .Count = messageCount, .KeyAt = MessageKey, .MarkdownAt = MessageDocument, .Context = messages });
for (i64 row; UI::ChatView::NextRow(chat, &row);)
{
    UI::ChatView::BeginRow(chat, row);
    UI::Markdown::Build(S("text"), messages[row].Document, UI::Markdown::Options{}.Mode(UI::Markdown::Mode::ReadOnly));
    UI::ChatView::EndRow(chat);
}
const auto result = UI::ChatView::End(chat);
if (result.NearStart && !loading) LoadOlderMessages();
if (!result.AtEnd && JumpButton()) UI::ChatView::ScrollToEnd(chat);
```

- It follows the newest message until the user scrolls up, and again once they return to the end.
- Keys must be unique, nonzero and stay with their message, so that older ones can be added above.
- `ScrollToRow` goes to a message by its key using `UI::ScrollAlignment` (`Start`, `Center`, `End` or `Nearest`).
- `NearStart` is true while less than one screen is left above.
- `MarkdownAt` returns a message's document, or null, and lets people select and copy across messages. It is also
  asked for messages out of view. Only read-only `UI::Markdown` takes part.
- `ContentPadding` leaves room for a header or message box that floats over the transcript. Put side padding and a
  maximum width on the rows, so that the scrollbar stays at the edge.
- `EstimatedRowHeight` stands in for messages that were never in view.

### Expanding a message

When a message at the end expands, following the end would push its top out of view. Call `HoldRow` when the user
toggles it, before `EndRow`:

```cpp
if (UI::Accordion::EndItem(details).Toggled) UI::ChatView::HoldRow(chat, key);
```

The next time that message changes height, the view stays where it is. It follows new messages again once the
user is back at the end.

### Copying from a menu

`HasSelection`, `SelectAll`, `ClearSelection`, `SelectedText` and `SelectedMarkdown` work across messages. Use these
in a conversation, not the ones in `UI::Markdown`. Pass the menu each message and the conversation itself:

```cpp
UI::DropdownMenu::HandleContextMenu(menu, UI::Markdown::Build(S("text"), document, options));
// ...
UI::DropdownMenu::HandleContextMenu(menu, UI::ChatView::End(chat));

UI::DropdownMenu::Begin(S("chat_menu"), menu, {});
if (UI::DropdownMenu::AcceptsContent(menu))
{
    const auto copy = UI::DropdownMenu::ItemOptions{}.Disabled(!UI::ChatView::HasSelection(chat));
    if (UI::DropdownMenu::BuildItem(S("copy"), menu, copyLabel, copy).Activated())
    {
        const auto text = UI::ChatView::SelectedText(chat);
        Clipboard::SetText(text.Data, text.Length);
    }
}
UI::DropdownMenu::End(menu);
```

Gallery's **ChatView** page adds a message box, tool calls that expand, this menu and a reply that streams.

## Text highlights

`TextEditor`, `TextInput` and `Markdown` take a callback that colours the visible text:

```cpp
void Highlight(void* ctx, const UI::TextVisibleRange& range, UI::TextHighlightSink* sink)
{
    sink->Add({ .Start = tokenStart, .Length = tokenLen, .TextColor = Color(0x569CD6) });
}

UI::TextEditor::Build(S("code"), editor, UI::TextEditor::Options{}.Highlights(Highlight, &data));
```

Overlapping highlights merge, the last colour winning. Use `range.Revision` to reuse analysis until the
text changes. Password fields skip the callback. `sink->AddLineBackground(line, color)` colours a line.

### Highlighting code

LoopUI has no syntax highlighter. Gallery's
[`code_highlighter.cpp`](../harness/cli/gallery/code_highlighter.cpp) is one to copy. It uses only the public
headers and works with both components:

```cpp
UI::Markdown::Build(S("reply"), document, UI::Markdown::Options{}.Mode(UI::Markdown::Mode::ReadOnly).CodeHighlights(CodeHighlighter::Highlight));

void HighlightEditor(void*, const UI::TextVisibleRange& visible, UI::TextHighlightSink* sink)
{
    CodeHighlighter::Highlight(nullptr, { .Visible = visible, .Language = { S("cpp"), 3 }, .End = visible.TextLength }, sink);
}
```

`UI::Markdown` calls it for each code block in view. `Language` is the first word after the fence, `Start` and `End`
span the block, and `Indent` counts the characters before the code on each line, such as a quote's `> `. It runs
while drawing, so its `userData` must last until the frame ends.

## Text editor

### Text editor whitespace

`.RenderWhitespace(UI::TextEditor::WhitespaceMode::Boundary)` marks spaces and tabs. The modes are `None`,
`All`, `Selection`, `Boundary` (leading, trailing and repeated) and `Trailing`.

### Text editor edits and geometry

- `Text(editor)` is a UTF-16 view, valid until the next edit or `ReleaseState`.
- `ReplaceRange` can be undone. `SetText` loads a document and clears the history.
- `EditsSince(editor, revision, edits, capacity)` returns the edits since a revision, up to 64. An empty
  result means resync from the full text.
- After `Begin` or `Build`, `CaretRect(editor, offset)` and `OffsetAtPoint(editor, point)` convert between
  offsets and physical window positions. They are empty until the text is laid out. `Viewport` and `SetScroll`
  are physical too.
- A `GutterColumn`'s `UserData` must last until the frame has rendered.
