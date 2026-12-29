## TriggerFeel v0.8: engine rumble by vehicle type

- Engine rumble tuned per vehicle kind: muscle, classic, sport, super, SUV, diesel, bike, V-twin, electric.
- Car detected from VISE files: `triggerfeel_bridge.json` (new Luau bridge in `scripts\`) or GTA VI Rich Presence's `discord_rpc.json`.
- New INI keys: `engine_profile` (auto or a fixed kind) and `vise_data`. A 0.7 INI keeps working.
- `build.cmd` runs the probe, engine and profile tests before building.

Install: replace `TriggerFeel.dll` from 0.7 with this one. Optional: copy `triggerfeel_bridge.luau` into your VISE `scripts` folder.

Known limits: RPM is still estimated; vehicle classes assume GTA V numbering; per-kind feel is a first tuning pass; the Luau bridge is experimental.