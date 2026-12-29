--!strict
-- TriggerFeel bridge (0.8): tells TriggerFeel.dll which car the player is in, so the engine rumble can feel like
-- that kind of engine (muscle, sport, super, diesel ...). Read-only: it only asks the game, changes nothing.
--
-- Writes, through VISE's own storage (as GTA VI Rich Presence does with "live"):
--   <scripts>/.data/triggerfeel_bridge.json  ->  {"vehicle":{"model":"0X...","class":4,"in_vehicle":true}}
-- Same helpers and natives as discord_rpc.luau 2.0.3: ViseHelpers.player_ped / current_vehicle,
-- ENTITY::GET_ENTITY_MODEL ("h->u64", a "0X..." string) and VEHICLE::GET_VEHICLE_CLASS ("h->i32").
-- Natives only inside vise.on_tick, written only when the car changes, checked twice a second.

local ViseHelpers = require("vise_helpers")

local CHECK_EVERY_S = 0.5
local accum_s = 0.0
local last_sig = ""
local warned = false

local function current_car(): (string, number)
    local ok_p, ped = pcall(ViseHelpers.player_ped)
    if not ok_p or ped == nil then
        return "", -1
    end
    local ok_v, veh = pcall(ViseHelpers.current_vehicle, ped)
    if not ok_v or veh == nil then
        return "", -1
    end
    local model = ""
    local ok_m, m = pcall(vise.native.call, "ENTITY::GET_ENTITY_MODEL", "h->u64", veh)
    if ok_m and type(m) == "string" then
        model = string.upper(m)
    end
    local class = -1
    local ok_c, c = pcall(vise.native.call, "VEHICLE::GET_VEHICLE_CLASS", "h->i32", veh)
    if ok_c and type(c) == "number" then
        class = c
    end
    return model, class
end

vise.on_tick(function(dt: number)
    accum_s += if type(dt) == "number" and dt > 0 and dt < 1 then dt else 0.0
    if accum_s < CHECK_EVERY_S then
        return
    end
    accum_s = 0.0
    local ok, model, class = pcall(current_car)
    if not ok then
        if not warned then
            warned = true
            vise.log("triggerfeel_bridge: could not read the car: " .. tostring(model))
        end
        return
    end
    local sig = model .. "|" .. tostring(class)
    if sig == last_sig then
        return
    end
    last_sig = sig
    vise.storage.set("vehicle", {
        model = model,
        class = class,
        in_vehicle = model ~= "",
    })
    if model ~= "" then
        vise.log("triggerfeel_bridge: in " .. model .. " class " .. tostring(class))
    else
        vise.log("triggerfeel_bridge: on foot")
    end
end)

vise.log("triggerfeel_bridge: loaded (writing scripts/.data/triggerfeel_bridge.json)")
