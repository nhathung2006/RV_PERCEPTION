# TargetStateEstimator 3D simulator

Mở simulator tại **http://127.0.0.1:8000** sau khi chạy lệnh dưới đây từ thư mục gốc dự án.
Three.js và thư viện WebSocket đã được cài cục bộ trong `sim/` của workspace này.
Sau bước cài đặt ban đầu, runtime dùng toàn bộ tài nguyên cục bộ.

```powershell
py -3.13 sim/server.py
```

Khi dựng lại trên một máy mới, cài dependencies trước. Python cần môi trường đã chạy được
`target_state` với numpy và OpenCV. Các gói mới của simulator nằm trong `sim/`.

```powershell
npm ci --prefix sim --no-audit --no-fund
py -3.13 -m pip install --target sim/python_deps -r sim/requirements.txt
py -3.13 sim/server.py
```

Browser cần hỗ trợ WebGL. HTTP dùng cổng 8000, WebSocket dùng cổng 8765 và bind loopback.
Nếu đổi cổng WS bằng `--ws-port`, thêm `?ws=PORT` vào URL trình duyệt.
Để thử trạng thái offline của estimator trong khi vẫn phục vụ UI, dùng `--http-only`.
Cũng có thể chạy UI qua static server sau khi đã có `defaults.json`.

```powershell
py -3.13 sim/server.py --http-only
# Hoặc dùng static server độc lập
py -3.13 -m http.server 8000 --bind 127.0.0.1 --directory sim
```

## Khảo sát và kiến trúc

Đã đọc `target_state/geometry.py`, `estimator.py`, `replay.py`,
`tests/fixtures/tracking_detections.jsonl` và `apps/tracker_replay.cpp` trước khi triển khai.
Estimator nhận bbox ảnh gốc cùng kích thước ảnh, timestamp giây monotonic và track ID.
Fixture dùng `frame_id`, `capture_monotonic_ms`, `image_width`, `image_height`,
`detections[].bbox_xyxy` và `confidence`. Reader C++ bỏ qua metadata bổ sung.
Python replay hiện có nhận tối đa một detection/frame và gán ID giả lập khi phát lại.

- `server.py` phục vụ HTTP, xuất `Config()` qua `/api/config`, tạo snapshot
  `defaults.json` cho static mode, và mở WebSocket. Mỗi kết nối có estimator riêng.
- `bridge.py` gọi trực tiếp `TargetStateEstimator.update`. Bbox letterbox được
  khôi phục bằng hàm Python hiện có. Nhãn gốc `OUTSIDE_LATERAL` được ánh xạ sang
  `OFF_CENTER`, kèm `side=L/R` và `estimator_zone` giữ nhãn gốc.
- `projection.js` dùng camera/matrix Three.js để chiếu hình học thế giới thật,
  tính bbox từ vertices mesh và giao điểm tam giác với near plane. Phần này tạo
  phép đo của cảm biến mô phỏng. Kết quả ước lượng khoảng cách/vùng đến từ Python.
- `world.js` quản lý sáu humanoid, hoạt ảnh khớp chân/tay, PRNG seed và chuyển động.
- `app.js` nối UI, bước thời gian, chọn mục tiêu, độ trễ và overlay.
- `follow_stub.js` chứa riêng controller thử nghiệm, `recording.js` xuất JSONL.

Canvas WebGL và canvas overlay đều có backing size và CSS size đúng `Config.fallback_size`,
hiện là **640×480**, pixel ratio bằng 1. Camera dùng h=0,25 m, hFOV=50°, pitch=0°
từ cùng `Config()`. vFOV = 2 atan(tan(hFOV/2) H/W) = **38,552602818°**.
Pitch dương cúi xuống. Thế giới Three.js có y hướng lên, camera ban đầu nhìn theo −z.
Forward dương phía trước robot, lateral và heading dương về bên phải.

Hộp estimator là dữ liệu Python trả về. Hai đường sàn TRUE 1 m/2 m được chiếu độc lập
từ các điểm thế giới bằng camera Three.js. Khi World truth và Estimator assumed bằng
nhau, hai cạnh ngang của hộp trùng hai đường này, kể cả với pitch khác 0.
`range_error_px` âm khi ở quá xa, dương khi quá gần, 0 giữa hai cạnh ngang.
Minimap tô dải khoảng cách thật 1–2 m màu hồng. Hành lang hộp estimator màu xanh
được dựng bằng cách bắn tia Three.js từ bốn góc pixel của hộp Python xuống sàn.
Vì vậy độ rộng hành lang và sai lệch do world/assumed khác nhau cũng thể hiện trên minimap.

## Sử dụng

Chọn người bằng bbox trong camera, chấm trên minimap, dropdown hoặc phím 1–6.
Phím 0 và Clear target bỏ chọn. Khi gõ trong ô tham số, phím số dành cho ô nhập.
Click trên thân người dùng raycast để ưu tiên bề mặt đang nhìn thấy. Click phần trống
trong bbox chọn bbox gần camera nhất. Người đã chọn có màu vàng.
Chỉ bbox mục tiêu được gửi qua bridge. Nếu mất detection hoặc bỏ chọn, bbox gửi là null.
Đổi mục tiêu xóa hàng đợi cũ, thông báo reset và truyền track ID mới.

