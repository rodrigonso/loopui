# UI composition contract

Rules for LoopUI's own components. To use them, see [Building UI](ui.md#components).

## Where to open a scope

**Would an app replace this content while keeping the component's behaviour?** If so, expose the smallest
region that lets it: one tab, not the whole bar. The app draws what is inside. The component keeps
layout, input, focus, accessibility and animation, and gives the context needed to draw, such as
selected or collapsed, during the scope.

## Public API

- **Primitives** are flat: `UI::Text`, `UI::BeginContainer` / `UI::EndContainer`. **Everything else** is in
  `UI::<Component>::`.
- Name a scope `Begin<Region>` / `End<Region>`, its one-call form `Build<Region>`, and its types
  `<Region>Options` / `<Region>Result`. The component itself has no region name. Repeated content is
  `Item`; affixes are leading and trailing.
- Arguments go **ID, state, model or value, options**. Per-frame data goes in `Params`, configuration
  in `Options` (never raw `ElementOptions`) and output in `Result`, deriving `ElementResult`.
- `State` is opaque, with `MakeState` and `ReleaseState`, and only for state that persists.
- `Build*` calls its public `Begin*` / `End*`, so default and custom content behave alike and can mix.

## Scope lifecycle

- Every `Begin*` needs its `End*`, **even when closed**. Only the content is conditional, on `AcceptsContent`.
- `Begin*` returns `Element&` if the element always exists, otherwise `void`. `End*` returns the result.
- Neither advances an iterator or opens another scope.
- Scopes add no persistent state, heap allocations or layout passes. IDs stay stable when items are
  reordered, clipped or virtualized.

## Content still without a scope

- MenuBar and DropdownMenu triggers.
- An overlay region in TextEditor.

## Review checklist

- [ ] Scopes, names, argument order and results follow this contract. New scopes are in
      [Component scopes](ui.md#component-scopes).
- [ ] Default and custom content are tested, separately and mixed, as are closed states and invalid nesting.
- [ ] Keyboard, focus, disabled state, capture and IDs are checked with the [harness](harness.md).
- [ ] It is built from `UI::Chrome`, `ColorToken` and `UI::Motion`, following the
      [design rules](styling.md#design-rules). Both themes, small and large sizes, square and round
      corners, display scales of 125% and 150%, and reduced motion look right.
- [ ] It is in `tests/options_tests.cpp`, which fails for any option without an effect.
- [ ] It is in the gallery, `tests/controls` and the docs.
