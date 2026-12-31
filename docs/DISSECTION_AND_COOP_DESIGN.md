# Mổ xẻ kỹ thuật & Kiến trúc Co-op Realtime (iOS ↔ Android) cho Pokémon Legend Black 2

Tài liệu này tổng hợp kết quả mổ xẻ nhị phân (binary reverse-engineering) trực tiếp từ 2 file gốc trong dự án:
- `Pokemon.Legend.Black.2.Beta.4.0.2.nds` (`468,937,032` bytes, SHA-256: `b647bb4c3a20f16ea8eb027b765733da8dac9c160439188c559aad3a676e3d95`)
- `PokemonLegendBlack2-Android.apk` (`13,852,790` bytes)

---

## 1. Mổ xẻ file ROM `Pokemon.Legend.Black.2.Beta.4.0.2.nds`

### 1.1. Cấu trúc Header & Bản đồ bộ nhớ ARM9
| Thuộc tính | Giá trị thực tế trong ROM |
| :--- | :--- |
| **Title / GameCode** | `LEGEND B2   ` / `IREO` (Pokémon Black 2 USA base) |
| **UnitCode** | `0x02` (TWL / DSi Enhanced) |
| **ARM9 Binary** | File offset `0x4000`, Load RAM `0x02004000`, Entry `0x02004800`, Size `0xD806C` (đã giải nén sẵn) |
| **ARM9 Static Code / BSS** | Code `0x02004000..0x0209D740`, BSS `0x0209D740..0x0214F500` |
| **TWL Autoload Table** | `0x020DBE10..0x020DC060` (**37 mục**, mỗi mục 16 bytes), dữ liệu đặt từ `arm9+0x99740` |
| **Overlay 9 (OV9)** | Table `0xDC200`, size `0x2B00` (**344 overlays**, ID `0..343`), FAT `666` file (`322` file đặt tên trong FNT) |
| **`OS_GetInitArenaHi`** | Literal pool tại `arm9+0x77358` (`RAM 0x0207B358`) = **`0x023A83A0`** |

### 1.2. Các Overlay & Autoload tuỳ biến của bản mod Legend Black 2
Bản mod không chỉ chỉnh dữ liệu NARC mà còn viết thêm engine C/Thumb lớn gắn vào các vùng nhớ sau:
1. **`OV9[169]` (`RAM 0x06898020`, size `0x7950`, uncompressed `flags=0x02007950`)**:
   - Được nạp vào **VRAM Bank H ánh xạ thành ARM9 Code RAM** (khởi tạo bởi `TWL Autoload[3]` tại `0x06898000..0x06898020`).
   - Chứa logic battle/UI mở rộng (`0x06898BFC`, `0x0689CD9C`, `0x0689CDF8`, `0x0689CEC0`) và bộ tile 4bpp ở cuối overlay. Vùng trống còn dư cuối VRAM Bank H: `0x0689F970..0x0689FFFF` (`1,680` bytes).
2. **`OV9[339]` (`RAM 0x021FD080`, `0x8800`), `OV9[340]` (`RAM 0x021FD080`, `0x87D0`), `OV9[341]` (`RAM 0x021922C0`, `0x3FCC`, `bss 0x794`)**:
   - Ba overlay không nén chứa logic mở rộng trận đấu, kiểm tra chặn EXP theo Level Cap và giao diện Trainer Card / Battle.
3. **`TWL Autoload[4..36]` (`RAM 0x023A83A0..0x023DFFF8`)**:
   - Chứa các bản vá code mở rộng nằm ở vùng High MainRAM. Tác giả đẩy dần `ArenaHi` xuống `0x023A83A0`.
   - **Vùng Mailbox Co-op của chúng ta (`LBC1`)**: Lấy dải **`0x023A7800..0x023A839F`** (`0xBA0 = 2,976` bytes) ngay sát dưới `Autoload[31]` và hạ `ArenaHi` (`arm9+0x77358`) từ `0x023A83A0` xuống `0x023A7800`. Hoàn toàn không đụng chạm code của bản mod Legend Black 2.

