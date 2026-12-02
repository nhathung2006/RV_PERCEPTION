# Task 2 — OSNet runtime and crop

Implemented IReId factory backend in src/reid/osnet_rknn.cpp and host rejection stub; CPU color conversion/crop/bilinear resize and output feature validation in person_crop.cpp. Model was copied from the exact user source folder; SHA-256 AC226872A5FB161A7BEB4DC2D00A21AC52E4B5FB89F6F417D8CD9943B24C5CF1. Existing YOLO model unchanged.

TDD RED: python verification/integration_work/run_reid_test.py failed because person_crop.cpp/osnet_rknn.cpp did not exist (feature absent).
TDD GREEN: same command succeeded: reid: 14 behavior groups passed. Later added feature dimension/NaN cases; final full validation pending.

Behavior tested: original RGB stride/channels, exact crop output dimensions, clipping/degenerate/small ROI, bilinear interpolation instead of nearest, NV12 full/limited range and chroma, truncated input, unit embedding norm and zero feature rejection; host factory refuses fake inference.

Runtime validates shape/type/stride/quantization, owns context/buffers with RAII, syncs memory, warms up, dequantizes actual output then L2-normalizes. Supports flat512 and explicit NHWC/NCHW 1x1x512 output layouts; unknown layouts throw. RKNN-facing code still needs syntax compile and hardware validation. No board inference claimed.

Ruling: initial implementation uses portable precomputed-axis CPU bilinear resize, eliminating an unverified OpenCV dependency on the current host/SDK. Benchmark/tune on target before promising FPS; RGA or SDK OpenCV remains later optimization.

## Review corrections

Confirmed logical FP32 attrs cannot establish zero-copy physical output. ABI simulation RED failed at binding with the old logical descriptor. Fixed to query native NHWC then native default; bind/decode the identical validated descriptor; no logical fallback. Runtime fails explicitly if target SDK has neither native query. Flat native vectors accept UNDEFINED spatial format; 4D paths require explicit NHWC/NCHW. NCHW uses width pitch and logical height, not write-only h_stride. Source byte checks use uint64 plus SIZE_MAX bounds on 32-bit target.

Additional RED: expanded simulated backend rejected valid UNDEFINED-format native vectors before the format fix. Expanded GREEN covers native INT8 NHWC, padded NCHW with poison bytes, flat UINT8, flat FP32 and fallback query, and validates .6/.8 output features and cleanup. This is an ABI simulator, not real inference.
