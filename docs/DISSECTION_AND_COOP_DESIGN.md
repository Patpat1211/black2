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


---

## 6. Thiết kế Gameplay Co-op 2 Người Chơi (Đồng bộ Nhân vật Gốc, Luật 3+3, Tăng Độ Khó 2P & Xử lý Rớt Mạng Giữa Trận)

### 6.1. Đồng bộ đúng Nhân vật người chơi chọn (KHÔNG vẽ đè sprite giả!)
- Trong `Pokemon.Legend.Black.2.Beta.4.0.2.nds`, dữ liệu nhân vật được lưu tại:
  - **`MyStatus` (`SaveData` Block `0x1C`, hàm `0x02008F00`)**:
    - `+0x04`: Tên Trainer (UTF-16, 8 ký tự).
    - `+0x14`: Trainer ID / Secret ID (`u32`).
    - `+0x20`: `trainerAvatarClass` (`u8`) — lớp Trainer Card / back-sprite trong Multi-Battle.
    - `+0x21`: `trainerGender` (`u8`: **`0` = Nam / Nate**, **`1` = Nữ / Rosa**).
  - **`FieldPlayer / MMdl` (`*(void**)(gameData + 0x1A4)`, hàm `0x02017384`)**:
    - Lưu trực tiếp mã đồ họa Overworld **`avatarGraphicId` (`objCode`, `u16`)** từ kho BTX0 `a/0/4/8` của ROM theo đúng nhân vật và trạng thái hiện tại (Đi bộ / Chạy giày / Đạp xe / Bơi Surf / Câu cá / Trang phục mod riêng).
- **Cơ chế đồng bộ**:
  - Tuyệt đối **không vẽ đè hình dán (overlay UI sprite)** cố định trên màn hình.
  - Gói `HELLO` (`0x03`), `WELCOME` (`0x04`) và `OVERWORLD_STATE` (`0x10`, 30 Hz) mang theo trọn bộ `(trainerGender, trainerAvatarClass, avatarGraphicId, movementMode, dir, moveAnim)` và ghi vào `CoopRamMailbox` (`0x023A7800`).
  - Máy nhận dùng chính mã `partnerAvatarGraphicId` để tạo thực thể `MMdl` (`ObjEvent`) gốc trong hệ thống đồ họa 3D của ROM (tự đúng chiều sâu che khuất sau cây/nhà/NPC, bóng đổ, và back-sprite đúng Nam/Nữ trong trận `2v2`).

### 6.2. Luật Đội Hình `3 + 3 = 6` khi đánh Gym / Boss / Trainer Co-op
- Khi 2 người cùng vào trận đánh Gym Leader (6 Pokémon), Boss cốt truyện hoặc NPC Trainer theo thể thức **Gen 5 Multi-Battle (`2v2`)**:
  - **Tổng phe người chơi luôn bị khóa ở trần 6 Pokémon (`3 + 3`)**, tuyệt đối không cho mang `6 + 6 = 12` con để tránh phá vỡ cân bằng game.
  - **Host** chọn tối đa **3 Pokémon** sống (không phải trứng), **Guest** chọn tối đa **3 Pokémon** sống (`ShadowWorldManager::SelectCoopParty3` & `BuildCoopMultiBattleRoster`).
  - Nếu 1 người mới đầu game chỉ có 1–2 Pokémon, người đó mang số con hiện có; người còn lại vẫn bị giới hạn trần 3 con.
  - Nếu Guest đang chơi xa hơn Host và `Level Sync` đang bật, 3 Pokémon Guest mang vào sẽ tự hạ tạm về đúng `HostLevelCap` (ví dụ `Lv.22` tại Gym Cheren) rồi hoàn trả nguyên vẹn sau trận.
  - Snapshot 3 Pokémon của mỗi máy được gửi qua `BATTLE_INVITE` (`0x20`) và `BATTLE_JOIN` (`0x21`) ngay trước Turn 1 để 2 máy cùng dựng đội hình `3+3` cục bộ và sẵn sàng cho cơ chế dự phòng AI khi rớt mạng.

