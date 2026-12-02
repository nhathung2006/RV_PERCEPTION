# Kết quả tích hợp ByteTrack + OSNet — 02/12/2026

## Đã thực hiện

- Giữ nguyên YOLOv8s RKNN INT8, SHA-256 f00b44474de07baeb9f6afc1cb1253cec79c3e52f6a691af5e825d234ab1281c.
- Thêm OSNet từ đúng thư mục luckfox_rv1106_setup người dùng chỉ định, SHA-256 ac226872a5fb161a7beb4dc2d00a21ac52e4b5fb89f6f417d8cd9943b24c5cf1.
- Thêm core ByteTrack C++ từ snapshot ByteTrack-main người dùng chỉ định, cùng Kalman8D, LAPJV, lifecycle hai lượt và phần mở rộng association ReID.
- Có cấu hình ByteTrack thuần, ByteTrack+OSNet, script run_track.sh, replay, tài liệu và manifest.

## Kiểm tra cuối

Lệnh: `python scripts/run_host_tests.py --cxx "C:\Program Files\CodeBlocks\MinGW\bin\g++.exe" --build-dir build/verified`.

Exit code0, toàn bộ8 nhóm pass:

| Nhóm | Kết quả |
|---|---|
| Geometry |13 checks|
| Decoder YOLO |10 checks|
| Pipeline |15 checks|
| Config |12 checks|
| ByteTrack |8 scenarios|
| ReID association |9 scenarios|
| Crop/feature OSNet |16 behavior groups|
| RKNN ABI mô phỏng |5 layout/type cases, dequantization và cleanup|

Replay kiểm tra detection điểm thấp nối track, mất dấu center=null, khôi phục trước timeout, ID mới sau timeout, frame_id capture nhảy. Fixture sáu frame đối chiếu ID/bbox/confidence với core ByteTrack upstream chưa sửa. Gate Mahalanobis kiểm tra covariance có phần tử ngoài đường chéo với khoảng cách bình phương3 và12.

Phần detector và OSNet có kiểm tra biên dịch với header RKNN. ABI mô phỏng kiểm tra native NHWC INT8, NCHW có padding, vector UINT8/FP32 không có spatial format, fallback query; không phải inference model thật.

435 input file được ghi SHA-256 vào host_verification.json; runner kiểm tra source không đổi trong quá trình build/test. Các findings từ review độc lập đã được sửa và xác minh.

## Chưa xác minh

Chưa cross-compile ARM/uClibc, chạy camera/NPU trên RV1106, kiểm tra native-query support của SDK thật, đo FPS hoặc đánh giá IDF1/ID-switch trên video có nhãn. CMake chưa được thực thi trong môi trường này; bằng chứng build là compiler host trực tiếp.

Giới hạn9 FPS là cấu hình. Số benchmark BoT-SORT cũ không được gán cho pipeline mới. Cần làm các bước kiểm chứng board trong docs/tracking/bytetrack_osnet.md trước khi kết luận tốc độ/độ chính xác triển khai.
