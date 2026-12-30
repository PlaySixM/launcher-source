#pragma once
#include <windows.h>
#include <filesystem>
#include <string>
#include <string_view>

namespace sixm_launcher {
// Only the pinned client in this launcher's current runtime job can request a
// grant. No JS or game-server messages, input data, command lines or disk files.
class PhoneGrant {
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    unsigned long long serial_ = 0;
    ULONGLONG pending_ = 0;
    std::string player_;
    void close() {
        if (pipe_ != INVALID_HANDLE_VALUE) CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
        pending_ = 0;
        ++serial_;
    }
    static bool field(std::string_view text) {
        return text.size() == 43 && text.find_first_not_of(
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == std::string_view::npos;
    }
    bool peer(HANDLE job, const std::filesystem::path& expected) const {
        ULONG pid{};
        if (!job || !GetNamedPipeClientProcessId(pipe_, &pid)) return false;
        HANDLE child = OpenProcess(PROCESS_QUERY_INFORMATION | SYNCHRONIZE, FALSE, pid);
        if (!child) return false;
        BOOL member = FALSE;
        wchar_t path[32768];
        DWORD size = static_cast<DWORD>(std::size(path));
        bool ok = IsProcessInJob(child, job, &member) && member && WaitForSingleObject(child, 0) == WAIT_TIMEOUT &&
                  QueryFullProcessImageNameW(child, 0, path, &size) && _wcsicmp(path, expected.c_str()) == 0;
        CloseHandle(child);
        return ok;
    }
public:
    PhoneGrant() = default;
    PhoneGrant(const PhoneGrant&) = delete;
    PhoneGrant& operator=(const PhoneGrant&) = delete;
    ~PhoneGrant() { close(); }
    void reset() { close(); player_.clear(); }
    void arm(const std::string& player) { reset(); player_ = player; }
    bool armed() const { return !player_.empty(); }
    bool current(const std::string& player) const { return armed() && player == player_; }

    // Called on the launcher's regular tick, including while minimized.
    unsigned long long poll(HANDLE job, const std::filesystem::path& expected) {
        if (!armed()) return 0;
        if (pending_) {
            if (GetTickCount64() - pending_ >= 8000) close();
            return 0;
        }
        if (pipe_ == INVALID_HANDLE_VALUE) {
            const auto name = L"\\\\.\\pipe\\SixM.Phone.v1." + std::to_wstring(GetCurrentProcessId());
            pipe_ = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_OUTBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE,
                PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS,
                1, 128, 0, 0, nullptr);
            if (pipe_ == INVALID_HANDLE_VALUE) return 0;
        }
        if (!ConnectNamedPipe(pipe_, nullptr)) {
            const auto err = GetLastError();
            if (err == ERROR_PIPE_LISTENING) return 0;
            if (err != ERROR_PIPE_CONNECTED) { close(); return 0; }
        }
        // In nonblocking mode the initial ConnectNamedPipe can report success
        // before any reader has attached.
        ULONG pid{};
        if (!GetNamedPipeClientProcessId(pipe_, &pid) || !pid) return 0;
        if (!peer(job, expected)) { close(); return 0; }
        pending_ = GetTickCount64();
        return ++serial_;
    }
    bool finish(unsigned long long request, std::string_view code, std::string_view player) {
        if (!pending_ || serial_ != request) return false;
        bool sent = false;
        if (GetTickCount64() - pending_ < 8000 && field(code) && field(player)) {
            char packet[86];
            memcpy(packet, code.data(), 43);
            memcpy(packet + 43, player.data(), 43);
            DWORD written{};
            sent = WriteFile(pipe_, packet, sizeof packet, &written, nullptr) && written == sizeof packet;
            SecureZeroMemory(packet, sizeof packet);
        }
        close();
        return sent;
    }
};
} // namespace sixm_launcher
