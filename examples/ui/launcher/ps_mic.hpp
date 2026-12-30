#pragma once
// The PlayStation DualSense and DualSense Edge mic (mute) button as a push-to-talk button, read straight from HID.
// The same file is in SixM (client/voice/ps_mic.hpp) and in the SixM launcher (examples/ui/launcher/ps_mic.hpp, which
// reads it while the Controls page waits for a button): change both.
//
// Why HID: XInput has no mic button, and neither has the Xbox pad Steam Input or DS4Windows shows for a PlayStation pad.
// Windows passes it only in the pad's own HID input report. The approach is the SixM Menu's own pad reader (Kerosene
// src/pads.cpp): SetupDi/HidD enumeration, the gamepad collection only, overlapped reads on a thread of its own.
//
// Read only, on purpose:
//   * Opened GENERIC_READ, shared for reading and writing. Windows hands every open handle its own copy of each input
//     report, so the game's layer, Steam, the SixM Menu, the launcher and this client all read the same pad at once.
//   * Nothing is ever sent to the pad: no output report (the mute light, rumble and light bar stay with whoever drives
//     them; pressing the button never toggles anything here) and no feature report. Asking a Bluetooth pad for feature
//     report 0x05 would switch it to full reports, but that changes the pad's mode for every program, so it is not
//     done: a Bluetooth pad nothing has switched yet sends only the simple report, which has no mic bit
//     (Status::simple says so). Steam, SDL and the game layers switch it as soon as they read it.
//   * Hidden (HidHide) or held exclusively (DS4Windows' exclusive mode): it can't be opened and is tried again at each
//     look (Status::blocked). While this reader has a pad open, a remapper started later can't take it exclusively.
//
// Reports (as Linux's hid-playstation and SDL's HIDAPI PS5 driver read them): the third buttons byte, bit 0x04.
//   * USB, report 0x01 (input reports 64 bytes): byte 10.
//   * Bluetooth, report 0x31 (78 bytes): byte 11 (one header byte more).
//   * Bluetooth, report 0x01 (the simple one, padded to 78 bytes by Windows): no mic bit.
// The PS button (0x01) and the touchpad click (0x02) are never read; neither is anything of a DualShock 4. The Edge has
// the same layout; its Fn and back buttons are other bits of the same byte, ignored. The Bluetooth CRC is not checked:
// a damaged report could at worst hold the button for one report (4 ms), and the next one corrects it.
//
// Failure handling: several pads count as one button (any held talks); a pad unplugged or out of range is closed with
// its state, so it can't leave the button held; a pad that stops sending full reports counts as released after
// staleMs; and held() is only true while the reader thread keeps confirming it (heldGraceMs), so a stalled thread
// can't hold push-to-talk either. With no pad the thread only looks for one every scanMs; with the reader off there is
// no thread at all.
//
// Lifetime (0.2.43 review fix): each pad's OVERLAPPED and buffer belong to the kernel while its read is in flight, so a
// pad never moves: the reader keeps them behind std::unique_ptr (Pads), and a pad is only destroyed after close() has
// cancelled its read and waited for the cancel to finish (a vector of pads moved them on every new pad or removal: the
// read then completed into freed memory, and the moved copy waited forever for a read it would never see end).
#include <cstddef>
#include <cstdint>

#ifdef _WIN32
#include <windows.h>
extern "C" {
#include <hidsdi.h>  // some SDKs' hidsdi.h has no extern "C" of its own; wrapping it is harmless where it does
}
#include <setupapi.h>
#ifdef _MSC_VER
#pragma comment(lib, "hid.lib")
#pragma comment(lib, "setupapi.lib")
#endif
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#endif

