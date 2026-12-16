# LoopShader: UV interpolation and blur banding on Apple M1

**Keep interpolated UVs. Investigate 1x Frost next.** Interpolation restored
Spectrum to its [original performance](../metal-f661758/README.md). The blur
fix removed the bands at radius 28, but it also increased the cost of the
standard frosted dialog at 1x. These are Metal results, not D3D11 measurements.

## What changed

Median GPU milliseconds per frame. `7c5d168` is the baseline before both
changes, `f6acaf5` changes only UV interpolation, and `b6246e5` adds the
blur fix. All rows are 2x except where marked.

| Scene | Before | UV only | UV + blur |
|---|---:|---:|---:|
| Spectrum, standalone canvas | 0.3295 | 0.3060 | 0.3040 |
| Photo, standalone canvas | 1.0380 | 1.0230 | 0.9795 |
| Controls, frosted dialog **1x** | 0.4315 | 0.4285 | 0.5285 |
| Controls, frosted dialog 2x | 2.0195 | 1.9220 | 1.9370 |
| Gallery, Frosted Glass (radius 22) | 2.4680 | 2.3875 | 2.3320 |
| Gallery, maximum blur (radius 28) | 2.4425 | 2.3780 | 2.3680 |
| Gallery, Aurora | 3.1980 | 3.1035 | 3.1515 |
| Gallery, Holographic Card | 2.3825 | 2.3445 | 2.3155 |
| Gallery, Retro CRT | 2.2920 | 2.2805 | 2.2585 |

The [standalone canvas](canvas-summary.csv) removes neighboring previews and
Gallery UI. Photo and Spectrum matched the original `3dd6795` captures at
both scales. The 2x Spectrum baseline at that revision was 0.3050 ms.
Gallery timings include other visible examples; compare the [isolated
scenes](isolated-summary.csv) before attributing a change to one shader.

## Follow-up for Windows

1. **Profile the Controls frosted dialog at 1x and 2x.** The [blur planner](../../../loopui/ui/effects.cpp)
   increased shader passes from 7 to 9 at 1x and 9 to 11 at 2x. At 1x the
   GPU cost rose 22.5% (0.097 ms) in the comparison with `7c5d168`, slower
   in all six rounds. At 2x the GPU results were mixed. CPU time rose from
   0.1615 to 0.1760 ms at 1x and 0.2045 to 0.2185 ms at 2x. The separate
   [Metal trace](phases.csv) shows two extra render encoders per frame.
   No new pipelines or intermediate textures were allocated after warm-up.
2. **Preserve the high-radius fix.** Run `Renderer_Blur_HighRadiusFadesWithoutEchoes`
   and check the Gallery's Liquid Glass over the lettering at 2x, refraction
   40, blur 28 and highlight 0.60. The planner now uses six blur passes
   instead of four in that scene. Compare [before](f6acaf5-glass.png) and
   [after](b6246e5-glass.png) before changing pass counts.
3. **Check the sun in Retro CRT and VHS at 2x.** With the UV change, 318
   pixels on one row differed by more than 16 channel levels in each preset.
   The unfiltered Sunset differed by at most one level. The blur change did
   not alter either filtered capture. Compare [before UV](7c5d168-crt.png)
   and [after UV](f6acaf5-crt.png). The cause of this difference is unconfirmed.

## Measurements and raw data

2026-12-16, Apple M1, macOS 26.6.2, Xcode 27.2, battery power with Low Power
Mode off. Release full LTO, offscreen command-buffer timings, not display
latency. Six rounds per scene and scale with rotating build order. Summary
values are medians of the six per-run statistics. Negative timing deltas
mean faster. The main runs and separate phase probes total 518,400 frames.

| Workload | Warm-up / timed frames per run | Data |
|---|---:|---|
| Controls, 1280x800 | 120 / 480 | [Raw](controls.csv), [summary](controls-summary.csv), [harness commands](controls.txt) |
| Gallery, 1360x860 | 60 / 240 | [Raw](gallery.csv), [summary](gallery-summary.csv) |
| Gallery with neighboring effects disabled | 60 / 240 | [Raw](isolated.csv), [summary](isolated-summary.csv) |
| Standalone 880x350 canvas | 120 / 480 | [Raw](canvas.csv), [summary](canvas-summary.csv) |
| Instrumented Controls dialogs, reduced motion | 120 / 480 | [CPU and GPU phases](phases.csv) |

Run `controls.txt` with `loopui run -` in a fresh harness-enabled Release
Controls session at each scale, dark theme, motion enabled. For the original
benchmarked revisions, use the script from `74a735a` with the old Frost toggle. The `plain`
scene disables Frost after returning from Stress. In Gallery, `Image` skips
the photo filter, `Blank` skips Spectrum and glass, and `Spectrum` skips glass.

Raw counters cover each timed window. Summary draw counts, passes, snapshots,
pixels and reuses are per frame. Texture bytes include idle pooled textures.
Empty fields mean unavailable counters. Phase timings are **microseconds**;
`create` is part of `beginEncoder`, `submit`, `endFrame` and `cpu`. Do not
sum nested fields. Additional references: `4931aa0` (master) and `0708c33`
(handwritten Metal).

[Controls comparisons](visual.csv) · [Frost pixel deltas](controls-pixels.csv) ·
[Gallery and canvas pixel deltas](shader-pixels.csv) · [Isolated pixel deltas](isolated-pixels.csv) ·
[In-memory translation timings](translate.csv) · [Embedded shader sizes](payload.csv)
