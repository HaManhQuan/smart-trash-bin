# Phần cứng và đấu nối

## Gán chân ESP32 DevKit (ESP32-WROOM-32)

| Thiết bị | Chân ESP32 | Ghi chú |
|---|---|---|
| HC-SR04 #1 (phát hiện người): TRIG / ECHO | GPIO 23 / 22 | ECHO qua chia áp nếu dùng bản 5 V |
| HC-SR04 mức A: TRIG / ECHO | GPIO 19 / 18 | Đo xen kẽ với B |
| HC-SR04 mức B: TRIG / ECHO | GPIO 32 / 33 | Gắn đối diện A |
| Servo SG90: tín hiệu | GPIO 13 | Nguồn 5 V riêng, chung GND |
| Công tắc nắp đóng | GPIO 27 | Nối xuống GND, dùng điện trở kéo lên nội; LOW = nắp đóng |
| LED xanh / đỏ | GPIO 25 / 14 | Mỗi LED một điện trở 220–330 Ω |

Chân được chọn tránh các chân strapping (0, 2, 5, 12, 15) và các chân chỉ vào (34–39). Bảng chân nằm trong `firmware/include/config.h`.

## Nguồn

- Servo cấp từ nhánh 5 V – 2 A riêng, có tụ 470–1000 µF gần servo, GND chung với ESP32. Không cấp servo từ chân 3V3 hoặc 5V của board.
- HC-SR04 bản 5 V xuất ECHO 5 V: dùng cầu chia áp (ví dụ 1 kΩ / 2 kΩ) trước khi vào GPIO, hoặc dùng bản HC-SR04 hỗ trợ 3,3 V.

## Lắp đặt

- Hai cảm biến mức gắn dưới nắp hoặc thành trên, hướng thẳng xuống, mỗi cái nhìn một nửa lòng thùng.
- Mức "đầy" cách cảm biến khoảng 5 cm (`DEFAULT_FULL_CM`).
- Cảm biến phát hiện người gắn ở mặt trước, hướng ra ngoài, ngang tầm tay.
- Góc servo đóng/mở chỉnh bằng `SERVO_CLOSED_DEG` / `SERVO_OPEN_DEG` theo cơ cấu nắp thực tế.
- Chưa gắn công tắc nắp thì đặt `USE_LID_SWITCH 0`: firmware coi nắp đã đóng khi servo về góc đóng, và không phát hiện được kẹt nắp.

## LED

| LED | Ý nghĩa |
|---|---|
| Xanh sáng | Bình thường |
| Đỏ sáng | Thùng đầy |
| Đỏ nhấp nháy | Kẹt nắp hoặc cả hai cảm biến mức lỗi |
