# Giao thức MQTT

Broker: Eclipse Mosquitto 2, MQTT 3.1.1, cổng 1883. Không cho kết nối ẩn danh. Mỗi thùng dùng một tài khoản trùng với `device_id` và chỉ được đọc/ghi trong `smartbin/<device_id>/#` (ACL). Node-RED dùng tài khoản riêng, có quyền trên `smartbin/#`.

## Topic

| Topic | Chiều | QoS | Retain | Nội dung |
|---|---|---|---|---|
| `smartbin/<id>/telemetry` | thiết bị → server | 0 | Không | Gửi định kỳ 10 s, ngay sau mỗi lần đo, khi nắp đổi trạng thái hoặc khi `fill_vol` đổi từ 5 điểm trở lên |
| `smartbin/<id>/event` | thiết bị → server | 1 | Không | Bỏ rác, đổ rác, rác lún, kẹt nắp, hiệu chuẩn |
| `smartbin/<id>/alert` | thiết bị → server | 1 | Không | Đầy / hết đầy, cảm biến lỗi / hoạt động lại |
| `smartbin/<id>/status` | thiết bị → server | 1 | Có | `online` khi kết nối; `offline` do broker gửi (LWT) khi thiết bị mất kết nối đột ngột |
| `smartbin/<id>/cmd` | server → thiết bị | 1 | Không | Lệnh điều khiển từ dashboard |

Thời gian do Node-RED gắn khi nhận bản tin. Khi mất mạng, thiết bị giữ tối đa 24 bản tin event/alert gần nhất và gửi lại khi kết nối lại; telemetry không được giữ.

## telemetry

```json
{"id":"bin01","fill_vol":42,"fill_avg":38,"fill_peak":55,"fill_a":55,"fill_b":21,
 "state":"MEDIUM","lid":"closed","hint":"level","deposits":12,"rssi":-61,"uptime":3605}
```

| Trường | Kiểu | Mô tả |
|---|---|---|
| `fill_vol` | int \| null | Mức đầy theo thể tích, % (`null` khi cả hai cảm biến mức đều lỗi) |
| `fill_avg`, `fill_peak` | int | Mức trung bình và mức đỉnh của 2 điểm đo, % |
| `fill_a`, `fill_b` | int \| null | Mức tại điểm A, B; `null` nếu lần đo đó không hợp lệ |
| `state` | string | `UNKNOWN`, `EMPTY`, `LOW`, `MEDIUM`, `HIGH`, `FULL` |
| `lid` | string | `closed`, `opening`, `open`, `closing`, `jammed` |
| `hint` | string | `none`; `level` (rác dồn một phía, nên san); `compress` (vật cồng kềnh nén được, nên nén) |
| `deposits` | int | Số lần bỏ rác từ lúc khởi động |
| `rssi` | int | Cường độ WiFi, dBm |
| `uptime` | int | Thời gian chạy, giây |

## event

| `type` | Trường thêm | Ý nghĩa |
|---|---|---|
| `deposit` | `delta` (điểm %), `size`, `fill_vol` | Một lần bỏ rác. `size`: `light` (Δ < 2), `small` (Δ < 6), `medium` (Δ < 15), `bulky` (Δ ≥ 15) |
| `emptied` | `fill_vol` | Thùng được đổ: mức tụt ít nhất 25 điểm và còn dưới 15% |
| `settled` | `delta`, `fill_vol` | Rác lún từ 3 điểm trở lên khi nắp vẫn đóng |
| `lid_jam` / `lid_jam_cleared` | | Nắp không đóng được sau 3 lần thử / đã đóng lại |
| `calibrated` | `empty_a`, `empty_b` (cm) | Đã lưu khoảng cách thùng rỗng mới |

```json
{"id":"bin01","type":"deposit","delta":18.5,"size":"bulky","fill_vol":33}
```

## alert

| `type` | Trường thêm | Ý nghĩa |
|---|---|---|
| `full` | `fill_vol` | Thùng đầy (`f_vol` ≥ 80% ở 3 lần đo liên tiếp) |
| `full_cleared` | `fill_vol` | Hết đầy (`f_vol` ≤ 70%) |
| `sensor_fault` | `sensor` (`A`/`B`) | Cảm biến mức không đo được ở 3 lần đo liên tiếp |
| `sensor_ok` | `sensor` | Cảm biến mức đo lại được |

## cmd

Payload JSON `{"cmd":"<lệnh>"}`. Thiết bị cũng nhận chuỗi thuần như `open`.

| Lệnh | Tác dụng |
|---|---|
| `open` | Mở nắp và giữ mở tối đa 5 phút (để thay túi) |
| `close` | Đóng nắp |
| `measure` | Đo mức ngay khi nắp đã đóng và rác đã ổn định |
| `calibrate` | Lần đo kế tiếp được lấy làm khoảng cách thùng rỗng của từng cảm biến, lưu vào NVS. Chỉ chạy khi thùng rỗng |
| `reboot` | Khởi động lại ESP32 |
