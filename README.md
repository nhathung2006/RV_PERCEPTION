# RV_PERCEPTION

**Camera Logi cắm laptop:** xem [hướng dẫn chạy live qua mạng](docs/live_network.md). Laptop gửi ảnh RGB tới kit `192.168.1.89`; `vision_receive` chạy YOLOv8s + ByteTrack + OSNet, laptop hiển thị ID và dấu tâm trên đúng ảnh đã gửi. Hướng dẫn có lệnh build native cho Ubuntu trên kit hiện tại và giải thích letterbox 640×480 → 320×320.

Project thị giác cho RV1106: **camera → YOLOv8s INT8 → ByteTrack + OSNet INT8 → ID và tâm chuẩn hóa `[cx, cy]`**.
Được tách và cấu trúc lại từ RV_VISION ngày 02/12/2026.

## Trạng thái bàn giao

- Đã có mã detector YOLO RKNN INT8, giải mã raw6/DFL/NMS, nhận ảnh RGB hoặc NV12, chuẩn hóa tâm và xuất JSONL.
- Đã kèm đúng model YOLO legacy mà runtime cũ sử dụng; chưa chuyển ngầm sang checkpoint `person_detection_811`.
- Đã thêm core ByteTrack C++ từ source gốc và OSNet x0.25 INT8. Chọn `bytetrack` hoặc `bytetrack_reid` qua config; xem [hướng dẫn tracking](docs/tracking/bytetrack_osnet.md).
- Cấu hình `configs/rv1106.json` vẫn là detect-only; `configs/rv1106_bytetrack_reid.json` bật pipeline đầy đủ. ByteTrack chạy CPU, YOLO/OSNet chạy NPU; không có model RKNN riêng cho ByteTrack.
- LightFC tiếp tục là backend giữ chỗ, chưa có model RKNN hoặc xử lý tracking.
- Bật `tracker.backend = "lightfc"` sẽ báo lỗi rõ ràng trước khi mở camera. Chỉ thêm một file RKNN chưa đủ để kích hoạt backend chưa được triển khai; xem `docs/lightfc_contract.md`.
- Không có Follow, chọn mục tiêu để đi theo, giữ khoảng cách, lệnh quay/tiến/lùi, motor, UART điều khiển hay Luvox.
- Đã kiểm tra core trên Windows và build native executable trên kit Ubuntu ARMv7. Kết quả NPU/camera và đo live được ghi riêng tại `verification/live_network/`; xem [hướng dẫn live](docs/live_network.md).

## Dữ liệu bạn nhận

Ví dụ minh họa cho một frame ảnh 640×480:

```json
{"schema_version":1,"session_id":"example-session","frame_id":120,"capture_monotonic_ms":15000.5,"image_width":640,"image_height":480,"coordinate_space":"image_normalized","coordinate_format":"center_xy","mode":"detect","tracker_status":"not_implemented","objects":[{"track_id":null,"class_name":"person","center":[0.3125,0.4166666666666667],"detection_confidence":0.95,"tracking_score":null,"status":"detected","source":"yolo"}]}
```

- `center[0]` là x/W; `center[1]` là y/H của tâm box đã đưa về ảnh camera gốc. Gốc trên trái; x tăng sang phải, y tăng xuống dưới.
- Tọa độ nằm trong `[0,1]`. Box giữ nội bộ để decode/tracking, không xuất ra giao diện công khai.
- Detect-only không thấy người: `objects: []`. Khi tracking, có thể còn object `lost` trong tối đa 1500ms: `center=null`, hết hạn thì xóa track.
- `capture_monotonic_ms` là thời điểm capture theo đồng hồ monotonic của board, không phải giờ UTC. Phía nhận cần cùng mốc đồng hồ hoặc cơ chế đồng bộ nếu truyền sang máy khác.

## Cấu trúc để đọc nhanh

```text
RV_PERCEPTION/
├── README.md
├── CMakeLists.txt
├── configs/rv1106.json            # Camera, model, ngưỡng, chế độ tracker
├── models/
│   ├── detector/                 # YOLO RKNN INT8 có sẵn
│   ├── reid/                     # OSNet x0.25 RKNN INT8, feature512
│   ├── lightfc/                  # Chưa có model; hướng dẫn bổ sung
│   └── manifest.json             # Phiên bản/checksum model
├── include/rv_perception/        # API C++ và kiểu dữ liệu
├── src/
│   ├── core/                     # Geometry, JSON, cấu hình, pipeline
│   ├── detector/                 # Runtime RKNN và decoder YOLO
│   ├── camera/                   # Camera V4L2, giữ frame mới nhất
│   ├── reid/                     # Crop RGB/NV12 và OSNet runtime
│   └── tracker/                  # ByteTrack CPU + LightFC giữ chỗ
├── apps/
│   ├── vision_stream.cpp         # Camera thật → JSONL
│   └── vision_replay.cpp         # Kiểm tra từ bbox đã ghi, không infer model
├── examples/                     # Ví dụ C++ và Python đọc dữ liệu
├── tests/                        # Kiểm tra core và fixture độc lập camera
├── scripts/                      # Build, chạy và kiểm tra
├── cmake/                        # Toolchain ARMv7/uClibc
├── docs/                         # Chuẩn output, tích hợp và LightFC
├── verification/                 # Kết quả kiểm tra đã thực hiện
└── third_party/                  # ByteTrack MIT, Eigen, JSON và RKNN API
```

