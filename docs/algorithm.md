# Thuật toán xác định mức đầy

Cài đặt trong `firmware/lib/fill_logic` (C++). `tools/fill_algorithm.py` là bản Python có cùng quy tắc và cùng giá trị mặc định; hai bộ test (`firmware/test/test_fill`, `tools/tests`) kiểm tra cùng các kịch bản để hai bản không bị lệch nhau.

## 1. Lấy mẫu

- Chỉ đo khi nắp đã đóng hẳn (công tắc hành trình báo đóng) và đã đóng được ít nhất 3 s.
- Mỗi lần đo lấy 5 mẫu từ mỗi cảm biến mức. Hai cảm biến phát xen kẽ, cách nhau 60 ms để tránh chồng tiếng vọng.
- Bỏ mẫu không có tiếng vọng (timeout) và mẫu xa hơn 45 cm. Cần ít nhất 3 mẫu hợp lệ thì mới lấy trung vị; ít hơn thì lần đo đó của cảm biến được coi là không hợp lệ.
- Ngoài lần đo sau mỗi lần đóng nắp, thiết bị đo lại sau mỗi 20 s để theo dõi rác lún và xác nhận trạng thái FULL.

## 2. Quy đổi và hợp nhất

Cho từng điểm đo i:

```
f_i = (D_rỗng,i − d_i) / (D_rỗng,i − D_đầy) × 100     (giới hạn trong 0..100)
f_tb   = trung bình các f_i hợp lệ
f_đỉnh = max các f_i hợp lệ
f_vol  = α · f_tb + (1 − α) · f_đỉnh                   (α = 0,5)
```

`D_rỗng` được hiệu chuẩn riêng cho từng cảm biến bằng lệnh `calibrate` (mặc định 30 cm). `D_đầy` = 5 cm vì vùng mù của HC-SR04 là 2 cm. Khi một cảm biến lỗi, thiết bị tính tiếp bằng cảm biến còn lại.

## 3. Trạng thái

| Trạng thái | Điều kiện |
|---|---|
| EMPTY | f_vol < 10 |
| LOW | 10 ≤ f_vol < 40 |
| MEDIUM | 40 ≤ f_vol < 65 |
| HIGH | 65 ≤ f_vol, chưa đủ điều kiện FULL |
| FULL | f_vol ≥ 80 ở 3 lần đo liên tiếp; hết FULL khi f_vol ≤ 70 |

- Chuyển lên mức cao hơn ngay khi vượt ngưỡng. Chuyển xuống chỉ khi thấp hơn cận dưới của mức hiện tại 3 điểm (trễ trạng thái).
- Rác chất đống: khi `f_đỉnh − f_tb ≥ 15` và `f_đỉnh ≥ 50`, thiết bị gợi ý `level` (san rác) và xét FULL theo `f_tb` thay vì `f_vol`. Một đống rác dưới miệng thùng vì vậy không gây báo đầy giả.

## 4. Sự kiện

So `f_vol` mới với mốc của lần đo trước (Δ):

| Điều kiện | Sự kiện |
|---|---|
| Mức tụt ≥ 25 điểm và còn ≤ 15% | `emptied`, đặt lại mốc và xoá gợi ý |
| Nắp vừa được mở do có người | `deposit`, phân loại theo Δ: `light` < 2 ≤ `small` < 6 ≤ `medium` < 15 ≤ `bulky` |
| Nắp mở từ dashboard và Δ ≥ 2 | `deposit` |
| Nắp vẫn đóng và mức tụt ≥ 3 điểm so với mốc | `settled` (rác lún). Mốc giữ nguyên cho tới khi đủ 3 điểm, nên lún chậm vẫn được cộng dồn |
| Cảm biến không hợp lệ ở 3 lần đo liên tiếp | `sensor_fault`; đo lại được thì `sensor_ok` |

Gợi ý `compress` xuất hiện khi vật `bulky` được bỏ vào lúc f_vol ≥ 60, hoặc khi vật `bulky` vừa bỏ lún xuống mà thùng vẫn ≥ 60%. Gợi ý mất khi f_vol < 60 hoặc khi thùng được đổ.

Mỗi lần nắp mở do có người được tính là một lần bỏ rác, kể cả khi mức gần như không đổi (bao bì nhẹ, kịch bản K3). Do đó một lần mở nắp mà không bỏ gì cũng được tính là `light`.

## 5. Hiệu chỉnh ngưỡng

Mọi ngưỡng nằm trong `fill::Config` (C++) và `Config` (Python). Cách hiệu chỉnh bằng dữ liệu thật:

1. Đọc khoảng cách thô qua Serial Monitor (`[level] A=… cm B=… cm`) hoặc lấy `fill_a`/`fill_b` trong bảng `telemetry` của SQLite.
2. Chạy lại dữ liệu qua `tools/fill_algorithm.py` với `Config` khác nhau và so với nhãn ghi tay của từng kịch bản.
3. Chốt giá trị, sửa đồng thời `config.h` / `fill_logic.h` và `fill_algorithm.py`, chạy cả hai bộ test.
