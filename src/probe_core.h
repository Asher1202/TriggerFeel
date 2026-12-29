// TriggerFeel probe: the pure part. What a DualSense report is, where its triggers are, and how a report is
// written to the log. No Windows calls, so tests/probe_test.cpp runs the same code anywhere.
#pragma once
#include <cstddef>
#include <cstdio>
#include <string>

namespace tf {

// Sony DualSense and DualSense Edge. A DualShock 4 has no trigger motors and is left out.
inline bool isDualSense(unsigned short vendor, unsigned short product) noexcept {
    return vendor == 0x054C && (product == 0x0CE6 || product == 0x0DF2);
}

// HID reports of a DualSense have only a few sizes: USB input 64, USB output 48 (Edge 64), Bluetooth 78 or 547.
// Anything else cannot be the pad, so the handle is not even looked at.
inline bool padSized(size_t n) noexcept {
    return n == 48 || n == 63 || n == 64 || n == 78 || n == 547;
}

// Output report (game -> pad): where the common block starts, 0 when it is not one we know.
// USB 0x02 at 1, Bluetooth 0x31 at 3 when its flag says the common block follows.
inline size_t outputBlock(const unsigned char* r, size_t n) noexcept {
    if (!r) return 0;
    if (n >= 48 && r[0] == 0x02) return 1;
    if (n >= 78 && r[0] == 0x31 && (r[2] & 0x10)) return 3;
    return 0;
}

// Input report (pad -> game): L2 and R2, 0-255. USB 0x01 has them at 5 and 6, Bluetooth 0x31 at 6 and 7.
inline bool inputTriggers(const unsigned char* r, size_t n, unsigned& l2, unsigned& r2) noexcept {
    if (!r) return false;
    size_t at = 0;
    if (r[0] == 0x01 && n >= 10) at = 5;
    else if (r[0] == 0x31 && n >= 11) at = 6;
    else return false;
    l2 = r[at];
    r2 = r[at + 1];
    return true;
}

inline std::string hex(const unsigned char* r, size_t n, size_t limit = 80) {
    std::string s;
    char b[4];
    for (size_t i = 0; i < n && i < limit; ++i) {
        std::snprintf(b, sizeof(b), "%02X", r[i]);
        if (i) s += (i % 16 == 0) ? " | " : " ";
        s += b;
    }
    if (n > limit) s += " ...";
    return s;
}

// What the game asks of the triggers in one output report, for the log: the flags and both 11-byte effects.
inline std::string describeOutput(const unsigned char* r, size_t n) {
    const size_t at = outputBlock(r, n);
    if (!at) return "not a DualSense output report";
    char line[160];
    std::snprintf(line, sizeof(line), "flags %02X %02X, motors %3u %3u, R2 effect: ", r[at], r[at + 1], r[at + 2], r[at + 3]);
    std::string s = line;
    s += (r[at] & 0x04) ? hex(r + at + 10, 11) : std::string("(not set)");
    s += ", L2 effect: ";
    s += (r[at] & 0x08) ? hex(r + at + 21, 11) : std::string("(not set)");
    return s;
}

}  // namespace tf

namespace tf {

// A trigger effect in words, for the log. 0x21 is resistance ("feedback"), 0x26 vibration, 0x05 released.
// Ten zones over the pull, 0 at rest and 9 at the end; strength 1..8 per zone.
inline std::string effectWords(const unsigned char* e) {
    if (!e) return "-";
    if (e[0] == 0x05 || e[0] == 0x00) return "released";
    if (e[0] != 0x21 && e[0] != 0x26) return "mode " + hex(e, 11);
    const unsigned zones = e[1] | (e[2] << 8);
    const unsigned strengths = e[3] | (e[4] << 8) | (e[5] << 16) | (static_cast<unsigned>(e[6]) << 24);
    std::string s = e[0] == 0x21 ? "weight" : "vibrate";
    char b[24];
    for (unsigned i = 0; i < 10; ++i)
        if (zones >> i & 1) { std::snprintf(b, sizeof(b), " z%u=%u", i, ((strengths >> (3 * i)) & 7) + 1); s += b; }
    if (e[0] == 0x26) { std::snprintf(b, sizeof(b), " %uHz", e[9]); s += b; }
    return s;
}

}  // namespace tf
