// TriggerFeel 0.7 offline test: the engine estimate on a real drive (RpmProbe 0.2's log: time, mph, R2)
// and on made-up cars. No game, no pad.
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <algorithm>
#include <cmath>
#include "../src/engine_feel.h"

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++failures; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Row { unsigned long long ms; float mph; unsigned r2; int rev = 0; };

// Feeds rows at 10 ms steps (as the mod's loop does), the speed held between rows like the game's frames.
static int limiterMs = 0;
static std::vector<float> drive(tf::EngineSense& e, const std::vector<Row>& rows, bool print, unsigned fps = 60) {
    std::vector<float> shifts;
    tf::Settings s;
    float lastRpm = 0;
    int lastGear = 1;
    for (size_t i = 1; i < rows.size(); ++i) {
        for (unsigned long long t = rows[i - 1].ms; t < rows[i].ms; t += 10) {
            // The game's speed moves every frame; the log has it every 100-150 ms, so in between it is drawn
            // in a straight line, changing every 16 ms (60 fps).
            const unsigned long long frame = t - t % (1000 / fps);
            const float k = static_cast<float>(frame > rows[i - 1].ms ? frame - rows[i - 1].ms : 0) / (rows[i].ms - rows[i - 1].ms);
            const float mph = rows[i - 1].mph + (rows[i].mph - rows[i - 1].mph) * std::min(k, 1.f);
            const bool sh = e.update(mph / 2.23694f, rows[i - 1].rev != 0, rows[i - 1].r2, 0.01f, t);
            const tf::Rumble r = tf::engineRumble(e.rpm(), rows[i - 1].r2, e.kicking(t), e.limiter(), t, s);
            if (e.limiter() && mph > 5) limiterMs += 10;
            CHECK(std::isfinite(e.rpm()) && e.rpm() >= 0 && e.rpm() <= 1.001f, "rpm %f", e.rpm());
            if (sh) {
                shifts.push_back(rows[i - 1].mph);
                if (print) std::printf("  shift %d->%d at %5.1f mph (%s), rpm before %.2f, rumble R%3u L%3u\n", lastGear, e.gear(),
                                       rows[i - 1].mph, e.lastShiftKind() == 1 ? "seen" : "estimated", lastRpm, r.right, r.left);
            }
            lastGear = e.gear();
            lastRpm = e.rpm();
        }
    }
    return shifts;
}

