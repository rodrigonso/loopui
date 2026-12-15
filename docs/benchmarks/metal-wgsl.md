# Metal quad shading and clipping on Apple M1

On macOS 26.6.2 with Xcode 27.2, computing clip coverage **after** shading
reduced median GPU time in all 48 paired comparisons with the original WGSL.
The only shader change between the WGSL builds was the order of work in
[`quad_coretext.wgsl`](../../loopui/platform/renderer/shaders/quad_coretext.wgsl).
This does not change the Windows fragment entry points.

## Results

GPU milliseconds per frame, median of six run medians. The last column compares
clip-last with handwritten Metal. These are offscreen Metal command-buffer
timings, not display latency or frame rate.

| Scale | Controls scene | Handwritten | WGSL | Clip-last | vs. handwritten |
|---|---|---:|---:|---:|---:|
| 1x | Core | 0.1410 | 0.1460 | 0.1420 | +0.71% |
| 1x | Frosted dialog | 0.6225 | 0.6550 | 0.6260 | +0.56% |
| 1x | Feedback | 0.1285 | 0.1325 | 0.1290 | +0.39% |
| 1x | Stress, 50 cards | 0.2630 | 0.2660 | 0.2620 | -0.38% |
| 2x | Core | 0.8495 | 0.8720 | 0.8510 | +0.18% |
| 2x | Frosted dialog | 2.7185 | 2.8105 | 2.7320 | +0.50% |
| 2x | Feedback | 0.6175 | 0.6810 | 0.6235 | +0.97% |
| 2x | Stress, 50 cards | 0.5210 | 0.5345 | 0.5220 | +0.19% |

The [raw run results](metal-profile.csv) contain 144 measurements covering
69,120 timed frames. Each row records one `perf` report, not individual frames.
Draw calls, instances and path triangles are totals over 480 frames and matched
across variants for every scene and scale.

In a separate visual check, both WGSL builds matched handwritten Metal at
zero pixel tolerance in 48 captures each (138,240,000 pixels per build).
With reduced motion enabled, the captures covered all nine Controls pages
plus multilingual text with emoji, an open picker and a frosted dialog.
The scale/theme combinations were 1x dark, 1.5x light, 2x dark and 2x light.

## Reproducing the timings

Use separate Release builds of `0708c33` (handwritten), `2e829ea` (WGSL)
and `2e829ea` with this commit's `quad_coretext.wgsl` (clip-last). Save the
[harness commands](metal-wgsl.txt) outside the checkouts when testing older
revisions. Run from each checkout's root:

```sh
./tools/build.sh Release --release-harness --target Controls --target LoopUICli
```

For one run, set `script` to the absolute path of the saved commands and
`scale` to `1` or `2`. Use a fresh data directory each time.

```sh
(
    set -e
    build="$PWD/build/cmake/macos-arm64"
    cli="$build/harness/Release/loopui"
    app="$build/tests/controls/Release/Controls.app/Contents/MacOS/Controls"
    "$cli" --session metal-profile start "$app" --data-dir "$(mktemp -d)" \
        --size 1280x800 --theme dark --scale "$scale" --clock 2026-01-15T09:30
    trap '"$cli" --session metal-profile stop' EXIT
    "$cli" --session metal-profile run - < "$script"
)
```

Run the variants sequentially in all six possible orders, one order per round.
Use that order at both scales, starting with 1x in odd rounds and 2x in even
rounds. The CSV preserves execution order. Each scene warms up for 120 frames
before resetting counters. Motion stays enabled during timing.