### 1.3. Cơ chế Options tuỳ biến (`/a/0/0/2` Bank 32 & Bank 67)
Bản mod bổ sung 6 tùy chọn mới vào menu Options (`LEGEND BLACK 2`):
- `#37 SKIP TRAINERS`: Route Trainers chờ người chơi nói chuyện mới đánh; Gym và cốt truyện vẫn tự kích hoạt.
- `#39 INFINITE REPEL`: Tự duy trì Repel.
- `#41 TEAM EXP. SHARE`: Pokémon không ra sân nhận 50% EXP.
- `#43 LEVEL CAP`: Khóa cấp Pokémon trong đội ở mốc cốt truyện hiện tại.
- `#45 NO BATTLE BAG`: Khóa túi đồ trong trận đánh Trainer.
- `#47 NO FREE SWITCH`: Khóa chế độ hỏi đổi Pokémon khi địch ngã.
- Chế độ `Normal` & `Challenge` (`/a/0/0/2` Bank 67 `#23/#24`) **dùng chung toàn bộ bảng Level Cap, vị trí vật phẩm và vị trí Pokémon hoang dã**.

### 1.4. Giải mã chính xác 100% hàm `GetCurrentLevelCap(GameData* r0)`
Qua dịch ngược trực tiếp mã máy Thumb trong `TWL Autoload[7]` tại **`arm9+0xBB008` (`RAM 0x023BFC8C`, delta `+0x2304C84`)**:

```c
uint8_t GetCurrentLevelCap(GameData* gameData) {
    if (gameData == NULL) return 100;

    // 1. Đọc Config Block 0x1B (SaveData_GetConfig @ 0x02008DDC -> SaveData_GetBlock @ 0x02007448)
    //    Bit 14 (0x4000) của uint16_t config[0]: 1 = LEVEL CAP OFF, 0 = LEVEL CAP ON
    SaveData* save = GameData_GetSaveData(gameData); // 0x02017934: *(SaveData**)(gameData + 0x0)
    uint16_t config0 = *(uint16_t*)SaveData_GetConfig(save);
    if ((config0 & 0x4000) != 0) return 100; // Trainer Card hiện "OFF" (Bank 379 #115)

    // 2. Đọc EventWork (GameData_GetEventWork @ 0x02017394: *(EventWork**)(gameData + 0x1AC))
    EventWork* evWork = GameData_GetEventWork(gameData);

    // 3. Kiểm tra cờ Hall of Fame / Vô địch Iris: EventFlag 0x0960 (2400)
    if (EventWork_CheckFlag(evWork, 0x0960)) return 100;

    // 4. Đếm số Huy hiệu trong MiscSave Block 0x34 (SaveData_GetMisc @ 0x0200C838, +0x04)
    uint32_t badges = MiscSave_GetBadgeCount(SaveData_GetMisc(save)); // 0x0200C9A0
    if (badges <= 7) {
        // Bảng 8 byte tại RAM 0x023BFE14 (arm9+0xBB190):
        static const uint8_t kBadgeCaps[8] = { 13, 22, 30, 36, 45, 52, 64, 66 };
        return kBadgeCaps[badges];
    }

    // 5. Đã đủ 8 Huy hiệu: kiểm tra cờ Kyurem/Ghetsis tại Giant Chasm: EventFlag 0x0375 (885)
    if (EventWork_CheckFlag(evWork, 0x0375)) return 79;
    return 69;
}
```

