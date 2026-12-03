# Follow-mode test stub

**Test stub, real controller owner will replace it.** Toàn bộ luật vận tốc nằm trong
`sim/follow_stub.js`. Follow mode mặc định tắt. Estimator và perception được dùng
nguyên qua bridge hiện có. Bật Follow test stub ở phần Robot để thử.
Mở **Follow test stub parameters** dưới đồ thị để sửa mọi tham số.

## Config và giao diện

`new FollowController(config).update(TargetState, dt)` trả `{v, w, debug}`.
v dương tiến, v âm lùi, w dương quay trái. Sai số hướng dương bên phải tạo w âm.
State mới từ mỗi phản hồi WS là một object mới. Giữ nguyên reference đó giữa hai
phản hồi để bộ đếm command timeout nhận ra trường hợp mất cập nhật.
`setRearClearance({ok, reason})` cấp kết quả sensor phía sau của simulator.
`observeAppliedVelocity(v)` cấp vận tốc thực sau actuator để tính budget.

Một object `controller.config` chứa toàn bộ giá trị đang dùng. `FOLLOW_DEFAULTS`
khai báo bộ mặc định, `CONVERGENCE_PRESET` khai báo bộ thử nghiệm tùy chọn.
Mọi trường có ô nhập trên UI. Chỉnh config/reset/đổi mục tiêu tạo lại trạng thái
điều khiển và dừng lệnh cũ. Sidecar lưu bản config trên từng frame.

| Nhóm | Mặc định |
|---|---|
| Quay | k_w=1,5 /s, w_max=1 rad/s, heading_deadband_deg=2° |
| Tiến | k_v=0,6 /s, v_fwd_max=1 m/s, v_min_move=0,1 m/s, fallback=0,4 m/s |
| Hướng / clipping | heading_slow_deg=30°, turn_in_place_deg=25°, side_clip_factor=0,5 |
| Ramp | far_ramp_px=20 px, far_stop_inset_px=0 px |
| Khoảng cách | d_near/d_far khởi tạo từ Config của estimator, hiện 1/2 m |
| Vào/ra lùi | reverse_enabled=true, enter=5 px, exit=−10 px, confirm=0,15 s |
| Tốc độ lùi | k_r=0,5 /s, v_rev_min=0,05, v_rev_max=0,25, v_rev_clipped=0,2 m/s |
| Budget | max_reverse_dist_m=1 m, max_reverse_time_s=4 s, budget_reset_s=1 s |
| Dwell / rear | dwell=0,3 s, rear_clearance_m=0,5 m, rear_person_radius_m=0,25 m |
| Cảnh báo / quay lùi | collision_risk_m=0,4 m, reverse_turn_scale=0,5 |
| Giới hạn tốc độ thay đổi | a_fwd=1, a_rev=0,5, a_brake=2 m/s², alpha_max=3 rad/s² |
| Timeout / actuator | cmd_timeout_s=0,3 s, actuator_lag_s=0, command_delay_s=0 |
| Ngưỡng đứng yên | stopped_speed_mps=0,001 m/s |

Giữ nguyên các placeholder người dùng cung cấp. Các giả định bổ sung là ramp 20 px,
timeout 0,3 s, bán kính người dùng cho rear sensor 0,25 m và ngưỡng đứng yên 1 mm/s.
Reverse được cho phép trong config nhưng chỉ hoạt động sau khi bật follow mode.
Giới hạn tiến 1 m/s có thể không theo kịp người đi 1,4 m/s.

## Luật vận tốc và state machine

Deadband trừ 2° khỏi độ lớn sai số trước khi nhân k_w, giữ liên tục tại ranh giới.
Quay được áp dụng trong FAR/IN_BOX/OFF_CENTER/TOO_NEAR/HOLD, giảm tỷ lệ khi lùi.
FAR nhân tốc độ cơ sở với heading factor, smoothstep của khoảng cách pixel tới
điểm dừng ramp, và hệ số clipping. Vượt 25° chỉ yêu cầu quay.
IN_BOX/OFF_CENTER yêu cầu v=0.

Vào REVERSE cần TOO_NEAR, range_error_px>5, xác nhận liên tục, rear clear và còn budget.
Điều kiện mất ở giữa sẽ xóa confirm timer. REVERSE tiếp tục theo dõi hướng ngay cả khi
target lệch ngang. Thoát lùi đưa về HOLD. Budget được giữ qua các lần HOLD ngắn;
reset cần một khoảng liên tục có mẫu hợp lệ ngoài TOO_NEAR.
Confirm chỉ tiến khi nhận mẫu mới, nên giữ lại một mẫu gần duy nhất không tự xác nhận lùi.
Stale/lost/timeout cắt cả v/w tức thời và xóa queue/lag của actuator.

Slew áp dụng sau quyết định vùng. Do đó khi chuyển sang HOLD hoặc ROTATE_ONLY,
v có thể còn một đuôi phanh ngắn. HOLD bắt đầu đếm dwell sau khi tốc độ thực
đã về ngưỡng đứng yên. Lệnh đổi dấu phải qua zero trước khi tăng tốc chiều mới.
Quãng đường lùi trong đuôi phanh vẫn được tính vào budget.
Budget được kiểm tra theo bước 1/30 s nên thời gian có thể vượt ngưỡng tối đa một bước,
cộng đuôi phanh. HOLD hủy lệnh lùi còn chờ trong command delay và chuyển thẳng sang
lệnh phanh hiện tại. Khi bật lag, phần quán tính vẫn được mô phỏng và cộng vào budget.
SAFE_STOP bỏ qua toàn bộ ramp, slew và actuator memory.

