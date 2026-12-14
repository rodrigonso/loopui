# Styling and design language

The rules, tokens and APIs LoopUI's components follow. Public tokens live in `loopui/ui/theme.h`
(colours, radii, elevation) and `loopui/ui/animations.h` (`UI::Motion`), both included via
`loopui/loopui.h`; framework-only component metrics and chrome helpers live in internal component
headers. `loopui gallery` (`harness/cli/gallery`) and the `tests/controls` test app show every component in every state, theme, accent and size.

## Design rules

1. **One accent.** Accent marks selection, keyboard focus, progress and at most one `Primary`
   action per view — never decoration.
2. **Status colours mean status.** `Success`, `Warning`, `Danger` and `Info` pair with a label or
   icon. `Danger` also fills destructive actions.
3. **Roles, not literal colours.** Ask for `ColorToken` roles or `Chrome` helpers so every theme
   and accent applies automatically.
4. **Clear edge hierarchy.** Quiet panels, cards, menus, and dividers share `BorderSubtle`.
   Interactive controls and inputs (including filled `Primary` and `Danger` buttons) use `Border`,
   shifting to `BorderHover` on hover and `BorderFocus` when an editable field is active. Raised and
   control surfaces catch subtle light with `BorderHighlight`. Opaque emphasized fills (`Primary`,
   `Danger`, status, or custom-coloured controls) adapt their border, top specular highlight, and
   `Hover`/`Pressed` overlays to their fill luminance so edges and state changes stay visible in
   every theme and accent.
5. **Shadows match layer depth.** Panels rest on their edge (`None`), filled controls carry a
   subtle lift (`Control`), elevated/dragged items cast `Raised`, and flyouts, menus, and dialogs
   cast `Floating` dual-layer (`Key` + `Ambient`) shadows on `SurfaceRaised`.
6. **Dialogs dim the window.** Modals draw `Scrim` behind them (`Modal::Options::Scrim(false)`
   opts out, as `CommandPalette` does).
7. **Focus rings are for keyboard focus only.** Hover and press are translucent overlays (`Hover`,
   `Pressed`); over a selected item, hover is half strength.
8. **Disabled is `Theme::DisabledOpacity` (0.45)** with the arrow cursor.
9. **Nothing shifts on state or variant change.** Borderless variants (`Ghost` buttons, `Bare`
   fields) reserve the border width.
10. **Shared control height.** Buttons, fields, pickers, segmented controls, tabs and collection
    rows share `ComputeControlHeight(size)` (`24`/`28`/`32` design px), so controls align cleanly.
11. **Motion uses `UI::Motion` tokens** and lands immediately under reduced motion. Only loading
    indicators loop, and they hold still under reduced motion.
12. **Windows are opaque.** Frost is opt-in (`UI::Settings::SetFrostedLayersEnabled(true)`) and applies
    only to floating surfaces marked `Frost()`.

## Colour roles & accents

Translucent roles are white (dark) or black (light) at the alpha shown unless noted otherwise.

| Role | Dark | Light | Use |
|---|---|---|---|
| `Background` | `#0e0e11` | `#f6f6f8` | Window clear colour |
| `SurfaceSunken` | `#131318` | black α11 | Recessed wells, segmented tracks, drop zones |
| `Surface` | `#15151a` | `#ffffff` | Panels, cards, lists, app bar |
| `SurfaceSubtle` | white α14 | black α9 | Quiet fills: filled cards, neutral badges, alternating rows |
| `SurfaceControl` | white α20 | `#ffffff` | Resting interactive controls: buttons, fields, pickers, active segments |
| `SurfaceRaised` | `#1c1c23` | `#ffffff` | Flyouts, menus, dialogs, elevated cards |
| `Text` / `TextSecondary` / `TextMuted` | `#f3f3f6` / `#9a9aa6` / `#6b6b78` | `#141417` / `#52525c` / `#767684` | Body / labels / placeholders |
| `BorderSubtle` / `Border` / `BorderHover` | white α14 / α7 / α16 | black α14 / α7 / α18 | Quiet panels & dividers / resting controls / hovered controls |
| `BorderFocus` / `BorderStrong` / `BorderHighlight` | accent (≥3:1) / white α72 / white α10 | accent (≥3:1) / black α84 / white α48 | Active field edge / strong opt-in / subtle top specular highlight |
| `Accent`, `AccentSubtle`, `AccentForeground` | per accent | per accent | Accent fill, tint, and 4.5:1 foreground |
| `Success` / `Warning` / `Danger` / `Info` | `#349e72` / `#c78c32` / `#b5333c` / `#4f81bd` | `#267352` / `#9e6216` / `#b52d36` / `#3664a8` | Status roles |
| `SuccessSubtle` / `WarningSubtle` / `DangerSubtle` / `InfoSubtle` | status α30 (Danger α34) | status α22 | Soft tinted status fills (alerts, badges, status surfaces) |
| `Hover` / `Pressed` / `Selection` | white α13 / α22 / α24 | black α9 / α16 / α16 | Interactive overlays and selection |
| `FocusRing` | accent (≥3:1 vs `Background`) | accent (≥3:1 vs `Background`) | Keyboard focus ring |
| `Scrim` | black α112 | black α56 | Modal backdrop |
| `ControlTrack` / `ControlThumb` | white α36 / `#e4e4e8` | black α42 / `#ffffff` | Off-state switch track, indicator outlines (checkbox, radio, slider thumb), and thumb fill |