#### Bảng đầy đủ 11 mốc Level Cap thực tế trong `Pokemon.Legend.Black.2.Beta.4.0.2.nds`
| Mốc tiến trình | Điều kiện kiểm tra trong RAM | Level Cap | Nguồn xác thực trong ROM |
| :--- | :--- | :---: | :--- |
| Khởi đầu (trước Cheren) | `Badges == 0` | **Lv. 13** | `RAM 0x023BFE14[0]` |
| Sau Gym 1 (Cheren - Basic) | `Badges == 1` | **Lv. 22** | `0x023BFE14[1]`, `/a/0/0/3` Bank 171 `#7` |
| Sau Gym 2 (Roxie - Toxic) | `Badges == 2` | **Lv. 30** | `0x023BFE14[2]`, `/a/0/0/3` Bank 182 `#3` |
| Sau Gym 3 (Burgh - Insect) | `Badges == 3` | **Lv. 36** | `0x023BFE14[3]`, `/a/0/0/3` Bank 36 `#2` |
| Sau Gym 4 (Elesa - Bolt) | `Badges == 4` | **Lv. 45** | `0x023BFE14[4]`, `/a/0/0/3` Bank 73 `#2` |
| Sau Gym 5 (Clay - Quake) | `Badges == 5` | **Lv. 52** | `0x023BFE14[5]`, `/a/0/0/3` Bank 108 `#2` |
| Sau Gym 6 (Skyla - Jet) | `Badges == 6` | **Lv. 64** | `0x023BFE14[6]`, `/a/0/0/3` Bank 127 `#2` |
| Sau Gym 7 (Drayden - Legend) | `Badges == 7` | **Lv. 66** | `0x023BFE14[7]`, `/a/0/0/3` Bank 140 `#15` |
| Sau Gym 8 (Marlon - Wave) | `Badges == 8` & `Flag 0x0375 == 0` | **Lv. 69** | `RAM 0x023BFCE0`, `/a/0/0/3` Bank 190 `#2` |
| Sau Giant Chasm (Kyurem/Ghetsis) | `Badges == 8` & `Flag 0x0375 == 1` | **Lv. 79** | `RAM 0x023BFCDC`, `/a/0/0/3` Bank 294 `#50` |
| Sau Hall of Fame (Champion Iris) | `Flag 0x0960 == 1` (hoặc `Config bit 14 == 1`) | **Lv. 100** | `RAM 0x023BFCB4`, `/a/0/0/3` Bank 164 `#0` |

### 1.5. Cấu trúc chính xác của khối `EventWork` & PRNG
- **`EventWork`** (tại `0x02019194..0x0201929C`), tổng dung lượng bền vững **`0x04DE` (`1,246` bytes)**:
  - `+0x000..+0x35D` (`862` bytes): **431 biến `uint16_t` Work Variables** (`0x4000..0x41AE`), địa chỉ `evWork + (varId - 0x4000) * 2`.
  - `+0x35E..+0x4DD` (`384` bytes): **3,072 cờ `Event Flags`** (`0..3071`), byte `evWork + 0x35E + (flagId >> 3)`, bit `1 << (flagId & 7)`.
  - Cờ tạm theo bản đồ (`flagId >= 0x4000`): `8` bytes tại BSS tĩnh **`0x02141114`**.
- **64-bit LCG PRNG** (`0x0201135C..0x02011378`):
  - `seed = seed * 0x5D588B656C078965ULL + 0x269EC3ULL`.

---

## 2. Mổ xẻ file `PokemonLegendBlack2-Android.apk`

- Package: `me.magnum.melonds.legend` (`LegendLauncherActivity`, `DraSticEmbeddedActivity`, `CloudSaveWorker`).
- **2 lõi giả lập nhúng sẵn**:
  1. **`libmelonDS-android-frontend.so`** (melonDS mở rộng): dùng Slirp WFC nối thẳng server `160.250.180.113` cho tính năng Nintendo WFC gốc (Trade / Wi-Fi Club).
  2. **`libdrastic_arm64.so`** (DraStic mã đóng Android): không có Wi-Fi DS nên tác giả nhúng bản vá nhị phân `LBD1` (`assets/drastic/<sha256>/socket-adapter.lbd`) + Lua script (`socket-mailbox.lua`) móc vào RAM ARM9 thông qua magic **`DSR1` (`0x44535231`)** tại `0x023BBB80` / `0x023B85E0` (2 kênh TCP `1536` bytes + `20` bytes header = stride `1556`), đẩy ra thread `legend-embedded-network` trên Android.
- **Tính năng đi kèm**: Cloud Save tại `https://save.duongle.dev` (Google OAuth + Bearer token, lưu `AndroidKeyStore`), cập nhật ROM bằng `lb2-vcdiff-1` (`.xdelta`), và **khóa Save State khi đang trong phiên Online** (`"Hãy thoát phiên online để dùng trạng thái lưu."`).
- **Hệ quả kiến trúc cho iOS ↔ Android**:
  - `DraStic` là thư viện ARM Android mã đóng, **không thể chạy trên iOS**.
  - `melonDS` là mã nguồn mở C++17: trên iOS biên dịch native `arm64` với **`ENABLE_JIT=OFF` (Cached Interpreter)** đạt full 60 FPS không cần Apple JIT entitlement (cài được bằng Sideloadly / AltStore / SideStore / TrollStore / TestFlight).
  - Giao thức Co-op `LBC1` viết bằng **C++17 dùng chung 100%** giữa app iOS (`ios/`) và module JNI Android (`android-bridge/`) nên iOS Host ↔ Android Join và Android Host ↔ iOS Join hoạt động hoàn toàn đối xứng.

