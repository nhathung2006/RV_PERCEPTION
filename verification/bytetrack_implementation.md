# Task 1 report

## Integration

- Added the shared `TrackerFrameInfo`, `ITracker` update signature, `ByteTrackConfig`, and `IReId` interfaces in `include/rv_perception`. Updated the existing LightFC placeholder signature.
- Integrated the supplied NCNN deployment's C++ ByteTrack stages, eight-dimensional Kalman model, inclusive IoU, and dense LAPJV solver in `third_party/bytetrack`. The MIT license and SHA-256 hashes of the five input source files are in that directory.
- Added `src/tracker/bytetrack_tracker.cpp` as the bridge from existing YOLOv8s `Box` and capture metadata to the tracker. It calls the optional ReID extractor only on eligible high detections and preserves their order. Invalid features fall back to the appropriate IoU path. A feature count mismatch throws before tracking state changes.
- The core retains high-score assignment, low-score active recovery, tentative confirmation, new-track threshold, and active/lost reconciliation. Expiry is measured from the last observed capture and happens before prediction or reactivation. Removed tracks are discarded immediately. Reset clears motion, expiry, and frame validation state while retaining the session ID allocator.
- Association prioritizes valid appearance through cosine and 4D Mahalanobis gates, combines the accepted appearance and IoU costs, and checks ambiguity in both rows and columns. A plausible but ambiguous detection cannot produce a new ID. Embedding updates use normalized EMA on trusted high matches. Empty, rectangular, and all-forbidden costs pass through the checked assignment API.
- Variable-time prediction uses the upstream process noise computed at each substep's starting height, scaled by the substep duration. It retains the upstream equations at a unit step. The 4D gate computes `z = L^-1(detection - projected_mean)` with `projected_covariance = L L^T`. Its squared norm equals the standard Mahalanobis quadratic form and is compared against 9.4877.

## Verification

Tests were added before the factory implementation. Each RED command compiled a focused test translation unit and exited 1 at link with `undefined reference to rvp::make_bytetrack_tracker(...)`. The missing factory prevented executing the behavioral assertions at RED. Each GREEN build then linked the real adapter, Kalman, LAPJV, and lifecycle code with warnings treated as errors.

```powershell
$env:PATH = 'C:\Program Files\CodeBlocks\MinGW\bin;' + $env:PATH
$compiler = 'C:/Program Files/CodeBlocks/MinGW/bin/g++.exe'
$flags = @('-std=c++17', '-Wall', '-Wextra', '-Werror', '-Iinclude')
foreach ($testName in 'bytetrack', 'reid_association') {
    & $compiler @flags "tests/test_$testName.cpp" -o "build/test_${testName}_red.exe"
}
```

The following commands reproduce the GREEN builds and executions from the staging project root.

```powershell
$env:PATH = 'C:\Program Files\CodeBlocks\MinGW\bin;' + $env:PATH
$compiler = 'C:/Program Files/CodeBlocks/MinGW/bin/g++.exe'
$flags = @('-std=c++17', '-Wall', '-Wextra', '-Werror', '-Iinclude', '-Ithird_party/eigen', '-Ithird_party/bytetrack')
$sources = @(
    'src/core/geometry.cpp',
    'src/tracker/bytetrack_tracker.cpp',
    'third_party/bytetrack/BYTETracker.cpp',
    'third_party/bytetrack/STrack.cpp',
    'third_party/bytetrack/utils.cpp',
    'third_party/bytetrack/kalmanFilter.cpp',
    'third_party/bytetrack/lapjv.cpp'
)
foreach ($testName in 'bytetrack', 'reid_association') {
    & $compiler @flags "tests/test_$testName.cpp" @sources -o "build/test_$testName.exe"
    & "./build/test_$testName.exe"
}
```

The compiler and each executable exited 0.

```text
bytetrack: 5 scenarios passed
reid association: 5 scenarios passed
```

Plain scenarios covered detection order changes, low-only rescue, tentative confirmation, time-based loss/reactivation and expiry boundaries, frame ID jumps, metadata rejection and reset, empty/rectangular/forbidden assignments, and the upstream nominal Kalman update followed by irregular steps. ReID scenarios covered overlapping appearance crossings, missing feature indexing, low-confidence feature isolation, ambiguous match and birth suppression, and count/NaN handling. The ReID fixtures exercised deterministic association behavior with scripted embeddings. Identity accuracy and RKNN hardware behavior require separate evaluation.

