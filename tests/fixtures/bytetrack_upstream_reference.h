#pragma once

#include <cstdint>
#include <vector>

namespace bytetrack_upstream_fixture {
struct Detection {
    float x1;
    float confidence;
};

struct ObservedTrack {
    std::int64_t id;
    float x1;
    float x2;
    float confidence;
};

// All boxes use y1=100, y2=200. Input boxes have width 50.
inline const std::vector<std::vector<Detection>> inputs = {
    {{100, .90f}, {300, .92f}},
    {{302, .88f}, {103, .84f}},
    {{106, .20f}, {304, .89f}, {500, .30f}},
    {{108, .92f}, {450, .55f}},
    {{305, .91f}, {111, .85f}, {450, .60f}},
    {{452, .70f}, {307, .88f}, {113, .87f}}
};

// Captured from BYTETracker(9, 30) built from the unmodified supplied
// ByteTrack-main/ByteTrack-main/deploy/ncnn/cpp snapshot. The build used a
// cv::Rect_ / cv::Scalar type shim and the project's vendored Eigen.
// Source hashes are in third_party/bytetrack/README.md. Reproduction commands
// appear in verification/bytetrack_implementation.md.
inline const std::vector<std::vector<ObservedTrack>> observed = {
    {{1, 100.000000f, 150.000000f, .90f}, {2, 300.000000f, 350.000000f, .92f}},
    {{1, 102.603302f, 152.603302f, .84f}, {2, 301.735535f, 351.735535f, .88f}},
    {{1, 105.387848f, 155.387848f, .20f}, {2, 303.591888f, 353.591888f, .89f}},
    {{1, 107.740189f, 157.740189f, .92f}},
    {{1, 110.618683f, 160.618683f, .85f}, {2, 305.073822f, 355.073822f, .91f}},
    {{1, 112.921463f, 162.921463f, .87f}, {3, 451.600006f, 501.600006f, .70f},
     {2, 306.715607f, 356.715607f, .88f}}
};
}
