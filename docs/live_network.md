# Chạy camera Logi trên laptop qua mạng

Logi cắm laptop Windows. Laptop chỉ đọc camera, gửi RGB888 và hiển thị ID/dấu tâm; kit chạy YOLOv8s INT8 và OSNet INT8 bằng NPU, ByteTrack bằng CPU. Địa chỉ kit hiện tại: `192.168.1.89`.

## Build trên kit Ubuntu

SSH bằng tài khoản `pico`, rồi chạy trong project đã chép lên kit:

```sh
cd /home/pico/RV_PERCEPTION
cmake -S . -B build/rv1106 \
  -DCMAKE_BUILD_TYPE=Release \
  -DRVP_BUILD_RV1106=ON \
  -DRVP_BUILD_TESTS=ON \
  -DRVP_RKNN_LIBRARY=/usr/lib/librknnmrt.so
cmake --build build/rv1106 --parallel 1
ctest --test-dir build/rv1106 --output-on-failure
sudo sh scripts/run_receive.sh --bind 192.168.1.89 --port 8900
```

Kit này dùng Ubuntu 22.04 ARMv7/glibc; build native bằng GCC của kit. `/dev/rknpu` hiện chỉ cho root truy cập nên lệnh chạy receiver có `sudo`. Không cần thay quyền thiết bị. `--seconds 60` cho phép tự dừng sau 60 giây, tính từ lúc mở listener. Ctrl+C dừng receiver; inference đang chạy cần kết thúc trước khi thoát.

`run_receive.sh` chọn `configs/rv1106_bytetrack_reid.json`. Receiver không mở camera V4L2 của kit. Các trường `camera.device/width/height` của config cũ không quyết định ảnh mạng; kích thước lấy từ handshake và phải khớp frame. `camera.fps_limit` vẫn giới hạn xử lý, tối đa 9 FPS.

## Chạy trên laptop Windows

```powershell
cd G:\LUMI\rv1106\RV_PERCEPTION
python -m pip install -r tools/requirements-live.txt
python tools/camera_sender.py --host 192.168.1.89 --camera 1 --backend dshow --width 640 --height 480 --fps 5
```

Đã xác định camera DirectShow index `1` là **Logi C270 HD WebCam** (VID `046D`, PID `0825`) trên laptop ở lần kiểm tra này; index `0` là Integrated Camera. Nếu thay thiết bị/cổng, cần xác định lại index. Camera thực trả `640×480`. Nhấn Q, Esc hoặc đóng cửa sổ để thoát. Chương trình không ghi ảnh/video mặc định.

Chạy 60 giây và ghi báo cáo số liệu, không mở preview:

```powershell
python tools/camera_sender.py --host 192.168.1.89 --camera 1 --headless --seconds 60 --report build/live_60s.json
```

Thử một ảnh có sẵn (không mở camera):

```powershell
python tools/camera_sender.py --host 192.168.1.89 --image C:\path\person.jpg --once --headless
```

Host dùng địa chỉ IPv4. Laptop và kit cần truy cập được nhau trên TCP 8900. Giữ receiver chạy trước khi mở client. Khi mất mạng, client tự kết nối lại với backoff; `--no-reconnect` tắt hành vi này. Khi nối lại, kit tạo `session_id` mới và reset tracker, giữ model đã nạp. Luôn ghép ID với session. Lỗi model là lỗi dừng, cần kiểm tra log receiver rồi chạy lại.

Môi trường laptop đã kiểm tra là Python 3.14 trên Windows. Khi pipe nhận JSON ngừng đọc, client giới hạn thời gian ghi 1 giây và báo lỗi đầu ra thay vì treo khi thoát. Hãy để chương trình nhận JSON đọc liên tục; lưu báo cáo bằng `--report` để kiểm tra nguyên nhân dừng.

## Ảnh 640×480 và model 320×320

Laptop gửi nguyên ảnh 640×480. Ảnh lớn hơn giới hạn gửi được thu nhỏ giữ tỷ lệ. YOLO letterbox trên kit: `640×480 → 320×240 → thêm 40 pixel trên và dưới → 320×320`. Với ảnh này, đổi box về ảnh gốc bằng:

```text
x_gốc = x_model × 2
y_gốc = (y_model − 40) × 2
```

Ví dụ box model `[80,100,120,180]` trở thành `[160,120,240,280]`. Sau khi bỏ padding, box được cắt trong biên ảnh; box chỉ nằm trong padding bị loại. ByteTrack và crop OSNet dùng box đã đưa về ảnh gốc. Tâm công khai là `[cx/640, cy/480]`; preview vẽ lên đúng ảnh đã gửi cho response đó. Không áp dụng phép đổi lần thứ hai trên laptop.

Test hồi quy gồm cả đường detector RKNN mô phỏng: box model `[104,104,224,224]` phải về `[208,128,448,368]`. Điều này kiểm tra phép đổi tọa độ; độ chính xác phát hiện vẫn phụ thuộc model và ảnh.

## Kết quả và độ trễ

Mỗi JSON có `protocol="rvp-live"`, `version=1`, `session_id`, `source_stream_id`, `frame_id`, `source_time`, `kit_time`, `processing_ms` và `result`. `result.objects` có ID, tâm chuẩn hóa, confidence và trạng thái. `lost` có `center=null`: preview hiện danh sách ID mất dấu, không vẽ tâm dự đoán. API công khai hiện không xuất bounding box.

`source_time` là thời điểm OpenCV đọc xong trên laptop, không phải timestamp của sensor. Tracker dùng khoảng thời gian giữa các ảnh nguồn. `kit_time` dùng đồng hồ riêng của kit; không trừ chéo hai đồng hồ.

Báo cáo phân biệt RTT từ lúc bắt đầu gửi request tới nhận response, độ trễ từ lúc đọc xong ảnh tới nhận kết quả, và thời gian xử lý trên kit. Capture chỉ giữ ảnh mới nhất, một request đang xử lý, một kết quả hiển thị. `capture_frames_overwritten` đếm ảnh bị thay thế để tránh tích hàng đợi.

RGB 640×480 ở 5 FPS cần khoảng 36.9 Mbit/s chưa tính overhead; 9 FPS khoảng 66.4 Mbit/s. FPS đặt là mức tối đa mong muốn, không bảo đảm tốc độ đạt được. Client chờ response rồi mới gửi ảnh kế tiếp. Các bước truyền frame có deadline 1 giây, chờ frame mới 5 giây, chờ response phía laptop 5 giây. Chọn FPS từ 1 trở lên để có khoảng cách phù hợp timeout.

## Kiểm tra và giới hạn

```powershell
python -B -m unittest discover -s tests/python -v
python scripts/run_host_tests.py --cxx "C:\Program Files\CodeBlocks\MinGW\bin\g++.exe" --build-dir build/verified
```

Kết quả phần cứng và số liệu chạy thử được ghi tại `verification/live_network/`. Test mô phỏng metadata RKNN chỉ kiểm tra ABI/layout và geometry; kiểm tra NPU thật được báo riêng. Chưa có bộ video gán nhãn để định lượng ID switch, độ chính xác ReID hay các tình huống hai người giao nhau. OSNet hỗ trợ che khuất ngắn trong cùng camera theo cấu hình hiện tại; không bảo đảm khôi phục ID sau khi rời ảnh lâu.