namespace sixm::ps_mic {

inline constexpr std::uint16_t sonyVendor = 0x054C;
inline constexpr std::uint16_t dualSensePid = 0x0CE6, dualSenseEdgePid = 0x0DF2;
inline constexpr std::uint8_t micBit = 0x04;
inline constexpr std::size_t usbReportBytes = 64;

inline constexpr bool isDualSense(std::uint16_t vid, std::uint16_t pid) {
    return vid == sonyVendor && (pid == dualSensePid || pid == dualSenseEdgePid);
}

enum class Report : std::uint8_t {
    other,     ///< not a report with the buttons (or too short): changes nothing
    simple,    ///< Bluetooth simple report: the pad is there but sends no mic bit
    released,  ///< full report, mic button up
    held,      ///< full report, mic button down
};

/// One input report as ReadFile gave it (`bytes` long, report id first). `reportBytes`: the collection's input report
/// length (HIDP_CAPS InputReportByteLength): 64 on USB, 78 over Bluetooth.
inline Report parse(const std::uint8_t *b, std::size_t bytes, std::size_t reportBytes) {
    if (!b || bytes < 1) return Report::other;
    if (b[0] == 0x01) {
        if (reportBytes != usbReportBytes) return bytes >= 10 ? Report::simple : Report::other;  // Bluetooth simple report
        if (bytes < 11) return Report::other;
        return (b[10] & micBit) ? Report::held : Report::released;
    }
    if (b[0] == 0x31) {
        if (bytes < 12) return Report::other;
        return (b[11] & micBit) ? Report::held : Report::released;
    }
    return Report::other;
}

/// What the reader sees now (for logs and the launcher's hint).
struct Status {
    int pads{};      ///< DualSense pads open
    int blocked{};   ///< DualSense pads present but not readable (hidden or held exclusively)
    bool simple{};   ///< a Bluetooth pad sends only the simple report (no mic bit) for now
};

#ifdef _WIN32
class Reader {
  public:
    static constexpr std::uint64_t scanMs = 2000;      ///< how often it looks for pads plugged in
    static constexpr std::uint64_t staleMs = 1000;     ///< a pad sends full reports every 4 ms; silence this long: released
    static constexpr std::uint64_t heldGraceMs = 250;  ///< held() trusts the thread's word this long

    Reader() = default;
    Reader(const Reader &) = delete;
    Reader &operator=(const Reader &) = delete;
    ~Reader() { stop(); }

