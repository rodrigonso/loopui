# Coming from CSS

LoopUI lays out with flexbox and names its options after CSS, so what you know from the web
mostly carries over. This page maps CSS to LoopUI, then lists the few places it deliberately
differs.

Every element is a flex container. `UI::BeginContainer` is a `<div style="display: flex;
flex-direction: column">`, and its options are its style:

```cpp
// .card { display: flex; flex-direction: row; gap: 8px; padding: 12px 16px;
//         background-color: #1f1f23; border-radius: 8px; align-items: center; }
UI::BeginContainer(S("card"), UI::ElementOptions{}
    .Row()
    .Gap(8)
    .Padding(UI::Padding(12, 16))
    .BackgroundColor(Color(0x1F1F23))
    .BorderRadius(UI::BorderRadius(8))
    .AlignItems(UI::AlignItems::Center));
UI::Text(S("title"), title);
UI::EndContainer();
```

## How layout behaves

These follow CSS flexbox:

- **Sizes are `auto` by default** on both axes: an element is the size of its content. Sizes are
  border-box, as with `box-sizing: border-box`.
- **Children stretch across the line** (`align-items: stretch`): a column's children take its
  width, and a row's children take the row's height. Stretch only reaches a child whose size on
  that axis is `auto`, and stops at its max size. A row is as tall as its tallest child.
- **Items shrink when their line is too short.** An `auto`-sized item shrinks no further than its
  min-content size, its longest word for text, unless its `overflow` is not visible or it sets an
  explicit `.MinWidth(...)` / `.MinHeight(...)` (such as `.MinHeight(UI::SizePixels(0))`, matching
  CSS `min-height: 0`). Space an item at its limit cannot give is shared among the rest. For a
  flexible pane that fills remaining space without pushing siblings off-screen, use
  `.Height(UI::SizeFill())` (`flex: 1`) or add `.MinHeight(UI::SizePixels(0))` /
  `.Overflow(UI::Overflow::Hidden)`.
- **Text style is inherited**: `.FontColor`, `.FontSize`, `.FontFamily`, `.Bold`, `.Italic`,
  `.TextAlign` and `.TextWrap` on a container reach the `UI::Text` inside it. A nearer container
  wins, and a text's own options override both. `UI::Icon` inherits size and colour, not the
  text family: the glyph or catalog supplies its own.
- **Text wraps** between words, as with `white-space: normal`. A word longer than its line
  overflows it rather than being cut, as with `overflow-wrap: normal`; text editors break it, as
  a `<textarea>` does.
- **Absolute elements are placed against the padding box** of their parent. Insets on both sides
  of an `auto` axis stretch the element between them, so `.Inset(UI::Inset(0))` covers the parent.
  With one inset, an `auto` axis fits its content into the room the inset leaves, wrapping text
  there. A size in pixels is kept, even past the parent's edge. Negative insets place it outside.

## Mapping

