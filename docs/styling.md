# Styling and design language

The rules, tokens and APIs LoopUI's components follow. Values live in `loopui/ui/theme.h`
(colours, radii, elevation), `loopui/ui/animations.h` (`UI::Motion`),
`loopui/ui/components/component.h` (metrics) and `loopui/ui/components/chrome.h` (paint helpers).
`examples/Gallery` shows every component in every state, theme, accent and size.

## Design rules

1. **One accent.** Accent marks selection, keyboard focus, progress and at most one `Primary`
   action per view — never decoration.
2. **Status colours mean status.** `Success`, `Warning`, `Danger` and `Info` pair with a label or
   icon. `Danger` also fills destructive actions.
3. **Roles, not literal colours.** Ask for `ColorToken` roles or `Chrome` helpers so every theme
   and accent applies automatically.
4. **One component edge.** Buttons, chips, panels, menus, fields and unchecked checkboxes share
   `BorderSubtle`. Dividers use `Border`.
5. **Shadows belong to floating layers.** Panels/cards rest on their edge (`None`). Flyouts,
   menus and dialogs are raised (`SurfaceRaised`, `Floating` shadow); dragged items cast `Raised`.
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
12. **Windows are opaque.** Frost is opt-in (`UI::Settings::SetFrostedLayers(true)`) and applies
    only to floating surfaces marked `Frost()`.

## Colour roles & accents

Translucent roles are white (dark) or black (light) at the alpha shown.

| Role | Dark | Light | Use |
|---|---|---|---|
| `Background` | `#0f0f11` | `#f6f6f7` | Window clear colour |
| `Surface` | `#161618` | `#ffffff` | Panels, cards, lists, app bar |
| `SurfaceRaised` | `#1d1d21` | `#ffffff` | Flyouts, menus, dialogs |
| `SurfaceMuted` | white α14 | black α10 | Neutral fills: buttons, fields, chips |
| `Text` / `TextSecondary` / `TextMuted` | `#ececee` / `#a9a9b0` / `#7c7c84` | `#18181b` / `#52525b` / `#71717a` | Body / labels / placeholders |
| `Border` / `BorderSubtle` / `BorderStrong` | white α28 / α16 / α90 | black α28 / α16 / α112 | Dividers / component outlines / strong opt-in |
| `Accent`, `AccentSubtle`, `AccentForeground` | per accent | per accent | Accent fill, tint, and 4.5:1 foreground |
| `Success` / `Warning` / `Danger` / `Info` | `#4ade80` / `#fbbf24` / `#f87171` / `#60a5fa` | `#15803d` / `#b45309` / `#dc2626` / `#2563eb` | Status roles |
| `Hover` / `Pressed` / `Selection` | white α12 / α18 / α24 | black α9 / α14 / α16 | Interactive overlays and selection |
| `FocusRing` | accent (≥3:1 vs `Background`) | accent (≥3:1 vs `Background`) | Keyboard focus ring |
| `Scrim` | black α77 | black α77 | Modal backdrop |
| `ControlTrack` / `ControlThumb` | white α40 / `#a9a9b0` | black α36 / `#71717a` | Off-state switch track and thumb |

**Accents (`UI::Settings::SetAccent`):** `Neutral`, `Blue`, `Violet`, `Green`, `Amber`, `Orange`
(default), `Coral`, `Rose` — each tuned per theme for 4.5:1 contrast.
`UI::Settings::SetCustomAccent(color)` accepts any `#RRGGBB` colour, derives `AccentSubtle` and
`AccentForeground` by contrast, and shifts `FocusRing` toward black/white to keep ≥3:1 against
`Background`.

## Size, spacing, type & shape

All design pixels are authored at 14 px base font and scale with the user's font size via
`UI::Sp(px)` and `UI::Em(mult)`:

| `ComponentSize` | Control height | Padding (h × v) | Gap |
|---|---|---|---|
| `Small` | 24 | 6 × 2 | 4 |
| `Medium` | 28 | 8 × 4 | 6 |
| `Large` | 32 | 10 × 6 | 8 |

