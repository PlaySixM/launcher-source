#pragma once
#include <winsock2.h>
#include <windows.h>
#include <array>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>

namespace sixm::launcher {

// Keep replacement and deletion on the same file handle. A subsequent click may
// write another request as soon as this handle closes.
inline std::optional<std::string> read_native_record(const std::filesystem::path& path, bool consume) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | (consume ? DELETE : 0), FILE_SHARE_READ,
                             nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::nullopt;
    BY_HANDLE_FILE_INFORMATION info{};
    std::optional<std::string> record;
    if (GetFileInformationByHandle(file, &info) &&
        !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
        const DWORD limit = consume ? 256 : 4096;
        if (!info.nFileSizeHigh && info.nFileSizeLow && info.nFileSizeLow <= limit) {
            std::string bytes(info.nFileSizeLow, '\0');
            DWORD read{};
            if (ReadFile(file, bytes.data(), info.nFileSizeLow, &read, nullptr) && read == info.nFileSizeLow)
                record = std::move(bytes);
        }
        if (consume) {
            FILE_DISPOSITION_INFO disposition{TRUE};
            if (!SetFileInformationByHandle(file, FileDispositionInfo, &disposition, sizeof(disposition)))
                record.reset();
        }
    }
    CloseHandle(file);
    return record;
}

// Match the controller's UTC DateTime.ToString("o") and the executable in the
// installation that actually started this game. A recycled PID is insufficient.
inline std::string native_process_start(DWORD pid, const std::filesystem::path& expectedExe) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    std::array<wchar_t, 32768> path{};
    DWORD size = static_cast<DWORD>(path.size()), exitCode{};
    FILETIME created{}, exited{}, kernel{}, user{};
    SYSTEMTIME utc{};
    const bool matched = GetExitCodeProcess(process, &exitCode) && exitCode == STILL_ACTIVE &&
        QueryFullProcessImageNameW(process, 0, path.data(), &size) &&
        CompareStringOrdinal(path.data(), size, expectedExe.c_str(), -1, TRUE) == CSTR_EQUAL &&
        GetProcessTimes(process, &created, &exited, &kernel, &user) && FileTimeToSystemTime(&created, &utc);
    CloseHandle(process);
    if (!matched) return {};
    ULARGE_INTEGER ticks{};
    ticks.LowPart = created.dwLowDateTime;
    ticks.HighPart = created.dwHighDateTime;
    char result[32]{};
    std::snprintf(result, sizeof(result), "%04u-%02u-%02uT%02u:%02u:%02u.%07uZ",
                  unsigned(utc.wYear), unsigned(utc.wMonth), unsigned(utc.wDay), unsigned(utc.wHour),
                  unsigned(utc.wMinute), unsigned(utc.wSecond), unsigned(ticks.QuadPart % 10000000));
    return result;
}

}  // namespace sixm::launcher
