# LoopUI design language

The rules LoopUI's components follow, and the values they follow them with. The values live in
code — colours, radii and elevation in `loopui/ui/theme.h`, durations in `loopui/ui/animations.h`
(`UI::Motion`), sizes in `loopui/ui/components/component.h` — and components take their paint
through `loopui/ui/components/chrome.h`. `examples/Gallery` shows every component in each state
under any theme, accent and size; run it to review a change.

## Rules

1. **One accent.** The accent marks selection, keyboard focus, progress and the one primary action
   of a view. It is never decoration, and a view has at most one `Primary` button.
2. **Status colours mean status.** `Success`, `Warning`, `Danger` and `Info` say how something
   went, always beside a label or an icon that says it too. `Danger` also fills an action that
   destroys.
3. **Roles, not colours.** A component asks for a `ColorToken` role or a `Chrome` helper, never a
   literal colour, so every theme and accent reaches it.
4. **One component edge.** Buttons, chips, panels, menus, fields and unchecked checkboxes share
   `BorderSubtle`. Dividers (`Border`) separate regions and rows. Checked states and keyboard
   focus keep their accent.
5. **Shadows belong to things that float.** A panel or card rests on its edge with no shadow.
   Flyouts, menus and dialogs are raised (`SurfaceRaised`) and cast the `Floating` shadow; an item
   being dragged casts `Raised`.
6. **Dialogs dim the window.** A modal draws the `Scrim` behind it. The command palette, which is
   a tool rather than a question, does not.
7. **Focus is for the keyboard.** The focus ring (`FocusRing`, the accent) appears when focus
   arrives by keyboard, never on a click. Hover and press are translucent overlays (`Hover`,
   `Pressed`) the framework draws over any interactive element; over a selected one, hover is
   half strength.
8. **Disabled is one opacity.** A disabled element draws at `Theme::DisabledOpacity` (0.45) and
   keeps the arrow cursor.
9. **Nothing shifts.** A state change never changes a box's size. Borderless variants — `Ghost`
   buttons, `Bare` fields — keep the border's width, so switching variant does not move content.
10. **Everything a control is tall, is one height.** Buttons, fields, pickers, segmented controls
    and collection rows share the control height of their size, so they line up beside each
    other.
11. **Motion has a reason and a token.** Every animation names a `UI::Motion` duration, and under
    reduced motion lands at once. Nothing loops except a loading indicator (a spinner or an
    indeterminate progress bar or ring), which holds still under reduced motion.
12. **Windows are opaque.** Frost is for floating layers only, and only when the user turns on
    frosted layers.

## Colour roles

Dark and Light are the built-in themes. Translucent roles are white (dark) or black (light) at the
alpha shown, so they sit on any surface.

| Role | Dark | Light | Use |
|---|---|---|---|
| `Background` | `#0f0f11` | `#f6f6f7` | The window |
| `Surface` | `#161618` | `#ffffff` | Panels, cards, lists, the app bar |
| `SurfaceRaised` | `#1d1d21` | `#ffffff` | Flyouts, menus, dialogs |
| `SurfaceMuted` | white α14 | black α10 | Neutral fills: buttons, fields, chips |
| `Text` | `#ececee` | `#18181b` | Body text and icons |
| `TextSecondary` | `#a9a9b0` | `#52525b` | Labels, captions, section titles |
| `TextMuted` | `#7c7c84` | `#71717a` | Placeholders and hints — never what must be read to act |
| `Border` | white α28 | black α28 | Dividers |
| `BorderSubtle` | white α16 | black α16 | All component outlines |
| `BorderStrong` | white α90 | black α112 | Opt-in stronger outlines, not a component default |
| `Accent`, `AccentSubtle`, `AccentForeground` | per accent | per accent | The accent, as a tint, and the text on it |
| `Success` | `#4ade80` | `#15803d` | |
| `Warning` | `#fbbf24` | `#b45309` | |
| `Danger` | `#f87171` | `#dc2626` | |
| `Info` | `#60a5fa` | `#2563eb` | |
| `Hover` | white α12 | black α9 | Overlay under the pointer |
| `Pressed` | white α18 | black α14 | Overlay while pressed |
| `Selection` | white α24 | black α16 | Selected rows, the active segment |
| `FocusRing` | the accent | the accent | Keyboard focus; kept at 3:1 against `Background` |
| `Scrim` | black α140 | black α82 | Behind a dialog |
| `ControlTrack` | white α40 | black α36 | A switch's off track |
| `ControlThumb` | `#a9a9b0` | `#71717a` | A switch's thumb on the off track |

## Accents

`UI::Settings::SetAccent` colours both built-in themes; `Orange` is the default. Each accent is
tuned per theme so `AccentForeground` keeps 4.5:1 on it. An app's own theme keeps the accent it
was authored with unless it sets `FollowsAccent`.