## Review regressions

The same GREEN build and execution commands reproduced five runtime failures before their respective fixes. Each build exited 0 and its test executable exited 1 with the indicated assertion.

| Regression | Runtime RED output |
| --- | --- |
| Tentative confirmation ignored appearance | `FAIL: orthogonal high detection inherited the tentative ID through IoU` |
| IoU fallback overrode an appearance match | `FAIL: missing-feature fallback displaced the confident appearance match` |
| Deduplication discarded a distinct lost track | `FAIL: overlap deduplication erased a distinct lost identity` |
| Deduplication discarded a lost track with a missing feature | `FAIL: overlap deduplication erased a confirmed ID with missing appearance` |
| Factory accepted excessive prediction work | `FAIL: factory accepted a billion nominal FPS` |

Tentative ReID candidates now share motion and appearance gates with confirmed candidates, using the tentative cost limit. The suite verifies that tied tentative candidates neither confirm an ID nor consume IDs through duplicate births. The confirmed and tentative passes use LAPJV for confident appearance pairs before applying the missing-feature IoU fallback to the remaining rows and columns. Overlap deduplication preserves independently confirmed ReID IDs even if a feature is missing. The separate correlated 4D gate assertion confirms squared distances 3 and 12 against the 9.4877 limit.

The validator enforces a maximum of 256 nominal prediction steps across the configured loss interval. It uses the same nominal period as the predictor, and elapsed expiry precedes prediction. The direct factory test accepts 64 FPS at 4,000 ms and rejects a longer timeout and a billion FPS. Valid intervals with fractional nominal steps retain their full capture-time duration.

The final focused builds reused the GREEN commands above. Both builds and both executables exited 0.

```text
bytetrack: 8 scenarios passed
reid association: 9 scenarios passed
```

## Upstream lifecycle comparison

The captured fixture in `tests/fixtures/bytetrack_upstream_reference.h` compares six nominal 9 FPS frames against the unmodified local upstream C++ source. The test compares observed track IDs, xyxy coordinates, and detection confidence, including reordering, low-score rescue, a below-birth threshold detection, short loss and recovery, and tentative confirmation. It filters the project's additional lost observations. Elapsed-time expiry and irregular timing are exercised independently.

The reference command ran from the staging project root and both the compiler and executable exited 0. The SHA-256 values in `third_party/bytetrack/README.md` identify its source inputs.

```powershell
$env:PATH = 'C:\Program Files\CodeBlocks\MinGW\bin;' + $env:PATH
$compiler = 'C:/Program Files/CodeBlocks/MinGW/bin/g++.exe'
$upstream = 'G:/LUMI/tracker/ByteTrack-main/ByteTrack-main/deploy/ncnn/cpp'
& $compiler -std=c++17 -Ibuild/upstream_reference -Ithird_party/eigen "-I$upstream/include" `
    build/upstream_reference/reference.cpp "$upstream/src/BYTETracker.cpp" "$upstream/src/STrack.cpp" `
    "$upstream/src/utils.cpp" "$upstream/src/kalmanFilter.cpp" "$upstream/src/lapjv.cpp" `
    -o build/upstream_reference/reference.exe
& './build/upstream_reference/reference.exe'
```

The scratch `build/upstream_reference/opencv2/opencv.hpp` provided only the compile-time types used by the original tracker. Standard includes supplied the transitive includes expected by those C++ files.

```cpp
#pragma once
#include <algorithm>
#include <climits>
#include <iostream>
#include <map>
#include <vector>
namespace cv {
template<class T> struct Rect_ { T x, y, width, height; };
struct Scalar { Scalar(int, int, int) {} };
}
```

The scratch `reference.cpp` constructed `BYTETracker(9, 30)`, applied the six fixture input vectors as `Object` values `{{x1, 100, 50, 100}, 0, confidence}`, and printed `track_id`, `tlbr`, and `score` for each observation at six decimal places.
