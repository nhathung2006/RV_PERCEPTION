# YOLOv8s + ByteTrack + OSNet

## Thành phần

- YOLOv8s RKNN INT8 hiện có: RGB320x320, nearest letterbox padding127, sáu head DFL/class. Trọng số giữ nguyên.
- ByteTrack: core C++ từ `G:\LUMI\tracker\ByteTrack-main\ByteTrack-main\deploy\ncnn\cpp`. Chạy CPU, Kalman/LAPJV và association hai lượt; không export/convert INT8.
- OSNet x0.25 MSMT17 RKNN INT8 từ `G:\LUMI\rv1106\object detection\luckfox_rv1106_setup\models\osnet_x025_msmt17_rv1106_int8.rknn`. RGB width128 x height256, feature512; mean/std nằm trong RKNN.

Mục tiêu là giữ ID qua che khuất ngắn trong cùng camera. Sau timeout, người xuất hiện lại nhận ID mới. Không có gallery dài hạn hoặc Follow/điều khiển robot.

## Chạy

Build theo README với ARMv7/uClibc và `librknnmrt.so` đúng SDK. Không cần NCNN/TensorRT hay OpenCV cho core tracker/bản crop CPU này.

```sh
sh scripts/build_rv1106.sh
sh scripts/run_track.sh 60 > tracks.jsonl
# Đối chứng không dùng OSNet:
./build/rv1106/vision_stream --config configs/rv1106_bytetrack.json --seconds 60
# Detect-only:
sh scripts/run_detect.sh 60
```

`run_track.sh` chọn `configs/rv1106_bytetrack_reid.json`. Model nạp một lần trước camera; lỗi model/tensor/NPU làm dừng rõ ràng, không tự chuyển thuật toán. Config cũ `rv1106.json` tiếp tục detect-only.

## Luồng dữ liệu

YOLO trả bbox pixel ảnh gốc; adapter không scale/undo letterbox lần hai. Giữ detection từ0.1; high>=0.5, new>=0.6. Low chỉ nối active track chưa ghép, không sinh ID hoặc học feature.

High detection được crop từ ảnh camera gốc, clip biên, resize bilinear128x256 RGB. ROI nhỏ hơn16x32 bỏ ReID nhưng vẫn được xét tracking. NV12 chuyển RGB theo stride/range/matrix của FrameView một lần mỗi frame cần feature. Không normalize input lần nữa.

OSNet output được giải lượng tử theo metadata và L2-normalize. Core xét feature trước assignment, kết hợp motion gate, IoU/cosine và EMA; thiếu feature dùng quy tắc IoU bảo thủ. Không lấy cosine làm tracking_score.

Runtime yêu cầu SDK hỗ trợ query native output (ưu tiên NHWC, sau đó native mặc định) và layout được xác minh.
Nếu firmware không cung cấp metadata native tương thích, chương trình báo lỗi trước khi mở camera; không dùng logical FP32 metadata để đoán buffer native. Cần kiểm tra yêu cầu này trên SDK/board đang dùng.

Frame metadata chuyển từ Perception vào ITracker. Timeout mất dấu1500ms theo capture_monotonic_ms; nominal_fps9 để chuẩn hóa bước Kalman. Frame ID được phép nhảy; timestamp phải tăng. Khi đổi độ phân giải phải reset tracker; reset không tái sử dụng ID trong cùng instance/session.

Validator giới hạn `lost_timeout_ms * nominal_fps / 1000 <= 256` để chặn cấu hình gây hàng triệu bước dự đoán trong một frame. Các bước được chấp nhận vẫn dùng thời lượng thực, không tự cắt ngắn thời gian mất dấu.

## Output

Schema v1 vẫn giữ tâm chuẩn hóa. Track được quan sát có ID thật/status tracking; lost có center=null, detection_confidence=null; quá timeout bỏ khỏi output. tracking_score vẫn null. Source là bytetrack/bytetrack_reid. Không xuất bbox công khai hoặc lấy tâm dự đoán làm vị trí đã quan sát.

## API C++

```cpp
#include "rv_perception/config.h"
auto config = rvp::load_config("configs/rv1106_bytetrack_reid.json");
auto tracker = rvp::make_bytetrack_tracker(
    config.bytetrack, rvp::make_osnet_reid(config.reid_model, config.reid));
rvp::Perception pipeline(
    rvp::make_rknn_detector(config.detector_model, config.confidence, config.nms, config.padding),
    std::move(tracker));
// Gọi pipeline.process(frame, capture_frame_id, capture_monotonic_ms).
```

Giữ một instance cho cả phiên, tuần tự hóa lời gọi; FrameView phải còn sống trong thời gian process.

## Replay và kiểm tra

```sh
python scripts/run_host_tests.py --cxx g++
./build/host-direct/tracker_replay tests/fixtures/tracking_detections.jsonl
./build/host-direct/tracker_replay your_recording.jsonl --reid
```

Windows dùng đuôi.exe. Mỗi dòng input có image_width/image_height/frame_id/capture_monotonic_ms và detections chứa bbox_xyxy/confidence. `--reid` đọc trường embedding512 số đã ghi (hoặc null), không infer OSNet trên ảnh trống. Replay/synthetic features chứng minh logic association, không thay thế đánh giá danh tính trên video thực.

## Giới hạn xác minh

Bản tích hợp này được kiểm tra host và biên dịch phần RKNN với header đi kèm. Chưa cross-compile ARM, chạy hai model trên NPU/camera, hoặc đo IDF1/ID-switch/FPS của bản mới trên RV1106. Cần kiểm metadata tensor thật và video có nhãn để tune ngưỡng. Mốc9 FPS là giới hạn cấu hình, không phải kết quả benchmark.

Crop bản đầu dùng CPU bilinear portable. Nên đo crop/frame và latency p95; chỉ thêm SDK OpenCV/RGA hoặc lịch chạy ReID sau khi có kết quả đo và so feature. Chưa áp dụng số benchmark BoT-SORT lịch sử cho ByteTrack mới.
