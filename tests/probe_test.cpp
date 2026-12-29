// Offline tests: DualSense reports, and the vehicle reader against a small fake game.
#include "../src/probe_core.h"
#include "../src/game_reader.h"
#include <cstdio>
#include <cstring>
#include <map>
static int failures = 0;
static void expect(bool ok, const char* what) { if (!ok) { std::printf("FAIL: %s\n", what); ++failures; } }

struct FakeGame {
    std::map<uintptr_t, unsigned char> mem;
    void put(uintptr_t a, const void* p, size_t n) { auto b = static_cast<const unsigned char*>(p); for (size_t i = 0; i < n; ++i) mem[a + i] = b[i]; }
    template <class T> void at(uintptr_t a, T v) { put(a, &v, sizeof(v)); }
    void bytes(uintptr_t a, const char* hex) { for (size_t i = 0; hex[2 * i]; ++i) { unsigned v; std::sscanf(hex + 2 * i, "%2x", &v); mem[a + i] = (unsigned char)v; } }
    bool read(uintptr_t a, void* out, size_t n) const {
        auto o = static_cast<unsigned char*>(out);
        for (size_t i = 0; i < n; ++i) { auto it = mem.find(a + i); if (it == mem.end()) return false; o[i] = it->second; }
        return true;
    }
};

static void readerTest() {
    using namespace tf;
    const uintptr_t base = 0x140000000;
    FakeGame g;
    g.bytes(base + 0x50BB780, "b811050000488d15243cb005");
    g.bytes(base + 0x4E238F0, "81e1ffff010081f9ffff01007410");
    g.bytes(base + 0x4F7B6A0, "803dd1ab4c02000f95c0c3");
    const uintptr_t D = base + 0x50BB785 + 7 + 0x05B03C24;          // from the signature's own displacement
    const uintptr_t PAUSE = base + 0x4F7B6A0 + 7 + 0x024CABD1;
    const uintptr_t FG = base + 0x7000000;                         // RIP-relative: within 2 GB of the code
    g.at<int32_t>(base + 0x4E238FE + 3, int32_t(FG - (base + 0x4E238FE + 7)));
    g.at<uint8_t>(PAUSE, 0);
    // pedestrians: archetype 3, ten places, the player at 5
    const uintptr_t pd = D + 3 * 0x238, M3 = 0x210000000, A3 = 0x220000000, F = 0x230000000;
    g.at<uint32_t>(pd + 0x10, 10); g.at<uint32_t>(pd + 0x14, 32); g.at<uint8_t>(pd + 0x66, 0);
    g.at<uint64_t>(pd + 0x20, M3); g.at<uint64_t>(pd + 0x30, A3);
    g.at<uint64_t>(FG, F);
    for (int i = 0; i < 10; ++i) g.at<uint8_t>(F + i, i == 5 ? 2 : 0);
    const uint32_t ped = 0x60000 | 5, car = 0x40000 | 2;
    const uintptr_t pedEnt = 0x300000000, carEnt = 0x310000000, REC = 0x320000000, ATT = 0x330000000, INT = 0x340000000;
    for (int s = 0; s < 32; ++s) g.at<uint16_t>(M3 + (5 * 32 + s) * 2, (s == 0 || s == 7 || s == 20) ? 0 : 65535);
    g.at<uint64_t>(A3 + 0 * 16, REC); g.at<uint64_t>(A3 + 0 * 16 + 8, 0x40);
    g.at<uint64_t>(A3 + 7 * 16, ATT); g.at<uint64_t>(A3 + 7 * 16 + 8, 0x160);
    g.at<uint64_t>(A3 + 20 * 16, INT); g.at<uint64_t>(A3 + 20 * 16 + 8, 0x100);
    g.at<uint64_t>(REC + 8, pedEnt | 1);
    g.at<uint8_t>(pedEnt + 0x30, 3); g.at<uint32_t>(pedEnt + 0x9C, ped);
    g.at<uint64_t>(ATT, base + 0x65A7060); g.at<uint64_t>(ATT + 8, pedEnt); g.at<uint64_t>(ATT + 0x10, carEnt);
    g.at<uint32_t>(INT + 0x80, car);
    // vehicles: archetype 2
    const uintptr_t vd = D + 2 * 0x238, M2 = 0x250000000, A2 = 0x260000000, VR = 0x270000000;
    g.at<uint32_t>(vd + 0x10, 10); g.at<uint32_t>(vd + 0x14, 8); g.at<uint8_t>(vd + 0x66, 1);
    g.at<uint64_t>(vd + 0x20, M2); g.at<uint64_t>(vd + 0x30, A2);
    g.at<uint16_t>(M2 + (2 * 8 + 1) * 2, 3);
    g.at<uint64_t>(A2 + 16, VR); g.at<uint64_t>(A2 + 24, 0x5E0);
    const uintptr_t rec = VR + 3 * 0x5E0;
    g.at<uint64_t>(rec, base + 0x65431D0); g.at<uint64_t>(rec + 8, carEnt);
    const float vel[3]{30, 40, 0}; g.put(rec + 0x80, vel, sizeof(vel));
    g.at<uint8_t>(carEnt + 0x30, 2); g.at<uint32_t>(carEnt + 0x9C, car);
    const float m[12]{1, 0, 0, 0, .6f, .8f, 0, 0, 0, 0, 1, 0}; g.put(carEnt + 0x40, m, sizeof(m));

    GameReader reader(base, [&g](uintptr_t a, void* o, size_t n) { return g.read(a, o, n); });
    expect(reader.start(), "signatures and addresses");
    VehicleState v = reader.vehicle(true);
    expect(v.inVehicle && std::fabs(v.speed - 50) < .01f && std::fabs(v.forward - 50) < .01f && v.vehicleHandle == car,
           "speed and forward speed of the player's car");
    v = reader.vehicle(false);
    expect(v.inVehicle, "the remembered player still works");
    g.at<uint32_t>(INT + 0x80, 0);
    v = reader.vehicle(false);
    expect(!v.inVehicle && !std::strcmp(v.reason, "on foot"), "on foot");
    g.at<uint32_t>(INT + 0x80, car);
    g.at<uint64_t>(rec, base + 0x1234);
    expect(!reader.vehicle(false).inVehicle, "an unknown vehicle layout is refused");
    g.at<uint64_t>(rec, base + 0x65431D0);
    g.at<uint8_t>(F + 6, 2);                                     // two players: refuse
    g.at<uint8_t>(pedEnt + 0x30, 3);
    expect(reader.vehicle(true).inVehicle, "a flag without a valid ped does not count");
    g.bytes(base + 0x4F7B6A0, "803dd1ab4c02000f95c0c4");
    GameReader other(base, [&g](uintptr_t a, void* o, size_t n) { return g.read(a, o, n); });
    expect(!other.start() && !other.vehicle(true).inVehicle, "another game build: nothing is read");
}

