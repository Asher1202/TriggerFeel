// TriggerFeel 0.8: which kind of engine the player's car has, and how that kind feels. Pure, no Windows calls.
//
// Where the car comes from (VISE writes these into <scripts>\.data\, read by triggerfeel.cpp):
//  - triggerfeel_bridge.json, from scripts\triggerfeel_bridge.luau: {"vehicle":{"model":"0X..","class":N,...}}
//    model = ENTITY::GET_ENTITY_MODEL (64-bit), class = VEHICLE::GET_VEHICLE_CLASS, the same natives the
//    GTA VI Rich Presence mod uses;
//  - discord_rpc.json, from that mod: {"live":{"in_vehicle":true,"vehicle_model":"0X.."}} (no class).
// The class numbers are taken to be GTA V's (the Rich Presence mod uses 8 bike, 13 bicycle, 14 boat, 15/16 air,
// which are GTA V's); 4 muscle, 6 sports, 7 super are not yet confirmed in game.
// Cars this list knows by model win over the class: it knows the real car behind them (vehicles.json, 2.0.3).
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include "engine_feel.h"

namespace tf {

enum class Profile { Normal, Muscle, Classic, Sport, Super, Suv, Diesel, Bike, VTwin, Electric, None, Count };

inline const char* profileName(Profile p) noexcept {
    static const char* const names[] = {"normal", "muscle", "classic", "sport", "super", "suv", "diesel", "bike",
                                        "vtwin", "electric", "none"};
    const int i = static_cast<int>(p);
    return i >= 0 && i < static_cast<int>(Profile::Count) ? names[i] : "normal";
}

// "auto" (or anything unknown) gives Count: choose by the car.
inline Profile profileFromName(const char* s) noexcept {
    if (!s) return Profile::Count;
    for (int i = 0; i < static_cast<int>(Profile::Count); ++i)
        if (!std::strcmp(s, profileName(static_cast<Profile>(i)))) return static_cast<Profile>(i);
    return Profile::Count;
}

inline EngineTuning tuningOf(Profile p) noexcept {
    EngineTuning t;
    t.name = profileName(p);
    switch (p) {
    case Profile::Muscle:     // big V8: loping idle, deep pull, hard kick, revs come in late
        t.idle = 1.5f; t.right = 0.85f; t.left = 1.4f; t.kick = 1.3f; t.kickMs = 190; t.lopeHz = 3.5f; t.lopeDepth = 0.55f; t.curve = 1.6f; break;
    case Profile::Classic:    // old V8 / straight six: lope, softer
        t.idle = 1.3f; t.right = 0.8f; t.left = 1.2f; t.kick = 1.1f; t.kickMs = 200; t.lopeHz = 3.f; t.lopeDepth = 0.35f; t.curve = 1.6f; break;
    case Profile::Sport:      // quiet low down, sharp up top, quick short kicks
        t.idle = 0.75f; t.right = 1.2f; t.left = 0.8f; t.kick = 0.9f; t.kickMs = 100; t.curve = 2.6f; break;
    case Profile::Super:      // V10/V12: smooth and even, light kicks
        t.idle = 0.6f; t.right = 1.1f; t.left = 0.6f; t.kick = 0.7f; t.kickMs = 90; t.curve = 2.2f; break;
    case Profile::Suv:        // heavier car: a bit more body
        t.idle = 1.15f; t.right = 0.9f; t.left = 1.15f; t.kick = 1.f; t.kickMs = 170; t.curve = 1.8f; break;
    case Profile::Diesel:     // truck, van, bus: heavy idle, low revs, slow kicks, no limiter buzz
        t.idle = 1.6f; t.right = 0.6f; t.left = 1.5f; t.kick = 1.2f; t.kickMs = 260; t.lopeHz = 2.f; t.lopeDepth = 0.2f; t.curve = 1.4f; t.limiter = false; break;
    case Profile::Bike:       // sport bike: buzzy, high revs, little body
        t.idle = 0.8f; t.right = 1.3f; t.left = 0.5f; t.kick = 0.6f; t.kickMs = 80; t.curve = 2.4f; break;
    case Profile::VTwin:      // cruiser: potato-potato idle
        t.idle = 1.4f; t.right = 0.8f; t.left = 1.3f; t.kick = 1.f; t.kickMs = 150; t.lopeHz = 2.5f; t.lopeDepth = 0.6f; t.curve = 1.6f; break;
    case Profile::Electric:   // no idle, no shifts, a faint whine with the load
        t.idle = 0.f; t.right = 0.5f; t.left = 0.25f; t.kick = 0.f; t.curve = 1.f; t.note = 0.f; t.limiter = false; break;
    case Profile::None:
        t.off = true; break;
    default: break;
    }
    return t;
}

inline Profile profileFromClass(int c) noexcept {
    switch (c) {
    case 0: case 1: case 3: return Profile::Normal;      // compact, sedan, coupe
    case 2: case 9: return Profile::Suv;                 // SUV, off-road
    case 4: return Profile::Muscle;
    case 5: return Profile::Classic;                     // sports classic
    case 6: return Profile::Sport;
    case 7: return Profile::Super;
    case 8: return Profile::Bike;
    case 10: case 11: case 12: case 17: case 18: case 19: case 20: return Profile::Diesel;   // industrial ... commercial
    case 13: case 14: case 15: case 16: case 21: return Profile::None;  // bicycle, boat, heli, plane, train
    default: return Profile::Count;                      // unknown
    }
}

// Cars known by model (vehicles.json of GTA VI Rich Presence 2.0.3: hash -> game name, real car).
inline Profile profileFromModel(uint64_t m) noexcept {
    static const struct { uint64_t hash; Profile p; } known[] = {
        // muscle: Charger, Challenger, Mustang, Camaro, Chevelle, Nova, Javelin, Trans Am, Firebird, Cutlass ...
        {0x4A107770FE63D53Aull, Profile::Muscle}, {0x006FB8715D528CAEull, Profile::Muscle}, {0x1E4C5B339626C217ull, Profile::Muscle},
        {0x89A0FB6C8537830Eull, Profile::Muscle}, {0x01A1AE9AB2380F78ull, Profile::Muscle}, {0xC9B18CF6B7CCF553ull, Profile::Muscle},
        {0x72D7BF7ED381CA0Cull, Profile::Muscle}, {0x5C47104599AA0B25ull, Profile::Muscle}, {0x48AE8B3AD2BCF538ull, Profile::Muscle},
        {0x3D45E1E69EC09232ull, Profile::Muscle}, {0x4D2A4F546914F0A4ull, Profile::Muscle}, {0xA6476A758597B199ull, Profile::Muscle},
        {0x7D409A35DAD5745Bull, Profile::Muscle}, {0xFD7543F31248CA3Aull, Profile::Muscle}, {0x30034415462A23E1ull, Profile::Muscle},
        {0x72439F02BA1A9AC3ull, Profile::Muscle}, {0xA8F68CE7E46E0D83ull, Profile::Muscle}, {0x7BC49229355A3150ull, Profile::Muscle},
        {0xD71B36A1BD18A62Cull, Profile::Muscle}, {0x0BF60E4074345147ull, Profile::Muscle}, {0xFD47A5EC186F2E11ull, Profile::Muscle},
        // sport: 911, Corvette C7/C8, M2, Skyline, Viper, Cayman, Jaguar SV, RC F, IS 300, Civic R, Eclipse, AE86 ...
        {0xF061C09618DF81F2ull, Profile::Sport}, {0xD13C87879EDBAE35ull, Profile::Sport}, {0xEAAF21F38026627Dull, Profile::Sport},
        {0x96F79E5E3405B7E9ull, Profile::Sport}, {0x321B763D05866BADull, Profile::Sport}, {0xD3A19CECE719C563ull, Profile::Sport},
        {0x4892BE1F9E76DE37ull, Profile::Sport}, {0x45F41128D3E3CCE2ull, Profile::Sport}, {0x910B1F8191B0BE04ull, Profile::Sport},
        {0xCAD62DB35E82D608ull, Profile::Sport}, {0x17E47FD641C94862ull, Profile::Sport}, {0x370BE17E0B6B7ED5ull, Profile::Sport},
        {0xF213540D1A44A7F7ull, Profile::Sport}, {0xAB82B7E169E2278Eull, Profile::Sport}, {0x4C4015FEB328AF2Cull, Profile::Sport},
        {0x2C2AED8CDC208C27ull, Profile::Sport}, {0xD8AD81C94214C243ull, Profile::Sport}, {0x23C17EE8ED35894Aull, Profile::Sport},
        {0x973E6181F0D879DDull, Profile::Sport}, {0x460AE9E4BC7992D1ull, Profile::Sport}, {0xDA58F0E6EFC40711ull, Profile::Sport},
        {0x503D4B6178ED53FFull, Profile::Sport}, {0xFC18BB001EEEAB2Full, Profile::Sport},
        // super / V12: F12, F512 M, Senna, Diablo, SF90, Huracan, Divo, Aventador, Zerouno, Continental GT, Cullinan, Dawn
        {0xAB50F48174204E80ull, Profile::Super}, {0xA7F6AF9F0637077Cull, Profile::Super}, {0x9132B1FA6B156C7Cull, Profile::Super},
        {0x541613F9417C82BAull, Profile::Super}, {0xFC18EF4CCE88602Dull, Profile::Super}, {0xC5DFEB180225A12Aull, Profile::Super},
        {0x98616824B640027Aull, Profile::Super}, {0xB6D4DCD1E5ACCBE0ull, Profile::Super}, {0xE2DB600C92AC9F01ull, Profile::Super},
        {0xD97CB42A0C5CC67Dull, Profile::Super}, {0xDFEDAFE6AF0544CAull, Profile::Super}, {0xE35F4C932B2E9C3Full, Profile::Super},
        // electric: Taycan, Model S, Battista
        {0xE37CF089BDAFE9F0ull, Profile::Electric}, {0xF2126B1FE8E6E83Cull, Profile::Electric}, {0x53A3F4AE497E0C3Bull, Profile::Electric},
        // diesel: Peterbilts, Kodiak, Canter, F-550, Ram 3500, F-250s, HEMTT, buses, dump truck
        {0x449A8943A9DA8B26ull, Profile::Diesel}, {0xEFA16C1FC306C197ull, Profile::Diesel}, {0x81641535832FBD74ull, Profile::Diesel},
        {0x2E5F37F8732E594Full, Profile::Diesel}, {0xD9DFB2A33DCC6CD0ull, Profile::Diesel}, {0xA2D98D0BFF75BABBull, Profile::Diesel},
        {0xA3BA78A119B73731ull, Profile::Diesel}, {0x8F3AF4A6D6096AE5ull, Profile::Diesel}, {0x5414B212485DF7C9ull, Profile::Diesel},
        {0x0BC314DB3E5FF14Full, Profile::Diesel}, {0x37BBC46694970469ull, Profile::Diesel}, {0x684A6B97B6B0AC27ull, Profile::Diesel},
        {0x04183F18C5BB63B7ull, Profile::Diesel}, {0x8B94586263CA99C1ull, Profile::Diesel}, {0xEEBAE6AD3830E800ull, Profile::Diesel},
        {0x14A504B2366C4081ull, Profile::Diesel},
        // SUV / pickup: RAV4, Expedition, Range Rovers, Escalade, Suburban, Bronco, Wrangler, G 63, Raptor, F-150, Ram
        {0xF6A2671DB763F034ull, Profile::Suv}, {0x96CED66C211414EDull, Profile::Suv}, {0xAC66DA55BED1EB5Full, Profile::Suv},
        {0x40992EE4E6B8203Dull, Profile::Suv}, {0xE10EC77986103679ull, Profile::Suv}, {0x1226EFAFEE3CCE80ull, Profile::Suv},
        {0x1798B68C10F9C5D6ull, Profile::Suv}, {0xBFB1B6CF400D352Aull, Profile::Suv}, {0x2E0B7176D1978A5Cull, Profile::Suv},
        {0x72FF33CB56CBAFCBull, Profile::Suv}, {0x2C53994D504CB073ull, Profile::Suv}, {0x81BDC927EE9C8D03ull, Profile::Suv},
        // sport bikes: Panigales, CBR600RR, GSX-R1000, Streetfighter, dirt bikes
        {0x303FCE14BF767611ull, Profile::Bike}, {0x736D06980A834213ull, Profile::Bike}, {0xBBE573F0B7DA49A8ull, Profile::Bike},
        {0x074C429DDE950BC5ull, Profile::Bike}, {0x3E6C5CF47EB6609Dull, Profile::Bike}, {0x10D323D555AC74DBull, Profile::Bike},
        {0x502184DCCEADEC47ull, Profile::Bike},
        // V-twin cruisers: Night Rod, Road King, Street Bob
        {0xA31EFFE428B7274Cull, Profile::VTwin}, {0x9E726DFFC8D22DECull, Profile::VTwin}, {0xABC6A0AF403D7B74ull, Profile::VTwin},
    };
    for (const auto& k : known) if (k.hash == m) return k.p;
    return Profile::Count;
}

// The kind of engine: a known model first, then the game's class, else the 0.7 feel.
inline Profile chooseProfile(uint64_t model, int cls) noexcept {
    const Profile byModel = model ? profileFromModel(model) : Profile::Count;
    if (byModel != Profile::Count) return byModel;
    const Profile byClass = profileFromClass(cls);
    return byClass != Profile::Count ? byClass : Profile::Normal;
}

// ---- reading what VISE wrote ----
struct VehicleInfo {
    bool found = false;        // the file had the fields
    bool inVehicle = false;
    uint64_t model = 0;
    int cls = -1;              // -1: not known (discord_rpc.json has no class)
};

namespace detail {
inline size_t keyAt(const std::string& s, const char* key, size_t from = 0, size_t to = std::string::npos) {
    const std::string k = std::string("\"") + key + "\":";
    const size_t at = s.find(k, from);
    return at == std::string::npos || (to != std::string::npos && at >= to) ? std::string::npos : at + k.size();
}
inline bool hashAt(const std::string& s, size_t at, uint64_t& out) {
    if (at == std::string::npos || at >= s.size() || s[at] != '"') return false;
    size_t i = at + 1;
    if (i + 1 < s.size() && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) i += 2;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s.c_str() + i, &end, 16);
    if (!end || *end != '"') return false;
    out = v;
    return true;
}
inline bool boolAt(const std::string& s, size_t at, bool& out) {
    if (at == std::string::npos) return false;
    if (!s.compare(at, 4, "true")) { out = true; return true; }
    if (!s.compare(at, 5, "false")) { out = false; return true; }
    return false;
}
// The end of the object that starts at s[at] == '{' (strings with braces are skipped).
inline size_t objectEnd(const std::string& s, size_t at) {
    int depth = 0;
    bool str = false;
    for (size_t i = at; i < s.size(); ++i) {
        const char c = s[i];
        if (str) { if (c == '\\') ++i; else if (c == '"') str = false; continue; }
        if (c == '"') str = true;
        else if (c == '{') ++depth;
        else if (c == '}' && --depth == 0) return i;
    }
    return std::string::npos;
}
}  // namespace detail

