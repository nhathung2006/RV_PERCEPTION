# ByteTrack C++ core

The tracker derives from the [FoundationVision/ByteTrack](https://github.com/FoundationVision/ByteTrack) NCNN C++ deployment in the supplied local snapshot at `G:/LUMI/tracker/ByteTrack-main/ByteTrack-main/deploy/ncnn/cpp`. The original MIT license is in [LICENSE](LICENSE). The following SHA-256 hashes identify the original source files in that snapshot.

| Original path | SHA-256 |
| --- | --- |
| `src/BYTETracker.cpp` | `0047c805608d9b7aa098c3e616363e7cd45f20f04fe251ef558a72ad8d58b3dc` |
| `src/STrack.cpp` | `b4eb9c5b2f6b403fee80581f3387fdacb6dc008a35b407082b292f840e6e440c` |
| `src/kalmanFilter.cpp` | `3efeac165a03955382cc157582f6e85173e264015dc5a1f70b0d2ff370df2fe6` |
| `src/lapjv.cpp` | `8714e7e1204d4daeb1349f3310ef73cf5dcd848e387664700d3370d0bd301157` |
| `src/utils.cpp` | `25907e02630e63d785f82a594700581f47c2c730c52e1355803a246728df8af2` |

The adapted driver retains the upstream high-score LAPJV association, low-score recovery, tentative confirmation, track birth, active/lost reconciliation, and duplicate suppression stages. It uses the upstream inclusive IoU convention. The Kalman model uses the same eight-dimensional state and noise at nominal cadence, with capture-time substeps and elapsed expiry. The dense Jonker–Volgenant solver has RAII buffers and checked assignment results.

The adapter supplies YOLOv8s pixel boxes, capture timing, and optional high-score appearance embeddings. The tracker compiles against C++17 and Eigen. The NCNN detector demo, visualization, and model files are outside this integration.
