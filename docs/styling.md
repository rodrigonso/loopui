# Styling and design language

Public tokens live in `loopui/ui/theme.h` (colours, radii, elevation) and `loopui/ui/animations.h`
(`UI::Motion`). [Custom components](ui.md#building-a-custom-component) share the built-in
metrics and `UI::Chrome` helpers in `loopui/ui/components/component.h`. All three headers
are included by `loopui/loopui.h`.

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
    rows share `UI::GetControlMetrics(size).Height` (`24`/`28`/`32` design px), so controls align cleanly.
11. **Motion uses `UI::Motion` tokens** and lands immediately under reduced motion. Only loading
    indicators loop, and they hold still under reduced motion.
12. **Windows are opaque by default.** Floating surfaces follow the user's
    [surface material](#floating-surfaces) preference independently of the
    [window material](#window-materials). Other components can opt in.

## Component defaults

- `UI::Chrome::Control(size)` supplies fit height, a minimum height, padding, gap and corner
  radius. It doesn't paint a background, add a border or enable interaction. Use it on the
  actual hit target, not just the container around a group of targets.
- `UI::Chrome::FieldFrame(size, style, status)` starts with `Control` and reserves a border
  even for `UI::FieldStyle::Bare`. Outlined fields add the surface, shadow and border colour,
  using `UI::Chrome::ValidationColor(status)` for an error, warning or success state.
- `UI::Chrome::Panel(size)` supplies a surface fill, subtle border and panel radius. Use
  `UI::Chrome::SafePadding(UI::Chrome::InnerCorners(panel), base)` for content that needs
  clearance from the corners, or [derive a row region](ui.md#building-a-custom-component)
  for selectable items. `ContentRadius(element)` accounts for both border and padding.
- `UI::Chrome::FillFor(emphasis)` pairs `Fill`, `Content` and `Outline` for `Neutral`,
  `Accent`, `Danger`, `Outline` or `Quiet` emphasis. If you replace the fill, use
  `UI::Chrome::ContentOn(fill)` to choose a contrasting foreground.

## Colour roles & accents

Translucent roles are white (dark) or black (light) at the alpha shown unless noted otherwise.
Use `SurfaceSunken` to recess a region relative to its parent. Its translucent black fill
darkens the surface beneath it without hiding the window material.

| Role | Dark | Light | Use |
|---|---|---|---|
| `Background` | `#0e0e11` | `#f6f6f8` | Window clear colour |
| `SurfaceSunken` | black α36 | black α11 | Recessed wells, segmented tracks, drop zones |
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
- **Radii (design px):** `Control` 6 (also scaled by `ComponentSize`), `Panel` 10.
  `UI::Settings::SetRoundnessPercent(150)` makes these 9 and 15 before font scaling.
  The app saves one percentage for all themes (0–320, default 100). `GetRoundnessPercent()`
  returns it even while `SetRoundedCornersEnabled(false)` forces square corners.
  Use `UI::ControlCornerRadius(size)` and `UI::PanelCornerRadius(size)` to match built-in
  controls and panels. Both default to the inherited component size. Controls stop at half
  their standard height; panels add the compact list inset and border to that limit.
  Flyouts, modals and sheets use the same panel radius. Docked sheet corners stay square.
  For custom shapes, use
  `UI::Theme::CornerRadius(designPixels)`. Explicit `BorderRadius` values stay in logical
  pixels. Rendering caps each radius at half the shorter side.
- **Clipping:** Clipping elements mask children along their inner padding curve (`InnerClipRadii`).
  `.ClipChildren()` masks child painting and pointer hits without changing flex sizing.
  Hidden overflow and scrolling still clip independently. See [collection insets](ui.md#collection-styling).
- **Elevation (`BoxShadow` / `ElevationShadow`):** `None` (resting panels), `Control` (filled buttons, opaque fields, active segmented pills), `Raised` (elevated cards, dragging), `Floating` (flyouts, menus, dialogs) — each elevation carries `Key` + `Ambient` shadow layers.
- **Control height:** Pass `options.Layout` as the last argument to `Control` or `FieldFrame`
  before merging [caller options](ui.md#building-a-custom-component). An explicit height skips
  the default minimum; an explicit border changes the minimum without changing the theme radius.
  A caller's `MinHeight` always wins.

Keep overrides local to the geometry they serve. Icon buttons fit the glyph, pagination
reserves square slots that can grow for longer numbers, and segmented controls split padding
between the track and its items. Chips and badges fit a compact line instead of imposing the
control minimum. Framed checkboxes reduce vertical padding when the indicator is taller
than the font's line box. Unframed checkboxes and toggles align the indicator with the leading edge;
radio rows reserve space for the circle. A framed accordion clips its flush headers to the
panel. Dots and radio indicators stay circular because the shape carries meaning.

## Font families

Text, rich-text spans, themes and icons share `Font::Family`. Use `Font::SystemUI`,
`Font::Monospace`, `Font::Serif` or `Font::Emoji`, or create a handle for a name or fallback chain:

```cpp
static const Font::Family body = Font::FamilyOf(S("Inter, 'Segoe UI', sans-serif"));
UI::Text(S("title"), title, UI::TextOptions{}.FontFamily(body));
```

Call `Font::FamilyOf(name)` when the selection changes, not every frame. LoopUI stores each
distinct request for the process lifetime and parses it once. The handle identifies the request,
not an installed face, so registering a font later still takes effect.

Persist the original request from `Font::GetName(family)`. `Font::GetNames(family)` returns the
fallback list with whitespace and matching quotes trimmed and generic tokens resolved to native names.
`Font::Family{}` inherits the default;
`UI::Settings::SetTypography({}, 0)` restores the theme's family and size.

## Component chrome & icons

For exact `UI::Theme` and `Icons` C++ signatures, run `loopui docs api Theme --raw`
(or `Icons`), generated on demand from `loopui/` headers.

- For eased looks shared across hover and press (e.g. a revealed row icon), read
  `element->State.EngagedT()` rather than `max(HotT, ActiveT)`.
- `UI::SplitView::Options{}.DividerColor(Color{})` hides the idle divider when a pane
  already has an outline. Hover, keyboard focus and dragging still reveal the accent line.
- Built-in themes use the reserved `system-ui` family token; `UI::Settings::SetTypography` overrides
  the UI family and base size across all themes and persists the choice.
- Semantic icons use `UI::IconId` (Segoe Fluent Icons on Windows, SF Symbols on macOS); custom icon
  catalogs register per context via `Icons::RegisterCatalog` and use `Icons::InCatalog`. Framework
  icon tables are generated from `tools/icons/icon_catalog.txt` via `pwsh -File tools/icons/gen_icon_catalog.ps1 -EmitMacOS`.
  Run `LoopUIUiTests --only IconCatalog_NativeMappings` on each platform to check that every
  mapped icon renders. On macOS this checks the installed SF Symbols and skips `sf=none`.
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

`UI::Theme::Set` adds or replaces a definition in the current UI context. It copies the
definition and does not select it. Register startup themes in `App::Initialize`, before LoopUI
applies the user's saved selection:

```cpp
void App::Initialize(SArena*, SArena*, const SChar*)
{
    auto ocean = UI::Theme::GetBuiltInDark();
    SStr_Copy(ocean.Name, S("Ocean"));
    ocean.Colors[(u8)UI::Theme::ColorToken::Background] = Color(0x081824);
    UI::Theme::Set(UI::Theme::IdOf(S("Ocean")), ocean);
}
```

Select it with `UI::Settings::SetTheme(UI::Theme::IdOf(S("Ocean")))`. For live editing,
start with the registered definition, not the colors currently on screen:

```cpp
const auto id = UI::Theme::IdOf(S("Ocean"));
UI::Theme::Definition draft;
if (UI::Theme::Get(id, &draft))
{
    draft.Radii.Control = 12;
    UI::Theme::Set(id, draft, false);
}
```

Use these APIs on the UI thread. Registry changes are immediate. Once a frame starts, its
appearance stays fixed through `App::End`; edits appear on the next frame. Colors normally
transition. Pass `false` to skip the transition, e.g. while dragging a color picker. Keep a
copy of the original definition and `Set` it again to cancel. Identical updates do nothing.

- `IdOf` interns a case-sensitive name (1–63 UTF-16 code units) for the process lifetime.
  `GetName(id)` returns that name even after `Remove(id)`. Reuse IDs when editing.
- `GetCount()` and `GetId(index)` enumerate definitions in registration order. Keep IDs, not
  indices. `Settings::GetThemeOptionCount`, `GetThemeOptionId` and `GetThemeOptionLabel`
  include `Theme::System` first. Copy labels before modifying the registry.
- `Theme::System` follows the OS and cannot be registered. `Theme::Dark` and `Theme::Light`
  can be edited but must retain their appearance and cannot be removed. `GetBuiltInDark()`
  and `GetBuiltInLight()` always return the original templates.
- `Set` returns `false` without replacing the previous definition for an invalid ID, empty or
  unterminated display name, invalid appearance, zero font size, or opaque Hover/Pressed overlay.
- `Get` returns a copy without user overrides. Set `FollowsAccent` to apply the user's accent;
  the default registered Dark and Light themes opt in. Typography and corner preferences apply
  to every theme.
- `Remove(id)` returns `false` for the selected theme. Select another theme first, for example
  with `UI::Settings::SetTheme(UI::Theme::System)`, then remove the old ID.
- `UI::Settings::GetTheme()` returns the selected ID. LoopUI persists its name and user
  preferences, not definitions. If the saved theme is missing when initialization ends,
  Settings selects and saves `Theme::System`.

## Motion & surface material

- **`UI::Motion` durations (ms):** `GlassContrast` 80, `Hover` 100, `Fade` 100, `State` 120, `Enter` 120, `Dialog` 140, `Exit`
  100, `Expand` 120. Floating layers enter from `Motion::EnterScale` (0.96).
- Keep `UI::Animation::Float` or `UI::Animation::Color` in persistent state.
  `UI::Animation::To(&opacity, target, UI::Motion::Enter)` starts at the first target and
  retargets from the current value. For floats, use `UI::Animation::Snap(&opacity, 0.0f)`
  to set a value immediately or `UI::Animation::From(&opacity, 0.0f, 1.0f, UI::Motion::Enter)`
  to start a fade from zero.
- Transitions block [settling](harness.md#how-it-drives-the-app). For effects that don't affect interaction,
  declare `UI::Animation::Float opacity = { .Kind = UI::Animation::Kind::Decorative };` instead.
- `UI::Animation::Progress(startUs, durationMs, kind)` returns linear progress from 0 to 1
  using the frame clock. `kind` defaults to `Transition`. `UI::Animation::Phase(periodMs, heldPhase)`
  repeats from 0 to 1 as decorative motion. Both request their own frames.
- For exponential smoothing, `UI::Animation::Approach(value, target, UI::GetAnimationRate(), epsilon)`
  updates `value` in place and returns `true` while another step is needed. The default snap threshold
  is `0.01`. Unlike `To`, it leaves frame requests to the caller so unused effects can stay idle.
- `UI::Settings::SetMotionPreference` chooses `System` (default), `Full`, or `Reduced`. Under
  reduced motion transitions, hover fades and smooth scrolling land immediately, `Progress`
  returns 1 and `Phase` returns `heldPhase` (default 0).

### Window materials

In Gallery, choose **Theme Studio → Window Material** to adjust tint color, tint opacity
and fallback color for each non-solid material. **Reset material** clears only that
material's edits. Switch materials on any page from **Settings → Window material** using the gear
at the bottom of the Gallery sidebar.
The selection persists across launches; preset edits last only for the session.

```cpp
UI::Settings::SetWindowMaterial(UI::WindowMaterial::Subtle);
```

`UI::Settings::GetWindowMaterial()` returns the saved preference. `UI::GetEnvironment().WindowMaterial`
reports the material active for the current frame. Native changes are asynchronous. Offscreen
windows, unsupported systems and accessibility settings that disable transparency use `Solid`
without changing the preference. `UI::Settings::ResetToDefaults()` restores `Solid`.

| `UI::WindowMaterial` | Windows 11 (build 22621+) | macOS |
|---|---|---|
| `Solid` (default) | Theme `Background` | Theme `Background` |
| `Subtle` | Mica | Popover with 60% tint in light themes, 50% in dark |
| `Layered` | Mica Alt | Popover with 30% tint in light themes, 25% in dark |
| `Frost` | Desktop Acrylic | Popover without tint |

On macOS, all three presets share the same native blur and stay translucent when the window loses focus.
The material shows through unpainted areas. `UI::AppBar` omits its default `Surface` fill
while a material is active. An explicit `.BackgroundColor(...)` still wins. The OS composites
the material behind the app, so readbacks and in-app effects see only the app's pixels.

Give `Subtle`, `Layered` or `Frost` its own `UI::WindowMaterialStyle` in `App::Initialize` or at runtime:

```cpp
UI::Materials::SetWindowPreset(UI::WindowMaterial::Frost, {
    .TintColor = Color(0x18243a),
    .TintOpacity = 0.35f,
    .FallbackColor = Color(0x15151a),
});
```

Omit `TintOpacity` to follow the theme defaults above (0 on Windows). Set it explicitly
from 0 (untinted) to 1 (fully covered) to override them. `style.ResolvedTintOpacity(material)`
returns the current value. Tint does not change the native blur. `FallbackColor` fills the window
when the material is unavailable, including offscreen. Both colors use RGB only and default
to the theme's `Background`. Selecting `Solid` always uses the theme background.

`UI::Materials::GetWindowPreset(material)` reads the current app's preset. Changes
request a redraw without selecting or saving the material. Pass `{}` to reset a preset.
Invalid materials or opacities return `false` and leave the preset unchanged.

On Windows, a text run that extends onto the material uses grayscale antialiasing for the
whole run. To keep ClearType where the monitor supports it, give the text's container an
opaque background and enough padding to keep the glyphs clear of rounded edges.

### Floating surfaces

Independently of the window material, `UI::Settings::SetSurfaceMaterial` saves `UI::SurfaceMaterial::Solid` (default),
`Frost` or `Glass` and redraws dialogs, sheets, popovers, menus, tooltips and
toasts. Read the preference with `UI::Settings::GetSurfaceMaterial()`.

Call `.Material()` each build to follow that preference. Pass a `UI::MaterialVariant`
to choose how strongly the surface separates from the content behind it:

```cpp
UI::BeginContainer(S("player"), UI::ElementOptions{}.Material(UI::MaterialVariant::Light));
// ...
UI::EndContainer();
```

| Variant | Solid | Frost | Glass |
|---|---|---|---|
| `Default` (omitted) | `SurfaceRaised` | App default | App default |
| `Light` | `SurfaceRaised` | Light diffusion | Clear lens |
| `Regular` | `SurfaceRaised` | Regular diffusion | Regular lens |
| `Heavy` | `SurfaceRaised` | Heavy diffusion | Stronger tint and blur |

`Default` and `Regular` start alike but have independent presets. A material replaces
the fill and backdrop without affecting children. `SurfaceRaised` supplies the solid
color or default tint. An explicit `.BackgroundColor(...)` after `.Material(...)`
draws over it.

To **override the preference** on one element without changing settings:

- `.Material(UI::SurfaceMaterial::Glass)` uses the app's default Glass preset.
- `.Material(UI::SurfaceMaterial::Frost, UI::MaterialVariant::Light)` always uses the
  app's Light Frost preset. `.Material(UI::SurfaceMaterial::Solid)` removes the shader.
- `.Material(UI::GlassStyle{ .Refraction = 0.8f })` or `.Material(UI::FrostStyle::Light())`
  uses the exact style, bypassing app presets.

For a **raw shader**, use `.BackdropShader(UI::Materials::Glass())` or
`.BackdropShader(UI::Materials::Frost())`. These use built-in defaults, not app presets.
Pass `UI::Materials::GetGlassPreset(variant)` or `UI::Materials::GetFrostPreset(variant)`
to the shader factory to use a preset instead.

### Custom surface presets

Presets apply to the current UI context. Setting one replaces the entire style for
that material and variant, requests a redraw and leaves saved preferences alone.
Start with the current preset to change just one parameter:

```cpp
auto glass = UI::Materials::GetGlassPreset(UI::MaterialVariant::Light);
glass.Refraction = 0.8f;
UI::Materials::SetGlassPreset(UI::MaterialVariant::Light, glass);
UI::Materials::SetFrostPreset(UI::MaterialVariant::Default, { .TintOpacity = 0.15f, .BlurSigma = 18 });
```

`UI::Materials::ResetSurfacePreset(material, variant)` restores one built-in preset.
`UI::Materials::ResetPresets()` restores all window and surface presets. Reapplying
an unchanged preset or resetting an already default preset doesn't request a frame.
In **Gallery → Tools → Custom shaders → Surface Playground**, select **Frost** or
**Glass**, pick a variant and drag the surface over **Bloom**, **Pacific**, the
**Photo Studio** image or **Split**. To see contrast adapt, choose **Glass → Light**
and **Pill**, then drag the pill across **Split** or press **Play**. Switch materials
to compare the same variant. **Reset preset** affects only the selected pair.

In [`UI::FrostStyle` and `UI::GlassStyle`](../loopui/ui/materials.h), unset
`TintColor` (RGB only) follows the theme, as do Frost's `TintOpacity` and `LuminosityOpacity`.
Opaque tint skips capture. Both materials use `BlurSigma` in logical pixels.

Frost diffuses the backdrop without refraction. **Light**, **Regular** and **Heavy**
in Surface Playground correspond to `UI::FrostStyle::Light()`, `Regular()` and
`Heavy()`. Regular is the default (`UI::FrostStyle{}`), with a blur sigma of 30.
Light uses 12 and lets more backdrop brightness through; Heavy uses 48 and brings
the brightness closer to the theme tint. All three follow the theme tint by default.
Set `BlurSigma = 0` to keep the backdrop sharp while applying tint, saturation and grain.

Regular Glass defaults to 32% tint and a blur sigma of 4. Heavy Glass uses 56% tint,
a blur sigma of 10 and less refraction. With the theme tint, the material narrows the
rim and compresses the backdrop's brightness range without desaturating it. This
helps text stand out over bright, dark and colorful content. Set `TintColor` for
a fixed tint or `TintOpacity` to zero for an untinted lens. Both opt out of the
theme's brightness correction and rim softening.

Compact glass controls (shorter side up to 64 logical pixels) use the same fixed
backdrop samples for the surface, labels and monochrome icons. In light themes,
Regular and Heavy Glass switch to a dark surface with light text on very dark
content. In dark themes they stay dark. Light Glass chooses text contrast based
on the brightness of the tinted backdrop. This affects glyphs using the theme's
`Text`, `TextSecondary` and `TextMuted` colors, not color glyphs, other ink colors
or content inside an opaque child or another backdrop.

The first frame uses the correct contrast immediately. As the backdrop changes,
the label, icon and any adaptive surface tint ease together over 80 ms. A small
margin around the brightness cutoff prevents flicker. Reduced motion switches
contrast immediately.

`Refraction` (0–1, default 0.6) scales the bend linearly. On Regular glass the bend
peaks near the rim, with slight color separation at steep angles. `Highlight` (0–2, default 0.4)
controls the contour, sheen and reflections. The built-in Glass presets concentrate
reflections in the outer logical pixel and pick up color from the backdrop.

With refraction enabled, the default interior sigma rises smoothly from 4 to 12 as
the shorter side grows from 64 to 192 logical pixels. The increase is capped at
`min(8, 2 × BlurSigma)`. The theme lens bends light more strongly as it thickens.
Set `Refraction` to zero for uniform blur or `BlurSigma` to zero for an unblurred lens.

`UI::GlassStyle::Light()` uses `UI::GlassOptics::Clear` with 0.9 refraction and
the theme's `SurfaceRaised` tint. Only light themes brighten the backdrop by
default. Set `TintColor` to white to keep the bright treatment in both themes.

The curved edge reflects detail from farther inside the pane, turning smoothly
around corners. The bend fades to zero within 20 logical pixels or 30% of the
shorter side, whichever is smaller. Its base
opacity is 8% and blur sigma is 1.5. Compact controls scatter more light: the
tint strengthens and sigma rises to 3. Large panes retain more detail. On bright
backdrops the rim darkens instead of washing out, without changing the interior
tint. Set `Highlight` to zero to disable the rim. For a completely untinted,
unblurred lens use `{ .TintOpacity = 0, .BlurSigma = 0 }` instead.

On `.Material()` glass, the theme's `Raised` and `Floating` shadows grow
from 45% to full size over the same range. Regular and Heavy soften dark-theme shadows;
Clear glass keeps a faint ambient shadow in either theme, capped at the theme's
original opacity. Glass never adds a shadow, alters custom shadows or changes
the shadow of a fixed `.BackdropShader()`.

Values must be finite and nonnegative; opacities and noise cannot exceed 1.
Invalid presets return `false` without changing the current settings.

## New-component checklist

Use the [component review checklist](composition.md#review-checklist) for both visual and API checks.
