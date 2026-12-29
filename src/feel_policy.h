// TriggerFeel 0.7: what the triggers should feel, from the game's own effect and the car's speed. Pure.
//
// What probe 0.2 showed LMB doing (USB DualSense):
//   on foot / standing:        both released
//   just after getting in:     both "weight z0..z9 = 1" (the whole pull, lightest) until the car moves
//   driving:                   R2 "weight z7=1" (a light bump at ~70%), the same at 3 and at 110 mph
//                              L2 "weight z7=2 z8=1 z9=1", and "z6=2 z7=3 z8=2 z9=2" while braking hard,
//                              back to the light one below ~11 mph
// Rule A: only the driving states are changed, and L2 never gets lighter than the game made it.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>

namespace tf {

struct Effect {
    unsigned char b[11]{};
    bool operator==(const Effect& o) const noexcept { return !std::memcmp(b, o.b, 11); }
    bool operator!=(const Effect& o) const noexcept { return !(*this == o); }
};

// 0 = the zone does not resist, else 1..8. Only resistance (0x21) has zones; anything else is all 0.
inline void zonesOf(const Effect& e, int out[10]) noexcept {
    for (int i = 0; i < 10; ++i) out[i] = 0;
    if (e.b[0] != 0x21) return;
    const unsigned zones = e.b[1] | (e.b[2] << 8);
    const unsigned s = e.b[3] | (e.b[4] << 8) | (e.b[5] << 16) | (static_cast<unsigned>(e.b[6]) << 24);
    for (int i = 0; i < 10; ++i) if (zones >> i & 1) out[i] = static_cast<int>((s >> (3 * i)) & 7) + 1;
}

inline Effect weightOf(const int zones[10]) noexcept {
    Effect e;
    unsigned active = 0, s = 0;
    for (unsigned i = 0; i < 10; ++i)
        if (zones[i] > 0) { active |= 1u << i; s |= static_cast<unsigned>(std::min(zones[i], 8) - 1) << (3 * i); }
    if (!active) { e.b[0] = 0x05; return e; }
    e.b[0] = 0x21;
    e.b[1] = active & 0xFF; e.b[2] = active >> 8;
    e.b[3] = s & 0xFF; e.b[4] = (s >> 8) & 0xFF; e.b[5] = (s >> 16) & 0xFF; e.b[6] = (s >> 24) & 0xFF;
    return e;
}

enum class GameState { Released, Ignition, Driving, Other };
inline GameState stateOf(const Effect& e) noexcept {
    if (e.b[0] == 0x05 || e.b[0] == 0x00) return GameState::Released;
    if (e.b[0] != 0x21) return GameState::Other;
    int z[10];
    zonesOf(e, z);
    int count = 0;
    for (int v : z) count += v > 0;
    return count == 10 ? GameState::Ignition : GameState::Driving;
}

struct Settings {
    bool enabled = true;
    int l2Max = 7;          // 1-8: L2 strength at full speed
    int brakeBite = 1;      // 0-3: added while the game says "braking hard"
    int r2Low = 3, r2High = 6;  // 0-8: the R2 bump at low and at full speed; both 0 = the game's own
    float lowMph = 10, fullMph = 90;
    bool reverse = true;    // reversing: R2 is the brake and gets the weight, L2 is left to the game
    float reverseFullMph = 25;
    int road = 3;           // 0-5: road texture on the gas trigger (R2, or L2 when reversing); 0 = off
    int roadMinPull = 128;  // 0-255: only with the gas trigger pulled at least this far
    int roadHz = 40;        // vibration frequency
    int roadQuiet = 3;      // m/s2: vertical jolt below this is smooth road (the log's ROAD lines show the jolt)
    // 0.6: steering (left stick X), only while driving
    bool steer = true;
    float steerCurve = 1.15f;   // 1 = linear; higher = calmer around the centre, same full lock
    int steerHigh = 85;         // % of the lock left at steer_full_mph (speed-sensitive steering); 100 = off
    float steerLowMph = 30, steerFullMph = 100;
    int steerAntiDz = 0;        // % pushed past the game's own deadzone; 0 = off
    // 0.7: engine rumble (body motors), from an estimated rpm (engine_feel.h)
    int engine = 3;             // 0-5: engine rumble strength; 0 = off (the game's own rumble only)
    int engineIdle = 12;        // 0-40 %: hum at idle; 0 = nothing until the gas is pressed
    int shiftKick = 3;          // 0-5: the jolt on the heavy motor when the car shifts up
    int leftGain = 130;         // 50-200 %: the heavy (left) motor against the light one
    bool rumbleV2 = false;      // 1: also set the newer-firmware rumble flag
};

// The speed in 5 mph steps that only moves on when the speed is 2 mph past the step: every new effect
// restarts in the pad, so 38-40-38 mph must not flip it. Keep one per use; 0 when not moving.
class SpeedStep {
public:
    float update(float mph) noexcept {
        if (!(mph > 0)) return step_ = 0;
        if (mph >= step_ + 5 + 2 || mph < step_ - 2) step_ = std::floor(mph / 5.f) * 5.f;
        return step_;
    }
    float value() const noexcept { return step_; }
private:
    float step_ = 0;
};

// 0..1 over the speed range. Eased in, so the middle of the range already feels clearly heavier.
inline float speedAmount(float mph, float low, float full) noexcept {
    if (!(mph > 0)) return 0;
    const float a = std::clamp((mph - low) / std::max(1.f, full - low), 0.f, 1.f);
    return 1 - (1 - a) * (1 - a);
}
inline float speedAmount(float mph, const Settings& s) noexcept { return speedAmount(mph, s.lowMph, s.fullMph); }

// The weight for a brake trigger at amount a (0..1): starts in zone 6 when slow, zone 1 at full; strength 2..top.
inline void brakeZones(float a, int top, int bite, int out[10]) noexcept {
    for (int i = 0; i < 10; ++i) out[i] = 0;
    const int start = static_cast<int>(std::lround(6 - 5 * a));
    const int strength = std::clamp(static_cast<int>(std::lround(2 + (top - 2) * a)) + bite, 1, 8);
    for (int i = start; i < 10; ++i) out[i] = i == start ? std::max(1, strength - 1) : strength;
}

// mph: the speed when the brake was pressed (stepped); < 0 when not driving. In every state but driving the
// game's effect goes through unchanged.
inline Effect brakeFeel(const Effect& game, float mph, const Settings& s) noexcept {
    if (!s.enabled || mph < 5 || stateOf(game) != GameState::Driving) return game;
    int g[10], mine[10];
    zonesOf(game, g);
    bool braking = false;
    for (int v : g) braking = braking || v >= 3;
    brakeZones(speedAmount(mph, s), s.l2Max, braking ? s.brakeBite : 0, mine);
    for (int i = 0; i < 10; ++i) mine[i] = std::max(mine[i], g[i]);
    return weightOf(mine);
}

// Reversing: R2 stops the car, so it gets a brake's weight from the reverse speed. The game keeps its R2 bump
// there, which is replaced. Below 2 mph the game's own effect.
inline Effect reverseBrakeFeel(const Effect& game, float reverseMph, const Settings& s) noexcept {
    if (!s.enabled || !s.reverse || reverseMph < 2 || stateOf(game) != GameState::Driving) return game;
    int mine[10];
    brakeZones(speedAmount(reverseMph, 0, s.reverseFullMph), s.l2Max, 0, mine);
    return weightOf(mine);
}

// The game's bump is one zone at 70%; it gets stronger with speed. Any other R2 state is the game's.
inline Effect throttleFeel(const Effect& game, float mph, const Settings& s) noexcept {
    if (!s.enabled || mph < 0 || (s.r2Low <= 0 && s.r2High <= 0) || stateOf(game) != GameState::Driving) return game;
    int g[10];
    zonesOf(game, g);
    int zones = 0, at = -1;
    for (int i = 0; i < 10; ++i) if (g[i]) { ++zones; at = i; }
    if (zones != 1) return game;
    const float a = speedAmount(mph, s);
    const int strength = std::clamp(static_cast<int>(std::lround(s.r2Low + (s.r2High - s.r2Low) * a)), 1, 8);
    int mine[10]{};
    mine[at] = std::max(strength, g[at]);
    return weightOf(mine);
}

// ---- road texture (0.5) ----
// How rough the road is, from the body's vertical motion: the jump in vertical speed between two samples, taken
// against its own slow average, so a hill or a long dip is not a bump. The game's surface type is not read; what is
// felt is the car moving up and down: kerbs, potholes, gravel, off road, landings. Smooth tarmac stays at 0.
// Output: level 0..4, held at least 200 ms and moved one step at a time, because each new level restarts the
// vibration in the pad and a flickering level would feel like a buzz.
class RoadSense {
public:
    float quiet = 3.f, rough = 15.f, enterMargin = 1.5f;   // m/s2 of vertical jolt: nothing below quiet, level 4 at rough (road_quiet in the ini)
    int update(float vertical, float speedMps, float dt, unsigned long long nowMs) noexcept {
        if (!(dt >= 0 && dt < .5f) || !std::isfinite(vertical)) { reset(); return 0; }
        // Sampled faster than the game's frames: the same value twice is not "no movement", it is "no new frame".
        // Only a new value (or 0.2 s of the same) counts, over the whole time since the last one.
        pending_ += dt;
        if (have_ && vertical == last_ && pending_ < .2f) return level_;
        dt = pending_;
        pending_ = 0;
        if (have_ && dt > 0) {
            const float accel = (vertical - last_) / dt;
            if (std::isfinite(accel) && std::fabs(accel) < 300.f) {
                baseline_ += (accel - baseline_) * (1 - std::exp(-dt / .6f));
                const float jolt = std::fabs(accel - baseline_);
                // Rises at once, falls over about a quarter of a second: a single kerb is felt, not lost between samples.
                jitter_ = jolt > jitter_ ? jolt : jitter_ + (jolt - jitter_) * (1 - std::exp(-dt / .25f));
            }
        }
        last_ = vertical; have_ = true;
        const float amount = speedMps < 2.f ? 0.f : std::clamp((jitter_ - quiet) / (rough - quiet), 0.f, 1.f);
        int target = amount <= 0.f ? 0 : std::clamp(static_cast<int>(std::ceil(amount * 4)), 1, 4);
        // 0.5 log: smooth motorway gave jolts of 3.0-4.4 that flicked level 1 on and off every 200 ms. To start,
        // the jolt must be clearly over quiet; once on, it stays at least 400 ms.
        if (level_ == 0 && target > 0 && jitter_ < quiet + enterMargin) target = 0;
        const unsigned long long hold = (level_ == 1 && target == 0) ? 400 : 200;
        if (target != level_ && nowMs - changedMs_ >= hold) {
            level_ += target > level_ ? 1 : -1;
            changedMs_ = nowMs;
        }
        return level_;
    }
    void reset() noexcept { have_ = false; baseline_ = jitter_ = pending_ = 0; level_ = 0; }
    float jitter() const noexcept { return jitter_; }
    int level() const noexcept { return level_; }
private:
    float last_ = 0, baseline_ = 0, jitter_ = 0, pending_ = 0;
    bool have_ = false;
    int level_ = 0;
    unsigned long long changedMs_ = 0;
};

// Vibration over the whole pull (0x26): level 1..4 of the road and the setting 1..5 give strength 1..8.
inline Effect roadVibration(int level, const Settings& s) noexcept {
    Effect e;
    if (level <= 0 || s.road <= 0) { e.b[0] = 0x05; return e; }
    const int strength = std::clamp(static_cast<int>(std::lround(level * (1 + s.road) * 8.f / 24.f)), 1, 8);
    unsigned zones = 0x3FF, st = 0;
    for (unsigned i = 0; i < 10; ++i) st |= static_cast<unsigned>(strength - 1) << (3 * i);
    e.b[0] = 0x26;
    e.b[1] = zones & 0xFF; e.b[2] = zones >> 8;
    e.b[3] = st & 0xFF; e.b[4] = (st >> 8) & 0xFF; e.b[5] = (st >> 16) & 0xFF; e.b[6] = (st >> 24) & 0xFF;
    e.b[9] = static_cast<unsigned char>(std::clamp(s.roadHz, 5, 200));
    return e;
}

// The gas trigger: on a rough road, held down far enough, it vibrates instead of its weight. A DualSense plays one
// effect per trigger, so the bump comes back as soon as the road is smooth or the trigger is let go.
inline Effect gasWithRoad(const Effect& base, const Effect& game, int roadLevel, unsigned pull, const Settings& s,
                          bool checkGame = true) noexcept {
    if (!s.enabled || s.road <= 0 || roadLevel <= 0 || static_cast<int>(pull) < s.roadMinPull) return base;
    // Getting in, standing, other states: the game's. Reversing: the game sets L2 to "released", so not checked there.
    if (checkGame && stateOf(game) != GameState::Driving) return base;
    return roadVibration(roadLevel, s);
}

// ---- steering (0.6) ----
// The stick reaches the game as 0..255 with 128 in the middle, whatever sensor the pad has. What can be shaped:
//  - a curve: small movements smaller, full lock unchanged (finer lane changes with a drift-free Hall stick);
//  - speed-sensitive lock: at speed, full stick turns less, like a real car's steering ratio;
//  - anti-deadzone: start past the game's own deadzone (off by default; the game's deadzone is not known).
inline unsigned char shapeSteer(unsigned char x, float mph, const Settings& s) noexcept {
    if (!s.enabled || !s.steer || mph < 0) return x;
    float v = (static_cast<int>(x) - 128) / (x >= 128 ? 127.f : 128.f);
    const float sign = v < 0 ? -1.f : 1.f;
    float a = std::clamp(std::fabs(v), 0.f, 1.f);
    if (a < 0.01f) return x;
    a = std::pow(a, std::clamp(s.steerCurve, .5f, 3.f));
    const float t = std::clamp((mph - s.steerLowMph) / std::max(1.f, s.steerFullMph - s.steerLowMph), 0.f, 1.f);
    a *= 1.f - t * (1.f - std::clamp(s.steerHigh, 30, 100) / 100.f);
    const float ad = std::clamp(s.steerAntiDz, 0, 30) / 100.f;
    a = ad + a * (1.f - ad);
    const int out = 128 + static_cast<int>(std::lround(sign * a * (sign < 0 ? 128.f : 127.f)));
    return static_cast<unsigned char>(std::clamp(out, 0, 255));
}

}  // namespace tf
