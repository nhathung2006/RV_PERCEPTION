# Hợp đồng tích hợp LightFC sau này

## Trạng thái hiện tại

`src/tracker/lightfc_placeholder.cpp` chỉ giữ giao diện `ITracker` và báo chưa triển khai.
Đây là phần được để trống theo yêu cầu, không phải một tracker suy giảm hoặc fallback BoT-SORT.
`make_lightfc_tracker(path)` luôn trả backend `ready() == false`, kể cả khi path trỏ tới file có thật.
Không đổi `ready()` thành true nếu chưa viết và kiểm tra đầy đủ init, inference, decode, quản lý ID và mất dấu.

## Nguồn tham khảo đã đọc

`G:\LUMI\tracker\LightFC-main\LightFC-main`:

- `lib/test/tracker/lightfc.py`: khởi tạo bằng `init_bbox` pixel `[x,y,w,h]`; template feature được cache;
  `track()` xuất `target_bbox` pixel `[x,y,w,h]` trên toàn ảnh.
- `lib/models/tracker_model.py`: `forward_tracking(z_feat, x)` nhận feature template và ảnh search đã tiền xử lý;
  không nhầm nó với graph nhận trực tiếp hai ảnh RGB.
- `lib/models/lightfc/head/erh.py`: score_map/size_map/offset_map; `cal_bbox` cho box trong vùng search.
- Cấu hình MobileNetV2 được đọc dùng template128×128, search256×256, stride16, map16×16.
- Preprocessor gốc dùng RGB/255, ImageNet mean `[0.485,0.456,0.406]`, std `[0.229,0.224,0.225]`.

Những thông tin trên là mô tả source, không phải xác nhận shape/layout của file RKNN chưa được cung cấp.

## Thông tin phải đi kèm RKNN

Ghi rõ graph/phiên bản, shape/layout/tên/thứ tự/dtype của các input/output, scale/zero-point từng tensor,
normalization gộp vào graph hay chạy ngoài, target RV1106, phiên bản Toolkit/runtime và checksum.
Nếu graph tách template backbone với search/tracking, phải bàn giao đủ các file và quy ước feature cache.
Không double-normalize khi ImageNet normalization đã được RKNN Toolkit gộp sẵn.

Output head đề xuất: `score_map [1,1,16,16]`, `size_map [1,2,16,16]`, `offset_map [1,2,16,16]` theo logic NCHW của source hiện có.
Shape này phải được xác nhận sau export; RKNN có thể chuyển layout/packing hoặc quantization.
Model đầy đủ có thể xuất thêm `pred_boxes`, nhưng không thay `score_map` bằng confidence YOLO.

## Các bước backend cần làm

1. Dùng detection YOLO để khởi tạo box và template cho track, không dùng tâm đơn lẻ để tạo template.
2. Giữ box đầy đủ và template/feature riêng cho từng track; mỗi `update()` nhận frame hiện tại và detection hiện tại.
3. Crop search theo trạng thái box trước, chạy preprocessing đúng model rồi inference.
4. Dequantize theo qparams từng tensor; áp dụng cửa sổ Hann như tracker gốc để chọn vị trí.
5. Decode center/size/offset trong search crop rồi ánh xạ cả box về ảnh camera gốc, kể cả padding/crop sát mép.
6. Tạo tracking score từ response tại vị trí được chọn; ghi rõ có áp dụng Hann hay không. Score chưa được coi là xác suất đúng đã hiệu chỉnh.
7. Tự đánh giá ngưỡng trạng thái mất dấu bằng video thực; source `track()` gốc không cung cấp cơ chế `lost` đáng tin cậy qua giao diện hiện tại.
8. Trả `Observation` cho core. Core sẽ clip và tính tâm chuẩn hóa; backend không gửi lệnh robot.

## Theo dõi nhiều người

LightFC là single-object tracker. Để giữ nhiều người cần một manager với template/state riêng cho từng ID,
ghép detection bằng vị trí/chất lượng và xử lý tạo/hủy/mất track. Tái nhận dạng dài hạn cần thiết kế riêng nếu muốn dùng OSNet.
Không cho nhiều instance tự nhận cùng một detection mà không có quy tắc phân công.
Đo chi phí NPU/RAM theo số người trên RV1106 trước khi chốt nhịp detect/tracking.
Manager này chưa được triển khai trong bản giữ chỗ.

## API cần thực hiện

`ITracker` nằm trong `include/rv_perception/perception.h`:

- `ready()`: chỉ true khi model/runtime và hợp đồng tensor đã hợp lệ.
- `unavailable_reason()`: lý do nếu chưa sẵn sàng.
- `reset()`: xóa ID/state/template theo phiên mới, không tái sử dụng nhầm dữ liệu cũ.
- `update(const FrameView&, const std::vector<Box>&)`: trả danh sách `Observation` trên ảnh gốc.

Observation đang tracking phải có ID không âm, status `tracking`, bbox hữu hạn diện tích dương và tracking score hợp lệ nếu có.
Observation mất dấu có status `lost`, giữ ID để người nhận biết đối tượng nào mất; core xuất `center:null`.
`detection_confidence` chỉ được đặt nếu track thực sự được ghép với detection YOLO ở frame đó.

Sau tích hợp, thêm test crop sát mép, mapping về ảnh gốc, mất dấu/che khuất, đổi ID, nhiều người,
reset phiên và đối chiếu PyTorch/ONNX/RKNN. Chỉ khi đó mới chuyển cấu hình `tracker.backend` sang `lightfc`.
