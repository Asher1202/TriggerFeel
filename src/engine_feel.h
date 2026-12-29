// TriggerFeel 0.8: engine rumble. Pure, no Windows calls (tests/engine_test.cpp runs it on real logs).
//
// The game's rpm was not found in memory (RpmProbe 0.1-0.3), so the rpm is estimated:
//  - the shifts are seen in the speed: on full throttle the acceleration has been clearly positive and suddenly
//    drops to about 0 (RpmProbe 0.2/0.3 logs: 22, 38, 59, 79, 95 mph on the test car, the same every run);
//  - within a gear the rpm follows the speed (speed / that gear's shift speed), so it climbs, drops at the
//    shift and climbs again;
//  - each car learns its own shift speeds from the first shifts seen; until then the test car's are used.
// Out: rpm 0..1 of the redline, the gear, and a short "kick" when the car shifts up.
// 0.8: how the rpm becomes rumble depends on the kind of engine (EngineTuning, vehicle_profile.h).
#pragma once
#include <algorithm>
#include <cmath>
#include "feel_policy.h"

namespace tf {

class EngineSense {
public:
    static constexpr int Gears = 8;
    float idle = 0.16f;                       // rpm at idle, part of the redline
    unsigned kickMs = 150;                    // 0.8: how long the shift kick lasts, per engine type

    EngineSense() { resetCar(); }

    // A new car: its shift speeds are not known yet.
    void resetCar() noexcept {
        static const float defaults[Gears] = {22, 38, 59, 79, 95, 115, 140, 170};   // mph, RpmProbe log
        for (int i = 0; i < Gears; ++i) { top_[i] = defaults[i]; learned_[i] = false; }
        gear_ = 1; rpm_ = idle; accel_ = avg_ = 0; armed_ = false; have_ = false; pending_ = 0;
        kickUntil_ = 0; autoAt_ = 0; limitFrom_ = 0; limiter_ = false; shifts_ = 0;
    }

    // speed: m/s (any direction); reverse: moving backwards; pull: the gas trigger 0-255; dt: s since last call.
    // Returns true on the call where an upshift is seen (for the log).
    bool update(float speed, bool reverse, unsigned pull, float dt, unsigned long long nowMs) noexcept {
        lastShift_ = 0;
        if (!std::isfinite(speed) || speed < 0 || !(dt >= 0) || dt > 0.5f) { have_ = false; pending_ = 0; return false; }
        const float load = std::clamp(pull / 255.f, 0.f, 1.f);
        const float mph = speed * 2.23694f;
        bool shifted = false;
        // Acceleration from the speed, at most 20 times a second (the game's frames are slower than this loop,
        // the same speed twice is no new frame). Time-based smoothing: the same as RpmProbe's at 50 ms steps.
        pending_ += dt;
        if (!have_) { lastSpeed_ = speed; have_ = true; pending_ = 0; }
        else if (pending_ >= 0.05f) {
            const float step = pending_;
            pending_ = 0;
            const float a = (speed - lastSpeed_) / step;
            lastSpeed_ = speed;
            if (std::isfinite(a) && std::fabs(a) < 100.f) {
                accel_ += (a - accel_) * (1 - std::exp(-step / 0.098f));
                shifted = !reverse && seeShift(load, speed, mph, step, nowMs);
            }
        }
        if (reverse) gear_ = 1;
        else {
            // Missed shifts, part throttle: the game shifts by itself, so does the estimate.
            // On full throttle the real shift is waited for: 15% past a learned shift speed, 60% past a guessed one
            // (a longer-geared car must get to its own first shift to learn it).
            const bool hard = pull > 200;
            while (gear_ < Gears && mph > top_[gear_ - 1] * (!hard ? 0.97f : learned_[gear_ - 1] ? 1.15f : 1.6f)) {
                ++gear_;
                autoAt_ = nowMs;
                if (hard) kickUntil_ = nowMs + kickMs;
                lastShift_ = 2;
            }
            // Slowing down: down a gear when the one below would be at 60% again.
            while (gear_ > 1 && mph < top_[gear_ - 2] * 0.6f) --gear_;
        }
        // rpm target
        const float top = reverse ? 20.f : top_[gear_ - 1];
        float target = mph / top;
        if (speed < 0.5f) target = idle + load * (1 - idle);                        // standing: free revs
        else if (gear_ == 1) target = std::max(target, idle + load * 0.55f * (1 - mph / top));   // pulling away, clutch slipping
        target = std::clamp(target, idle, 1.f);
        // The rev limiter: only when held there (standing on the gas, or a gear held past its end), not for the
        // moment before every shift.
        if (!(target >= 0.99f && load > 0.8f)) limitFrom_ = 0;
        else if (!limitFrom_) limitFrom_ = nowMs ? nowMs : 1;
        limiter_ = limitFrom_ && nowMs - limitFrom_ >= 400;
        if (nowMs < kickUntil_) target = std::min(target, rpm_);                  // no climb during the shift
        const float tau = target > rpm_ ? 0.10f : 0.12f;
        rpm_ += (target - rpm_) * (1 - std::exp(-dt / tau));
        return shifted || lastShift_ == 2;
    }

    // Out of the car or paused: the next speed is not compared with this one.
    void pause() noexcept { have_ = false; pending_ = 0; avg_ = 0; armed_ = false; }

