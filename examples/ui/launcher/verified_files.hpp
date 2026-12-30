#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <filesystem>
#include <string>
#include <vector>

namespace sixm_launcher {
struct RuntimePin { const wchar_t* name; const char* sha256; };
// Which pinned file failed and how (0.2.43 audit: antivirus quarantined a DLL/ASI/exe and the player only read "Extract the
// complete matching package", with no file named). `problem`: "missing", "blocked" (it exists but cannot be opened: another
// program, usually antivirus, holds or blocks it) or "changed" (its bytes differ from this launcher's build).
struct PinFailure { std::wstring file; const char* problem = nullptr; };
// Hold read-only sharing handles across verification and execution.
template <std::size_t N>
bool lock_pins(const std::filesystem::path& directory, const RuntimePin (&pins)[N], std::vector<HANDLE>& locked,
               PinFailure* failure = nullptr) {
    const auto fail = [&](const RuntimePin& pin, const char* problem) {
        if (failure) *failure = PinFailure{pin.name, problem};
        return false;
    };
    for (const auto& pin : pins) {
        const auto path = directory / pin.name;
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            const DWORD error = GetLastError();
            return fail(pin, error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? "missing" : "blocked");
        }
        locked.push_back(file);
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 128 * 1024 * 1024) return fail(pin, "changed");
        HANDLE map = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!map) return fail(pin, "blocked");
        auto* bytes = static_cast<PUCHAR>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0));
        CloseHandle(map);
        if (!bytes) return fail(pin, "blocked");
        unsigned char hash[32];
        const auto result = BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, bytes, size.LowPart, hash, sizeof(hash));
        UnmapViewOfFile(bytes);
        if (!BCRYPT_SUCCESS(result)) return fail(pin, "blocked");
        std::string hex;
        for (auto byte : hash) {
            constexpr char digits[] = "0123456789abcdef";
            hex += digits[byte >> 4];
            hex += digits[byte & 15];
        }
        if (hex != pin.sha256) return fail(pin, "changed");
    }
    return true;
}
// The sentence a player reads for a failed check: the file, what happened, and what to do (allow SixM in the antivirus,
// then Repair, which reinstalls this release's files: tools/setup/SixM.cs, exit code 77).
inline std::string pin_failure_text(const PinFailure& f) {
    std::string name;
    for (wchar_t ch : f.file) name.push_back(ch > 31 && ch < 127 ? static_cast<char>(ch) : '?'); // SixM's own ASCII names
    const std::string problem = f.problem ? f.problem : "";
    if (name.empty() || problem.empty()) return "SixM's own files could not be checked.";
    const std::string what = problem == "missing" ? "is missing"
                           : problem == "blocked" ? "cannot be opened (another program, usually antivirus, is blocking it)"
                                                  : "was changed";
    return "SixM's file " + name + " " + what + ". Antivirus software often removes or quarantines SixM's files: allow SixM in "
           "your antivirus (add the SixM folder as an exception), then choose Repair SixM.";
}
inline std::wstring path_arg(const std::filesystem::path& path) {
    auto value = path.wstring();
    // A drive root carries a final backslash, which Windows would consume before the quote.
    if (!value.empty() && value.back() == L'\\') value += L'\\';
    return L"\"" + value + L"\"";
}
}
