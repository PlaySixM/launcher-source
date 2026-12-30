// SixM launcher (B011): local hardware detection and lightweight session telemetry.
//
// Standard Windows interfaces only: DXGI for graphics adapters and outputs, CPUID and
// GlobalMemoryStatusEx for the CPU and memory, GetSystemTimes / GetProcessTimes for CPU use, and
// the Windows "GPU Engine" and "GPU Process Memory" performance counters (PDH) for the game
// process's GPU use. Nothing is sent anywhere; a diagnostic export is the user's own action.
// Frame rate and frame times are not available: neither Larp nor VODKA offers SixM an interface
// for them (their own in-game panel draws them), so the launcher reports them as unavailable.
#pragma once

#include "graphics.hpp"

#include <windows.h>

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace sixm_launcher {

/// Detects the graphics card, memory, CPU and displays. Never throws; on failure `known` is false.
gfx::Hardware detect_hardware();

/// The running process whose image is `name` inside `folder` (for example larp.exe under the
/// selected installation's host folder), or 0.
DWORD find_process_in(const std::filesystem::path& folder, const wchar_t* name);

struct Sample {
    std::int64_t at = 0;
    std::optional<double> system_cpu, system_memory_used, system_memory_total;
    std::optional<double> gpu_util, gpu_memory; // whole system (all applications)
    DWORD game_pid = 0;
    std::optional<double> game_cpu, game_memory, game_gpu, game_gpu_memory;
};

/// Samples on demand (about once a second while the Performance page or a running session is
/// shown). Not thread-safe: one sampler per thread.
class Telemetry {
public:
    Telemetry();
    ~Telemetry();
    Telemetry(const Telemetry&) = delete;
    Telemetry& operator=(const Telemetry&) = delete;
    Sample sample(DWORD game_pid);
    bool gpu_counters() const { return gpu_ok_; }

private:
    void open_gpu();
    void close_gpu();
    std::uint64_t idle_ = 0, kernel_ = 0, user_ = 0;
    DWORD pid_ = 0;
    HANDLE process_ = nullptr;
    std::uint64_t proc_time_ = 0;
    std::chrono::steady_clock::time_point proc_at_{};
    void* query_ = nullptr; // PDH_HQUERY
    void* engine_ = nullptr; // \GPU Engine(*)\Utilization Percentage
    void* proc_mem_ = nullptr; // \GPU Process Memory(*)\Dedicated Usage
    void* adapter_mem_ = nullptr; // \GPU Adapter Memory(*)\Dedicated Usage
    bool gpu_ok_ = false, primed_ = false;
};

std::int64_t now_unix_ms();

} // namespace sixm_launcher
