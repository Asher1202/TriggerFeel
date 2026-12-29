// TriggerFeel 0.8 offline test: reading the car from VISE's files, choosing the engine kind, and how each kind feels.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include "../src/vehicle_profile.h"

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++failures; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::string readAll(const char* path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss; ss << f.rdbuf();
    return ss.str();
}

int main() {
    using namespace tf;
    // 1. The real discord_rpc.json (Lucia driving an Allander = Toyota RAV4).
    const std::string rpc = readAll("tests/discord_rpc_sample.json");
    CHECK(!rpc.empty(), "sample not read");
    const VehicleInfo a = parseRpc(rpc);
    std::printf("discord_rpc.json: found %d, in car %d, model 0x%016llX\n", a.found, a.inVehicle, (unsigned long long)a.model);
    CHECK(a.found && a.inVehicle && a.model == 0xF6A2671DB763F034ull, "rpc parse");
    CHECK(chooseProfile(a.model, a.cls) == Profile::Suv, "Allander is an SUV");
    // "in_vehicle" of the cfg block or "vehicle" keys elsewhere must not be taken; on foot: not in a car.
    std::string foot = rpc;
    foot.replace(foot.find("\"in_vehicle\":true"), 17, "\"in_vehicle\":false");
    const VehicleInfo b = parseRpc(foot);
    CHECK(b.found && !b.inVehicle && b.model == 0, "on foot");
    CHECK(!parseRpc("{\"cfg\":{}}").found && !parseRpc("").found && !parseRpc("{\"live\":{\"in_vehicle\":tr").found, "broken files");
    // 2. The bridge file, as vise.storage.set("vehicle", {...}) would write it.
    const VehicleInfo c = parseBridge("{\"vehicle\":{\"class\":4,\"in_vehicle\":true,\"model\":\"0X006FB8715D528CAE\"}}");
    CHECK(c.found && c.inVehicle && c.cls == 4 && c.model == 0x006FB8715D528CAEull, "bridge parse");
    CHECK(chooseProfile(c.model, c.cls) == Profile::Muscle, "'19 Buffalo (Charger Hellcat) muscle");
    const VehicleInfo d = parseBridge("{\"vehicle\":{\"class\":6,\"in_vehicle\":true,\"model\":\"0X1111222233334444\"}}");
    CHECK(chooseProfile(d.model, d.cls) == Profile::Sport, "unknown model, class 6: sport");
    CHECK(chooseProfile(0xE37CF089BDAFE9F0ull, 6) == Profile::Electric, "Neon (Taycan): electric beats the class");
    CHECK(chooseProfile(0x1234, 14) == Profile::None && chooseProfile(0x1234, 99) == Profile::Normal && chooseProfile(0, -1) == Profile::Normal, "boat / unknown");
    const VehicleInfo e = parseBridge("{\"vehicle\":{\"class\":-1,\"in_vehicle\":false,\"model\":\"\"}}");
    CHECK(e.found && !e.inVehicle, "bridge on foot");
    CHECK(profileFromName("muscle") == Profile::Muscle && profileFromName("auto") == Profile::Count, "names");

    // 3. How each kind feels: idle, a pull at 40% revs, high revs, the kick. Normal must be exactly 0.7.
    Settings s;
    std::printf("\n%-9s %-12s %-12s %-12s %-12s %s\n", "kind", "idle R/L", "pull40% R/L", "rpm95% R/L", "kick R/L", "idle lope L min..max");
    for (int i = 0; i < static_cast<int>(Profile::Count); ++i) {
        const EngineTuning t = tuningOf(static_cast<Profile>(i));
        const Rumble idle = engineRumble(0.16f, 0, false, false, 0, s, t), pull = engineRumble(0.4f, 255, false, false, 0, s, t),
                     high = engineRumble(0.95f, 255, false, false, 0, s, t), kick = engineRumble(0.6f, 255, true, false, 0, s, t);
        int lo = 255, hi = 0;
        for (unsigned long long ms = 0; ms < 1000; ms += 10) { const int l = engineRumble(0.16f, 0, false, false, ms, s, t).left; lo = std::min(lo, l); hi = std::max(hi, l); }
        std::printf("%-9s %3u/%-8u %3u/%-8u %3u/%-8u %3u/%-8u %d..%d\n", t.name, idle.right, idle.left, pull.right, pull.left,
                    high.right, high.left, kick.right, kick.left, lo, hi);
        if (static_cast<Profile>(i) == Profile::None) CHECK(!idle.right && !pull.left && !kick.left, "none is silent");
        CHECK(high.right >= pull.right || t.off, "%s: more revs, more note", t.name);
    }
    const EngineTuning n = tuningOf(Profile::Normal), m = tuningOf(Profile::Muscle), sp = tuningOf(Profile::Sport),
                       su = tuningOf(Profile::Super), el = tuningOf(Profile::Electric);
    // Normal == 0.7 (the old formula, without a tuning).
    for (float r : {0.16f, 0.4f, 0.8f, 1.f}) for (unsigned p : {0u, 128u, 255u}) for (bool k : {false, true})
        CHECK(engineRumble(r, p, k, false, 0, s, n) == engineRumble(r, p, k, false, 0, s), "normal == 0.7");
    CHECK(engineRumble(0.16f, 0, false, false, 0, s, m).left > engineRumble(0.16f, 0, false, false, 0, s, sp).left, "muscle idles heavier than sport");
    CHECK(engineRumble(0.4f, 255, false, false, 0, s, sp).right < engineRumble(0.95f, 255, false, false, 0, s, sp).right * 0.6f, "sport: quiet low, sharp high");
    CHECK(engineRumble(0.6f, 255, true, false, 0, s, su).left < engineRumble(0.6f, 255, true, false, 0, s, m).left, "super kicks softer than muscle");
    CHECK(engineRumble(0.16f, 0, false, false, 0, s, el) == Rumble{}, "electric: silent standing");
    CHECK(engineRumble(0.6f, 255, true, true, 70, s, el).right == engineRumble(0.6f, 255, false, true, 70, s, el).right, "electric: no kick, no limiter");
    std::printf(failures ? "\n%d FAILED\n" : "\nAll profile tests passed.\n", failures);
    return failures ? 1 : 0;
}
