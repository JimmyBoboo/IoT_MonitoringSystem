# Hướng dẫn Owner A: từ lắp mạch đến quay demo

Tài liệu nội bộ của nhóm, viết cho bản firmware trong repo này (cập nhật ngày 6/12/2026). Tài liệu chi tiết bằng tiếng Anh nằm ở:

- `docs/tests/member-a-tests.md`: kế hoạch test và các bảng ghi kết quả.
- `docs/coreiot/rulechain-and-alerts.md`: RuleChain và Telegram.
- `docs/coreiot/ota-guide.md`: OTA.
- `docs/message-format.md`: định dạng bản tin giữa A và B.

Owner A phụ trách FR1, FR12, T06 (1,5đ), T12 (1đ), T13 (0,5đ) và T14 (2đ), tổng 5 điểm. Ngoài ra A làm TC2/3/4/8/9, chạy 24 giờ, Chương 2, Chương 5, phần của A trong Chương 3–4, bảng tự đánh giá, và quay/dựng video.

## 0. Kiểm tra trên máy tính (không cần board)

```bash
firmware/test_host/run_tests.sh          # 20 kịch bản, 215 kiểm tra: phải ra "ALL TESTS PASSED"
cd coreiot/rulechain && python build_rulechain.py && node test_rulechain.js   # 128 kiểm tra
```

Các test này dùng bản giả lập API, nên chỉ chứng minh logic là đúng. Vẫn phải build bằng PlatformIO và chạy trên board, việc này là **bắt buộc trước khi tích hợp**:

```bash
pio run -d firmware/receiver -e receiver
pio run -d firmware/node -e node
```

Platform đã được ghim ở bản pioarduino 54.03.21-2 (Arduino-ESP32 3.2, ESP-IDF 5.4). Lần build đầu PlatformIO sẽ tự tải toolchain về, mất vài phút.

## 1. Linh kiện và nối dây

| Linh kiện | SL | Nối |
| --- | ---: | --- |
| YoloUNO ESP32-S3 (N8, flash 8 MB) | 3 | `fridge-1`, `freezer-1`, và 1 receiver cắm USB vào PC |
| SHT30 | 2 | Cổng I²C đỏ: SDA GPIO 11, SCL GPIO 12, địa chỉ `0x44` (chân ADDR nối GND) |
| Reed switch + nam châm | 2 bộ | Nối giữa `PIN_REED` (mặc định GPIO 6) và GND. Nam châm sát = cửa đóng |
| LED báo | — | LED có sẵn trên board ở GPIO 48 (Lab 2). Buzzer tùy chọn: đặt `PIN_BUZZER` |
| Nút BOOT | — | Nhấn ngắn: tắt còi/LED. Giữ 3 s: chạy burst đo TC2 |
| Sạc USB 5 V | 2 | Cấp nguồn cho node; không dùng pin |

Mặc định reed switch ở GPIO 6 là suy ra từ cách đánh số chân kiểu Arduino Nano ESP32. **Kiểm tra mặt board trước khi nối.** Nếu dùng chân khác, thêm `-D PIN_REED=4` (ví dụ) vào `build_flags`.

Đặt board ở ngoài tủ, chỉ luồn dây cảm biến (dưới 1 m) qua gioăng cửa.

## 2. Tạo khóa, điền `secrets.h`, nạp firmware

1. Khóa router 2,4 GHz ở **kênh 6** và ghi lại BSSID (MAC của router).
2. Tạo 3 khóa ngẫu nhiên bằng cách chạy lệnh sau 3 lần, lần lượt cho PMK, LMK của node 1 và LMK của node 2:

   ```bash
   python -c "import secrets; print(secrets.token_hex(16))"
   ```

3. Copy file mẫu:
   - `firmware/receiver/include/secrets.h.example` → `secrets.h`
   - `firmware/node/include/secrets.h.example` → `secrets.h`
