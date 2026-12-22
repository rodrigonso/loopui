# Building UI

`App::Build` describes the whole UI each frame. LoopUI matches elements to the previous frame by ID,
so their state persists. For signatures, options and results, run `loopui docs <Component> --raw`.

## Components

`Build` makes a component with its default content. `Begin` / `End` let you supply the content.

```cpp
UI::TextInput::Result r = UI::TextInput::Build(S("search"), input);

UI::ListView::RowInfo rows[] = {
    { .Key = note.Id, .Height = rowHeight },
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

- **Pickers** report edits in `Changed` and finish with `Committed`. Escape reverts. Delete clears a date
  or time unless it is `Required()`.
- **Overlays** go after the content they float over. Open a flyout inside the `Modal` or `Sheet` it belongs
  to, or it appears behind. Custom ones can use `UI::Overlay`.
- **Collections** build only `FirstVisibleRow(state)..LastVisibleRow(state)`. The app sorts and
  reorders its own data in response to the result.
- **Large collections:** set `RowsRevision`, `NodesRevision` or `ItemsRevision`, and change it whenever the
  keys, order or selectability change. Zero compares every row each build.
- **Trees:** nodes can be in any order, linked by `ParentID`. For lazy nodes, rebuild them when
  `ExpansionRevision(state)` changes.

### Virtualized grids

`GridView` shows a collection as tiles. Give it a bounded viewport and an `ItemHeight`.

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
  `hostOrigin`, `hostSize` and `cornerRadii` in window pixels. `ctx.hover` is 0 or 1.
- Reading `ctx.time` or `ctx.delta` animates the shader. Both are 0 under reduced motion.
- `sample_image` reads straight RGBA; `textureSample` reads premultiplied. Return straight RGBA in
  `[0, 1]`, or `discard;`.
- `.AtScale(0.5f)` renders at a lower resolution, and
  `.WithFormat(Renderer::ShaderFormat::RGBA16Float)` or `RGB10A2` at a higher precision.

See the [examples](../harness/cli/gallery/shaders).

## Markdown

`UI::Markdown` shows Markdown source as formatted text, to read or to edit in place.

```cpp
UI::Markdown::State* notes = UI::Markdown::MakeState(); // keep it, and release it before shutdown
UI::Markdown::SetText(notes, text, length);

const auto result = UI::Markdown::Build(S("notes"), notes, UI::Markdown::Options{}
    .ReadOnly(!editing));
if (result.ClickedUrl) OpenLink(result.ClickedUrl);
```

It covers headings, emphasis, strikethrough, inline code, links, autolinks, link references, lists,
task lists, quotes, code blocks, rules, tables and images. HTML shows as text.

- **Size.** With `ReadOnly` it is as tall as its content, so put it in a scrolling container when it
  can outgrow the window. While editing it fills its parent and scrolls by itself.
- **Updates are cheap.** `SetText` compares the new text with the old. Only the part that differs is
  parsed, and only the paragraphs it affects are laid out again. Typing works the same way.
- **Streaming.** Use `Append` for text that is still arriving, once per chunk or several times a frame,
  and `Finish` when it is complete. Until then an open `**` or code fence is shown as if it were
  closed, and a line that could still become several things stays hidden. A selection survives.
- **Many documents** cost little more than their text. The layout is kept for the 32 that were read last,
  and made again when another one returns.
- **Links are reported, not opened.** A document can come from anywhere, so check `ClickedUrl` before
  you follow it. With the keyboard, the arrow keys move between links and Enter clicks one.
- **Copying** gives the text as shown, without markup. With `CopyMarkdown` the copy shortcut takes Markdown
  that stands on its own instead, which suits replies that people paste elsewhere: formats are closed, table
  rows bring their header, and links bring their definitions. `SelectedMarkdown` returns the same for a menu
  or a quote button, and `Text` returns the whole source.
- **Code blocks are plain** until you pass a highlighter to `CodeHighlights`. See
  [Highlighting code](#highlighting-code).
- **Copying code.** `CodeHeaders` puts a row above fenced code while reading, with its language and a button
  that copies it. The row is there from the start, so nothing moves while the code streams in.
- **Tables** size their columns to the first 64 rows and wrap cells when they do not fit. They can have
  up to 32 columns, and one with more shows as text. Copying puts tabs between cells.

### Images in Markdown

An image on a line of its own is shown when you say where to find it. `UI::Markdown` never loads
anything by itself:

```cpp
UI::Markdown::ImageSource FindImage(void* userData, const SChar* url)
{
    const Photo* photo = FindOrStartLoading((Photos*)userData, url); // returns at once
    return { .Handle = photo->Handle, .Width = photo->Width, .Height = photo->Height };
}