Rear sensor kiểm tra nửa đĩa phía sau robot, có bù bán kính người. Hàm cũng hỗ trợ
wall AABB và được kiểm thử ở robot yaw khác 0. Cảnh hiện tại có mặt sàn và người,
không có wall geometry, nên integration truyền danh sách wall rỗng.
Collision-risk indicator lấy khoảng cách Euclid trên sàn tới điểm giày thật của
target. Giá trị ground truth này chỉ dùng hiển thị/ghi log.

Sidecar thêm `v, w, state, reason` ở cấp frame. `follow` chứa config, debug,
enabled và `applied_v/applied_w`. Khi manual override, frame mang state MANUAL.
Đồ thị 10 giây vẽ lệnh v/w, distance_m mới nhất và khoảng cách chân thật.

## Các điểm cần diễn giải

1. Estimator định nghĩa range_error_px=0 bên trong hộp, nên nó không thể đạt −10 px
   ngay trên cạnh dưới. Điều kiện thoát lùi dùng
   **bottom_offset_px = p_smoothed.y − box.bottom**. Đó là −10 px khi chân vượt
   lên trên cạnh dưới 10 px. Debug trả riêng bottom_offset_px.
2. Smoothstep mặc định về 0 ngay cạnh trên làm robot tiến tiệm cận 2 m.
   Budget lùi 4 s cũng có thể hết trước khi từ 0,7 m vào dải. Các kết quả này
   được giữ nguyên trong bộ mặc định.
3. Theo lựa chọn của người dùng, preset **Convergence experiment** dùng budget 6 s
   và điểm dừng ramp dịch vào hộp 7 px. Khi đã trong dải và tốc độ yêu cầu còn
   tối đa 1 mm/s, preset kết thúc tiến bằng lệnh 0 để tránh bò tiệm cận mãi.
   Mặc định có inset=0 nên không áp dụng kết thúc tiến này.
4. Với actuator lag, tốc độ thực tiệm cận 0. Ngưỡng đứng yên 1 mm/s cho phép đếm
   dwell sau khi phần đuôi này đủ nhỏ. Không dùng ngưỡng đó để bỏ giới hạn slew.
5. Bài vòng kín phía dưới dùng khoảng cách **tới chân** và cấp partial bbox của
   một track được duy trì. Nó kiểm thử controller với estimator thật.
   Trong cảnh 3D, ô Standing distance đo tới gốc người, mũi giày gần hơn khoảng
   0,15 m. Bộ lọc visibility 30% vẫn áp dụng. Nếu người quá gần và không đủ
   visibility, target_lost sẽ gây SAFE_STOP.

## Kết quả vòng kín

Chạy 60 s, dt=1/30 s, người đứng yên chính giữa, Config estimator mặc định,
rear clear, không nhiễu, delay/lag tắt. Python estimator thật nối với JS controller
qua JSON-lines trong tiến trình Node headless.
Settling yêu cầu nằm trong dải 1–2 m và |v|≤0,01 m/s cho toàn bộ phần còn lại.
Cột overshoot đo độ đi sâu vào dải sau khi vượt ranh giới 1 m hoặc 2 m.
Không kịch bản nào vượt sang cạnh đối diện hoặc đổi dấu vận tốc qua lại.

| Preset | Ban đầu | Settling | Dừng hẳn | Khoảng cách cuối | Overshoot vào dải |
|---|---:|---:|---:|---:|---:|
| Requested defaults | 0,7 m | chưa vào dải | 4,23 s | 0,9881 m | 0 |
| Requested defaults | 3 m | chưa vào dải | chưa dừng | 2,0132 m | 0 |
| Convergence experiment | 0,7 m | 5,77 s | 5,77 s | 1,0648 m | 0,0648 m |
| Convergence experiment | 3 m | 10,77 s | 28,33 s | 1,8728 m | 0,1272 m |

Bộ mặc định ở 0,7 m dừng vì `reverse budget exhausted`. Ở 3 m vẫn còn
v=0,000234 m/s sau 60 s. Bộ hội tụ dừng với v=w=0 trong cả hai tình huống.
Nhãn estimator ở tình huống tiến hội tụ có thể còn FAR do hysteresis vào hộp,
dù điểm chân đã nằm trong dải và controller đã dừng.

## Kiểm thử

```powershell
npm test --prefix sim
py -3.13 -m pytest -p no:cacheprovider sim/tests/test_follow_loop.py -q
py -3.13 -m sim.tests.closed_loop
# Khi server simulator đang chạy
node sim/tests/follow_browser.mjs
```

Unit tests kiểm tra dấu, deadband liên tục, clipping/ramp, điều kiện quay tại chỗ,
confirm chống spike, hysteresis, fallback bottom-clipped, budget latch/reset,
rear blocking, dwell đổi hướng, stale/lost/timeout, slew, braking và lag/delay.
Browser test kiểm tra mặc định OFF, config có đủ trường, tiến/lùi, safe-stop,
collision indicator và sidecar có đủ lệnh/state/reason.
