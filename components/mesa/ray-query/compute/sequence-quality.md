# Matched sequence scoring

With FLIP_INCLUDE set to the directory containing FLIP.h, build flip-score. Supply at least two ordered pairs of distinct PNG files at matched ticks.

```sh
flip-score 1920 1080 --sequence-png 0.05 base-1.png trial-1.png base-2.png trial-2.png
```

The number after --sequence-png is a diagnostic pixel threshold in (0, 1]. Calibrate against a repeat baseline for the scene. It does not define visual equivalence. All images must share the same display transform, resolution and exposure. The tool decodes sRGB and evaluates LDR FLIP. It cannot confirm a camera path or tick from PNG content.

Each output row includes the mean, 99th percentile, peak, number above or equal to the threshold, and the darker and brighter subsets by linear luminance. The mean change is the mean absolute change in the FLIP error map from the preceding pair. Longest frames and coordinates record the longest consecutive run at one screen pixel so far. With sparse captures this counts samples. This measures screen-space persistence, not object-space motion or a temporal perceptual score. Inspect disocclusions and moving silhouettes separately.

The 2026-12-20 offline check used eight archived 1080p Falcon control and ridge v3 views at odd seconds 1–15. All means and peaks were zero. Pairing times 1/3 and 3/5 deliberately returned means 0.502352874 and 0.576745553. Realigning at 5/5 restored zero error. Those captures establish instrument behavior only.

The new page-residency CTest checks single-owner reacquisition, sharing between owners, duplicate keys, layer order, view serial changes and cleanup. Physical comparison requires the private Linux immutable-descriptor profile. Keep the initial queue-idle barrier. Verify both driver selection and counters before accepting any timing result.
