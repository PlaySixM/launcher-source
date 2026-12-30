#include "system_info.hpp"

#include <dxgi1_6.h>
#include <intrin.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstring>
#include <cwctype>
#include <vector>

#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "pdh.lib")

namespace sixm_launcher {

namespace fs = std::filesystem;

namespace {
std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::uint64_t ft(const FILETIME& f) { return (static_cast<std::uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime; }
std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\0')) s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}
} // namespace

std::int64_t now_unix_ms() {
    FILETIME f{};
    GetSystemTimeAsFileTime(&f);
    return static_cast<std::int64_t>((ft(f) - 116444736000000000ULL) / 10000ULL);
}

gfx::Hardware detect_hardware() {
    gfx::Hardware hw;
    MEMORYSTATUSEX mem{sizeof(mem)};
    if (GlobalMemoryStatusEx(&mem)) hw.system_memory = mem.ullTotalPhys;
    int regs[4]{};
    __cpuid(regs, 0x80000000);
    if (static_cast<unsigned>(regs[0]) >= 0x80000004u) {
        char brand[49]{};
        for (int i = 0; i < 3; ++i) {
            __cpuid(regs, 0x80000002 + i);
            std::memcpy(brand + i * 16, regs, 16);
        }
        hw.cpu = trimmed(brand);
    }
    __cpuid(regs, 0);
    if (regs[0] >= 7) {
        __cpuidex(regs, 7, 0);
        hw.avx2 = (regs[1] & (1 << 5)) != 0;
    }
    hw.cpu_threads = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);

    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || !factory) return hw;
    IDXGIFactory6* f6 = nullptr;
    factory->QueryInterface(IID_PPV_ARGS(&f6));
    IDXGIAdapter1* best = nullptr;
    for (UINT i = 0;; ++i) {
        IDXGIAdapter1* adapter = nullptr;
        const HRESULT hr = f6 ? f6->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter))
                              : factory->EnumAdapters1(i, &adapter);
        if (FAILED(hr) || !adapter) break;
        DXGI_ADAPTER_DESC1 d{};
        adapter->GetDesc1(&d);
        if (!(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && !best) {
            best = adapter;
            continue;
        }
        adapter->Release();
    }
    if (best) {
        DXGI_ADAPTER_DESC1 d{};
        best->GetDesc1(&d);
        hw.known = true;
        hw.gpu = narrow(d.Description);
        hw.gpu_memory = d.DedicatedVideoMemory;
        hw.gpu_vendor = d.VendorId == 0x10DE ? "nvidia" : d.VendorId == 0x1002 ? "amd" : d.VendorId == 0x8086 ? "intel" : "other";
        hw.rtx = hw.gpu_vendor == "nvidia" && hw.gpu.find("RTX") != std::string::npos;
        best->Release();
    }
    // Outputs on every adapter: the current mode and whether Windows HDR is on.
    for (UINT a = 0;; ++a) {
        IDXGIAdapter1* adapter = nullptr;
        if (FAILED(factory->EnumAdapters1(a, &adapter)) || !adapter) break;
        for (UINT o = 0;; ++o) {
            IDXGIOutput* output = nullptr;
            if (FAILED(adapter->EnumOutputs(o, &output)) || !output) break;
            gfx::Hardware::Display disp;
            DXGI_OUTPUT_DESC od{};
            output->GetDesc(&od);
            MONITORINFOEXW mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(od.Monitor, &mi)) {
                disp.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
                DEVMODEW dm{};
                dm.dmSize = sizeof(dm);
                if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) {
                    disp.width = static_cast<int>(dm.dmPelsWidth);
                    disp.height = static_cast<int>(dm.dmPelsHeight);
                    disp.refresh = static_cast<int>(dm.dmDisplayFrequency);
                }
            }
            disp.name = narrow(od.DeviceName);
            IDXGIOutput6* o6 = nullptr;
            if (SUCCEEDED(output->QueryInterface(IID_PPV_ARGS(&o6))) && o6) {
                DXGI_OUTPUT_DESC1 d1{};
                if (SUCCEEDED(o6->GetDesc1(&d1))) disp.hdr_on = d1.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
                o6->Release();
            }
            output->Release();
            if (hw.displays.size() < 8) hw.displays.push_back(disp);
        }
        adapter->Release();
    }
    if (f6) f6->Release();
    factory->Release();
    return hw;
}

DWORD find_process_in(const fs::path& folder, const wchar_t* name) {
    if (folder.empty()) return 0;
    std::wstring prefix; // read only when such a program runs: the folder can be on a drive that does not answer
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W e{sizeof(e)};
    DWORD found = 0;
    for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e)) {
        if (_wcsicmp(e.szExeFile, name) != 0) continue;
        if (prefix.empty()) {
            std::error_code ec;
            prefix = fs::weakly_canonical(folder, ec).wstring();
            if (ec || prefix.empty()) break;
            if (prefix.back() != L'\\') prefix += L'\\';
        }
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
        if (!h) continue;
        wchar_t path[MAX_PATH * 2]{};
        DWORD n = static_cast<DWORD>(std::size(path));
        if (QueryFullProcessImageNameW(h, 0, path, &n) && _wcsnicmp(path, prefix.c_str(), prefix.size()) == 0) found = e.th32ProcessID;
        CloseHandle(h);
    }
    CloseHandle(snap);
    return found;
}

Telemetry::Telemetry() { open_gpu(); }
Telemetry::~Telemetry() {
    close_gpu();
    if (process_) CloseHandle(process_);
}

