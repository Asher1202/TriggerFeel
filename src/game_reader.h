// Read-only: the player's vehicle and its speed, inside the game's own process.
// Ported from DriveLab's gauge_telemetry.py (VehicleReader.current_vehicle, MIT). Same game build, same
// addresses, same checks: on a build it does not know, every signature check fails and it reads nothing.
// The memory access is a function, so the offline test can stand in a fake game.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>

namespace tf {

using ReadMemory = std::function<bool(uintptr_t address, void* out, size_t size)>;

constexpr uint32_t GameStamp = 0x6AF783D4, GameSize = 0x0B06D000;

// The first 4096 bytes of a module: is it the game build these addresses belong to?
inline bool isGameHeader(const unsigned char* head, size_t n) noexcept {
    if (n < 64 || head[0] != 'M' || head[1] != 'Z') return false;
    int32_t at = 0;
    std::memcpy(&at, head + 60, 4);
    if (at < 0 || static_cast<size_t>(at) + 264 > n || std::memcmp(head + at, "PE\0\0", 4)) return false;
    uint32_t stamp = 0, size = 0;
    std::memcpy(&stamp, head + at + 8, 4);
    std::memcpy(&size, head + at + 80, 4);
    return stamp == GameStamp && size >= GameSize;
}

struct VehicleState {
    bool inVehicle = false;
    bool paused = false;
    float speed = 0;            // m/s, any direction
    float forward = 0;          // m/s along the car's nose, negative in reverse
    float vertical = 0;         // m/s up (world z), for the road texture
    uint32_t vehicleHandle = 0;
    const char* reason = "not checked";
};

class GameReader {
public:
    GameReader(uintptr_t base, ReadMemory read) : base_(base), read_(std::move(read)) {}

    // Signatures first: false means this is not the build, and nothing else is ever read.
    bool start() {
        static const struct { uint32_t rva; const char* hex; } sigs[] = {
            {0x50BB780, "b811050000488d15243cb005"},
            {0x4E238F0, "81e1ffff010081f9ffff01007410"},
            {0x4F7B6A0, "803dd1ab4c02000f95c0c3"},
        };
        for (const auto& s : sigs) if (!matches(base_ + s.rva, s.hex)) return ready_ = false;
        descriptors_ = rip(0x50BB785, 7, 3);
        flagsGlobal_ = rip(0x4E238FE, 7, 3);
        pauseFlag_ = rip(0x4F7B6A0, 7, 2);
        return ready_ = descriptors_ && flagsGlobal_ && pauseFlag_;
    }
    bool ready() const { return ready_; }

