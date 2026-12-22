# Thùng rác thông minh – tự mở nắp và giám sát mức đầy qua MQTT

Bài tập lớn học phần **IoT và Ứng dụng (IT4735)**, Trường Công nghệ Thông tin và Truyền thông – Đại học Bách khoa Hà Nội.

ESP32 dùng một cảm biến siêu âm phát hiện người để mở nắp bằng servo, và hai cảm biến siêu âm đo mức rác ở hai điểm. Mức đầy được tính theo thể tích từ mức trung bình và mức đỉnh, theo dõi xu hướng theo thời gian, phát hiện từng lần bỏ rác / đổ rác. Dữ liệu gửi qua MQTT tới Mosquitto, Node-RED lưu vào SQLite, hiển thị trên dashboard và cảnh báo qua Telegram.

![Dashboard](docs/images/dashboard.png)

## Kiến trúc

```
HC-SR04 ×3, công tắc nắp ──► ESP32 ──► servo, LED            (nắp chạy cả khi mất mạng)
                               │  lọc trung vị, hợp nhất 2 điểm, máy trạng thái nắp, sự kiện
                               ▼ WiFi / MQTT (telemetry, event, alert, status-LWT)
                          Mosquitto ◄──── cmd (open/close/measure/calibrate)
                               ▼
                           Node-RED ──► SQLite (lịch sử), Dashboard 2.0, Telegram
```

| Thư mục | Nội dung |
|---|---|
| `firmware/` | Firmware ESP32 (PlatformIO, Arduino). `lib/fill_logic` là thuật toán mức đầy, viết bằng C++ thuần nên chạy được unit test trên máy tính |
| `server/` | `docker compose`: Mosquitto (tài khoản + ACL theo thiết bị) và Node-RED (flow, dashboard, SQLite, Telegram) |
| `tools/` | `fill_algorithm.py`: bản Python của thuật toán để thử ngưỡng trên dữ liệu thật; `simulator.py`: thùng rác giả lập, dùng khi chưa có phần cứng |
| `docs/` | [Giao thức MQTT](docs/mqtt-protocol.md), [thuật toán](docs/algorithm.md), [phần cứng và đấu nối](docs/hardware.md) |

## Chạy server

Cần Docker Desktop.

```bash
cd server
cp .env.example .env        # đổi toàn bộ mật khẩu; điền TELEGRAM_* nếu cần cảnh báo Telegram
docker compose up -d --build
```

- Dashboard: http://localhost:1880/dashboard
- Node-RED editor: http://localhost:1880
- MQTT: cổng 1883, chỉ nhận kết nối có tài khoản (`DEVICE_USERS`, `NODERED_MQTT_*` trong `.env`)

Khi demo, máy chạy server và ESP32 cần chung một mạng 2,4 GHz (hotspot điện thoại hoặc router riêng). WiFi của trường có thể chặn kết nối giữa các thiết bị.

## Chạy thử không cần phần cứng

```bash
pip install -r tools/requirements.txt
python tools/simulator.py --password <mật khẩu bin01 trong DEVICE_USERS> --scenario demo --speed 5
```

Kịch bản `demo` chạy lần lượt: bao bì nhẹ, rác nhỏ, vật cồng kềnh rồi lún, rác dồn một phía, kẹt nắp, đầy, đổ rác, lỗi cảm biến; sau đó chuyển sang bỏ rác ngẫu nhiên. Thêm `--crash-at 60` để giả lập mất điện, khi đó broker gửi LWT `offline`. Các nút trên dashboard gửi lệnh tới simulator giống như tới ESP32.

## Nạp firmware

Cần [PlatformIO](https://platformio.org/) (extension VS Code hoặc `pip install platformio`).

```bash
cd firmware
cp include/secrets.example.h include/secrets.h   # WiFi, IP máy chạy server, tài khoản MQTT của thùng
pio run -e esp32dev -t upload
pio device monitor
```

- Lần đầu lắp: để thùng rỗng, đóng nắp, bấm **Hiệu chuẩn (thùng rỗng)** trên dashboard.
- Cập nhật qua WiFi (OTA): `OTA_PASSWORD=<mật khẩu> pio run -e esp32dev_ota -t upload`.
- Chân, thời gian và ngưỡng nằm trong `firmware/include/config.h`.

## Kiểm thử

```bash
cd firmware && pio test -e native        # thuật toán C++ (15 test)
python -m pytest tools/tests             # bản Python, cùng các kịch bản
```

GitHub Actions chạy cả hai bộ test và build firmware cho ESP32 ở mỗi lần push.

## Chức năng theo đề cương

| Mã | Chức năng | Vị trí trong mã nguồn |
|---|---|---|
| F1 | Mở nắp tự động: ≤ 30 cm ×2 lần đọc, giữ mở khi còn người trong 40 cm, đóng sau 5 s, tối đa 30 s | `firmware/src/lid_controller.*` |
| F2, F3 | Đo 2 điểm, trung vị 5 mẫu, chờ ổn định 3 s, theo dõi lún | `firmware/src/level_sampler.h`, `lib/fill_logic` |
| F4 | MQTT telemetry/event/alert, LWT, tự kết nối lại, giữ sự kiện khi mất mạng | `firmware/src/net.*` |
| F5 | Dashboard, biểu đồ 24 giờ, nhật ký sự kiện, thống kê, lưu SQLite | `server/nodered/data/flows.json` |
| F6 | EMPTY/LOW/MEDIUM/HIGH/FULL, trễ trạng thái 80/70 | `lib/fill_logic` |
| F7 | Sự kiện bỏ rác (nhẹ/nhỏ/vừa/cồng kềnh), đổ rác, gợi ý san/nén | `lib/fill_logic` |
| F8 | Cảnh báo LED, dashboard, Telegram (đầy, kẹt nắp, lỗi cảm biến, offline) | `firmware/src/main.cpp`, `flows.json` |
| F9 | Tài khoản/mật khẩu broker, ACL theo thiết bị, TLS tuỳ chọn (`MQTT_TLS`) | `server/mosquitto/config`, `secrets.example.h` |
| F10 | Lệnh open/close/measure/calibrate từ dashboard, OTA | `firmware/src/main.cpp`, `net.cpp` |

Kịch bản K3–K9 của đề cương được kiểm tra tự động bằng các test trong `firmware/test/test_fill` và `tools/tests`. K1, K2, K10, K11 cần chạy trên phần cứng thật.