int main() {
    using namespace tf;
    expect(isDualSense(0x054C, 0x0CE6) && !isDualSense(0x37D7, 0x2501), "pads");
    unsigned char in[64]{0x01, 128, 128, 128, 128, 200, 30};
    unsigned l2 = 0, r2 = 0;
    expect(inputTriggers(in, 64, l2, r2) && l2 == 200 && r2 == 30, "USB triggers");
    // The effects LMB sent in the first probe log.
    const unsigned char r2Game[11]{0x21, 0x80, 0x00}, l2Heavy[11]{0x21, 0xC0, 0x03, 0x00, 0x00, 0x44, 0x09}, off[11]{0x05};
    expect(effectWords(r2Game) == "weight z7=1", "game R2: a light bump at 70%");
    expect(effectWords(l2Heavy) == "weight z6=2 z7=3 z8=2 z9=2", "game L2, the heavier one");
    expect(effectWords(off) == "released", "released");
    unsigned char head[4096]{'M', 'Z'};
    head[60] = 0x80; std::memcpy(head + 0x80, "PE\0\0", 4);
    const uint32_t stamp = GameStamp, size = GameSize;
    std::memcpy(head + 0x88, &stamp, 4); std::memcpy(head + 0x80 + 80, &size, 4);
    expect(isGameHeader(head, sizeof(head)), "game header");
    head[0x88] ^= 1;
    expect(!isGameHeader(head, sizeof(head)), "another build");
    readerTest();
    std::printf("%d probe failures\n", failures);
    return failures != 0;
}
