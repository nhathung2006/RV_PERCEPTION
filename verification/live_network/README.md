# Kiểm tra live trên Luckfox — 03/12/2026

Logi C270 cắm laptop, DirectShow index1, RGB640×480 tới kit192.168.1.89:8900. YOLOv8s/OSNet INT8 chạy NPU, ByteTrack chạy CPU. Cấu hình tracker giữ nguyên high0.50, new-track0.60 và lost1500ms. Không ghi video; ảnh smoke tạm đã xóa trên kit.

| Bài thử thật | Kết quả |
|---|---|
| Build native GCC11.4 Ubuntu ARMv7 | Exit0; receiver ELF32 ARM hard-float |
| CTest trên kit | 10/10 qua, gồm socket Linux |
| Host Windows | 11 nhóm C++ qua; Python19 qua; báo cáo hash riêng cho sửa Python sau cùng |
| NPU trên ảnh Logi | 1 detection0.411705; 1 feature OSNet512 hữu hạn, chuẩn hóa L2; exit0 |
| Live headless60.32s | 208 frame;3.45FPS; RTT p50/p95=234.84/394.92ms; read-to-result=262.21/413.76ms; infer=130.05/220.27ms;0 lỗi kết nối |
| Ngắt TCP có chủ đích | 24 frame;2 session có kết quả;1 lỗi mạng dự kiến, tự nối lại; không lỗi fatal |
| GUI300.34s | 1071 frame;3.57FPS; RTT p50/p95=260.25/439.25ms; read-to-result=290.44/489.20ms; infer=62.02/212.79ms;0 lỗi kết nối |
| Bộ nhớ receiver | VmHWM18780KiB≈18.34MiB;402 mẫu cách khoảng1s trong416.57s; không gồm buffer kernel/NPU |
| Dừng receiver bằng SIGINT | Exit0; không còn tiến trình receiver |

Trong60s, JSON có193 quan sát tracking và21 lost, ID1/3, confidence cao nhất0.8952. `lost` không xuất tâm. Khung hình gửi và thời gian nguồn tăng theo đúng session. Ngắt TCP được tạo bằng proxy kiểm tra, không phải rút USB camera.

Người dùng đã đồng ý thử rời/quay lại khung hình và che khuất ngắn trong preview. Không có nhãn thời gian hoặc ground truth cho các cảnh đó; chưa định lượng ID switch/ReID, chưa xác minh riêng cảnh hai người giao nhau hay rút USB vật lý. Không suy ra độ chính xác danh tính từ số detection hoặc ID. Lượt300s có nhiều frame ít/không có người nên thời gian inference trung vị khác lượt60s.

Mức gửi đặt5FPS, thực tế đạt khoảng3.5FPS qua đường truyền RGB hiện tại; giới hạn9FPS là mức trần. Slot capture ghi đè1356 frame trong60s và3492 frame trong300s, không tích hàng đợi. RTT và read-to-result đo hoàn toàn trên laptop; processing đo trên kit. Không coi thời điểm OpenCV đọc xong là timestamp sensor.

640×480 được letterbox thành320×240 với padding40 pixel trên/dưới. Test geometry16 kiểm tra và detector ABI fixture xác minh bỏ padding, khôi phục box về ảnh gốc rồi mới tracking/crop ReID. Kiểm tra phép đổi tọa độ không bảo đảm model phát hiện đúng mọi cảnh.

Các file JSON là số liệu máy đọc được. `host_verification.json` và `python_verification.json` xác định input đã kiểm tra; báo cáo Python sau cùng thay thế hash của hai file Python thay đổi sau lượt host. Biên bản publication/source checksum được bổ sung khi đồng bộ xong. Lệnh chạy: [docs/live_network.md](../../docs/live_network.md).