**Accents (`UI::Settings::SetAccent`):** `Neutral` (default), `Blue`, `Indigo`, `Violet`, `Green`,
`Amber`, `Orange`, `Coral`, `Rose` — each tuned per theme for 4.5:1 contrast.
`UI::Settings::SetCustomAccent(color)` accepts any `#RRGGBB` colour, derives `AccentSubtle` and
`AccentForeground` by contrast, and shifts `FocusRing` toward black/white to keep ≥3:1 against
`Background`.

## Size, spacing, type & shape

All design pixels are authored at 13 px base font and scale with the user's font size via
`UI::Sp(px)` and `UI::Em(mult)`:

| `ComponentSize` | Control height | Padding (h × v) | Gap |
|---|---|---|---|
| `Small` | 24 | 8 × 2 | 4 |
| `Medium` | 28 | 10 × 4 | 6 |
| `Large` | 32 | 14 × 6 | 8 |

- **Spacing (`Theme::Spacing`):** `XXS` 2, `XS` 4, `S` 6, `M` 8, `ML` 10, `L` 12, `XL` 16, `XXL` 24, `XXXL` 32.
- **Type (`Theme::Type`):** `Caption` 0.85, `Small` 0.92, `Compact` 0.92, `Body` 1.0, `Large` 1.15, `Title` 1.38. Monospace uses `Theme::MonoFontFamily()`.
- **Radii (design px, 0 when rounded corners are off):** `Control` 6 (rescaled per `ComponentSize` via `ControlCornerRadius`), `Panel` 10, `Surface` 12. Clipping elements mask children along their inner padding curve (`InnerClipRadii`).
- **Elevation (`BoxShadow` / `ElevationShadow`):** `None` (resting panels), `Control` (filled buttons, opaque fields, active segmented pills), `Raised` (elevated cards, dragging), `Floating` (flyouts, menus, dialogs) — each elevation carries `Key` + `Ambient` shadow layers.
- **Control floor:** Controls declare `Height(SizeFit())` and pin `MinHeight(ControlMinHeight(size, border))` instead of manually summing line-height + padding + border.

## Font families

Text, rich-text spans, themes and icons share `Font::Family`. Use `Font::SystemUI`,
`Font::Monospace`, `Font::Serif` or `Font::Emoji`, or create a handle for a name or fallback chain:

```cpp
static const Font::Family body = Font::FamilyOf(S("Inter, 'Segoe UI', sans-serif"));
UI::Text(S("title"), title, UI::TextOptions{}.FontFamily(body));
```

Font APIs take handles, not raw strings. Replace `.FontFamily(S("Inter"))` with
`.FontFamily(body)` using a handle created once as above. For a runtime choice, call
`Font::FamilyOf(name)` when the selection changes, not on every frame.
LoopUI stores each distinct request for the process lifetime and parses its comma-separated
names once, trimming whitespace and matching quotes. A handle identifies the exact
request, not the installed face, so registering a font later still takes effect.
Persist `family.Name()`, not the handle. `Font::Family{}` inherits the default;
`UI::Settings::SetTypography({}, 0)` restores the theme's family and size.

## Component chrome & icons

For exact `UI::Theme` and `Icons` C++ signatures, run `loopui docs api Theme --raw`
(or `Icons`), generated on demand from `loopui/` headers.

- For eased looks shared across hover and press (e.g. a revealed row icon), read
  `element->State.EngagedT()` rather than `max(HotT, ActiveT)`.
- Built-in themes use the reserved `system-ui` family token; `UI::Settings::SetTypography` overrides
  the UI family and base size across all themes and persists the choice.
- Semantic icons use `UI::IconId` (Segoe Fluent Icons on Windows, SF Symbols on macOS); custom icon
  catalogs register per context via `Icons::RegisterCatalog` and use `Icons::InCatalog`. Framework
  icon tables are generated from `tools/icons/icon_catalog.txt` via `pwsh -File tools/icons/gen_icon_catalog.ps1`.
