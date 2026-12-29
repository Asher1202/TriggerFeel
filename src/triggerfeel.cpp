// TriggerFeel 0.6: L2 gets heavier and starts earlier the faster the car goes, and the R2 bump gets clearer.
// Only while driving; in every other state the game's own trigger effect goes through untouched
// (feel_policy.h). USB only: a Bluetooth report passes unchanged.
//
// How: larp_runtime.dll's ReadFile/WriteFile/GetOverlappedResult(Ex) import slots. The game's own output
// reports get our trigger effect written in; when the speed changes and the game has nothing to send, a small
// report of our own carries only the trigger part. Settings: %LOCALAPPDATA%\TriggerFeel\TriggerFeel.ini.
// Log: %LOCALAPPDATA%\TriggerFeel\triggerfeel.log.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include "probe_core.h"
#include "game_reader.h"
#include "feel_policy.h"

namespace {

using ReadFn = BOOL(WINAPI*)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
using WriteFn = BOOL(WINAPI*)(HANDLE, LPCVOID, DWORD, LPDWORD, LPOVERLAPPED);
using ResultFn = BOOL(WINAPI*)(HANDLE, LPOVERLAPPED, LPDWORD, BOOL);
using ResultExFn = BOOL(WINAPI*)(HANDLE, LPOVERLAPPED, LPDWORD, DWORD, BOOL);
using AttributesFn = BOOLEAN(WINAPI*)(HANDLE, void*);
ReadFn realRead = nullptr;
WriteFn realWrite = nullptr;
ResultFn realResult = nullptr;
ResultExFn realResultEx = nullptr;
AttributesFn getAttributes = nullptr;

// ---- what the probe knows, shared between the pad thread and the log thread ----
std::atomic<HANDLE> padHandle{nullptr};          // the DualSense, once found
std::atomic<unsigned> pullL2{0}, pullR2{0};      // 0-255, as the pad reports them
std::atomic<float> speedNow{-1.f};               // m/s; -1 when not in a vehicle
// From the log thread, for the hooks: the speeds the feel uses, already in steps (feel_policy.h).
std::atomic<float> brakeMph{-1.f};               // held from the moment the brake is pressed until it is let go
std::atomic<float> gasMph{-1.f};
std::atomic<float> reverseMph{0.f};
std::atomic<bool> reversing{false};
std::atomic<int> roadLevel{0};                   // 0..4 (feel_policy.h RoadSense)
std::atomic<unsigned> reads{0}, writes{0};

struct Event { ULONGLONG at; int trigger; unsigned char effect[11]; float speed; unsigned l2, r2; };
constexpr unsigned EVENTS = 512;
Event events[EVENTS];
unsigned eventHead = 0, eventTail = 0;
unsigned char gameEffect[2][11]{};               // the game's last effect per trigger: 0 R2, 1 L2
bool gameEffectKnown[2]{};
SRWLOCK lock = SRWLOCK_INIT;

// ---- writing ----
// What the pad has on each trigger now, as far as anyone wrote it: 0 R2, 1 L2. Under writeLock.
tf::Effect applied[2];
bool appliedKnown[2]{};
SRWLOCK writeLock = SRWLOCK_INIT;
ULONGLONG nextOwnWrite = 0;
unsigned ownWriteFailures = 0;
std::atomic<unsigned> ownWrites{0}, patchedWrites{0};
std::atomic<DWORD> gameWriteSize{0};
// Settings, swapped as a whole by the log thread; read by the hooks.
tf::Settings settingsSlots[2];
std::atomic<int> settingsIndex{0};
const tf::Settings& settings() noexcept { return settingsSlots[settingsIndex.load()]; }

tf::Effect wanted(int trigger, const tf::Effect& game) noexcept {
    if (speedNow.load() < 0) return game;
    const tf::Settings& s = settings();
    const int road = roadLevel.load();
    if (reversing.load()) {                       // R2 brakes, L2 drives
        if (trigger == 0) return tf::reverseBrakeFeel(game, reverseMph.load(), s);
        return tf::gasWithRoad(game, game, road, pullL2.load(), s, false);
    }
    if (trigger == 0) return tf::gasWithRoad(tf::throttleFeel(game, gasMph.load(), s), game, road, pullR2.load(), s);
    return tf::brakeFeel(game, brakeMph.load(), s);
}

// Pending overlapped reads of the pad, so their bytes can be looked at when they complete.
const OVERLAPPED* pendingOv = nullptr;
unsigned char* pendingBuffer = nullptr;
DWORD pendingSize = 0;

struct HidAttributes { ULONG Size; USHORT VendorID; USHORT ProductID; USHORT VersionNumber; };
struct Known { HANDLE handle; bool pad; ULONGLONG at; };
Known known[16]{};
SRWLOCK knownLock = SRWLOCK_INIT;

bool isPad(HANDLE h, size_t size) noexcept {
    if (!h || h == INVALID_HANDLE_VALUE || !tf::padSized(size)) return false;
    if (h == padHandle.load()) return true;
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&knownLock);
    Known* k = nullptr;
    for (auto& e : known) if (e.handle == h) { k = &e; break; }
    bool result = false;
    if (k && now - k->at < 5000) result = k->pad;
    else {
        if (!k) { k = &known[0]; for (auto& e : known) if (!e.handle || e.at < k->at) k = &e; }
        HidAttributes info{};
        info.Size = sizeof(info);
        result = getAttributes && getAttributes(h, &info) && tf::isDualSense(info.VendorID, info.ProductID);
        *k = Known{h, result, now};
        if (result) padHandle = h;
    }
    ReleaseSRWLockExclusive(&knownLock);
    return result;
}