| CSS | LoopUI |
|---|---|
| `flex-direction: column` | The default, or `.Column()` |
| `flex-direction: row` | `.Row()` |
| `flex-direction: row-reverse` | `.Row().Reverse()` |
| `flex-wrap: wrap` | `.FlexWrap()` |
| `gap: 8px` | `.Gap(8)` |
| `gap: 8px 4px`, `row-gap`, `column-gap` | `.Gap(8, 4)`, `.RowGap(8)`, `.ColumnGap(4)` |
| `justify-content: space-between` | `.JustifyContent(UI::JustifyContent::SpaceBetween)` |
| `align-items`, `align-self`, `align-content` | `.AlignItems(...)`, `.AlignSelf(...)`, `.AlignContent(...)`: `Start`, `End`, `Center`, `Stretch`, `Baseline` and the space values. `flex-start` is `Start`. |
| `flex-grow: 1`, `flex-shrink: 0` | `.FlexGrow(1)`, `.FlexShrink(0)` |
| `flex: 1` | `.Width(UI::SizeFill())` in a row, `.Height(UI::SizeFill())` in a column |
| `width: auto` | `UI::SizeFit()`, the default |
| `width: 120px`, `width: 50%` | `UI::SizePixels(120)`, `UI::SizePercent(50)` |
| `width: 100%` across a column | Nothing: children already stretch. `UI::SizeFill()` also does it. |
| `min-width`, `max-width`, ... | `.MinWidth(...)`, `.MaxWidth(...)`, ... |
| `padding: 8px`, `8px 16px`, `8px 16px 4px`, `1px 2px 3px 4px` | `UI::Padding(8)`, `(8, 16)`, `(8, 16, 4)`, `(1, 2, 3, 4)`: CSS's orders. The same for `Margin`, `Border` and `Inset`. |
| `margin: 0 auto` | `.Margin(UI::Margin(0, UI::MarginAuto))` |
| `border: 1px solid` | `.Border(UI::Border(1)).BorderColor(c)` |
| `border-radius: 8px`, four corners | `.BorderRadius(UI::BorderRadius(8))`, `(tl, tr, br, bl)` |
| `position: absolute; inset: 0` | `.Position(UI::Position::Absolute).Inset(UI::Inset(0))` |
| `top: 4px; right: 4px` | `.Inset(UI::Inset(4, 4, UI::InsetAuto, UI::InsetAuto))` |
| `overflow: hidden / auto / scroll` | `.Overflow(UI::Overflow::Hidden)`, `Auto`, `Scroll` |
| `overflow: clip` | `.ClipChildren()` |
| `overscroll-behavior: contain` | [`.ScrollChaining(false)`](ui.md#scrolling-from-code) on a scrolling container; content that fits still lets the parent scroll. |
| `background-color`, `opacity`, `box-shadow` | `.BackgroundColor(c)`, `.Opacity(0.5f)`, `.BoxShadow()` |
| `linear-gradient(90deg, a, b)` | `Renderer::FillGradient(rect, { a, b, 0.0f })` from a `.RenderBackground(...)` callback |
| `#336699`, `#33669980` | `Color(0x336699)` or `Color::Rgb(0x336699)`, `Color::Rgba(0x33669980)`: alpha last |
| `rgba(51, 102, 153, 0.5)` | `Color(51, 102, 153, 128)` |
| `color`, `font-size`, `font-family` | `.FontColor(c)`, `.FontSize(n)`, `.FontFamily(f)` on a text, a component, or a container. [Font families](styling.md#font-families) support comma-separated fallback chains and generic tokens `system-ui`, `sans-serif`, `serif`, `monospace`, `emoji`. |
| `font-weight: 100`–`900` / `bold`, `font-style: italic` | `.FontWeight(Renderer::FontWeight::SemiBold)` / `.FontWeight(600)`, `.Bold()`, `.Italic()` |
| `line-height: 1.5` / `24px` | `.LineHeight(1.5f)` / `.LineHeightPixels(24.0f)` (inheritable, also on `TextEditor`) |
| `letter-spacing: 1px` | `.LetterSpacing(1.0f)` (inheritable, also on `RichText::Span`) |
| `font-variant-numeric: tabular-nums` / OpenType features | `.TabularNums()`, `.OldstyleNums()`, `.SmallCaps()`, `.Ligatures(false)`, `.DiscretionaryLigatures()`, `.SlashedZero()`, `.FontFeatures(...)` |
| `text-decoration: underline wavy` / `dashed` | `.Underline()`, `.DoubleUnderline()`, `.WavyUnderline()`, `.DashedUnderline()`, `.Strikethrough()` |
| `text-decoration-color`, `text-decoration-thickness` | `.DecorationColor(c)`, `.DecorationThickness(px)` (also on `RichText::Span`, `TextHighlight`, `Renderer::TextSpan`) |
| `tab-size: 4` | `.TabWidth(4)` (1–16 spaces, inheritable) |
| `user-select: text` | `.Selectable()` on `UI::Text` and `UI::RichText` |
| `text-align: center` | `.TextAlign(Renderer::TextAlign::Center)` |
| `white-space: nowrap` | `.TextWrap(UI::TextWrap::NoWrap)` |
| `text-overflow: ellipsis` | `.TextOverflow(Renderer::TextOverflow::Ellipsis)` |
| `-webkit-line-clamp: 2` | `.MaxLines(2).TextOverflow(Renderer::TextOverflow::Ellipsis)` |
| `px` | A plain number: logical pixels |
| `rem` | `UI::Sp(n)`: `n` design pixels, scaled with the user's UI size |
| `em` font sizes | `UI::Em(1.5f)`: a multiple of the theme's font size |
| `z-index` | Tree order paints; `.Layer(UI::Layer::Overlay)` and the other layers lift a whole subtree |
| `:hover`, `:active`, `:focus-visible` | Drawn by controls themselves; read `result.Hovering()`, `result.Activated()` |
| `key` in React | The element id; `UI::KeyedID(S("row"), item.Id)` in loops |

The harness reports the same names: `query --fields layout` shows `flexDirection`, `rowGap`,
`columnGap`, `flexWrap`, `inset`, and `style` shows `backgroundColor`, `borderRadius` and
`boxShadow`. Edges print as `[top, right, bottom, left]`, and colours as `#rrggbbaa`.

## Where LoopUI differs

- **Every element is a containing block**, as if each had `position: relative`. An absolute
  element is placed against its own parent, never a further ancestor.
- **Margins are never negative.** To overlap, place an element absolutely; insets can be negative.
- **A component's own text does not inherit**: a container's colour or font reaches your
  `UI::Text` and text built in a card or a grid, but not a button's label or a
  field's text, which keep their styling as a browser's form controls do. Style a component
  with its own options. Underline and strikethrough, like `text-decoration`, are not inherited.
- **An element with a size in pixels keeps it** when its line is too short, as if its
  `min-width` were that size, unless its overflow is not visible.
- **A component's label stays on one line**, as `white-space: nowrap` on a button does, unless
  its options say `.TextWrap(UI::TextWrap::Wrap)`. Plain `UI::Text` wraps.
- **Text that ends in an ellipsis shrinks below its content** without `min-width: 0`.
- **There is no stylesheet.** Each element takes its style from its options when it is built, every
  frame. Shared looks are functions that return options, and colours come from the theme
  (`UI::Theme::GetColor`).
- **Scrollbars overlay the content** and take no space, as `scrollbar-gutter` never needs to
  reserve any. As in CSS, the bar sits just inside the border, over the padding, which doesn't
  move it.
- **Gradient angles start from the left.** `GradientStyle::AngleDegrees` of 0 runs left to right
  and 90 top to bottom, where CSS's `90deg` runs left to right and `180deg` top to bottom. As in
  CSS, the angle is in pixels and the gradient line is long enough for the far corners to take
  the end colours, so 45 on a wide box is a true 45 degrees, not its diagonal.
