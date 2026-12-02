# Nguồn thành phần

- ByteTrack core C++ từ `G:\LUMI\tracker\ByteTrack-main\ByteTrack-main\deploy\ncnn\cpp`; giữ MIT trong `third_party/bytetrack/LICENSE`, các thay đổi ở README của thư mục đó.
- Eigen header tree lấy từ `G:\LUMI\rv1106\RV_VISION\cpp\eigen3\Eigen`; giữ thông báo bản quyền trong từng file. Xem `third_party/eigen/NOTICE.md`.
- OSNet RKNN chép nguyên vẹn từ `G:\LUMI\rv1106\object detection\luckfox_rv1106_setup\models\osnet_x025_msmt17_rv1106_int8.rknn`; checksum và contract trong models/manifest.json. Runtime tham khảo rv1106_reid.h, không sao chép bridge BoT-SORT.

- Model YOLO: bản sao nguyên vẹn từ `G:\LUMI\RV_VISION\rv\models\yolov8s_lumi_320_rv1106_int8.rknn`.
  SHA-256 và hợp đồng model trong `models/manifest.json`. Đây là checkpoint legacy, không phải checkpoint 811.
- Decoder DFL/NMS, quản lý context RKNN và tiền xử lý CPU tham khảo `RV_VISION/cpp/rv1106_camera_yolo_probe.c`,
  `rv1106_rknn_server.c`, `nv12_rgb.h`. Đã tách thành module và thêm validation, support head phẳng cell-major,
  NHWC/NCHW và stride tương ứng,
  chuẩn hóa tâm theo ảnh gốc. Các file mới không có cùng checksum với source cũ.
- Camera V4L2 một-plane NV12 kế thừa thiết lập format/range trong source cũ, thêm cleanup RAII,
  thread capture mới nhất và yêu cầu capture timestamp monotonic.
- RKNN API header lấy nguyên từ `luckfox_rv1106_setup/face_pipeline_rv1106/scrfd_mobilefacenet/include/rknn_api.h`
  trong ZIP bàn giao gốc. Header có thông báo quyền Rockchip, không đồng nghĩa có toàn bộ runtime/SDK.
- nlohmann JSON headers lấy từ `agent_lubox_vis_rv_api_cpp/third_party/native_headers/nlohmann/` trong ZIP gốc,
  giữ giấy phép ở `third_party/nlohmann/LICENSE`.
- LightFC chỉ được đọc để xác định hợp đồng, không sao chép checkpoint hoặc engine PyTorch vào bản này.

Không kèm thư viện ARM `.so`, binary production cũ, credential, audio, model LightFC hay kết quả kiểm tra board mới.
Không gán giấy phép mới cho trọng số và mã riêng khi nguồn chưa cung cấp điều khoản cụ thể.