    /// Starts reading (no-op while it reads). leaseMs 0: until stop(); else the thread ends by itself leaseMs after the
    /// last start() (the launcher renews it while its Controls page waits for a button).
    void start(std::uint64_t leaseMs = 0) {
        std::lock_guard<std::mutex> lock(mutex_);
        deadline_ = leaseMs ? GetTickCount64() + leaseMs : 0;
        if (running_) return;
        if (thread_.joinable()) thread_.join();
        if (!wake_) wake_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!wake_) return;
        ResetEvent(wake_);
        stop_ = false;
        running_ = true;
        thread_ = std::thread([this] { body(); });
    }
    void stop() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
            if (wake_) SetEvent(wake_);
        }
        if (thread_.joinable()) thread_.join();
        std::lock_guard<std::mutex> lock(mutex_);
        if (wake_) CloseHandle(wake_);
        wake_ = nullptr;
    }
    bool running() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return running_;
    }
    /// Whether the mic button is held on any DualSense now.
    bool held() const { return GetTickCount64() < heldUntil_.load(); }
    /// Presses seen since the reader was made (a quick tap between two polls still counts).
    std::uint32_t presses() const { return presses_.load(); }
    Status status() const { return Status{pads_.load(), blocked_.load(), simple_.load()}; }

    /// One open pad. Never copied or moved: its OVERLAPPED and buffer are the kernel's while a read is pending.
    struct Pad {
        Pad() = default;
        Pad(const Pad &) = delete;
        Pad &operator=(const Pad &) = delete;
        ~Pad() { close(*this); }  // cancels and waits for a read in flight before the memory goes
        std::wstring path;
        HANDLE handle = INVALID_HANDLE_VALUE;
        HANDLE event = nullptr;
        OVERLAPPED ov{};
        std::vector<std::uint8_t> buf;
        std::size_t reportBytes = 0;
        bool pending = false, held = false, simple = false;
        std::uint64_t lastFull = 0;
    };
    /// The pads, each at a fixed address for its whole life (tests/voice_relay_tests.cpp "voice-ps-mic").
    using Pads = std::vector<std::unique_ptr<Pad>>;
    /// Drops the pads that were closed (their reads already cancelled and finished).
    static void prune(Pads &pads) {
        pads.erase(std::remove_if(pads.begin(), pads.end(), [](const std::unique_ptr<Pad> &p) { return !p || p->handle == INVALID_HANDLE_VALUE; }),
                   pads.end());
    }
    /// Cancels a pending read and waits until the kernel is done with the pad's OVERLAPPED and buffer, then closes it.
    static void close(Pad &p) {
        if (p.handle != INVALID_HANDLE_VALUE) {
            if (p.pending) {
                CancelIoEx(p.handle, &p.ov);
                DWORD got = 0;
                GetOverlappedResult(p.handle, &p.ov, &got, TRUE);  // the buffer stays ours until the cancelled read ends
            }
            CloseHandle(p.handle);
        }
        if (p.event) CloseHandle(p.event);
        p.handle = INVALID_HANDLE_VALUE;
        p.event = nullptr;
        p.pending = false;
        p.held = false;
    }

  private:
    // Opens DualSense pads not open yet. Devices found not to be one are remembered and never opened again (a device
    // keeps its path while plugged in). Returns the number present that could not be opened.
    int scan(Pads &pads) {
        GUID hid;
        HidD_GetHidGuid(&hid);
        HDEVINFO set = SetupDiGetClassDevsW(&hid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if (set == INVALID_HANDLE_VALUE) return 0;
        int blocked = 0;
        SP_DEVICE_INTERFACE_DATA ifd{};
        ifd.cbSize = sizeof(ifd);
        for (DWORD i = 0; i < 1024 && SetupDiEnumDeviceInterfaces(set, nullptr, &hid, i, &ifd); ++i) {
            DWORD need = 0;
            SetupDiGetDeviceInterfaceDetailW(set, &ifd, nullptr, 0, &need, nullptr);
            if (!need || need > 4096) continue;
            std::vector<std::uint8_t> mem(need);
            auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(mem.data());
            detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
            if (!SetupDiGetDeviceInterfaceDetailW(set, &ifd, detail, need, nullptr, nullptr)) continue;
            const std::wstring path = detail->DevicePath;
            if (std::any_of(pads.begin(), pads.end(), [&](const std::unique_ptr<Pad> &p) { return p && p->path == path; })) continue;
            if (std::find(notPads_.begin(), notPads_.end(), path) != notPads_.end()) continue;
            // Attributes first, with no access asked (keyboards and mice open this way too, harmlessly).
            HANDLE probe = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (probe == INVALID_HANDLE_VALUE) continue;
            HIDD_ATTRIBUTES at{};
            at.Size = sizeof(at);
            const bool known = HidD_GetAttributes(probe, &at) != FALSE;
            const bool sense = known && isDualSense(at.VendorID, at.ProductID);
            bool gamepad = false, capsRead = false;
            HIDP_CAPS caps{};
            PHIDP_PREPARSED_DATA pp = nullptr;
            if (sense && HidD_GetPreparsedData(probe, &pp)) {
                if (HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS) {
                    capsRead = true;
                    gamepad = caps.UsagePage == 0x01 && (caps.Usage == 0x05 || caps.Usage == 0x04);
                }
                HidD_FreePreparsedData(pp);
            }
            CloseHandle(probe);
            if (!sense || !gamepad) {
                // Remembered only when the device answered (a failed read is tried again at the next look).
                if (known && (!sense || capsRead) && notPads_.size() < 512) notPads_.push_back(path);
                continue;
            }
            auto pad = std::make_unique<Pad>();
            Pad &p = *pad;
            p.path = path;
            p.handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_OVERLAPPED, nullptr);
            if (p.handle == INVALID_HANDLE_VALUE) {
                ++blocked;  // hidden or held exclusively: tried again at the next look
                continue;
            }
            p.event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (!p.event) continue;  // the Pad's destructor closes the handle
            p.reportBytes = caps.InputReportByteLength;
            p.buf.assign(caps.InputReportByteLength ? caps.InputReportByteLength : 128, 0);
            pads.push_back(std::move(pad));  // the pointer moves; the pad (and its OVERLAPPED) stays where it is
        }
        SetupDiDestroyDeviceInfoList(set);
        return blocked;
    }

    void body() {
        Pads pads;
        std::uint64_t nextScan = 0;
        bool wasHeld = false;
        for (;;) {
            const std::uint64_t now = GetTickCount64();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (stop_ || (deadline_ && now > deadline_)) {
                    running_ = false;  // under the lock: start() either sees this and starts a new thread, or renews us
                    break;
                }
            }
            if (now >= nextScan) {
                nextScan = now + scanMs;
                blocked_.store(scan(pads));
            }
            // A read on every pad that has none running.
            for (auto &pad : pads) {
                Pad &p = *pad;
                if (p.handle == INVALID_HANDLE_VALUE || p.pending) continue;
                ResetEvent(p.event);
                p.ov = OVERLAPPED{};
                p.ov.hEvent = p.event;
                if (ReadFile(p.handle, p.buf.data(), static_cast<DWORD>(p.buf.size()), nullptr, &p.ov) || GetLastError() == ERROR_IO_PENDING)
                    p.pending = true;
                else
                    close(p);  // unplugged
            }
            HANDLE events[MAXIMUM_WAIT_OBJECTS];
            DWORD n = 0;
            events[n++] = wake_;
            for (auto &p : pads)
                if (p->pending && n < MAXIMUM_WAIT_OBJECTS) events[n++] = p->event;
            // With pads: wake at least every 50 ms to renew held(); without: only to look for one (or to stop).
            const std::uint64_t untilScan = nextScan > now ? nextScan - now : 0;
            WaitForMultipleObjects(n, events, FALSE, n > 1 ? 50 : static_cast<DWORD>(std::min<std::uint64_t>(untilScan, scanMs)));
            const std::uint64_t at = GetTickCount64();
            for (auto &pad : pads) {
                Pad &p = *pad;
                if (!p.pending) continue;
                DWORD got = 0;
                if (!GetOverlappedResult(p.handle, &p.ov, &got, FALSE)) {
                    if (GetLastError() == ERROR_IO_INCOMPLETE) continue;
                    p.pending = false;
                    close(p);  // unplugged or out of range
                    continue;
                }
                p.pending = false;
                switch (parse(p.buf.data(), got, p.reportBytes)) {
                case Report::held: p.held = true, p.simple = false, p.lastFull = at; break;
                case Report::released: p.held = false, p.simple = false, p.lastFull = at; break;
                case Report::simple: p.held = false, p.simple = true; break;
                case Report::other: break;
                }
            }
            prune(pads);
            bool held = false, simple = false;
            for (const auto &p : pads) {
                held = held || (p->held && at - p->lastFull <= staleMs);
                simple = simple || p->simple;
            }
            if (held && !wasHeld) presses_.fetch_add(1);
            wasHeld = held;
            heldUntil_.store(held ? at + heldGraceMs : 0);
            pads_.store(static_cast<int>(pads.size()));
            simple_.store(simple);
        }
        pads.clear();  // each pad's destructor cancels its read and waits for it
        heldUntil_.store(0);
        pads_.store(0);
        blocked_.store(0);
        simple_.store(false);
    }

    mutable std::mutex mutex_;
    std::thread thread_;
    HANDLE wake_ = nullptr;
    bool stop_ = false, running_ = false;  // guarded by mutex_
    std::uint64_t deadline_ = 0;          // guarded by mutex_
    std::vector<std::wstring> notPads_;   // reader thread only (one thread at a time)
    std::atomic<std::uint64_t> heldUntil_{0};
    std::atomic<std::uint32_t> presses_{0};
    std::atomic<int> pads_{0}, blocked_{0};
    std::atomic<bool> simple_{false};
};
#endif

}  // namespace sixm::ps_mic
