# Ước lượng vùng khoảng cách bằng điểm chân

Điểm dùng xuyên suốt là **trung điểm cạnh dưới bbox**, `p = ((x1+x2)/2, y2)`.
Chỉ báo `IN_BOX` khi cả điểm chân đo được và điểm chân sau EMA nằm trong
hình chữ nhật cố định. Hộp có tâm ngang tại `cx`, cạnh trên ứng với 2 m,
cạnh dưới ứng với 1 m. Khi đúng dải khoảng cách nhưng lệch khỏi cạnh bên,
trạng thái là `OUTSIDE_LATERAL`. Bộ ước lượng xuất số liệu và cờ cho bên sử dụng.

## Khảo sát pipeline và tọa độ

`src/detector/rknn_detector.cpp` gọi `make_letterbox` theo kích thước frame,
giải mã YOLO 320×320, rồi `restore_box` và `clip_box` về ảnh gốc.
`src/core/geometry.cpp` dùng kích thước resize thực tế sau làm tròn và padding nguyên.
ByteTrack nhận bbox pixel ảnh gốc và trả bbox/ID/status qua `Observation`.
`src/core/perception.cpp` chỉ đưa tâm hình học chuẩn hóa vào `FrameResult`;
JSON công khai và ứng dụng Python hiện tại thiếu cạnh dưới bbox.
Ứng dụng cần cung cấp bbox của mục tiêu đã chọn cho API mới khi tích hợp sau này.

`apps/tracker_replay.cpp` đọc kích thước ảnh, bbox và `capture_monotonic_ms`
từ JSONL, cắt bbox theo biên ảnh rồi chạy tracker. Fixture có sáu frame 576×324,
mỗi frame có tối đa một detection, có một frame trống, thiếu ảnh và track ID.
Replay Python dùng ID giả lập 1 cho detection duy nhất. Phần kiểm tra danh tính
thật vẫn thuộc tracker. Kho mã đã có phần mạng dù bản mô tả nói phần này chưa tồn tại.

Mã mới nằm trong `target_state/`. Hàm `letterbox_to_original` dành cho đầu vào
còn ở hệ tọa độ model. Bbox từ pipeline hiện tại và fixture được truyền thẳng
vào estimator để tránh quy đổi hai lần.

## Hình học và giao diện

Camera có x sang phải, y xuống dưới, z hướng trước. Pitch dương khi cúi xuống,
pitch 0° khi trục quang học song song mặt sàn. FOV ngang 50° là tổng góc từ
mép trái đến mép phải ảnh, tương ứng ±25° quanh trục khi tâm ảnh ở chính giữa.
Ở 1 m, chiều ngang nhìn thấy khoảng 0,933 m; ở 2 m khoảng 1,865 m.

Khoảng cách `d` là khoảng cách **phía trước trên mặt đất**, tính từ hình chiếu
của tâm camera xuống sàn theo trục hướng trước. Độ lệch ngang tính dương sang phải.
Giả định trục hướng trước của camera khớp hướng robot, roll bằng 0 và sàn phẳng.

```text
fx = fy = W / (2 tan(FOV_ngang / 2))       # khi chưa có hiệu chuẩn, pixel vuông
cx = W/2, cy = H/2
v(d) = cy + fy tan(atan(h/d) - pitch)
q = ((u-cx)/fx, (v-cy)/fy, 1)
ray_ground = (q.x, sin(pitch)+cos(pitch)*q.y, cos(pitch)-sin(pitch)*q.y)
scale = h / ray_ground.y
forward = scale * ray_ground.z
lateral = scale * ray_ground.x
```

Tia ở/trên chân trời hoặc có giao điểm phía sau trả `None`.
Khi có hiệu chuẩn, điểm chân được khử méo bằng `cv2.undistortPoints` với
`P=K` trước EMA và phép tính mặt đất. `p_raw` là pixel đã khử méo trước EMA,
`p_smoothed` là sau EMA. `box` và các sai số pixel cùng ở hệ ảnh đã khử méo.
Cờ chạm biên được tính trên ảnh gốc. Hàm vẽ khử méo cả ảnh để lớp phủ khớp nhau.