UI::Markdown::Build(S("notes"), notes, UI::Markdown::Options{}.Images(FindImage, &photos));
```

The callback is asked on every build until the image is ready, and again when a document returns after
many others were read, so keep what you have loaded. If you know the size before the image is ready, return
it, so that the space is kept and nothing moves when the image arrives. Otherwise leave it at zero.
Images that are wider than the text are scaled down. Images within a line show their description.

### Editing Markdown

Without `ReadOnly`, the text can be edited while it stays formatted. `Result::Changed` says when the user
changed the text, and `Text` returns the source.

- **Markers are hidden**, and nothing moves when the caret passes one. Typing `**bold**` or `## ` formats the
  text as soon as the marker is complete. Text typed at the end of bold text is bold too. Copying brings the
  markers that the copied part needs. The fences of a code block stay visible, because they name its language.
- **Tables and images** are selected whole. Enter or a double click opens the source, and Escape or moving
  the caret away closes it. A table that you type is drawn once the caret leaves it.
- **Links** show their source after the link shortcut, with the URL selected. Using it again removes the link.
- **`ShowMarkers`** is for people who write Markdown by hand. All markers are visible and muted, tables are
  shown as source, and images have their source above them.

Keys, clicks and code act on the text like this:

- Enter continues a list or quote, and leaves it from an empty item. Backspace at the start of an item
  removes its marker. Tab and Shift+Tab nest list items, and move the focus everywhere else.
- A click on a task's box checks it. Ctrl+click (Cmd+click on macOS) reports a link.
- `ToggleFormat` and `SetHeading` format the selection, for toolbars and menus. With nothing selected,
  `ToggleFormat` formats the word at the caret, or else the text typed next.
- `Editor` returns the `UI::TextEditor` state behind the text, so the find bar, selection, focus and
  scrolling functions work with it.
- Switching `ReadOnly` on and off keeps the selection and undo history, unless the text changed meanwhile.
  `SetText` clears both.

Keyboard shortcuts for formatting are optional, because they share chords with the rest of the app:

```cpp
g_Formatting = UI::Markdown::RegisterActions(); // once, in App::Initialize

UI::Markdown::Build(S("notes"), notes, UI::Markdown::Options{}.Shortcuts(g_Formatting));
```

| Format | Windows | macOS |
|---|---|---|
| Bold, italic, inline code | Ctrl+B, Ctrl+I, Ctrl+E | Cmd+B, Cmd+I, Cmd+E |
| Strikethrough, link | Ctrl+Shift+X, Ctrl+Shift+K | Cmd+Shift+X, Cmd+Shift+K |
| Heading 1 to 6, plain text | Ctrl+Shift+1 to 6, Ctrl+Shift+0 | Cmd+Option+1 to 6, Cmd+Option+0 |

People can rebind them. If the app already uses one of these chords, register your own actions and put
their handles in `UI::Markdown::Actions` instead.

## Conversations

`UI::ChatView` shows a transcript, such as a chat with an agent. You draw the messages, and it takes care
of scrolling. A message is as tall as its content, and only those in view are built.