// triggerfeel_bridge.json: "vehicle":{"class":4,"in_vehicle":true,"model":"0X..."}
inline VehicleInfo parseBridge(const std::string& s) {
    VehicleInfo v;
    const size_t at = detail::keyAt(s, "vehicle");
    if (at == std::string::npos || at >= s.size() || s[at] != '{') return v;
    const size_t end = detail::objectEnd(s, at);
    if (end == std::string::npos) return v;
    bool in = false;
    if (!detail::boolAt(s, detail::keyAt(s, "in_vehicle", at, end), in)) return v;
    v.found = true;
    v.inVehicle = in;
    if (!in) return v;
    detail::hashAt(s, detail::keyAt(s, "model", at, end), v.model);
    const size_t c = detail::keyAt(s, "class", at, end);
    if (c != std::string::npos) v.cls = std::atoi(s.c_str() + c);
    return v;
}

// discord_rpc.json: "live":{... "in_vehicle":true, ... "vehicle_model":"0X..." ...}
inline VehicleInfo parseRpc(const std::string& s) {
    VehicleInfo v;
    const size_t at = detail::keyAt(s, "live");
    if (at == std::string::npos || at >= s.size() || s[at] != '{') return v;
    const size_t end = detail::objectEnd(s, at);
    if (end == std::string::npos) return v;
    bool in = false;
    if (!detail::boolAt(s, detail::keyAt(s, "in_vehicle", at, end), in)) return v;
    v.found = true;
    v.inVehicle = in;
    if (in) detail::hashAt(s, detail::keyAt(s, "vehicle_model", at, end), v.model);
    return v;
}

}  // namespace tf