4. **Receiver:** điền `WIFI_CHANNEL 6` và `ESPNOW_PMK`, `NODE1_LMK`, `NODE2_LMK`. Nạp bằng `pio run -d firmware/receiver -e receiver -t upload`. Dòng đầu tiên receiver in ra có `"mac":"…"`: đó là `RECEIVER_MAC`.
5. **Node 1 (fridge):** điền `NODE_ID 1`, SSID/mật khẩu/BSSID của router, `RECEIVER_MAC`, `ESPNOW_PMK`, `ESPNOW_LMK` (bằng `NODE1_LMK`) và `COREIOT_TOKEN` (token **của thiết bị fridge-1**, không phải token gateway). Nạp bằng `pio run -d firmware/node -e node -t upload`. Mở `pio device monitor`, gõ `mac`, rồi chép MAC này vào `NODE1_MAC` của receiver.
6. Làm tương tự cho node 2 với `NODE_ID 2` và `NODE2_LMK`. Sau đó nạp lại receiver với đủ hai MAC.
7. Nếu upload không thấy cổng: giữ BOOT, nhấn RESET, thả BOOT rồi upload lại (như Lab 2).

## 3. Kiểm tra tại bàn (khoảng 30 phút)

- Receiver in ra dòng `{"node_id":1,"type":"telemetry",…,"sensor_ok":true,"rssi":…}` cho cả hai node.
- Trên node, gõ `status` phải thấy `espnow ok N failed 0`.
- Nhấc nam châm ra: receiver in `door_event` ngay lập tức.
- Gõ thử lệnh JSON vào Serial Monitor **của receiver** (nhớ đóng gateway trước):

  ```json
  {"node_id":1,"cmd":"ping","cmd_seq":77}
  {"node_id":1,"cmd":"set_config","temp_max":13.0,"temp_delay_s":15,"door_max_s":20,"cmd_seq":78}
  {"node_id":1,"cmd":"silence_alarm","cmd_seq":79}
  ```

  Mỗi lệnh phải ra `cmd_status` với `delivered:true`, rồi `ack` cùng `cmd_seq` và `ok:true`.
- Ngưỡng mặc định của fridge là 5 °C, nên ở nhiệt độ phòng LED sẽ nhấp nháy sau 15 s. Đây là bằng chứng FR12. Nhấn BOOT ngắn để tắt.
- Gõ `tmax 4.5` trên node: node gửi `config_report` có `local_request:true`, và lặp lại mỗi 5 s cho đến khi có `set_config`.
- Nếu `sensor_ok:false`: kiểm tra cổng I²C và dây. Lúc đó temperature in ra là `null` và không gây báo động nhiệt.

## 4. CoreIOT: RuleChain (T12) và Telegram (T13)

1. Cần profile `cold-unit` và hai thiết bị `fridge-1`, `freezer-1`. Gateway của B phải gửi `{"device":"fridge-1","type":"cold-unit"}` lên topic `v1/gateway/connect`. Nếu gateway chưa xong, tạo thiết bị thử `fridge-test` với profile `cold-unit`.
2. Tạo bot Telegram bằng @BotFather để lấy token. Nhắn cho bot một tin, mở `https://api.telegram.org/bot<TOKEN>/getUpdates` để lấy `chat.id`. Sau đó chạy:

   ```bash
   cd coreiot/rulechain
   python build_rulechain.py --bot-token <TOKEN> --chat-id <CHAT_ID> -o cold_unit.local.json
   ```

3. Vào **Rule chains → Import**, chọn `cold_unit.local.json`, rồi **Apply**. Sau đó vào **Device profiles → cold-unit → Default rule chain = Cold Unit**.
4. Đặt attribute cho từng thiết bị:
   - Shared: `temp_max` (5.0 / −15.0), `temp_delay_s` 15, `door_max_s` 20.
   - Server: `inactivityTimeout` 90000.