- Inline text and icons share `Renderer::InlineMetrics` derived from the default UI face's strut,
  keeping mixed text/icon rows aligned without vertical jitter.

For a one-off glyph or image, pass it directly anywhere an `Icons::Icon` is accepted:

```cpp
UI::Icon(S("star"), Icons::Glyph{ Font::SystemUI, 0x2605 });
UI::Icon(S("logo"), Icons::Image{ logo });
```

Images use the icon's font size as their natural height and scale down proportionally to fit
smaller bounds, including checkbox indicators. They keep their original colours and use the
icon colour's alpha for opacity. The app owns the image handle and must keep it live.

## Semantic icon overrides

To change built-in icons across the app, including control chrome, register a resolver in
`App::Initialize` after loading your font. Return an empty symbol for the platform default.

```cpp
Icons::RegisterCatalog(Icons::SemanticCatalog, [](u32 value) -> Icons::Symbol {
    static const Font::Family icons = Font::FamilyOf(S("MyIcons"));
    switch ((Icons::Id)value)
    {
    case Icons::Id::ChevronDown: return Icons::Glyph{ icons, 0xE001 };
    case Icons::Id::Close: return Icons::Glyph{ icons, 0xE002 };
    default: return {};
    }
});
```

Semantic IDs are not codepoints, so this catalog accepts a resolver, not a font family.
Resolvers can also return `Icons::Image{ logo }` or a named system symbol such as
`Icons::Symbol(S("star.fill"))` on macOS. Only an empty `Symbol` asks for the platform
default. LoopUI does not retry if the returned symbol cannot be rendered.
`Icons::RegisterCatalog(Icons::SemanticCatalog, nullptr)` restores platform icons.

App catalogs (`Icons::FirstAppCatalog` onward) accept a resolver or a nonempty family.
With `Icons::RegisterCatalog(pack, family)`, `Icons::InCatalog(pack, value)` uses `value`
as a Unicode codepoint. An empty resolver result draws nothing in an app catalog.
Pass `nullptr` to clear the binding.

Register initial bindings in `App::Initialize`. To switch packs for the current frame,
register a different resolver in `App::Begin`. Changes made in `Build` or `End` take
effect on the next frame so measurement and drawing use the same binding. This includes
first registration: an app catalog first registered in `Build` is unavailable until
the next frame. Only a net change requests that frame.

Re-registering the same family or resolver is a no-op. Keep each resolver's mapping
stable and use persistent strings for named system symbols. Snapshots keep the original
semantic name or catalog reference even when a resolver changes the artwork.

## Themes

`UI::Settings` owns and persists theme, accent, motion, typography and frost choices (`SetThemeMode`,
`SetThemeId`, `SetAccent`, `SetCustomAccent`, `SetMotionPreference`, `SetTypography`,
`SetFrostedLayersEnabled`).

Apps can override `Dark`/`Light` or register additional themes in `App::Configure`:

```cpp
const UI::Theme::Definition& AppDarkTheme()
{
    static const UI::Theme::Definition theme = [] {
        UI::Theme::Definition result = UI::Theme::GetBuiltInDark();
        result.Colors[(u8)UI::Theme::ColorToken::Accent] = Color{0xe94560};
        return result;
    }();
    return theme;
}

void App::Configure(Host::Config& config)
{
    config.AppName = S("MyApp");
    config.Themes.DarkOverride = &AppDarkTheme();
}
```

- Start from `GetBuiltInDark()` or `GetBuiltInLight()`, set `Appearance`, a non-empty `Name`, and
  a non-zero `FontSize`. Keep theme IDs stable across releases (`System` is reserved).
- App themes keep their authored accent unless `Definition::FollowsAccent = true` (check
  `UI::Settings::IsAccentApplied()` when building an accent picker).

## Motion & frosted layers

- **`UI::Motion` durations (ms):** `Hover` 100, `State` 120, `Enter` 120, `Dialog` 140, `Exit`
  100, `Expand` 120. Floating layers enter from `Motion::EnterScale` (0.96).
- `UI::Settings::SetMotionPreference` chooses `System` (default), `Full`, or `Reduced`. Under
  reduced motion every transition, hover fade and smooth scroll lands immediately.
- Surfaces marked `Frost()` draw solid by default and switch to the theme's `FrostMaterial`
  (WinUI-style 30 DIP blur + luminosity/tint acrylic) when `UI::Settings::SetFrostedLayersEnabled(true)`
  is active.

## New-component checklist

Use the [component review checklist](composition.md#review-checklist) for both visual and API checks.