`UI::Settings::SetCustomAccent` takes any colour instead, saved as `"#RRGGBB"`. It is not tuned:
the fill is the same in both themes, `AccentSubtle` is that fill at the presets' opacity, and
`AccentForeground` is white or a deep shade of the fill, whichever contrasts more. `FocusRing` is
the fill moved toward black or white until it has 3:1 against `Background`, so a pale or dark
accent still shows focus. Choosing a preset again clears it.

| Accent | Dark fill | Dark foreground | Light fill | Light foreground |
|---|---|---|---|---|
| `Neutral` | `#ececee` | `#18181b` | `#18181b` | `#ffffff` |
| `Blue` | `#2563eb` | `#ffffff` | `#2563eb` | `#ffffff` |
| `Violet` | `#7c3aed` | `#ffffff` | `#7c3aed` | `#ffffff` |
| `Green` | `#22c55e` | `#05210f` | `#15803d` | `#ffffff` |
| `Amber` | `#f59e0b` | `#1f1300` | `#b45309` | `#ffffff` |
| `Orange` | `#f97316` | `#1f0d00` | `#c2410c` | `#ffffff` |
| `Coral` | `#f26b5b` | `#230805` | `#d1432f` | `#ffffff` |
| `Rose` | `#e11d48` | `#ffffff` | `#e11d48` | `#ffffff` |

## Shape and elevation

| Radius | Design px | Use |
|---|---|---|
| `Control` | 6 | Buttons, fields, chips; rescaled per component size |
| `Panel` | 10 | Flyouts, menus, lists, cards |
| `Surface` | 12 | Dialogs |

Radii scale with the font through `Theme::Sp` and are zero when rounded corners are off.

| Elevation | Dark | Light | Use |
|---|---|---|---|
| `None` | — | — | Everything resting on the window |
| `Raised` | black α56, blur 8, y 2 | black α16, blur 6, y 2 | Something being dragged |
| `Floating` | black α64, blur 16, y 4, spread −2 | black α24, blur 16, y 4, spread −4 | Flyouts, menus, dialogs |

## Size, space and type

| Size | Control height | Padding (h × v) | Gap |
|---|---|---|---|
| `Small` | 24 | 6 × 2 | 4 |
| `Medium` | 28 | 8 × 4 | 6 |
| `Large` | 32 | 10 × 6 | 8 |

Spacing, in design px: `XXS` 2, `XS` 4, `S` 6, `M` 8, `ML` 10, `L` 12, `XL` 16, `XXL` 24, `XXXL` 32.
Inside a control use `S`–`M`; between related controls `M`; between groups `XL`; between
sections `XXL`–`XXXL`.

Type, as multiples of the font size: `Caption` 0.75, `Small` 0.85, `Compact` 0.92, `Body` 1,
`Large` 1.15, `Title` 1.25. Code and paths use `Theme::MonoFontFamily()`.

All of it is in design pixels at a 14 px font and scales with the user's font size.

## Motion

| Token | ms | Use |
|---|---|---|
| `Hover` | 100 | A reveal that follows the pointer |
| `State` | 120 | A control changing value: checked, toggled, reordered |
| `Enter` | 120 | A popup, flyout or page arriving |
| `Dialog` | 140 | A modal arriving |
| `Exit` | 100 | Anything leaving |
| `Expand` | 120 | Content growing, shrinking or crossfading, themes included |

Floating layers grow in from `Motion::EnterScale` (0.96). `UI::Settings::SetMotionPreference`
picks `System`, `Full` or `Reduced`; under reduced motion every animation, hover fade, smooth
scroll and layout transition lands at once.

## Chrome

A component paints through `components/chrome.h`:

- `EdgeColor(Edge::Quiet | Edge::Control)` and `DividerColor()` for edges and hairlines.
- `FillFor(Emphasis)` for a filled control: `Neutral`, `Accent`, `Danger`, `Outline` or `Quiet`.
  It returns the fill, the content colour and the edge together, so they cannot disagree.
- `ContentOn(fill)` for text and glyphs on a fill the component did not get from `FillFor`.
- `FieldFrame(size, FieldStyle)` for anything that holds a value: text fields, the editor, picker
  triggers.
- `Surface(SurfaceRole::Panel | Floating | Dialog)` for a container that is a surface.
- `DrawStateOverlays` for the hover and press overlays over a part painted by hand.

## Checklist

For a new component, or a change to one:

- [ ] Paints only through `Chrome` and `ColorToken` roles; no literal colours.
- [ ] Sizes from `ComponentSize`; one-line controls are the control height.
- [ ] Animations name a `UI::Motion` token; the component works under `--reduced-motion`.
- [ ] Reachable and operable by keyboard; the focus ring shows for keyboard focus only.
- [ ] Disabled, selected, hover and pressed states follow the rules above.
- [ ] Shown in `examples/Gallery` in each state, and screenshotted in Dark and Light.