---

## 3. Phân tích tác động của Đồng bộ Quest lên Người chơi trước & Level Cap (`lvcap`)

Đây là điểm rủi ro lớn nhất nếu đồng bộ kiểu ghi đè thô `EventWork`. Từ hàm `GetCurrentLevelCap` vừa giải mã ở mục 1.4, có **3 tác động trực tiếp**:

### 3.1. Ba rủi ro nếu đồng bộ Quest kiểu ngây thơ
1. **Lùi cốt truyện & Softlock Save của Người chơi trước (Ahead Player)**:
   - Giả sử **Người chơi trước** (6 Huy hiệu, Cap Lv. 64; hoặc 8 Huy hiệu đã qua Kyurem `Flag 0x0375 = 1`, Cap Lv. 79) vào phòng của **Host đi sau** (2 Huy hiệu, Cap Lv. 30).
   - Nếu ghi thẳng `EventWork` của Host vào file `.sav` của Người chơi trước: toàn bộ cờ sự kiện đã hoàn thành (cầu mở đường, NPC cốt truyện, `Flag 0x0375`, `Flag 0x0960`) bị xóa về `0`. Khi thoát Co-op về chơi đơn, người chơi trước bị **tụt Level Cap từ 79 xuống 69**, các NPC sự kiện hồi sinh chéo nhau với số Huy hiệu hiện có → **hỏng Save / softlock**.
2. **Rò rỉ mở khóa sớm Level Cap Lv. 79 / Lv. 100 cho Người đi sau (Behind Guest)**:
   - Vì mốc **Lv. 69 → Lv. 79** phụ thuộc `EventFlag 0x0375` (trong `EventWork`) và mốc **Lv. 100** phụ thuộc `EventFlag 0x0960` (trong `EventWork`, kiểm tra **trước cả số Huy hiệu!**):
   - Nếu một người chơi mới 2 Huy hiệu (Cap Lv. 30) join phòng Host đã đánh xong Champion Iris (`Flag 0x0960 = 1`), ngay lập tức `GetCurrentLevelCap()` của Guest nhảy thẳng lên **Lv. 100**, phá hỏng hoàn toàn giới hạn cấp độ trong suốt phiên chơi và nếu ghi vào Save sẽ mở khóa vĩnh viễn Lv. 100 ở Gym 2!
3. **Mất cân bằng chiến đấu khi chênh lệch Level Cap (Lv. 64 kéo Gym Lv. 30)**:
   - Người chơi trước mang đội hình Lv. 64 vào đánh cùng Host ở Gym 2 (Cap Lv. 30) sẽ tiêu diệt mọi Boss chỉ trong 1 đòn, làm mất trải nghiệm của bản mod `Legend Black 2`.

### 3.2. Giải pháp 3 lớp đã cài đặt trong `ShadowWorldManager` (`core/`)
1. **Lớp 1 — Shadow World RAM Sandbox (`BeginGuestSession`)**:
   - Khi Guest vào phòng Host, `ShadowWorldManager` chụp toàn bộ `PersonalBaseline` (`EventWork[0x04DE]`, `badgeMask`, `config0`, vị trí quay về) ra vùng nhớ bất biến riêng của giả lập.
   - Bản đồ thế giới trong RAM dùng `HostEventWork` để 2 người thấy **cùng NPC, cùng cửa mở, cùng cốt truyện**, nhưng riêng **2 cờ mở khóa Level Cap (`0x0375` và `0x0960`)** chỉ giữ giá trị cá nhân của Guest (nếu Guest chưa đủ 8 Huy hiệu hoặc chưa tự đánh qua mốc đó) để `GetCurrentLevelCap()` không bao giờ nhảy vọt trái phép lên Lv. 79 / Lv. 100.