```cpp
UI::ChatView::State* chat = UI::ChatView::MakeState(); // keep it, and release it before shutdown

UI::ChatView::Begin(S("chat"), chat,
    { .Count = messageCount, .KeyAt = MessageKey, .MarkdownAt = MessageDocument, .Context = messages });
for (i64 row; UI::ChatView::NextRow(chat, &row);)
{
    UI::ChatView::BeginRow(chat, row);
    UI::Markdown::Build(S("text"), messages[row].Document, UI::Markdown::Options{}.ReadOnly());
    UI::ChatView::EndRow(chat);
}
const auto result = UI::ChatView::End(chat);
if (result.NearStart) LoadOlderMessages();
if (!result.AtEnd && JumpButton()) UI::ChatView::ScrollToEnd(chat);
```

- **Following.** The transcript opens at the newest message and stays there while messages arrive or grow.
  Once someone scrolls up nothing moves, until they scroll back to the end or you call `ScrollToEnd`.
- **Jumping.** `ScrollToRow` goes to a message by its key, such as a search result or the previous prompt, and
  shows it at the start or end of the view. It arrives even if the messages on the way were never measured.
- **Keys** are how a message keeps its place when older ones are added above it. They have to stay with
  their message, be unique and not be zero, so use an ID and not the index.
- **History.** `NearStart` is true while there is less than one screen left above. It stays true until
  older messages arrive, so check that you are not loading them already.
- **Streaming.** Keep one `UI::Markdown` state for each message and [`Append`](#markdown) to the last one.
  A frame costs the same however long the transcript is.
- **Layout.** `RowGap` separates messages. `ContentPadding` adds space above the first and below the last that
  scrolls with them. Make it as tall as a header or message box that floats over the transcript, and update it
  when that grows: the newest message stays clear of it. Set side padding, alignment and a maximum width on the rows, so that
  the scrollbar stays at the edge. `EstimatedRowHeight` stands in for messages that were never in view.
- **Selecting.** `MarkdownAt` returns the document that a message shows, or null if it has none. People can
  then drag or Shift+click from one message to another, scroll by dragging past an edge, and copy it all with a
  blank line between messages. Only read-only `UI::Markdown` takes part, so use it for prompts too. Copying asks
  for messages out of view as well: make a document there if you do not have it yet. Without `MarkdownAt`,
  text can only be selected inside one message.
- **Keyboard.** The transcript scrolls with the arrow keys, Page Up, Page Down, Home and End. Select All takes
  every message when the transcript has the focus, or one message when that has it. Tab goes on to what is
  inside the messages.

The message box, attachments and message styles are up to the app. Gallery's **ChatView** page puts
them together with tool calls and a reply that streams.

## Text highlights

`TextEditor` and `TextInput` take a callback that colours the visible text during `Build`:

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

LoopUI has no syntax highlighter of its own, because apps differ in the languages they need and in how exact the
colours must be. Gallery's [`code_highlighter.cpp`](../harness/cli/gallery/code_highlighter.cpp) is one to copy and
change. It needs only the public headers, covers ten common languages including diffs, and works with both
components:

```cpp
UI::Markdown::Build(S("reply"), document, UI::Markdown::Options{}.ReadOnly().CodeHighlights(CodeHighlighter::Highlight));
```

`UI::Markdown` calls its highlighter once for each code block in view. `CodeBlock::Visible` is the same range
that an editor's callback gets, and the sink works the same way. `Language` is the first word after the fence.
`Start` and `End` give the whole block, for a highlighter that has to read from the top. Inside a quote or a
list, `Indent` tells how many characters come before the code on each line. This callback runs while drawing,
so its `userData` must last until the frame ends. Whatever it adds stays inside the block.

To use the same function in an editor, describe the whole text as one block:

```cpp
void HighlightEditor(void*, const UI::TextVisibleRange& visible, UI::TextHighlightSink* sink)
{
    CodeHighlighter::Highlight(nullptr, { .Visible = visible, .Language = { S("cpp"), 3 }, .End = visible.TextLength }, sink);
}
```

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
  offsets and window positions. They are empty until the text is laid out.
- A `GutterColumn`'s `UserData` must last until the frame has rendered.