W/S hoặc mũi tên lên/xuống tiến/lùi, A/D hoặc trái/phải quay. Manual drive dùng
0,7 m/s và 0,9 rad/s. Các lệnh manual được ưu tiên khi nhấn phím.
Follow test stub mặc định tắt. Stub có quay theo hướng ở các vùng hợp lệ,
tiến theo khoảng cách, lùi có xác nhận/hysteresis/budget/rear check, dwell và slew.
Chiều dương w quay trái. Lost/stale/timeout trả (0,0) tức thời.
Các tham số chỉnh trong Follow test stub parameters dưới đồ thị.
Xem [báo cáo follow mode](FOLLOW_REPORT.md) để biết luật, defaults và kết quả vòng kín.

Preset Random crowd dùng waypoints và tránh va chạm giữa người.
Away, then toward đi từ 1 tới 4,9 m rồi về trong chu kỳ 12 s, tốc độ 0,65 m/s.
Crossing people đi ngang ±2 m tại khoảng cách 2,2 m. Standing distance là khoảng
cách từ robot tới gốc người lúc áp dụng preset. Điểm neo được giữ trong thế giới khi
robot di chuyển. Bỏ chọn giữ actor đang đứng/chạy kịch bản. Đổi sang target mới
chuyển vai trò actor sang người vừa chọn.

Seed mặc định 42. Nhấn Restart để dựng lại cùng trạng thái ban đầu.
Mọi bước chuyển động dùng dt=1/30 s. Pause dừng thời gian mô phỏng; Step tiến một bước.
Đường đi và hoạt ảnh có tính quyết định theo seed và chuỗi thao tác.
Khi trình duyệt chậm, mô phỏng tiến chậm theo thời gian thực để giữ bước vật lý cố định.
Follow mode còn phụ thuộc thời điểm phản hồi bridge tới browser.

World truth và Estimator assumed độc lập. Sync to world chép ba thông số camera.
Đổi thông số/target/toggle xóa state và thống kê cũ để tránh trộn các điều kiện đo.
Latency chèn hàng đợi **theo thời gian mô phỏng** từ 0 tới 1000 ms. Bridge nhận timestamp
chụp và now tại lúc giao mẫu trên cùng đồng hồ này. Trên 300 ms sẽ bật stale.
Vì bước là 33,33 ms, độ trễ giao mẫu được làm tròn lên bước kế tiếp.
Overlay state có thể chậm so với cảnh hiện tại khi tăng latency. Thống kê so sánh
với ground truth tại đúng frame chụp, loại mẫu stale/lost/chạm biên.

Bốn tùy chọn lỗi mặc định tắt. Jitter thêm nhiễu đều ±3 px cho mỗi cạnh bbox.
Dropout có xác suất 15% mỗi frame. Force ID switch cộng 1000 vào ID mỗi 90 frame.
PRNG nhiễu độc lập với PRNG đám đông. Letterbox đổi riêng bbox truyền qua WS sang
320×320, giữ kích thước ảnh gốc trong metadata để Python khôi phục.

## Ghi dữ liệu và tương thích replay

Start recording bắt đầu ghi ở mỗi bước mô phỏng, Stop recording tạo hai liên kết
Save detections và Save truth để tải hai tệp. Bấm từng liên kết để lưu cả hai.

`sim-SEED-TIME.jsonl` tuân schema fixture, có tối đa một detection mục tiêu/frame,
`target_id` ở cấp frame và `track_id` trong detection. Bbox ghi luôn là ảnh gốc
sau jitter/dropout, kể cả khi WS đang dùng letterbox. Frame ID tăng trong cùng một lần
ghi. Restart tự kết thúc lần ghi hiện tại trước khi bắt đầu chuỗi frame mới.

`sim-SEED-TIME.truth.jsonl` là sidecar có cùng frame ID, camera thật/giả định,
robot pose, seed, preset, target/track ID, toggles, latency và ground truth của sáu người.
Ground truth có root forward/lateral, vị trí phía trước của điểm chân tạo cạnh dưới bbox,
độ cao điểm chân, chiều cao người và phần chiều cao chiếu còn trong khung.

Có thể dùng tệp detection với `tracker_replay` hiện có hoặc Python replay sau.
Python replay cũ gán ID giả lập, nên phép thử đọc này xác nhận schema và hình học.
Để giữ đúng target/track ID, cấu hình giả định, epoch reset và latency khi phát lại,
dùng replay bổ sung trong `sim/`.
Replay tạo estimator mới ở dòng đầu. Lịch sử EMA trước lúc bắt đầu ghi chưa nằm
trong tệp, nên các mẫu đầu có thể khác phiên live đã chạy từ trước.

```powershell
py -3.13 -m target_state.replay sim/recordings/session.jsonl --save-dir sim/test-output/replay
py -3.13 -m sim.replay sim/recordings/session.jsonl --truth sim/recordings/session.truth.jsonl
```