// Steering: the same report can pass here twice (a read that finishes at once, then GetOverlappedResult on it).
// The stick is only shaped when the report is not the one shaped last time, so it is never shaped twice.
std::atomic<unsigned long long> shapedKey{0};
std::atomic<int> steerIn{128}, steerOut{128};
unsigned long long reportKey(const unsigned char* r, size_t n, const void* where) noexcept {
    unsigned long long h = 1469598103934665603ull ^ reinterpret_cast<uintptr_t>(where);
    for (size_t i = 0; i < n && i < 16; ++i) { h ^= r[i]; h *= 1099511628211ull; }
    return h;
}

void noteInput(unsigned char* r, DWORD n) noexcept {
    unsigned l2 = 0, r2 = 0;
    if (!tf::inputTriggers(r, n, l2, r2)) return;
    pullL2 = l2; pullR2 = r2;
    const size_t lx = r[0] == 0x01 ? 1 : 2;                 // USB 0x01: LX at 1; Bluetooth 0x31: at 2
    const float mphNow = speedNow.load() < 0 ? -1.f : speedNow.load() * 2.23694f;
    if (reportKey(r, n, r) == shapedKey.load()) return;     // shaped already
    const unsigned char in = r[lx];
    const unsigned char out = tf::shapeSteer(in, mphNow, settings());
    if (out != in) {
        r[lx] = out;
        shapedKey = reportKey(r, n, r);
    }
    steerIn = in; steerOut = out;
}

void refresh(HANDLE h) noexcept;

// ---- hooks ----
BOOL WINAPI hookRead(HANDLE h, LPVOID buffer, DWORD size, LPDWORD read, LPOVERLAPPED ov) {
    const BOOL ok = realRead(h, buffer, size, read, ov);
    const DWORD error = GetLastError();
    if (buffer && isPad(h, size)) {
        reads++;
        AcquireSRWLockExclusive(&lock);
        if (ov) { pendingOv = ov; pendingBuffer = static_cast<unsigned char*>(buffer); pendingSize = size; }
        ReleaseSRWLockExclusive(&lock);
        if (ok && read && *read) noteInput(static_cast<unsigned char*>(buffer), *read);
        if (size == 64 && gameWriteSize.load() == 48 && realResult && realResultEx) refresh(h);
    }
    SetLastError(error);
    return ok;
}