```python
from target_state import Config, TargetStateEstimator

estimator = TargetStateEstimator(Config())
state = estimator.update(
    bbox=(280, 40, 360, 370), frame_size=(640, 480),
    timestamp=10.0, track_id=7, now=10.1,
)
print(state.zone, state.distance_m, state.flags)
```

Đầu vào bbox theo xyxy liên tục trong biên [0,W]×[0,H], kích thước theo (W,H).
Metadata quyết định kích thước ảnh. `frame_size=None` dùng fallback 640×480.
Thời gian dùng **giây monotonic**, `now` mặc định là `time.monotonic()`.
`timestamp` và `now` phải cùng mốc đồng hồ. Khi tính trên laptop và kit,
cần đồng bộ hoặc đo ánh xạ giữa hai đồng hồ monotonic. Chỉ đồng bộ giờ UTC
chưa bảo đảm hai mốc monotonic bằng nhau.

- `heading_error_px = p_smoothed.x - cx`, dương sang phải.
- `heading_error_deg = atan2(heading_error_px, fx)`, đổi sang độ, quanh trục quang học.
- `heading_error_norm` chia cho W/2 và giới hạn trong [-1,1].
- `range_error_px` âm phía trên dải, dương phía dưới, bằng 0 giữa hai cạnh ngang,
  kể cả khi lệch sang bên.
- `distance_m` là forward distance theo mét. `Geometry.ground` còn trả lateral.
- Thiếu bbox hoặc ID, hoặc bbox rỗng sau cắt biên, trả `target_lost=True`;
  zone, điểm, khoảng cách và sai số đều là `None`.
- Chạm đáy ảnh trả ngay `TOO_NEAR`, `distance_m=None`, vẫn giữ sai số hướng.
  Chạm biên trái/phải và dữ liệu quá hạn được báo qua cờ.

EMA và trạng thái vùng được đặt lại khi đổi ID, đổi kích thước ảnh,
gọi `reset()`, hoặc mất mục tiêu hơn N lần cập nhật liên tiếp.
N đếm số lần gọi API bị mất mục tiêu, gồm cả frame trống trong replay.
Độ trễ và độ mượt phụ thuộc tần suất cập nhật.

Để giữ điều kiện điểm chân nằm trong hộp, hysteresis được đặt **phía trong**
ranh giới. Vượt cạnh vật lý sẽ rời `IN_BOX` ngay, kể cả khi EMA còn trong hộp.
Sau đó phải đi sâu vào phía trong cạnh liên quan một khoảng
`exit_margin_px + entry_margin_px` mới vào lại. Với mặc định là 7 px.
Khoảng này được giới hạn bởi nửa kích thước hộp nếu hộp quá nhỏ.
Vì có trạng thái giữ, nhãn FAR/TOO_NEAR có thể tồn tại thêm một đoạn nhỏ bên trong
dải trong khi sai số khoảng cách đã bằng 0. Nhãn vùng và số đo cần được đọc cùng nhau.

## Cấu hình và hiệu chuẩn thực tế

Mọi tham số ước lượng nằm trong một `Config`. Các giá trị từ tài liệu gồm C270,
h=0,25 m, FOV ngang=50°, pitch=0°, d_near=1 m, d_far=2 m, stale=0,3 s.
Các giá trị khởi đầu tôi chọn thêm gồm chiều rộng hộp=0,5W, EMA alpha=0,5,
entry margin=2 px, exit margin=5 px, border margin=2 px, lost reset=3 frame.
Đây là các giá trị để kiểm thử và cần đo chỉnh trên camera thực tế.

Hiệu chuẩn checkerboard bằng `cv2.calibrateCamera` ở đúng chế độ camera sử dụng.
Lưu `camera_matrix` (hoặc `mtx`, `K`), `distortion_coefficients`
(hoặc `dist`, `dist_coeffs`, `distCoeffs`, `D`), `image_width`, `image_height`
trong NPZ hoặc YAML của OpenCV FileStorage. Có thể lưu bốn scalar
`fx, fy, cx, cy` cùng distortion thay cho ma trận. Chọn tệp qua
`Config(calibration_file="camera.npz")`.

Nếu thiếu kích thước hiệu chuẩn, K được coi là đã đúng kích thước frame đầu vào.
Nếu có kích thước, mô-đun scale K khi resize cùng tỷ lệ khung hình.
Chế độ camera crop hoặc đổi tỷ lệ khung hình cần thông số hiệu chuẩn tương ứng.
Mô hình hỗ trợ distortion pinhole OpenCV tiêu chuẩn, ma trận K có skew bằng 0.