- **Spacing (`Theme::Spacing`):** `XXS` 2, `XS` 4, `S` 6, `M` 8, `ML` 10, `L` 12, `XL` 16, `XXL` 24, `XXXL` 32.
- **Type (`Theme::Type`):** `Caption` 0.75, `Small` 0.85, `Compact` 0.92, `Body` 1.0, `Large` 1.15, `Title` 1.25. Monospace uses `Theme::MonoFontFamily()`.
- **Radii (design px, 0 when rounded corners are off):** `Control` 6 (rescaled per `ComponentSize` via `ControlCornerRadius`), `Panel` 10, `Surface` 12. Clipping elements mask children along their inner padding curve (`InnerClipRadii`).
- **Elevation (`BoxShadow`):** `None` (resting), `Raised` (dragging), `Floating` (flyouts, menus, dialogs).
- **Control floor:** Controls declare `Height(SizeFit())` and pin `MinHeight(ControlMinHeight(size, border))` instead of manually summing line-height + padding + border.

## Component chrome (`components/chrome.h`)

| Helper | Purpose |
|---|---|
| `Chrome::EdgeColor(Quiet \| Control)` | Standard `BorderSubtle` outline |
| `Chrome::DividerColor()` | Hairline between regions or rows (`Border`) |
| `Chrome::FillFor(Emphasis)` | Matching fill, content colour and edge for `Neutral`, `Accent`, `Danger`, `Outline`, `Quiet` |
| `Chrome::ContentOn(fill)` | High-contrast foreground on an arbitrary fill |
| `Chrome::FieldFrame(size, style)` | Shared frame for `TextInput`, `TextEditor` and pickers (`Bare()` drops fill/edge while keeping border width) |
| `Chrome::Surface(Panel \| Floating \| Dialog)` | Surface fill, edge, elevation and opt-in frost |
| `Chrome::DrawStateOverlays(host, rect, radius)` | Hover/press overlays for custom-painted parts |

For eased looks shared across hover and press (e.g. a revealed row icon), read
`element->State.EngagedT()` rather than `max(HotT, ActiveT)`.

## Icons & typography

- Built-in themes use the reserved `system-ui` family token (`Text::Typography::ResolveFamily`).
  `UI::Settings::SetTypography(fontFamily, fontSize)` overrides the UI family and base size across
  all themes and persists the choice.
- Semantic icons use `UI::IconId` (Segoe Fluent Icons on Windows, SF Symbols on macOS):
  ```cpp
  UI::Icon(S("settings_icon"), UI::IconId::Settings);
  UI::IconButton(S("add"), UI::IconId::Add);
  ```
- Inline text and icons share `Renderer::InlineMetrics` (`Natural`, `LineBox`, `Baseline`) derived
  from the default UI face's strut, keeping mixed text/icon rows aligned without vertical jitter.
- Custom icon catalogs register at startup via `Icons::RegisterCatalog(Icons::FirstAppCatalog, S("My Icon Font"))` (or a `CatalogResolveFn` callback) and use `Icons::InCatalog(catalog, codepoint)`.
- Framework icon tables are generated from `tools/icon_catalog.txt` via `pwsh -File tools/gen_icon_catalog.ps1`.

## Themes

`UI::Settings` owns and persists theme, accent, motion, typography and frost choices (`SetThemeMode`,
`SetThemeId`, `SetAccent`, `SetCustomAccent`, `SetMotionPreference`, `SetTypography`,
`SetFrostedLayers`).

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

void App::Configure(Runtime::Config& config)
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
  (WinUI-style 30 DIP blur + luminosity/tint acrylic) when `UI::Settings::SetFrostedLayers(true)`
  is active.

## New-component checklist

- [ ] Paints only through `Chrome` and `ColorToken` roles; no literal colours.
- [ ] Sizes from `ComponentSize`; single-line controls match `ComputeControlHeight(size)`.
- [ ] Animations use `UI::Motion` tokens and work under `--reduced-motion`.
- [ ] Keyboard operable; focus ring appears on keyboard focus only.
- [ ] Shown in `examples/Gallery` in all states, verified in Dark and Light.
