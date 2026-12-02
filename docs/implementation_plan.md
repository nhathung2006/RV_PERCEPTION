# Kế hoạch thực hiện RV_PERCEPTION

> Bản kế hoạch dưới đây ghi phạm vi bàn giao ban đầu. Yêu cầu mới đã bổ sung ByteTrack + OSNet;
> xem `tracking/bytetrack_osnet.md` cho kiến trúc/cấu hình đang dùng. LightFC vẫn là placeholder.

Phạm vi được chốt ngày 02/12/2026: detector YOLO RKNN hiện tại; đầu ra công khai là tâm bounding box chuẩn hóa theo ảnh camera gốc; bỏ Follow và mọi giao tiếp điều khiển robot. LightFC để trống cho lần tích hợp sau, không đưa BoT-SORT/OSNet vào thay thế.

1. Xây dựng core C++17 độc lập phần cứng: kiểu frame/box, kiểm tra dữ liệu, tiền xử lý và ánh xạ letterbox, tâm chuẩn hóa, JSON schema phiên bản 1.
2. Tách decoder YOLO raw6 và runtime RKNN khỏi chương trình camera cũ; giữ model legacy 320x320, RGB, nearest letterbox/padding127 và dequantization từng tensor.
3. Tạo API nhận ảnh RGB/NV12 để project khác dùng camera của họ. Tạo ứng dụng V4L2 riêng, capture frame mới nhất, giới hạn nhịp inference qua cấu hình, xuất JSONL stdout và log stderr.
4. Định nghĩa ITracker và LightFcTracker trống. Detect-only trả ID null, tracking_score null, status detected. Yêu cầu LightFC báo lỗi rõ ràng trước khi mở camera; thêm file RKNN không tự kích hoạt một backend chưa được viết.
5. Kiểm tra bằng compiler host: biên ảnh, letterbox không vuông, box lỗi, tensor DFL định lượng, NMS, xuất JSON không bbox, trạng thái tracker trống, cấu hình và ví dụ tích hợp. Kiểm tra cú pháp RKNN dùng header có sẵn; không coi đó là kiểm tra NPU.
6. Viết hướng dẫn build RV1106, cấu hình, chuẩn đầu ra và hợp đồng LightFC. Đóng gói project sạch sang G:\LUMI\RV_PERCEPTION và ZIP, kiểm tra checksum bản sao.

Giới hạn xác minh: lần này không có model LightFC RKNN, không thực hiện inference LightFC; chưa có SDK ARM hoặc thiết bị camera/NPU để xác nhận build và chạy thực tế trên RV1106.