    float rpm() const noexcept { return rpm_; }
    int gear() const noexcept { return gear_; }
    float accel() const noexcept { return accel_; }
    bool kicking(unsigned long long nowMs) const noexcept { return nowMs < kickUntil_; }
    bool limiter() const noexcept { return limiter_; }
    float shiftMph(int gear) const noexcept { return gear >= 1 && gear <= Gears ? top_[gear - 1] : 0; }
    bool learned(int gear) const noexcept { return gear >= 1 && gear <= Gears && learned_[gear - 1]; }
    int lastShiftKind() const noexcept { return lastShift_; }   // 1 seen in the speed, 2 estimated (missed / part throttle)
    unsigned shifts() const noexcept { return shifts_; }

private:
    // RpmProbe 0.3's ShiftSense, time-based. A dip only counts as a shift near where this gear's shift is
    // expected (60%..160% of it); a dip at 10 mph in a gear that shifts at 38 is a bump, not a shift.
    bool seeShift(float load, float speed, float mph, float step, unsigned long long nowMs) noexcept {
        if (!(load > 200 / 255.f && speed > 3.f)) { avg_ = 0; armed_ = false; return false; }
        bool dip = false;
        if (armed_ && accel_ < 0.35f * avg_ && accel_ < 1.2f && nowMs - lastDip_ > 1000) { dip = true; lastDip_ = nowMs; armed_ = false; }
        avg_ += (accel_ - avg_) * (1 - std::exp(-step / 0.308f));
        if (avg_ > 1.8f) armed_ = true;
        if (!dip || gear_ >= Gears || nowMs - autoAt_ < 1500) return false;
        const int g = gear_ - 1;
        const float expected = top_[g];
        if (mph < 0.6f * expected || mph > 1.6f * expected) return false;
        if (!learned_[g]) {
            const float ratio = mph / expected;                   // this car is longer or shorter geared: so are the rest
            for (int i = g + 1; i < Gears; ++i) if (!learned_[i]) top_[i] *= ratio;
            top_[g] = mph;
            learned_[g] = true;
        } else top_[g] += (mph - top_[g]) * 0.3f;
        ++gear_;
        ++shifts_;
        kickUntil_ = nowMs + kickMs;
        lastShift_ = 1;
        return true;
    }

    float top_[Gears]{};
    bool learned_[Gears]{};
    int gear_ = 1, lastShift_ = 0;
    float rpm_ = 0, accel_ = 0, avg_ = 0, lastSpeed_ = 0, pending_ = 0;
    bool armed_ = false, have_ = false, limiter_ = false;
    unsigned long long kickUntil_ = 0, autoAt_ = 0, lastDip_ = 0, limitFrom_ = 0;
    unsigned shifts_ = 0;
};

struct Rumble {
    unsigned char right = 0, left = 0;           // right: the light, fast motor; left: the heavy one
    bool operator==(const Rumble& o) const noexcept { return right == o.right && left == o.left; }
    bool operator!=(const Rumble& o) const noexcept { return !(*this == o); }
};

// 0.8: how one kind of engine feels, as factors on the 0.7 feel (all 1 = exactly 0.7).
struct EngineTuning {
    const char* name = "normal";
    bool off = false;           // no engine to feel (boat, aircraft, bicycle): the game's own rumble only
    float idle = 1, right = 1, left = 1, kick = 1;
    unsigned kickMs = 150;
    float lopeHz = 0, lopeDepth = 0;   // idle lope: the heavy motor swells and fades (a big V8's cam, a V-twin)
    float curve = 2;            // light motor against rpm: higher = quiet low down, sharp near the redline
    float note = 0.55f;         // light motor from the rpm alone (0 = only under load, an electric motor)
    bool limiter = true;
};

// The engine on the body motors. Light motor: the engine's note, with the rpm and the load. Heavy motor: the pull
// (strongest pulling hard at low rpm) and the shift kick. At the rev limiter the light motor stutters.
inline Rumble engineRumble(float rpm, unsigned pull, bool kick, bool limiter, unsigned long long nowMs,
                           const Settings& s, const EngineTuning& t = EngineTuning{}) noexcept {
    Rumble out;
    if (!s.enabled || s.engine <= 0 || t.off) return out;
    const float r = std::clamp(rpm, 0.f, 1.f), load = std::clamp(pull / 255.f, 0.f, 1.f);
    const float scale = s.engine / 3.f;                          // 3 = as designed, 5 = two thirds stronger
    const float hum = std::clamp(s.engineIdle, 0, 40) * 2.55f * t.idle;   // raw motor value at idle
    float right = hum + (220 - hum) * (t.note * std::pow(r, t.curve) + 0.45f * load * r) * scale * t.right;
    float left = 0.6f * hum + 170 * load * (0.25f + 0.55f * (1 - r)) * scale * t.left;
    if (t.lopeDepth > 0 && t.lopeHz > 0) {                       // strongest at idle, gone by about half revs
        const float lowRev = std::clamp(1 - (r - 0.16f) / 0.35f, 0.f, 1.f);
        const float wave = 0.5f + 0.5f * std::sin(6.2831853f * t.lopeHz * static_cast<float>(nowMs % 100000) / 1000.f);
        const float m = 1 - t.lopeDepth * wave * lowRev;
        left *= m;
        right *= 1 - 0.5f * (1 - m);
    }
    if (limiter && t.limiter && (nowMs / 70) % 2) right *= 0.4f;
    if (kick && s.shiftKick > 0 && t.kick > 0) {
        left = std::max(left, (60.f + 39.f * s.shiftKick) * t.kick);
        right *= 0.4f;
    }
    left *= std::clamp(s.leftGain, 50, 200) / 100.f;
    const auto q = [](float v) { return static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(v / 4.f)) * 4, 0, 255)); };
    out.right = q(right);
    out.left = q(left);
    return out;
}

}  // namespace tf
