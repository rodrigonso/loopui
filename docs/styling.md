# Styling

Use theme roles and `UI::Chrome` helpers rather than literal values, so that every theme, accent and
font size works.

## Design rules

1. **One accent**, for selection, focus, progress and at most one `Primary` action per view.
2. **Status colours mean status**, with a label or icon. `Danger` also fills destructive actions.
3. **Edges:** `BorderSubtle` for panels and dividers, `Border` for controls, `BorderHover` on hover and
   `BorderFocus` for an active field.
4. **Shadows show depth:** none for panels, `Control` for filled controls, `Raised` for dragged items
   and `Floating` for flyouts and dialogs.
5. **Focus rings are for the keyboard only.** `FocusRing` is drawn undimmed, 1 px outside the control, so a
   custom one needs 3:1 against your surfaces. `Hover` and `Pressed` are overlays.
6. **Disabled** is `Theme::DisabledOpacity`.
7. **Nothing moves when state changes.** Borderless variants reserve the border.
8. **Controls share a height:** `UI::GetControlMetrics(size).Height`.
9. **Motion uses `UI::Motion`** and is instant under reduced motion. Only loading indicators loop.

## Colour roles

`Color(0xRRGGBB)` is opaque. Use `Color::Rgba(0xRRGGBBAA)` for alpha. Get a role with
`UI::Theme::GetColor(UI::Theme::ColorToken::Surface)`.

| Role | Use |
|---|---|
| `Background` | The window. |
| `Surface`, `SurfaceRaised` | Panels and cards; flyouts and dialogs. |
| `SurfaceSunken`, `SurfaceSubtle` | Recessed regions; quiet fills. |
| `SurfaceControl` | Buttons, fields and pickers. |
| `Text`, `TextSecondary`, `TextMuted` | Body, labels and placeholders. |
| `BorderSubtle`, `Border`, `BorderHover`, `BorderFocus`, `BorderStrong`, `BorderHighlight` | Edges. |
| `Accent`, `AccentSubtle`, `AccentForeground` | Accent fill, tint and the text on it. |
| `Success`, `Warning`, `Danger`, `Info` and their `...Subtle` | Status and its tint. |
| `Hover`, `Pressed`, `Selection`, `FocusRing` | Interaction. |
| `Scrim`, `ControlTrack`, `ControlThumb` | Behind dialogs; switches and sliders. |

`UI::Chrome::FillFor(emphasis)` pairs a fill with its content and outline colours, and
`UI::Chrome::ContentOn(fill)` picks readable text for any fill.

`UI::Settings::SetAccent` takes a built-in accent and `SetCustomAccent(color)` any colour. The
foreground and focus ring are derived for contrast; the ring stays at least 3:1 on every surface where
the theme allows it.

## Size, spacing, type and shape

Sizes are for a 13 px font. `UI::Sp(px)` and `UI::Em(mult)` scale with the user's font size.

| `ComponentSize` | Height | Padding | Gap |
|---|---|---|---|
| `Small` | 24 | 8 × 2 | 4 |
| `Medium` | 28 | 10 × 4 | 6 |
| `Large` | 32 | 14 × 6 | 8 |

- **`Theme::Spacing`:** `XXS` 2, `XS` 4, `S` 6, `M` 8, `ML` 10, `L` 12, `XL` 16, `XXL` 24, `XXXL` 32.
- **`Theme::Type`:** `Caption` 0.85, `Small` and `Compact` 0.92, `Body` 1, `Large` 1.15, `Title` 1.38.
- **Corners:** controls are 6 and panels 10, scaled by `UI::Settings::SetRoundnessPercent` (0–320). Match them
  with `UI::ControlCornerRadius(size)`, `UI::PanelCornerRadius(size)` or
  `UI::Theme::CornerRadius(designPixels)`. An explicit `BorderRadius` doesn't scale.
- **Clipping:** `.ClipChildren()` clips drawing and clicks to the rounded edge.

## Component defaults