Đo chiều cao từ tâm quang học tới sàn. Đặt mốc trên sàn tại 1 m và 2 m theo
hướng trước, đọc hàng v trên ảnh đã khử méo. Với K đã biết,
`pitch = atan(h/d) - atan((v-cy)/fy)`. So sánh kết quả từ cả hai mốc.
Độ lệch giữa chúng giúp phát hiện sai chiều cao, sai intrinsics hoặc sàn không phẳng.
FOV ngang từ intrinsics khi tâm ở giữa là `2 atan(W/(2fx))`.

## Độ nhạy và phần cơ thể nhìn thấy

Kết quả sau dùng 640×480, FOV=50°, pitch thật=0°, h=0,25 m, bỏ qua distortion.
fx=fy=686,242 px. Hộp mặc định là **(160; 325,780; 480; 411,561)**.
Trong bảng, Δv là cạnh hộp tính bằng cấu hình sai trừ cạnh đúng.
Δd là khoảng cách suy ra từ pixel đúng bằng cấu hình sai trừ khoảng cách thật.
Ở các hàng pitch, FOV giữ nguyên. Ở các hàng FOV, pitch giữ bằng 0°.

| Sai số cấu hình | Δv tại 1 m, px | Δv tại 2 m, px | Δd tại 1 m, m | Δd tại 2 m, m |
|---|---:|---:|---:|---:|
| pitch −5° | +65,22 | +61,65 | +0,5720 | +4,7375 |
| pitch −2° | +25,69 | +24,45 | +0,1725 | +0,7874 |
| pitch −1° | +12,78 | +12,19 | +0,0798 | +0,3297 |
| pitch +1° | −12,67 | −12,14 | −0,0693 | −0,2489 |
| pitch +2° | −25,24 | −24,23 | −0,1302 | −0,4435 |
| pitch +5° | −62,43 | −60,32 | −0,2754 | −0,8363 |
| FOV −5%, tức 47,5° | +10,25 | +5,13 | +0,0598 | +0,1195 |
| FOV +5%, tức 52,5° | −9,34 | −4,67 | −0,0544 | −0,1088 |

Chân chạm cạnh dưới tại `d = h*fy/(H-cy) = 0,71484 m`.
Với biên cảnh báo 2 px, cờ bottom_clipped bắt đầu tại khoảng **0,72084 m**.
Theo mô hình đứng thẳng, phần nhìn thấy từ sàn lên là
`h + d*cy/fy`, tương ứng **0,5997 m tại 1 m** và **0,9495 m tại 2 m**.
Nếu người cao L, tỷ lệ chiều cao thấy được là min(1, chiều cao nhìn thấy/L).
Không có chiều cao người thực tế trong dữ liệu để báo một tỷ lệ duy nhất.

Các số trên là kết quả mô hình. Camera chưa được hiệu chuẩn thực tế trên robot.
Chân bị che, bbox chỉ chứa một phần người, robot rung gây đổi pitch, sàn dốc
hoặc gờ bậc đều có thể làm sai ước lượng dù bbox chưa chạm biên.
Fixture thiếu ảnh và khoảng cách thật nên chỉ kiểm tra được đường xử lý dữ liệu.
Giả định FOV ngang không đổi khi dùng metadata 576×324 cũng cần đo xác nhận
cho chế độ camera đó.

## Chạy kiểm thử và replay

Từ thư mục gốc kho mã, dùng Python có numpy, opencv-python và pytest.
Môi trường Windows hiện tại có đủ các gói trên Python 3.13.

```powershell
py -3.13 -m pytest -p no:cacheprovider tests/python/test_target_state.py -q -s
py -3.13 -m target_state.replay --save-dir build/target-state-preview
py -3.13 -m target_state.replay --show
```

Replay in hộp 640×480 mặc định, sau đó in state của từng frame.
Ảnh xuất giữ kích thước 576×324 từ fixture. Kết quả hình học của các detection
trong fixture ở khoảng 8,578 m theo cấu hình tạm thời, nhãn FAR, có một state LOST.
Với dữ liệu nhiều người, caller cần chọn mục tiêu trước khi gọi estimator.