## 1. Build trên máy tính để kiểm tra core

Cần C++17 và CMake 3.16 trở lên:

```sh
cmake -S . -B build/host -DRVP_BUILD_RV1106=OFF
cmake --build build/host
ctest --test-dir build/host --output-on-failure
```

Nếu có g++ nhưng chưa có CMake, dùng:

```sh
python scripts/run_host_tests.py --cxx g++
```

Trên Windows có thể truyền đường dẫn đầy đủ tới `g++.exe`. Không cần cài thư viện Python ngoài.
Build host không chạy được RKNN hoặc camera RV1106 và sẽ báo lỗi nếu yêu cầu inference thật.

## 2. Xem output ngay bằng dữ liệu ghi sẵn

Sau khi build host bằng CMake, trên Linux:

```sh
./build/host/vision_replay tests/fixtures/recorded_detections.jsonl
./build/host/vision_replay tests/fixtures/recorded_detections.jsonl | python examples/python_consumer.py
```

Build trực tiếp bằng script Python đặt executable ở `build/host-direct/`.
Trên Windows executable có đuôi `.exe`; với Visual Studio, CMake có thể đặt trong `Debug/` hoặc `Release/`.
Replay chỉ kiểm tra phép chuyển tọa độ và giao diện: **không phải chạy model hoặc chứng minh độ chính xác detect**.

## 3. Build và chạy trên RV1106

Dùng máy Linux có SDK Luckfox tương thích **ARMv7/uClibc**, CMake và thư viện RKNN của firmware.
Đặt đường dẫn thật trên máy build, ví dụ:

```sh
export RVP_TOOLCHAIN_PREFIX=/opt/luckfox/tools/bin/arm-rockchip830-linux-uclibcgnueabihf-
export RVP_RKNN_LIBRARY=/opt/luckfox/media/out/lib/librknnmrt.so
sh scripts/build_rv1106.sh
```

Hai đường trên là ví dụ, cần thay bằng vị trí SDK của bạn. Có thể đặt `RVP_SYSROOT` nếu toolchain yêu cầu,
và `RVP_RKNN_INCLUDE_DIR` để dùng header đúng SDK/firmware. Header kèm gói là từ nguồn cũ; không kèm cả SDK hoặc `.so`.

Chép project và binary ARM đã build sang board. Từ thư mục project trên board:

```sh
sh scripts/run_detect.sh 60 > detections.jsonl
# YOLOv8s + ByteTrack + OSNet (cần binary ARM và SDK tương thích)
sh scripts/run_track.sh 60 > tracks.jsonl
```

`60` là chạy 60 giây; `0` chạy liên tục. Mặc định camera `/dev/video14`, NV12 576×324, nhịp inference tối đa 9 FPS.
Chương trình không mở framebuffer và không tự dừng chương trình khác. Camera cần sẵn sàng cho ứng dụng truy cập.
Thông số thực được camera thương lượng sẽ đi vào output `image_width/image_height`.

V4L2 cần cung cấp timestamp capture dạng monotonic. Chương trình sẽ báo lỗi nếu camera chỉ cung cấp mốc thời gian không xác định;
không thay thời điểm capture bằng thời điểm đọc frame để làm dữ liệu trông mới hơn.

## 4. Ghép với project điều hướng

- **Cùng tiến trình C++:** link `rv_perception`, gọi `Perception::process()` bằng ảnh và timestamp do project của bạn cung cấp. Xem `examples/cpp_consumer.cpp`, `docs/integration.md`.
- **Tiến trình riêng:** đọc từng dòng JSON từ stdout của `vision_stream`. Log chẩn đoán/RKNN được chuyển sang stderr trong ứng dụng này. Xem `examples/python_consumer.py`.

Người nhận tự quyết định điều hướng từ tâm; project này không tính hoặc gửi lệnh chuyển động.

## Model và phụ thuộc

YOLO: `models/detector/yolov8s_lumi_320_rv1106_int8.rknn`, một class `person`, input RGB320×320,
nearest letterbox padding127, output sáu head INT8/UINT8 với scale/zero-point riêng.
Model kèm gói có head phẳng `[1,cells,channels]` (1600/400/100 cells, 1/64 channels); decoder hỗ trợ dạng này,
feature stride hợp lệ và các head NHWC/NCHW bốn chiều chuẩn. Bố trí blocked native khác sẽ bị từ chối thay vì đoán.
Việc nhận được metadata đúng chưa thay thế kiểm tra tensor và bbox trên board thật.

OSNet: `models/reid/osnet_x025_msmt17_rv1106_int8.rknn`, RGB128×256, ImageNet mean/std đã gộp trong model,
feature512 giải lượng tử và L2-normalize. ByteTrack lấy từ `G:\LUMI\tracker\ByteTrack-main\ByteTrack-main`,
không dùng checkpoint YOLOX-Nano; detector vẫn là YOLOv8s hiện có. Không thêm BoT-SORT.
Trọng số YOLO giữ nguyên file nguồn, xem `models/manifest.json` và `docs/provenance.md`.
JSON library giữ license tại `third_party/nlohmann/LICENSE`; header RKNN giữ thông báo của Rockchip trong file.
Không gán thêm license cho model hoặc mã nguồn riêng khi nguồn bàn giao chưa cung cấp điều khoản đó.