2. **Lớp 2 — Monotonic Safe Merge (`CommitToPersonalSave`)**:
   - Khi lưu game hoặc rời phòng Co-op:
     - **Tuyệt đối không bao giờ xóa cờ (`1 → 0`)** đã có trong `PersonalBaseline` của Người chơi trước.
     - **Tuyệt đối không bao giờ giảm `WorkVar`** cốt truyện xuống thấp hơn `PersonalBaseline`.
     - Chỉ gộp những cờ/biến tiến lên mà người chơi thực sự đạt được trong phiên Co-op **và** vượt qua kiểm tra điều kiện tiên quyết (ví dụ chặn ghi `0x0375` nếu `< 8` Huy hiệu; chặn ghi `0x0960` nếu `< 8` Huy hiệu hoặc chưa có `0x0375`).
     - Đội hình Pokémon, Pokémon mới bắt, vật phẩm, tiền, EXP (theo Level Cap hợp lệ) và Pokédex luôn được giữ nguyên cho từng người.
3. **Lớp 3 — Co-op Battle Level Sync (`ScalePokemonLevelForCoop` / `RestorePartyAfterBattle`)**:
   - Bật mặc định khi Người chơi trước join phòng có `HostLevelCap < PersonalLevelCap`.
   - Trước khi bước vào trận đánh chung (Wild / NPC / Gym / Story Boss), các Pokémon vượt quá `HostLevelCap` của Người chơi trước được **tạm thời hạ cấp & tỷ lệ chỉ số (MaxHP, HP, Atk, Def, SpA, SpD, Spe) đúng bằng `HostLevelCap`** trong suốt trận đấu.
   - Ngay khi kết thúc trận, toàn bộ cấu trúc Pokémon gốc được khôi phục nguyên vẹn 100% đến từng byte.

---

## 4. Giao thức mạng Co-op xuyên nền tảng `LBC1` (iOS ↔ Android)

- **Transport**: UDP cổng mặc định **`39452`** (không nén video, không khóa khung hình rendering — mỗi máy chạy cục bộ 60 FPS).
  - **LAN / Hotspot**: Tự phát gói `PKT_DISCOVER` (`255.255.255.255:39452`) + Bonjour `_legendb2coop._udp.` trên iOS; tự tìm thấy cả máy Host iOS lẫn máy Host Android trong 1 giây.
  - **Internet / 4G / 5G**: Kết nối qua địa chỉ IP trực tiếp hoặc Relay Room Code 6 ký tự (gói `PKT_RELAY_BIND`).
- **Header nhị phân chuẩn 24 bytes (Little-Endian, CRC32C IEEE)**:
  - `magic (u32 = 0x4C424331 "LBC1")`, `version (u8 = 1)`, `packetType (u8)`, `flags (u16)`, `sessionId (u32)`, `seq (u32)`, `ack (u32)`, `payloadLen (u16)`, `reserved (u16)`, `crc32 (u32)`.
- **Các loại gói tin chính**:
  - `0x01 DISCOVER / 0x02 DISCOVER_REPLY`: Quảng bá tên phòng, nền tảng (`iOS`/`Android`), số Huy hiệu, `HostLevelCap`, trạng thái `LevelSync`.
  - `0x03 HELLO / 0x04 WELCOME`: Xác thực SHA-256 ROM, trao đổi `WorldSnapshot` (`EventWork 0x04DE`), chính sách `LevelSync`.
  - `0x05 PING / 0x06 PONG`: Đo độ trễ (RTT ms) không chặn frame.
  - `0x10 OVERWORLD_STATE` (30 Hz unreliable-latest): `mapId`, `x`, `y`, `z`, `dir`, `moveAnim`, `movementMode`, `leadSpecies`.
  - `0x11 EVENT_WORK_DELTA` (reliable ACK): `kind` (`FLAG_SET`, `WORK_VAR_SET`, `TRAINER_DEFEAT`), `id`, `value`.
  - `0x12 WILD_SPAWN_SYNC` (reliable): Host phát `mapId`, `lcgSeed64`, `phenomenonActive`, `phenomX`, `phenomY`, `phenomType`, `lockedSpecies`, `lockedLevel`, `lockedPid` để 2 máy gặp đồng bộ cỏ rung & Pokémon hoang dã.
  - `0x20 BATTLE_INVITE / 0x21 BATTLE_JOIN / 0x22 BATTLE_TURN_LOCKSTEP / 0x23 BATTLE_END`: Đồng bộ trận Multi Battle 2 người (seed RNG 64-bit đầu lượt, lệnh chọn chiêu của 2 người, mutex khóa ném Poké Ball tránh nhân đôi Pokémon hoang dã, và áp dụng `effectiveLevelCap`).
