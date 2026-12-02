# Output schema v1

Cập nhật tracking: `bytetrack` và `bytetrack_reid` đã được bổ sung. Khi chọn chúng, mode=tracking,
tracker_status=ready, track_id là ID thật; status tracking/lost, lost center và detection_confidence đều null.
tracking_score vẫn null vì chưa có xác suất tracking được hiệu chỉnh. Source dùng tên backend.
Các mô tả detect-only/LightFC bên dưới là hợp đồng gốc và vẫn áp dụng khi chọn cấu hình tương ứng.

Mỗi frame là một JSON object trên một dòng, kết thúc newline. Encoding UTF-8.

| Trường | Quy ước |
|---|---|
| schema_version | Số nguyên 1 |
| session_id | Định danh phiên chạy; ID tracker tương lai chỉ có ý nghĩa trong phiên |
| frame_id | Số thứ tự frame capture; có thể nhảy vì chỉ xử lý frame mới nhất |
| capture_monotonic_ms | Timestamp capture trên board; không phải Unix time |
| image_width, image_height | Kích thước ảnh đầu vào thực tế, không phải kích thước input YOLO |
| coordinate_space | `image_normalized` |
| coordinate_format | `center_xy` |
| mode | `detect`; `replay` chỉ trong ứng dụng replay; `tracking` chỉ khi backend thật đã được bổ sung |
| tracker_status | Hiện là `not_implemented`; backend tương lai là `ready` |
| objects | Danh sách kết quả; không có người thì mảng rỗng |

Mỗi object:

- `center`: `[cx, cy]` float, cả hai thuộc `[0,1]`; trong track có trạng thái `lost` thì `null`.
- `class_name`: `person` theo checkpoint detector hiện tại. LightFC tương lai giữ class của track đã khởi tạo, không tự phân loại người.
- `track_id`: hiện `null`; backend thật cấp số nguyên không âm cho track trong phiên.
- `detection_confidence`: điểm YOLO `[0,1]`, hoặc `null` nếu frame tracker không có bằng chứng detector hiện tại.
- `tracking_score`: hiện `null`; backend LightFC tương lai có thể cung cấp điểm `[0,1]`, không được giả bằng confidence YOLO.
- `status`: hiện `detected`; backend thật có `tracking` hoặc `lost`.
- `source`: hiện `yolo`; replay dùng `recorded_detections`; backend mới dùng `lightfc` hoặc tên nguồn thực tương ứng.

Tâm được tính bằng `cx=(x1+x2)/(2*W)`, `cy=(y1+y2)/(2*H)` sau khi đưa box từ ảnh model về ảnh gốc,
clip cạnh box theo `[0,W]`, `[0,H]` và loại box suy biến. Trục x sang phải, y xuống dưới.
Box nội bộ dùng tọa độ cạnh liên tục nên cạnh phải toàn ảnh là W; không chia cho W−1.
Box ngoài ảnh hoàn toàn, đảo cạnh, NaN/Inf hoặc diện tích bằng 0 sẽ không tạo kết quả.

Không xuất bbox/kích thước box qua JSON công khai. Không có trường vận tốc, steering, target Follow hay lệnh điều khiển.
Nếu cần kích thước box cho một yêu cầu sau này, phải thay đổi hợp đồng công khai có chủ đích thay vì diễn giải tâm thành khoảng cách.

Ví dụ từ fixture trong project:

```json
{"schema_version":1,"session_id":"replay-only","frame_id":1,"capture_monotonic_ms":1000.0,"image_width":640,"image_height":480,"coordinate_space":"image_normalized","coordinate_format":"center_xy","mode":"replay","tracker_status":"not_implemented","objects":[{"track_id":null,"class_name":"person","center":[0.3125,0.4166666666666667],"detection_confidence":0.95,"tracking_score":null,"status":"detected","source":"recorded_detections"}]}
```