### 6.3. Tự Động Tăng Độ Khó khi có 2 Người Chơi (Co-op 2P Difficulty Scaling)
Host có thể chọn 1 trong 3 mức trong phòng (`CoopDifficultyTier`):

| Chế độ | Trainer thường (1 NPC `< 4` con) | Gym Leader / Boss Cốt Truyện (5–6 con) | AI Chiến đấu |
| :--- | :--- | :--- | :--- |
| **`StandardRom` (0)** | Giữ nguyên chỉ số & số lượng ROM gốc | Giữ nguyên chỉ số ROM gốc | `0x07` / `0x87` nếu >=2 con |
| **`BalancedCoop2P` (1 — Mặc định)** | Chống `2v1`: nâng lên **2v2**, tự bổ sung đội hình lên tối thiểu **4 Pokémon**, `+1 Lv` (trần `HostCap + 1`), IV >= `25` | Đánh **2v2 Multi-Battle**, sub-ace `+2 Lv` / Ace `+1 Lv` (trần `HostCap + 1`), IV >= `28` (Ace `31/31`) | **`0x87` Expert Double/Multi AI** (biết phối hợp chiêu đôi) |
| **`HardLegendCoop2P` (2)** | Nâng lên **2v2** tối thiểu **4 Pokémon**, `+2 Lv` (trần `HostCap + 1`), IV >= `30` | Đánh **2v2 Multi-Battle**, sub-ace `+3 Lv` / Ace `+2 Lv` (trần `HostCap + 2`), **Full 31/31 IV**, **+15% HP Boss Shield** | **`0x87` Expert Double/Multi AI** |

### 6.4. Mọi Trường Hợp Vào Phòng, Thoát Phòng & Rớt Mạng Giữa Trận
1. **Vào phòng khi Host đang đi ngoài map (`ConnectedOverworldSync`)**:
   - Guest sao lưu `PersonalBaselineEventWork`, nạp `ShadowWorld` theo `WorldSnapshot` của Host, đồng bộ nhân vật & `LCG Seed` và bắt đầu chơi chung ngay.
2. **Vào phòng khi Host ĐANG DỞ TRẬN ĐẤU hoặc Cutscene (`ConnectedStandbyHostInBattle`)**:
   - Gói `WELCOME` báo `hostInBattle = 1`. Guest vẫn vào phòng thành công ở chế độ **Chờ (Standby)**, không chèn ngang làm hỏng trạng thái trận của Host. Ngay khi Host đánh xong và gửi `BATTLE_END` (`0x23`), 2 máy tự chuyển sang `ConnectedOverworldSync`.
3. **Thoát phòng chủ động ngoài trận (`LeaveRoom`)**:
   - Gửi `GOODBYE` (`0x07`), máy còn lại xóa ngay `MMdl` của đồng đội và tiếp tục chơi đơn 60 FPS không cần load lại game.
   - Máy Guest thực thi **Monotonic Forward-Only Merge (`CommitToPersonalSave`)**: giữ lại Pokémon/EXP/tiền mới kiếm, không bao giờ làm lùi cờ cốt truyện hay `Level Cap` của người chơi đi trước.
4. **Thoát phòng / Mất Wi-Fi / Văng App ĐANG GIỮA TRẬN ĐẤU (`InBattleAiFailover`)**:
   - Nếu quá **3.5 giây (`210` frames)** không nhận được gói từ đồng đội trong trận `InCoopBattle` (hoặc nhận `GOODBYE` giữa trận):
     - **Tuyệt đối không treo màn hình chờ lượt vĩnh viễn và không hủy trận!**
     - Máy ở lại lập tức kích hoạt **`AiPartnerFailover`**: chuyển 3 Pokémon đã snapshot (`partnerBattleRoster[0..2]`) của đồng đội sang **Gen 5 Partner AI** tự chọn chiêu (giống đánh cặp cùng Hugh / Cheren trong cốt truyện Black 2) cho đến khi kết thúc trận Gym/Trainer bình thường.
     - Mở **cửa sổ kết nối lại 30 giây (`1800` frames)**: nếu máy bị rớt bấm kết nối lại trong 30 giây, phiên Co-op tự khôi phục quyền điều khiển trực tiếp (`LivePartnerLockstep`) mà không mất phòng!