void completed(HANDLE h, LPOVERLAPPED ov, DWORD bytes) noexcept {
    if (h != padHandle.load()) return;
    AcquireSRWLockExclusive(&lock);
    if (ov == pendingOv && pendingBuffer && bytes && bytes <= pendingSize) noteInput(pendingBuffer, bytes);
    if (ov == pendingOv) pendingOv = nullptr;
    ReleaseSRWLockExclusive(&lock);
}

BOOL WINAPI hookResult(HANDLE h, LPOVERLAPPED ov, LPDWORD bytes, BOOL wait) {
    const BOOL ok = realResult(h, ov, bytes, wait);
    const DWORD error = GetLastError();
    if (ok && ov && bytes) completed(h, ov, *bytes);
    SetLastError(error);
    return ok;
}

BOOL WINAPI hookResultEx(HANDLE h, LPOVERLAPPED ov, LPDWORD bytes, DWORD ms, BOOL alertable) {
    const BOOL ok = realResultEx(h, ov, bytes, ms, alertable);
    const DWORD error = GetLastError();
    if (ok && ov && bytes) completed(h, ov, *bytes);
    SetLastError(error);
    return ok;
}

// The game writes to the pad: note its trigger effects, then put ours in the same report.
BOOL WINAPI hookWrite(HANDLE h, LPCVOID data, DWORD size, LPDWORD written, LPOVERLAPPED ov) {
    if (!data || !isPad(h, size)) return realWrite(h, data, size, written, ov);
    writes++;
    gameWriteSize = size;
    // The game's buffer lives until its write is over, so the change is made in it, as DriveLab does on beer.
    auto* r = static_cast<unsigned char*>(const_cast<void*>(data));
    const size_t at = tf::outputBlock(r, size);
    tf::Effect gameNow[2];
    bool gameKnown[2]{};
    if (at) {
        AcquireSRWLockExclusive(&lock);
        for (int t = 0; t < 2; ++t) {
            const unsigned char flag = t == 0 ? 0x04 : 0x08;
            const unsigned char* e = r + at + (t == 0 ? 10 : 21);
            if ((r[at] & flag) && !(gameEffectKnown[t] && !std::memcmp(gameEffect[t], e, 11))) {
                std::memcpy(gameEffect[t], e, 11);
                gameEffectKnown[t] = true;
                if (eventHead - eventTail < EVENTS) {
                    Event& ev = events[eventHead++ % EVENTS];
                    ev.at = GetTickCount64(); ev.trigger = t; std::memcpy(ev.effect, e, 11);
                    ev.speed = speedNow.load(); ev.l2 = pullL2.load(); ev.r2 = pullR2.load();
                }
            }
            gameKnown[t] = gameEffectKnown[t];
            std::memcpy(gameNow[t].b, gameEffect[t], 11);
        }
        ReleaseSRWLockExclusive(&lock);
    }
    AcquireSRWLockExclusive(&writeLock);
    bool patched = false;
    if (at == 1) {                                          // USB; Bluetooth would need its checksum redone
        for (int t = 0; t < 2; ++t) {
            if (!gameKnown[t]) continue;
            const unsigned char flag = t == 0 ? 0x04 : 0x08;
            unsigned char* e = r + at + (t == 0 ? 10 : 21);
            const tf::Effect want = wanted(t, gameNow[t]);
            const bool says = (r[at] & flag) != 0;
            // The report sets this trigger: make it ours. It does not: only when the pad has something else.
            if ((says && std::memcmp(e, want.b, 11)) || (!says && (!appliedKnown[t] || applied[t] != want))) {
                std::memcpy(e, want.b, 11);
                r[at] |= flag;
                patched = true;
            }
        }
    }
    const BOOL ok = realWrite(h, data, size, written, ov);
    const DWORD error = GetLastError();
    if (at == 1 && (ok || error == ERROR_IO_PENDING))
        for (int t = 0; t < 2; ++t)
            if (r[at] & (t == 0 ? 0x04 : 0x08)) { std::memcpy(applied[t].b, r + at + (t == 0 ? 10 : 21), 11); appliedKnown[t] = true; }
    if (patched) patchedWrites++;
    ReleaseSRWLockExclusive(&writeLock);
    SetLastError(error);
    return ok;
}

