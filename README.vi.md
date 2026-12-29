# TriggerFeel

<!-- triggerfeel-0.8-vi -->
## Có gì mới ở 0.8: rung động cơ theo loại xe

Rung động cơ trong thân tay cầm giờ đổi theo loại xe đang lái, không còn một kiểu rung cho mọi xe.

| Loại | Cảm giác |
|---|---|
| `muscle` | nặng, idle giật kiểu V8, cú giật sang số mạnh |
| `classic` | giống muscle, mềm hơn |
| `sport` | idle nhẹ, gắt dần khi lên vòng tua cao, cú giật sang số nhanh |
| `super` | idle nhẹ nhất, vòng tua cao, cú giật sang số ngắn |
| `suv` | rung đầy, nặng hơn |
| `diesel` | rung trầm mạnh, cú giật sang số dài, không có rung chạm giới hạn vòng tua |
| `bike` / `vtwin` | mô tô rè / giật kiểu V-twin |
| `electric` | không rung khi đứng yên, chỉ rung nhẹ khi tăng tốc |
| `none` | không rung động cơ (thuyền, máy bay, xe đạp) |
| `normal` | giống 0.7 |

### Cách nhận diện xe
TriggerFeel đọc file VISE ghi trong `scripts\.data\`:
1. `triggerfeel_bridge.json`, từ `scripts\triggerfeel_bridge.luau` đi kèm (model và class xe). Copy file này vào thư mục `scripts` của VISE.
2. Nếu không có, dùng `discord_rpc.json` của GTA VI Rich Presence (chỉ có model xe).

Không có file nào thì dùng `normal`. Loại xe nhận được ghi trong log (`ENGINE kind ...`).

### Cài đặt mới (`%LOCALAPPDATA%\TriggerFeel\TriggerFeel.ini`)
```ini
engine_profile=auto  ; auto = theo xe, hoặc ép một loại: normal, muscle, classic, sport, super, suv, diesel, bike, vtwin, electric, none
vise_data=auto       ; thư mục .data của VISE; auto = tự tìm cạnh larp.exe
```
File INI của 0.7 vẫn dùng được; thiếu dòng nào thì hiểu là `auto`.

### Giới hạn
- Vòng tua vẫn được ước lượng từ tốc độ và lần sang số, chưa đọc trực tiếp từ game.
- Class xe đang giả định theo cách đánh số của GTA V; danh sách model có 97 xe, xe khác dùng theo class.
- Cảm giác từng loại xe là bản chỉnh đầu tiên.
- Bridge Luau đang thử nghiệm.
<!-- /triggerfeel-0.8-vi -->


**Cò thích ứng theo tốc độ, rung theo mặt đường và tay lái nhạy theo tốc độ khi lái xe trong GTA VI trên Larp More Better (LMB). Làm và test với Flydigi Apex 5 qua ApexSenseBridge (chế độ DualSense).**

🇬🇧 [English](README.md)

## Vì sao

Mặc định khi lái xe, cò gần như không đổi: R2 chỉ có một gờ nhẹ ở khoảng 70% hành trình, L2 thì nhẹ hoặc nặng khi phanh gấp. Chạy 20 mph hay 100 mph cảm giác cũng như nhau. TriggerFeel làm cho cò thay đổi theo tốc độ và mặt đường.

## Tính năng

- **L2 (phanh):** chạy càng nhanh càng nặng và cản sớm hơn. Mức nặng giữ theo tốc độ lúc bắt đầu phanh, nên nặng suốt đến khi nhả. Phanh gấp nặng thêm một bậc.
- **R2 (ga):** gờ rõ hơn, chắc dần theo tốc độ.
- **Lùi xe:** R2 thành phanh và nặng dần theo tốc độ lùi.
- **Rung đường:** đi qua lề, ổ gà, sỏi, offroad hay rơi xuống đất mà đang bóp ga quá nửa thì cò ga rung. Đường càng xấu rung càng mạnh. Đường bằng thì về gờ bình thường.
- **Tay lái (analog trái):** đánh lái nhỏ êm hơn, chạy nhanh bớt góc lái (còn 85% ở 100 mph). Chỉ áp dụng khi đang lái; đi bộ, ngắm bắn, menu không bị ảnh hưởng.
- **An toàn:** lên xuống xe, đứng yên và các hiệu ứng riêng của game (ví dụ khi đâm xe) giữ nguyên.

## Vì sao nên dùng với Apex 5

Apex 5 có cò force feedback và analog Hall effect, nhưng cảm giác gốc của game khi lái xe quá nhạt. TriggerFeel giúp tận dụng phần cò đó, còn analog không drift nên chỉnh đường cong lái mà không lo cần tự trôi.

## Yêu cầu

- GTA VI chạy trên **Larp More Better 0.9.1**. Nếu bản game không được nhận diện, log sẽ ghi `game build NOT recognised`.
- Tay cầm được game nhận là **DualSense nối USB**. Apex 5 thì dùng **ApexSenseBridge** ở chế độ PS5. Bluetooth không được chỉnh.
- Để build: **Visual Studio Build Tools (MSVC x64)**.

## Build

Chạy `build.cmd`. Nó chạy test offline rồi build ra `out\TriggerFeel.dll`.

## Cài đặt

File `%LOCALAPPDATA%\TriggerFeel\TriggerFeel.ini` tự tạo ở lần chạy đầu, được đọc lại mỗi 2 giây khi đang chơi. Lên bản mới thì xoá file cũ để có đủ mục mới.

| Mục | Mặc định | Ý nghĩa |
|---|---|---|
| `enabled` | 1 | 0 = chỉ dùng cảm giác gốc của game |
| `l2_max` | 7 | Độ nặng L2 ở tốc độ cao (1–8) |
| `brake_bite` | 1 | Nặng thêm khi phanh gấp (0–3) |
| `r2_low` / `r2_high` | 3 / 6 | Gờ R2 khi chạy chậm / nhanh |
| `full_mph` | 90 | Từ tốc độ này là mức nặng nhất |
| `reverse` | 1 | R2 nặng khi lùi |
| `road` | 3 | Độ mạnh rung đường (0 = tắt, 5 = mạnh nhất) |
| `road_min_pull` | 128 | Bóp ga tới mức này mới rung (255 = đè hết) |
| `road_quiet` | 3 | Tăng lên nếu chỉ muốn rung khi đường thật xấu |
| `steer` | 1 | 0 = game nhận cần nguyên bản |
| `steer_curve` | 115 | 100 = tuyến tính; cao hơn = giữa êm hơn |
| `steer_high` | 85 | % góc lái còn lại ở 100 mph (100 = tắt) |
| `steer_anti_dz` | 0 | Chỉ để 5–10 nếu đẩy cần nhẹ mà xe không quay |

Log: `%LOCALAPPDATA%\TriggerFeel\triggerfeel.log`. Gửi kèm khi báo lỗi.

## Lưu ý

- Mỗi cò chỉ chạy một hiệu ứng một lúc: đang rung vì đường xấu thì gờ tạm mất.
- Rung đường theo độ nhún của thân xe, không theo loại mặt đường của game, nên không phải lúc nào cũng khớp với rung thân tay cầm.
- Đã test với Apex 5 + ApexSenseBridge + LMB 0.9.1. Chưa test với DualSense thật hay tay cầm khác.
- Mod cộng đồng, không liên quan tới Rockstar, LMB, Flydigi hay ApexSenseBridge.

## Giấy phép

MIT
