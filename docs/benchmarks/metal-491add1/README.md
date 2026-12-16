# Metal renderer benchmarks at `491add1`

On Apple M1, both runs showed faster dialogs but slower ordinary quads.
The table compares median GPU time at `491add1` with `e025cf9` **within
each run**. Negative means faster. The second run used AC power with Low
Power Mode off. These are offscreen Metal timings, not Windows D3D11 results.

| Controls scene | First 1x | AC 1x | First 2x | AC 2x |
|---|---:|---:|---:|---:|
| Core | +11.35% | +9.44% | +6.80% | +6.74% |
| Feedback | +2.29% | +3.89% | +8.12% | +4.46% |
| Stress | +2.10% | +2.58% | +3.45% | +1.87% |
| Plain dialog | -10.90% | -11.60% | -10.65% | -10.59% |
| Frosted dialog | -17.06% | -16.82% | -13.46% | -12.64% |

## What changed

The spinner change reduced CPU work on Core, but adding `ShadingTypeRingArc`
to the [shared quad shader](../../../loopui/platform/renderer/shaders/quad_ps.wgsl)
also affected scenes without spinners. Removing only that branch improved
median GPU time in 23 of 24 paired Feedback and Stress measurements with
matching pixels and draw counts. Moving the branch last did not consistently
recover the loss. Register pressure was not measured. A dedicated ring shader
is a candidate to benchmark, not a verified fix.

The flat-fill and direct-downsampling changes improved dialog performance.
All 56 captures at `491add1` matched the spinner revision at zero tolerance.

## Data and method

macOS 26.6.2, Xcode 27.2, Release LTO, Controls at 1280x800. Each run rotated
six builds through six rounds at both scales: handwritten Metal (`0708c33`),
prior WGSL (`e025cf9`), compiler changes (`cfed68e`), GPU spinner (`703edfc`),
flat fills (`f2f32dd`) and direct downsampling (`491add1`).

Each row of the [first run](perf.csv) and [AC rerun](491add1-ac-raw.csv)
records one 480-frame report after 120 warm-up frames, for 172,800 timed
frames per run. The [first-run summary](summary.csv) and [comparison](491add1-ac-comparison.csv)
use the median of six reports per scene, scale and revision.

The workload used the [original harness commands](../metal-wgsl.txt) with
these additional commands for the plain dialog, in the same session:

```text
click --in page_nav --text Core --wait
click frost --wait
click open_dialog --wait
assert dialog
wait --frames 120
perf --reset
wait --frames 480
perf --top 0
```

Additional data: [spinner isolation](isolated.csv) (`control` removes the
ring branch; `late` moves it last), [pixel comparisons](visual.csv) and
[in-memory WGSL to Metal translation times](translate.csv) in microseconds.
