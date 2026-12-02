# LightFC — vị trí model để trống

Chưa kèm bất kỳ `.rknn` nào. Không có file model rỗng hoặc model giả.

Khi có model, đặt tại đây và ghi lại:

1. Tên file, SHA-256, RKNN Toolkit/runtime và target RV1106.
2. Graph nhận hai ảnh template/search hay nhận feature template + ảnh search.
3. Tên/thứ tự, shape, layout, dtype, scale/zero-point của mọi input/output.
4. RGB/BGR, normalization và normalization đã được gộp vào RKNN hay chưa.
5. Các output score_map, size_map, offset_map và quy ước giải mã.

Sau đó triển khai backend trong `src/tracker/` theo `docs/lightfc_contract.md`.
Chỉ đổi tên/copy file không tự làm backend giữ chỗ chạy được.
Giữ `configs/rv1106.json` ở `tracker.backend: "none"` đến khi có backend và kiểm tra đạt.
