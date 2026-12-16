# LoopShader on Apple M1: `f661758` vs `3dd6795`

The new Liquid Glass demo substantially reduced GPU time. Two smaller costs
are worth investigating on other hardware: Frost spends more CPU time opening
Metal render encoders, and app shaders now reconstruct UV coordinates per
fragment. These measurements predate the Gallery changes in `2b7cfd2` and
`f53bd14`. They do not cover Aurora, Holographic Card, Retro CRT or D3D11.

## Results

Median GPU milliseconds per frame at 2x. Each value is the median of six
run medians. Lower is better.

| Scene | `3dd6795` | `f661758` | Change |
|---|---:|---:|---:|
| Controls, frosted dialog | 2.3095 | 2.0370 | -11.8% |
| Gallery, clear glass | 3.0580 | 2.4510 | -19.8% |
| Gallery, prism | 3.9660 | 2.6515 | -33.1% |
| Gallery, default glass | 4.4020 | 2.7445 | -37.7% |
| Gallery, frosted glass | 8.3220 | 2.4905 | -70.1% |
| Photo, neighboring effect off | 1.8120 | 1.8470 | +1.9% |
| Spectrum, neighboring effect off | 1.0335 | 1.1110 | +7.5% |

These are whole-scene times, not individual GPU pass timings. Glass moved
from an 880x350 canvas to a 316x178 panel with scaled Kawase passes. In
Photo Studio the new panel was offscreen, so the faster page did not mean
the photo filter itself got faster. No new shader pipelines or intermediate
textures were allocated on `f661758` during the warmed measurement windows.

## Regression probes

**Frost CPU time.** The old path ran multiple dispatches in a single compute
encoder. The new path opens a render encoder per intermediate output. In the
[instrumented 2x dialog](probes/phases.csv), render encoders rose from 2 to
11, creation time from 15.2 to 64.5 microseconds, and total CPU time from
164.5 to 213.5 microseconds. The plain dialog stayed at one render encoder.
[Reducing blur passes](probes/count.csv) lowered CPU time but increased GPU
time at 2x and changed pixels. Keep the current quality as the baseline.

**UV interpolation.** The [diagnostic patch](probes/uv.patch) interpolates
unit coordinates from the vertex stage instead of dividing local coordinates
by the quad size per fragment. On a [standalone 880x350 canvas](probes/canvas.csv)
at 2x, Spectrum fell from 0.331 to 0.307 ms (6/6 rounds faster), and Photo
from 1.049 to 0.9865 ms (5/6). The [captured pixels](probes/changes.csv)
matched `3dd6795` for both shaders and differed from `f661758` by at most
one 8-bit channel level.

The patch is **not applied**. For a Windows comparison, save the patch
outside the checkout, switch to `f661758` and run `git apply --check <path-to-uv.patch>`.
Use a named shared ABI flag instead of the experimental `0x8000` bit before
shipping. Check ordinary quads, cropped images, scaled intermediate passes
and clipped backdrops as well as the two measured shaders.

**Build cost.** In-memory translation of the 11 outputs rose from 1.51 to
1.96 ms. Most of that difference was in the five effects whose inputs
changed, not the six common shaders. Combined embedded Metal libraries grew
from 77,079 to 79,440 bytes. The core metallib alone excludes built-in effects.

## Reading the data

Apple M1, macOS 26.6.2, Xcode 27.2, Release full LTO, battery power with Low
Power Mode off. Runs alternated build order at 1x and 2x. Offscreen GPU
timestamps exclude display presentation. Timed runs used no validation layer.

| Run | Raw reports | Summary | Warm-up / timed frames per row |
|---|---|---|---|
| Controls, 1280x800 | [CSV](controls.csv) | [CSV](controls-summary.csv) | 120 / 480 |
| Gallery, 1360x860 | [CSV](gallery.csv) | [CSV](gallery-summary.csv) | 60 / 240 |
| Gallery, adjacent effect disabled | [CSV](isolated.csv) | [CSV](isolated-summary.csv) | 60 / 240 |

The main runs cover 311,040 timed frames. Raw work counters are totals per
row. Summary draw counts, passes, snapshots, pixels and surface reuses are per
frame. Texture bytes include idle pooled textures, not driver overhead.
Blank fields mean unavailable counters. Intermediate revisions: `0708c33`
handwritten Metal, `4931aa0` master, `8d925ce` scaled captures and FP16,
`8520d9f` built-in Frost, `024cdcd` built-in Liquid Glass.

The separate probes cover 155,520 timed frames. `old` = `3dd6795`,
`scaled` = `8d925ce`, `latest` = `f661758`, `uv` = `f661758` plus the patch. Phase and
pass-count timings are in **microseconds**; `create` is included in
`beginEncoder`, `submit`, `endFrame` and `cpu`. Do not sum those columns.
[Gallery probe](probes/gallery.csv) and canvas timings are in **milliseconds**.

All 48 non-frost Controls captures matched exactly. In the eight Frost
comparisons, 152 pixels changed by more than four channel levels.
[Capture comparisons](visual.csv) · [Pixel deltas](pixels.csv) ·
[Translation timings](translate.csv) · [Embedded sizes](payload.csv)