// Between the game's writes: when the speed moved the feel on and the game has said nothing, send a report of
// our own. It claims only the triggers (flags 0x04/0x08), so lights, rumble and haptics are not touched.
void refresh(HANDLE h) noexcept {
    const ULONGLONG now = GetTickCount64();
    if (now < nextOwnWrite || !TryAcquireSRWLockExclusive(&writeLock)) return;
    nextOwnWrite = now + 40;
    tf::Effect gameNow[2];
    bool known[2];
    AcquireSRWLockShared(&lock);
    for (int t = 0; t < 2; ++t) { known[t] = gameEffectKnown[t]; std::memcpy(gameNow[t].b, gameEffect[t], 11); }
    ReleaseSRWLockShared(&lock);
    unsigned char report[48]{};
    report[0] = 0x02;
    tf::Effect want[2];
    for (int t = 0; t < 2; ++t) {
        if (!known[t]) continue;
        want[t] = wanted(t, gameNow[t]);
        if (appliedKnown[t] && applied[t] == want[t]) continue;
        report[1] |= t == 0 ? 0x04 : 0x08;
        std::memcpy(report + 1 + (t == 0 ? 10 : 21), want[t].b, 11);
    }
    if (report[1]) {
        OVERLAPPED ov{};
        ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        bool sent = false;
        if (ov.hEvent) {
            DWORD n = 0;
            sent = realWrite(h, report, sizeof(report), nullptr, &ov) || GetLastError() == ERROR_IO_PENDING;
            if (sent && !realResultEx(h, &ov, &n, 50, FALSE)) {
                CancelIoEx(h, &ov);                         // the report is on this stack: the write must be over
                sent = realResult(h, &ov, &n, TRUE) != FALSE;
            }
            CloseHandle(ov.hEvent);
        }
        if (sent) {
            for (int t = 0; t < 2; ++t)
                if (report[1] & (t == 0 ? 0x04 : 0x08)) { applied[t] = want[t]; appliedKnown[t] = true; }
            ownWrites++;
            ownWriteFailures = 0;
        } else {
            ownWriteFailures = std::min(ownWriteFailures + 1, 6u);
            nextOwnWrite = now + (250ull << ownWriteFailures);   // a pad that will not take it is not hammered
        }
    }
    ReleaseSRWLockExclusive(&writeLock);
}

// ---- import table ----
void** importSlot(HMODULE image, const char* function, const char* const* libraries) noexcept {
    __try {
        auto base = reinterpret_cast<unsigned char*>(image);
        auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
        auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return nullptr;
        const auto dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (!dir.VirtualAddress) return nullptr;
        for (auto e = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); e->Name; ++e) {
            const char* name = reinterpret_cast<const char*>(base + e->Name);
            bool wanted = false;
            for (auto l = libraries; *l && !wanted; ++l) wanted = _strnicmp(name, *l, std::strlen(*l)) == 0;
            if (!wanted || !e->OriginalFirstThunk) continue;
            auto names = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + e->OriginalFirstThunk);
            auto slots = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + e->FirstThunk);
            for (size_t j = 0; names[j].u1.AddressOfData; ++j) {
                if (IMAGE_SNAP_BY_ORDINAL64(names[j].u1.Ordinal)) continue;
                auto byName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names[j].u1.AddressOfData);
                if (!std::strcmp(reinterpret_cast<const char*>(byName->Name), function))
                    return reinterpret_cast<void**>(&slots[j].u1.Function);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return nullptr;
}

template <class Fn> bool patch(void** slot, Fn hook, Fn& realOut) noexcept {
    if (!slot) return false;
    DWORD old = 0, ignored = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    realOut = reinterpret_cast<Fn>(*slot);
    InterlockedExchangePointer(slot, reinterpret_cast<void*>(hook));
    VirtualProtect(slot, sizeof(void*), old, &ignored);
    return true;
}