void Telemetry::open_gpu() {
    PDH_HQUERY q = nullptr;
    if (PdhOpenQueryW(nullptr, 0, &q) != ERROR_SUCCESS) return;
    PDH_HCOUNTER engine = nullptr, proc = nullptr, adapter = nullptr;
    const bool ok = PdhAddEnglishCounterW(q, L"\\GPU Engine(*)\\Utilization Percentage", 0, &engine) == ERROR_SUCCESS;
    PdhAddEnglishCounterW(q, L"\\GPU Process Memory(*)\\Dedicated Usage", 0, &proc);
    PdhAddEnglishCounterW(q, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &adapter);
    if (!ok) {
        PdhCloseQuery(q);
        return;
    }
    query_ = q;
    engine_ = engine;
    proc_mem_ = proc;
    adapter_mem_ = adapter;
    gpu_ok_ = true;
}

void Telemetry::close_gpu() {
    if (query_) PdhCloseQuery(static_cast<PDH_HQUERY>(query_));
    query_ = engine_ = proc_mem_ = adapter_mem_ = nullptr;
    gpu_ok_ = false;
}

namespace {
// Values of a wildcard counter, by instance name.
std::vector<std::pair<std::wstring, double>> counter_array(void* counter) {
    std::vector<std::pair<std::wstring, double>> out;
    if (!counter) return out;
    DWORD bytes = 0, count = 0;
    if (PdhGetFormattedCounterArrayW(static_cast<PDH_HCOUNTER>(counter), PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, nullptr) !=
        static_cast<PDH_STATUS>(PDH_MORE_DATA))
        return out;
    std::vector<unsigned char> buf(bytes);
    auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buf.data());
    if (PdhGetFormattedCounterArrayW(static_cast<PDH_HCOUNTER>(counter), PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, items) !=
        ERROR_SUCCESS)
        return out;
    for (DWORD i = 0; i < count; ++i)
        if (items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA || items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA)
            out.emplace_back(items[i].szName, items[i].FmtValue.doubleValue);
    return out;
}
bool for_pid(const std::wstring& instance, DWORD pid) {
    const std::wstring tag = L"pid_" + std::to_wstring(pid) + L"_";
    return instance.rfind(tag, 0) == 0;
}
} // namespace

Sample Telemetry::sample(DWORD game_pid) {
    Sample s;
    s.at = now_unix_ms();
    FILETIME idle{}, kernel{}, user{};
    if (GetSystemTimes(&idle, &kernel, &user)) {
        const auto i = ft(idle), k = ft(kernel), u = ft(user);
        if (kernel_ || user_) {
            const double total = static_cast<double>((k - kernel_) + (u - user_));
            if (total > 0) s.system_cpu = std::clamp(100.0 * (total - static_cast<double>(i - idle_)) / total, 0.0, 100.0);
        }
        idle_ = i, kernel_ = k, user_ = u;
    }
    MEMORYSTATUSEX mem{sizeof(mem)};
    if (GlobalMemoryStatusEx(&mem)) {
        s.system_memory_total = static_cast<double>(mem.ullTotalPhys);
        s.system_memory_used = static_cast<double>(mem.ullTotalPhys - mem.ullAvailPhys);
    }

    if (game_pid != pid_) {
        if (process_) CloseHandle(process_);
        process_ = game_pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, game_pid) : nullptr;
        pid_ = game_pid;
        proc_time_ = 0;
    }
    if (process_) {
        DWORD code = 0;
        if (!GetExitCodeProcess(process_, &code) || code != STILL_ACTIVE) {
            CloseHandle(process_);
            process_ = nullptr;
        }
    }
    if (process_) {
        s.game_pid = pid_;
        FILETIME c{}, e{}, k{}, u{};
        const auto now = std::chrono::steady_clock::now();
        if (GetProcessTimes(process_, &c, &e, &k, &u)) {
            const auto t = ft(k) + ft(u);
            if (proc_time_) {
                const double wall = std::chrono::duration<double>(now - proc_at_).count() * 1e7;
                const unsigned threads = std::max<unsigned>(1, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
                if (wall > 0) s.game_cpu = std::clamp(100.0 * static_cast<double>(t - proc_time_) / (wall * threads), 0.0, 100.0);
            }
            proc_time_ = t;
            proc_at_ = now;
        }
        PROCESS_MEMORY_COUNTERS_EX pmc{};
        if (K32GetProcessMemoryInfo(process_, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc)))
            s.game_memory = static_cast<double>(pmc.PrivateUsage);
    }

    if (gpu_ok_ && PdhCollectQueryData(static_cast<PDH_HQUERY>(query_)) == ERROR_SUCCESS) {
        if (primed_) {
            // Utilisation: the busiest engine type of each process is what Task Manager shows; for the
            // whole system, the 3D engines' total, capped at 100 %.
            double system3d = 0, game3d = 0;
            bool any = false;
            for (const auto& [name, v] : counter_array(engine_)) {
                if (name.find(L"engtype_3D") == std::wstring::npos) continue;
                any = true;
                system3d += v;
                if (s.game_pid && for_pid(name, s.game_pid)) game3d += v;
            }
            if (any) s.gpu_util = std::min(100.0, system3d);
            if (any && s.game_pid) s.game_gpu = std::min(100.0, game3d);
        }
        primed_ = true;
        double adapter_total = 0;
        bool have_adapter = false;
        for (const auto& [name, v] : counter_array(adapter_mem_)) adapter_total += v, have_adapter = true;
        if (have_adapter) s.gpu_memory = adapter_total;
        if (s.game_pid) {
            double game_mem = 0;
            bool have = false;
            for (const auto& [name, v] : counter_array(proc_mem_))
                if (for_pid(name, s.game_pid)) game_mem += v, have = true;
            if (have) s.game_gpu_memory = game_mem;
        }
    }
    return s;
}

} // namespace sixm_launcher
