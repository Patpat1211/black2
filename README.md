# Pokémon Legend Black 2 — iOS Emulator & Real-Time Co-op (iOS ↔ Android)

Ứng dụng giả lập **Nintendo DS native cho iOS** (nhúng lõi **melonDS 1.0 No-JIT Cached Interpreter**, chạy mượt 60 FPS không cần JIT trên iPhone thường) tích hợp sẵn **LBC1 Real-Time Co-op Engine** dùng chung cho cả **iOS ↔ iOS** và **iOS ↔ Android**.

## Tính năng chính
- **Không chiếu lại hình ảnh / không delay render**: Mỗi máy tự chạy ROM cục bộ 60 FPS, chỉ truyền gói trạng thái nhị phân `LBC1` (CRC32, UDP cổng `39452`).
- **Tự động nhận diện ROM `LEGEND B2 (IREO)`** và vá không phá hủy `ArenaHi` (`0x023A83A0 → 0x023A7800`) trong RAM để mở vùng mailbox Co-op `LBC1` mà không sửa file `.nds` gốc.
- **Khiên bảo vệ Save Người chơi trước & Level Cap (`0x023BFC8C`)**:
  - Giữ nguyên cờ cốt truyện của người chơi tiến độ cao (`ShadowWorldManager` Monotonic Safe Merge).
  - Chặn rò rỉ mở khóa sớm `Lv. 79 (Flag 0x0375)` / `Lv. 100 (Flag 0x0960)` cho khách đi sau.
  - **Co-op Battle Level Sync**: tạm hạ cấp & chỉ số Pokémon vượt trần của khách về đúng `HostLevelCap` trong trận đánh chung và hoàn trả 100% sau trận.

## Tải file `.ipa` và cài lên 2 máy iPhone để test Co-op
1. Tải **`PokemonLegendBlack2-iOS.ipa`** từ mục **[Releases (latest-ipa)](https://github.com/Patpat1211/black2/releases/tag/latest-ipa)** hoặc tab **Actions → Build Pokemon Legend Black 2 iOS (.ipa)**.
2. Cài file `.ipa` lên cả 2 máy iPhone bằng **Sideloadly / AltStore / SideStore / TrollStore / ESign / Feather**.
3. Chép file `Pokemon.Legend.Black.2.Beta.4.0.2.nds` vào iPhone (qua Files / AirDrop) rồi mở app → bấm **Chọn ROM** → bấm **VÀO GAME**.
4. Kết nối 2 máy iOS chơi chung:
   - Cho 2 máy iPhone bắt chung 1 mạng Wi-Fi (hoặc máy 1 bật **Điểm truy cập cá nhân / Personal Hotspot** cho máy 2 bắt).
   - **Máy 1 (Host)**: Mở **Phòng Co-op → Tạo phòng (Host) → Mở phòng Host ngay**. Ghi chú địa chỉ **IP Wi-Fi / Hotspot** hiển thị trên màn hình.
   - **Máy 2 (Join)**: Mở **Phòng Co-op → Vào phòng (Join) → Quét phòng iOS & Android quanh đây** (hoặc nhập thẳng IP của Máy 1 rồi bấm **Kết nối IP trực tiếp**).
   - Khi góc trên màn hình hiện chấm xanh + tên máy kia + Ping ms, bấm **Menu (`≡`) → Gửi lời mời Co-op Battle (Test 2 máy)** để kiểm chứng đồng bộ thời gian thực giữa 2 máy.

Xem chi tiết kết quả mổ xẻ nhị phân ROM & APK tại [docs/DISSECTION_AND_COOP_DESIGN.md](docs/DISSECTION_AND_COOP_DESIGN.md).