    VehicleState vehicle(bool lookForPlayer) {
        VehicleState v;
        if (!ready_) { v.reason = "game build not recognised"; return v; }
        uint8_t paused = 0;
        if (u8(pauseFlag_, paused)) v.paused = paused != 0;
        if (lookForPlayer || !ped_) {                 // the scan over every pedestrian is the costly part
            ped_ = 0;
            if (!player(pedEntity_, ped_)) { v.reason = "player not found"; return v; }
        }
        uintptr_t attachment = 0, interaction = 0; uint64_t aStride = 0, iStride = 0;
        uint64_t aType = 0, aOwner = 0;
        if (!slot(ped_, 7, attachment, aStride) || !slot(ped_, 20, interaction, iStride) || aStride != 0x160 ||
            iStride < 0x84 || !u64(attachment, aType) || aType != base_ + 0x65A7060 ||
            !u64(attachment + 8, aOwner) || (aOwner & ~uint64_t(15)) != pedEntity_) {
            ped_ = 0; v.reason = "seat records not recognised"; return v;
        }
        uint32_t candidate = 0;
        if (!u32(interaction + 0x80, candidate) || (candidate & 0x3E0000) != 0x40000) { v.reason = "on foot"; return v; }
        uintptr_t car = 0, record = 0; uint32_t actual = 0; uint64_t rStride = 0;
        if (!entity(candidate, car, actual, record, rStride) || actual != candidate) { v.reason = "vehicle handle stale"; return v; }
        uint64_t parent = 0, rType = 0;
        if (!u64(attachment + 0x10, parent) || parent != car) { v.reason = "not attached to that vehicle"; return v; }
        if (rStride != 0x5E0 || !u64(record, rType) || (rType - base_ != 0x65431D0 && rType - base_ != 0x6545240)) {
            v.reason = "vehicle layout not recognised"; return v;
        }
        float vel[3]{}, m[12]{};
        if (!read_(record + 0x80, vel, sizeof(vel))) { v.reason = "read error"; return v; }
        for (float f : vel) if (!std::isfinite(f) || std::fabs(f) >= 600) { v.reason = "velocity out of range"; return v; }
        v.speed = std::sqrt(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
        v.vertical = vel[2];
        if (read_(car + 0x40, m, sizeof(m))) {
            const float f = vel[0] * m[4] + vel[1] * m[5] + vel[2] * m[6];
            v.forward = std::isfinite(f) ? f : 0.f;
        }
        v.inVehicle = true;
        v.vehicleHandle = candidate;
        v.reason = "ok";
        return v;
    }

private:
    bool u8(uintptr_t a, uint8_t& o) { return read_(a, &o, 1); }
    bool u16(uintptr_t a, uint16_t& o) { return read_(a, &o, 2); }
    bool u32(uintptr_t a, uint32_t& o) { return read_(a, &o, 4); }
    bool u64(uintptr_t a, uint64_t& o) { return read_(a, &o, 8); }

    bool matches(uintptr_t a, const char* hex) {
        const size_t n = std::strlen(hex) / 2;
        unsigned char got[32]{};
        if (n > sizeof(got) || !read_(a, got, n)) return false;
        for (size_t i = 0; i < n; ++i) {
            const auto nibble = [](char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; };
            if (got[i] != ((nibble(hex[2 * i]) << 4) | nibble(hex[2 * i + 1]))) return false;
        }
        return true;
    }
    uintptr_t rip(uint32_t rva, int length, int offset) {
        int32_t d = 0;
        if (!read_(base_ + rva + offset, &d, 4)) return 0;
        return base_ + rva + length + d;
    }
    bool descriptor(uint32_t h, uintptr_t& address, uint32_t& width) {
        address = descriptors_ + ((h >> 17) & 31) * 0x238;
        uint32_t capacity = 0;
        if (!u32(address + 0x10, capacity) || !u32(address + 0x14, width)) return false;
        return capacity && capacity <= 0x20000 && width && width <= 256 && (h & 0x1FFFF) < capacity;
    }
    bool slot(uint32_t h, uint32_t s, uintptr_t& out, uint64_t& stride) {
        uintptr_t d = 0; uint32_t width = 0;
        if (!descriptor(h, d, width) || s >= width) return false;
        uint64_t mapping = 0, arrays = 0, array = 0; uint16_t index = 0;
        if (!u64(d + 0x20, mapping) || !u16(mapping + ((uint64_t(h & 0x1FFFF) * width + s) * 2), index) || index == 65535) return false;
        if (!u64(d + 0x30, arrays) || !u64(arrays + s * 16, array) || !u64(arrays + s * 16 + 8, stride)) return false;
        if (!array || !stride || stride > 0x100000) return false;
        out = array + index * stride;
        return true;
    }
    bool entity(uint32_t h, uintptr_t& ent, uint32_t& actual, uintptr_t& record, uint64_t& stride) {
        uintptr_t d = 0; uint32_t width = 0; uint8_t s = 0;
        if (!descriptor(h, d, width) || !u8(d + 0x66, s) || s == 255 || !slot(h, s, record, stride)) return false;
        uint64_t e = 0;
        if (!u64(record + 8, e) || !(e & ~uint64_t(15))) return false;
        ent = e & ~uint64_t(15);
        uint8_t type = 0;
        if (!u8(ent + 0x30, type) || !u32(ent + 0x9C, actual)) return false;
        return type == ((h >> 17) & 31) && (actual & 0x1FFFF) == (h & 0x1FFFF);
    }
    bool player(uintptr_t& ent, uint32_t& handle) {
        const uintptr_t d = descriptors_ + 3 * 0x238;
        uint32_t capacity = 0; uint64_t flags = 0;
        if (!u32(d + 0x10, capacity) || !capacity || capacity > 4096 || !u64(flagsGlobal_, flags)) return false;
        static unsigned char f[4096];
        if (!read_(flags, f, capacity)) return false;
        int found = 0;
        for (uint32_t i = 0; i < capacity; ++i) {
            if (!(f[i] & 2)) continue;
            uintptr_t e = 0, r = 0; uint32_t a = 0; uint64_t st = 0;
            if (entity(0x60000 | i, e, a, r, st)) { ent = e; handle = a; ++found; }
        }
        return found == 1;
    }

    uintptr_t base_ = 0, descriptors_ = 0, flagsGlobal_ = 0, pauseFlag_ = 0, pedEntity_ = 0;
    uint32_t ped_ = 0;
    bool ready_ = false;
    ReadMemory read_;
};

}  // namespace tf
