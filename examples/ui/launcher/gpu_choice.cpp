// SixM launcher 0.2.41: the Windows side of gpu_choice.hpp (DXGI enumeration, the HKCU GPU preference store).
#include "gpu_choice.hpp"

#include <windows.h>
#include <dxgi1_6.h>

namespace sixm_launcher::gpu {
namespace {

std::string narrow(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<std::size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
std::uint64_t luid_of(const LUID& l) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(l.HighPart)) << 32) | l.LowPart;
}

constexpr wchar_t kSubkey[] = L"Software\\Microsoft\\DirectX\\UserGpuPreferences";

std::string win_error(const char* what, LSTATUS status) {
    return std::string(what) + " (Windows error " + std::to_string(status) + ").";
}

struct WindowsPrefStore final : PrefStore {
    bool read(const std::wstring& exe, std::optional<std::string>& value, std::string& error) override {
        value.reset();
        DWORD size = 0;
        LSTATUS s = RegGetValueW(HKEY_CURRENT_USER, kSubkey, exe.c_str(), RRF_RT_REG_SZ, nullptr, nullptr, &size);
        if (s == ERROR_FILE_NOT_FOUND) return true;
        if (s != ERROR_SUCCESS) return error = win_error("Could not read the Windows graphics preference", s), false;
        std::wstring data(size / sizeof(wchar_t) + 1, L'\0');
        size = static_cast<DWORD>(data.size() * sizeof(wchar_t));
        s = RegGetValueW(HKEY_CURRENT_USER, kSubkey, exe.c_str(), RRF_RT_REG_SZ, nullptr, data.data(), &size);
        if (s != ERROR_SUCCESS) return error = win_error("Could not read the Windows graphics preference", s), false;
        data.resize(wcsnlen(data.c_str(), data.size()));
        value = narrow(data.c_str());
        return true;
    }
    bool write(const std::wstring& exe, const std::string& value, std::string& error) override {
        const std::wstring data = widen(value);
        const LSTATUS s = RegSetKeyValueW(HKEY_CURRENT_USER, kSubkey, exe.c_str(), REG_SZ, data.c_str(),
                                          static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
        return s == ERROR_SUCCESS ? true : (error = win_error("Windows refused the graphics preference", s), false);
    }
    bool erase(const std::wstring& exe, std::string& error) override {
        const LSTATUS s = RegDeleteKeyValueW(HKEY_CURRENT_USER, kSubkey, exe.c_str());
        return s == ERROR_SUCCESS || s == ERROR_FILE_NOT_FOUND ? true
                                                               : (error = win_error("Windows refused to remove the graphics preference", s), false);
    }
};

} // namespace

std::vector<Gpu> list_adapters() {
    std::vector<Gpu> out;
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || !factory) return out;
    for (UINT i = 0; i < 16; ++i) {
        IDXGIAdapter1* adapter = nullptr;
        if (FAILED(factory->EnumAdapters1(i, &adapter)) || !adapter) break;
        DXGI_ADAPTER_DESC1 d{};
        if (SUCCEEDED(adapter->GetDesc1(&d))) {
            Gpu g;
            g.name = narrow(d.Description);
            g.vendor = d.VendorId;
            g.device = d.DeviceId;
            g.subsys = d.SubSysId;
            g.flags = d.Flags;
            g.vram = d.DedicatedVideoMemory;
            g.luid = luid_of(d.AdapterLuid);
            out.push_back(std::move(g));
        }
        adapter->Release();
    }
    IDXGIFactory6* f6 = nullptr;
    if (SUCCEEDED(factory->QueryInterface(IID_PPV_ARGS(&f6))) && f6) {
        for (UINT i = 0; i < 16; ++i) {
            IDXGIAdapter1* adapter = nullptr;
            if (FAILED(f6->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter))) || !adapter) break;
            DXGI_ADAPTER_DESC1 d{};
            if (SUCCEEDED(adapter->GetDesc1(&d)))
                for (auto& g : out)
                    if (g.luid == luid_of(d.AdapterLuid) && g.high_rank < 0) g.high_rank = static_cast<int>(i);
            adapter->Release();
        }
        f6->Release();
    }
    factory->Release();
    return out;
}

std::unique_ptr<PrefStore> windows_store() { return std::make_unique<WindowsPrefStore>(); }

} // namespace sixm_launcher::gpu