// ---- reading the game ----
bool readGame(uintptr_t address, void* out, size_t size) noexcept {
    if (address < 0x10000 || address > 0x7FFFFFFEFFFFull) return false;
    __try { std::memcpy(out, reinterpret_cast<const void*>(address), size); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool headerAt(HMODULE m) noexcept {
    unsigned char head[4096];
    return readGame(reinterpret_cast<uintptr_t>(m), head, sizeof(head)) && tf::isGameHeader(head, sizeof(head));
}

HMODULE findGame() noexcept {
    if (headerAt(GetModuleHandleW(nullptr))) return GetModuleHandleW(nullptr);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snap == INVALID_HANDLE_VALUE) return nullptr;
    MODULEENTRY32W e{};
    e.dwSize = sizeof(e);
    HMODULE found = nullptr;
    for (BOOL more = Module32FirstW(snap, &e); more && !found; more = Module32NextW(snap, &e))
        if (e.modBaseSize >= tf::GameSize && headerAt(e.hModule)) found = e.hModule;
    CloseHandle(snap);
    return found;
}

// ---- log ----
wchar_t logPath[MAX_PATH]{};
void log(const std::string& text) noexcept {
    if (!*logPath) return;
    HANDLE f = CreateFileW(logPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(f, &size) && size.QuadPart > 8 * 1024 * 1024) { CloseHandle(f); return; }
    SYSTEMTIME t{};
    GetLocalTime(&t);
    char stamp[32];
    std::snprintf(stamp, sizeof(stamp), "%02u:%02u:%02u.%03u ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    const std::string line = stamp + text + "\r\n";
    DWORD written = 0;
    WriteFile(f, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    CloseHandle(f);
}

std::string mph(float mps) {
    char b[24];
    if (mps < 0) return "not driving";
    std::snprintf(b, sizeof(b), "%5.1f mph", mps * 2.23694f);
    return b;
}

wchar_t iniPath[MAX_PATH]{};
const char* const DefaultIni =
    "; TriggerFeel 0.6 - read again every 2 seconds while the game runs\r\n"
    "[TriggerFeel]\r\n"
    "enabled=1       ; 0 = the game's own trigger feel only\r\n"
    "l2_max=7        ; 1-8: L2 strength at full speed\r\n"
    "brake_bite=1    ; 0-3: extra while braking hard\r\n"
    "r2_low=3        ; 0-8: R2 bump standing / slow (the game uses 1)\r\n"
    "r2_high=6       ; 0-8: R2 bump at full speed; r2_low=0 and r2_high=0 = the game's own bump\r\n"
    "low_mph=10      ; below this L2 stays at its lightest\r\n"
    "full_mph=90     ; from this speed on everything is at full\r\n"
    "reverse=1       ; 1: reversing, R2 (the brake then) gets the weight\r\n"
    "reverse_full_mph=25\r\n"
    "road=3          ; 0-5: road texture on the gas trigger (R2; L2 when reversing). 0 = off\r\n"
    "road_min_pull=128 ; 0-255: only when the gas trigger is pulled at least this far (255 = fully)\r\n"
    "road_hz=40      ; vibration frequency of the road texture\r\n"
    "road_quiet=3    ; 1-20: higher = only rougher roads vibrate (smooth road jolt is in the log's ROAD lines)\r\n"
    "steer=1         ; 0 = the stick goes to the game untouched\r\n"
    "steer_curve=115 ; 100 = linear; 115-150 = calmer around the centre, full lock unchanged\r\n"
    "steer_high=85   ; % of full lock left at steer_full_mph (100 = same at every speed)\r\n"
    "steer_low_mph=30\r\n"
    "steer_full_mph=100\r\n"
    "steer_anti_dz=0 ; 0-30 %: start past the game's own deadzone (only if small moves do nothing)\r\n";

void loadSettings(bool announce) {
    if (!*iniPath) return;
    if (GetFileAttributesW(iniPath) == INVALID_FILE_ATTRIBUTES) {
        HANDLE f = CreateFileW(iniPath, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f != INVALID_HANDLE_VALUE) { DWORD n = 0; WriteFile(f, DefaultIni, static_cast<DWORD>(std::strlen(DefaultIni)), &n, nullptr); CloseHandle(f); }
    }
    const auto get = [](const wchar_t* key, int fallback, int low, int high) {
        return std::clamp(static_cast<int>(GetPrivateProfileIntW(L"TriggerFeel", key, fallback, iniPath)), low, high);
    };
    tf::Settings s;
    s.enabled = get(L"enabled", 1, 0, 1) != 0;
    s.l2Max = get(L"l2_max", 7, 1, 8);
    s.brakeBite = get(L"brake_bite", 1, 0, 3);
    s.r2Low = get(L"r2_low", 3, 0, 8);
    s.r2High = get(L"r2_high", 6, 0, 8);
    s.lowMph = static_cast<float>(get(L"low_mph", 10, 0, 150));
    s.fullMph = static_cast<float>(std::max(get(L"full_mph", 90, 20, 250), static_cast<int>(s.lowMph) + 10));
    s.reverse = get(L"reverse", 1, 0, 1) != 0;
    s.reverseFullMph = static_cast<float>(get(L"reverse_full_mph", 25, 5, 80));
    s.road = get(L"road", 3, 0, 5);
    s.roadMinPull = get(L"road_min_pull", 128, 0, 255);
    s.roadHz = get(L"road_hz", 40, 5, 200);
    s.roadQuiet = get(L"road_quiet", 3, 1, 20);
    s.steer = get(L"steer", 1, 0, 1) != 0;
    s.steerCurve = get(L"steer_curve", 115, 50, 300) / 100.f;
    s.steerHigh = get(L"steer_high", 85, 30, 100);
    s.steerLowMph = static_cast<float>(get(L"steer_low_mph", 30, 0, 150));
    s.steerFullMph = static_cast<float>(get(L"steer_full_mph", 100, 10, 200));
    s.steerAntiDz = get(L"steer_anti_dz", 0, 0, 30);
    const int next = 1 - settingsIndex.load();
    const tf::Settings& now = settings();
    const bool changed = now.enabled != s.enabled || now.l2Max != s.l2Max || now.brakeBite != s.brakeBite ||
                         now.r2Low != s.r2Low || now.r2High != s.r2High || now.lowMph != s.lowMph || now.fullMph != s.fullMph ||
                         now.reverse != s.reverse || now.reverseFullMph != s.reverseFullMph ||
                         now.road != s.road || now.roadMinPull != s.roadMinPull || now.roadHz != s.roadHz || now.roadQuiet != s.roadQuiet ||
                         now.steer != s.steer || now.steerCurve != s.steerCurve || now.steerHigh != s.steerHigh ||
                         now.steerLowMph != s.steerLowMph || now.steerFullMph != s.steerFullMph || now.steerAntiDz != s.steerAntiDz;
    settingsSlots[next] = s;
    settingsIndex = next;
    if (announce || changed) {
        char line[420];
        std::snprintf(line, sizeof(line), "settings: enabled %d, l2_max %d, brake_bite %d, r2 %d..%d, %.0f..%.0f mph, reverse %d (full at %.0f mph), road %d (pull >= %d, %d Hz, quiet %d), steer %d (curve %.2f, %d%% at %.0f mph, from %.0f, anti-dz %d)",
                      s.enabled, s.l2Max, s.brakeBite, s.r2Low, s.r2High, s.lowMph, s.fullMph, s.reverse, s.reverseFullMph,
                      s.road, s.roadMinPull, s.roadHz, s.roadQuiet,
                      s.steer, s.steerCurve, s.steerHigh, s.steerFullMph, s.steerLowMph, s.steerAntiDz);
        log(line);
    }
}

bool isGame() noexcept {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    const wchar_t* name = wcsrchr(path, L'\\');
    return _wcsicmp(name ? name + 1 : path, L"larp.exe") == 0;
}

DWORD WINAPI run(void*) {
    HMODULE pinned = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                       reinterpret_cast<LPCWSTR>(&run), &pinned);
    wchar_t folder[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", folder, MAX_PATH)) {
        wcscat_s(folder, L"\\TriggerFeel");
        CreateDirectoryW(folder, nullptr);
        swprintf_s(logPath, L"%s\\triggerfeel.log", folder);
        wchar_t previous[MAX_PATH];
        swprintf_s(previous, L"%s\\triggerfeel.log.prev", folder);
        swprintf_s(iniPath, L"%s\\TriggerFeel.ini", folder);
        MoveFileExW(logPath, previous, MOVEFILE_REPLACE_EXISTING);
    }
    log("TriggerFeel 0.6. Game pid " + std::to_string(GetCurrentProcessId()));
    loadSettings(true);

    // The pad side: larp_runtime.dll only.
    HMODULE runtime = nullptr;
    while (!(runtime = GetModuleHandleW(L"larp_runtime.dll"))) Sleep(200);
    static const char* const file[] = {"KERNEL32", "api-ms-win-core-file", "KERNELBASE", nullptr};
    static const char* const io[] = {"KERNEL32", "api-ms-win-core-io", "api-ms-win-core-file", "KERNELBASE", nullptr};
    while (!getAttributes) {
        if (HMODULE hid = GetModuleHandleW(L"hid.dll")) getAttributes = reinterpret_cast<AttributesFn>(GetProcAddress(hid, "HidD_GetAttributes"));
        if (!getAttributes) Sleep(200);
    }
    const bool r = patch(importSlot(runtime, "ReadFile", file), &hookRead, realRead);
    const bool w = patch(importSlot(runtime, "WriteFile", file), &hookWrite, realWrite);
    const bool g = patch(importSlot(runtime, "GetOverlappedResult", io), &hookResult, realResult);
    const bool gx = patch(importSlot(runtime, "GetOverlappedResultEx", io), &hookResultEx, realResultEx);
    char line[480];
    std::snprintf(line, sizeof(line), "larp_runtime.dll hooked: ReadFile %d, WriteFile %d, GetOverlappedResult %d, GetOverlappedResultEx %d", r, w, g, gx);
    log(line);

    // The game side.
    HMODULE game = nullptr;
    for (int i = 0; i < 600 && !(game = findGame()); ++i) Sleep(500);
    tf::GameReader reader(reinterpret_cast<uintptr_t>(game), &readGame);
    if (!game) log("game program not found: no speeds in this log");
    else log(reader.start() ? "game build recognised: speeds are read" : "game build NOT recognised: no speeds in this log");

    ULONGLONG nextPlayerScan = 0, nextLine = 0, nextSettings = 0;
    tf::SpeedStep brakeStep, gasStep, reverseStep;
    tf::RoadSense roadSense;
    ULONGLONG lastSample = 0;
    int loggedRoad = 0;
    tf::Effect logged[2];
    bool loggedKnown[2]{};
    std::string lastReason;
    for (;;) {
        const ULONGLONG now = GetTickCount64();
        if (reader.ready()) {
            const bool scan = now >= nextPlayerScan;
            if (scan) nextPlayerScan = now + 2000;
            const tf::VehicleState v = reader.vehicle(scan);
            const bool driving = v.inVehicle && !v.paused;
            speedNow = driving ? v.speed : -1.f;
            const float mphNow = driving ? v.speed * 2.23694f : 0.f;
            // Reversing: moving backwards along the car's nose. A little margin so a stop does not flip it.
            const bool back = driving && v.forward < -0.9f;
            if (back != reversing.load()) {
                reversing = back;
                log(back ? "reversing: R2 is the brake now" : "driving forwards");
            }
            const unsigned brakePull = back ? pullR2.load() : pullL2.load();
            if (brakePull < 40) brakeMph = driving ? brakeStep.update(mphNow) : -1.f;   // held while braking
            gasMph = driving ? gasStep.update(mphNow) : -1.f;
            const float dt = lastSample ? (now - lastSample) / 1000.f : 0.f;
            lastSample = now;
            roadSense.quiet = static_cast<float>(settings().roadQuiet);
            roadSense.rough = roadSense.quiet + 12.f;
            const int road = driving ? roadSense.update(v.vertical, v.speed, dt, now) : (roadSense.reset(), 0);
            roadLevel = road;
            if (road != loggedRoad) {
                std::snprintf(line, sizeof(line), "ROAD level %d (jolt %.1f m/s2) at %s", road, roadSense.jitter(), mph(v.speed).c_str());
                log(line);
                loggedRoad = road;
            }
            if (!back) reverseMph = reverseStep.update(0);
            else if (brakePull < 40) reverseMph = reverseStep.update(-v.forward * 2.23694f);   // held while braking
            if (lastReason != v.reason) { lastReason = v.reason; log(std::string("vehicle: ") + v.reason); }
        }
        // Every change of the game's trigger effects, with the speed at that moment.
        Event batch[64];
        unsigned count = 0;
        AcquireSRWLockExclusive(&lock);
        while (eventTail != eventHead && count < 64) batch[count++] = events[eventTail++ % EVENTS];
        unsigned char current[2][11];
        std::memcpy(current, gameEffect, sizeof(current));
        ReleaseSRWLockExclusive(&lock);
        for (unsigned i = 0; i < count; ++i) {
            const Event& e = batch[i];
            std::snprintf(line, sizeof(line), "GAME %s -> %-34s at %s, pull L2 %3u R2 %3u",
                          e.trigger ? "L2" : "R2", tf::effectWords(e.effect).c_str(), mph(e.speed).c_str(), e.l2, e.r2);
            log(line);
        }
        // What the pad really has, when it changed: the game's effect or ours.
        tf::Effect now2[2];
        bool known2[2];
        AcquireSRWLockShared(&writeLock);
        for (int t = 0; t < 2; ++t) { now2[t] = applied[t]; known2[t] = appliedKnown[t]; }
        ReleaseSRWLockShared(&writeLock);
        for (int t = 0; t < 2; ++t)
            if (known2[t] && (!loggedKnown[t] || logged[t] != now2[t])) {
                logged[t] = now2[t]; loggedKnown[t] = true;
                std::snprintf(line, sizeof(line), "PAD  %s =  %-34s at %s", t ? "L2" : "R2",
                              tf::effectWords(now2[t].b).c_str(), mph(speedNow.load()).c_str());
                log(line);
            }
        if (now >= nextSettings) { nextSettings = now + 2000; loadSettings(false); }
        // Once a second, what is going on.
        if (now >= nextLine) {
            nextLine = now + 1000;
            const float s = speedNow.load();
            if (s >= 0 || pullL2.load() || pullR2.load()) {
                std::snprintf(line, sizeof(line), "     %s%s brake@%3.0f  pull L2 %3u R2 %3u  steer %3d->%3d   game R2: %s | L2: %s   (game writes %u, patched %u, own %u)",
                              mph(s).c_str(), reversing.load() ? " REV" : "    ", brakeMph.load(), pullL2.load(), pullR2.load(),
                              steerIn.load() - 128, steerOut.load() - 128,
                              gameEffectKnown[0] ? tf::effectWords(current[0]).c_str() : "-",
                              gameEffectKnown[1] ? tf::effectWords(current[1]).c_str() : "-", writes.load(), patchedWrites.load(), ownWrites.load());
                log(line);
            }
        }
        Sleep(10);                                  // 100 Hz: the road texture needs the bumps, not an average
    }
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH && isGame())
        if (HANDLE thread = CreateThread(nullptr, 0, run, nullptr, 0, nullptr)) CloseHandle(thread);
    return TRUE;
}