Build custom components from [`UI::Chrome`](ui.md#building-a-custom-component). Put `Control` on the
element that is clicked, not a container around several. For content that must clear a panel's corners, use
`UI::Chrome::SafePadding(UI::Chrome::InnerCorners(panel), base)`. For looks that follow both hover and
press, read `element->State.EngagedT()`.

## Font families

Use `Font::SystemUI`, `Font::Monospace`, `Font::Serif`, `Font::Emoji`, or a name or fallback chain:

```cpp
static const Font::Family body = Font::FamilyOf(S("Inter, 'Segoe UI', sans-serif"));
UI::Text(S("title"), title, UI::TextOptions{}.FontFamily(body));
```

Call `FamilyOf` once, not every frame. Save `Font::GetName(family)` to restore a choice.
`UI::Settings::SetTypography(family, size)` changes the app's font, and `SetTypography({}, 0)` resets it.

## Icons

`UI::IconId` names icons drawn by Segoe Fluent Icons on Windows and SF Symbols on macOS. Anything that
takes an icon also takes a glyph or an image that you keep alive:

```cpp
UI::Icon(S("star"), Icons::Glyph{ Font::SystemUI, 0x2605 });
UI::Icon(S("logo"), Icons::Image{ logo });
```

### Semantic icon overrides

To replace built-in icons everywhere, register a resolver in `App::Initialize`. An empty result keeps the
platform's icon.

```cpp
Icons::RegisterCatalog(Icons::SemanticCatalog, [](u32 value) -> Icons::Symbol {
    static const Font::Family icons = Font::FamilyOf(S("MyIcons"));
    switch ((Icons::Id)value)
    {
    case Icons::Id::ChevronDown: return Icons::Glyph{ icons, 0xE001 };
    default: return {};
    }
});
```

For your own icons, register a catalog from `Icons::FirstAppCatalog` up, with a resolver or a font family,
and use `Icons::InCatalog(pack, value)`. Changes apply from the next frame, or the current one if made in
`App::Begin`. `nullptr` unregisters.

## Themes

Register themes in `App::Initialize`, before the user's saved choice is applied:

```cpp
void App::Initialize(SArena*, SArena*, const SChar*)
{
    auto ocean = UI::Theme::GetBuiltInDark();
    SStr_Copy(ocean.Name, S("Ocean"));
    ocean.Colors[(u8)UI::Theme::ColorToken::Background] = Color(0x081824);
    UI::Theme::Set(UI::Theme::IdOf(S("Ocean")), ocean);
}
```

- Select one with `UI::Settings::SetTheme(id)`. The choice is saved, but not the definition.
  `Theme::System` follows the OS.
- To edit, `Get` the definition, change it and `Set` it again. Pass `false` as the last argument to skip the
  transition. `Set` returns `false` for an invalid definition.
- `FollowsAccent` applies the user's accent.
- `Remove(id)` fails for the selected theme and the built-in ones.
- For a picker, use `Settings::GetThemeOptionCount`, `GetThemeOptionId` and `GetThemeOptionLabel`.

## Motion & surface material

`UI::Motion` durations in ms: `GlassContrast` 80, `Hover`, `Fade` and `Exit` 100, `State`, `Enter` and
`Expand` 120, `Dialog` 140.

| Call | Does |
|---|---|
| `UI::Animation::To(&value, target, duration)` | Moves a persistent `Float` or `Color` to a target. |
| `Snap(&value, v)`, `From(&value, from, to, duration)` | Sets it at once; animates from a value. |
| `Progress(startUs, durationMs)`, `Phase(periodMs, held)` | 0 to 1 once; 0 to 1 repeating. |
| `Approach(value, target, UI::GetAnimationRate())` | Smooths, and returns `true` while you must request another frame. |

Transitions hold up the harness's [settling](harness.md#waiting). For purely visual effects, use
`UI::Animation::Kind::Decorative`. `UI::Settings::SetMotionPreference` overrides the system's setting.

### Window materials

`UI::Settings::SetWindowMaterial` saves a material that shows through unpainted parts of the window:

| `UI::WindowMaterial` | Windows 11 (22621+) | macOS |
|---|---|---|
| `Solid` (default) | `Background` | `Background` |
| `Subtle` | Mica | Blur, 50–60% tint |
| `Layered` | Mica Alt | Blur, 25–30% tint |
| `Frost` | Acrylic | Blur, no tint |

`UI::GetEnvironment().WindowMaterial` is the one in effect: `Solid` where unsupported, offscreen or with
transparency turned off. Change a preset's `TintColor`, `TintOpacity` and `FallbackColor` with
`UI::Materials::SetWindowPreset(material, style)`; `{}` resets it.

Text over a material loses ClearType. Give its container an opaque background to keep it.

### Floating surfaces

`UI::Settings::SetSurfaceMaterial` saves `Solid` (default), `Frost` or `Glass` for dialogs, sheets,
popovers, menus, tooltips and toasts. Your own elements follow it with `.Material()`:

```cpp
UI::BeginContainer(S("player"), UI::ElementOptions{}.Material(UI::MaterialVariant::Light));
```

| Call | Uses |
|---|---|
| `.Material(variant)` | The user's material, at `Default`, `Light`, `Regular` or `Heavy` strength. |
| `.Material(UI::SurfaceMaterial::Glass, variant)` | This material, whatever the setting. |
| `.Material(UI::GlassStyle{ .Refraction = 0.8f })` | An exact style. |
| `.BackdropShader(UI::Materials::Glass())` | The raw shader. |

A `.BackgroundColor(...)` after `.Material(...)` is drawn over it. Text using the theme's text roles adapts to
what is behind small glass controls.

### Custom surface presets

```cpp
auto glass = UI::Materials::GetGlassPreset(UI::MaterialVariant::Light);
glass.Refraction = 0.8f;
UI::Materials::SetGlassPreset(UI::MaterialVariant::Light, glass);
UI::Materials::SetFrostPreset(UI::MaterialVariant::Default, { .TintOpacity = 0.15f, .BlurSigma = 18 });
```

- Both styles have `TintColor` (RGB only, the theme's by default), `TintOpacity` and `BlurSigma` in
  logical pixels. Glass adds `Refraction` (0–1), `Highlight` (0–2) and `Optics`.
- `UI::FrostStyle::Light()`, `Regular()` and `Heavy()`, and `UI::GlassStyle::Light()`, are starting points.
- Presets aren't saved. Invalid ones return `false`. `ResetSurfacePreset(material, variant)` restores one and
  `ResetPresets()` restores all.
- To compare them, open **Tools → Custom shaders → Surface Playground** in the gallery.
