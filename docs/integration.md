# Tích hợp với project khác

## Dùng API C++ cùng tiến trình

API là C++17, không phải C ABI. Link library `rv_perception`, include `rv_perception/perception.h`.
Nếu dùng CMake trong source tree:

```cmake
add_subdirectory(path/to/RV_PERCEPTION rv_perception_build)
target_link_libraries(your_application PRIVATE rv_perception)
```

Bật `RVP_BUILD_RV1106=ON` và cấu hình SDK khi build ứng dụng RV1106.
Constructor `Perception` nhận `unique_ptr<IDetector>` và `unique_ptr<ITracker>` tùy chọn.
Factory detector thật là `make_rknn_detector(model_path, confidence, nms, padding)`.
Giữ một instance cho cả phiên chạy để không khởi tạo RKNN lại mỗi frame.

`FrameView` nhận con trỏ dữ liệu, dung lượng byte, width/height/stride và format:

- RGB888: stride **theo byte**, tối thiểu width×3; thứ tự R,G,B, không phải OpenCV BGR.
- NV12: Y và UV liên tục trong cùng buffer, stride byte bằng nhau, kích thước/stride chẵn;
  metadata `full_range` và `bt709` phải đúng nguồn camera.
- Bộ nhớ ảnh phải còn hợp lệ đến khi `process()` trả về; hàm xử lý đồng bộ, không sở hữu dữ liệu ảnh của caller.
- Truyền `frame_id` và timestamp capture monotonic theo ms do nguồn camera tạo.
- Một engine chỉ xử lý một frame tại một thời điểm; nếu nhiều thread gọi, caller cần tuần tự hóa.

`FrameResult` chứa `objects`. Mỗi `Object.center` là optional `{x,y}` chuẩn hóa.
Không gắn tracker thì `track_id` rỗng và status `detected`. Backend `bytetrack`/`bytetrack_reid` cấp ID thật;
khởi tạo theo `docs/tracking/bytetrack_osnet.md`. `ITracker::update` nhận thêm `TrackerFrameInfo` chứa frame ID và capture timestamp.
`to_json_line(result)` tạo đúng schema công khai. Box nội bộ là chi tiết phục vụ detector/tracker,
không cần chuyển qua giao tiếp giữa hai project.

Ví dụ `examples/cpp_consumer.cpp` biên dịch được và chỉ hướng dẫn chỗ nhận frame thật;
không tạo ảnh giả rồi coi là kết quả model.

## Dùng tiến trình camera riêng

Trên board, mở `vision_stream` một lần rồi đọc stdout liên tục theo dòng.
Ứng dụng này giữ channel JSON riêng, chuyển log stdout của vendor runtime sang stderr trước khi tạo detector.
Không trộn stderr vào stdout nếu parser đang đọc JSONL.

Ví dụ:

```sh
sh scripts/run_detect.sh 0 | python3 examples/python_consumer.py
```

Ví dụ Python chỉ in ID/tâm/trạng thái để minh họa. Project nhận tự định nghĩa cách điều hướng.
Chưa có TCP/UART/ROS transport trong project này; nếu phần nhận ở máy khác thì viết transport
và cơ chế đồng bộ thời gian theo nhu cầu thực tế.

## Định nghĩa frame mới

Camera capture chạy thread riêng với một slot thay thế. Khi inference chậm, frame_id có thể nhảy;
không phát lại một hàng đợi frame cũ. Timestamp luôn là capture timestamp của frame được xử lý.
V4L2 không có monotonic capture timestamp sẽ bị từ chối. Backpressure của người đọc stdout có thể làm
output chậm; người nhận phải kiểm tra tuổi kết quả bằng timestamp và không coi thời điểm nhận là thời điểm capture.

Chương trình không mở UART, không gửi velocity/yaw, không tìm người để Follow và không thay controller của robot.
