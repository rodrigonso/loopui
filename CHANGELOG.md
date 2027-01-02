# Changelog

Notable changes to LoopUI, by release. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/). Before 1.0, a minor release (0.x.0) can change APIs;
a patch release (0.x.y) only fixes bugs.

Apps pin a LoopUI SDK release in `loopui.json` and upgrade with `loopui sdk upgrade`; see
[Upgrading LoopUI](docs/harness.md#upgrading-loopui).

## [Unreleased]

## [0.9.0] - 2027-01-02

### Upgrading

Fix the build errors from the breaking changes below first. Some code then compiles but draws at the wrong size on a
scaled display. In code that draws, measures text or reads `element->Geometry`:

1. Wrap fixed sizes in `UI::ToPhysical(...)`.
2. Size elements from geometry with `UI::SizePhysical`, and pass other measurements to options through `UI::ToLogical`.
3. Give table and tree column widths as `UI::SizePixels(UI::Sp(130))`. They no longer grow with the font size on
   their own.
4. Replace `SizeKind::Pixels` with `SizeKind::PhysicalPixels` where you check a size on `element->Layout`.
5. Replace your own line height maths with `LineHeight::Resolve(font)`. Custom line heights now round up to whole
   physical pixels, so text on a scaled display can be a pixel taller or shorter.
6. Check each screen with `loopui start --scale 1.5`. These mistakes don't show at 100%.

### Added

- `UI::ToPhysical`, `UI::ToLogical`, `UI::SizePhysical`, `UI::GetScale` and `UI::GetWindowPixels` convert between
  [logical and physical pixels](docs/ui.md#logical-and-physical-pixels).
- Points and offsets in `loopui` commands, such as `--at`, `--offset`, `--by` and `pointer move`, take decimals.

### Changed

- **Breaking:** layout, input, scrolling and drawing work in physical pixels. Options are still logical. See
  [Logical and physical pixels](docs/ui.md#logical-and-physical-pixels). These are now physical:
  - `element->Geometry`, `Layout`, `Style`, `Scroll` and `VisualTransform`.
  - Event, drag and `GetMousePosition` positions, `UI::ScrollTo`, and the pointer and actions reported to apps
    being automated.
  - `UI::WheelDelta`, `UI::ResolveWheelDelta`, and an event's `ScrollDeltaX` and `ScrollDeltaY` when it scrolls by
    pixels.
  - Everything `Renderer` takes and returns, except font sizes, text decoration thickness and shadows.
  - `LayoutMeasureFn` constraints and results, `TextEditor::Viewport`, `SetScroll`, `CaretRect` and
    `OffsetAtPoint`, and `Markdown::OffsetRect`.
  - The anchor rectangles of flyouts, popovers and dropdowns, `Overlay::ScreenRect`, `PanelRect` and
    `Placement::PanelOffset`, `AppBar::AddControlArea` and `AddDragArea`, and the `Tabs` bar's rectangles and
    `HitTestBar`.
  - The radius and offset `DrawFocusRing` takes.
- **Breaking:** geometry types are in the `Logical` and `Physical` namespaces, which say which pixels they count:

  | Before | Now |
  |---|---|
  | `Rect32`, `Rect32f` | `Physical::Rect`, `Physical::RectF`, `Logical::Rect` |
  | `Point32` | `Physical::Point`, `Logical::Point` |
  | `Size16`, `Size32` | `Physical::Size`, `Logical::Size`, with `u32` sides |
  | `Edges`, `Corners` | `Logical::Edges`, `Logical::Corners`, `Physical::Edges`, `Physical::Corners` |
  | `Transform32` | `Physical::Transform` |
  | `ScrollOffset` with `TranslateX`, `TranslateY` | `Physical::Offset` with `X`, `Y` |

- **Breaking:** `Renderer::FillRect`, `DrawRect`, `DrawBorder`, `DrawShadow`, `FillGradient` and `PushClipRect` take
  `Physical::Corners` instead of four radii, and `DrawBorder` takes `Physical::Edges` instead of four widths.
- **Breaking:** `ControlMetrics::Height`, `ControlMinHeight`, `Chip::Height`, `Button::IconExtent` and
  `Tabs::DefaultBarHeight` return a `UI::Size`. Pass it straight to `.Height(...)`.
  `Overlay::FlyoutParams` and `Overlay::Placement` hold their widths and heights as `UI::Size` too.
- **Breaking:** collections take and return row and item sizes as a `UI::Size`, so a height you read from one can go
  straight into another:
  - `ListView::RowInfo::Height` and `UniformRowHeight`, `TableView` and `TreeView` `RowHeight`, `GridView`
    `ItemHeight`, `ItemWidth` and `MinItemWidth`, and `ChatView` `EstimatedRowHeight`. Wrap a number in
    `UI::SizePixels`.
  - `TableView::RowHeight`, `TreeView::RowHeight`, `ListView::MeasureContentHeight` and
    `FilterableListView::ComputeHeight`.
  - `Chrome::RowPadding`, `RowRegion::FitRows`, `RowRegion::RowRadius` and the limits `Chrome::InsetRegion` takes.
- **Breaking:** these widths and heights are a `UI::Size` too:
  - The `Tabs` bar's `Height`, `VerticalWidth` and `CollapsedWidth`, and a tab's `HorizontalMinWidth`,
    `HorizontalShrinkWidth` and `MaxLabelWidth`.
  - `DropdownMenu` `PanelMinWidth`, `PanelMaxWidth` and `PanelMaxHeight`, and what `Overlay::DefaultMinWidth` and
    `DefaultMaxWidth` return.
  - What `AppBar::Height` returns. To use it as padding, write `(u16)UI::ToLogical(UI::AppBar::Height())`.
  - `TextEditor::GutterColumn` `Width`.
- **Breaking:** table and tree columns take `PixelWidth`, `GridWidth` and `MinWidth` as a `UI::Size`, and no longer
  scale them with the font size. A width of `UI::Sp(130)` used to scale twice.
- **Breaking:** `LineHeight::Resolve` takes the font, and returns the height of a line in whole physical pixels.
- **Breaking:** make a `UI::Size` with `SizePixels`, `SizePhysical` and the like, not `{ value, kind }`.
- **Breaking:** `Renderer::LogicalRectIntersectsCurrentClip` is now `RectIntersectsCurrentClip`, and
  `LayoutNode::ContentMaxSize` is now `Geometry.MaxContentSize`.
- `SizeFill` across a `SizeFit` parent fills the parent's final size. It used to shrink to its own content, so some
  layouts get wider.
- `loopui ink --at` reads the exact pixel under the point, and `ink` bounds are exact at every scale.
- The keyboard focus ring is a solid ring just outside the control, with at least 3:1 contrast in the built-in
  themes. A custom `FocusRing` colour is drawn as given instead of dimmed.
- `UI::FindChild` finds an open overlay from the element it was declared in, not from the root.

### Removed

- **Breaking:** `Button::ResolveIconPadding`. Size an icon button with `Button::IconExtent`.
- **Breaking:** `Renderer::InlineMetrics::Natural`. Use `LineBox`, which has the same width.
- **Breaking:** `SnapPhysical` and `SnapThickness`. Use `RoundToPixel` and `UI::ToPhysical`.
- **Breaking:** `LayoutNode::ChildCount`.

### Fixed

- Windows apps build after an SDK upgrade without deleting their build folder first.
- A tab's close button follows the curve of the tab at high roundness.
- At display scales such as 125%, 150% and 175%, equal rows, gaps, borders and dividers no longer differ by a pixel,
  neighbours no longer overlap or leave a gap, and centred content sits in the centre.
- Two open overlays, such as menus, popovers or dialogs, can use the same ID in different parts of the UI instead
  of ending the app.
- `DatePicker` ranges go back to their previous dates when the picker closes before an end date is chosen, such as
  with Escape or a click outside.
- Date, time and colour pickers no longer change if you click them while they close after Escape, and
  `TimePicker::Close` discards an unconfirmed time.
- `TableView` rows can be selected without `RowIDs`. The selection then stays at the same positions; set `RowIDs`
  to keep it on the same rows when they move.
- Images with an embedded colour profile no longer fail to load on Windows. Palette and 16-bit RGB PNGs show their
  correct colours, and a damaged or mismatched profile is ignored.
- Editing in `Markdown` WYSIWYG mode no longer rewrites the whole document. Blocks you don't edit keep their exact
  source, including blank lines, list and heading style, link definitions and line endings.
- Blocks you edit in `Markdown` WYSIWYG mode keep footnotes, `[!NOTE]` admonitions, `[[wiki]]` links, `$math$`,
  reference links and soft line breaks.
- `Markdown` WYSIWYG mode hides YAML front matter and keeps it in the source, instead of turning it into a heading.
- Deleting a selection that starts or ends inside a table in `Markdown` WYSIWYG mode keeps the rest of the table.
- `loopui stop` no longer fails with `not_responding` when Windows takes more than five seconds to end a stuck app.
- macOS Release builds turn off SLP vectorisation, which could lose zeroed struct fields with AppleClang 17.

## [0.8.2] - 2026-12-31

### Added

- Builds export `build/compile_commands.json` for `clangd` and other IDEs.
- `UI::Markdown::BlockKind::Html` reports HTML blocks.

### Changed

- HTTP redirects to another origin no longer carry `Authorization`, `Cookie` or `Proxy-Authorization`.
- `loopui stop` ends an app that doesn't respond and reports `forced: true`, instead of failing with
  `not_responding`. This includes an app that is still busy with another command.
- In `Markdown` WYSIWYG mode, Home, End and deleting to a line's edge follow the lines you see, and arrows and
  Delete step over whole emoji.
- `Markdown` WYSIWYG mode looks like the reader: same fonts, spacing, markers and code blocks. Tables keep their
  editing grid.
- The `Markdown` link and image forms are standard popovers. Escape closes only the form, and focus returns to
  the document.
- `Markdown` moved to `loopui/ui/components/composites/fields/markdown.h`. Apps that include `loopui.h` need no
  change.

### Fixed

- `Markdown` keeps the source exactly as written until the document is edited in WYSIWYG mode, and `Append` works
  there while markup is still incomplete.
- `Markdown` WYSIWYG edits no longer change the meaning of escaped characters, nested formats, hard breaks, URLs
  with spaces or lists under numbered items, or drop empty list items.
- `Markdown` WYSIWYG edits keep images within a line, link and image titles, and paragraphs, quotes, code and tables
  inside list items. Numbered lists separated by an empty line stay separate when saved.
- Italic on `**bold**` text in `Markdown` source mode adds italic instead of breaking the bold, and removing a
  format is one undo step.
- `Markdown` WYSIWYG edits keep HTML tags, blocks and comments instead of turning them into plain text.
- Scrolling up through a long `Markdown` document in WYSIWYG mode no longer jumps.
- Editing `Markdown` tables in WYSIWYG mode no longer uses more and more memory.
- `Markdown` WYSIWYG makes room for an image when its size arrives.
- Editing a `Markdown` link's URL covers the whole link and keeps its formatting.
- Pasting into `Markdown` in WYSIWYG mode keeps spaces at the ends and the list item it is pasted into.
- `Markdown` WYSIWYG keeps bold, italic and strikethrough that end next to punctuation or start inside a word.
- A `- ` line below text in `Markdown` starts a list item even when it contains `|`.
- Undo restores `Markdown` list numbers, and updates the language shown above a code block.
- Large `Markdown` tables paint only their visible rows in WYSIWYG mode.
- `Markdown` WYSIWYG no longer draws a code block's language twice while you edit the block.
- An agent driving an attached app is no longer interrupted when the app's window loses focus, or when a key or
  button pressed in another window is released over it.
- An agent driving an attached app no longer stays locked out after a key's release is lost, such as after Cmd+C on
  macOS.
- Popovers near the window's bottom edge open above their anchor instead of shrinking.
- Deselecting an item in `MultiSelect` after selecting them all no longer drops or repeats other items.
- Cut keeps the text when the clipboard can't be written, and Windows retries while another app holds the clipboard.
- `Markdown` WYSIWYG edits keep emoji written as character references, and everything after a code fence's
  language.
- The Windows installer no longer breaks a user `PATH` that has a single entry.

## [0.8.1] - 2026-12-23

### Added

- The installer adds a [`loopui` agent skill](skills/loopui/SKILL.md) to `~/.agents/skills`, and to
  `~/.claude/skills` if Claude is set up. It teaches agents to build, drive and test LoopUI apps.
- [`Tasks::Begin` and `Tasks::End`](docs/services.md#work-the-app-runs-itself) report work on the app's own
  threads or child processes, so `wait` and `--wait` hold for it and name it on a timeout.
- `click`, `pointer up` and `touch up` return [`activated`](docs/harness.md#activated): whether a control
  received the click.
- Every `--wait` takes `--timeout-ms`, such as `click build --wait --timeout-ms 60000`. The limit is
  now up to 300000 ms.
- [`UI::Markdown`](docs/ui.md#markdown) shows Markdown as formatted, selectable text, with tables,
  [images](docs/ui.md#images-in-markdown), your own [code colours](docs/ui.md#highlighting-code) and copy buttons
  on code blocks. `Append` and `Finish` show text as it arrives, such as a reply from a model.
- `UI::Markdown` supports three explicit modes via `Options::Mode`: `Mode::ReadOnly` (default), `Mode::Source`
  (syntax-highlighted source editor), and `Mode::Wysiwyg` (block-based WYSIWYG editor with input rules, interactive
  tables, code block language headers, link/image popovers, `Active` toolbar state, and formatting/block/table
  commands).
- `UI::Markdown` supports [text highlights](docs/ui.md#text-highlights) (`Options::Highlights`),
  `ScrollToOffset` / `OffsetRect` for find bars and heading jumps (including inside `UI::ChatView`),
  `Options::CodeFontSize`, and unlinked image clicks via `Result::ClickedImageUrl` and `Result::HoveredImageUrl`.
- `UI::ScrollAlignment` (`Nearest`, `Start`, `Center`, `End`) unifies scroll alignment across `UI::ChatView::ScrollToRow`
  and `UI::Markdown::ScrollToOffset`, and `UI::ScrollIntoView` now scrolls virtualized list containers such as `UI::ChatView`.
- [`UI::ChatView`](docs/ui.md#conversations) shows a conversation. It follows the newest message as it grows,
  stays put once you scroll up, and lets people select and copy text across messages.
  [`HoldRow`](docs/ui.md#expanding-a-message) keeps a message in place as it expands.
- `UI::ChatView` and `UI::Markdown` have `SelectAll`, `ClearSelection`, `SelectedText` and `SelectedMarkdown` for
  [your own copy menus](docs/ui.md#copying-from-a-menu).
- [`ConsumeKeys`](docs/input.md#keyboard-focus) reads a focused element's keys and takes only the ones it uses.
  The rest move the focus, scroll the page or fire shortcuts.

### Changed

- [`loopui start`](docs/harness.md#waiting) keeps the app running in real time between
  commands, so work, timers and animations finish without counting frames. Pass `--time stepped` to hold
  time still between commands. `.test` files are unaffected.
- **Breaking:** conditions take the property as its own argument, so a target is written the same way
  everywhere and an ID may contain dots: `assert field.value == Hello` is now
  `assert field value == Hello`, and `assert --type modal .open == true` is now
  `assert --type modal open == true`. This also applies to `.test` files.
- **Breaking:** `wait --frames N` is now [`step N`](docs/harness.md#commands), so `wait` always waits for
  something. This also applies to `.test` files.
- **Breaking:** the automation protocol is now 4. Rebuild apps with the matching SDK.
- Waiting for a condition lasts until its time limit instead of stopping after 600 frames, which could
  pass in a fraction of a second offscreen.
- **Breaking:** elements that read typed text need [`.AcceptsText()`](docs/input.md#keyboard-focus). Text fields,
  and lists and trees with `LabelAt`, set it themselves.
- A control can turn `CaptureTab` on while it has the focus. It used to take effect only once the focus moved.

### Removed

- **Breaking:** `wait --max-frames`. Use `--timeout-ms`, or `step N` for an exact count.
- **Breaking:** `ElementResult::Keyboard` and `TakeKeyboardInput`. Use
  [`ConsumeKeys`](docs/input.md#keyboard-focus).
- **Breaking:** `ElementBehavior::HandlesVerticalArrows`. Take the arrows with `ConsumeKeys`.
- **Breaking:** `start --script FILE`. Run `loopui run FILE` after `start`.
- **Breaking:** `--frame N` and its `stale_frame` error. Actions already check that their target is still
  there and in place.

### Fixed

- Controls no longer take keys they don't use. Scrolling keys scroll the page from selectable text, lists and other
  controls that ignore them, and Page Up and Page Down also do from a single-line `UI::TextInput`. Single-letter
  shortcuts work unless the focus accepts typing, and `Use` receives unused editing keys such as undo.
- Arrow keys scroll the page when there is no other control or link in that direction. They used to do nothing.
- Debug builds no longer stop with "two threads used it at once" when a few thousand elements of one type are on
  screen. Release builds were not affected.
- Files an app or script writes under the project's `build` directory no longer cause `stale_build`.
- `loopui reload` keeps the app's local time moving instead of returning it to the launch time.
- On Windows, long `loopui start` and `loopui test` runs no longer build up about 25 MB of extra graphics
  driver memory. Apps in real windows were not affected.
- Collapsing or shrinking a row at or near the bottom of `UI::ChatView` no longer jumps the transcript upward to
  `scrollY = 0` or flashes a blank gap at the bottom for a frame.

## [0.8.0] - 2026-12-21

### Added

- Horizontal tabs with a + button fade at overflowing edges. Set
  `Bar.OverflowFadeWidth` to customise the fade or `0` to disable it.
- `UI::Tabs::Options` now supports `ShowInactiveTabDividers(false)` independently of
  the + button divider. Dragged tabs have a softer shadow; `ShowDragShadow(false)`
  turns it off for an individual bar.
- Gallery's **Tabs** page lets you toggle both dividers independently, show or hide
  the + and close buttons, enable middle-click closing, and control whether a
  collapsed rail expands on hover.
- On macOS, native window buttons now get equal top and left insets in the AppBar, and
  `AppBar::Options::ControlInset` overrides the left inset. `LeadingControlInset` follows the buttons.
- [Custom components](docs/ui.md#building-a-custom-component) can use `UI::Chrome::Control`,
  `FieldFrame` and `Panel` for the same geometry as built-in components, and `UI::MakeResult` for typed
  results. Gallery's Theme Studio uses this API for its roundness presets.
- `UI::Settings::SetRoundnessPercent` saves one proportional corner setting for controls
  and panels across themes. Adjust **Roundness (%)** in Gallery's **Settings**
  or **Theme Studio**.
- `.ClipChildren()` clips child painting and pointer hits without changing flex sizing or scrolling.
- [`.ScrollChaining(false)`](docs/ui.md#scrolling-from-code) keeps wheel input and new
  gestures inside a nested scroller on axes that overflow.
- `SplitView::Options::DividerColor` customizes the idle divider without hiding interaction feedback.
- Native `Icons::Id::Trackers` (checklist) and `Icons::Id::Color` (palette) icons.
- `UI::GetLogicalFocus()` and transient [focus scopes](docs/input.md#keyboard-focus) for
  presentation while a menu owns keyboard input.
- `DropdownMenu::HandleContextMenu` supports right-click, Shift+F10 and the Menu key through
  the rebindable `nav.contextMenu` action.
- [Native window materials](docs/styling.md#window-materials) on Windows and macOS.
  On macOS, `Subtle` and `Layered` use the same blur as `Frost` with theme-dependent tint.
  `UI::Settings::SetWindowMaterial` saves the preference, and the app bar shows the
  material automatically unless you set its background. Windows keeps ClearType for text
  runs fully over known opaque fills and uses grayscale for runs that cross onto the material.
  `UI::Materials::SetWindowPreset` sets a per-material tint, opacity and opaque
  fallback color without changing the saved preference. Edit each preset in Gallery's
  **Theme Studio → Window Material** or switch materials from **Settings → Window material**.
- [Text editor whitespace markers](docs/ui.md#text-editor-whitespace): `RenderWhitespace`
  shows spaces and tabs in the selection, at boundaries, at line ends or throughout the
  document. `WhitespaceColor` overrides the theme color.
- [App shaders](docs/ui.md#app-shaders) for images, backdrops and procedural drawing,
  with typed C++ bindings, Gallery examples and [performance counters](docs/harness.md#perf).
- Compatible single-pass shaders batch automatically, even across unrelated UI draws,
  while retaining per-element settings, clipping and blend order.
- [Shared material variants](docs/styling.md#floating-surfaces): `.Material(UI::MaterialVariant::Light)`
  follows the user's preference for Solid, Light Frost or clear Glass. `Default`, `Light`,
  `Regular` and `Heavy` each have independent [Frost and Glass presets](docs/styling.md#custom-surface-presets).
  Edit them in Gallery's **Custom shaders → Surface Playground**. Heavy Glass increases tint and blur.
- [LoopShader](tools/loopshader/README.md#language-subset) adds matrices, fixed arrays,
  `for`, `switch`, `discard`, fragment derivatives and more math functions.
- [Live window automation](docs/harness.md#driving-a-live-window): discover opted-in windows
  with `loopui windows`, request access with `attach APP|PID`, and `detach` without quitting.
  Human input takes priority. Live requests are denied by default.
- [App authors](docs/writing-an-app.md#automation) can approve or revoke access, pace inputs
  and display agent activity. Gallery's **Automation** page demonstrates these controls.
- Actions and waits accept `--observe ID` to return one element's state in `result.observed`.
  After an interruption, `wait --user-idle --observe field` waits for quiet and reads the editor.

### Changed

- `build`, `start` and `test` reuse the configured Ninja build. SDK apps skip unnecessary
  directory scans, and Windows Debug hot-reload modules disable incremental linking.
- Reduced clean build times by keeping heavy standard-library headers out of shared
  framework includes. `LoopUI::ArrayCount` provides the compile-time length of a built-in
  array without including `<iterator>`.
- Submenus open after a 75 ms hover and switch immediately between siblings. Moving
  diagonally toward an open panel keeps it available in dropdowns, context menus
  and menu bars. Submenus also animate in and out twice as fast.
- Tabs switch pages immediately by default (`PageTransition::None`). Set
  `options.Content.Transition` to `Fade` or `SlideFade` and use `options.Content.DurationMs`
  to override the duration without changing tab-strip animations.
- Compact Glass controls ease text and monochrome icons between light and dark
  over 80 ms without flickering near the brightness cutoff. Try the Pill on the
  Split background in Gallery's Surface Playground.
- [Tabs](docs/ui.md#custom-item-content) match the selected tab to its page and
  outline detached tabs. Inactive tabs and the square + button have full-height
  hover targets. Detached tabs inset hover and pressed fills by one pixel to match
  the selected tab's interior. Use `ShowNewTabDivider(false)` to hide the new divider.
  Tabs and the + button move together on open and close. Dragged tabs settle
  into place, and repeated closes keep the next close button under the pointer.
  Selection colours, separators and rail labels fade as their state changes.
- **Breaking:** `.Material()` replaces `.SurfaceBackground()`. Use `UI::SurfaceMaterial` and
  `UI::WindowMaterial` instead of `SurfaceAppearance` and `WindowBackdrop`, including the matching
  `UI::Settings` getters and setters. `LiquidGlass` is now `Glass` and `Frosted` is `Frost`.
  Saved preferences retain their existing file format. `UI::Materials` replaces `UI::Effects`
  (`loopui/ui/materials.h`); surface preset setters now take the variant first.
- **Breaking:** `TextEditor::Text` now returns a borrowed, read-only `TextView`. Use `.Data`
  and `.Length` instead of `SString_Cstr` and `SString_Length`, and make edits through
  [`ReplaceRange` or `SetText`](docs/ui.md#text-editor-edits-and-geometry).
- Shutdown rejects new async work and signals cancellation across services before waiting for
  workers and HTTP parsers. A slow shutdown logs the wait after two seconds.
- **Breaking:** Use `Typography::` instead of `Renderer::Typography::` for native font discovery.
  For direct includes, use `loopui/runtime/` for `event_queue.h`, `tasks.h` and `clipboard.h`;
  `loopui/renderer/` for drawing, `family.h`, `icons/icons.h` and `image.h`; and
  `loopui/ui/input/` for `keys.h` and `drop.h`. Pixel codecs are in `loopui/platform/image/codec.h`.
  The `loopui/loopui.h` umbrella includes these headers.
- Image records now grow in place as images are loaded instead of committing memory for all
  4,096 slots at startup.
- Pointer hit testing skips decorative descendants of interactive rows and other containers.
- Gallery's Surface Playground has a larger preview over Bloom, Pacific or the Photo Studio image.
- Frost adapts blur resolution to the radius and display scale. Broad blurs use fewer
  passes and smaller textures, and a zero blur radius keeps the backdrop sharp.
- Regular Glass defaults to 32% tint, blur sigma 4 and 0.4 highlight strength.
  Larger panels gain blur and refraction. Dark-theme shadows are lighter, and
  compact controls adapt text and icon contrast to the backdrop.
- Light Glass keeps larger panes sharper than compact controls and limits refraction
  and highlights to the rim, preserving local color around corners.
- Blurred Light panes and wide Regular blurs use smaller backdrop captures.
  Adaptive text and icons reuse the capture without a separate pass.
- Frost and Glass use [packed `RGB10A2` textures](docs/ui.md#app-shaders) on supported GPUs
  to halve blur texture memory without reducing resolution.
- **Breaking:** [`UI::GlassStyle`](docs/styling.md#custom-surface-presets) replaces
  `BlurRadius` with `BlurSigma` and `ResolvedTintOpacity()` with plain `TintOpacity`.
  `Refraction` is linear (0 to 1) and `Highlight` ranges from 0 to 2.
- **Breaking:** If you include `loopui/ui/ui.h` directly, include `loopui/ui/components/component.h`
  for `FieldStyle`, `ValidationState`, `ControlMetrics`, `EffectiveComponentSize` and
  `GetControlMetrics`. `ControlMetrics::Height` is now a `u16` in logical pixels, like the other
  metrics. Apps using `loopui/loopui.h` need no include changes.
- **Breaking:** Replace `DefaultRowHeight` on lists, trees and tables and `Tabs::TabHeight`
  with `UI::GetControlMetrics(size).Height`. Use `UI::ControlMinHeight(size, UI::Border(0)).Value`
  instead of `TextInput::ComputeHeightNoBorder` and `UI::CapsuleCornerRadius` instead of `UI::CapsuleRadius`.
- **Breaking:** Sheets and modals now use the same radius as other panels. Replace
  `Radii.Surface` with `Radii.Panel` and `UI::Theme::SurfaceRadius()` with `UI::PanelCornerRadius()`.
- **Breaking:** Move picker search, anchor and `Params::PopupMaxRows` to
  [`ListPopupOptions`](docs/ui.md#fields-and-pickers) (`.MaxRows(count)`). Set bulk actions with
  `MultiSelect::Params::ShowSelectAll`. Use [view options](docs/ui.md#collection-styling) for
  collection styling and palette sizing: `.Padding(...)` replaces `ListPadding` and `BodyPadding`,
  and `.Width(...)` and `.MaxHeight(...)` replace `WidthSp` and `MaxHeightPx`.
- **Breaking:** Removed `BeginGrid` / `EndGrid` and `UI::GridOptions`. [Use `UI::GridView`
  for virtualized tiles or a wrapping row for static layouts](docs/ui.md#virtualized-grids).
- Gallery and View share an inset workspace and responsive sidebars that respect reduced motion.
  Gallery adds searchable example tabs, collapsible categories, grid/list previews and a Settings dialog.
  View moves zoom controls to the footer and groups commands in a resizable, filterable timeline.
  Runs and command details animate on expand and collapse unless reduced motion is enabled.
- Updated `Keyboard` and `Hardware` glyphs on Windows and `Restart`, `OpenFile` and `Revert` on macOS.
- Dark `SurfaceSunken` now uses translucent black so segmented tracks and file drop zones
  retain the color of the underlying surface or window material.
- **Breaking:** `UI::PushFocusScope` now takes `FocusScopeOptions` instead of a `bool`. Replace
  `PushFocusScope(id, true)` with `PushFocusScope(id, { .HoldsCancel = true })`.
- **Breaking:** Use `UI::SetKeyboardFocus(id)` without a state. The control determines whether
  it accepts typing. Windows start unfocused unless focus is requested; dialogs start at the
  first Tab stop. Escape and F6 release explicit Tab capture without blurring the control.
- Tab and Shift+Tab dismiss menus and list pickers and continue past the trigger, visiting
  `MultiSelect` bulk actions first. Up and Down open focused list pickers. Escape dismisses
  one scope at a time, after any pending local edit handles it.
- Window material and floating surface preferences now write to disk in the background
  instead of blocking the frame when you switch appearances.
- **Breaking:** CLI and app [automation protocols](docs/harness.md#upgrading-loopui) must
  match (currently 3). Check `loopui version`, then rebuild with a compatible SDK or use its CLI.
- `help <command>` and `<command> --help` show focused usage. `--help` keeps the full reference.
- `query --fields` uses `assert` defaults and suggests corrections. `query --interactive`
  adds focus, selection, group, tab and slider state. Only repeated IDs include `path`.
- Live errors include recovery guidance and interrupted typing reports completed characters.
  `key` accepts `Left`, `Right`, `Up` and `Down`. `--frame` is offscreen-only.
- **Breaking:** [animation](docs/styling.md#motion--surface-material) now lives in `UI::Animation`.
  Replace `UI::Anim<T>`, `UI::AnimFloat` and `UI::AnimColor` with `State<T>`, `Float` and `Color`
  in that namespace.
  Use `To`, `From` and `Snap` in that namespace instead of `UI::Animate`, `UI::AnimateFrom`
  and `UI::Snap`. `UI::Easing` and `UI::Motion::Duration` also move there. `UI::Motion` holds
  only design tokens.
- `UI::Animation::Approach` shares the smoothing used for interaction feedback and scrolling.
  Scroll animations stop requesting frames as soon as they settle, including under reduced motion.
- **Breaking:** `UI::Tabs::ContentTransition` uses `Progress` and `Distance` instead of separate
  `Slide` and `Fade` animations. `SeedTransition` and `BeginTransition` are unchanged.
- **Breaking:** Tooltip data no longer exposes `Phase` or `FreshOpen`. Use `UI::Tooltip::Result::Open`
  to check whether the tooltip is shown.
- **Breaking:** `UI::FrameReason::Looping` is now `Decorative`. Update `looping` in CLI
  wait results and `requested.looping` in `perf` to `decorative` and `requested.decorative`.
  [Decorative motion](docs/styling.md#motion--surface-material) supports finite animations as
  well as repeating effects, without delaying `wait` or `--wait`.
- **Breaking:** [themes](docs/styling.md#themes) can now be added, edited and removed at runtime.
  Replace `config.Themes` with `UI::Theme::Set` in `App::Initialize`. Use `UI::Settings::SetTheme`
  with `UI::Theme::System`, `Dark`, `Light` or `IdOf(name)` instead of `SetThemeMode` or `SetThemeId`.
- **Breaking:** Create [font families](docs/styling.md#font-families) with `Font::FamilyOf(name)`.
  Use `Font::GetName(family)`, `Font::GetNames(family)` and `Font::Hash(family)` instead of member functions.
- **Breaking:** the window and offscreen hosts are one `Host::Instance`, stepped by `Host::Step`.
  In C++ tests, replace `Host::Offscreen::Create(desc)` with `Host::CreateOffscreen(desc)`,
  `Host::Offscreen::Desc` with `Host::OffscreenDesc`, and every other `Host::Offscreen::` with `Host::`.
- **Breaking:** [automation](docs/writing-an-app.md#automation) is a runtime opt-in. Every app
  links the engine (about 290 KB in Release). Replace `HARNESS` in `loopui_add_app` with
  `config.Automation = Host::AutomationMode::Launch` in `App::Configure`. Remove `-ReleaseHarness`,
  `--release-harness` and `LOOPUI_RELEASE_HARNESS`. `automation_disabled` replaces `harness_disabled`.
- **Breaking:** `loopui test` runs offline. Unmatched HTTP requests fail. Offscreen apps get
  user folders under the data directory. See [HTTP and files](docs/harness.md#http-and-files)
  for scripted responses and file history.
- **Breaking:** the automation engine is part of the framework, in `loopui/automation/`. C++ tests
  link `LoopUI::Harness` instead of `LoopUI::Automation`, include
  `loopui/automation/automation_internal.h`, and use `Automation::` instead of `Harness::Automation::`.
- macOS apps now load shaders from the LoopUI library instead of shipping a
  second copy of `LoopUI.metallib` in the app bundle.
- **Breaking:** Replace the Frost toggle with `UI::Settings::SetSurfaceMaterial` and
  `GetSurfaceMaterial`. The [preference](docs/styling.md#floating-surfaces)
  starts at `Solid`; the old flag isn't migrated. Use `.Material()` to follow it or
  `.BackdropShader(...)` for a fixed shader.
- **Breaking:** Replace `FrostMaterial` with `UI::Materials::SetFrostPreset` and
  `Renderer::MaterialStyle` with `UI::FrostStyle`. Replace `Renderer::DrawMaterial(rect, style)`
  with `Renderer::DrawBackdropShader(UI::Materials::Frost(style), rect)` and clip rounded corners explicitly.
- Large translucent overlays such as dialog backdrops now use a simpler shader
  on Direct3D 11 and Metal.
- Shadows on large translucent surfaces, including Frost and Glass dialogs,
  skip shading the transparent interior.
- [Spinners](docs/ui.md#spinners) and loading buttons now use a thin track with a
  short, rounded accent that rotates once per second. A dedicated shader draws
  both in one quad instead of rebuilding a path each frame.
- LoopUI builds all [renderer shaders](docs/building.md#shaders) from WGSL with
  [LoopShader](tools/loopshader/README.md), a standalone C++20 translator for Windows
  and macOS. The Metal quad shader applies clipping after
  shading to reduce GPU time.
- **Breaking:** [Image drawing](docs/ui.md#images) now uses `Renderer::DrawImage(image, destination, options)`.
  Replace positional source, sampling and tint arguments with `Renderer::ImageDrawOptions` fields.
  Replace `DrawImageRepeat` with `.Repeat = Renderer::ImageTile{ x, y, width, height }`.
- **Breaking:** `Image::GetInfo(handle)` now returns dimensions, status, error and platform details
  in one snapshot. It replaces the output parameter, `GetStatus` and `GetError`.
- **Breaking:** `Image::LoadFromPixels` and `Image::EncodePng` now take `Image::PixelView`.
  Pass `Image::PixelOptions` to `LoadFromPixels` for storage settings. For encoded images, set
  orientation, color management and size limits on `Image::LoadOptions::Decode`.

### Fixed

- Partially scrolled tabs no longer paint their active outline or page join into
  the new-tab button area. Visible edges retain their curved shoulders.
- Middle-clicking a tab starts its close animation without waiting for the pointer to move.
- Light Glass follows the theme's surface tint and no longer brightens dark-mode
  backdrops. Compact labels and icons adapt to the resulting glass brightness.
- Tabs once again allow layout containers around the bar and page, so application
  controls can share a row with the bar above a full-width page.
- Clear Glass pills stay visible on bright backgrounds. The rim darkens on bright
  content and theme shadows retain a faint ambient edge without increasing the glass tint.
- Tabs respect disabled state throughout the page and honour style and interaction
  overrides. Resizing reveals the active tab, pinned text labels stay visible, and
  collapsed rails preserve emoji initials and include the new-tab button in bar
  geometry. Reordering respects pinned boundaries and hit testing follows moving
  tabs. Misnested tab and content scopes now report the mismatched end.
- `TextEditor` updates logical lines and layout incrementally for local edits (#139).
  Unwrapped editors use the line index directly instead of storing separate visual rows
  and shape only visible or requested lines before first paint (#140).
  Horizontal seeks now measure offscreen lines across frames,
  and the bounded shape cache prioritizes the viewport. Width probes and bulk wrapping
  no longer fill the renderer's shared shape cache. Distant edits in the same frame can
  reuse intervening rows. `perf` reports indexing, layout, width probes and run reuse.
- Windows mouse presses and releases use their own coordinates, and cursor changes no longer
  require mouse movement. Extra touch contacts no longer leave gestures stuck.
- Windows waits for the render thread to exit before releasing window resources.
- macOS no longer mistakes modifier releases after a focus change for new key presses.
- Windows and macOS report unsuccessful drops when the payload is empty or cannot be queued.
- A callback that reposts itself no longer prevents frames from running. Calls posted during
  frame dispatch run in the following frame.
- HTTP parsers run on workers for scripted replies and no longer block macOS network callbacks.
  Windows shutdown waits for the final WinHTTP callback before releasing its session.
- Windows file reads now support files over 4 GiB and reject short whole-file reads. Zero-byte
  writes to an open file succeed on both platforms.
- On macOS, offscreen LoopUI bundles stay out of the Dock and Cmd+Tab from launch and cannot
  take focus under `loopui start` or `loopui test`.
- On macOS, native window buttons center vertically in `UI::AppBar` without drawing an
  extra line above them. The buttons remain clickable even below the native title bar.
- `Tasks::Cancel` waits for running work even if the worker already cancelled itself. App shutdown
  also waits for active HTTP parsers, even when parsing outlasts the native transport timeout.
- Workers no longer inherit the frame thread's host context, settings, event queue or HTTP target.
  Offscreen input timestamps can be read safely while frames advance virtual time.
- `FileSystem::MakeDirectory` now rejects file collisions on Windows and missing parents on macOS.
  `RemoveFile` no longer removes directories or their contents on macOS.
- On macOS, a late frame from an earlier resize can no longer replace a newer surface
  just because the window returned to the same pixel dimensions.
- Glyph atlas pressure no longer evicts plots of an unrelated texture format.
- The renderer now trims oversized path buffers after sustained low demand even when
  subsequent frames draw no paths.
- The event queue now holds all 65,536 events before rejecting input and grows in place
  without retaining old buffers.
- Horizontal trackpad and wheel scrolling on macOS now follows the same direction as native
  AppKit scroll views.
- Step indicators follow the theme's corner radius, including square corners. Stepper and
  breadcrumb items use the same inner padding as other controls of their size.
- Toggle and status bar items now respect the standard control height. Unframed checkboxes
  and toggles use the same spacing whether their size is inherited or set directly.
- Cards, tab panels, tables and flyouts now share a corner radius at each component size.
  List highlights, field chips, time picker columns and segmented selections follow their enclosing
  corners. Use `UI::ControlCornerRadius()` and `UI::PanelCornerRadius()` for custom UI.
- Compact list, tree and menu rows keep their highlights clear of rounded corners.
  Table and tree headers and rows stay aligned even with asymmetric padding.
- Pointer hits on clipped children follow the painted bounds inside scaled parents.
- `TextEditor` and `TextInput` keep selected text highlighted while navigating a context
  menu or submenu (#109).
- Disabled controls and their descendants no longer receive keyboard focus or edits.
  Disabling a parent also closes any open picker inside it.
- `NumberField` and `TagInput` respect focus and Tab-order options on their inner controls.
  Disabled tab groups ignore shortcuts. Tab capture no longer prevents keyboard activation
  of buttons, and Escape returns to the current menu trigger after a hover switch.
- `TreeSelect` commits the highlighted row on Enter, highlights the first search match, and
  supports Left and Right in an empty search field. `MultiSelect` keeps search focused after row clicks.
- Queued Enter, Space and Tab presses run in order, so rapid traversal no longer skips a
  press or activates the wrong button. Repeated shortcuts run before a following Tab moves focus.
- `ListView`, `TreeView` and `TableView` apply focus options to the scrollable body.
  `ListView`, `FilterableListView` and `CommandPalette` report clicked selectable rows in
  `ActivatedIndex` as well as keyboard submissions.
- Fixed duplicate Windows caption buttons over native backdrops and a transparent
  flash when switching between Solid and a native material.
- Switching between light and heavy graph views no longer repeatedly shrinks and
  recreates path buffers. Each draw buffer now shrinks based on its peak usage over 120 frames.
- The CLI and Gallery show the full prerelease version. Upgrade warnings and new apps'
  CI workflows use the CLI matching the pinned SDK, including prereleases.
- Fixed backdrop seams and sampling shifts at fractional scales, dark edges after
  resizing and visible bands at large blur radii.
- LoopShader preserves conditional texture writes and `select`
  evaluation order across backends, infers unsuffixed integer operands, and reports
  out-of-range literals, invalid constant indices and stage-incompatible texture calls
  at their WGSL source locations.
- CLI help works after `--session NAME` and as `<command> --help`. `run -` reports empty
  or comment-only input instead of silently succeeding.
- `files changes` excludes harness screenshots and image diffs and reports changes beyond the
  first 1,024 in `hint.dropped`.
- Live windows log discovery failures and remain attachable by PID. A failed listener ends
  sharing and removes the listing without closing the window. On macOS a stale socket left
  by a crashed app no longer blocks a new listener when its PID is reused.

## [0.7.0] - 2026-12-14

### Added

- [Text editor queries](docs/ui.md#text-editor-edits-and-geometry): `TextEditor::EditsSince`
  reports incremental UTF-16 and logical line changes. `CaretRect` and `OffsetAtPoint` map
  between document offsets and window coordinates. (#93, #87)
- [Semantic icon overrides](docs/styling.md#semantic-icon-overrides): register a custom resolver
  for `Icons::SemanticCatalog`. Unmapped icons keep their platform defaults. (#89)
- Use `Icons::Glyph{ family, codepoint }` and `Icons::Image{ handle }` directly in controls
  or return them from catalog resolvers. Image icons scale down to fit their bounds without
  stretching or clipping.
- [Field and picker composition](docs/ui.md#fields-and-pickers): TextInput and NumberField
  leading/trailing content, custom TagInput tags, ComboBox, MultiSelect and TreeSelect triggers,
  custom MultiSelect chips and custom MultiSelect/TreeSelect popup rows.
- [Custom content](docs/ui.md#custom-content) scopes for Checkbox, Toggle, Chip, Badge, Link,
  StatusBar items, Alert, Banner, EmptyState, FileDropZone, Tooltip and the FormField message.
  The controls keep their native behaviour; the convenience calls use the same scopes.
- [Custom item content](docs/ui.md#custom-item-content) in Tabs, SegmentedButton, Breadcrumb,
  Stepper and RadioGroup. Tabs can now show application-tinted icons without losing native
  close buttons, reorder or tear-out. (#95)
- `.Clickable().Draggable(UI::DragMode::Threshold)` starts an item drag after pointer movement
  exceeds the drag tolerance, suppressing the release click even after returning to the source.
  `.Draggable()` still starts immediately for direct manipulation. (#91)
- Added a Desktop page to Gallery for trying native dialogs, shell actions, clipboard and standard directories.
- `Desktop` opens native file, folder, save and message dialogs, opens URLs and paths, and reveals
  files in Explorer or Finder. The harness `desktop` command scripts the next response offscreen.
- `Host::Config::CloseRequested` lets apps ask before quitting. `FileSystem` now resolves standard
  user directories and handles arena-backed path joins, parent paths, filenames and extensions.

### Changed

- **Breaking:** [font families](docs/styling.md#font-families) are now `Font::Family` handles
  shared by text, themes, settings and icons. Raw strings no longer convert implicitly.
  Use a built-in handle or call `Font::FamilyOf(name)` once and reuse the result.
  Use `.Name()` to read it. Fallback chains are no longer limited to 127 UTF-16 code units
  in themes and settings.
- **Breaking:** replace `Icons::FromImage`, `Icons::GlyphSymbol` and `Icons::NamedSymbol`
  with `Icons::Image{ handle }`, `Icons::Glyph{ family, codepoint }` and `Icons::Symbol(name)`.
  Catalog registrations during `Build` or `End` take effect next frame. Register in `Initialize`
  or `Begin` to use a catalog immediately.
- `SegmentedButton::Build` and `BuildMulti` now render an empty track when the item count
  is zero, matching scoped usage. Skip the call to hide the control instead.
- **Breaking:** `Badge::BuildHotKey` now returns `Badge::Result` (harness type `"badge"`)
  instead of the removed `Badge::HotKeyResult` (`"hotKeyBadge"`).
- **Breaking:** replace an empty `Tabs::BeginBar` / `EndBar` pair with `Tabs::BuildBar`.
  A scoped bar now expects one `BuildItem` or `BeginItem` / `EndItem` per tab.
  `Tabs::TabResult` is now `Tabs::ItemResult`.
- **Breaking:** pair every `Begin*` with `End*`, including closed overlays. Use
  `AcceptsContent` to guard children, access child states explicitly and pass row, cell
  and toast indices when building items. See [component scopes](docs/ui.md#component-scopes).
- **Breaking:** controls and composites now use component namespaces. Replace `UI::Button(...)`
  with `UI::Button::Build(...)`, `UI::ButtonOptions` with `UI::Button::Options`, and
  `UI::BeginButton` / `UI::EndButton` with `UI::Button::Begin` / `UI::Button::End`.
  Primitives stay flat.
- Reorderable list rows, column headers and draggable tabs now use the shared drag threshold.
  Small movements still click or sort. List rows also honor custom drag options when built-in
  reordering is off.
- **Breaking:** matched shortcuts stay `EventKind::Key`; check `UI::Event::Action` instead of
  `EventKind::Action`, use `GetScope(event->Action)` instead of `event->ActionScope`, and use
  `event->IsTextKey()` instead of `event->IsText`. Editing semantics are internal; use the
  built-in handles instead of `ActionSemantics`, `Semantic`, `.Semantics()` or `GetSemantics()`.
  `Binding::ForbiddenModifiers` is removed: omit a modifier from both required and optional sets
  to disallow it. Actions support up to eight bindings.
- **Breaking:** `ElementResult::Keyboard` and `TakeKeyboardInput(element)` now return an ordered
  `KeyboardOps` (`SpanView<KeyboardOp>`) for every focused control in a single frame, replacing
  `KeyboardInput` and the flat keyboard fields on `ElementResult` (`Navigate`, `Edit`, `Text`,
  `TabDirection`, `Submitted`, `SubmitModifiers`, `SpacePressed`, `Cancelled`, `DeletePressed()`).
  Widget results such as `TextInput::Result`, `NumberField::Result`, `Calendar::Result`,
  `ListView::Result`, `CommandPalette::Result`, and `FilterableListView::Result` keep their
  relevant `Submitted` / `SubmitModifiers` / `Cancelled` fields directly.
- Every active control now processes ordered bursts of typing, editing, and navigation in one
  frame, preserving order across submit, cancel, and focus changes.

- **Breaking:** `UI::Clipboard` moved to `Clipboard`. Custom Windows manifests must include the
  Common Controls v6 dependency from `cmake/windows/LoopUIApp.manifest` for native dialogs.

### Fixed

- `loopui stop` keeps the session if it cannot confirm the launched app exited. A new `start`
  or `test` no longer replaces a session whose app could not be stopped.
- Hot reload recognizes equivalent launch settings such as `--scale 1.5` and `--scale 1.50`.
- `loopui test` validates commands in batches before app initialization instead of making a
  round trip per command.
- `loopui view` now respects display scaling at 1:1 and in Fit mode, and smooths fractional zooms.
- Windows SDK installs now retry the final directory rename when a file is briefly locked.
  If the rename fails, `sdk_install_failed` includes the OS error code. (#3)
- Column reorders request a repaint, cancelling a drag breaks the multi-click sequence, and
  tab tear-out releases remain associated with their source when another drag starts in the same frame.
- Keyboard bursts now preserve repeated filter navigation and clamp number fields after each
  step. Typing and deleting a character in one frame no longer removes an existing tag. Repeated
  spaces use linear frame storage.
- Space and printable keypad keys count as text keys. Modified Space and Escape no longer trigger
  activation or cancellation, and Windows Ctrl+Space no longer inserts a stray space.
- Shortcut capture suppresses text from the captured key. Deferred keyboard input no longer
  silently drops events after the first 256.

- `FileSystem::GetParent` respects Windows UNC shares and extended-length volume roots.
- Bounded desktop request reservations and made failed cancellation dispatch retryable. Native
  shutdown now waits for outstanding dialog work, including macOS sheet completions.
- Updated the macOS installer (`tools/install.sh`) to automatically and idempotently add
  `$LOOPUI_HOME/bin` to the user's shell profile (`~/.zshrc`, `~/.bash_profile`,
  `~/.config/fish/conf.d/loopui.fish`, or `~/.profile`), matching the Windows installer.
- Searchable combo boxes and multi-selects skip filtering when the search is empty. Multi-selects and tree selects no longer build an extra row beyond the visible range.
- Tree select searches now keep matches more than 64 levels deep and index parent nodes only when needed.
- Clicking outside a searchable combo box clears its filter so the next open shows all items.
- Nested text options now preserve `Selectable()` on control labels, titles and messages. Button labels also respect explicit `PixelSnapping()` without needing extra padding.
- Tree view rows reserve enough space for either expand icon so wider system symbols no longer overflow the button.
- Dragging tabs now checks the current items before allowing a reorder across the pinned boundary.

## [0.6.7] - 2026-12-12

### Added

- Added `UI::TextLineGap` (`UI::TextEditor::LineGap`) and `Options::LineGaps` to insert visual
  placeholder spacer rows before any logical line or after EOF in `UI::TextEditor`.
- Added composable `UI::TextEditor::GutterColumn`, `GutterSide`, `GutterDrawContext`, and
  `Options::GutterColumns` for custom gutter lanes alongside line numbers.
- Added `UI::TextEditor::SetScroll`, `SetScrollY`, `SetScrollX`, `Options::HideScrollbar`, and
  extended `UI::TextEditor::ViewportInfo` (`ScrollY`, `ScrollX`, `ContentHeight`, `ViewportHeight`,
  `TotalVisualRows`) for programmatic and synchronized scrolling.
- Built the interactive `loopui gallery` showcase app (`LoopUIGallery` / `LoopUIGalleryTests`) with
  an Overview landing page, live Theme Studio, quick appearance popover, dedicated Text & Typography
  and searchable Icons pages, and one-component-per-page stories across all LoopUI controls, inputs,
  pickers, layouts, feedback widgets, overlays, and collections, and moved the component and
  packaging QA fixture into `tests/controls` (`Controls` / `LoopUIControlsTests`).
- `UI::HotKeyBadge` now defaults to `ComponentSize::Small` when no explicit size is specified.
- `loopui view` and `loopui gallery` now launch detached by default (pass `--foreground` to keep the
  window attached to the calling terminal), with separate per-command window icons (amber for
  `LoopUI View`, blue-purple for `LoopUI Gallery`) and distinct Windows taskbar grouping.
- Added default blue-purple LoopUI app icons (`src/app.ico` and `src/app.icns`) to the `loopui new`
  app template, updated the Gallery/Controls app icon and `assets/logo.png`, and added a dedicated amber
  ring icon for `LoopUI View` on Windows and macOS.

### Fixed

- Rewrote macOS window presentation to render Metal into a 3-slot `IOSurface` swapchain ring and
  present completed frames onto a plain `CALayer.contents` inside `CATransaction` (removing
  `CAMetalLayer`), eliminating scroll tearing and cadence wobble while cutting a full VBlank of
  presentation latency compared to `CAMetalLayer` VSync. Also smoothed `CADisplayLink` work-time
  estimates with a fast-attack / slow-decay EWMA, tracked target display-link ticks across
  back-to-back input bursts, and deduplicated companion pointer moves without waking before
  `scrollWheel:` / mouse button / magnify events.
- Fixed flexbox `JustifyContent::SpaceBetween` / `SpaceAround` / `SpaceEvenly` combined with a non-zero
  `Gap` leaving `(ChildCount - 1) * Gap` of unused trailing space instead of aligning the last child to
  the trailing edge.
- Fixed `UI::TreeView` expand/collapse (`SetExpanded`, chevron clicks, double-click, keyboard arrows)
  and sortable `GridCore` column header clicks not requesting a follow-up frame when expansion or sort
  state changed mid-frame.
- Fixed `LoopUI View` 1:1 preview jumpiness during window resizing by deriving the canvas viewport
  from the current window size and measured chrome size instead of a one-frame-lagged rect.
- Moved `LoopUI View` session discovery and metadata polling off the render thread onto the
  background watcher thread, eliminating periodic resize flicker and pan stutters.
- Cleaned up CLI session files deterministically: `loopui stop` removes session files (`.json`,
  `.log`, `.live`, `.*.frame`, `.build.txt`) and empty scope directories, successful builds delete
  `.build.txt` after reading compiler warnings, passing `loopui test` runs clean up their session
  files, and read-only commands (`status`, `logs`) no longer create empty scope directories or
  orphan `.log` files.

## [0.6.6] - 2026-12-12

### Added

- Added opt-in `AnchorScroll` to `UI::ListView::Params` and `UI::ListView::ScrollPixels(state)` so
  lists with dynamic row insertions keep the viewport anchored to the visible row.
- Added `Icons::Id::Bullseye` and `Icons::Id::Eject` to the portable icon catalog.
- Added session detachment (`Detach`) to `LoopUI View`'s session dropdown menu.

### Changed

- Give filled `Primary`, `Danger`, and status controls the standard control border, and adapt
  control borders, top `BorderHighlight` rims, and `Hover`/`Pressed` overlays (including `Toggle`,
  `Checkbox`, `RadioGroup`, and `Slider` thumbs) by fill contrast so edges, top highlights, and
  hover/press states remain visible across all themes, accents, and custom colours.
- Further softened `Border`, `BorderHover`, and `BorderHighlight` in the built-in Dark and Light
  themes for quieter control edges and top specular highlights, while giving unfilled `Outline`
  buttons (`BorderSubtle`) and selection indicators (`Checkbox`, `RadioGroup`, `MultiSelect` check
  boxes, and `Slider` thumbs via `ControlTrack`) distinct resting borders.
- Refined `LoopUI View` with a continuous surface frame around the recessed canvas, monospace
  activity labels/timestamps/frame numbers, inline expandable command details with selectable text
  cursors, and split the viewer implementation into `harness/cli/view/`.

### Fixed

- Fixed vertical text centering (`ResolveBaselineY`) to account for font leading so cap-height
  glyphs and inline icons align vertically in `StatusBarItem` and single-line text containers.
- Centered `UI::StatusBarItem` content vertically and adjusted `UI::AppBarHeight()` to 36 logical
  pixels so standard controls center symmetrically across DPI scales.
- Fixed hover cursors on `UI::Text` (selectable `IBeam`) and `UI::RichText` (`IBeam` and link
  `Hand`) via `UI::Internal::SetElementCursor`.

## [0.6.5] - 2026-12-11

### Changed

- Softened resting and hover borders in the built-in Dark and Light themes for quieter inputs,
  buttons, and segmented controls, while preserving focus and validation indicators.

### Fixed

- Changed Dark `ColorToken::SurfaceControl` back to translucent white (`rgba(255, 255, 255, 20)`) so
  resting controls (buttons, fields, pickers, active segments) always stack lighter over `Surface`,
  `SurfaceRaised`, and `SurfaceSubtle` cards (including `CardVariant::Filled` inside panels and
  modals).

## [0.6.4] - 2026-12-11

### Added

- Added `.Bare()` styling to `UI::TextEditor::Options` and `UI::TagInput::Options` for parity with
  `UI::TextInput` and picker triggers.

### Changed

- Updated `FieldSurface()` to use `ColorToken::SurfaceControl` (`#222229` in Dark, `#ffffff` in
  Light) so outlined fields and pickers match adjacent `.Secondary()` buttons and stay elevated
  above `Surface` panels and `SurfaceRaised` modals.
- Restored the `UI::Text` label and text-block reuse fast paths for `FontFamily`, `Bold`, `Italic`,
  and `FontWeight`, added a content-verified last-family fast path in `InternFontFamily`, and
  trimmed redundant per-node mask/theme work in `layout.cpp` and `DefaultRenderForeground`.

### Fixed

- Stopped inheriting default component `BoxShadow` values in `ElementOptionsData::WithDefaults`
  when a caller overrides `BackgroundColor` to a transparent or translucent color without setting
  `BoxShadow`, and clipped out the caster rect in `Renderer::DrawShadow` when the caster does not
  opaquely fill its own interior so shadows never bleed through translucent or fading elements.
- Skipped focused border recoloring on `.Bare()` and `SuppressKeyboardFocusRing` `UI::TextEditor`
  and `UI::TagInput` instances.

## [0.6.3] - 2026-12-11

### Changed

- Restored default `ComponentSize` control heights (`Small` 24, `Medium` 28, `Large` 32 design px;
  padding `8×2`, `10×4`, `14×6`) to match the 13 px desktop typography scale.
- Unified Dark and Light control surfaces and resting borders: `FieldSurface()` now uses
  `ColorToken::Surface` in both themes, Dark `SurfaceSunken` (`#131318`) and `SurfaceControl`
  (`#222229`) share the same neutral graphite hue, Light `ControlThumb` uses crisp `#ffffff` with
  a bordered/elevated `UI::Slider` thumb, and secondary buttons and `UI::SegmentedButton` tracks
  use `Edge::Control` borders to match adjacent fields and pickers.
- Avoided multi-pass overflow layout in `layout.cpp` and removed hot-path `thread_local` lookups in
  `SCurrentThreadId()` and `Perf::Internal`.

### Fixed

- Embedded `LoopUI.metallib` into the macOS `LoopUI` library as a fallback when `NSBundle` does not
  contain it, fixing `loopui view` crashing on macOS.

## [0.6.2] - 2026-12-11

### Changed

- Refreshed the built-in Dark and Light themes with deeper neutral dark surfaces, translucent
  dark-mode fields and crisp white light-mode fields, clearer control borders, lighter elevation
  shadows, muted semantic status colors, soft-tinted badges, and a subtle translucent focus halo.
- Increased default `ComponentSize` control heights (`Small` 28, `Medium` 32, `Large` 36 design
  px) for more comfortable input and button proportions.
- Changed `UI::Theme::DefaultAccent` to `Accent::Neutral`, added `UI::Theme::Accent::Indigo`, and
  refined the preset accent palette.
- Suppressed keyboard focus rings by default on internal popup list/menu containers in
  `UI::DropdownMenu`, `UI::ComboBox`, `UI::MultiSelect`, and `UI::TreeSelect`, skipped
  `BorderFocus` edge recoloring when `SuppressKeyboardFocusRing` is set (such as `FilterCore`
  dividers in `UI::FilterableListView` and `UI::CommandPalette`), and made `UI::CommandPalette`,
  `UI::DropdownMenu`, and `UI::ComboBox` honor explicit `SuppressKeyboardFocusRing(false)`
  overrides.

### Fixed

- Fixed `UI::CommandPalette`, `UI::FilterableListView`, and searchable picker filter bars shrinking
  or changing height when their list overflows `MaxHeight` or when bare `UI::TextInput` affix
  buttons toggle.
- Aligned framed `UI::Checkbox` box-side horizontal padding with its vertical box inset and sized
  checkbox boxes to even dimensions for symmetric centering.

## [0.6.1] - 2026-12-11

### Added

- Added six new core UI components covering form ergonomics and navigation/flow:
  - `UI::BeginFormField` / `UI::EndFormField` (vertical & horizontal form field wrapper with label,
    required indicator, helper text, and validation status messages).
  - `UI::FileDropZone` (drag-and-drop file zone with dashed/active border feedback, extension
    filtering, accepted/rejected drop counts, and browse action).
  - `UI::MultiSelect` (multi-value searchable dropdown picker with removable chips, `+N` overflow
    badge, optional select-all/clear bar, and virtualized checkbox list).
  - `UI::Pagination` (1-based page navigation bar with stable sibling/boundary ellipsis window,
    optional first/last edge buttons, and compact mode).
  - `UI::Stepper` (horizontal and vertical multi-step indicator with auto/explicit `Pending`,
    `Active`, `Completed`, `Error` states, descriptions, and optional interactive step navigation).
  - `UI::TreeSelect` (hierarchical dropdown picker composing `TreeView` with ancestor-preserving
    search, optional path display, and leaf-only selection mode).
- Added column hiding (`UI::Collections::Column::Hidden`) and header drag-reorder
  (`AllowColumnReorder`, `ReorderFromColumn`, `ReorderToColumn`, `ColumnsReordered`, respecting
  `FrozenColumnCount`) to `UI::TableView` and `UI::TreeView`, plus `UI::TableView::SelectAll` and
  `UI::TableView::ClearSelection`.
- Added per-option muted `Description` text to `UI::RadioGroupItem`, `UI::Sheet::Side::Top`
  support to `UI::Sheet`, and an opt-in find/replace bar (`UI::TextEditor::FindBarState` /
  `UI::TextEditor::BuildFindBar`) to `UI::TextEditor`.
- Added shared `UI::ValidationState` (`None`, `Error`, `Warning`, `Success`) and semantic border
  styling across `UI::TextInput`, `UI::NumberField`, `UI::TagInput`, `UI::TextEditor`, `UI::ComboBox`,
  `UI::DatePicker`, `UI::TimePicker`, and `UI::ColorPicker`.
- Added `.Placeholder(...)`, `.Clearable(bool)`, and `.Searchable(bool)` / `.SearchPlaceholder(...)`
  (with `ItemIndex`, `FilteredCount`, `SearchText`, `ClearSearch`) to `UI::ComboBox`.
- Added date-range selection (`UI::Calendar::DateRange`, `UI::Calendar::BuildRange`,
  `UI::DatePicker::BuildRange`) with span highlighting and hover preview.
- Added per-tab `Disabled` and `Pinned` flags to `UI::Tabs::Item` (respecting keyboard focus,
  hotkeys, close rules, compact pinned rendering, and pinned reorder boundaries) and in-place
  `UI::Toast::Update(state, handle, params)`.
- Added `FindNext`, `FindPrevious`, `CountMatches`, and `ReplaceAll` search helpers (supporting
  case-sensitive, whole-word, and wrap-around options) to `UI::TextEditor`.
- Added tri-state `UI::CheckState` (`Unchecked`, `Checked`, `Indeterminate`) overloads to
  `UI::Checkbox`, `.Loading(bool)` and `.Toggled(bool)` to `UI::ButtonOptions` (`UI::Button` and
  `UI::IconButton`), and semantic variants (`.Success()`, `.Warning()`, `.Info()`), `.Dot(bool)`,
  and `UI::BadgeCount(id, count, maxCount, options)` to `UI::Badge`.
- Added `.Clearable(bool)` (`TextInput::Result::Cleared`), `.Prefix(const SChar*)`, and
  `.Suffix(const SChar*)` to `UI::TextInput`; `.Prefix(...)`, `.Suffix(...)`, and focused
  mouse-wheel stepping to `UI::NumberField`; and custom `.Delimiters(const SChar*)` plus growable
  capacity (`MakeState(0, maxTagLength)`) to `UI::TagInput`.
- Added per-item `Disabled`, single-tab-stop roving arrow navigation, and `UI::SegmentedButtonMulti`
  to `UI::SegmentedButton`; `.Vertical(bool)`, `.ShowTicks(bool)`, and `.TickInterval(f32)` to
  `UI::Slider` / `UI::RangeSlider`; `.Collapsible(bool)` + `IsCollapsed`/`SetCollapsed`/`ToggleCollapse`
  to `UI::SplitView`; keyboard-focusable/activatable links to `UI::RichText`; `.Separator(...)` and
  `.MaxItems(u32)` overflow collapsing (`BreadcrumbResult::OverflowClicked`) to `UI::Breadcrumb`;
  vertical orientation support (`ArrowNav::Vertical`, horizontal `ToolbarSeparator`, vertical
  `ToolbarSpacer`) to `UI::Toolbar`; and `.FallbackIcon(...)`/`.FallbackColor(...)` placeholder
  rendering to `UI::Image` (plus `Image::Status::Ready` fallback in `UI::Avatar`).
- Added full 100–900 font weight support (`Renderer::FontWeight::Thin` through `Black` plus numeric
  weights) on `Renderer::FontSpec`, `Renderer::TextSpan`, `UI::OptionsBase::FontWeight(...)`,
  `UI::RichText::Span`, `UI::TextCore`, DirectWrite, and CoreText, exposed `fontWeight` in text
  harness data, and decoupled `.Bold()` / `FontWeight` from `.Italic()` so weight and italic compose
  independently across inheritance and component defaults.
- Added comma-separated font fallback chains (e.g. `"Inter, Segoe UI, sans-serif"`) with primary
  family resolution and per-glyph fallback (`IDWriteFontFallbackBuilder` on Windows DirectWrite,
  `kCTFontCascadeListAttribute` on macOS CoreText), added `FontRole::Serif` and generic family
  tokens (`sans-serif`, `serif`, `emoji`), and raised `MAX_FONT_FAMILY_NAME` from `32` to `128`.
- Added `LineHeight` / `LineHeightPixels` (`UI::LineHeight`) and `LetterSpacing` (tracking in
  logical pixels) across `Renderer::FontSpec`, DirectWrite and CoreText backends, `UI::OptionsBase`
  (inheritable), `UI::Text`, `UI::RichText` (including per-span `LetterSpacing`), and `UI::TextEditor`.
- Added OpenType font feature toggles (`Renderer::FontFeatureFlags` and `.TabularNums()`,
  `.OldstyleNums()`, `.SmallCaps()`, `.Ligatures(bool)`, `.DiscretionaryLigatures()`,
  `.SlashedZero()`, `.FontFeatures(...)`) across `Renderer::FontSpec`, DirectWrite (`IDWriteTypography`),
  CoreText (`kCTFontFeatureSettingsAttribute`), `UI::OptionsBase` (inheritable), and `UI::RichText::Span`.
- Added multi-line clamping and ellipsis via `.MaxLines(n)` on `UI::OptionsBase` (Paragraph group),
  `UI::Text`, `UI::RichText`, and `UI::TextCore` (including extending the clamped last line across
  the remainder of its paragraph before trimming with `…`, respecting hard line breaks, clamping
  height-constrained wrapped `TextOverflow::Ellipsis`, and exposing `maxLines` in harness data).
- Added `.Selectable(bool)` to `UI::Text` (matching `UI::RichText` with drag/word/line pointer
  selection, `Ctrl/Cmd+A` & `Ctrl/Cmd+C`, `Escape` clear, `Cursor::IBeam`, `TextResult` selection
  bounds, and harness `selectable`/`selectionStart`/`selectionEnd` capture).
- Added wavy and dashed underline decorations (`Renderer::TextDecoration_WavyUnderline`,
  `Renderer::TextDecoration_DashedUnderline`, `.WavyUnderline()`, `.DashedUnderline()`),
  `DecorationColor`, and `DecorationThickness` (`0.25`–`32` px; `0` uses font metrics) across
  `UI::OptionsBase`, `UI::RichText::Span`, `UI::TextHighlight`, `Renderer::TextSpan`, and
  `Renderer::DrawString`.
- Added configurable tab stop width (`.TabWidth(spaces)` / `FontSpec::TabSpaces`, 1–16 spaces) across
  DirectWrite (`SetIncrementalTabStop`), CoreText (`kCTParagraphStyleSpecifierDefaultTabInterval`),
  `UI::Text`, `UI::RichText`, and `UI::TextEditor`.

### Changed

- Refreshed the built-in `Dark` and `Light` themes with neutral graphite/zinc palettes, translucent
  relative controls and recessed wells, quiet tonal resting borders, dual-layer (`Key` + `Ambient`)
  `UI::Theme::ElevationShadow` depth (`None`, `Control`, `Raised`, `Floating`), subtle top specular
  highlights (`BorderHighlight`), and interactive hover/focus border states (`BorderHover`,
  `BorderFocus`).
- Expanded and unified `UI::Theme::ColorToken`: renamed `SurfaceMuted` to `SurfaceSubtle`, added
  `SurfaceSunken`, `SurfaceControl`, `BorderHover`, `BorderFocus`, `BorderHighlight`, and subtle
  status fill tokens (`SuccessSubtle`, `WarningSubtle`, `DangerSubtle`, `InfoSubtle`), and clarified
  `BorderSubtle` (quiet panels/dividers) vs. `Border` (resting control/input outlines).
- Updated default typography and sizing tokens for desktop density: `13 px` base font
  (`DesignFontSize = 13.0f`), rounded `UI::Em()` scaling, `24 / 28 / 32 px` `Small / Medium / Large`
  control heights with roomier horizontal padding, and dedicated `Modal` dialog insets.
- Updated `UI::BeginGrid` to compute exact pixel track widths after initial layout measurement so
  multi-column grids with gaps align to the full container width without fractional percentage drift.
- Unified overlay `Open(State*)` across `UI::Overlay`, `UI::Modal`, `UI::Sheet`, and `UI::Popover`
  to return `void` (matching all other overlays and pickers), inherited `UI::ElementResult` on
  `UI::CommandPalette::Result`, tightened `const`-correctness on read-only component getters and
  input arrays (`TreeView::Params::Nodes`, `Modal::Options::Buttons`, `Tabs::BeginBar`), and
  deferred all stateful component teardown through `StatePool` `DestroyState` callbacks.
- Bundled font face parameters into `Renderer::FontSpec` (`Family`, `Size`, `Style`) and split
  paint-only `Renderer::TextDecorationFlags` (`TextDecoration_Underline`,
  `TextDecoration_DoubleUnderline`, `TextDecoration_Strikethrough`) from shaping
  `Renderer::FontStyleFlags` (`FontStyle_Bold`, `FontStyle_Italic`) across `Renderer`, `UI::TextCore`,
  `UI::OptionsBase` (`FontStyle`/`TextDecorations`), `UI::RichText::Span`, and `UI::TextHighlight`.
- Removed fixed custom font registration and family-interning caps (D3D11 8-file limit, Metal 32-face
  limit, and `UI::TextCore` 32-family limit that fell back to per-frame memory), invalidated renderer
  and `UI::TextCore` font/layout caches on `Renderer::RegisterFontData` and `Renderer::SetDefaultFont`
  (including mid-frame), and exposed app-registered families through
  `Renderer::Typography::GetInstalledFamilies()`.
- Upgraded macOS CoreText font creation to use `[NSFont systemFontOfSize:weight:]` for the system UI
  font and `CTFontDescriptor` trait matching for named families, and included font weight and variation
  axes in Metal's glyph-atlas font hash.

### Fixed

- Vertically center font-glyph icons (`Renderer::DrawIcon`) using actual glyph ink bounds in both
  DirectWrite and CoreText instead of font-wide `Ascent`/`LineHeight`, matching bitmap icons and
  macOS SF Symbols.

## [0.6.0] - 2026-12-10

### Added

- Added `UI::TextEditor::Options::LineHeight(f32)`, `GutterMinDigits(u32)`, and
  `GutterPadding(u16, u16)`, undoable `UI::TextEditor::ReplaceRange(...)`, and
  `UI::DropdownMenu::IsShowing(...)` / `UI::DropdownMenu::Reset(...)`.
- Added generic per-range and per-line text highlighting (`UI::TextHighlight`, `UI::TextVisibleRange`,
  `UI::TextHighlightSink`, `UI::TextHighlightCallback`) to `UI::TextEditor::Options::Highlights(...)`
  and `UI::TextInput::Options::Highlights(...)`, monotonic `Revision(const State*)` on `TextEditor`
  and `TextInput`, independent `DecorationColor` on `UI::TextHighlight` and `UI::RichText::Span`,
  and a shared O(K log K) sweep-line span flattener under `UI::TextCore`.
- Added `UI::Input::ClearDefaultBindings(...)` and `UI::Input::Builtins::TabActions` to reclaim
  unlocked built-in default shortcuts during `App::Initialize`.
- Added component state lifecycle counters (`states.live`, `states.created`, `states.released`,
  `states.change`), per-pool breakdown (`memory.pools`), `SPool` crash-region attribution, and
  hot-reload orphan state leak checks to the harness and runtime.
- Added `loopui query --interactive` to return compact summaries of visible interactive elements
  (with `disabled`, `selected`, `clipped`, `scrollable`, `focused`, and scalar state fields),
  `loopui scroll --into-view <target>` and directional scroll aliases (`up`/`down`/`left`/`right [N]`),
  clearer `prefer` theme output (`systemTheme`, `effectiveTheme`, `themeOverridden`, `appTheme`),
  session-scope diagnostics (`scope`, `scopeKind`, `activeSessions`, `hint`) on `not_running`, plus
  richer `clipped_target` error details (`border`, `scrollTarget`, `scrollDelta`), `id`/`name`
  cross-suggestions on `missing_target`, `typeSuggestions`/`mountedTypes` hints when `--type`
  matches no mounted element, and scroll-axis clipping exclusion in `query --diagnostics`.
- Added `UI::FrameReason::Looping` for indeterminate/continuous animations (`UI::Spinner` and
  indeterminate `UI::ProgressBar`/`UI::ProgressRing`), `requested.looping` in `perf`, and per-frame
  requester attribution in the
  automation harness: `wait` / `--wait` now settles once finite animations finish (reporting active
  looping controls in `looping`) and includes `requesters` (`id`, `type`, `path`, `reasons`) on
  unsettled results and `settle_timeout` / `condition_timeout`.
- Changed `loopui` `stale_build` source scanning from an ad-hoc blacklist to a source/build-file
  allowlist plus explicit `RESOURCES` declared in `loopui_add_app(...)`, eliminating false
  positives from PNG screenshots and scratch files saved inside the project directory.
- Updated `UI::TreeView` flattening and `SetSubtreesExpanded` to build a scratch-arena adjacency
  graph so nodes may be supplied in any order (BFS, child-before-parent, interleaved) while
  preserving sibling order and guarding against `ParentID` cycles.
- Added `loopui view [--session NAME] [--tail N]` to open a live LoopUI window that discovers and
  switches between active sessions across scopes (or attaches directly to `--session NAME`), showing
  the offscreen screen an agent is driving alongside the session's activity log, backed by a
  zero-overhead-when-unattached double-buffered memory-mapped frame transport (`Harness::LiveFrame`).

### Changed

- Made `UI::ElementID` an 8-byte explicit strong handle (removing implicit integer conversion and
  moving the interned UTF-16 name off `ElementID` onto `UI::Element::IDText` with safe live lookup
  via `UI::GetElementIDText(ElementID)`), replaced raw `u64` element IDs across UI/input/host
  state (`FloatingRootID`, keyboard focus/scopes, `FrameRequester`), and upgraded
  `UI::Toast::Handle` and `Http::RequestId` from `u32` aliases to distinct explicit strong handles.
- Simplified and unified the `loopui` CLI lifecycle and dispatch:
  - Merged `loopui dev` into `loopui start [app|path]`, which now builds or hot-reloads by default
    and accepts `--no-build`, `--restart`, `--config`, `--arch`, `--release-harness`, `--sdk`,
    and `--script` alongside launch options; `loopui build [app]` now takes an optional
    positional app target (removing `--target`), and `loopui test` accepts `--sdk`.
  - Removed `loopui watch`, `--watch`, and `--console` (superseded by `loopui view`),
    along with `Platform::OpenTerminal` and `Platform::EnableColors`.
  - Unified CLI command dispatch and global `--session NAME` extraction so `--session` works
    consistently before or after any session-scoped command and is rejected on non-session commands.
  - Consolidated 18 single-use harness error codes into consistent families (`download_failed`,
    `checksum_failed`, `sdk_install_failed`, `sdk_missing`, `docs_missing`, `io_failed`,
    `protocol_error`, `unreadable_file`, `invalid_image`), folded `loopui upgrade [version]` into
    `loopui sdk upgrade [version]` and active SDK `path`/`docs` into `loopui sdk` (dropping `upgrade`
    and `sdk path`), and enforced canonical 2D formats across automation verbs
    (`resize WxH`, `pointer`/`touch` `X,Y`, `scroll --by DX,DY` replacing `--x`/`--y`,
    `query <target> --diagnostics` traversing subtrees, and `--wait` working on read-only `prefer`/`clock`).
  - Improved CLI & automation feedback: `invalid_arguments` now prints a one-line `--help` pointer
    instead of dumping the full usage wall, `loopui docs <Symbol>` emits the missing-`api.md` hint
    on raw checkouts, `loopui new` reports `"tested": true`, `query --fields` hints on unknown
    top-level field names, `--in <id>` works both with bare positional ids (e.g. `click --in panel ok`)
    and standalone on `query` (`query --interactive --in <id>`),
    `query --interactive` exposes `draggable`/`droppable` flags, `SegmentedButton` segments now
    report `type: "segmentedItem"`, `missing_target` suggestions scope to `--in`, `not_text_target`
    lists descendant `textTargets`, and `AccessibleName` skips nested interactive descendants so
    inputs and collection containers don't inherit child icons or row text.

- Rewrote `SArena` as a pointer-only, non-copyable, non-movable allocator (`SArena_Create` / `SArena_Release`)
  with a minimal zero-macro API: `SArena_Push<T>` and `SArena_PushArray<T>` zero-back and
  construct in place (running default member initializers with zero stack temporary, eliminating the
  `*g = {};` large-struct stack-overflow trap), `SArena_AllocRaw` / `SArena_PushArrayRaw<T>` poison
  uninitialized bytes with `0xCD` in Debug builds (`SArenaFlag::NoPoison` opts out), temporary and
  thread-scratch slices use explicit `SArena_BeginTemp`/`SArena_EndTemp` and
  `SArena_BeginScratch`/`SArena_EndScratch` pairs, and legacy value-type
  and macro forms (`SArena_Make*`, `SArena_PushStruct`, `SArena_PushAndZeroStruct`, `SArena_Alloc`,
  `SArena_AllocNoZero`, `SArena_PushArrayNoZero`, `SArena_ResetAndDecommit`, `SSharedArena`) were removed.
- Renamed `perf` memory report fields to `memory.framePeak`, `memory.committed`, and
  `memory.committedChange` (replacing `frameArenaPeak`, `arenaCommitted`, and
  `arenaCommittedChange`).
- Unified all stateful UI components on opaque `struct State;`, arena-free `MakeState(...)`, and
  paired `ReleaseState(State*)` backed by internal state pools with loud leak detection at shutdown,
  and normalized retained rich text into `UI::RichText::State`, `MakeState`, `ReleaseState`, `Set`,
  `Span`, `Options`, `Result`, and `Build`. `Modal`, `Sheet`, and `Popover` now expose their own
  `Open`/`Close`/`Toggle`/`Reset`/`IsOpen` state methods.
- Unlocked the `tabs.*` built-in actions (`NewTab`, `CloseTab`, `NextTab`, `PreviousTab`,
  `SelectTab[0..8]`) for user rebinding and app opt-out, and updated `RegisterAction` conflict
  diagnostics to name built-in collisions and point to `UI::Input::Use` / `ClearDefaultBindings`.

### Fixed

- Fixed component layout, focus, painting, and sizing bugs across UI controls: `UI::ListView`
  `FitHeight` lists now render growing content immediately while capping viewport overrides by
  `MaxHeight`; `UI::MenuBar` switches menus cleanly on hover/keyboard navigation without lingering
  closing menus or stale trigger focus; `UI::Tabs` preserves horizontal bar `MinHeight` with zero
  tabs and vertically centers detached (`ShowCoverStrip = false`) tabs inside pinned `Bar.Height`;
  `UI::IconButton` keeps uniform padding overrides and wide icons square; `UI::TextEditor` tiles
  fractional line rects without overlap and paints full-width line bands behind the gutter and text;
  `UI::TextInput` affix buttons match field affix color; and `UI::TreeView`/`UI::TableView` derive
  row corner radii from row height instead of the outer container radius.
- Fixed `AppBarOptions::JustifyContent(SpaceBetween|SpaceAround|SpaceEvenly)` so `__content` fills
  the available bar width, distributes child groups, and registers inter-group gaps as window drag
  areas.
- Fixed `Perf` scope tracking during `UI` build so text measurements before an element's
  `MakeElement` are no longer attributed to a closed sibling container (such as an empty flex
  spacer), and exempted empty unpainted `FlexGrow > 0` spacers from false-positive `zeroSize`
  snapshot diagnostics.
- Fixed `UI::Input::Use()` silently returning `false` when called in `App::Begin()` by resolving
  key-to-action events before `App::Begin()` runs.
- Fixed `UI::CommandPalette` and `UI::FilterableListView` leaving the active cursor at `-1` after
  filtering to 0 matches and refining back to matching rows (or calling `SetFilterText` /
  `ClearFilter`).
- Fixed same-frame `ReleaseState(...)` and post-emit text mutations during `App::Build()` or
  `App::End()` causing use-after-free faults in Layout/Render/`CaptureFrame`: frame-bound layouts,
  runs, and buffers are now snapshotted or deferred through the frame retirement queue until
  `EndFrameData()`.

- Fixed O(N^2) trapezoid/triangle explosion and multi-second frame stalls in `Renderer::DrawPath`
  on dense oscillating fills and spiky polylines: `ReconcileFillSpans` now matches active spans by
  `LeftEdge` instead of array index, `TessellateFill` selects the lower-density sweep axis (X vs.
  Y), and opaque strokes with sharp hairpins stay on the direct linear stroke path.
- Fixed `UI::TreeView` internal indent/spacer elements (`__tv_indent`, `__tv_leaf_spacer`,
  `__tv_chevron_gap`) triggering false-positive `zeroSize` diagnostics by giving them an explicit
  zero height (`SizePixels(0)`).
- Rejected app themes with opaque (`alpha == 255`) `UI::Theme::ColorToken::Hover` or `Pressed`
  tokens during theme registration, since both are painted as translucent foreground overlays.
- Fixed `UI::TextEditor::SetText` leaving the caret at EOF instead of offset `0` after resetting
  scroll to the top of the document.
- Fixed explicit `.MinWidth(...)` and `.MinHeight(...)` (including `UI::SizePixels(0)`) to override
  the automatic min-content floor when shrinking `SizeFit()` flex items, matching CSS Flexbox
  `min-width: 0` / `min-height: 0`.

## [0.5.3] - 2026-12-08

### Added

- Added `UI::TakeKeyboardInput(Element*)` and `UI::KeyboardInput` for idempotent keyboard input
  consumption during `Begin*`, plus `SpacePressed`, `TabDirection`, and `DeletePressed()` on
  `UI::ElementResult` and `BackspaceAtStart` on `UI::TextInput::Result`.
- Added `UI::ClearKeyboardFocus()`, `UI::ArrowNav`, `.ArrowNav(...)`, `.FocusScope()`, and focus
  scope stack helpers (`UI::PushFocusScope`, `UI::PopFocusScope`, `UI::IsFocusScopeActive`,
  `UI::WasFocusScopeCancelled`, `UI::IsInActiveFocusScope`).
- Added opt-in retained `UI::RichTextState` (`UI::MakeRichTextState`, `UI::ReleaseRichTextState`,
  `UI::SetRichText`, and `UI::RichText(id, state, options)`) for large or frequently scrolled rich
  text documents.

### Changed

- Replaced distributed per-element `KeyboardNavRoot` state and APIs (`.KeyboardNavRoot*()`,
  `EnterKeyboardNavRoot`, `LeaveKeyboardNavRoot`, `IsKeyboardNavRootActive`,
  `IsInActiveKeyboardNavRoot`, `KeyboardNavRootCancelled`, `NavigateFromEvent`) with a single
  central focus target + focus scope stack, shrinking `UI::ElementState` from 48 to 32 bytes and
  rendering the focus ring via an O(depth) parent-chain replay instead of a full tree walk.
- Unified stateless wrapped text layout across `UI::Text` and `UI::RichText` on a shared
  budget-managed immutable layout cache (`TextCore::CachedLayout`) with cached `Run` wrap metrics,
  eliminating per-frame string copies and re-wrapping on steady frames and link hover.
- Consolidated `TextCore::State` arenas (7 → 3), removed `TextInput::State::Mask` in favor of shared
  cached masked layouts, and unified edit frame/paint/capture plumbing across `TextInput` and
  `TextEditor`.

### Fixed

- Fixed `MenuBar` failing to clear keyboard focus when closing a menu that had no prior focus
  target.
- Fixed viewport culling for wrapped `UI::Text` and `UI::RichText` inside scrollable containers so
  `DrawTextBlock` intersects against the active clip viewport instead of preparing and submitting
  offscreen lines, and added vertical clip culling in `Renderer::Text::Draw`.

## [0.5.2] - 2026-12-08

### Added

- Added standalone `EventQueue::Create(arena, wake, user)`, `EventQueue::Destroy(queue)`, and
  `EventQueue::DrainCalls(queue)` to `loopui/platform/event_queue/event_queue.h` so unit tests
  (`loopui_add_test`) can test background-thread `EventQueue::Call` dispatch without internal
  headers or a host.
- Added `UI::RichText` (`loopui/ui/components/controls/rich_text.h`), wrapped text with spans that
  change color, style, font family and size, plus span backgrounds, links, and mouse selection that
  copies. It lays out, aligns, measures and baseline-aligns like `UI::Text`.
- Added `CornerRadius` and `BorderWidth` to `UI::ControlMetrics` (`UI::GetControlMetrics(size)`),
  exposing size-scaled control corner radii and border width for custom components.

### Changed

- Underline, double underline and strikethrough are painted when text is drawn rather than shaped
  into it, so toggling them (a `UI::Link` or `UI::RichText` link on hover) no longer reshapes text.
- Replaced `Renderer::TextColorRange`, `Renderer::TextStyleRange`, and their separate `DrawString`
  overloads with `Renderer::TextSpan` and one ranged `Renderer::DrawString` overload, which also
  takes per-span font family and size. It now takes `align` and `overflow` like the plain overload,
  and its default `TextAlign::MiddleLeft` centres text vertically where the old overloads drew from
  the top: pass `TextAlign::TopLeft` to keep the old placement.
- Moved `Text::Typography` (`loopui/platform/text/text.h`) to `Renderer::Typography`, removing the
  top-level `namespace Text` from `loopui/loopui.h` so it no longer collides with app/test helpers
  named `Text(...)`.

### Fixed

- Fixed `UI::ElementOptionsData::WithDefaults` dropping `Style.RenderBackground`,
  `Style.RenderForeground`, and `Style.MeasureContent` callbacks supplied in `defaults`.

## [0.5.1] - 2026-12-07

### Added

- `UI::ElementOptions::PixelSnapping(bool)` (inherited by all `OptionsBase` builders) lets an
  element subtree opt out of physical-pixel grid snapping (or re-enable it for a nested subtree),
  enabling smooth subpixel animations and true SDF quad antialiasing for translation-only `Rect32`
  chrome and aligned path strokes.
- `Host::GetNativeWindowHandle()` returns the native OS window handle (`HWND` on Windows,
  `NSWindow*` on macOS), or `nullptr` when running headless or under the offscreen harness.
- Promoted `UI::Overlay::Placement` and `UI::Overlay::ResolvePlacement` to the public `UI::Overlay`
  API, and added `UI::Overlay::StepPresence` and `UI::Overlay::ApplyPresence` for custom floating
  overlays using `UI::Overlay::State`.

### Changed

- Float-coordinate renderer primitives (`Renderer::DrawImage`, `Renderer::DrawImageRepeat`,
  `Renderer::FillEllipse`, `Renderer::DrawEllipse`) no longer snap to the physical-pixel grid;
  ellipses and unsnapped SDF quads now expand their quad bounds by 1 px (`LoopUIDrawFlagExpandAA`)
  for symmetric subpixel antialiasing without clipped fringes or split-strip seams.
- `Transform32::TranslateX` and `TranslateY` are now `f32` instead of `i32`, preserving sub-pixel
  visual translations in `VisualTransform` and built-in sliding animations; `UI::ScrollTo` now
  takes `ScrollOffset` instead of `Transform32`.
- `loopui test` now accepts `--config Debug|Release`, `--arch x64|arm64`, and `--release-harness`
  for symmetry with `loopui build` (failing fast if `--config Release` is requested to build without
  `--release-harness`).
- `loopui upgrade` and `loopui doctor` now emit a `warnings` hint when the installed `loopui` CLI
  version is older than the project's SDK version.
- Optimized `App::Build` and text label caching: `AcquireElement` follows the prior frame's sibling
  chain to avoid hash probes, unchanged `UI::Text` labels reuse `LabelRun`s in place, `TextCore`
  retains unused label shapes for up to 120 frames (within a 4 MB budget) across brief unmounts,
  and `SyncElementInput`, `ApplyInheritedStyle`, and `ResultFromElement` add fast-path guards.

### Fixed

- Fixed spurious Win32 render-thread wakeups from same-coordinate `WM_MOUSEMOVE` / `WM_NCMOUSEMOVE`
  messages, duplicate or captured `WM_MOUSELEAVE` / `WM_NCMOUSELEAVE` messages, and redundant
  `TrackMouseEvent` re-arming during off-window drags, consolidating Win32 cursor tracking with
  DirectManipulation.
- Fixed `loopui dev` session stickiness in SDK projects after `loopui start <custom-exe-path>`:
  `dev` now falls back to `loopui.json`'s `app` when the previous session's app name is not a build
  target in the manifest.
- Fixed a leftover `Begin`/`End` typo in `docs/ui.md` and documented custom-component `Result`
  aggregate initialization (`Result{ UI::EndContainer() }`) and templated `OptionsBase` styling
  helpers.

## [0.5.0] - 2026-12-06

### Added

- Added `loopui/loopui.h`, a public umbrella header exposing the entire portable public API (core,
  platform services, UI foundation, all public components, and host) without internal or OS headers,
  precompiled automatically for apps declared with `loopui_add_app`.
- Added `loopui_arch` (`tools/arch/`), a native C++20 architecture graph tool that extracts
  compiler-verified dependencies and public APIs via dynamically loaded `libclang`, renders
  interactive HTML architecture/diff diagrams (`render html`) and compiler-verified API reference
  Markdown (`render api`), and exposes structured JSON `query`, `diff`, and `check` subcommands
  for agents and scripts.
- Added public custom-component helpers: `ElementOptionsData::WithDefaults(defaults)` (inherited by
  all `OptionsBase` structs), `UI::EffectiveComponentSize(Opt<ComponentSize> = {})`, and
  `UI::GetControlMetrics(Opt<ComponentSize> = {})` (`{ Padding, Gap, Height }`). Made the
  `ComponentSize` parameter optional (`Opt<ComponentSize> size = {}`, resolving the effective size)
  on `ListView::DefaultRowHeight`, `TableView::DefaultRowHeight`, `TreeView::DefaultRowHeight`,
  `ChipHeight`, and `Overlay::SurfaceDefaults`.

### Breaking

- **App precompiled header & public API (`loopui/loopui.h`):**
  - `loopui_add_app` now precompiles `loopui/loopui.h` instead of internal `loopui/pch.h`. Apps no
    longer implicitly receive C++ standard headers (`<algorithm>`, `<cassert>`, `<cmath>`,
    `<limits>`, `<new>`, `<type_traits>`, `<utility>`) or internal
    `loopui/ui/components/internal/component.h` helpers and constants (such as
    `c_controlBorderWidth`); include any needed standard headers explicitly.
  - Moved `DesignFontSize`, `Em`, and `Sp` from `UI::Theme` to `UI` (`UI::Sp`, `UI::Em`,
    `UI::DesignFontSize` in `loopui/ui/theme.h`), removing the `UI::Theme::` duplicates.
- **Layer & header layout (`host/`, `platform/`, `core/`):**
  - `loopui/runtime/*` (`Runtime::`) moved to `loopui/host/*` (`Host::`). Frame/window/clipboard
    APIs moved to `UI::` (`UI::FrameReason`, `UI::RequestNextFrame`, `UI::RequestFrameAfter`,
    `UI::GetFrameTimeUs`, `UI::GetFrameDeltaMs`, `UI::GetEnvironment`, `UI::IsAutomated`,
    `UI::RequestWindowCommand`, `UI::Clipboard`), working uniformly across windowed, offscreen, and
    headless contexts.
  - Removed `loopui/host/context.h`; apps use `loopui/host/host.h` (`Host::RequestShutdown`,
    `Host::SetAppData`, `Host::GetAppData`, `Host::RunWindow`, `Host::RunHeadless`). Moved
    `SetAppData`/`GetAppData` from `Host::Settings` to `Host::` and replaced
    `Host::GetAppDataRaw()` with overloaded `Host::GetAppData()`. Host/harness internals
    (`Host::InitializeProcess`, `Host::ShutdownProcess`, `Host::Context`, `Host::RunFrame`) live
    in `host/host_internal.h`.
  - Moved `event_queue` to `loopui/platform/event_queue/event_queue.h` (`EventQueue::`), `memory`
    to `loopui/core/memory/`, and `S_FAIL_IF` / crash notes to `loopui/core/crash.h`.
  - Renamed `loopui/platform/app_resources/` (`AppResources::`) to `loopui/platform/resources/`
    (`Resources::`) and `Image::LoadFromAppResource` to `Image::LoadFromResource`.
  - Split `UI::Input` action PODs out of `ui/frame.h` into `loopui/ui/action_types.h` and moved
    `UI::ComponentSize` into `loopui/ui/theme.h`.
  - Renamed `UI::Settings::SetUseRoundedCorners` → `SetRoundedCornersEnabled`,
    `UI::Settings::SetFrostedLayers` → `SetFrostedLayersEnabled`, and removed duplicate
    `UI::Theme::UseRoundedCorners()` (use `UI::Settings::IsRoundedCornersEnabled()`).
  - Moved host/harness subsystem lifecycle and internal types (`Initialize`, `BeginShutdown`,
    `Shutdown`, `InFlight`, `Create`/`Destroy`, `EventQueue::Post*`, `Windowing::Handle`,
    `Renderer::Target`, `Renderer::FramePixels`, and `platform/renderer/shaped_text_internal.h`)
    into `*_internal.h` headers across `platform/tasks`, `platform/http`, `platform/image`,
    `platform/logging`, `platform/crash`, `platform/event_queue`, `platform/windowing`, and
    `platform/renderer`.
- **Component hierarchy, options & naming (`loopui/ui/components/`):**
  - Replaced all 18 `S_UI_*_BUILDERS` / `S_UI_NO_*_BUILDERS` macros with flat
    `UI::OptionsBase<Derived, Caps, Data>` constrained by `UI::OptionCap` bitflags.
  - Reorganized components into `primitives/`, `controls/`, and
    `composites/{overlays,pickers,fields,collections,tabs}/` (no compatibility forwarding headers).
  - Removed `controls/checkbox_button.{h,cpp}` (`CheckboxOptions::Framed()` replaces
    `CheckboxButton`) and `ButtonOptionsBase`.
  - Renamed scoped component entry points from `BeginBuild`/`EndBuild` to `Begin`/`End`, dropped
    the `Get*` prefix from component state getters, renamed `TextEditor::Selection` →
    `SelectionRange` and `TextEditor::Viewport` → `ViewportInfo`, and scoped `Date`/`Weekday`,
    `Hsv`, and `TimeOfDay` under `UI::Calendar`, `UI::ColorPicker`, and `UI::TimePicker`.
  - Standardized all public `UI::` constants to `PascalCase` (`DesignFontSize`, `ScrollbarWidthDesign`, `MaxPageDepth`, `StickyShadowWidthDesign`, `DefaultMinWidthEm`, `DefaultMaxWidthEm`, `DefaultDurationMs`, `TooltipDelayMs`, `NoTime`).
  - Unified overlay state under `UI::Overlay` (`Modal::State`, `Sheet::State`, `Popover::State`
    inherit `Overlay::PanelState` / `Overlay::FlyoutState` and share `Overlay::*` methods); moved
    `TableView`/`TreeView` header/sort results onto `Result`, replaced `TreeView::Row*` getters
    with `TreeView::Row` (returning `TreeView::RowInfo`), and returned `ListView::State*` from
    `FilterableListView::BeginList` and `CommandPalette::Begin` (removing 12 pass-through row
    wrappers).

### Changed

- Refactored LoopUI into a strictly downward 4-layer DAG (`apps / harness / tests` → `host` → `ui` → `platform` → `core`, with `ui/components/` strictly tiered `internal/` → `primitives/` → `controls/` → `composites/`), verified at 0 violations and 0 cycles by `loopui_arch check`, including `host/host_internal.h` + `host/host.cpp` and `ui/input_router.cpp` owned cleanly under `UI::Internal`.
- Deduplicated HTTP request/slot lifecycle across WinHTTP and NSURLSession into shared `platform/http/http.cpp`.
- Embedded `Overlay::FlyoutState` / `Modal::State` directly by value inside `DropdownMenu`, `ComboBox`, `DatePicker`, `TimePicker`, `ColorPicker`, and `CommandPalette` (eliminating extra arena allocations and pointer indirections), extracted shared `GridCore::BeginBody` / `EndBody` / `HeaderEvent` for collection views, and standardized file-local constants to `c_*`.
- Replaced the hand-rolled C++ header parser in `loopui docs` (`harness/cli/apidocs.cpp`) with
  compiler-generated `docs/api.md` produced by `loopui_arch render api` and bundled into SDK
  release archives; `loopui docs <symbol> --raw` now queries `api.md` directly when the argument
  is not a guide name.

## [0.4.0] - 2026-12-03

### Added

- Windows Precision Touchpad support via DirectManipulation (without axis rail-locking), emitting
  true 2D `ScrollUnit::Pixel` deltas in logical pixels with native inertia and `Input::GesturePhase`
  lifecycle phases across both Windows and macOS.
- First-class pinch-to-zoom `UI::EventKind::Magnify` events (`MagnifyDelta` + `GesturePhase`) on
  both Windows (DirectManipulation) and macOS (`magnifyWithEvent:`), plus `UI::Event::IsPreciseScroll()`
  and `UI::Event::IsMomentum()` helpers and `scroll --unit/--phase`, `magnify`, and `touch` CLI
  harness commands.
- UI-thread touchscreen gesture recognition (`loopui/ui/input/touch.cpp`) from raw Win32 `WM_POINTER`
  touch contacts (`Input::EventKind::Touch*`): 1-finger tap with sticky-hover suppression, 1-finger
  scroll with bounds-aware momentum, 2-finger pinch/pan, and `ElementOptions::TouchAction(UI::TouchAction::None)`
  for direct-drag controls and canvases (applied to `Slider`, `SplitView`, `Scrollbar`, and `ColorPicker`).

### Changed

- Stricter default compiler diagnostics across LoopUI and apps declared with `loopui_add_app`
  (including SDK apps consuming `find_package(LoopUI)`): Windows now matches macOS with `/W4`
  (`-Wall -Wextra`), both platforms enable `-Wshadow`, `-Wundef`, `-Wimplicit-fallthrough`,
  `-Wunreachable-code*`, `-Wconditional-uninitialized`, `-Wunused-macros`, `-Wcomma`, `-Wformat=2`,
  `-Wnon-virtual-dtor`, `-Wsuggest-override`, Debug stack pattern auto-initialization
  (`-ftrivial-auto-var-init=pattern`), and warnings-as-errors (`LOOPUI_WARNINGS_AS_ERRORS=ON` by
  default; pass `-DLOOPUI_WARNINGS_AS_ERRORS=OFF` to disable).
- Rewrote the platform input, action catalog, and UI input-routing stack:
  - Simplified `Input::Key` and Win32/macOS key translation with top-row digit stability and
    non-Latin QWERTY fallback, replacing `ToUnicodeEx` / `UCKeyTranslate` layout tables.
  - Replaced `UI::Input::Builtins::Get()` with compile-time `UI::Input::Builtins::*` handles,
    removed `builtin_actions.{h,cpp}` and `router.{h,cpp}`, simplified `UI::Input::Use(h, bool)`
    and `BeginCapture(h, slot)` to consume directly from the frame event queue, and replaced
    `KeyboardCapture` with `CaptureTab`.
  - Extracted UI hit-testing, gesture/pointer/drag/drop routing, keyboard focus, and event queue
    machinery out of `loopui/ui/ui.cpp` into `loopui/ui/input/input_router.cpp` and
    `loopui/ui/ui_internal.h`, and unified `UI::MouseButton` into `Input::PointerButton`.

### Fixed

- Diagonal scroll chaining no longer discards the horizontal axis when an inner scrollable container
  is at its vertical boundary.
- Touchpad scroll and magnify gestures now latch to their target container across the gesture and
  momentum lifecycle so hitting a nested scroll edge mid-swipe does not bleed into parent containers.
- `TextEditor` with `RowSnap` now scrolls smoothly on `ScrollUnit::Pixel` touchpad input instead of
  snapping/easing per row, and Win32 mouse wheel messages sync pointer coordinates before dispatching.
- App bar content now fills the bar's height, so a custom drag area registered with
  `AppBarDragArea(id, true)` and `Height(SizeFill())` covers the full bar instead of collapsing
  to zero height (which left the window with no draggable region).

## [0.3.7] - 2026-12-03

### Changed

- Reduced macOS input-to-present latency by pacing continuous frames with a dedicated
  `CADisplayLink` aligned to WindowServer's composition deadline (with adaptive recent CPU+GPU
  work lead time and `CAMetalLayer.displaySyncEnabled = NO` while pacing is active), disabling
  AppKit mouse coalescing (`+[NSEvent setMouseCoalescingEnabled:NO]`), and dropping redundant
  `invalidateCursorRectsForView:` rebuilds on cursor changes.
- Reduced D3D11 and rounded-clip GPU fill cost across apps:
  - Bypassed the rounded-clip SDF shader (`LoopUIClipCoverage`) for quads, glyphs, materials, and
    paths that do not overlap a rounded clip corner, and split large sharp fills across rounded
    clip corner bands so their interior skips clip evaluation.
  - Added D3D11 opaque (`BlendEnable = FALSE` + minimal pixel shader) and single-source alpha
    fast paths for large opaque sharp quads and non-glyph batches, reserving dual-source
    `INV_SRC1_COLOR` blending for batches with ClearType glyphs.
- Optimized Flexbox layout throughput (1.5–2.9× faster on large trees) by skipping `MeasureCache`
  allocation for trivial leaves with a `MeasureLeaf` fast path, using axis-indexed `AxisOffer`
  requests (shrinking `MeasureCache`), merging pre-passes into `PrepareSubtree`, positioning
  children in a single pass during `MeasureChildren`/`MeasureAbsoluteChildren`, unifying the CSS
  §9.7 `ResolveFlexLine` solver, replacing global pass state with an explicit `PassState&`, and
  fast-pathing plain non-scrolling nodes in `ArrangeNode`.
- Simplified core UI (`loopui/ui/ui.cpp`, −989 net LOC) and shrank `UI::Element` (496 B → 488 B) by
  moving suspended keyboard nav-root focus onto `UI::Internal::Context`, outlining cold pointer and
  keyboard event paths out of `ResultFromElement`, unifying tab-order and paint-child traversals,
  and replacing the global `g_CapturingDefaults` flag with a local `CaptureCtx`.
- Gave opened `UI::Accordion` content default top padding (`Theme::Spacing::M`) below the header
  while preserving explicit `Content()` padding overrides.

### Fixed

- Fixed 2-VBlank `WM_SIZE` resize stalls on Windows by waiting for the next presentation buffer
  (`Renderer::WaitForTarget`) before sampling the clock and window metrics in `WindowHost`, so
  resizes arriving during a buffer wait are rendered on the immediately following frame instead of
  after a stale-size frame.
- Fixed a scratch-arena lifetime bug where inner `SArenaScope` guards in `MeasureChildren` /
  `ResolveFlexLine` could reclaim `MeasureCache::Extra` slots allocated during nested
  `MeasureElement` calls.
- Fixed CSS Flexbox conformance issues in `loopui/ui/layout.cpp`: added CSS §9.7
  freeze-and-redistribute resolution for `flex-grow` with `min`/`max` bounds, guarded percentage
  resolution against `SizeUnbounded` in indefinite containers, added explicit tight-constraint
  flags so `0px` parents do not clobber explicit pixel sizes on absolute children, and enforced
  CSS single-line (`nowrap`) cross-axis stretch and `align-content` rules.

## [0.3.6] - 2026-12-02

### Added

- `UI::ListView::Model::UniformRowHeight` for virtualized uniform-height lists without per-row
  `RowInfo` arrays or Fenwick-tree indexing (also adopted by `ComboBox`).
- `UI::MakeElement(prefix, key, ...)` and `UI::BeginContainer(prefix, key, ...)` numeric keyed ID
  overloads that hash directly without per-frame string formatting.

### Changed

- Improved UI, text, and collection throughput and memory footprint:
  - Shrank `UI::Element` (544 B → 496 B) via 8-byte `u64` focus/floating IDs in `ElementState` and
    8-byte `ScrollOffset` scroll transforms, skipped `SPool` allocation for empty
    `ElementResult::Data`, and used stack-first dynamic `FlexLine` growth in `BuildFlexLines`.
  - Eliminated full `ElementPool` scans in `Cleanup()` on steady-state frames via `ActiveNavRoots`
    and `BuiltThisFrame`, and skipped `InternString` lookups for existing elements.
  - Added font-family interning and a cross-frame `LabelRun` cache on `TextResult::Data`, made
    `TextCore` cluster/boundary/range-tree indexing lazy for whole-run labels, added O(1)
    steady-state `TrimRuns`, lowered the text layout arena reserve floor from 64 MiB to 1 MiB,
    batched undo-history eviction, and skipped redundant `TextEditor` layout resolution when no
    edit occurred.
  - Simplified `VirtualizationCore` to O(N) `Resize`/`SetExtent`/`Rebuild`, slimmed `ButtonAffix`,
    removed shadowed `CheckboxButtonOptions::_Label`, deduplicated checkbox drawing and filter-bar
    wiring, and skipped idle `Tabs` drag work.
- `UI::CommandPalette::BeginBuild` now returns `bool` (matching `Modal`, `Sheet`, and `Popover`)
  and skips building its filter input and list when closed.
- Improved macOS performance and memory footprint:
  - Eliminated per-frame `dispatch_sync` / SkyLight IPC in `Windowing::IsMaximized` by caching
    zoom state from `NSWindowDelegate` callbacks, primed `Input::GetDoubleClickTimeMs()` on the
    main thread at init, made `RefreshAppearance` and `ShowAndFocus` async, and reduced
    `SetAppBarDragAreas` to a single lock.
  - Replaced the O(N²) `CTLineGetOffsetForStringIndex` caret loop in `metal_text.mm` with a
    single-pass O(N) `CTRun` traversal for LTR text, skipped redundant span/composed-range/font
    metric work, cached scaled physical `CTFontRef`s and reusable grayscale/color
    `CGBitmapContext` scratch buffers, and rendered SF Symbols in a single pass off the main
    thread.
  - Fast-pathed ASCII key casing in `macos_input.mm`, dispatched immediate (`delayMs == 0`)
    macOS tasks via `dispatch_group_async` instead of a GCD timer source, and set
    `CAMetalLayer.maximumDrawableCount = 2` (lowering input latency and Retina `IOSurface`
    memory).
- Reduced hover/input latency and per-frame UI overhead:
  - Made `ElementState` `HotT`/`ActiveT`/`FocusT` animation requests demand-driven via `Sample*T()`
    and `EngagedT()`, and raised `kSettleThreshold` from `0.001` to `0.01`, avoiding wasted
    animation frames on elements that suppress default interaction overlays.
  - Lazily created and gated D3D11 GPU timestamp queries on `Perf::IsEnabled()` or debug overlay
    visibility (`Renderer::SetGpuTimingEnabled`), seeded wake-from-idle `DeltaUs` to a single
    nominal frame instead of zero, and deferred `IsHoverInputAllowed` and
    `ResolveParentKeyboardNavRoot` in `ResultFromElement`.

### Fixed

- Closed `CommandPalette` instances no longer build their hidden subtree, steal active keyboard
  focus, or trigger per-frame layout work.
- Eliminated macOS window resize stretching and wobble by pinning `LoopUIMetalView` /
  `CAMetalLayer` to top-left placement/gravity with implicit actions disabled, syncing
  `layer.backgroundColor` to the clear color, wiring `MetricsGeneration` / `NotifyFramePresented`,
  dropping stale-size drawables during live resize, and presenting matching-size drawables
  atomically with `presentsWithTransaction` inside AppKit's resize `CATransaction`.

## [0.3.5] - 2026-12-01

### Changed

- Reduced startup time to first frame (~276 ms → ~175 ms on Windows) by fixing a Win32 hidden-window
  `WM_SIZE` resize-sync stall, deferring OLE drag-drop/IME/working-set setup and log file opening
  until after the first frame is shown, lazily initializing HTTP sessions, frosted-material noise
  textures, and secondary D3D11 presentation buffers, and delay-loading non-startup Windows DLLs.
- Improved flex layout throughput (~3x faster on nested scrollable layouts) by tracking per-axis
  `SizeSensitive` and `Shrinkable` masks in `LayoutMeasure`, fixing `MeasureText`'s `MinContent`
  height clamping, compacting `MeasureCache` to one inline entry with lazy overflow slots, skipping
  redundant settle/re-measure passes, using stack `FlexLine` storage for non-wrapping containers,
  and gating absolute-child scans with `HasAbsoluteChild`.
- Included `GridCore`, `FlyoutCore`, and `TypeAhead` in `loopui docs api`, and clarified nested
  flyout and `--wait` documentation.

## [0.3.4] - 2026-11-30

### Added

- `loopui reload` command (also usable in `run` scripts and `.test` files) to cycle
  `App::Shutdown` → `App::Initialize` in place with the same data directory, performing a full
  module unload/reload (`moduleReloaded: true`) in hot-reload builds so apps can regression-test
  reload safety and persistence.
- `loopui docs [topic [query]] --raw` to print plain Markdown/topic names without JSON escaping,
  filter `##` and `###` sections with exact-title priority, and generate the `api` reference
  (including all built-in `Icons::Id` values) on demand from `loopui/` public headers (replacing
  the hand-maintained `docs/components.md` and duplicate API signature tables), plus
  `loopui query --diagnostics` to return only elements with layout diagnostics.
- Hot-reload guardrails: hot reload now fails loudly if an app-created arena (`SArena`, `SArray`,
  `SString`, etc.) or a queued `Runtime::EventQueue::Call` pointing into the unloading module
  remains alive after `App::Shutdown()`, and registers unloaded module address ranges with crash
  reporting so faults from stray background threads or callbacks are explicitly diagnosed.

### Fixed

- Win32: eliminated window resize flicker and corner jumpiness during interactive resizing.
- `Icons::RegisterCatalog` is now scoped per `Runtime::Context` instead of a process-wide global,
  eliminating dangling `CatalogResolveFn` / font-family pointers on hot-reload unload and spurious
  duplicate-registration warnings on reload.
- `DestroyContext` now drains `Tasks` and `Http` before calling `App::Shutdown()`, and
  `Http::Internal::ReleaseQueue` waits for in-flight `ParseCallback`s to return on Windows and
  macOS, preventing use-after-free and unloaded-module crashes when `App::Shutdown()` releases
  app-owned arenas or hot reload unloads `<App>_module`.
- `Offscreen::DestroyApp` now clears stale queued events across reloads, and `DestroyContext`
  automatically releases `Image::Handle`s owned by the context so un-released images do not leak
  across hot reloads.
- Non-visual marker elements that explicitly request `SizePixels(0)` (such as `UI::Tooltip`,
  closed `Popover`/`DropdownMenu`, and `CommandPalette` anchors) no longer emit false-positive
  `zeroSize` layout diagnostics.

## [0.3.3] - 2026-11-29

### Fixed

- Hot reload property forwarding in external `find_package(LoopUI)` SDK apps: `loopui_add_app`
  now stores its tracked property lists globally so `target_include_directories`,
  `target_compile_definitions`, `target_link_libraries`, `target_sources`, and other settings
  forward to `<App>_module` without stripping the host executable's baseline libraries or sources.
- Hot reload `LINK_OPTIONS` forwarding now keeps image/debug flags such as `/PDBALTPATH:%_PDB%`
  on both `<App>` and `<App>_module` instead of moving them exclusively to the module.

## [0.3.1] - 2026-11-29

### Fixed

- Hot reload CMake ergonomics: `loopui_add_app` now automatically forwards `target_link_libraries`,
  `target_include_directories`, `target_compile_definitions`, `target_compile_options`,
  `target_compile_features`, `target_link_directories`, `target_link_options`,
  `target_precompile_headers`, `target_sources`, `add_dependencies`, and language standard
  properties added to `<App>` onto `<App>_module`, while keeping Windows `.rc` files (and macOS
  `MACOSX_PACKAGE_LOCATION` files) attached to the host executable/bundle. Non-trivial apps no
  longer need manual `LOOPUI_HOT_MODULE` wiring for native libs, defines, include paths, or
  `VERSIONINFO` resources.

### Added

- Hot reload documentation covering `loopui dev` / `--restart`, `loopui build --no-hot-reload`,
  `App::Shutdown` reload lifecycle rules, and CMake target/resource behavior in
  [docs/harness.md](docs/harness.md#hot-reload),
  [docs/writing-an-app.md](docs/writing-an-app.md#hot-reload), and
  [docs/building.md](docs/building.md).

## [0.3.0] - 2026-11-29

### Added

- **Debug app hot reload and fast `loopui dev` rebuilds:** `LOOPUI_HOT_RELOAD` (`-HotReload` /
  `--hot-reload`) builds `LoopUI` as a shared library in Debug and splits `HARNESS` apps into a
  thin host and reloadable `<App>_module` library; Release builds stay static with full LTO.
  `loopui dev` invokes `ninja` directly and hot-reloads running apps automatically (enabled by
  default for `loopui.json` SDK apps), with `loopui dev --restart` to force a full rebuild and
  fresh process and `loopui build --no-hot-reload` for a static Debug build.
- Native `loopui_check` build checker combining layering (`LOOPUI001`) and convention/slop checks
  (`LOOPUI010`–`LOOPUI041`) with `--since` incremental scanning.
- Drops from other apps: a `Droppable` element takes files, virtual files, links, text, HTML and
  images dragged in from a file manager or a browser, on Windows (OLE) and macOS. Pass an
  `Input::DropKind` mask to `.Droppable(...)` to take only some kinds. While a drag is over the
  window, `UI::GetDropState` describes it and `ElementResult::DropHovering` marks the element that
  would take it; `Dropped` and `UI::GetDropPayload` give what landed. `loopui drop` drags them in
  under the harness, with `--hold` to check the highlight. See
  [Dropping from other apps](docs/input.md#dropping-from-other-apps).
- `UI::Toast::Options::WindowMargins` sets how far the toast stack keeps from the window's edges,
  and `UI::Toast::BeginBuild` / `BeginItem` / `EndItem` / `EndBuild` (with flow builders on
  `Toast::Options`) let apps compose custom toast card content while keeping stacking, timers,
  pause-on-hover/focus and enter/exit animations.
- `Http::Method::Put`, `Patch`, and `Delete` (all accepting a request body) and an optional
  `UserData` pointer on `Http::Request` echoed back on `Http::Response`.

### Fixed

- Rounded clips under a scale (such as `VisualTransform`) now keep their exact subpixel bounds for
  corner rounding instead of widening to whole pixels, so small radii no longer flatten out.
- Unsnapped path strokes now inset the opaque core by half the 1 px AA fringe so rendered stroke
  width matches nominal width instead of expanding by ~1 px, and scale peak alpha for sub-1 px
  hairlines. Angled segments of pixel-grid-aligned strokes (`AlignStrokeToPixelGrid`) now ramp to
  a full 1 px fringe while keeping axis-aligned segments crisp.

## [0.2.0] - 2026-11-28

### Added

- **SDK distribution model:** Standalone prebuilt `loopui` CLI archives (`loopui-cli-<os>-<arch>.zip`),
  versioned source SDK archives (`LoopUI-<ver>-src.tar.gz` verified by `SHA256SUMS.txt`), and
  one-line installers (`tools/install.ps1`, `tools/install.sh`).
- New CLI commands: `loopui build`, `loopui sdk [list|install|remove|path]`, `loopui docs [topic]`,
  and `loopui doctor`.
- Dedicated `loopui.json` project manifest: `loopui dev`, `loopui test`, `loopui start` and
  `loopui build` discover the project from the working directory, isolate sessions per project root,
  and auto-install the pinned SDK under `LOOPUI_HOME`.

### Changed

- Slimmed down `templates/app` to `loopui.json`, a minimal `CMakeLists.txt`, `src/`, `tests/`,
  `AGENTS.md` and CI — removing the `extern/loopui` git submodule, `CMakePresets.json`, copied
  `tools/build.*` wrappers and the `stable` branch.
- `loopui new` and `loopui upgrade` now pin and upgrade SDK releases in `loopui.json` instead of
  managing git submodules.

### Fixed

- `loopui version` now reports `LoopUI_VERSION` from `CMakeLists.txt` instead of an empty string.
- `tools/build.sh` now supports `--target`, `--keep-going`, and `--cli`, matching `tools/build.ps1`.

## [0.1.0] - 2026-11-27

The first release.

### Added

- The framework: Direct3D 11 / DirectWrite and Metal / Core Text renderers, arena memory, an
  immediate-mode toolkit with flexbox layout, and its components, themes and motion.
- Services: async HTTP, background tasks, JSON, files, settings and logging.
- The `loopui` CLI, which builds, drives and tests apps, and `loopui new`, which makes one from
  the app template.
- Versions: `project(LoopUI VERSION ...)`, `loopui version`, and `loopui upgrade`, which moves an
  app's `extern/loopui` to a release.
- `loopui prefer` and `start`/`dev`/test-line `--theme` and `--scale` options vary the system theme,
  display scale and reduced motion an app sees under the harness.
- `loopui key --action <id>` presses the chord an action is bound to on the running platform, so
  a test of editing shortcuts that differ between Windows and macOS runs on both.
- Release builds leave the harness out of `HARNESS` apps, so they ship without it.
  `tools/build -ReleaseHarness` (CMake option `LOOPUI_RELEASE_HARNESS`) puts it in, so agents can
  drive Release, and `loopui_add_harness_test` registers an app's `loopui test` with CTest for
  the configurations that have the harness. The CLI reports `harness_disabled` for an app without it.
- Under the harness, delayed and periodic tasks and the local clock (`Time::GetLocalDateTime`,
  `UI::Today`) follow frame time: `loopui clock` and `--clock` set the date, and `wait` skips
  idle time to the next delayed task.
- A failed build's `build_failed` lists `compilerErrors`, and a build's `compilerWarnings` are
  objects: `file`, `line`, `column`, `message`, and the warning's `flag` or the tool's `code`,
  with the compiler's `notes`, for clang, MSVC, GCC, the linkers and CMake.
- The app template's CI checks out LoopUI as a public submodule, and its Dependabot configuration
  proposes each new LoopUI release.
- `UI::Settings::SetTypography` replaces every theme's UI font family and base font size, and
  saves them with the other appearance settings.
- `Image::LoadOptions::DiscardPixels` frees CPU pixels passed to `LoadFromPixels` after GPU upload.
  On device loss, those images become `Image::Status::Lost` (`Image::Error::PixelsDiscarded`) and
  increment `Image::LostCount()`.

### Fixed

- Drawing a released image handle no longer evicts the GPU texture of a newer image reusing its
  slot.
- Text and glyphs on an app-chosen fill pick black or white by contrast ratio, so text on mid-bright
  fills such as orange or green stays readable.
- A custom accent's focus ring keeps 3:1 against the window background.
- A `config.json` that starts with a byte-order mark loads instead of being set aside, and one that
  can't be read is left alone rather than set aside or overwritten.
- JSON parsing no longer reserves room in every array and object, which let a small document of
  empty ones take hundreds of times its size in memory.
- A saved shortcut can no longer stop an app from starting: an action added in an update whose
  default the user had given to another action starts without that default, instead of failing
  `RegisterAction`.
- A binding to an uppercase letter, which never fired, is rejected.
- Presses of an app shortcut that arrive in the same frame each fire, instead of merging into one.
- A TreeView that stops passing columns no longer reads the earlier frame's column state, which
  crashed or wrote through a stale pointer.
- Quitting with an HTTP request in flight no longer crashes as the process exits: shutdown cancels
  every request and waits until the platform can no longer call back before freeing what HTTP holds.
- A wrapped text editor's paragraph list no longer counts against the memory it keeps for rewrapping;
  above about 100,000 lines it used all of it, so every width change reshaped the whole document.
- An open ComboBox whose trigger stops being built closes, instead of using the trigger and label
  from the frame that last built it.
- Lists, selections and expanded trees no longer stop the process past a few million rows, and a
  table or tree with columns gives its column sizes back when released.
- A list, tree, table or accordion state can be built again after `ReleaseState`.
- Laying out a large document no longer gives every paragraph a 64 MB reservation at once, which
  for a few hundred thousand lines exhausted the address space; one paragraph's analysis is held
  at a time. A single paragraph, or a text layout, is no longer limited to 64 MB.
- A text field's state built again after `ReleaseState` keeps its configuration, so an editable
  field stays editable.
- A few thousand truncated short labels no longer reshape every frame: their ellipses and the
  label cache's own index were counted as garbage, so the cache cleared itself each frame.
- Keys that arrive faster than frames are applied in order instead of being dropped: three arrow
  presses in one frame move the caret three times, and typing, Backspace and typing again in one
  frame deletes the right character.
- Keypad Enter confirms and activates like Enter.
- Windows: keypad digits and `.` with NumLock on no longer also move the caret or delete, and with
  NumLock off the keypad's arrows, Home, End, Page Up/Down, Insert and Delete work as those keys.
- Windows: a press or drag no longer stays stuck when the system takes the mouse capture away.
- Windows: leaving the window with the pointer clears hover, so a button or tooltip doesn't stay
  highlighted until the pointer comes back.
- HTTP: a large response no longer crashes the app when a parse callback decodes and parses it, and
  on Windows a request too large to copy is rejected by `Start` instead of crashing it. Both
  platforms cap a request's URL, headers and body at 32 MB.
- HTTP on Windows: requests use the system proxy settings, and Windows credentials are offered only
  to intranet hosts instead of to any server that asks.
- HTTP: a failure is logged without the URL's query string or the response body, and an error
  status as info rather than as an error.
- HTTP: both platforms time a request out the same way, after 15 seconds without progress at any
  stage. macOS no longer fails a download that is still making progress after 30 seconds, and
  Windows gives resolving and connecting 15 seconds instead of 5.
- HTTP: `GetResponseHeader` returns every value of a header the server sent more than once, joined
  with `", "`, on Windows as on macOS; Windows returned only the first.
- Word navigation, word deletion and double-click selection in text fields and editors treat
  letters of every script as word characters, not only ASCII ones.