5. Thử với thiết bị giả kiểu Lab 1:

   ```bash
   pip install "paho-mqtt>=2.0"
   python tools/coreiot_device_sim.py --token <token fridge-test> --scenario high_temp   # rồi door, sync, offline
   ```

6. Nếu node script báo lỗi TBEL: mở node đó, đổi ngôn ngữ sang JavaScript. Bản JS đã có sẵn trong node.

## 5. OTA (T14)

1. Nạp build 1 qua USB.
2. Chạy `pio run -d firmware/node -e node_ota_v2` để có `.pio/build/node_ota_v2/firmware.bin` (build 2).
3. Trên CoreIOT: **OTA updates → +**. Title `cold-unit-node`, version `2`, profile `cold-unit`, checksum SHA-256. Gán package riêng cho `fridge-1` trước.
4. Gõ `ota` trên node, hoặc qua receiver: `{"node_id":1,"cmd":"start_ota","cmd_seq":81}`. Theo dõi DOWNLOADING → UPDATED và `fw_build` đổi từ 1 sang 2.
5. Ghi lại dòng `rollback: bootloader/software` mà node in lúc khởi động.
6. Demo rollback: build `node_ota_rollback` (version `3`). Node sẽ quay về build 2 sau 120 s, và CoreIOT hiện `fw_state=FAILED` kèm lý do.
7. Muốn dùng HTTPS có kiểm chứng chứng chỉ: đặt `COREIOT_HTTP_BASE "https://app.coreiot.io"` và định nghĩa `COREIOT_ROOT_CA`. Node sẽ tự đồng bộ giờ NTP trước khi kiểm tra.

## 6. Đo kiểm và chạy 24 giờ

| Test | Cách làm | Công cụ |
| --- | --- | --- |
| TC2 | Giữ BOOT 3 s rồi đi ra vị trí đo (1, 5, 10 m, qua cửa tủ); node gửi 500 gói, không gửi lại | `python tools/tc2_espnow_loss.py --port COMx --node 1 --label "10 m"` |
| TC3 | Làm ấm cảm biến lên trên 5 °C; Telegram báo "above the limit for … s" | Bảng trong `member-a-tests.md` |
| TC4 | Để cửa mở hơn 20 s rồi đóng lại | như trên |
| TC8 | OTA từ build 1 lên 2; ghi thời gian | log trên node |
| TC9 | Rút nguồn một node, chờ `NodeOffline`, rồi cắm lại | Telegram |
| 24 giờ | **Bắt đầu ngay tối nay.** Nếu gateway chưa sẵn sàng, ghi log trực tiếp từ receiver | `python tools/serial_logger.py --port COMx --out logs/run_24h.jsonl` |

## 7. Phối hợp với B

- **Trang web của node (T07):** dùng `node_api.h`.
  - `node_snapshot()` lấy số đo, ngưỡng và cờ `config_pending`.
  - Sau khi kiểm tra PIN, gọi `node_request_temp_max(c)`.
  - Có thể viết `web_server_tick()` để gọi `server.handleClient()`.
- **Gateway:**
  - Kết nối node với `"type":"cold-unit"`, và gửi lại `connect` khi node xuất hiện trở lại.
  - Chỉ publish `temp_max_req` khi `config_report` có `local_request:true`.
  - Chờ `ack` theo `cmd_seq`. Nếu `ok:false` thì báo lỗi ngay, không gửi lại.
  - Dữ liệu phát lại từ bộ đệm phải có `backfill:true`.
  - Sau 90 s không có dữ liệu thì gửi `node_online:false`; khi node có lại thì gửi `node_online:true`.
  - Thấy `fw_version` khác `fw_build` thì gửi `start_ota`.
- **Commit bằng tài khoản GitHub của chính bạn**, vì lịch sử commit dùng để chấm phần đóng góp. Mở PR để B review.
- **Báo cáo:** bản nháp nằm trong `docs/report/`. Nhớ ghi rõ mức độ dùng công cụ AI.
