# Coming from CSS

LoopUI lays out with flexbox and names its options after CSS. Every element is a flex container, and its
options are its style:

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

## Same as CSS

- Sizes are `auto` by default and border-box.
- Children stretch across the line when their size on that axis is `auto`.
- Items shrink when the line is too short, but not below their min-content size. For a pane that fills the
  remaining space and scrolls, use `UI::SizeFill()`, `.MinHeight(UI::SizePixels(0))` or an `overflow` other
  than visible.
- Text style is inherited by `UI::Text`: colour, size, family, weight, alignment and wrapping.
- Text wraps between words, and a long word overflows.
- Absolute elements are placed in the parent's padding box. Opposite insets stretch an `auto` axis.

## Different from CSS

- **Every element is a containing block.** An absolute element is placed against its own parent.
- **Margins are never negative.** Insets can be.
- **A component's own text doesn't inherit.** A container's colour reaches your `UI::Text`, but not a
  button's label. Style the component with its own options.
- **A component's label stays on one line** unless you set `.TextWrap(UI::TextWrap::Wrap)`.
- **An element with a pixel size doesn't shrink** unless its overflow isn't visible.
- **Text with an ellipsis shrinks** without `min-width: 0`.
- **There is no stylesheet.** Share a look with a function that returns options, and take colours from
  `UI::Theme::GetColor`.
- **Sizes are whole device pixels.** `1px` at 150% is 2 device pixels everywhere, and layout never leaves an
  element on a fraction of one.
- **Scrollbars overlay the content** and take no space.
- **Gradient angles start from the left:** 0 runs left to right, and 90 top to bottom.

## Mapping

| CSS | LoopUI |
|---|---|
| `flex-direction: row`, `row-reverse` | `.Row()`, `.Row().Reverse()`. Column is the default. |
| `flex-wrap: wrap` | `.FlexWrap()` |
| `gap: 8px 4px`, `row-gap`, `column-gap` | `.Gap(8, 4)`, `.RowGap(8)`, `.ColumnGap(4)` |
| `justify-content: space-between` | `.JustifyContent(UI::JustifyContent::SpaceBetween)` |
| `align-items`, `align-self`, `align-content` | `.AlignItems(...)`, `.AlignSelf(...)`, `.AlignContent(...)`. `flex-start` is `Start`. |
| `flex-grow: 1`, `flex-shrink: 0` | `.FlexGrow(1)`, `.FlexShrink(0)` |
| `flex: 1` | `.Width(UI::SizeFill())` in a row, `.Height(UI::SizeFill())` in a column |
| `width: auto`, `120px`, `50%` | `UI::SizeFit()`, `UI::SizePixels(120)`, `UI::SizePercent(50)` |
| `min-width`, `max-width` | `.MinWidth(...)`, `.MaxWidth(...)` |
| `padding`, `margin`, `border`, `inset` | `UI::Padding(1, 2, 3, 4)` and so on, with CSS's one- to four-value orders |
| `margin: 0 auto` | `.Margin(UI::Margin(0, UI::MarginAuto))` |
| `border: 1px solid` | `.Border(UI::Border(1)).BorderColor(c)` |
| `border-radius` | `.BorderRadius(UI::BorderRadius(8))` or `(tl, tr, br, bl)` |
| `position: absolute; inset: 0` | `.Position(UI::Position::Absolute).Inset(UI::Inset(0))` |
| `top: 4px; right: 4px` | `.Inset(UI::Inset(4, 4, UI::InsetAuto, UI::InsetAuto))` |
| `overflow: hidden`, `auto`, `scroll`, `clip` | `.Overflow(UI::Overflow::Hidden)`, `Auto`, `Scroll`; `.ClipChildren()` |
| `overscroll-behavior: contain` | [`.ScrollChaining(false)`](ui.md#scrolling-from-code) |
| `background-color`, `opacity`, `box-shadow` | `.BackgroundColor(c)`, `.Opacity(0.5f)`, `.BoxShadow()` |
| `linear-gradient(90deg, a, b)` | `Renderer::FillGradient(rect, { a, b, 0.0f })` in `.RenderBackground(...)` |
| `#336699`, `#33669980` | `Color(0x336699)`, `Color::Rgba(0x33669980)` |
| `rgba(51, 102, 153, 0.5)` | `Color(51, 102, 153, 128)` |
| `color`, `font-size`, `font-family` | `.FontColor(c)`, `.FontSize(n)`, [`.FontFamily(f)`](styling.md#font-families) |
| `font-weight`, `font-style` | `.FontWeight(600)`, `.Bold()`, `.Italic()` |
| `line-height: 1.5`, `24px` | `.LineHeight(1.5f)`, `.LineHeightPixels(24.0f)` |
| `letter-spacing`, `tab-size` | `.LetterSpacing(1.0f)`, `.TabWidth(4)` |
| `font-variant`, `font-feature-settings` | `.TabularNums()`, `.OldstyleNums()`, `.SmallCaps()`, `.SlashedZero()`, `.Ligatures(false)`, `.DiscretionaryLigatures()`, `.FontFeatures(...)` |
| `text-decoration` | `.Underline()`, `.DoubleUnderline()`, `.WavyUnderline()`, `.DashedUnderline()`, `.Strikethrough()`, `.DecorationColor(c)`, `.DecorationThickness(px)`. Not inherited. |
| `user-select: text` | `.Selectable()` |
| `text-align: center` | `.TextAlign(Renderer::TextAlign::Center)` |
| `white-space: nowrap` | `.TextWrap(UI::TextWrap::NoWrap)` |
| `text-overflow: ellipsis` | `.TextOverflow(Renderer::TextOverflow::Ellipsis)` |
| `-webkit-line-clamp: 2` | `.MaxLines(2).TextOverflow(Renderer::TextOverflow::Ellipsis)` |
| `px`, `rem`, `em` | A plain number, `UI::Sp(n)` (scales with the UI size), `UI::Em(1.5f)` |
| `z-index` | Tree order, or `.Layer(UI::Layer::Overlay)` to lift a subtree |
| `:hover`, `:active`, `:focus-visible` | Drawn by controls. Read `result.Hovering()` and `result.Activated()`. |
| `key` in React | `UI::KeyedID(S("row"), item.Id)` |

The harness uses the CSS names too: `query --fields layout,style` reports `flexDirection`, `rowGap`,
`backgroundColor` and so on. Edges are `[top, right, bottom, left]` and colours `#rrggbbaa`.