int main() {
    // 1. The real drive.
    std::vector<Row> rows;
    if (FILE* f = std::fopen("tests/drive_log_0_2.txt", "r")) {
        Row r;
        while (std::fscanf(f, "%llu %f %u %d", &r.ms, &r.mph, &r.r2, &r.rev) == 4) rows.push_back(r);
        std::fclose(f);
    }
    CHECK(rows.size() > 1000, "drive log not read (%zu rows)", rows.size());
    {
        std::printf("Real drive (RpmProbe 0.2 log, %zu rows):\n", rows.size());
        tf::EngineSense e;
        const auto shifts = drive(e, rows, true);
        int near[5] = {};
        const float expect[5] = {22, 38, 59, 78, 94};
        for (float m : shifts) for (int k = 0; k < 5; ++k) if (std::fabs(m - expect[k]) < 3) ++near[k];
        for (int k = 0; k < 5; ++k) CHECK(near[k] == 3, "%d shifts near %.0f mph, 3 runs", near[k], expect[k]);
        CHECK(shifts.size() == 15, "%zu shifts, 15 real ones", shifts.size());
        CHECK(limiterMs <= 200, "rev limiter on while driving for %d ms", limiterMs);   // only the tail of a standing rev
        for (unsigned fps : {30u, 45u}) {                      // a slower game: the same shifts
            tf::EngineSense slow;
            const auto s2 = drive(slow, rows, false, fps);
            std::printf("  at %u fps: %zu shifts\n", fps, s2.size());
            CHECK(s2.size() >= 13 && s2.size() <= 15, "%u fps: %zu shifts", fps, s2.size());
        }
        std::printf("  learned: ");
        for (int g = 1; g <= 6; ++g) std::printf("%d:%.0f%s ", g, e.shiftMph(g), e.learned(g) ? "*" : "");
        std::printf("\n");
    }
    // 2. A made-up car with longer gears (shifts at 30, 52, 80 mph): learns them, no extra shifts.
    {
        std::vector<Row> car;
        unsigned long long t = 0;
        float mph = 0;
        const float at[] = {30, 52, 80, 999};
        int g = 0;
        for (int i = 0; i < 70; ++i) car.push_back({t += 50, 0, 0, 0});            // standing
        while (mph < 95) {
            float a = 12.f - g * 2.5f;                                           // mph per second
            mph += a * 0.05f;
            if (mph >= at[g]) {                                                  // the shift: 0.3 s without drive
                for (int k = 0; k < 6; ++k) car.push_back({t += 50, mph -= 0.02f, 255, 0});
                ++g;
            }
            car.push_back({t += 50, mph, 255, 0});
        }
        tf::EngineSense e;
        std::printf("Made-up car, shifts at 30/52/80 mph:\n");
        const auto shifts = drive(e, car, true);
        CHECK(shifts.size() == 3, "%zu shifts", shifts.size());
        CHECK(e.learned(1) && std::fabs(e.shiftMph(1) - 30) < 2, "gear 1 learned %.1f", e.shiftMph(1));
        CHECK(e.gear() == 4, "gear %d at the end", e.gear());
    }
    // 3. Standing: idle, then full revs: the limiter; the engine setting 0 is silent.
    {
        tf::EngineSense e;
        tf::Settings s;
        unsigned long long t = 0;
        for (int i = 0; i < 100; ++i) e.update(0, false, 0, 0.01f, t += 10);
        const tf::Rumble idle = tf::engineRumble(e.rpm(), 0, false, false, t, s);
        std::printf("Idle: rpm %.2f, rumble R%u L%u\n", e.rpm(), idle.right, idle.left);
        CHECK(idle.right > 20 && idle.right < 60, "idle right %u", idle.right);
        for (int i = 0; i < 200; ++i) e.update(0, false, 255, 0.01f, t += 10);
        const tf::Rumble rev = tf::engineRumble(e.rpm(), 255, false, e.limiter(), t, s);
        std::printf("Full revs standing: rpm %.2f, limiter %d, rumble R%u L%u\n", e.rpm(), e.limiter(), rev.right, rev.left);
        CHECK(e.rpm() > 0.95f && e.limiter(), "rev");
        s.engine = 0;
        const tf::Rumble off = tf::engineRumble(e.rpm(), 255, true, true, t, s);
        CHECK(off.right == 0 && off.left == 0, "engine=0 not silent");
        s.engine = 3;
        const tf::Rumble kick = tf::engineRumble(0.6f, 255, true, false, t, s);
        std::printf("Shift kick: R%u L%u\n", kick.right, kick.left);
        CHECK(kick.left >= 200, "kick left %u", kick.left);
    }
    // 4. Rubbish in: no NaN, gear stays in range.
    {
        tf::EngineSense e;
        unsigned long long t = 0;
        for (int i = 0; i < 3000; ++i) {
            const float v = (i % 37 == 0) ? NAN : static_cast<float>(std::rand() % 60);
            e.update(v, i % 500 < 50, std::rand() % 256, (i % 100 == 0) ? 2.f : 0.01f, t += 10);
            CHECK(e.gear() >= 1 && e.gear() <= tf::EngineSense::Gears && std::isfinite(e.rpm()), "gear %d rpm %f", e.gear(), e.rpm());
        }
    }
    std::printf(failures ? "\n%d FAILED\n" : "\nAll engine tests passed.\n", failures);
    return failures ? 1 : 0;
}