## Bảng đo tham chiếu

Chạy `py -3.13 -m sim.report` để tạo lại bảng bằng vertices của humanoid thật và
estimator Python. Người tham chiếu cao 1,70 m, đứng yên, quay mặt về robot,
camera mặc định, estimator mới cho mỗi hàng, không nhiễu hay distortion.
Tâm giày có offset 0,035 và nửa chiều dài giày 0,12 trong mô hình chuẩn cao 1,72 m.
Sau scale, mũi giày cách gốc người **0,1532 m** về phía camera.
Vì vậy bảng tách khoảng cách tới gốc người và tới điểm chân tạo y2.

| Gốc người, m | Chân thật, m | Hàng chân, px | Chiều cao thấy được | Detection | Estimator, m | Zone |
|---:|---:|---:|---:|---|---:|---|
| 0,5 | 0,3468 | 734,69 | 16,4% | không | None | LOST |
| 0,75 | 0,5968 | 527,47 | 27,3% | không | None | LOST |
| 1 | 0,8468 | 442,60 | 35,0% | có | 0,8468 | TOO_NEAR |
| 1,5 | 1,3468 | 367,38 | 45,2% | có | 1,3468 | IN_BOX |
| 2 | 1,8468 | 332,90 | 55,5% | có | 1,8468 | IN_BOX |
| 3 | 2,8468 | 300,26 | 76,1% | có | 2,8468 | FAR |

Ngưỡng detection là 30% chiều cao bbox chiếu chưa cắt còn trong khung ảnh.
Hai trường hợp đầu không đủ ngưỡng nên target_lost và các số đo là None.
Hàng chân ở ngoài ảnh được giữ trong bảng để thấy nguyên nhân mất detection.
Mốc TRUE 1 m/2 m đo từ camera tới điểm trên sàn, độc lập với offset mũi giày.

## Giả định và phần đơn giản hóa

- Humanoid dùng mesh hình học với thân, đầu, tay, hai chân và giày. ID là oracle
  ổn định theo người. Tốc độ random từ 0,4–1,4 m/s, chiều cao từ 1,5–1,95 m.
  Cơ chế tránh va chạm là lực đẩy cục bộ, có thể còn chồng người trong preset.
- Bbox lấy từ mesh thật, xử lý near-plane và frustum clipping. Visibility đo phần
  chiều cao bbox còn trong ảnh. Che khuất bởi người khác được render theo depth,
  nhưng annotation bbox vẫn là bbox oracle theo frustum và chưa đo occlusion mask.
- Bbox y2 đi theo mesh giày trong hoạt ảnh. Estimator dùng điểm giữa cạnh dưới bbox.
  Thống kê range dùng forward của điểm giày tạo hàng dưới làm ground truth.
  Lateral panel so sánh gốc người với lateral của điểm bbox do Python suy ra,
  nên bất đối xứng bbox/giày có thể tạo sai số ngang. Lateral được gọi qua
  `Geometry.ground` của estimator hiện có. Không có detector/Re-ID thực hoặc sai số neural model.
- Camera pinhole, roll/yaw lệch so với robot bằng 0, mặt đất phẳng. Bỏ qua distortion,
  rung, bóng động, động lực học robot và phản hồi động cơ. Grid cách nhau 0,5 m.
  Minimap là sơ đồ mặt phẳng, FOV cone là góc nhìn ngang ở hướng robot.
- Hộp dừng/các sai số/vùng/flags lấy từ estimator thật. OFF_CENTER là tên hiển thị
  của OUTSIDE_LATERAL và giữ đúng điều kiện điểm chân trong cả bốn cạnh của hộp.
  Các tham số hình người, speed, noise và stub trên là giả định của simulator.

## Kiểm thử

```powershell
npm test --prefix sim
py -3.13 -m pytest -p no:cacheprovider sim/tests/test_bridge.py -q
# Khi sim/server.py đang chạy
npm run test:browser --prefix sim
py -3.13 -m sim.report
```

Node tests dùng Three.js thật cho hFOV/vFOV, hàng chân tại 1 m/2 m với pitch,
clipping/visibility, letterbox round-trip, mesh chân, seed và follow stub.
Python tests gọi estimator thật và có bài kiểm tra người 3D ở 1,5 m, lateral
0,55 m nằm ngoài cạnh hộp, trả OFF_CENTER (R).
Browser tests dùng Chrome headless trên Windows, có thể đặt `SIM_BROWSER` để chọn
executable khác. Chúng kiểm tra canvas 640×480, WS, bốn đường chọn mục tiêu,
clear, latency/stale, sync pitch, letterbox, ghi dữ liệu, WASD và cảnh offline.
Artifacts kiểm thử nằm trong `sim/test-output/`.

Tệp JSONL ghi thật từ browser đã được đọc bằng cả replay Python hiện có và replay
trong sim. Kiểm thử follow mode và các tình huống vòng kín có trong FOLLOW_REPORT.md.
