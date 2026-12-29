#include "../src/feel_policy.h"
#include "../src/probe_core.h"
#include <cstdio>
static int failures = 0;
static void expect(bool ok, const char* what) { if (!ok) { std::printf("FAIL: %s\n", what); ++failures; } }
static tf::Effect fx(std::initializer_list<unsigned char> b) { tf::Effect e; int i = 0; for (auto v : b) e.b[i++] = v; return e; }
static std::string words(const tf::Effect& e) { return tf::effectWords(e.b); }
static int total(const tf::Effect& e) { int z[10]; tf::zonesOf(e, z); int s = 0; for (int v : z) s += v; return s; }
static int first(const tf::Effect& e) { int z[10]; tf::zonesOf(e, z); for (int i = 0; i < 10; ++i) if (z[i]) return i; return 10; }

int main() {
    using namespace tf;
    // The exact bytes LMB sent.
    const Effect released = fx({0x05}), ignition = fx({0x21, 0xFF, 0x03, 0, 0, 0, 0}),
                 r2Bump = fx({0x21, 0x80, 0x00}), l2Light = fx({0x21, 0x80, 0x03, 0x00, 0x00, 0x20, 0x00}),
                 l2Brake = fx({0x21, 0xC0, 0x03, 0x00, 0x00, 0x44, 0x09});
    expect(words(l2Light) == "weight z7=2 z8=1 z9=1" && words(l2Brake) == "weight z6=2 z7=3 z8=2 z9=2", "the game's bytes");
    expect(stateOf(released) == GameState::Released && stateOf(ignition) == GameState::Ignition &&
           stateOf(r2Bump) == GameState::Driving, "states");
    int z[10];
    zonesOf(l2Brake, z);
    expect(weightOf(z) == l2Brake, "decode and encode are exact");
    Settings s;
    expect(brakeFeel(l2Light, -1, s) == l2Light && brakeFeel(released, 80, s) == released &&
           brakeFeel(ignition, 80, s) == ignition && brakeFeel(l2Light, 3, s) == l2Light, "the game's states pass");
    Settings off; off.enabled = false;
    expect(brakeFeel(l2Light, 80, off) == l2Light && throttleFeel(r2Bump, 80, off) == r2Bump &&
           reverseBrakeFeel(r2Bump, 20, off) == r2Bump, "switched off");
    // 0.3 felt alike at 40 and at 60 mph. Now each speed is clearly apart.
    const float speeds[] = {20, 40, 60, 90};
    int lastTotal = 0, lastFirst = 10;
    for (float mph : speeds) {
        const Effect e = brakeFeel(l2Light, mph, s), b = brakeFeel(l2Brake, mph, s);
        std::printf("L2 %3.0f mph: %-48s braking: %s\n", mph, words(e).c_str(), words(b).c_str());
        expect(total(e) > lastTotal + 4 && first(e) <= lastFirst, "every speed step clearly heavier");
        lastTotal = total(e); lastFirst = first(e);
    }
    zonesOf(brakeFeel(l2Brake, 90, s), z);
    expect(z[9] == 8 && first(brakeFeel(l2Brake, 90, s)) == 1, "full speed, braking hard: from 10% of the pull, at 8");
    zonesOf(brakeFeel(l2Light, 20, s), z);
    int g[10]; zonesOf(l2Light, g);
    bool never = true;
    for (int i = 0; i < 10; ++i) never = never && z[i] >= g[i];
    expect(never, "never lighter than the game");
    // Speed steps with a margin.
    SpeedStep step;
    expect(step.update(38) == 35 && step.update(40) == 35 && step.update(41.9f) == 35 && step.update(42.1f) == 40 &&
           step.update(38.5f) == 40 && step.update(37.9f) == 35 && step.update(0) == 0, "38-40-38 mph does not flip");
    // Reversing: R2 is the brake.
    std::printf("R2 reversing  5 mph: %s\nR2 reversing 25 mph: %s\n", words(reverseBrakeFeel(r2Bump, 5, s)).c_str(),
                words(reverseBrakeFeel(r2Bump, 25, s)).c_str());
    expect(total(reverseBrakeFeel(r2Bump, 20, s)) > total(reverseBrakeFeel(r2Bump, 5, s)) && first(reverseBrakeFeel(r2Bump, 5, s)) < 10,
           "reversing faster: heavier R2");
    expect(reverseBrakeFeel(r2Bump, 1, s) == r2Bump && reverseBrakeFeel(released, 20, s) == released, "reverse: standing and other states pass");
    Settings noReverse; noReverse.reverse = false;
    expect(reverseBrakeFeel(r2Bump, 20, noReverse) == r2Bump, "reverse switched off");
    // R2 bump.
    std::printf("R2  20 mph: %s\nR2  90 mph: %s\n", words(throttleFeel(r2Bump, 20, s)).c_str(), words(throttleFeel(r2Bump, 90, s)).c_str());
    zonesOf(throttleFeel(r2Bump, 90, s), z);
    expect(z[7] == 6 && z[6] == 0, "R2 bump at speed");
    expect(throttleFeel(ignition, 50, s) == ignition && throttleFeel(released, 50, s) == released, "R2 other states pass");
    std::printf("%d policy failures\n", failures);

    // ---- 0.5: road texture ----
    {
        Settings rs;
        RoadSense flat, rough, hill, frames;
        unsigned long long ms = 0;
        int lf = 0, lr = 0, lh = 0, lfr = 0, maxR = 0;
        for (int i = 0; i < 300; ++i, ms += 10) {
            lf = flat.update(0.01f * ((i % 3) - 1), 20, .01f, ms);                 // tarmac: tiny noise
            const float bump = (i % 12 < 6) ? 0.35f : -0.35f;                       // gravel: up/down every 60 ms
            lr = rough.update(bump, 20, .01f, ms); if (lr > maxR) maxR = lr;
            lh = hill.update(2.0f + i * 0.001f, 20, .01f, ms);                       // climbing a hill
            // same rough road, but the game only gives a new value every 2nd sample (frames slower than us)
            const float held = ((i / 2) % 6 < 3) ? 0.35f : -0.35f;
            lfr = frames.update(held, 20, .01f, ms);
        }
        std::printf("road: flat %d, gravel %d (jolt %.1f), hill %d, gravel at half rate %d\n", lf, lr, rough.jitter(), lh, lfr);
        expect(lf == 0 && lh == 0, "smooth road and hills: no texture");
        expect(lr >= 3 && lfr >= 2, "gravel: texture");
        RoadSense slow; for (int i = 0; i < 100; ++i) slow.update((i % 12 < 6) ? .35f : -.35f, 1.f, .01f, i * 10ull);
        expect(slow.level() == 0, "standing still: nothing");
        // steps one at a time, at least 200 ms apart
        RoadSense step; int seen[5]{}; unsigned long long t0 = 0;
        for (int i = 0; i < 100; ++i) { int l = step.update((i % 4 < 2) ? 1.f : -1.f, 20, .01f, t0); seen[l]++; t0 += 10; }
        expect(step.level() <= 4 && seen[0] > 0, "level climbs, not jumps");
        const Effect drive = fx({0x21, 0x80, 0x00});
        const Effect v = gasWithRoad(drive, drive, 2, 255, rs);
        std::printf("R2 on gravel, full pull: %s\n", words(v).c_str());
        expect(v.b[0] == 0x26 && v.b[9] == 40, "vibration at 40 Hz");
        expect(gasWithRoad(drive, drive, 2, 100, rs) == drive, "pulled less than road_min_pull: the weight");
        expect(gasWithRoad(drive, drive, 0, 255, rs) == drive, "smooth road: the weight");
        expect(gasWithRoad(ignition, ignition, 3, 255, rs) == ignition, "getting in: the game's");
        Settings r0; r0.road = 0;
        expect(gasWithRoad(drive, drive, 3, 255, r0) == drive, "road=0: off");
        int lo = roadVibration(1, rs).b[3] & 7, hi = roadVibration(4, rs).b[3] & 7;
        std::printf("strength: level1 %d, level4 %d (0-7)\n", lo, hi);
        expect(hi > lo, "rougher, stronger");
    }

    // ---- 0.6: steering and road hysteresis ----
    {
        Settings ss;
        expect(shapeSteer(128, 50, ss) == 128, "centre stays centre");
        expect(shapeSteer(255, 10, ss) == 255 && shapeSteer(0, 10, ss) == 0, "full lock at low speed unchanged");
        const int hi = shapeSteer(255, 100, ss) - 128, lo = 128 - shapeSteer(0, 100, ss);
        std::printf("steer full lock at 100 mph: +%d / -%d (of 127/128)\n", hi, lo);
        expect(hi >= 105 && hi <= 110 && lo >= 106 && lo <= 111, "85% lock at speed, both sides");
        const int small = shapeSteer(128 + 25, 10, ss) - 128;
        std::printf("steer small move 25 -> %d at 10 mph\n", small);
        expect(small < 25 && small >= 18, "small moves a bit calmer");
        expect(shapeSteer(200, -1, ss) == 200, "on foot untouched");
        Settings so; so.steer = false; expect(shapeSteer(200, 80, so) == 200, "steer=0 untouched");
        int prev = -1; bool mono = true;
        for (int x = 0; x < 256; ++x) { int o = shapeSteer(static_cast<unsigned char>(x), 60, ss); if (o < prev) mono = false; prev = o; }
        expect(mono, "steering stays in order");
        // motorway noise from the 0.5 log (jolt 3.0-4.4) must not start the vibration; 6+ must
        RoadSense m; unsigned long long ms = 0; int maxM = 0;
        for (int i = 0; i < 400; ++i, ms += 10) { int l = m.update((i % 20 < 10) ? .02f : -.02f, 44, .01f, ms); if (l > maxM) maxM = l; }
        std::printf("motorway noise: jolt %.1f, max level %d\n", m.jitter(), maxM);
        expect(maxM == 0, "motorway noise: no vibration");
    }
    std::printf("%d failures in all\n", failures);
    return failures != 0;
}
