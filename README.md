<img width="1112" height="720" alt="image" src="https://github.com/user-attachments/assets/00f775bc-9846-464d-9ca8-0f82ba54a3b7" /># TriggerFeel

<!-- triggerfeel-0.8 -->
## What's new in 0.8: engine rumble by vehicle type

The engine rumble in the controller body now changes with the kind of car you drive, instead of one feel for every car.

| Kind | Feel |
|---|---|
| `muscle` | heavy, loping V8 idle, hard shift kick |
| `classic` | like muscle, a bit softer |
| `sport` | lighter idle, sharper toward the redline, quick shift kick |
| `super` | lightest idle, high-revving, short shift kick |
| `suv` | fuller, heavier hum |
| `diesel` | strong low rumble, long shift kick, no rev limiter stutter |
| `bike` / `vtwin` | buzzy / loping motorcycle engine |
| `electric` | no idle rumble, a light motor feel under load only |
| `none` | no engine rumble (boats, aircraft, bicycles) |
| `normal` | the 0.7 feel |

### How the car is detected
TriggerFeel reads files that VISE writes in `scripts\.data\`:
1. `triggerfeel_bridge.json`, from the included `scripts\triggerfeel_bridge.luau` (vehicle model and class). Copy it into your VISE `scripts` folder.
2. If that file is missing, `discord_rpc.json` from GTA VI Rich Presence (vehicle model only).

If neither file is found, the `normal` feel is used. The detected kind is written to the log (`ENGINE kind ...`).

### New settings (`%LOCALAPPDATA%\TriggerFeel\TriggerFeel.ini`)
```ini
engine_profile=auto  ; auto = by the car, or force one kind: normal, muscle, classic, sport, super, suv, diesel, bike, vtwin, electric, none
vise_data=auto       ; folder with VISE's .data files; auto = found next to larp.exe
```
An INI from 0.7 keeps working; missing keys mean `auto`.

### Build
Run `build.cmd` (needs Visual Studio Build Tools, MSVC x64). It runs the offline tests first, then builds `out\TriggerFeel.dll`.

### Known limits
- RPM is still estimated from speed and gear changes, not read from the game.
- Vehicle classes are assumed to follow GTA V numbering; the model list covers 97 cars, other cars fall back to their class.
- The per-kind feel is a first tuning pass; feedback welcome.
- The Luau bridge is experimental.
<!-- /triggerfeel-0.8 -->


**Speed-aware adaptive triggers, road rumble and speed-sensitive steering for GTA VI driving on Larp More Better (LMB). Built and tested with the Flydigi Apex 5 through ApexSenseBridge (DualSense mode).**

🇻🇳 [Tiếng Việt](README.vi.md)

## Why

When you drive, the game's own trigger feel barely changes: R2 has one light bump at about 70% of the pull, and L2 is either light or heavy when braking hard. It feels the same at 20 mph and at 100 mph. TriggerFeel makes the triggers follow your speed and the road.

## Features

- **L2 (brake):** gets heavier and starts resisting earlier the faster you go. The weight is set by your speed when you start braking, so it stays heavy until you let go. Braking hard adds one more step.
- **R2 (throttle):** a clearer bump that gets firmer with speed.
- **Reversing:** R2 becomes the brake and gets heavier with reversing speed.
- **Road rumble:** kerbs, potholes, gravel, off-road or a landing make the throttle trigger vibrate while you hold it past half-way. Rougher road means stronger vibration. Smooth road means the normal bump.
- **Steering (left stick):** a gentler centre for small corrections, and less lock at high speed (85% at 100 mph). Only while driving; on foot, aiming and menus are untouched.
- **Safe:** getting in or out, standing still, and the game's own special effects (such as crashes) pass through unchanged.

## Why use it with an Apex 5

The Apex 5 has force-feedback triggers and Hall-effect sticks, but the game's stock driving feel is too flat to use them. TriggerFeel gives the triggers something to do, and the drift-free stick makes a steering curve safe to use.

## Requirements

- GTA VI on **Larp More Better 0.9.1**. If your game build is not recognised, the log says `game build NOT recognised`.
- A controller the game sees as a **DualSense over USB**. For the Apex 5, use **ApexSenseBridge** in PS5 mode. Bluetooth is not modified.
- To build: **Visual Studio Build Tools (MSVC x64)**.

## Build

Run `build.cmd`. It runs the offline tests, then builds `out\TriggerFeel.dll`.

## Settings

`%LOCALAPPDATA%\TriggerFeel\TriggerFeel.ini` is created on first run and re-read every 2 seconds while you play. After updating to a new version, delete it so the new keys are added.

| Key | Default | Meaning |
|---|---|---|
| `enabled` | 1 | 0 = the game's own feel only |
| `l2_max` | 7 | L2 strength at high speed (1–8) |
| `brake_bite` | 1 | Extra when braking hard (0–3) |
| `r2_low` / `r2_high` | 3 / 6 | R2 bump at low / high speed |
| `full_mph` | 90 | Full strength from this speed |
| `reverse` | 1 | R2 gets heavier while reversing |
| `road` | 3 | Road rumble strength (0 = off, 5 = max) |
| `road_min_pull` | 128 | Throttle pull needed for road rumble (255 = full) |
| `road_quiet` | 3 | Raise it to vibrate only on rougher roads |
| `steer` | 1 | 0 = the stick goes to the game untouched |
| `steer_curve` | 115 | 100 = linear; higher = calmer centre |
| `steer_high` | 85 | % of lock left at 100 mph (100 = off) |
| `steer_anti_dz` | 0 | 5–10 only if small stick moves do nothing |

Log: `%LOCALAPPDATA%\TriggerFeel\triggerfeel.log`. Attach it when reporting a problem.
Apex 5 users: in ApexSenseBridge, turn on Force continuous activation so the game sees the Apex 5 as a DualSense and can send trigger effects to it. 
<img width="1112" height="720" alt="image" src="https://github.com/user-attachments/assets/00c04add-e9ee-4513-8aff-7e72699c9803" />

## Notes

- A trigger plays one effect at a time: while it vibrates for the road, the bump is paused.
- Road rumble follows the car's vertical motion, not the game's surface type, so it does not always match the controller's body rumble.
- Tested with Apex 5 + ApexSenseBridge + LMB 0.9.1. Not tested with a real DualSense or other controllers.
- Community mod, not affiliated with Rockstar, LMB, Flydigi or ApexSenseBridge.

## License

MIT
