#include "backend.hpp"
#include "service.hpp"
#include "hosting.hpp"
#include "menu_policy.hpp"
#include "verified_files.hpp"
#include "account_identity.hpp"
#include "admission_policy.hpp"
#include "native_request.hpp"
#include "diagnostics.hpp"
#include "host_catalog.hpp"
#include "install_discovery.hpp"
#include "look_shape.hpp"
#include "native_request_win.hpp"
#include "version.h"
#include "update_notice.hpp"
#include "startup_entry.hpp"
#include "controls.hpp"
#include "ps_mic.hpp"
#include "starting_save.hpp"
#include "mods.hpp"
#include "own_models.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <shobjidl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <winhttp.h>
#include "closing.hpp"
#include "connection_check.hpp"
#include <wincrypt.h>
#include <dpapi.h>
#include <bcrypt.h>
#include <winsvc.h>
#include "storage_move.hpp"

#include <algorithm>
#include <cstdio>
#include <cctype>
#include <fstream>
#include <iterator>
#include <new>
#include <sstream>
#include <regex>

namespace sixm_launcher {

namespace ui = msix::ui;
namespace fs = std::filesystem;

namespace {

constexpr auto runtime_cleanup_timeout = std::chrono::seconds(40);
#ifdef SIXM_CONTROLLER_SHA256
bool is_runtime_package() noexcept { return true; }
#else
bool is_runtime_package() noexcept { return false; }
#endif
constexpr char launcher_version[] = SIXM_LAUNCHER_VERSION;

// Port support (2026-12-14): a SixM-prepared copy (<profile>\hosts\<id>\Larp) holds LarpCity (bin\larp.exe) or VODKA
// (bin\vodka.exe); mods, data and cache sit in the same places for both (SixM Prepare-FreeroamHost.ps1 -HostId).
fs::path prepared_program(const fs::path& directory) {
    std::error_code ec;
    for (const wchar_t* name : {L"bin/larp.exe", L"bin/vodka.exe"})
        if (fs::is_regular_file(directory / name, ec)) return directory / name;
    return {};
}
/// The Larp-family hosts the launcher prepares and joins with.
bool larp_family(const std::string& host) { return host == "larp" || host == "vodka" || host == "larp-amd"; }
/// ViceHook's folder in a prepared copy: mods, or mods\vicehook in a larp-amd copy (its old loader would load every
/// .asi in mods itself; SixM loads ViceHook through LARP_MFG_UNLOCKER_DLL and ViceHook loads its plugins once).
fs::path vicehook_dir(const fs::path& directory) {
    std::error_code ec;
    const auto sub = directory / L"mods/vicehook";
    return fs::is_regular_file(sub / L"ViceHook.dll", ec) ? sub : directory / L"mods";
}

bool prepared_larp(const fs::path& directory) {
    std::error_code ec;
    return !directory.empty() && _wcsicmp(directory.filename().c_str(), L"Larp") == 0 &&
           !prepared_program(directory).empty() &&
           fs::is_regular_file(vicehook_dir(directory) / L"sixm-larp-callback.asi", ec) &&
           fs::is_regular_file(vicehook_dir(directory) / L"ViceHook.dll", ec) &&
           fs::is_regular_file(vicehook_dir(directory) / L"ViceHook.remotepeds", ec);
}

Value obj(std::initializer_list<ui::json::Member> m) { return Value::object(m); }
Value str_list(const std::vector<std::string>& items) {
    Value a = Value::array();
    for (const auto& s : items) a.push(s);
    return a;
}

struct HostKind; // B006, defined with the installation code
void load_releases(const fs::path& file); // the release table (SixM host-profiles.json), defined with the installation code
const HostKind* host_kind(const std::string& id);

std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

/// Host names and IPv4/IPv6 literals only: letters, digits, '.', '-', ':' (1..253 chars).
bool valid_host(const std::string& h) {
    if (h.empty() || h.size() > 253) return false;
    for (char c : h)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == ':')) return false;
    return h.front() != '-' && h.front() != '.';
}

std::string trim_name(std::string s, std::size_t max) {
    s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char c) { return c < 0x20; }), s.end());
    if (s.size() > max) s.resize(max);
    return s;
}

// The one server this distribution runs itself (service.json official_server), or none.
constexpr struct { const char *id, *name, *host; unsigned short port; const char *mode, *pin; } official_server = SERVICE_OFFICIAL_SERVER;

/// Looks for SixM's install output (the folder holding client\sixm-client.exe) next to the
/// launcher's own project folders: <any parent>\SixM\out.
std::wstring detect_sixm_root(const fs::path& from) {
    std::error_code ec;
    for (fs::path p = from; !p.empty(); p = p.parent_path()) {
        const fs::path candidate = p / L"SixM" / L"out";
        if (fs::exists(candidate / L"client" / L"sixm-client.exe", ec)) return candidate.wstring();
        if (p == p.root_path()) break;
    }
    return {};
}

} // namespace

// SixM folders come in two layouts: an install (client\sixm-client.exe, server\sixm-server.exe)
// or a build output with both programs side by side.
fs::path sixm_program(const std::wstring& root, const wchar_t* sub, const wchar_t* name) {
    std::error_code ec;
    const fs::path nested = fs::path(root) / sub / name;
    if (fs::exists(nested, ec)) return nested;
    const fs::path flat = fs::path(root) / name;
    if (fs::exists(flat, ec)) return flat;
    return nested;
}


/// Runs sixm-client.exe briefly and returns its combined output: option probes (an unknown
/// option fails at once) and A009 status queries. Only the output pipe is inherited (the
/// workers run several of these while other children are being started), and the child runs
/// in a kill-on-close job.
std::string run_capture(const fs::path& exe, const std::wstring& args, DWORD timeout_ms, DWORD* exit_code = nullptr) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE r = nullptr, w = nullptr;
    if (!CreatePipe(&r, &w, &sa, 0)) return {};
    SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0);
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> buf(size);
    auto* attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buf.data());
    InitializeProcThreadAttributeList(attrs, 1, 0, &size);
    HANDLE inherit[] = {w};
    UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof inherit, nullptr, nullptr);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = w;
    si.lpAttributeList = attrs;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
    const BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                                   EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                                   exe.parent_path().c_str(), &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(attrs);
    CloseHandle(w);
    std::string out;
    if (ok) {
        HANDLE job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim{};
        lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (job) {
            SetInformationJobObject(job, JobObjectExtendedLimitInformation, &lim, sizeof lim);
            AssignProcessToJobObject(job, pi.hProcess);
        }
        ResumeThread(pi.hThread);
        // Read while it runs (a full pipe must never stall the child); stop at the deadline.
        const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
        char chunk[1024];
        for (;;) {
            if (Clock::now() > deadline || sixm::launcher::closing::begun()) { // SixM closes: nobody reads the answer
                TerminateProcess(pi.hProcess, 1);
                break;
            }
            DWORD avail = 0;
            if (!PeekNamedPipe(r, nullptr, 0, nullptr, &avail, nullptr)) break; // closed: the child exited
            if (avail) {
                DWORD n = 0;
                if (!ReadFile(r, chunk, std::min<DWORD>(avail, sizeof chunk), &n, nullptr) || !n) break;
                if (out.size() < 16384) out.append(chunk, n);
                continue;
            }
            if (WaitForSingleObject(pi.hProcess, 10) == WAIT_OBJECT_0) {
                DWORD n = 0;
                while (PeekNamedPipe(r, nullptr, 0, nullptr, &avail, nullptr) && avail &&
                       ReadFile(r, chunk, std::min<DWORD>(avail, sizeof chunk), &n, nullptr) && n && out.size() < 16384)
                    out.append(chunk, n);
                break;
            }
        }
        WaitForSingleObject(pi.hProcess, 1000);
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        if (exit_code) *exit_code = code;
        if (job) CloseHandle(job);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    CloseHandle(r);
    return out;
}

bool is_loopback(const std::string& host) {
    return host == "127.0.0.1" || host == "localhost" || host == "::1" || host.rfind("127.", 0) == 0;
}

/// Text from the network (directory, status queries): no control characters, bounded.
std::string clean_text(const std::string& s, std::size_t max) { return trim_name(s, max); }

/// A009 --login credential: opaque to the launcher, but it goes on a command line, so only
/// letters, digits and . _ - @ : are allowed (synthetic:<name> fits).
bool valid_login(const std::string& s) {
    if (s.empty() || s.size() > 128) return false;
    for (char c : s)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' || c == '@' || c == ':'))
            return false;
    return true;
}

/// A server's stable id (msix_server [server] id): 8-64 of a-z, 0-9, '-'. The join-token audience.
/// A011 TLS key pin: "sha256/" + base64 of the SPKI SHA-256 (44 characters with padding).
// A person's catalogue id: the game's model name (lowercase letters, digits, underscores), or "" for the story character.
bool valid_look_model(const std::string& m) {
    if (m.size() > 64) return false;
    // Same retired arcade characters as SixM's native creator and online.creator.
    if (m == "ag_beu_player01_m_00" || m == "ag_beu_player03_m_00" || m == "ag_beu_player02_f_00") return false;
    return std::all_of(m.begin(), m.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}
bool valid_pin(const std::string& s) {
    if (s.size() < 50 || s.size() > 52 || s.rfind("sha256/", 0) != 0) return false;
    return std::all_of(s.begin() + 7, s.end(), [](unsigned char c) { return std::isalnum(c) || c == '+' || c == '/' || c == '='; });
}

bool valid_server_id(const std::string& s) {
    if (s.size() < 8 || s.size() > 64) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
    return true;
}

/// A009 directory viewer token: goes into an HTTP header, so visible ASCII only, no spaces.
bool valid_token(const std::string& s) {
    if (s.size() < 16 || s.size() > 256) return false;
    for (char c : s)
        if (c <= 0x20 || c >= 0x7f) return false;
    return true;
}

/// Directory base URLs: http:// or https://, a valid host, an optional port and path.
bool valid_directory_url(const std::string& u) {
    if (u.size() > 512) return false;
    std::string rest;
    if (u.rfind("https://", 0) == 0) rest = u.substr(8);
    else if (u.rfind("http://", 0) == 0) rest = u.substr(7);
    else return false;
    const std::string authority = rest.substr(0, rest.find('/'));
    const std::string host = authority.substr(0, authority.rfind(':') == std::string::npos ? authority.size() : authority.rfind(':'));
    for (char c : rest)
        if (static_cast<unsigned char>(c) <= 0x20 || c == '"' || c == '\\' || c == '<' || c == '>') return false;
    return valid_host(host);
}

/// One HTTP request over WinHTTP (http or https): JSON body, optional bearer token, timeouts,
/// a 2 MiB cap on the response. `what` names the service in error texts. With `auth_token`,
/// the Better Auth "set-auth-token" response header is returned (bearer sessions). `failure` receives WinHTTP's error and,
/// for a refused certificate, Windows' verdict on it (connection_check.hpp); the request stays refused.
bool http_request_now(const std::string& method, const std::string& url, const std::string& json_body, const std::string& bearer,
                      const char* what, int& status, std::string& body, std::string& error, std::string* auth_token,
                      std::size_t limit, sixm::launcher::net::Failure* failure, int attempt = 0) {
    const std::wstring wurl = wide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof uc;
    wchar_t host[256]{}, path[1024]{}, extra[1024]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 1023;
    uc.lpszExtraInfo = extra;
    uc.dwExtraInfoLength = 1023;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) return error = std::string("invalid ") + what + " address", false;
    const bool loopback = _wcsicmp(host, L"localhost") == 0 || wcscmp(host, L"127.0.0.1") == 0;
    if (uc.nScheme != INTERNET_SCHEME_HTTPS && !loopback &&
        (!bearer.empty() || std::string_view(what) == "account service"))
        return error = "remote account and authenticated directory requests require HTTPS", false;
    std::wstring object = path;
    if (uc.dwExtraInfoLength && uc.lpszExtraInfo) object.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    HINTERNET session = WinHttpOpen(L"SixM-Launcher/0.3", attempt ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return error = "cannot start WinHTTP", false;
    const auto began = GetTickCount64();
    sixm::launcher::net::be_patient(session, attempt);
    bool ok = false;
    HINTERNET conn = WinHttpConnect(session, host, uc.nPort, 0);
    HINTERNET req = conn ? WinHttpOpenRequest(conn, wide(method).c_str(), object.c_str(), nullptr, WINHTTP_NO_REFERER,
                                              WINHTTP_DEFAULT_ACCEPT_TYPES,
                                              uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                         : nullptr;
    // Redirects are not followed: account links are opened in the player's browser, not here.
    if (req && failure) sixm::launcher::net::watch(req, *failure);
    if (req) {
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy);
        if (std::string_view(what) == "directory") {
            DWORD features = WINHTTP_DISABLE_COOKIES;
            if (!WinHttpSetOption(req, WINHTTP_OPTION_DISABLE_FEATURE, &features, sizeof features)) {
                WinHttpCloseHandle(req);
                req = nullptr;
            }
        }
    }
    std::wstring headers = L"Accept: application/json\r\n";
    if (!json_body.empty()) headers += L"Content-Type: application/json\r\n";
    if (!bearer.empty()) headers += L"Authorization: Bearer " + wide(bearer) + L"\r\n";
    bool sent = false;
    if (req &&
        (sent = WinHttpSendRequest(req, headers.c_str(), static_cast<DWORD>(-1L),
                                   json_body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(json_body.data()),
                                   static_cast<DWORD>(json_body.size()), static_cast<DWORD>(json_body.size()), 0) != FALSE) &&
        WinHttpReceiveResponse(req, nullptr)) {
        DWORD code = 0, len = sizeof code;
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code,
                            &len, WINHTTP_NO_HEADER_INDEX);
        status = static_cast<int>(code);
        if (auth_token) {
            wchar_t value[1024]{};
            DWORD size = sizeof value;
            if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CUSTOM, L"set-auth-token", value, &size, WINHTTP_NO_HEADER_INDEX))
                *auth_token = utf8(value);
        }
        ok = true;
        for (;;) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(req, &avail)) {
                ok = false;
                error = std::string(what) + " response was interrupted";
                break;
            }
            if (!avail) break;
            if (body.size() + avail > limit) {
                ok = false;
                error = std::string(what) + " response is larger than expected";
                break;
            }
            std::string chunk(avail, '\0');
            DWORD n = 0;
            if (!WinHttpReadData(req, chunk.data(), avail, &n) || !n) {
                ok = false;
                error = std::string(what) + " response was interrupted";
                break;
            }
            body.append(chunk.data(), n);
        }
    } else {
        const DWORD e = GetLastError();
        // A join's ticket has its own second request (admission::retry_ticket) inside its controller's wait.
        if (!loopback && !url.ends_with("/v1/join-token") &&
            sixm::launcher::net::once_more(attempt, e, sent, method == "GET", GetTickCount64() - began)) {
            if (req) WinHttpCloseHandle(req);
            if (conn) WinHttpCloseHandle(conn);
            WinHttpCloseHandle(session);
            sixm::launcher::net::Failure second;
            const bool answered = http_request_now(method, url, json_body, bearer, what, status, body, error, auth_token, limit,
                                                   failure ? &second : nullptr, attempt + 1);
            if (failure) *failure = second;
            return answered;
        }
        if (failure) failure->error = e;
        const std::string w = what;
        error = e == ERROR_WINHTTP_CANNOT_CONNECT      ? "the " + w + " is not reachable"
                : e == ERROR_WINHTTP_TIMEOUT           ? "the " + w + " did not answer in time"
                : e == ERROR_WINHTTP_NAME_NOT_RESOLVED ? "the " + w + "'s host name was not found"
                                                       : w + " request failed (WinHTTP error " + std::to_string(e) + ")";
    }
    if (req) WinHttpCloseHandle(req);
    if (conn) WinHttpCloseHandle(conn);
    WinHttpCloseHandle(session);
    return ok;
}

/// The same, but closing SixM does not wait for it (closing.hpp).
bool http_request(const std::string& method, const std::string& url, const std::string& json_body, const std::string& bearer,
                  const char* what, int& status, std::string& body, std::string& error, std::string* auth_token,
                  std::size_t limit = 2u << 20, sixm::launcher::net::Failure* failure = nullptr) {
    struct Answer {
        bool ok = false;
        int status = 0;
        std::string body, error, auth_token;
        sixm::launcher::net::Failure failure;
    };
    auto answer = sixm::launcher::closing::wait([method, url, json_body, bearer, what, limit] {
        Answer a;
        a.ok = http_request_now(method, url, json_body, bearer, what, a.status, a.body, a.error, &a.auth_token, limit, &a.failure);
        return a;
    });
    if (!answer) return error = "SixM is closing", false;
    status = answer->status;
    body = std::move(answer->body);
    if (!answer->error.empty()) error = std::move(answer->error);
    if (auth_token && !answer->auth_token.empty()) *auth_token = std::move(answer->auth_token);
    if (failure) *failure = answer->failure;
    return answer->ok;
}

bool http_get(const std::string& url, const std::string& bearer, int& status, std::string& body, std::string& error) {
    return http_request("GET", url, "", bearer, "directory", status, body, error, nullptr);
}

/// How long a TCP connection to host:port takes, in ms; nothing when it does not open within 1.5 s.
std::optional<int> tcp_ms(const std::string& host, int port) {
    std::optional<int> ms;
    addrinfo hints{};
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_family = AF_UNSPEC;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) == 0 && res) {
        SOCKET sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (sock != INVALID_SOCKET) {
            u_long nb = 1;
            ioctlsocket(sock, FIONBIO, &nb);
            const auto c0 = Clock::now();
            ::connect(sock, res->ai_addr, static_cast<int>(res->ai_addrlen));
            fd_set wr, ex;
            FD_ZERO(&wr);
            FD_ZERO(&ex);
            FD_SET(sock, &wr);
            FD_SET(sock, &ex);
            timeval tv{1, 500000};
            if (select(0, nullptr, &wr, &ex, &tv) > 0 && FD_ISSET(sock, &wr) && !FD_ISSET(sock, &ex))
                ms = std::max(1, static_cast<int>(
                                     std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - c0).count() /
                                     1000));
            closesocket(sock);
        }
        freeaddrinfo(res);
    }
    return ms;
}

/// Last JSON object line of a client's output with the given event, if any.
std::optional<Value> find_event(const std::string& out, const std::string& event) {
    std::optional<Value> found;
    std::size_t start = 0;
    while (start < out.size()) {
        std::size_t nl = out.find('\n', start);
        if (nl == std::string::npos) nl = out.size();
        std::string line = out.substr(start, nl - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line.front() == '{')
            if (auto v = ui::json::parse(line); v && v->is_object() && v->get_string("event") == event) found = std::move(v.value());
        start = nl + 1;
    }
    return found;
}

std::int64_t unix_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// ---- Child ---------------------------------------------------------------------------------

Child::~Child() { kill(); }

bool Child::start(const fs::path& exe, const std::wstring& args, LineFn on_line, ExitFn on_exit, std::string& error) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE out_r = nullptr, out_w = nullptr, err_r = nullptr, err_w = nullptr, in_r = nullptr, in_w = nullptr;
    if (!CreatePipe(&out_r, &out_w, &sa, 0) || !CreatePipe(&err_r, &err_w, &sa, 0) || !CreatePipe(&in_r, &in_w, &sa, 0)) {
        error = "cannot create pipes";
        return false;
    }
    SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0);
    stdin_ = in_w;

    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<unsigned char> buf(size);
    auto* attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buf.data());
    InitializeProcThreadAttributeList(attrs, 1, 0, &size);
    HANDLE inherit[] = {out_w, err_w, in_r}; // only these handles reach the child
    UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof inherit, nullptr, nullptr);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdOutput = out_w;
    si.StartupInfo.hStdError = err_w;
    si.StartupInfo.hStdInput = in_r;
    si.lpAttributeList = attrs;
    std::wstring cmd = L"\"" + exe.wstring() + L"\" " + args;
    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                                   EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP | CREATE_SUSPENDED, nullptr,
                                   exe.parent_path().c_str(), &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(attrs);
    CloseHandle(out_w);
    CloseHandle(err_w);
    CloseHandle(in_r);
    if (!ok) {
        error = "cannot start " + utf8(exe.filename().wstring()) + " (error " + std::to_string(GetLastError()) + ")";
        CloseHandle(out_r);
        CloseHandle(err_r);
        CloseHandle(stdin_);
        stdin_ = nullptr;
        return false;
    }
    // Kill-on-close job: the child never outlives the launcher.
    job_ = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim{};
    lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job_ || !SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &lim, sizeof lim) ||
        !AssignProcessToJobObject(job_, pi.hProcess) || ResumeThread(pi.hThread) == static_cast<DWORD>(-1)) {
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CloseHandle(out_r);
        CloseHandle(err_r);
        CloseHandle(stdin_);
        stdin_ = nullptr;
        if (job_) CloseHandle(job_);
        job_ = nullptr;
        error = "Cannot establish process cleanup for the selected runtime.";
        return false;
    }
    CloseHandle(pi.hThread);
    process_ = pi.hProcess;
    pid_ = pi.dwProcessId;
    auto reader = [on_line](HANDLE h, bool is_err) {
        std::string pending;
        char chunk[4096];
        DWORD n = 0;
        while (ReadFile(h, chunk, sizeof chunk, &n, nullptr) && n) {
            // Out of memory (or any other exception) loses this chunk, never the reader: an exception leaving a
            // std::thread ends the process, and a reader that stops would leave the child stuck on a full pipe.
            try {
                pending.append(chunk, n);
                std::size_t nl;
                while ((nl = pending.find('\n')) != std::string::npos) {
                    std::string line = pending.substr(0, nl);
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    pending.erase(0, nl + 1);
                    if (line.size() > 8192) line.resize(8192);
                    on_line(is_err, std::move(line));
                }
                if (pending.size() > 65536) pending.clear(); // never an unbounded line
            } catch (...) {
                pending.clear();
            }
        }
        try {
            if (!pending.empty()) on_line(is_err, pending);
        } catch (...) {
        }
        CloseHandle(h);
    };
    out_ = std::thread(reader, out_r, false);
    err_ = std::thread(reader, err_r, true);
    HANDLE p = process_;
    on_exit_ = on_exit;
    waiter_ = std::thread([this, p, on_exit] {
        WaitForSingleObject(p, INFINITE);
        DWORD code = 0;
        GetExitCodeProcess(p, &code);
        // Close descendant-held pipes even if the controller crashed before cleanup.
        TerminateJobObject(job_, 1);
        // Output readers finish when the pipes close; report the exit after them.
        if (out_.joinable()) out_.join();
        if (err_.joinable()) err_.join();
        exit_code_ = code;
        exited_.store(true);
        // Never out of the thread (that would end the launcher). Should posting the exit fail, the launcher would never
        // hear of it: exit_lost() says so, and Backend::tick_once hands it over again (redeliver_exit).
        try {
            on_exit(code);
        } catch (...) {
            exit_lost_.store(true);
        }
    });
    return true;
}

bool Child::redeliver_exit() {
    if (!exit_lost_.load() || !on_exit_) return false;
    try {
        on_exit_(exit_code_);
    } catch (...) {
        return false; // still lost: the next tick tries again
    }
    exit_lost_.store(false);
    return true;
}

bool Child::write_line(const std::string& line) {
    if (!stdin_) return false;
    const std::string data = line + "\n";
    DWORD n = 0;
    return WriteFile(stdin_, data.data(), static_cast<DWORD>(data.size()), &n, nullptr) && n == data.size();
}

namespace {
// The launcher never acts on Ctrl+C itself. Events reach every process attached to a console
// asynchronously, so this must stay installed for good; a handler routine (unlike the
// "ignore" flag) is not inherited, so SixM's programs still stop on Ctrl+C.
BOOL WINAPI ignore_ctrl(DWORD type) { return type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT; }
}

bool Child::interrupt() {
    if (!process_ || exited_.load()) return false;
    static const bool installed = SetConsoleCtrlHandler(ignore_ctrl, TRUE) != FALSE;
    (void)installed;
    // Deliver Ctrl+C to the child's own hidden console: detach from any console we have (a
    // terminal the launcher was started from), attach to the child's, send, and come back.
    const bool had_console = GetConsoleCP() != 0; // attached to the terminal it was started from
    FreeConsole();
    bool sent = false;
    if (AttachConsole(pid_)) {
        // Ctrl+Break to the child's own process group: always delivered (Ctrl+C can be
        // inherited as "ignored"), and never to the launcher itself.
        sent = GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, pid_) != FALSE;
        FreeConsole();
    }
    if (had_console && AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
        freopen_s(&f, "CONOUT$", "w", stderr);
    }
    return sent;
}

void Child::terminate_after(std::chrono::milliseconds delay) {
    if (!process_ || exited_.load()) return;
    HANDLE dup = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), job_, GetCurrentProcess(), &dup, JOB_OBJECT_TERMINATE,
                         FALSE, 0))
        return;
    HANDLE proc = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), process_, GetCurrentProcess(), &proc, SYNCHRONIZE, FALSE, 0)) {
        CloseHandle(dup);
        return;
    }
    std::thread([dup, proc, delay] {
        if (WaitForSingleObject(proc, static_cast<DWORD>(delay.count())) == WAIT_TIMEOUT) TerminateJobObject(dup, 1);
        CloseHandle(proc);
        CloseHandle(dup);
    }).detach();
}

void Child::finish_within(std::chrono::milliseconds timeout) {
    if (process_ && WaitForSingleObject(process_, static_cast<DWORD>(timeout.count())) != WAIT_OBJECT_0)
        TerminateJobObject(job_, 1);
    join();
}

void Child::kill() {
    if (job_ && !exited_.load()) TerminateJobObject(job_, 1);
    join();
}

void Child::join() {
    if (waiter_.joinable()) waiter_.join();
    if (out_.joinable()) out_.join();
    if (err_.joinable()) err_.join();
    if (stdin_) CloseHandle(stdin_);
    stdin_ = nullptr;
    if (process_) CloseHandle(process_);
    if (job_) CloseHandle(job_);
    process_ = job_ = nullptr;
}

namespace {

#ifdef SIXM_CONTROLLER_SHA256
constexpr RuntimePin runtime_pins[] = {
    {L"Private-Pair.ps1", SIXM_CONTROLLER_SHA256},
#include "runtime-pins.inc"
};
#endif



#ifdef SIXM_CONTROLLER_SHA256
bool lock_runtime_files(const fs::path& directory, std::vector<HANDLE>& locked, PinFailure* failure = nullptr) {
    return lock_pins(directory, runtime_pins, locked, failure);
}
#endif
}

// ---- Backend: state ------------------------------------------------------------------------

Backend::Backend(ui::Host& host, HWND window, fs::path profile_dir, fs::path exe_dir, std::string development_profile, bool overlay, bool selftest,
                 bool manages_startup)
    : host_(host), window_(window), profile_dir_(std::move(profile_dir)), exe_dir_(std::move(exe_dir)), development_profile_(std::move(development_profile)), overlay_(overlay),
      manages_startup_(manages_startup && !selftest) {
    selftest_ = selftest;
    sixm::launcher::closing::open();
    if (selftest) folder_reply_ = std::chrono::seconds(5); // the steps read the answer, not "checking"
#ifdef SIXM_CONTROLLER_SHA256
    {
        PinFailure failure;
        runtime_trusted_ = lock_runtime_files(exe_dir_, runtime_files_, &failure);
        if (!runtime_trusted_) {
            runtime_failed_file_ = failure.file;
            runtime_problem_ = pin_failure_text(failure);
        }
    }
    // The release table SixM ships (verified and held open above): new LarpCity and VODKA releases need no launcher change.
    if (runtime_trusted_) load_releases(exe_dir_ / L"hosts" / L"host-profiles.json");
#endif
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    seed_servers();
    load();
    apply_startup();
    apply_presence();
    apply_map_tab();
    if constexpr (SERVICE_HAS_OFFICIAL_SERVER) {
        if (last_server_.empty() && find(official_server.id)) last_server_ = official_server.id;
    }
    gfx::load(gfx_, profile_dir_ / L"graphics.json"); // B011
    mods::load(mods_, profile_dir_ / L"mods" / L"library.json"); // C017
    if (!gfx_.load_error.empty()) log("graphics", gfx_.load_error + " The file was left unchanged.");
    if (settings_.sixm_root.empty()) settings_.sixm_root = detect_sixm_root(exe_dir_);
    for (int i = 0; i < 4; ++i) pingers_.emplace_back([this] { pinger_loop(); });
    account_load_token();
    accounts_load();
    account_refresh();
    log("launcher", "started; profile " + utf8(profile_dir_.wstring()));
    if (!is_runtime_package() && settings_.developer_mode && settings_.auto_start_local) {
        std::string msg;
        if (!start_local(msg)) log("launcher", "auto-start of the local test server failed: " + msg);
    }
}

Backend::~Backend() { shutdown(); }

std::filesystem::path Backend::hosts_root() const {
    return settings_.hosts_dir.empty() ? profile_dir_ / L"hosts" : fs::path(settings_.hosts_dir);
}

const char* Backend::busy_reason() const {
    if (storage_moving_) return "setup";
    if (setup_child_) return "setup";
    if ((client_ && client_->running()) || conn_.state == "launching" || conn_.state == "handshaking" ||
        conn_.state == "connected" || conn_.state == "disconnecting")
        return "game";
    // 0.2.43 audit: after Leave Online (or Play offline) the game stays open with no session. An update installed then
    // replaced SixM's modules under it, and the next Join failed with "Wrong host module". The game counts as busy.
    if (server_ && server_->running()) return "server";
    if (prepared_game_running()) return "game_open";  // no session: quitting SixM leaves it open, but updates wait for it
    return nullptr;
}

bool Backend::prepared_game_running() const {
    if (selftest_game_running_) return true;
    std::error_code ec;
    for (const auto& i : installs_) {
        if (!larp_family(i.host) || !development_profile_.empty()) continue;
        const auto root = hosts_root() / wide(i.id);
        if (!fs::is_directory(root / L"Larp" / L"bin", ec)) continue;
        if (find_process_in(root, L"larp.exe") || find_process_in(root, L"vodka.exe")) return true;
    }
    return false;
}

std::filesystem::path Backend::install_root() const {
    const auto dir = exe_dir_.lexically_normal();
    const auto name = dir.filename().wstring();
    std::error_code ec;
    if (name.rfind(L"release-", 0) != 0 || !fs::is_regular_file(dir.parent_path() / L"sixm.exe", ec)) return {};
    return dir.parent_path();
}

std::string Backend::runtime_problem() const {
    if (runtime_trusted_) return {};
    return runtime_problem_.empty() ? std::string("SixM's own files could not be checked. Allow SixM in your antivirus, then choose Repair SixM.")
                                    : runtime_problem_;
}

bool Backend::window_shown() const { return IsWindowVisible(window_) && !IsIconic(window_); }

void Backend::shutdown() {
    if (!alive_->exchange(false)) return;
    sixm::launcher::closing::begin();
    {
        std::lock_guard lock(ping_m_);
        ping_stop_ = true;
    }
    ping_cv_.notify_all();
    for (auto& t : pingers_)
        if (t.joinable()) t.join();
    browser_stop();
    for (auto& t : browser_retired_)
        if (t.joinable()) t.join();
#ifdef SIXM_CONTROLLER_SHA256
    if (client_ && !cancel_file_.empty()) {
        client_->write_line("");
        std::ofstream(cancel_file_, std::ios::binary).close();
        client_->finish_within(runtime_cleanup_timeout);
        std::error_code ec;
        fs::remove(cancel_file_, ec);
    }
#endif
    if (client_) client_->kill();
    if (setup_child_) setup_child_->kill();
    if (server_) server_->kill();
    client_.reset();
    server_.reset();
    for (HANDLE file : runtime_files_) CloseHandle(file);
    runtime_files_.clear();
    save();
    WSACleanup();
}

void Backend::seed_servers() {
#if !SIXM_STAGING_ACCOUNTS
    if (is_runtime_package() && development_profile_.empty() && !selftest_) {
        Server online;
        online.id = official_server.id;
        online.source = "official";
        online.name = official_server.name;
        online.host = official_server.host;
        online.port = official_server.port;
        online.mode = official_server.mode;
        online.directory_pin = official_server.pin;
        if constexpr (SERVICE_HAS_OFFICIAL_SERVER) servers_.push_back(online);
        // One official server: SixM Online (freeroam). The older Official Freeroam server (:30121) stays
        // running as a development environment but is no longer listed to players.
    }
#endif
    Server local;
    local.id = "local";
    local.source = "local";
    local.name = is_runtime_package() ? "Local freeroam server" : "SixM Test Server";
    local.host = "127.0.0.1";
    local.region = "This PC";
    local.mode = "Test";
    local.tags = {"test"};
    local.description = is_runtime_package() ? "A private freeroam server provisioned on this PC. See START-HERE.md for hosting." : "SixM's dedicated test server on this computer, started from Developer.";
    local.version = "";
    servers_.push_back(local);
    // Sample listings: invented, labelled, never connectable. Developer mode only, to see
    // the browser with many servers before a directory has any.
    struct Dev {
        const char *name, *region, *mode, *desc;
        int players, max, ping;
        std::vector<std::string> tags;
    };
    const Dev dev[] = {
        {"Harbor Lights Roleplay", "EU West", "Roleplay", "Serious roleplay with player-run businesses and a slow economy.", 184, 256, 34, {"roleplay", "economy"}},
        {"Sunset Strip Racing", "EU West", "Racing", "Street circuits every 20 minutes; tuning shops and leaderboards.", 61, 128, 29, {"racing", "events"}},
        {"Linden Freeroam", "NA East", "Freeroam", "No rules beyond respect. Drop in, drive around.", 212, 256, 98, {"freeroam", "casual"}},
        {"Quarry Road Survival", "NA West", "Survival", "Scavenge, build and hold the quarry.", 37, 64, 151, {"survival"}},
        {"Orchard Bay Community", "EU Central", "Roleplay", "Community-run city with weekly events.", 96, 128, 41, {"roleplay", "community"}},
        {"Route 9 Drift Club", "Asia", "Racing", "Drift lines, tandem battles and a custom garage.", 12, 48, 233, {"racing", "drift"}},
    };
    int n = 1;
    for (const auto& d : dev) {
        Server s;
        s.id = "dev-" + std::to_string(n++);
        s.source = "dev";
        s.name = d.name;
        s.host = "dev.invalid";
        s.region = d.region;
        s.mode = d.mode;
        s.tags = d.tags;
        s.description = d.desc;
        s.version = "sample data";
        s.players = d.players;
        s.max_players = d.max;
        s.ping_ms = d.ping;
        s.reach = "dev";
        s.measured_by = "dev";
        servers_.push_back(s);
    }
}

void Backend::load() {
    std::ifstream f(profile_dir_ / L"launcher.json", std::ios::binary);
    if (!f) return;
    std::stringstream ss;
    ss << f.rdbuf();
    auto v = ui::json::parse(ss.str());
    if (!v || !v->is_object()) {
        log("launcher", "settings file unreadable; using defaults");
        return;
    }
    const Value& d = v.value();
    kept_.read(d);
    if (const Value* s = d.find("settings"); s && s->is_object()) {
        settings_.sixm_root = wide(s->get_string("sixm_root"));
        settings_.adapter = s->get_string("adapter", "marker") == "limited" ? "limited" : "marker";
        settings_.session_minutes = static_cast<int>(std::clamp<std::int64_t>(s->get_int("session_minutes", 60), 1, 60));
        settings_.local_port = static_cast<int>(std::clamp<std::int64_t>(s->get_int("local_port", 30120), 1, 65535));
        settings_.local_hz = static_cast<int>(std::clamp<std::int64_t>(s->get_int("local_hz", 20), 10, 120));
        settings_.auto_start_local = s->get_bool("auto_start_local");
        settings_.refresh_seconds = static_cast<int>(std::clamp<std::int64_t>(s->get_int("refresh_seconds", 30), 0, 600));
        settings_.developer_mode = s->get_bool("developer_mode");
        settings_.show_dev_listings = s->get_bool("show_dev_listings");
        settings_.reduce_motion = s->get_bool("reduce_motion");
        settings_.play_reports = s->get_bool("play_reports", true);
        settings_.start_with_windows = s->get_bool("start_with_windows", true);
        settings_.discord_presence = s->get_bool("discord_presence", true);
        settings_.map_tab = s->get_bool("map_tab", true);
        settings_.creator_tip = s->get_bool("creator_tip", true);
        settings_.language = s->get_string("language").substr(0, 8);
        if (const std::wstring dir = wide(s->get_string("hosts_dir")); !dir.empty() && fs::path(dir).is_absolute())
            settings_.hosts_dir = fs::path(dir).lexically_normal().wstring();
        const std::string url = s->get_string("directory_url");
        if (url.empty() || valid_directory_url(url)) settings_.directory_url = url;
        const std::string token = s->get_string("directory_token");
        if (token.empty() || valid_token(token)) settings_.directory_token = token;
        const std::string account_url = s->get_string("account_url");
        if (account_url.empty() || valid_directory_url(account_url)) settings_.account_url = account_url;
        const std::string login = s->get_string("login");
        if (login.empty() || valid_login(login)) settings_.login = login;
    }
    if (const Value* lk = d.find("look"); lk && lk->is_object()) {
        const std::string m = lk->get_string("model");
        if (valid_look_model(m)) {
            look_model_ = m;
            look_serial_ = lk->get_int("serial", 0);
            look_shape_ = m.empty() ? sixm::launcher::LookShape{} : sixm::launcher::look_shape_of(lk);
            look_outfit_ = m.empty() ? std::string() : sixm::launcher::look_outfit_of(lk->find("outfit"));
            look_pieces_ = m.empty() ? decltype(look_pieces_){} : sixm::launcher::look_pieces_of(lk->find("pieces"));
            look_ink_ = m.empty() ? decltype(look_ink_){} : sixm::launcher::look_ink_of(lk->find("ink"));
        }
    }
    if (const Value* fav = d.find("favourites"); fav && fav->is_array())
        for (const auto& id : fav->as_array())
            if (id.is_string() && favourites_.size() < 256) favourites_.push_back(id.as_string());
    if (const Value* pins = d.find("pins"); pins && pins->is_object())
        for (const auto& [k, pv] : pins->as_object())
            if (pv.is_string() && valid_pin(pv.as_string()) && k.size() < 300 && pins_.size() < 500) pins_[k] = pv.as_string();
    if (const Value* rec = d.find("recent"); rec && rec->is_array())
        for (const auto& id : rec->as_array())
            if (id.is_string() && recent_.size() < 6) recent_.push_back(id.as_string());
    std::map<std::string, std::string> aliases;
    if (const Value* cs = d.find("custom"); cs && cs->is_array()) {
        for (const auto& c : cs->as_array()) {
            if (!c.is_object() || servers_.size() > 300) continue;
            Server s;
            s.id = c.get_string("id");
            s.name = trim_name(c.get_string("name"), 64);
            s.host = c.get_string("host");
            s.port = static_cast<int>(c.get_int("port", 30120));
            if (s.id.rfind("custom-", 0) != 0 || !valid_host(s.host) || s.port < 1 || s.port > 65535) continue;
            const auto official = std::find_if(servers_.begin(), servers_.end(), [&](const Server& trusted) {
                return trusted.source == "official" && trusted.host == s.host && trusted.port == s.port;
            });
            if (official != servers_.end()) {
                const auto key = pins_.find(pin_key(s));
                if (key == pins_.end() || key->second == official->directory_pin) {
                    aliases[s.id] = official->id;
                    continue;
                }
            }
            s.source = "custom";
            s.region = "";
            s.mode = "";
            s.description = "";
            servers_.push_back(s);
            next_custom_ = std::max(next_custom_, std::atoi(s.id.c_str() + 7) + 1);
        }
    }
    last_server_ = d.get_string("last_server");
    if (!aliases.empty()) {
        const auto remap = [&](std::vector<std::string>& ids) {
            std::vector<std::string> unique;
            for (const auto& id : ids) {
                const auto match = aliases.find(id);
                const auto& canonical = match == aliases.end() ? id : match->second;
                if (std::find(unique.begin(), unique.end(), canonical) == unique.end()) unique.push_back(canonical);
            }
            ids = std::move(unique);
        };
        remap(favourites_);
        remap(recent_);
        if (const auto match = aliases.find(last_server_); match != aliases.end()) last_server_ = match->second;
    }
    if (const Value* in = d.find("installs"); in && in->is_array()) {
        for (const auto& e : in->as_array()) {
            if (!e.is_object() || installs_.size() >= 32) continue;
            InstallProfile p;
            p.id = e.get_string("id");
            p.name = trim_name(e.get_string("name"), 40);
            p.host = e.get_string("host");
            p.rdna = e.get_bool("rdna");
            p.custom_name = trim_name(e.get_string("custom_name"), 40);
            p.host_dir = wide(e.get_string("host_dir"));
            p.game_dir = wide(e.get_string("game_dir"));
            p.source_dir = wide(e.get_string("source_dir"));
            // B011 fields (absent in older profiles: the default preset, no overrides, never launched).
            p.graphics_preset = e.get_string("graphics_preset");
            if (p.graphics_preset.size() > 24) p.graphics_preset.clear();
            if (const Value* g = e.find("graphics_overrides")) {
                std::string why;
                if (!gfx::parse_values(*g, p.graphics_overrides, why)) p.graphics_overrides.clear();
            }
            p.last_launch = e.get_int("last_launch");
            p.created = e.get_int("created");
            p.graphics_pending = e.get_bool("graphics_pending");
            // 0.2.41 graphics card: "auto" or a card id (gpu_choice.hpp); anything else is Automatic.
            p.gpu = e.get_string("gpu", gpu::kAutomatic);
            if (p.gpu.empty() || p.gpu.size() > 40 || p.gpu.find_first_not_of("0123456789abcdefuto-") != std::string::npos) p.gpu = gpu::kAutomatic;
            p.gpu_exe = gpu::exe_value_name(wide(e.get_string("gpu_exe")));
            // The id names folders under the profile (hosts\, graphics\): digits only after "install-".
            if (p.id.rfind("install-", 0) != 0 || p.id.size() < 9 || p.id.size() > 16 ||
                p.id.find_first_not_of("0123456789", 8) != std::string::npos) continue;
            // 0.2.41: VODKA RDNA is prepared and started through the VODKA host profile (an AMD fork with VODKA's files).
            if (p.host == "vodka-rdna") { p.host = "vodka"; p.rdna = true; }
            if (p.host != "vodka") p.rdna = false;
            // Also the ports a launcher before 0.2.48 only named, to say that they could not join.
            p.other = e.get_bool("other");
            if (sixm::launcher::hosts::other_port(p.host)) { p.host = "vodka"; p.other = true; }
            if (p.host != "vodka") p.other = false;
            if (p.other) p.rdna = false;
            p.lmb = e.get_bool("lmb");
            if (p.host == "larp-more-better") { p.host = "larp-amd"; p.lmb = true; }
            if (p.host != "larp-amd") p.lmb = false;
            if (!host_kind(p.host)) continue;
            installs_.push_back(p);
            next_install_ = std::max(next_install_, std::atoi(p.id.c_str() + 8) + 1);
        }
    }
    // B011: ids are never reused, so records kept for a removed installation never meet a new one.
    next_install_ = std::max<int>(next_install_, static_cast<int>(std::clamp<std::int64_t>(d.get_int("next_install", 1), 1, 1000000)));
    active_install_ = d.get_string("active_install");
    if (!find_install(active_install_)) active_install_ = installs_.empty() ? std::string() : installs_.front().id;
}

// ---- Character (the launcher's creator) -------------------------------------------------------------------------------
namespace {
fs::path look_file(const fs::path& host_dir) { return host_dir.parent_path() / L"sixm-look.json"; }
}
// Only a copy the launcher prepared has a host profile folder of its own. An unprepared installation's host_dir is the
// player's own LarpCity or VODKA folder, whose parent may be their Desktop or a drive root: never read or write there.
bool Backend::look_target(const InstallProfile& p) const {
    if (p.host_dir.empty() || !larp_family(p.host)) return false;
    return development_profile_.empty() ? owns_prepared_install(p, p.host_dir) : prepared_larp(p.host_dir);
}
// The look as launcher.json keeps it and launcher.look answers: {model, serial, fat, muscle, type?, parts?, face?, outfit,
// pieces, ink}.
ui::json::Value Backend::look_json() const {
    auto o = sixm::launcher::look_shape_json(look_shape_).as_object();
    o.insert(o.begin(), {{"model", ui::json::Value(look_model_)}, {"serial", ui::json::Value(look_serial_)}});
    o.emplace_back("outfit", ui::json::Value(look_outfit_));
    o.emplace_back("pieces", sixm::launcher::look_pieces_json(look_pieces_));
    o.emplace_back("ink", sixm::launcher::look_ink_json(look_ink_));
    return ui::json::Value(std::move(o));
}
// The newest look among the launcher's own and each prepared copy's sixm-look.json (the game writes it when the player
// saves in the F8 creator).
void Backend::look_sync() {
    bool changed = false;
    for (const auto& p : installs_) {
        if (!look_target(p)) continue;
        std::ifstream f(look_file(p.host_dir), std::ios::binary);
        if (!f) continue;
        std::stringstream ss;
        ss << f.rdbuf();
        const auto v = ui::json::parse(ss.str());
        if (!v || !v->is_object() || v->get_string("schema") != "sixm.look.v1") continue;
        const std::string m = v->get_string("model");
        const std::int64_t serial = v->get_int("serial", 0);
        if (valid_look_model(m) && serial > look_serial_) {
            look_model_ = m;
            look_serial_ = serial;
            // A file without a shape (a game from before body shape) is the person's own body.
            look_shape_ = m.empty() ? sixm::launcher::LookShape{} : sixm::launcher::look_shape_of(v->find("shape"));
            // A file without an outfit (a game from before 0.2.40) has none: the game dresses the person as it picks.
            look_outfit_ = m.empty() ? std::string() : sixm::launcher::look_outfit_of(v->find("outfit"));
            // A file without pieces or ink (a game from before 0.2.41.7) has none: the person's own clothes.
            look_pieces_ = m.empty() ? decltype(look_pieces_){} : sixm::launcher::look_pieces_of(v->find("pieces"));
            look_ink_ = m.empty() ? decltype(look_ink_){} : sixm::launcher::look_ink_of(v->find("ink"));
            changed = true;
        }
    }
    if (changed) save();
}
void Backend::look_write_all() const {
    if (!look_serial_) return;
    Value doc = obj({{"schema", "sixm.look.v1"}, {"model", look_model_},
                     {"shape", sixm::launcher::look_shape_json(look_shape_)},
                     {"serial", look_serial_}, {"source", "launcher"}});
    if (!look_outfit_.empty()) doc.as_object().emplace_back("outfit", Value(look_outfit_));
    if (!look_pieces_.empty()) doc.as_object().emplace_back("pieces", sixm::launcher::look_pieces_json(look_pieces_));
    if (!look_ink_.empty()) doc.as_object().emplace_back("ink", sixm::launcher::look_ink_json(look_ink_));
    const std::string text = ui::json::serialize(doc);
    for (const auto& p : installs_) {
        if (!look_target(p)) continue;
        const fs::path dest = look_file(p.host_dir);
        std::error_code ec;
        if (!fs::exists(dest.parent_path(), ec)) continue;
        const fs::path tmp = dest.parent_path() / (L"sixm-look.json." + std::to_wstring(GetCurrentProcessId()) + L".tmp");
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            f << text;
            if (!f) continue;
        }
        fs::rename(tmp, dest, ec);
    }
}

// Start with Windows: the installed launcher (<install>\release-*\sixm_launcher.exe beside <install>\sixm.exe) is put
// in HKCU\...\Run as "sixm.exe --background" (startup_entry.hpp): at sign-in SixM opens in the tray, checks for updates
// and can notify. On by default: a new installation gets it at its first start, an existing one at its first start
// after an update, and an "off" the player chose stays off.
// A development build (no sixm.exe beside its folder) never touches it, and neither does any run that is not the
// player's own interactive launch (--profile, --screenshot, --offscreen, --selftest, development profiles): those runs
// have their own settings and must not re-add an entry the player turned off, or point it at a QA copy.
void Backend::apply_startup() {
    if (!manages_startup_) return;
    fs::path root = exe_dir_;
    if (root.filename().wstring().rfind(L"release-", 0) == 0) root = root.parent_path();
    const fs::path stub = root / L"sixm.exe";
    std::error_code ec;
    if (!fs::exists(stub, ec)) return;
    if (!sixm::launcher::apply_startup_entry(HKEY_CURRENT_USER, stub, settings_.start_with_windows))
        log("launcher", std::string("Start with Windows could not be ") + (settings_.start_with_windows ? "turned on." : "turned off."));
}

// A setting another SixM program reads: %LOCALAPPDATA%\SixM\<name>, "enabled = false" turns it off and anything else is on.
//   presence.cfg  sixm-client's Discord Rich Presence (client/discord_presence.hpp)
//   map.cfg       the Online tab in the game's map (Install-GameContent.ps1 Test-SixmMapOn, at the next start of the game)
// Like Start with Windows, only the player's own interactive launcher writes them, never a self-test, QA or development
// profile.
void Backend::apply_switch(const wchar_t* name, const char* what, bool on) {
    if (!manages_startup_) return;
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)) || !local) {
        if (local) CoTaskMemFree(local);
        return;
    }
    const fs::path dir = fs::path(local) / L"" SERVICE_FOLDER;
    CoTaskMemFree(local);
    std::error_code ec;
    fs::create_directories(dir, ec);
    // Written beside it and moved into place, so nobody reads a half-written file (an empty one means on).
    const fs::path file = dir / name, part = dir / (std::wstring(name) + L".part");
    bool ok = false;
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out << "# SixM " << what << " (launcher Settings)\n"
            << "enabled = " << (on ? "true" : "false") << "\n";
        ok = static_cast<bool>(out.flush());
    }
    ok = ok && MoveFileExW(part.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) {
        fs::remove(part, ec);
        log("launcher", std::string("The ") + what + " setting could not be saved.");
    }
}

void Backend::apply_presence() { apply_switch(L"presence.cfg", "Discord status", settings_.discord_presence); }
void Backend::apply_map_tab() { apply_switch(L"map.cfg", "Online map list", settings_.map_tab); }

bool Backend::save() const {
    std::error_code ec;
    fs::create_directories(profile_dir_, ec);
    Value custom = Value::array();
    for (const auto& s : servers_)
        if (s.source == "custom") custom.push(obj({{"id", s.id}, {"name", s.name}, {"host", s.host}, {"port", s.port}}));
    Value fav = Value::array();
    for (const auto& id : favourites_) fav.push(id);
    Value rec = Value::array();
    for (const auto& id : recent_) rec.push(id);
    Value pins = Value::object();
    for (const auto& [k, v] : pins_) pins.set(k, v);
    Value installs = Value::array();
    for (const auto& p : installs_)
        installs.push(obj({{"id", p.id}, {"name", p.name}, {"host", p.host}, {"custom_name", p.custom_name},
                           {"host_dir", utf8(p.host_dir)}, {"game_dir", utf8(p.game_dir)}, {"source_dir", utf8(p.source_dir)},
                           {"graphics_preset", p.graphics_preset}, {"graphics_overrides", gfx::values_json(p.graphics_overrides)},
                           {"graphics_pending", p.graphics_pending}, {"last_launch", p.last_launch}, {"created", p.created},
                           {"gpu", p.gpu}, {"gpu_exe", utf8(p.gpu_exe)}, {"rdna", p.rdna}, {"lmb", p.lmb}, {"other", p.other}}));
    const Value doc = obj({{"schema", 1}, {"settings", settings_json()}, {"favourites", fav}, {"recent", rec},
                           {"custom", custom}, {"last_server", last_server_}, {"installs", installs}, {"active_install", active_install_}, {"next_install", next_install_},
                           {"pins", pins}, {"look", look_json()}, {"stream_answers", kept_.answers_json()}});
    const fs::path tmp = profile_dir_ / (L"launcher.json." + std::to_wstring(GetCurrentProcessId()) + L".tmp");
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f << ui::json::serialize(doc);
        f.close();
        if (!f) return false;
    }
    fs::rename(tmp, profile_dir_ / L"launcher.json", ec); // atomic replace
    return !ec;
}

fs::path Backend::client_exe() const {
#ifdef SIXM_CONTROLLER_SHA256
    return runtime_trusted_ ? exe_dir_ / L"sixm-client.exe" : fs::path();
#else
    return sixm_program(settings_.sixm_root, L"client", L"sixm-client.exe");
#endif
}
fs::path Backend::server_exe() const {
    if (is_runtime_package()) return runtime_trusted_ ? exe_dir_ / L"sixm-server.exe" : fs::path();
    return sixm_program(settings_.sixm_root, L"server", L"sixm-server.exe");
}

namespace {
std::mutex g_options_m; // client_options() also runs on the worker threads
}

Backend::ClientOptions Backend::client_options() { return client_options_for(client_exe()); }

Backend::ClientOptions Backend::client_options_for(const fs::path& exe) {
    std::error_code ec;
    const auto stamp = fs::exists(exe, ec) ? fs::last_write_time(exe, ec).time_since_epoch().count() : 0;
    const std::wstring key = exe.wstring() + L"|" + std::to_wstring(stamp);
    std::lock_guard lock(g_options_m);
    if (key == client_options_key_) return client_options_;
    // Options are parsed in order: the probed ones first, then "--port 0", which every SixM
    // client rejects at once ("outside limits"). An unknown option fails before that. No
    // connection is ever attempted (a refused loopback connect takes ~2 s on Windows).
    auto supports = [&](const std::wstring& options) {
        const std::string out = run_capture(exe, options + L" --port 0 --duration-ms 1", 3000);
        return !out.empty() && out.find("unknown client option") == std::string::npos;
    };
    const wchar_t* probes[] = {L"--host 127.0.0.1", L"--adapter marker", L"--interactive 1", L"--query 1 --timeout-ms 500",
                               L"--login synthetic:probe", L"--login-file sixm-probe-none.token", L"--tls 1"};
    bool found[7]{};
    std::wstring every;
    for (const auto* p : probes) every += std::wstring(p) + L" ";
    if (supports(every)) { // a current client understands them all: one run
        for (bool& f : found) f = true;
    } else {
        for (int i = 0; i < 7; ++i) found[i] = supports(probes[i]);
    }
    ClientOptions o;
    o.host = found[0];
    o.adapter = found[1];
    o.interactive = found[2];
    o.query = found[3];
    o.login = found[4];
    o.login_file = found[5]; // B005 contract with SixM's server (A011)
    o.tls = found[6];        // A011
    client_options_ = o;
    client_options_key_ = key;
    const std::string line = std::string("sixm-client.exe options: --host ") + (o.host ? "yes" : "no") + ", --adapter " +
                             (o.adapter ? "yes" : "no") + ", --interactive " + (o.interactive ? "yes" : "no") +
                             ", --query " + (o.query ? "yes" : "no") + ", --login " + (o.login ? "yes" : "no") +
                             ", --login-file " + (o.login_file ? "yes" : "no") + ", --tls " + (o.tls ? "yes" : "no");
    auto alive = alive_;
    ui_post(alive, "the client check", [this, alive, line] {
        if (alive->load()) log("launcher", line);
    });
    return o;
}

Server* Backend::find(const std::string& id) {
    for (auto& s : servers_)
        if (s.id == id) return &s;
    return nullptr;
}

bool Backend::visible(const Server& s) const {
    if (s.source == "local") return settings_.developer_mode;
    if (s.source == "dev") return settings_.developer_mode && settings_.show_dev_listings;
    return true;
}

void Backend::remember_recent(const std::string& id) {
    recent_.erase(std::remove(recent_.begin(), recent_.end(), id), recent_.end());
    recent_.insert(recent_.begin(), id);
    if (recent_.size() > 6) recent_.resize(6);
}

// The page gets an address only for a server the player added, hosts or runs. A listed server's stays in the launcher
// (the game's client still connects to it, so it is no secret from the player's own PC).
bool Backend::own_address(const Server& s) { return s.source == "custom" || s.source == "hosted" || s.source == "local"; }

Value Backend::server_json(const Server& s) const {
    Value tags = Value::array();
    for (const auto& t : s.tags) tags.push(t);
    const bool fav = std::find(favourites_.begin(), favourites_.end(), s.id) != favourites_.end();
    const auto rec = std::find(recent_.begin(), recent_.end(), s.id);
    const bool own = own_address(s);
    return obj({{"id", s.id},
                {"source", s.source},
                {"name", s.name},
                {"address", s.source == "dev" ? std::string("sample listing") : s.host.empty() ? std::string("Endpoint unavailable")
                            : own ? s.host + ":" + std::to_string(s.port) : std::string()},
                {"host", own ? s.host : std::string()},
                {"port", own ? s.port : 0},
                {"region", s.region},
                {"mode", s.mode},
                {"tags", tags},
                {"description", s.description},
                {"version", s.version},
                {"players", s.players ? Value(*s.players) : Value()},
                {"max_players", s.max_players ? Value(s.max_players) : Value()},
                {"ping_ms", s.ping_ms ? Value(*s.ping_ms) : Value()},
                {"measured_by", s.measured_by},
                {"gameplay", s.gameplay},
                {"auth", s.auth},     // A011
                {"tls", s.tls},
                {"accounts", s.auth.empty() ? Value() : Value(s.auth.find("sixm") != std::string::npos && account_issuer_ok(s))},
                {"pinned", !s.directory_pin.empty() || pins_.count(pin_key(s)) > 0},
                {"reach", s.reach},
                {"checked_at", s.checked_at},
                {"favourite", fav},
                {"recent", rec == recent_.end() ? Value() : Value(static_cast<std::int64_t>(rec - recent_.begin()))},
                {"connectable", s.source != "dev" && !s.host.empty() && (s.source != "directory" || !is_runtime_package() || !s.directory_pin.empty() || pins_.count(pin_key(s)))},
                {"mods", mods::policy_json(s.mod_policy)}, // C017, as the server advertises it
                {"stream", s.stream.digest.empty() ? Value() : obj({{"digest", s.stream.digest}, {"files", s.stream.files}, {"bytes", s.stream.bytes},
                                                                     {"required_bytes", s.stream.required_bytes}, {"sounds", s.stream.sounds},
                                                                     {"textures", s.stream.textures}, {"models", s.stream.models}})},
                {"stream_answer", sixm::launcher::KeptChoices::answer_json(kept_.answer_for(s.id))}, // the remembered answer
                {"requires", str_list(s.requires_caps)}, // A014, as the server states them
                {"hosts", str_list(s.allowed_hosts)},
                {"compat", server_compat(s)}}); // B011: against the selected installation
}

Value Backend::settings_json() const {
    Value out = obj({{"sixm_root", utf8(settings_.sixm_root)},
                {"adapter", settings_.adapter},
                {"session_minutes", settings_.session_minutes},
                {"local_port", settings_.local_port},
                {"local_hz", settings_.local_hz},
                {"auto_start_local", settings_.auto_start_local},
                {"refresh_seconds", settings_.refresh_seconds},
                {"developer_mode", settings_.developer_mode},
                {"show_dev_listings", settings_.show_dev_listings},
                {"reduce_motion", settings_.reduce_motion},
                {"directory_url", settings_.directory_url},
                {"login", settings_.login},
                {"directory_token", settings_.directory_token},
                {"account_url", settings_.account_url},
                {"play_reports", settings_.play_reports}, {"start_with_windows", settings_.start_with_windows},
                {"discord_presence", settings_.discord_presence}, {"map_tab", settings_.map_tab}, {"creator_tip", settings_.creator_tip},
                {"language", settings_.language},
                {"hosts_dir", utf8(settings_.hosts_dir)}});
    kept_.write_settings(out);
    return out;
}

Value Backend::connection_json() const {
    const auto now = Clock::now();
    std::int64_t visible_remotes = 0;
    for (const auto& [id, seen] : conn_.remotes)
        if (now - seen < std::chrono::seconds(2)) ++visible_remotes;
    return obj({{"state", conn_.state},
                {"child_running", client_ && client_->running()}, {"server_id", conn_.server_id},
                {"server_name", conn_.server_name},
                {"detail", without_address(conn_.detail)},
                {"join_ms", conn_.join_ms},
                {"session", conn_.session},
                {"entity", conn_.entity},
                {"others_visible", visible_remotes},
                {"uptime_s", conn_.state == "connected"
                                 ? std::chrono::duration_cast<std::chrono::seconds>(now - conn_.connected).count()
                                 : 0},
                {"login", conn_.login_text},
                {"notice", conn_.notice},
                {"pin_changed", pin_changed_},
                // 0.2.41.1: the join failed because this SixM is too old for the server: the page offers Restart to update.
                {"update_required", conn_.state == "failed" && sixm::launcher::is_update_required(conn_.last_error)},
                // 0.2.43: an automatic reconnect after a dropped session (try n of kReconnectTries); Leave stops it.
                {"reconnecting", reconnecting_ ? obj({{"try", reconnect_tries_}, {"of", kReconnectTries}, {"server", reconnect_server_name_},
                                                       {"in_s", std::max<std::int64_t>(0, std::chrono::duration_cast<std::chrono::seconds>(retry_at_ - now).count())}})
                                               : Value()},
                {"last_error", without_address(conn_.last_error)}});
}

Value Backend::local_json() const {
    std::error_code ec;
    return obj({{"running", local_.running},
                {"starting", local_.starting},
                {"port", local_.running ? local_.port : settings_.local_port},
                {"stats", local_.stats},
                {"joins", local_.joins},
                {"available", fs::exists(server_exe(), ec)},
                {"statistics", local_.diagnostics}});
}

Value Backend::state_json() const {
    Value servers = Value::array();
    for (const auto& s : servers_)
        if (visible(s)) servers.push(server_json(s));
    std::error_code ec;
    return obj({{"servers", servers},
                {"settings", settings_json()},
                {"connection", connection_json()},
                {"local", local_json()},
                {"directory", obj({{"state", dir_.state},
                                   {"url", dir_.url},
                                   {"message", dir_.message},
                                   {"count", dir_.count},
                                   {"fetched_at", dir_.fetched_at}})},
                {"account", account_json()},
                {"service", obj({{"accounts", SERVICE_ACCOUNTS}, {"website", SERVICE_WEBSITE}, {"accounts_staging", SERVICE_ACCOUNTS_STAGING},
                                 {"website_staging", SERVICE_WEBSITE_STAGING}, {"auth", SERVICE_AUTH_NAME}, {"site", SERVICE_SITE_NAME},
                                 {"chat", SERVICE_CHAT_NAME}, {"source", SERVICE_SOURCE_REPOSITORY}})},
                {"last_server", last_server_},
                {"client_available", fs::exists(client_exe(), ec)},
                // 0.2.43: which of SixM's own files failed its check (antivirus), and whether Repair can reinstall them.
                {"runtime_problem", is_runtime_package() && !runtime_trusted_ ? Value(runtime_problem()) : Value()},
                {"can_repair", !install_root().empty()},
                {"runtime_package", is_runtime_package()}, {"version", launcher_version}});
}

void Backend::emit(const char* event, const Value& data) { (void)host_.emit(event, data); }

void Backend::log(const std::string& source, const std::string& raw) {
    // The log is shown (Diagnostics), copied and exported: folders never carry the Windows user name (C:\Users\<user>).
    const auto text = without_address(sixm::launcher::hide_user_name(raw));
    log_.push_back(LogLine{unix_ms(), source, text});
    while (log_.size() > 400) log_.pop_front();
    emit("launcher.log", obj({{"at", log_.back().at}, {"source", source}, {"text", text}}));
}

std::string Backend::without_address(std::string text) const {
    for (const auto& s : servers_)
        if (s.id == conn_.server_id && !own_address(s)) return sixm::launcher::hide_address(std::move(text), s.host, s.port);
    return text;
}

// ---- faults: an exception ends one step, never the launcher (backend.hpp ui_post) -------------------------------------

void Backend::fault(const char* where, std::exception_ptr error) noexcept {
    try {
        bool memory = false;
        std::string what;
        try {
            if (error) std::rethrow_exception(error);
        } catch (const std::bad_alloc&) {
            memory = true;
        } catch (const std::exception& e) {
            what = e.what();
        } catch (...) {
        }
        const std::string step = where && *where ? where : "a launcher step";
        // The page's text: what happened and that SixM goes on. The exception's own text stays in the log.
        const std::string message = memory
            ? "Windows is low on memory, so " + step + " could not finish. SixM keeps running; close programs you don't "
              "need if this happens again."
            : "Something went wrong in " + step + ". SixM keeps running; if this happens again, send a support bundle "
              "from Diagnostics.";
        const std::string key = step + '\n' + (memory ? std::string("memory") : what);
        const auto now = Clock::now();
        if (key == fault_last_ && now - fault_at_ < std::chrono::seconds(30)) { // the same again: counted, said once
            ++fault_repeats_;
            return;
        }
        if (fault_repeats_ > 0) log("launcher", "the previous fault happened " + std::to_string(fault_repeats_) + " more time(s)");
        fault_last_ = key;
        fault_at_ = now;
        fault_repeats_ = 0;
        log("launcher", "fault in " + step + ": " + (memory ? "out of memory (std::bad_alloc)" : what.empty() ? "unknown exception" : clean_text(what, 300)));
        diag_record(message);
        emit("launcher.fault", obj({{"where", step}, {"message", message}, {"memory", memory}}));
    } catch (...) {
        // Reporting needs memory too; what cannot be reported is dropped, and the launcher goes on.
    }
}

void Backend::worker_fault(const std::shared_ptr<std::atomic<bool>>& alive, const char* where, std::exception_ptr error) noexcept {
    try {
        host_.post([this, alive, where, error] {
            if (alive->load()) fault(where, error);
        });
    } catch (...) {
    }
}

ui::MethodHandler Backend::guard_method(const char* name, ui::MethodHandler handler) {
    const std::string method = name;
    if (method == "launcher.graphics" || method == "launcher.mods") // both go by the host's version
        return after_first_look(guarded_method(name, std::move(handler)));
    return guarded_method(name, std::move(handler));
}

ui::MethodHandler Backend::guarded_method(const char* name, ui::MethodHandler handler) {
    return [this, name, handler = std::move(handler)](const ui::RequestInfo& request, const Value& params, ui::Responder r) {
        try {
            handler(request, params, r);
        } catch (...) {
            const auto error = std::current_exception();
            try {
                const std::string step = std::string("the page's request ") + name;
                fault(step.c_str(), error);
            } catch (...) {
                fault(name, error);
            }
            bool memory = false;
            try {
                std::rethrow_exception(error);
            } catch (const std::bad_alloc&) {
                memory = true;
            } catch (...) {
            }
            // A handler that answered before it threw keeps its answer (reject does nothing then).
            try {
                r.reject(memory ? "out_of_memory" : "handler_failed",
                         memory ? "Windows is low on memory, so this could not finish. Try again in a moment."
                                : "This could not finish because of an error in SixM. Try again; Diagnostics has the details.");
            } catch (...) {
            }
        }
    };
}

// ---- status, latency and the directory --------------------------------------------------------

void Backend::ping(const std::string& id) {
    Server* s = find(id);
    if (!s || s->source == "dev" || s->host.empty()) return;
    s->reach = "checking";
    std::error_code ec;
    PingJob job;
    job.id = s->id;
    job.host = s->host;
    if (s->source == "official") job.official_pin = s->directory_pin;
    job.port = s->port;
    if (fs::exists(client_exe(), ec)) job.query_exe = client_exe(); // the worker probes for --query
    {
        std::lock_guard lock(ping_m_);
        // One pending check per server.
        for (const auto& j : ping_jobs_)
            if (j.kind == PingJob::Ping && j.id == id) return;
        ping_jobs_.push_back(std::move(job));
    }
    ping_cv_.notify_one();
}

void Backend::ping_all(bool everything) {
    last_refresh_ = Clock::now();
    for (const auto& s : servers_) {
        if (s.source == "dev" || s.host.empty() || !visible(s)) continue;
        // Periodic refreshes check the servers the player cares about; a manual refresh (or a
        // new directory listing) checks them all. The directory already carries player counts.
        const bool mine = std::find(favourites_.begin(), favourites_.end(), s.id) != favourites_.end() ||
                          std::find(recent_.begin(), recent_.end(), s.id) != recent_.end() || s.source != "directory" ||
                          s.id == conn_.server_id;
        if (everything || mine) ping(s.id);
    }
    if (everything) fetch_directory();
    emit("launcher.servers", obj({{"reason", "refresh"}}));
}

namespace {
#if SIXM_STAGING_ACCOUNTS
constexpr char community_url[] = SERVICE_ACCOUNTS_STAGING "/v1/community/servers";
#else
constexpr char community_url[] = SERVICE_ACCOUNTS "/v1/community/servers";
#endif
constexpr bool has_community_list = sizeof community_url > sizeof "/v1/community/servers"; // no account service, no list
bool community_pages(std::string& body, int& status, std::string& error) {
    Value listings = Value::array();
    std::string cursor;
    for (int page = 0; page < 5; ++page) {
        const std::string endpoint = std::string(community_url) + (cursor.empty() ? "" : "?after=" + cursor);
        std::string raw;
        if (!http_get(endpoint, {}, status, raw, error) || status != 200) return false;
        auto document = ui::json::parse(raw);
        const auto* servers = document ? document.value().find("servers") : nullptr;
        if (!servers || !servers->is_array() || servers->as_array().size() > 250) {
            error = "Invalid public directory response"; return false;
        }
        for (const auto& server : servers->as_array()) {
            if (listings.as_array().size() >= 500) break;
            listings.push(server);
        }
        const auto next = document.value().get_string("nextCursor");
        if (next.empty() || listings.as_array().size() >= 500) break;
        if (next.size() != 28 || next.compare(0,4,"srv_") || next.find_first_not_of("0123456789abcdef",4) != std::string::npos ||
            next <= cursor) { error = "Invalid public directory cursor"; return false; }
        cursor = next;
    }
    body = ui::json::serialize(obj({{"servers",std::move(listings)}}));
    return true;
}
}

std::string Backend::directory_base() const {
    std::string base = settings_.directory_url;
    if (base.empty()) {
        if (is_runtime_package() && development_profile_.empty() && !selftest_) return has_community_list ? community_url : "";
        if (settings_.developer_mode) base = "http://127.0.0.1:30200";
    }
    return base.empty() ? base : base + (base.back() == '/' ? "v1/servers" : "/v1/servers");
}

void Backend::fetch_directory() {
    last_directory_ = Clock::now();
    const std::string base = directory_base();
    if (base.empty()) {
        dir_ = Directory{};
        dir_.state = "off";
        dir_.message = "No server directory is configured.";
        return;
    }
    dir_.url = base;
    dir_.state = "loading";
    PingJob job;
    job.kind = PingJob::Directory;
    job.url = base;
    if (job.url != community_url) job.token = settings_.directory_token;
    {
        std::lock_guard lock(ping_m_);
        for (const auto& j : ping_jobs_)
            if (j.kind == PingJob::Directory) return;
        ping_jobs_.push_front(std::move(job));
    }
    ping_cv_.notify_one();
}

void Backend::apply_directory(const std::string& url, bool ok, int status, const std::string& body, const std::string& error) {
    if (url != directory_base()) return;
    dir_.fetched_at = unix_ms();
    std::optional<Value> doc;
    if (ok && status == 200)
        if (auto parsed = ui::json::parse(body)) doc = std::move(parsed.value());
    const Value* list = doc && doc->is_object() ? doc->find("servers") : nullptr;
    if (!list || !list->is_array()) {
        dir_.state = "error";
        dir_.message = !ok ? error : status != 200 ? "the directory answered HTTP " + std::to_string(status)
                                                   : "the directory's answer is not a server list";
        log("directory", dir_.message + " (" + url + ")");
        emit("launcher.servers", obj({{"reason", "directory"}}));
        return;
    }
    // Replace the directory's servers. Everything here came from the network: validate it.
    std::vector<Server> fresh;
    for (const auto& e : list->as_array()) {
        if (!e.is_object() || fresh.size() >= 500) continue;
        const std::string id = e.get_string("id");
        if (id.empty() || id.size() > 36 ||
            id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != std::string::npos) continue;
        // Built-in official identities always come from release configuration.
        if (Server* seeded = find(id); url == community_url && seeded && seeded->source == "official") {
            const auto count = e.get_int("players", -1);
            const auto limit = e.get_int("capacity", -1);
            const auto now = unix_ms();
            if (e.get_bool("official") && e.get_string("host") == seeded->host &&
                e.get_int("port") == seeded->port && e.get_string("tls_pin") == seeded->directory_pin &&
                count >= 0 && limit > 0 && count <= limit && limit <= 100000 &&
                !e.get_string("lastHeartbeat").empty() &&
                (!seeded->players || now - seeded->official_count_at >= 15000)) {
                seeded->players = static_cast<int>(count);
                seeded->max_players = static_cast<int>(limit);
                seeded->official_count_at = now;
            }
            continue;
        }
        Server s;
        s.id = "dir-" + id;
        s.source = "directory";
        // Listings of the account service carry the host, port and TLS pin the
        // server reported in its own authenticated heartbeat; older listings carry none and stay hostless.
        s.host = e.get_string("host");
        const auto port = e.get_int("port", 0);
        if (!s.host.empty() && !valid_host(s.host)) continue;
        if (port < 1 || port > 65535) s.host.clear();
        s.port = s.host.empty() ? 0 : static_cast<int>(port);
        s.name = clean_text(e.get_string("name"), 64);
        if (s.name.empty()) s.name = "Unnamed server"; // never its address
        s.description = clean_text(e.get_string("description"), 400);
        s.region = clean_text(e.get_string("region"), 32);
        s.mode = clean_text(e.get_string(url == community_url ? "gamemode" : "mode"), 32);
        s.version = clean_text(e.get_string("version"), 32);
        if (const Value* tags = e.find("tags"); tags && tags->is_array())
            for (const auto& t : tags->as_array())
                if (t.is_string() && s.tags.size() < 8) s.tags.push_back(clean_text(t.as_string(), 24));
        if (const auto* players = e.find("players"); players && players->is_integer())
            s.players = static_cast<int>(std::clamp<std::int64_t>(players->as_int(), 0, 100000));
        s.max_players = static_cast<int>(std::clamp<std::int64_t>(e.get_int("capacity", 0), 0, 100000));
        s.gameplay = e.get_bool("gameplay");
        if (const std::string sid = e.get_string("server_id"); valid_server_id(sid)) {
            s.server_id = sid;
            s.server_id_trusted = url.rfind("https://", 0) == 0; // an HTTPS directory vouches for it
        }
        // A011: a pin listed by an HTTPS directory is trusted (the directory vouches for the server).
        if (const std::string pin = e.get_string("tls_pin"); valid_pin(pin) && url.rfind("https://", 0) == 0)
            s.directory_pin = pin;
        if (e.get_string("token_audience") == "pin") s.token_audience = "pin";
        s.checked_at = e.get_int("last_seen", 0);
        // Keep what this launcher measured for a server it already knew.
        if (const Server* old = find(s.id); old && old->host == s.host && old->port == s.port && old->directory_pin == s.directory_pin) {
            s.ping_ms = old->ping_ms;
            s.reach = old->reach;
            s.measured_by = old->measured_by;
        }
        if (std::none_of(fresh.begin(), fresh.end(), [&](const Server& x) { return x.id == s.id; })) fresh.push_back(std::move(s));
    }
    servers_.erase(std::remove_if(servers_.begin(), servers_.end(), [](const Server& x) { return x.source == "directory"; }),
                   servers_.end());
    for (auto& s : fresh) servers_.push_back(std::move(s));
    dir_.state = "ok";
    dir_.count = static_cast<int>(fresh.size());
    dir_.message.clear();
    log("directory", "listed " + std::to_string(fresh.size()) + " servers from " + url);
    emit("launcher.servers", obj({{"reason", "directory"}}));
    for (const auto& s : servers_)
        if (s.source == "directory") ping(s.id);
}

void Backend::apply_status(const std::string& id, const Value& st) {
    Server* s = find(id);
    if (!s) return;
    // A009 status: the server describes itself. Names the user typed stay the user's.
    if (st.find("players")) s->players = static_cast<int>(std::clamp<std::int64_t>(st.get_int("players"), 0, 100000));
    if (st.find("capacity")) s->max_players = static_cast<int>(std::clamp<std::int64_t>(st.get_int("capacity"), 0, 100000));
    // Only with the pinned key: pinger_loop drops an official status that was not answered with it.
    if (s->source == "official" && !s->directory_pin.empty())
        if (const std::string r = st.get_string("release"); r.size() <= 24 && r.find_first_not_of("0123456789.") == std::string::npos) official_release_ = r;
    const std::string name = clean_text(st.get_string("name"), 64);
    const bool auto_name = s->name == s->host + ":" + std::to_string(s->port);
    if (!name.empty() && (s->source == "directory" || (s->source == "custom" && auto_name))) s->name = name;
    if (s->source != "local") {
        if (const std::string d = clean_text(st.get_string("description"), 400); !d.empty()) s->description = d;
        if (const std::string r = clean_text(st.get_string("region"), 32); !r.empty()) s->region = r;
        if (const std::string m = clean_text(st.get_string("mode"), 32); !m.empty()) s->mode = m;
        if (const Value* tags = st.find("tags"); tags && tags->is_array()) {
            s->tags.clear();
            for (const auto& t : tags->as_array())
                if (t.is_string() && s->tags.size() < 8) s->tags.push_back(clean_text(t.as_string(), 24));
        }
    }
    if (const std::string v = clean_text(st.get_string("version"), 32); !v.empty()) s->version = v;
    s->gameplay = st.get_bool("gameplay");
    // A server's own claim of its id is shown, but never replaces one a directory vouched for,
    // and is never used as a join-token audience (audit B008-1; see trusted_audience).
    if (const std::string sid = st.get_string("server_id"); valid_server_id(sid) && !s->server_id_trusted) s->server_id = sid;
    // A011: sign-in and TLS facts. tls_pin from a plain query is only a claim (shown, never trusted).
    if (const std::string a = st.get_string("auth"); a == "sixm" || a == "synthetic" || a == "sixm+synthetic") s->auth = a;
    if (const std::string i = st.get_string("issuer"); i.size() < 256 && (i.rfind("https://", 0) == 0 || i.rfind("http://", 0) == 0)) s->issuer = i;
    if (const std::string t = st.get_string("tls"); t == "required" || t == "optional" || t == "off") s->tls = t;
    if (const std::string p = st.get_string("tls_pin"); valid_pin(p)) s->tls_pin = p;
    // B009 (contract with SixM's server): servers that take key-bound join tokens say so.
    if (st.find("token_audience")) s->token_audience = st.get_string("token_audience") == "pin" ? "pin" : "";
    // A014: operator requirements as the server states them ("requires", "hosts"). The launcher only
    // explains them before Join; the server enforces them on granted capabilities.
    const auto names = [](const Value* v, std::vector<std::string>& out) {
        if (!v || !v->is_array()) return;
        out.clear();
        for (const auto& x : v->as_array())
            if (x.is_string() && out.size() < 16 && !x.as_string().empty() && x.as_string().size() <= 24 &&
                x.as_string().find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_./") == std::string::npos)
                out.push_back(x.as_string());
    };
    names(st.find("requires"), s->requires_caps);
    names(st.find("hosts"), s->allowed_hosts);
    // C017: the server's modification policy, as it advertises it. Missing = standard (no extensions).
    s->mod_policy = mods::parse_policy(st.find("mods"));
    // 0.2.48: hoverbikes or arenas are on there. The game is then started with SixM's own models of them (own_models.hpp).
    s->own_models = sixm::launcher::wants_own_models(st);
    // Server-sent game content: only numbers and a digest are taken (the server's claim; the client checks the files).
    s->stream = {};
    if (const Value* sv = st.find("stream"); sv && sv->is_object()) {
        const std::string digest = sv->get_string("digest");
        const bool hex = digest.size() == 64 && std::all_of(digest.begin(), digest.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
        auto num = [&](const char* key, std::int64_t most) {
            const Value* v = sv->find(key);
            const double d = v && v->is_number() ? v->as_number() : 0;
            return d >= 0 && d <= static_cast<double>(most) ? static_cast<std::int64_t>(d) : 0;
        };
        if (hex) {
            s->stream.digest = digest;
            s->stream.files = num("files", 4096);
            s->stream.bytes = num("bytes", std::int64_t(4) << 30);
            s->stream.required_bytes = num("required_bytes", std::int64_t(4) << 30);
            s->stream.sounds = num("sounds", 4096);
            s->stream.textures = num("textures", 4096);
            s->stream.models = num("models", 4096);
        }
    }
}

void Backend::pinger_loop() {
    for (;;) {
        PingJob job;
        {
            std::unique_lock lock(ping_m_);
            ping_cv_.wait(lock, [&] { return ping_stop_ || !ping_jobs_.empty(); });
            if (ping_stop_) return;
            job = std::move(ping_jobs_.front());
            ping_jobs_.pop_front();
        }
        // One job's exception (out of memory, for example) ends that job, never the worker or the launcher. A page
        // request waiting on it gets "the handler did not answer" when its Responder goes with the job.
        try {
            ping_job(job);
        } catch (...) {
            worker_fault(alive_, job.kind == PingJob::Ping ? "the server status check" : job.kind == PingJob::Directory ? "the server directory" : "a background task",
                         std::current_exception());
        }
    }
}

void Backend::ping_job(PingJob& job) {
    {
        auto alive = alive_;
        if (job.kind == PingJob::Task) {
            job.task();
            return;
        }
        if (job.kind == PingJob::Directory) {
            int status = 0;
            std::string body, error;
            const bool ok = job.url == community_url ? community_pages(body, status, error) : http_get(job.url, job.token, status, body, error);
            ui_post(alive, "the server directory", [this, alive, job, ok, status, body = std::move(body), error] {
                if (alive->load()) apply_directory(job.url, ok, status, body, error);
            });
            return;
        }
        // A009: ask the server itself (players, capacity, ping_ms on the game port).
        std::optional<int> ms;
        std::optional<Value> status;
        std::string measured_by;
        bool queried = false;
        if (!job.query_exe.empty() && client_options_for(job.query_exe).query) {
            DWORD code = 1;
            const std::string out =
                run_capture(job.query_exe,
                            L"--host " + wide(job.host) + L" --port " + std::to_wstring(job.port) + L" --query 1 --timeout-ms 2000" +
                                (job.official_pin.empty() ? std::wstring{} : L" --tls-pin " + wide(job.official_pin)),
                            3500, &code);
            if (auto st = find_event(out, "status"); st && (job.official_pin.empty() ||
                (st->get_bool("secure") && st->get_string("peer_pin") == job.official_pin &&
                 st->get_int("players", -1) >= 0 && st->get_int("capacity", 0) > 0 &&
                 st->get_int("players") <= st->get_int("capacity")))) {
                status = std::move(st);
                ms = std::max<int>(1, static_cast<int>(status->get_int("ping_ms", 1)));
                measured_by = "query";
                queried = true;
            } else if (out.find("not supported") == std::string::npos) {
                queried = true; // timed out or refused: offline, no need to try TCP
            }
        }
        if (!queried) {
            // Older SixM (no status query): TCP connect time to host:port, 1.5 s timeout.
            if (const auto took = sixm::launcher::closing::wait([host = job.host, port = job.port] { return tcp_ms(host, port); }, std::chrono::milliseconds(0)))
                ms = *took;
            if (ms) measured_by = "tcp";
        }
        ui_post(alive, "the server status check", [this, alive, job, ms, status, measured_by] {
            if (!alive->load()) return;
            Server* s = find(job.id);
            if (!s || s->host != job.host || s->port != job.port) return;
            s->ping_ms = ms;
            s->reach = ms ? "online" : "offline";
            s->measured_by = measured_by;
            s->checked_at = unix_ms();
            if (status) {
                apply_status(s->id, *status);
                if (s->source == "official") s->official_count_at = s->checked_at;
            } else if (s->source == "official") {
                if (s->checked_at - s->official_count_at >= 45000) s->players.reset();
                if (dir_.state != "loading") fetch_directory();
            } else if (!ms && s->source != "directory") s->players.reset();
            emit("launcher.server", server_json(*s));
        });
    }
}

// ---- connection --------------------------------------------------------------------------------

void Backend::set_conn(const std::string& state, const std::string& detail) {
    // C017: when a session ends (or a join fails), what SixM staged for it is removed.
    const bool was_busy = conn_.state == "launching" || conn_.state == "handshaking" || conn_.state == "connected" || conn_.state == "disconnecting";
    if (was_busy && (state == "idle" || state == "failed")) cleanup_mods_session();
    // Play reports: the attempt ends when the join connects, fails or stops (play_report.hpp).
    if (play_.active) {
        if (state == "connected") play_end("joined");
        else if (state == "failed") play_end("failed", sixm::launcher::play::failure_for_message(play_pending_code_, detail));
        else if (state == "idle") play_end(conn_.user_disconnect ? "cancelled" : "failed", {"SIXM-GEN-1000", "ended_early"});
    }
    play_pending_code_.clear();
    const bool again = sixm::launcher::failed_again(conn_.state, conn_.detail, detail);
    conn_.state = state;
    conn_.detail = detail;
    if (state == "failed" || state == "idle") reconnecting_ = false;
    if (state == "failed") { conn_.last_error = detail; if (!again) diag_record(without_address(detail)); }
    emit("launcher.connection", connection_json());
}

// ---- Diagnostics page -----------------------------------------------------------------------------
namespace {
std::string utc_now() {
    SYSTEMTIME t; GetSystemTime(&t);
    char b[32]; std::snprintf(b, sizeof(b), "%04u-%02u-%02uT%02u:%02u:%02uZ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return b;
}
std::string tail_of(const fs::path& file, std::uintmax_t most) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec) return {};
    std::ifstream in(file, std::ios::binary);
    if (size > most) in.seekg(static_cast<std::streamoff>(size - most));
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
}  // namespace

void Backend::diag_record(const std::string& message) {
    static const std::regex code(R"(^(SIXM-[A-Z]+-\d{4}):)");
    std::smatch m;
    DiagError e{utc_now(), std::regex_search(message, m, code) ? m[1].str() : std::string("SIXM-GEN-1000"), message};
    diag_errors_.push_front(std::move(e));
    while (diag_errors_.size() > 20) diag_errors_.pop_back();
}

// A folder in Downloads the player can read before sharing: sanitised logs, versions and recent errors.
// Nothing is uploaded.
bool Backend::diag_bundle(fs::path& folder, int& redactions, std::string& message) {
    PWSTR downloads = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &downloads))) return message = "Downloads folder unavailable.", false;
    fs::path base(downloads);
    CoTaskMemFree(downloads);
    std::string stamp = utc_now();
    for (char& c : stamp) if (c == ':') c = '-';
    folder = base / (L"SixM support " + wide(stamp));
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (ec) return message = "Could not create the support folder.", false;
    redactions = 0;
    auto put = [&](const std::wstring& name, std::string text) {
        for (const auto& s : servers_) // bundles are posted in public channels; the names say which server it was
            if (s.id == conn_.server_id || s.id == last_server_) text = sixm::launcher::hide_address(std::move(text), s.host == "127.0.0.1" ? "" : s.host, s.port);
        text = sixm::launcher::hide_endpoints(text);
        std::ofstream(folder / name, std::ios::binary) << sixm::launcher::redact(text, redactions, sixm::launcher::current_user_profile());
    };
    Value errors = Value::array();
    for (const auto& e : diag_errors_) errors.push(obj({{"at", e.at}, {"code", e.code}, {"message", e.message}}));
    put(L"summary.json", ui::json::serialize(obj({{"launcher", std::string(launcher_version)}, {"runtime_trusted", runtime_trusted_},
        {"connection", conn_.state}, {"created", utc_now()}, {"recent_errors", errors}})));
    // What Diagnostics shows: also why Prepare, Repair Online content or an update did not finish.
    std::string shown;
    for (const auto& line : log_) shown += std::to_string(line.at) + " " + line.source + ": " + line.text + "\n";
    put(L"launcher.log", shown);
    if (const auto* install = find_install(active_install_)) {
        const auto host = fs::path(install->host_dir), root = host.parent_path();
        const std::string there = host_facts(*install).report.get_string("state"), game = game_facts(*install).report.get_string("state");
        put(L"installation.txt", "host: " + install->host + "\nhost folder: " + there + "\ngame folder: " + game + "\n");
        if (there == "found" || there == "not_recognised") { // its drive answers
            // Messages name it sixm-start.err (Start-VisibleGame.ps1): why the game did not start, with its last output.
            put(L"game-start.log", tail_of(root / L"sixm-start.err", 256 * 1024));
            put(L"vicehook.log", tail_of(vicehook_dir(host) / L"ViceHook.log", 1024 * 1024));
            put(L"larp-play.log", tail_of(host / L"logs/play.log", 512 * 1024));
            // The newest join diagnostics: the client's own log and error.
            fs::path newest; fs::file_time_type when{};
            for (const auto& d : fs::directory_iterator(root / L"diagnostics", ec))
                if (d.is_directory(ec) && d.last_write_time(ec) > when) { when = d.last_write_time(ec); newest = d.path(); }
            if (!newest.empty()) {
                put(L"client.log", tail_of(newest / L"client.log", 1024 * 1024));
                put(L"client.err", tail_of(newest / L"client.err", 64 * 1024));
            }
        }
    }
    // The newest launcher crash note, if any (diagnostics.hpp).
    {
        fs::path crash; fs::file_time_type when{};
        for (const auto& c : fs::directory_iterator(profile_dir_ / L"crashes", ec))
            if (c.path().extension() == L".txt" && c.last_write_time(ec) > when) { when = c.last_write_time(ec); crash = c.path(); }
        if (!crash.empty()) put(L"launcher-crash.txt", tail_of(crash, 4096));
        // Updates: the agent's log and its last report (tools/setup/SixM.cs).
        wchar_t temp[MAX_PATH + 1]{};
        if (GetTempPathW(MAX_PATH + 1, temp)) put(L"update.log", tail_of(fs::path(temp) / L"SixM-setup.log", 128 * 1024));
        if (const auto root = install_root(); !root.empty()) put(L"update-status.json", tail_of(root / L"update-cache" / L"status.json", 4096));
    }
    put(L"README.txt", "SixM support bundle\n\nRead these files before you share them. SixM removed e-mail addresses, credentials, tokens,\n"
        "long secret-like strings, server addresses and your Windows user name. game-start.log is the sixm-start.err\n"
        "that some messages name; launcher.log is what Diagnostics shows. Nothing was uploaded: send this folder only to SixM support,\n"
        "together with the error code you saw (docs: " SERVICE_SITE_NAME ", error codes).\n");
    return true;
}



#ifdef SIXM_CONTROLLER_SHA256
namespace {
bool vodka_rdna(const std::string& host, bool chosen, const std::wstring& host_dir, const std::string& version);
/// " -Fork vodka-rdna" for Prepare-FreeroamHost.ps1 and Private-Pair.ps1 when the installation is VODKA RDNA (the player's
/// choice, or its folder): SixM then prepares, starts and names it as VODKA RDNA even when the folder has neither play.ps1
/// nor the fork's README (0.2.42; before, the scripts went by the folder alone and prepared such a folder as the NVIDIA
/// VODKA). Only for a script that takes -Fork: an older one would refuse the unknown parameter, and it still tells VODKA
/// RDNA by its folder. The script is the pinned copy the launcher has just verified.
std::wstring rdna_fork_arg(const std::string& host, bool rdna, const std::wstring& host_dir, const fs::path& script) {
    if (!vodka_rdna(host, rdna, host_dir, {})) return {};
    std::ifstream in(script, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return text.find("[string]$Fork") == std::string::npos ? std::wstring() : std::wstring(L" -Fork vodka-rdna");
}
} // namespace

namespace { std::string read_small(const fs::path& p); }
bool Backend::prepare_install(InstallProfile& install, const std::string& archive, const std::string& action, std::string& error) {
    if (!runtime_trusted_) return error = runtime_problem(), false;
    if (!development_profile_.empty() || !larp_family(install.host))
        return error = "Choose LarpCity or VODKA in an account launcher installation profile.", false;
    if (client_ || setup_child_ || conn_.state == "launching")
        return error = "Finish the current join or setup before preparing a profile.", false;
    if (std::string code; !folders_ready(install, code, error)) return false;
    if (action == "prepare") { // a prepared copy is updated from the player's own folder
        const std::string state = folder_facts(install.id + " source", install.host, install_source(install)).report.get_string("state");
        if (state == "checking" || state == "unreachable")
            return error = "SixM cannot reach your host folder. Check that its drive or network share is connected, then try again.", false;
    }
    // 0.2.43 audit: Prepare did not check for a running game; it then failed late on locked files. Every SixM copy counts: a
    // game left open after Leave Online, or started from another installation, holds the same release's modules.
    if (prepared_game_running()) return error = "Close the game first (also after Leave Online it stays open), then press Prepare again.", false;
    if (install.id.rfind("install-", 0) != 0 || install.id.size() < 9 || install.id.size() > 16 ||
        install.id.find_first_not_of("0123456789", 8) != std::string::npos)
        return error = "Create a new installation profile in Settings.", false;
    // Reopen the current bundle paths and verify their contents before executing the setup helper.
    std::vector<HANDLE> current_files;
    PinFailure failure;
    const bool current = lock_runtime_files(exe_dir_, current_files, &failure);
    if (current) runtime_files_.swap(current_files);
    for (HANDLE file : current_files) CloseHandle(file);
    if (!current) {
        runtime_trusted_ = false;
        runtime_failed_file_ = failure.file;
        runtime_problem_ = pin_failure_text(failure);
        return error = runtime_problem(), false;
    }
    std::error_code ec;
    std::wstring operation;
    // The player's own host folder: host_dir until the first Prepare; then host_dir is SixM's copy (<hosts>\<id>\Larp), and
    // the folder Prepare copied from is kept in source_dir (or, for a profile saved before 0.2.43, the copy's marker names it).
    const std::wstring source_dir = install_source(install);
    if (action == "prepare") {
        // No ZIP (the usual case, 0.2.41): Prepare-FreeroamHost.ps1 copies from the folder the host's own launcher installed,
        // checking its files against SixM's pins (or measuring them for a release or build without a full list), and asks for the
        // ZIP only when a file there cannot be found or verified.
        if (archive.empty() || install.other) {  // no ZIP of another port is pinned: always from its folder
            const auto source = fs::canonical(source_dir, ec);
            if (ec || !fs::is_directory(source, ec))
                return error = install.other           ? "Choose the folder of your port."
                               : install.host == "vodka" ? "Choose your VODKA folder (the one with vodka.exe or vodka-continued.exe)."
                                                       : "Choose the Larp folder containing your existing free-roam save.", false;
            if (fs::is_regular_file(source.parent_path() / L"runtime-manifest.json", ec))  // <release>\handset, picked by hand
                return error = "That folder is part of SixM. Choose the folder of your own VODKA or LarpCity.", false;
            operation = L" -HostId " + wide(install.host) + L" -SaveHost " + path_arg(source);
        }
    }
    if (action == "prepare" && operation.empty()) {
        const auto zip = fs::canonical(wide(archive), ec);
        if (ec || !fs::is_regular_file(zip, ec) || _wcsicmp(zip.extension().c_str(), L".zip") != 0)
            return error = install.host == "vodka"      ? "Choose the official vodka-win64.zip of your VODKA version, or prepare without a ZIP from your VODKA folder."
                           : install.host == "larp-amd" ? "Choose the official larp-amd-4.7.3.zip (or 4.7 to 4.7.2)."
                                                        : "Choose the official LarpCity FULL release ZIP (1.3.1, 1.3.0 or 1.4-rc.1, for your graphics card).", false;
        const auto source = fs::canonical(source_dir, ec);
        if (ec || !fs::is_directory(source, ec))
            return error = install.host == "vodka" ? "Choose your VODKA folder (the one with vodka.exe or vodka-continued.exe)."
                                                   : "Choose the Larp folder containing your existing free-roam save.", false;
        operation = L" -HostId " + wide(install.host) + L" -ReleaseZip " + path_arg(zip) + L" -SaveHost " + path_arg(source);
    } else if (action != "prepare") {
        if (!owns_prepared_install(install, install.host_dir)) return error = "Prepare this installation first.", false;
        if (action == "content_repair") operation = L" -ContentAction Repair";
        else if (action == "content_remove") operation = L" -ContentAction Remove";
        else if (action == "content_rollback") operation = L" -ContentAction Rollback";
        else return error = "Unknown content action.", false;
    }
    const auto game = fs::canonical(install.game_dir, ec);
    if (ec || !fs::is_regular_file(game / L"game_scarlett_master.exe", ec))
        return error = "Choose the supported game installation directory.", false;
    auto destination = hosts_root() / install.id;
    const auto expected = destination / L"Larp";
    const auto helper = exe_dir_ / L"Prepare-FreeroamHost.ps1";
    if (!std::any_of(std::begin(runtime_pins), std::end(runtime_pins), [&](const auto& pin) {
            return helper.filename() == pin.name;
        })) return error = "This release does not include verified first-run setup.", false;
    wchar_t system[MAX_PATH]{};
    const auto count = GetSystemDirectoryW(system, MAX_PATH);
    if (!count || count >= MAX_PATH) return error = "Cannot find the system script host.", false;
    // -ExecutionPolicy Bypass: Windows' default policy (Restricted) refuses every script, and the launcher has just checked
    // this one against its pinned SHA-256. A policy set by Group Policy still wins; setup_failure_reason says so.
    // VODKA RDNA chosen: Prepare is told so (its folder may have neither play.ps1 nor the fork's README).
    if (action == "prepare") operation += rdna_fork_arg(install.host, install.rdna, source_dir, helper);
    const auto args = L"-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File " + path_arg(helper) +
        operation + L" -GameDirectory " + path_arg(game) + L" -Destination " + path_arg(destination) +
        L" -RuntimeManifestSha256 " + wide(SIXM_MANIFEST_SHA256);
    setup_id_ = install.id;
    setup_error_.clear();
    setup_result_.clear();
    setup_reported_ready_ = false;
    setup_stderr_.clear();
    setup_started_ = std::chrono::steady_clock::now();
    setup_child_ = std::make_unique<Child>();
    const auto alive = alive_;
    const bool started = setup_child_->start(fs::path(system) / L"WindowsPowerShell/v1.0/powershell.exe", args,
        [this, alive, expected](bool stderr_line, std::string line) {
            if (stderr_line) {
                // The script's "SIXM-ERROR: <message>" line, or PowerShell's own error text when the script never ran
                // its error handling (an execution policy refusal, a parameter it could not take). Kept whole (up to
                // 16 KiB): setup_failure_reason reads the reason out of it when the process ends.
                ui_post(alive, "installation setup", [this, alive, line] {
                    if (alive->load() && setup_stderr_.size() < 16384) setup_stderr_ += line.substr(0, 16384 - setup_stderr_.size()) + "\n";
                });
                return;
            }
            const auto event = ui::json::parse(line);
            if (!event || !event->is_object()) return;
            const auto name = event->get_string("event");
            if (name == "host_warning" && event->get_string("host") == "vodka") {
                const auto hash = event->get_string("program_sha256");
                const auto build = clean_text(event->get_string("host_version"), 48);
                if (hash.size() == 64 && hash.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos)
                    ui_post(alive, "VODKA diagnostics", [this, alive, build, hash] {
                        if (alive->load()) log("setup", "Unreviewed VODKA " + build + ", vodka.exe SHA-256 " + hash);
                    });
            }
            const auto result = wide(event->get_string("host_dir"));
            const auto detail = sixm::launcher::utf8_prefix(sixm::launcher::hide_user_name(clean_text(event->get_string("message"), 4096)), 1000);
            const auto operation_name = event->get_string("content_action");
            const auto version = clean_text(event->get_string("content_version"), 32);
            // The lenient host policy (0.2.41): an unreviewed host build is prepared with a warning, shown with the result.
            const auto warning = sixm::launcher::utf8_prefix(clean_text(event->get_string("warning"), 512), 300);
            ui_post(alive, "installation setup", [this, alive, expected, name, result, detail, operation_name, version, warning] {
                if (!alive->load()) return;
                if (name == "host_prepared" && fs::path(result).lexically_normal() == expected.lexically_normal()) {
                    setup_reported_ready_ = true;
                    if (operation_name == "Remove") setup_result_ = "Online content removed.";
                    else if (operation_name == "Rollback") setup_result_ = "Restored Online content " + version + ".";
                    else if (!version.empty()) setup_result_ = "Verified Online content " + version + ".";
                    if (!warning.empty()) setup_result_ += (setup_result_.empty() ? "" : " ") + warning;
                }
                if (name == "host_prepare_failed") setup_error_ = detail;
            });
        },
        [this, alive, expected, source_dir](DWORD status) {
            ui_post(alive, "installation setup", [this, alive, expected, status, source_dir] {
                if (!alive->load()) return;
                folder_checks_.forget(setup_id_ + " host"); // new files, possibly another version, under the same name
                setup_child_->join_after_exit();
                setup_child_.reset();
                auto* profile = find_install(setup_id_);
                if (status == 0 && profile && setup_reported_ready_ && owns_prepared_install(*profile, expected)) {
                    const auto previous = profile->host_dir;
                    const auto previous_source = profile->source_dir;
                    profile->host_dir = expected.wstring();
                    // The player's folder this Prepare copied from stays the source of the next one (Maintenance actions
                    // keep what was there).
                    if (!source_dir.empty() && !owns_prepared_install(*profile, source_dir)) profile->source_dir = source_dir;
                    if (!save()) {
                        profile->host_dir = previous;
                        profile->source_dir = previous_source;
                        setup_error_ = "The host is prepared, but SixM could not save the selected installation. Check your launcher profile permissions and retry.";
                    } else if (std::string why; !apply_gpu(*profile, why)) {
                        log("graphics", "graphics card not set after Prepare: " + why);
                    }
                } else if (setup_error_.empty()) {
                    // No host_prepare_failed event: the reason is on stderr, or the process was stopped from outside.
                    const bool timedOut = std::chrono::steady_clock::now() - setup_started_ >= std::chrono::minutes(10);
                    const auto reason = sixm::launcher::setup_failure_reason(sixm::launcher::hide_user_name(setup_stderr_));
                    char code[16]{};
                    std::snprintf(code, sizeof code, status > 0xFFFF ? "0x%08lX" : "%lu", static_cast<unsigned long>(status));
                    setup_error_ = timedOut ? "Host setup was stopped after 10 minutes. Close other programs using the game or save folder, check free disk space, then retry."
                                 : reason.script ? reason.text
                                 : !reason.text.empty() ? "Host setup stopped: " + reason.text
                                 : status == 0 && setup_reported_ready_
                                     ? std::string("The prepared copy did not pass SixM's own check. Choose Prepare for multiplayer again; if this repeats, send Diagnostics > Export to SixM.")
                                     : status == 0 && GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version")
                                     // Wine's powershell.exe does nothing and ends with 0 (launcher issue 22).
                                     ? std::string("Wine has no working Windows PowerShell, so SixM could not prepare this installation. Install PowerShell 7 in this prefix as powershell.exe, then retry.")
                                 : "Host setup stopped without giving a reason (Windows PowerShell exit code " + std::string(code) +
                                           "). Security software may have stopped it: allow SixM, then retry, or send Diagnostics > Export to SixM.";
                }
                if (!setup_error_.empty()) {
                    // Diagnostics (and its export) keep the reason and what PowerShell printed, without the user name.
                    log("setup", "Prepare for multiplayer failed: " + setup_error_);
                    std::size_t shown = 0;
                    for (std::size_t start = 0; start < setup_stderr_.size() && shown < 12;) {
                        std::size_t end = setup_stderr_.find('\n', start);
                        if (end == std::string::npos) end = setup_stderr_.size();
                        const auto text = clean_text(setup_stderr_.substr(start, end - start), 400);
                        if (text.find_first_not_of(' ') != std::string::npos && text.rfind("SIXM-ERROR:", 0) != 0) { log("setup", "stderr: " + text); ++shown; }
                        start = end + 1;
                    }
                } else if (!setup_result_.empty()) {
                    log("setup", "Prepare for multiplayer: " + setup_result_);
                }
                if (const auto* done = find_install(setup_id_)) host_facts(*done);
                after_folders({setup_id_ + " host"}, false, folder_reply_, [this] { emit("launcher.installation", install_state_json()); });
            });
        }, error);
    if (!started) { setup_child_.reset(); return false; }
    setup_child_->terminate_after(std::chrono::minutes(10));
    return true;
}

bool Backend::runtime_connect(Server& s, std::string& code, std::string& message) {
    look_sync();
    look_write_all();  // the game applies the look once the server admits the player (F8 menu)
    bool reported = false; // a Play attempt (play report) starts once no other join is in progress
    const auto fail = [&](const char* reason, const char* text) {
        code = reason;
        message = text;
        if (reported) play_end("failed", sixm::launcher::play::failure_for_reason(reason));
        return false;
    };
    if (setup_child_) return fail("setup_busy", "Wait for installation setup to finish before joining.");
    if (storage_moving_) return fail("setup_busy", "Wait until SixM has moved your prepared copies.");
    // An automatic reconnect waits in "launching" (with no runtime running) until its try starts here.
    if (client_ || (conn_.state == "launching" && !reconnecting_))
        return fail("busy", "Disconnect or cancel the current join before starting another.");
    play_begin("online");
    reported = true;
    const auto* install = find_install(active_install_);
    if (install && install->host == "whiplash")
        return fail("unsupported_host", "Whiplash cannot join SixM servers yet: it has no mod or plug-in interface for the SixM extension. Select a Larp installation in Settings.");
    if (!install || !larp_family(install->host))
        return fail("unsupported_host", "Select a LarpCity or VODKA installation in Installations to join freeroam.");
    // B011: requirements the server states (A014) that the selected installation cannot meet.
    if (const Value compat = server_compat(s); compat.get_string("state") == "incompatible") {
        code = "server_requirements";
        const Value* reasons = compat.find("reasons");
        message = reasons && reasons->is_array() && !reasons->as_array().empty() ? reasons->as_array().front().as_string()
                                                                                : "The selected installation does not meet this server's requirements.";
        play_end("failed", sixm::launcher::play::failure_for_reason("server_requirements"));
        return false;
    }
    if (!folders_ready(*install, code, message)) return play_end("failed", sixm::launcher::play::failure_for_reason(code)), false;
    std::error_code ec;
    const auto host = fs::canonical(install->host_dir, ec);
    // Not SixM's prepared copy (bin\larp.exe or bin\vodka.exe): the same words for every host (a VODKA player was told
    // to find bin/larp.exe, 0.2.42 report).
    if (ec || prepared_program(host).empty())
        return fail("host_missing", "Prepare this installation first: Installations > Prepare for multiplayer.");
    if (!development_profile_.empty() && _wcsicmp(host.filename().c_str(), L"Larp") != 0)
        return fail("host_missing", "Choose the staged Larp folder for this development profile.");
    const auto game = fs::canonical(install->game_dir, ec);
    if (ec || !fs::is_regular_file(game / L"game_scarlett_master.exe", ec))
        return fail("game_missing", "Choose the game directory containing the supported game executable.");
    if (development_profile_.empty() && !owns_prepared_install(*install, host))
        return fail("setup_required", "In Game installation, choose Prepare for multiplayer to set up this installation.");
    if (!runtime_trusted_) {
        const auto problem = runtime_problem();
        code = "runtime_mismatch";
        message = problem;
        if (reported) play_end("failed", sixm::launcher::play::failure_for_reason("runtime_mismatch"));
        return false;
    }
    const auto controller = exe_dir_ / L"Private-Pair.ps1";
    in_addr address{};
    if (InetPtonA(AF_INET, s.host.c_str(), &address) != 1)
        return fail("invalid_address", "The private development runtime requires a numeric IPv4 server address.");
    const bool local = !development_profile_.empty();
    const auto root = host.parent_path();
    if (local && (s.host != "127.0.0.1" || root.filename() != fs::path(development_profile_)))
        return fail("profile_mismatch", "The development profile requires its matching A or B installation and 127.0.0.1.");
    std::string pin = s.directory_pin;
    if (pin.empty()) {
        auto it = pins_.find(pin_key(s));
        if (it != pins_.end()) pin = it->second;
    }
    if (!local && (account_.state != "signed_in" || !account_.verified))
        return fail("sign_in", "Sign in and verify your SixM account to join this server.");
    if (!local && account_.needs_public_username)
        return fail("public_username_required", "Choose a unique public username in Account before joining.");
    if (!local && account_base().rfind("https://", 0) != 0)
        return fail("account_service", "Remote freeroam joins require an HTTPS account service.");
    if (!local && !valid_pin(pin))
        return fail("server_identity", "Add the server using its owner's TLS key or select it from a trusted HTTPS directory.");
    graphics_before_start(install->id, "Join");
    if (!local) play_stage(1); // the server's status query over its pinned key comes first
    conn_install_ = install->id;
    const auto attempt = ++join_generation_;
    runtime_phase_.clear();
    game_start_answered_ = false;
    join_own_models_ = {}; // until this server's checked status reply says otherwise (launch, below)
    runtime_reconnect_ = false;
    runtime_deadline_ = Clock::now() + std::chrono::minutes(5);
    conn_ = Connection{};
    conn_.started = Clock::now();
    conn_.server_id = s.id;
    conn_.server_name = s.name;
    set_conn("launching", local ? "Validating installation" : "Authenticating");
    cancel_file_ = profile_dir_ / ("cancel-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(attempt));
    fs::remove(cancel_file_, ec);
    std::wstring args = L"-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File " + path_arg(controller) +
        L" -Role Player -HostId " + wide(install->host) + L" -LaunchHost -Address " + wide(s.host) + L" -Port " + std::to_wstring(s.port) +
        L" -IsolatedHost " + path_arg(root) + L" -GameDirectory " + path_arg(game) +
        L" -LauncherPid " + std::to_wstring(GetCurrentProcessId()) + L" -LauncherStartsGame -CancelFile " + path_arg(cancel_file_);
    args += rdna_fork_arg(install->host, install->rdna, install->host_dir, controller);
    if (overlay_) {
        args += L" -WithUI";
        // SixM server content (CLIENT_CONTENT.md): the pages a server sends are cached by hash in the profile and
        // shown in game. Only a controller that knows -ContentCache gets it (an older one would refuse the join).
        std::ifstream cf(controller, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(cf)), std::istreambuf_iterator<char>());
        if (text.find("$ContentCache") != std::string::npos) args += L" -ContentCache " + path_arg(profile_dir_ / L"content");
        // Server-sent game content (STREAM_CONTENT.md): only a controller that knows -StreamConsent gets it.
        if (s.id == stream_server_id_ && (stream_session_consent_ == "required" || stream_session_consent_ == "all")) {
            const auto& o = s.stream;
            const std::string expected = o.digest + "." + std::to_string(o.bytes) + "." + std::to_string(o.required_bytes) +
                "." + std::to_string(o.sounds) + "." + std::to_string(o.textures) + "." + std::to_string(o.models);
            if (!o.files || !o.bytes || o.required_bytes > o.bytes || o.sounds + o.textures + o.models != o.files ||
                expected != stream_approval_ || text.find("$StreamApproval") == std::string::npos)
                return code = "content_changed", message = "Server content changed. Refresh and join again.", false;
            args += L" -StreamConsent " + wide(stream_session_consent_) + L" -StreamApproval " + wide(expected);
        }
    }
    if (local) args += L" -LocalProfile " + wide(development_profile_) + L" -SessionFile " + path_arg(root.parent_path() / L"session.json");
    else args += L" -LoginStdin -TrustedPin " + wide(pin);
    const auto selected_install = *install;
    const auto server_id = s.id;
    auto launch = [this, attempt, args, selected_install, server_id, host]() {
        if (attempt != join_generation_ || conn_.state != "launching" || conn_.user_disconnect) return;
        const auto* profile = find_install(selected_install.id);
        const auto* target = find(server_id);
        if (!profile || !target || active_install_ != selected_install.id || profile->host_dir != selected_install.host_dir ||
            profile->game_dir != selected_install.game_dir || profile->host != selected_install.host)
            return set_conn("failed", "Installation changed during the join. Select Join again.");
        // Remote policies are used only after the pinned TLS status response has been applied.
        join_own_models_ = target->own_models;
        const Value prep = prepare_mods_session(*profile, *target, host);
        if (prep.get_string("state") == "prohibited") {
            conn_.last_error = prep.get_string("summary");
            play_end("failed", {"SIXM-GEN-1000", "mods_prohibited"});
            return set_conn("failed", conn_.last_error);
        }
        wchar_t system[MAX_PATH]{};
        const auto n = GetSystemDirectoryW(system, MAX_PATH);
        std::string error = "Cannot validate the installed runtime controller.";
        if (!n || n >= MAX_PATH ||
            !start_process(fs::path(system) / L"WindowsPowerShell/v1.0/powershell.exe", args, error)) {
            conn_.last_error = error;
            set_conn("failed", error);
            return;
        }
        native_host_ = host;
        native_install_ = selected_install.id;
        play_stage(2); // the runtime controller now validates the installation and its content
    };
    admission_pin_.clear();
    if (local) launch();
    else {
        const auto exe = client_exe();
        const auto query_args = L"--transport tcp --host " + wide(s.host) + L" --port " + std::to_wstring(s.port) +
                                L" --query 1 --tls-pin " + wide(pin) + L" --timeout-ms 3000";
        auto alive = alive_;
        const auto sid = s.id;
        set_conn("launching", "Contacting server and verifying its TLS key");
        run_task([this, alive, exe, query_args, attempt, pin, sid, launch] {
            DWORD result = 1;
            const auto response = run_capture(exe, query_args, 5000, &result);
            const auto status = find_event(response, "status");
            ui_post(alive, "the TLS check before joining", [this, alive, result, status, attempt, pin, sid, launch] {
                if (!alive->load() || attempt != join_generation_ || conn_.state != "launching") return;
                Server* server = find(sid);
                if (result != 0 || !status || !status->get_bool("secure") || status->get_string("peer_pin") != pin) {
                    conn_.last_error = "The server did not answer a status query with its trusted TLS key. Verify its address, port and key.";
                    // An automatic reconnect: a server that is still restarting does not answer yet; the next try comes later.
                    // A server that answers with another key never gets another try.
                    if (reconnecting_ && (result != 0 || !status) && schedule_reconnect(sid, "the server did not answer yet")) return;
                    reconnecting_ = false;
                    return set_conn("failed", conn_.last_error);
                }
                if (!server) return set_conn("failed", "The selected server was removed.");
                if (status->get_string("protocol") != "1.2")
                    return set_conn("failed", "This private alpha requires SixM server protocol 1.2.");
                // 0.2.41.1: the server needs a newer SixM. Say so before the game starts (the page offers Restart to update).
                if (const auto minimum = status->get_string("min_client_version");
                    sixm::launcher::update_required(SIXM_LAUNCHER_BUILD, minimum)) {
                    conn_.last_error = sixm::launcher::update_required_text(minimum);
                    log("client", "the server needs SixM " + minimum + " or newer; this is " SIXM_LAUNCHER_BUILD);
                    return set_conn("failed", conn_.last_error);
                }
                const auto auth = status->get_string("auth");
                Server verified;
                verified.issuer = status->get_string("issuer");
                if (!status->get_bool("gameplay") || !account_issuer_ok(verified) ||
                    (auth != "sixm" && auth != "sixm+synthetic") || status->get_string("token_audience") != "pin") {
                    conn_.last_error = "The server does not advertise compatible key-bound SixM account admission.";
                    return set_conn("failed", conn_.last_error);
                }
                apply_status(sid, *status);
                admission_pin_ = pin;
                launch();
            });
        });
    }
    remember_recent(s.id);
    last_server_ = s.id;
    save();
    return true;
}
#endif

bool Backend::runtime_play_offline(std::string& code, std::string& message) {
    look_sync();
    look_write_all();
    bool reported = false; // as in runtime_connect
    const auto fail = [&](const char* reason, const char* text) {
        code = reason;
        message = text;
        if (reported) play_end("failed", sixm::launcher::play::failure_for_reason(reason));
        return false;
    };
#ifndef SIXM_CONTROLLER_SHA256
    (void)reported;
    return fail("unsupported", "Playing offline needs the packaged SixM runtime.");
#else
    if (setup_child_) return fail("setup_busy", "Wait for installation setup to finish.");
    if (storage_moving_) return fail("setup_busy", "Wait until SixM has moved your prepared copies.");
    if (client_ || conn_.state == "launching")
        return fail("busy", "The game is already starting or online.");
    play_begin("offline");
    reported = true;
    const auto* install = find_install(active_install_);
    if (!install || !larp_family(install->host)) return fail("unsupported_host", "Select a LarpCity or VODKA installation in Installations.");
    if (!folders_ready(*install, code, message)) return play_end("failed", sixm::launcher::play::failure_for_reason(code)), false;
    std::error_code ec;
    const auto host = fs::canonical(install->host_dir, ec);
    if (ec || prepared_program(host).empty()) return fail("host_missing", "Prepare this installation first: Installations > Prepare for multiplayer.");
    const auto game = fs::canonical(install->game_dir, ec);
    if (ec || !fs::is_regular_file(game / L"game_scarlett_master.exe", ec))
        return fail("game_missing", "Choose the game directory containing the supported game executable.");
    if (development_profile_.empty() && !owns_prepared_install(*install, host))
        return fail("setup_required", "In Game installation, choose Prepare for multiplayer to set up this installation.");
    if (!runtime_trusted_) {
        const auto problem = runtime_problem();
        code = "runtime_mismatch";
        message = problem;
        if (reported) play_end("failed", sixm::launcher::play::failure_for_reason("runtime_mismatch"));
        return false;
    }
    // 12-18, a player: Resolution 2560x1440 saved while it could not be written (game open, a new installation before
    // Prepare) and VODKA 0.7.6 still started at 1920x1080. Only Join wrote pending graphics; this start, which a later
    // Join and the game's own Play Online keep, never did.
    graphics_before_start(install->id, "Play offline");
    const auto controller = exe_dir_ / L"Private-Pair.ps1";
    const auto root = host.parent_path();
    conn_install_ = install->id;
    const auto attempt = ++join_generation_;
    runtime_phase_.clear();
    game_start_answered_ = false;
    join_own_models_ = {}; // no server: the game starts as it always did
    runtime_reconnect_ = false;
    reconnecting_ = false;
    runtime_detail_.clear();
    runtime_deadline_ = Clock::now() + std::chrono::minutes(5);
    conn_ = Connection{};
    conn_.started = Clock::now();
    conn_.server_name = "Offline";
    set_conn("launching", "Starting the game offline");
    cancel_file_ = profile_dir_ / ("cancel-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(attempt));
    fs::remove(cancel_file_, ec);
    // The controller starts and checks the game exactly as for a Join, then stops before any server,
    // sign-in or session; the game stays open (single player).
    const std::wstring args = L"-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File " + path_arg(controller) +
        L" -Role Player -HostId " + wide(install->host) + L" -LaunchHost -Offline -Address 127.0.0.1 -IsolatedHost " + path_arg(root) + L" -GameDirectory " + path_arg(game) +
        L" -LauncherPid " + std::to_wstring(GetCurrentProcessId()) + L" -LauncherStartsGame -CancelFile " + path_arg(cancel_file_) +
        rdna_fork_arg(install->host, install->rdna, install->host_dir, controller);
    wchar_t system[MAX_PATH]{};
    const auto n = GetSystemDirectoryW(system, MAX_PATH);
    std::string error = "Cannot validate the installed runtime controller.";
    if (!n || n >= MAX_PATH || !start_process(fs::path(system) / L"WindowsPowerShell/v1.0/powershell.exe", args, error)) {
        conn_.last_error = error;
        set_conn("failed", error);
        return fail("launch_failed", "The game could not be started.");
    }
    native_host_ = host;
    native_install_ = install->id;
    play_stage(2);
    return true;
#endif
}

bool Backend::connect(const std::string& id, std::string& code, std::string& message, bool retry) {
    if (!retry) {  // the player's own Join: a fresh run (an automatic reconnect comes with retry)
        join_retries_ = 0;
        reconnect_tries_ = 0;
        reconnecting_ = false;
    }
    retry_server_.clear();
    Server* s = find(id);
    if (!s || !visible(*s)) return code = "not_found", message = "no such server", false;
    if (s->source == "dev")
        return code = "not_connectable", message = "This is a sample listing: there is no server behind it.", false;
    if (s->host.empty() || (s->source == "directory" && is_runtime_package() && s->directory_pin.empty() && !pins_.count(pin_key(*s))))
        return code = "not_connectable", message = "This listing has no trusted connection details. Ask the owner for the address, port and TLS key.", false;
    if (client_ && client_->running())
        return code = "busy", message = "Already connected or connecting. Disconnect first.", false;
#ifdef SIXM_CONTROLLER_SHA256
    return runtime_connect(*s, code, message);
#endif
    const fs::path exe = client_exe();
    std::error_code ec;
    // Only SixM's own synthetic client is ever started (never any other game executable).
    if (exe.filename() != L"sixm-client.exe" || !fs::exists(exe, ec))
        return code = "client_missing",
               message = "sixm-client.exe was not found. Set the SixM folder in Settings (it contains client\\sixm-client.exe).",
               false;
    // Older SixM clients have fewer options: use only what this one understands.
    const ClientOptions opts = client_options();
    if (!opts.host && !is_loopback(s->host))
        return code = "client_too_old",
               message = "This sixm-client.exe can only join servers on this PC (it has no --host option). Point Settings at a newer SixM build.",
               false;
    std::wstring args = opts.host ? L"--host " + wide(s->host) + L" " : std::wstring();
    args += L"--port " + std::to_wstring(s->port) + L" --duration-ms " + std::to_wstring(settings_.session_minutes * 60000);
    if (opts.adapter) args += L" --adapter " + wide(settings_.adapter);
    // A008/A009: "quit" on stdin leaves gracefully (Bye) on gameplay servers.
    // A009 refuses --interactive on servers without gameplay; elsewhere Ctrl+C leaves gracefully.
    conn_interactive_ = opts.interactive && s->gameplay;
    if (conn_interactive_) args += L" --interactive 1";
    // A011 (contract with SixM's server): a signed-in, verified SixM account signs in with a
    // 5-minute join token, only on servers that say they take SixM accounts from this launcher's
    // account service, and only over TLS verified by a key pin. Without all of that the token is
    // never sent: the player joins with the developer sign-in, or without a character.
    // Audit B008-1/2: no plaintext fallback, and the audience is never the server's own claim.
    const bool signed_in = account_.state == "signed_in" && account_.verified && !account_base().empty();
    const bool sixm_server = s->auth.find("sixm") != std::string::npos && account_issuer_ok(*s);
    const bool use_account = signed_in && s->gameplay && sixm_server && s->tls != "off" && opts.login_file && opts.tls;
    if (signed_in && s->gameplay && !use_account) {
        if (s->auth.empty()) log("account", "this server does not say it takes SixM accounts; joining without your account");
        else if (s->auth.find("sixm") == std::string::npos) log("account", "this server does not take SixM accounts");
        else if (!account_issuer_ok(*s)) log("account", "this server trusts another account service (" + s->issuer + ")");
        else if (s->tls == "off") log("account", "this server has no encryption, so your account is not used there");
        else log("account", "this sixm-client.exe cannot sign in with a SixM account (no --login-file or --tls)");
    }
    // A009: the developer sign-in (synthetic:<name>) is opaque, validated characters only, as it
    // goes on the command line. It is also the fallback when an account join cannot go ahead.
    std::wstring plain_args = args;
    if (s->gameplay && opts.login && !settings_.login.empty() && valid_login(settings_.login))
        plain_args += L" --login " + wide(settings_.login);
    conn_ = Connection{};
    conn_.server_id = s->id;
    conn_.server_name = s->name;
    conn_.started = Clock::now();
    last_server_ = s->id;
    remember_recent(s->id);
    save();
    const std::string where = s->host + ":" + std::to_string(s->port);
    if (use_account) {
        const std::string sid = s->id;
        pin_changed_.clear();
        set_conn("launching", "Signing in to " + s->name);
        // The pin: an HTTPS directory's (the directory vouches for it), else the one this
        // launcher stored on first use for this address, else learn it now.
        if (!s->directory_pin.empty()) {
            join_with_account(sid, args, plain_args, where, s->directory_pin, false);
            return true;
        }
        if (auto it = pins_.find(pin_key(*s)); it != pins_.end()) {
            join_with_account(sid, args, plain_args, where, it->second, true);
            return true;
        }
        tls_probe(*s, [this, sid, args, plain_args, where](std::string pin, std::string error, bool no_tls) {
            Server* sv = find(sid);
            if (!sv || conn_.server_id != sid || conn_.state != "launching" || conn_.user_disconnect || client_) return;
            if (pin.empty()) {
                if (no_tls) { // audit B008-7: a server without TLS is joined without the account
                    log("account", "this server offers no encryption, so your account is not used there");
                    std::string code, message;
                    if (!start_client(plain_args, where, code, message)) log("client", message);
                    return;
                }
                conn_.last_error = "Could not set up a secure connection to this server: " + error;
                return set_conn("failed", conn_.last_error);
            }
            pins_[pin_key(*sv)] = pin;
            save();
            log("account", "remembering this server's key (first join): " + pin);
            join_with_account(sid, args, plain_args, where, pin, true);
        });
        return true;
    }
    return start_client(plain_args, where, code, message);
}

// Audit B008-1: pins belong to the address the player chose (or the directory listed), never to
// a server_id the server reports about itself.
std::string Backend::pin_key(const Server& s) { return "addr:" + s.host + ":" + std::to_string(s.port); }

// The join-token audience. A server_id counts only when something other than the server vouches
// for it: an HTTPS directory listing, or the gameplay.toml of the test server this launcher
// started. Otherwise the token names the address the player chose, so a server that claims
// another server's id cannot get a token that the other server would accept.
std::string Backend::trusted_audience(const Server& s) const {
    if (s.server_id_trusted && valid_server_id(s.server_id)) return s.server_id;
    if (s.source == "local" && local_.running && valid_server_id(local_server_id_)) return local_server_id_;
    return "addr:" + s.host + ":" + std::to_string(s.port);
}

bool Backend::account_issuer_ok(const Server& s) const {
    auto trim = [](std::string u) { while (!u.empty() && u.back() == '/') u.pop_back(); return u; };
    return !s.issuer.empty() && trim(s.issuer) == trim(account_base());
}

void Backend::tls_probe(const Server& s, std::function<void(std::string pin, std::string error, bool no_tls)> done) {
    const fs::path exe = client_exe();
    const std::string host = s.host;
    const int port = s.port;
    auto alive = alive_;
    run_task([this, alive, exe, host, port, done] {
        DWORD code = 1;
        const std::string out = run_capture(exe, L"--host " + wide(host) + L" --port " + std::to_wstring(port) + L" --query 1 --tls 1 --timeout-ms 2000",
                                            4000, &code);
        std::string pin, error = "the server did not answer over TLS";
        bool no_tls = false;
        if (auto st = find_event(out, "status")) {
            // Only the pin actually presented in this TLS handshake counts (peer_pin), never the claim.
            if (st->get_bool("secure") && valid_pin(st->get_string("peer_pin"))) pin = st->get_string("peer_pin"), error.clear();
            else error = "the server does not offer TLS", no_tls = true;
        }
        ui_post(alive, "the TLS check", [alive, pin, error, no_tls, done] {
            if (alive->load()) done(pin, error, no_tls);
        });
    });
}

void Backend::join_with_account(const std::string& sid, std::wstring args, std::wstring plain_args, const std::string& where,
                                const std::string& pin, bool own_pin) {
    Server* s = find(sid);
    if (!s || pin.empty()) return;
    conn_pin_own_ = own_pin;
    // B009: a key-bound server takes only "pin:<its key pin>": the pin this join verifies the TLS
    // connection with (--tls-pin below), so the token is useless on any server with another key.
    // Older A011 servers keep the B008 rule (a vouched-for server_id, else the address).
    const std::string audience = s->token_audience == "pin" ? "pin:" + pin : trusted_audience(*s);
    {
        account_call("POST", "/v1/join-token", obj({{"audience", audience}}), true,
                     [this, args, plain_args, sid, where, pin](int status, Value body, std::string, std::string error) {
                         if (conn_.server_id != sid || conn_.state != "launching" || conn_.user_disconnect || client_) return;
                         std::wstring a = args + L" --tls-pin " + wide(pin);
                         const std::string token = body.is_object() ? body.get_string("token") : std::string();
                         if (status == 200 && !token.empty() && token.size() < 3000) {
                             // A file only this user can read (the profile lives in %LOCALAPPDATA%); the
                             // client reads its first line and deletes it, and so does on_client_exit.
                             join_token_file_ = profile_dir_ / L"join.token";
                             std::ofstream f(join_token_file_, std::ios::binary | std::ios::trunc);
                             f << "sixm:" << token << "\n";
                             f.close();
                             a += L" --login-file \"" + join_token_file_.wstring() + L"\"";
                             log("account", "signed in to the server with your SixM account");
                         } else {
                             log("account", "no join token (" + (error.empty() ? "HTTP " + std::to_string(status) : error) +
                                                "): joining without your account");
                             a = plain_args;
                         }
                         std::string code, message;
                         if (!start_client(a, where, code, message)) log("client", message);
                     });
    }
}

bool Backend::start_client(const std::wstring& args, const std::string& where, std::string& code, std::string& message) {
    const fs::path exe = client_exe();
    std::error_code ec;
    if (exe.filename() != L"sixm-client.exe" || !fs::exists(exe, ec)) { // checked again: time has passed
        conn_.last_error = "sixm-client.exe was not found.";
        set_conn("failed", conn_.last_error);
        return code = "client_missing", message = conn_.last_error, false;
    }
    std::string err;
    if (!start_process(exe, args, err)) {
        client_.reset();
        conn_.last_error = err;
        set_conn("failed", err);
        return code = "launch_failed", message = err, false;
    }
    log("client", "started sixm-client.exe (pid " + std::to_string(client_->pid()) + ") for " + where);
    set_conn("launching", "Starting the SixM client");
    return true;
}

bool Backend::start_process(const fs::path& exe, const std::wstring& args, std::string& err) {
    phone_.reset();
    client_ = std::make_unique<Child>();
    auto alive = alive_;
    const bool ok = client_->start(
        exe, args,
        [this, alive](bool is_err, std::string line) {
            ui_post(alive, "the game client", [this, alive, is_err, line] {
                if (alive->load()) on_client_line(is_err, line);
            });
        },
        [this, alive](DWORD exit) {
            // Self-test: the first hand-over fails as when Windows is out of memory (tick_once hands it over again).
            if (selftest_lose_exit_.exchange(false)) throw std::bad_alloc();
            ui_post(alive, "the game client", [this, alive, exit] {
                if (alive->load()) on_client_exit(exit);
            });
        },
        err);
    if (!ok) client_.reset();
    return ok;
}

void Backend::disconnect(const std::string& reason) {
    retry_server_.clear();
    reconnecting_ = false;  // Leave or Cancel ends a run of automatic reconnects
    reconnect_tries_ = 0;
    phone_.reset();
    ++join_generation_;
    if (play_.active && (client_ || conn_.state == "launching")) play_end("cancelled");
    if (!client_ && conn_.state == "launching") { // cancelled while getting a join token
        conn_.user_disconnect = true;
        set_conn("idle", "Cancelled");
        return;
    }
    if (!client_ || !client_->running()) return;
    conn_.user_disconnect = true;
    set_conn("disconnecting", reason);
#ifdef SIXM_CONTROLLER_SHA256
    if (!cancel_file_.empty()) {
        client_->write_line("");
        std::ofstream(cancel_file_, std::ios::binary).close();
        client_->terminate_after(runtime_cleanup_timeout);
        return;
    }
#endif
    // A008/A009 clients leave gracefully on "quit" (and A009 also on Ctrl+C). Older clients end
    // on Ctrl+C; the server cleans the session up when the TCP connection closes. Anything still
    // running after 2.5 s is ended.
    if (conn_interactive_ && client_->write_line("quit")) log("client", "asked the client to leave (quit)");
    else log("client", client_->interrupt() ? "asked the client to leave (Ctrl+Break)" : "could not signal the client; ending it");
    client_->terminate_after(std::chrono::milliseconds(2500));
}

#ifdef SIXM_CONTROLLER_SHA256
void Backend::provide_runtime_admission() {
    // A verified server preflight arms one request. A new Join invalidates old callbacks.
    const std::string pin = std::move(admission_pin_);
    admission_pin_.clear();
    request_runtime_ticket(pin, false);
}

void Backend::request_runtime_ticket(const std::string& pin, bool retried) {
    const auto attempt = join_generation_;
    const auto fail = [this](const char* reason) {
        conn_.last_error = reason;
        set_conn("failed", conn_.last_error);
        if (client_) {
            client_->write_line("");
            client_->terminate_after(runtime_cleanup_timeout);
        }
    };
    if (!client_ || pin.empty() || !development_profile_.empty() ||
        account_.state != "signed_in" || !account_.verified || account_token_.empty())
        return fail("The runtime requested admission without a verified server and current account session.");
    set_conn("launching", retried ? "Connection interrupted. Retrying sign-in..." : "Authenticating for the ready game");
    account_call("POST", "/v1/join-token", obj({{"audience", "pin:" + pin}}), true,
        [this, attempt, fail, pin, retried, player = account_.player_id, started = Clock::now()](int status, Value body, std::string, std::string) {
            if (attempt != join_generation_ || !client_ || conn_.state != "launching" ||
                conn_.user_disconnect || runtime_phase_ != "admission_required") return;
            if (sixm::launcher::admission::retry_ticket(status, retried, Clock::now() - started)) {
                log("account", "retrying interrupted admission request once");
                return request_runtime_ticket(pin, true);
            }
            if (status == 0 || status == 408 || status == 429 || status >= 500)
{
                if (status == 0) account_refresh(); // says why on the Play and Account pages
                return fail("SixM could not reach the account service. Check your connection and click Join again.");
            }
            if (status == 409 && body.get_string("code") == "public_username_required") {
                account_.needs_public_username = true;
                emit("launcher.account", account_json());
                return fail("Choose a unique public username in Account before joining.");
            }
            const auto token = body.is_object() ? body.get_string("token") : std::string();
            if (status != 200 || token.empty() || token.size() > 3000 ||
                token.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") != std::string::npos)
                return fail("Account admission failed. Sign in again and retry.");
            if (!client_->write_line("sixm:" + token)) return fail("The runtime closed its private sign-in pipe.");
            if (!player.empty() && player == account_.player_id && overlay_ && runtime_trusted_ &&
                profile_token_ == account_token_ && account_.verified && !account_token_.empty() &&
                GetPrivateProfileIntW(L"phone", L"pooop", 1, (profile_dir_ / L"phone.ini").c_str()) == 1)
                phone_.arm(player);
        });
}
#endif

void Backend::on_client_line(bool is_stderr, const std::string& line) {
#ifdef SIXM_CONTROLLER_SHA256
    if (conn_.user_disconnect || conn_.state == "failed") return;
    const auto record = ui::json::parse(line);
    if (!is_stderr && record && record->is_object() && record->get_string("event") == "start_game") return start_game_for_join(record->get_string("isolated_host"));
    if (is_stderr || !record || !record->is_object() || record->get_string("event") != "launcher_state") return;
    const std::string state = record->get_string("state");
    const std::string detail = clean_text(record->get_string("message"), 240);
    if (!detail.empty()) runtime_detail_ = detail;
    if (state != runtime_phase_) {
        runtime_phase_ = state;
        runtime_deadline_ = Clock::now() + (state == "waiting_for_runtime" ? std::chrono::minutes(65) : std::chrono::minutes(5));
    }
    // Play reports: the controller's states are the attempt's stages; offline play ends once the game runs.
    if (const int stage = sixm::launcher::play::stage_for_runtime_state(state); stage > 0 && stage < sixm::launcher::play::kJoined)
        play_stage(stage);
    if (state == "offline" && play_.active && play_.mode == "offline") play_end("started");
    if (state == "failed") play_pending_code_ = record->get_string("code");
    if (state == "failed") runtime_reconnect_ = record->get_bool("reconnect", false);
    if (state == "admission_required") return provide_runtime_admission();
    if (state == "failed") {
        conn_.last_error = detail.empty() ? "Runtime join failed." : detail;
        set_conn("failed", conn_.last_error);
    } else if (state == "connected") {
        conn_.connected = Clock::now();
        if (reconnecting_) log("client", "reconnected to " + conn_.server_name);
        reconnecting_ = false;
        // B011: remember the last successful launch of the installation this join used.
        if (auto* used = find_install(conn_install_)) {
            used->last_launch = unix_ms();
            save();
        }
        set_conn("connected", detail);
    } else if (state == "disconnecting") set_conn("disconnecting", detail);
    else set_conn("launching", detail.empty() ? state : detail);
    return;
#endif
    if (is_stderr) {
        conn_.last_error = line;
        log("client", "error: " + line);
        return;
    }
    auto v = ui::json::parse(line);
    if (!v || !v->is_object()) {
        log("client", line);
        return;
    }
    const std::string ev = v->get_string("event");
    if (ev == "adapter") {
        log("client", "adapter " + v->get_string("name") + ", handshaking");
        set_conn("handshaking", "Joining " + conn_.server_name);
    } else if (ev == "active") {
        conn_.connected = Clock::now();
        conn_.join_ms = v->get_int("join_ms");
        conn_.session = v->get_int("session");
        conn_.entity = v->get_int("entity");
        log("client", "connected: session " + std::to_string(conn_.session) + ", joined in " +
                          std::to_string(conn_.join_ms) + " ms");
        set_conn("connected", "Connected to " + conn_.server_name);
    } else if (ev == "remote") {
        conn_.remotes[v->get_int("entity")] = Clock::now();
    } else if (ev == "leaving") { // A009: just before "stopped"
        log("client", "leaving (" + v->get_string("reason") + ")");
        if (conn_.state != "disconnecting") set_conn("disconnecting", "Leaving " + conn_.server_name);
    } else if (ev == "stopped") {
        log("client", "left the server");
    } else if (ev == "login") { // A008/A009
        conn_.login_text = clean_text(v->get_string("text"), 200);
        // A011 refusals start with a code; say what it means for the player.
        if (!v->get_bool("ok")) {
            const std::string t = conn_.login_text;
            if (t.rfind("wrong_audience", 0) == 0)
                conn_.login_text = "Your SixM account was not accepted: the sign-in pass did not match this server's address or key. If it is an older server, ask its owner to update it.";
            else if (t.rfind("wrong_issuer", 0) == 0)
                conn_.login_text = "This server trusts another account service.";
            else if (t.rfind("expired", 0) == 0 || t.rfind("not_yet_valid", 0) == 0)
                conn_.login_text = "Your sign-in pass was refused as expired. Check that this PC's clock is right, then join again.";
            else if (t.rfind("replayed", 0) == 0)
                conn_.login_text = "Your sign-in pass was already used. Join again.";
        }
        log("client", std::string("login ") + (v->get_bool("ok") ? "accepted: " : "refused: ") + conn_.login_text);
        if (!v->get_bool("ok")) conn_.last_error = "Login refused: " + conn_.login_text;
        emit("launcher.connection", connection_json());
    } else if (ev == "notice") {
        conn_.notice = clean_text(v->get_string("text"), 200);
        log("client", "notice: " + conn_.notice);
        emit("launcher.connection", connection_json());
    } else if (ev != "local_pose") {
        log("client", line);
    }
}

void Backend::on_client_exit(DWORD code) {
    const bool user = conn_.user_disconnect;
    const std::string err = conn_.last_error;
    log("client", "exited with code " + std::to_string(code));
    if (client_) {
        client_->join_after_exit();
        client_.reset();
    }
    if (!join_token_file_.empty()) { // the client deletes it after reading; make sure
        std::error_code ec;
        fs::remove(join_token_file_, ec);
        join_token_file_.clear();
    }
    if (!cancel_file_.empty()) {
        std::error_code ec;
        fs::remove(cancel_file_, ec);
        cancel_file_.clear();
    }
    if (is_runtime_package() && !user && (code != 0 || !err.empty())) {
        conn_.last_error = err.empty() ? "Runtime controller stopped (exit " + std::to_string(code) + "). Check the packaged runtime and host configuration." : err;
        // 0.2.43: a session that dropped after the join comes back by itself (the runtime said so: never a kick, ban,
        // refused sign-in or the player's Leave). A session that had lasted two minutes starts a fresh run of tries.
        if (runtime_reconnect_) {
            runtime_reconnect_ = false;
            if (conn_.connected != Clock::time_point{} && Clock::now() - conn_.connected >= std::chrono::minutes(2)) reconnect_tries_ = 0;
            if (schedule_reconnect(conn_.server_id, err.empty() ? "the runtime stopped" : err)) return;
        }
        reconnecting_ = false;
        return set_conn("failed", conn_.last_error);
    }
    if (user || (code == 0 && err.empty())) {
        conn_.last_error.clear();
        // SixM Online: an offline launch or Leave Online leaves the game open; say so (Join goes online with it).
        const bool gameOpen = runtime_phase_ == "offline" || runtime_phase_ == "disconnected";
        set_conn("idle", user ? "Disconnected" : gameOpen && !runtime_detail_.empty() ? runtime_detail_ : "Session ended");
    } else {
        std::string msg = err.empty() ? "The SixM client stopped (code " + std::to_string(code) + ")." : err;
        // A011: the server's key is not the one this launcher trusted. Nothing was sent; the
        // player decides (Trust new key) after checking with the server's owner.
        if (err.find("does not match the pin") != std::string::npos) {
            if (conn_pin_own_) {
                pin_changed_ = conn_.server_id;
                msg = "This server's security key has changed since you first joined. If its owner says they replaced it, choose Trust the new key; otherwise do not join.";
            } else { // audit B008-6: a directory's pin is not ours to override
                msg = "This server's security key does not match the one the server directory lists. Do not join; tell the server's owner.";
            }
        }
        if (err.find("wrong_audience") != std::string::npos)
            msg = "This server did not accept the sign-in pass for its address or key. If it is an older server, ask its owner to update it.";
        // A011: a key the server has not fetched yet ("unknown_key") is retried once after ~2 s.
        if (err.find("unknown_key") != std::string::npos && join_retries_ == 0) {
            join_retries_ = 1;
            retry_server_ = conn_.server_id;
            retry_at_ = Clock::now() + std::chrono::seconds(2);
            log("account", "the server does not know the account key yet; trying again in 2 s");
            set_conn("launching", "Signing in again");
            return;
        }
        if (msg.find("connection closed or timed out") != std::string::npos || msg.find("10061") != std::string::npos ||
            msg.find("connect") != std::string::npos)
            msg = "Could not reach the server, or it closed the connection (" + err + ").";
        conn_.last_error = msg;
        set_conn("failed", msg);
    }
}

bool Backend::schedule_reconnect(const std::string& server_id, const std::string& why) {
    const Server* server = server_id.empty() ? nullptr : find(server_id);
    if (conn_.user_disconnect || !server || !is_runtime_package() || reconnect_tries_ >= kReconnectTries) {
        if (reconnect_tries_ >= kReconnectTries) log("client", "automatic reconnect gave up after " + std::to_string(kReconnectTries) + " tries");
        reconnecting_ = false;
        reconnect_tries_ = 0;
        return false;
    }
    static constexpr int delays[kReconnectTries] = {5, 15, 30, 60}; // seconds before each try
    const int delay = delays[reconnect_tries_];
    ++reconnect_tries_;
    reconnecting_ = true;
    reconnect_server_name_ = server->name;
    retry_server_ = server_id;
    retry_at_ = Clock::now() + std::chrono::seconds(delay);
    runtime_deadline_ = retry_at_ + std::chrono::minutes(5);
    const std::string lost = conn_.last_error;
    log("client", "session lost (" + clean_text(why, 200) + "); reconnecting in " + std::to_string(delay) + " s (try " +
                      std::to_string(reconnect_tries_) + " of " + std::to_string(kReconnectTries) + ")");
    conn_ = Connection{};
    // server_id may have referred to the connection we just reset.
    conn_.server_id = retry_server_;
    conn_.server_name = server->name;
    conn_.last_error = lost;  // what happened, shown with the reconnect status
    set_conn("launching", "Connection to " + server->name + " lost. Reconnecting in " + std::to_string(delay) + " s (try " +
                              std::to_string(reconnect_tries_) + " of " + std::to_string(kReconnectTries) + "). Leave stops it.");
    return true;
}

#ifdef SIXM_CONTROLLER_SHA256
// Item 1 (0.2.43 audit): the runtime controller asks the launcher to start the game. Before, the controller started it as a
// hidden "powershell -EncodedCommand" through WMI (to leave this launcher's kill-on-close job), and antivirus rules that
// block process creation from WMI (Defender ASR, Kaspersky, Bitdefender) stopped it: "Game startup failed" with an empty
// sixm-start.err. The launcher starts Start-VisibleGame.ps1 itself: a normal, hidden "-File" process in no job (so the game
// still outlives the join and the launcher), and tells the controller its id on the private stdin pipe. Only the pinned
// script of this release, only for the prepared copy this join uses, once per join.
void Backend::start_game_for_join(const std::string& requested_root) {
    if (!client_ || game_start_answered_ || conn_.state != "launching" || native_host_.empty()) return;
    game_start_answered_ = true;
    const auto answer = [this](const std::string& line) {
        if (client_ && !client_->write_line(line)) log("client", "the runtime closed its pipe before the game started");
    };
    std::error_code ec;
    const fs::path root = native_host_.parent_path();
    const fs::path asked = fs::weakly_canonical(fs::path(wide(requested_root)), ec);
    if (ec || _wcsicmp(asked.lexically_normal().c_str(), root.lexically_normal().c_str()) != 0)
        return answer("game_starter_failed:SixM was asked to start another installation.");
    const fs::path script = exe_dir_ / L"Start-VisibleGame.ps1";
    wchar_t system[MAX_PATH]{};
    const auto n = GetSystemDirectoryW(system, MAX_PATH);
    if (!runtime_trusted_ || !n || n >= MAX_PATH || !fs::is_regular_file(script, ec))
        return answer("game_starter_failed:" + runtime_problem());
    const fs::path shell = fs::path(system) / L"WindowsPowerShell/v1.0/powershell.exe";
    // As the WMI start did: no -NonInteractive, a new console that is never shown.
    std::wstring cmd = L"\"" + shell.wstring() + L"\" -NoLogo -NoProfile -ExecutionPolicy Bypass -File " + path_arg(script) +
                       L" -IsolatedHost " + path_arg(root) + L" -ErrorFile " + path_arg(root / L"sixm-start.err");
    if (const auto* active = find_install(native_install_))
        cmd += rdna_fork_arg(active->host, active->rdna, active->host_dir, script);
    if (join_own_models_) {
        std::ifstream in(script, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const std::wstring with = sixm::launcher::own_models_arg(join_own_models_, text);
        cmd += with;
        if (!with.empty()) log("client", "the game is started with SixM's own models for this server");
    }
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    // Out of any job this launcher may itself run in (CREATE_BREAKAWAY_FROM_JOB), where that job allows it.
    BOOL ok = CreateProcessW(shell.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                             CREATE_NEW_CONSOLE | CREATE_BREAKAWAY_FROM_JOB | CREATE_UNICODE_ENVIRONMENT, nullptr,
                             exe_dir_.c_str(), &si, &pi);
    if (!ok && GetLastError() == ERROR_ACCESS_DENIED)
        ok = CreateProcessW(shell.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE | CREATE_UNICODE_ENVIRONMENT,
                            nullptr, exe_dir_.c_str(), &si, &pi);
    if (!ok) {
        const DWORD error = GetLastError();
        log("client", "could not start the game (Windows error " + std::to_string(error) + ")");
        return answer("game_starter_failed:Windows did not start the game (error " + std::to_string(error) +
                      "). Security software may have blocked it: allow SixM in your antivirus, then retry.");
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    log("client", "started the game for this join (Start-VisibleGame.ps1, pid " + std::to_string(pi.dwProcessId) + ")");
    answer("game_starter:" + std::to_string(pi.dwProcessId));
}
#else
void Backend::start_game_for_join(const std::string&) {}
#endif

// ---- local test server ---------------------------------------------------------------------

bool Backend::start_local(std::string& message) {
    if (is_runtime_package())
        return message = "Use the Private server procedure in the package's START-HERE.md to provision and start the authenticated freeroam preset.", false;
    if (server_ && server_->running()) return message = "already running", false;
    const fs::path exe = server_exe();
    std::error_code ec;
    if (exe.filename() != L"sixm-server.exe" || !fs::exists(exe, ec))
        return message = "sixm-server.exe was not found. Set the SixM folder in Settings (it contains server\\sixm-server.exe).",
               false;
    local_ = Local{};
    local_.starting = true;
    local_.diagnostics = server_diagnostics_ != 0; // unknown (-1) or supported (1): ask for statistics
    server_ = std::make_unique<Child>();
    auto alive = alive_;
    // Older SixM servers have no --diagnostics-ms; they are restarted without it (below).
    std::wstring args = L"--port " + std::to_wstring(settings_.local_port) + L" --hz " + std::to_wstring(settings_.local_hz);
    if (local_.diagnostics) args += L" --diagnostics-ms 1000";
    // A008+/A011: SixM's data folder (gameplay.toml: sign-in modes, server_id, [auth] issuer; the
    // TLS key in data\state\tls) when the install has one beside the server or at its root.
    fs::path data;
    for (const fs::path& d : {exe.parent_path() / L"data", fs::path(settings_.sixm_root) / L"data"})
        if (data.empty() && fs::exists(d / L"gameplay.toml", ec)) data = d;
    local_.data = !data.empty() && server_data_ != 0;
    if (local_.data) args += L" --data \"" + data.wstring() + L"\"";
    // The id this server will use ([gameplay] server_id): trusted as the join-token audience
    // because it comes from the file we start it with, not from the server's answer.
    local_server_id_.clear();
    if (local_.data) {
        std::ifstream toml(data / L"gameplay.toml");
        std::string line, section;
        while (std::getline(toml, line)) {
            const auto first = line.find_first_not_of(" \t");
            if (first == std::string::npos || line[first] == '#') continue;
            if (line[first] == '[') { section = line.substr(first, line.find(']') - first + 1); continue; }
            if (section != "[gameplay]" || line.compare(first, 9, "server_id") != 0) continue;
            const auto q1 = line.find('"'), q2 = q1 == std::string::npos ? q1 : line.find('"', q1 + 1);
            if (q2 != std::string::npos) local_server_id_ = line.substr(q1 + 1, q2 - q1 - 1);
            break;
        }
        if (!valid_server_id(local_server_id_)) local_server_id_.clear();
    }
    std::string err;
    const bool ok = server_->start(
        exe, args,
        [this, alive](bool is_err, std::string line) {
            ui_post(alive, "the local test server", [this, alive, is_err, line] {
                if (alive->load()) on_server_line(is_err, line);
            });
        },
        [this, alive](DWORD exit) {
            ui_post(alive, "the local test server", [this, alive, exit] {
                if (!alive->load()) return;
                log("server", "test server exited with code " + std::to_string(exit));
                const bool retry = local_.starting && (local_.diagnostics || local_.data) && local_.unknown_option;
                local_.running = local_.starting = false;
                if (server_) {
                    server_->join_after_exit();
                    server_.reset();
                }
                if (retry) { // an older server: run it without statistics, count players from its events
                    if (!local_.unknown_data && local_.diagnostics) {
                        server_diagnostics_ = 0;
                        log("server", "this sixm-server.exe has no statistics output; using join and cleanup events");
                    } else {
                        server_data_ = 0;
                        log("server", "this sixm-server.exe has no --data option; starting it without SixM's data folder");
                    }
                    std::string msg;
                    if (!start_local(msg)) log("server", "restart failed: " + msg);
                    return;
                }
                if (Server* s = find("local")) s->players.reset();
                emit("launcher.local", local_json());
                ping("local");
            });
        },
        err);
    if (!ok) {
        server_.reset();
        local_.starting = false;
        return message = err, false;
    }
    log("server", "started sixm-server.exe (pid " + std::to_string(server_->pid()) + ") on 127.0.0.1:" +
                      std::to_string(settings_.local_port));
    emit("launcher.local", local_json());
    return true;
}

void Backend::stop_local() {
    if (!server_ || !server_->running()) return;
    log("server", "stopping the test server");
    // Ctrl+C lets it retire peers and write its final statistics; terminate after 3 s.
    server_->interrupt();
    server_->terminate_after(std::chrono::milliseconds(3000));
}

void Backend::on_server_line(bool is_stderr, const std::string& line) {
    if (is_stderr) {
        if (line.find("unknown server option") != std::string::npos) {
            local_.unknown_option = true;
            local_.unknown_data = line.find("--data") != std::string::npos;
        }
        log("server", "error: " + line);
        return;
    }
    auto v = ui::json::parse(line);
    if (!v || !v->is_object()) {
        log("server", line);
        return;
    }
    const std::string ev = v->get_string("event");
    if (ev == "listen") {
        if (local_.diagnostics) server_diagnostics_ = 1;
        local_.running = true;
        local_.starting = false;
        local_.port = static_cast<int>(v->get_int("port"));
        log("server", "listening on port " + std::to_string(local_.port) + " at " + std::to_string(v->get_int("hz")) + " Hz");
        if (Server* s = find("local")) {
            s->port = local_.port;
            s->players = 0;
        }
        emit("launcher.local", local_json());
        ping("local");
    } else if (ev == "server_stats") {
        local_.stats = v.value();
        if (Server* s = find("local")) {
            s->players = static_cast<int>(v->get_int("clients_playing"));
            emit("launcher.server", server_json(*s));
        }
        emit("launcher.local", local_json());
    } else {
        // Players from lifecycle events (servers without statistics, and between snapshots).
        if (ev == "join") {
            ++local_.joins;
            local_.sessions.insert(v->get_int("session"));
        } else if (ev == "cleanup") {
            local_.sessions.erase(v->get_int("session"));
        }
        // Latency checks open and close a connection without joining: session 0. Not worth logging.
        if (ev == "cleanup" && v->get_int("session") == 0) return;
        if ((ev == "join" || ev == "cleanup") && !local_.diagnostics) {
            if (Server* s = find("local")) {
                s->players = static_cast<int>(local_.sessions.size());
                emit("launcher.server", server_json(*s));
            }
            emit("launcher.local", local_json());
        }
        log("server", line);
    }
}

// ---- B006: game installation (compatibility hosts) ----------------------------------------------

namespace {
// Hosts the launcher knows by name. Larp is the private alpha host. VODKA (a Larp fork) was
// source-reviewed in SixM A015: same mods loader, version read from its release build ID; it
// is "experimental" until a live session. Whiplash was assessed (SixM A003/A014): it has no
// extension interface SixM can use, so it cannot join. The others are not assessed.
// The full per-capability matrix is SixM tools/hosts/host-profiles.json.
struct HostKind {
    const char* id;
    const char* label;
    const char* status; // experimental | unsupported
    const char* note;
};
const HostKind kHosts[] = {
    {"whiplash", "Whiplash", "unsupported", "Whiplash is recognised. Multiplayer requires a supported extension loader."},
    {"larp-amd", "larp-amd", "experimental", "larp-amd 4.7 to 4.7.3 (iceboerg00): a LarpCity fork for AMD cards with an older mods loader. SixM prepares its own copy from your larp-amd ZIP, with ViceHook in its own folder so nothing loads twice; not yet verified in a live session."},
    {"vodka", "VODKA", "experimental", "Choose the folder containing vodka.exe. SixM makes a separate copy."},
    {"larp", "Larp", is_runtime_package() ? "experimental" : "unsupported", is_runtime_package() ? "LarpCity 1.3.1, 1.3.0 or the 1.4-rc.1 pre-release, for NVIDIA, AMD or Intel Arc (only 1.3.0 for NVIDIA is verified in a live session). Join checks the staged host, game and runtime versions." : "Recognised by file name only."},
    {"darnier", "Darnier", "unsupported", "Not assessed by SixM. Recognised by file name only."},
    {"foxhound", "Foxhound", "unsupported", "Not assessed by SixM. Recognised by file name only."},
    {"custom", "Custom host", "unsupported", "A host SixM does not know. Its behaviour is unknown."},
};
// The hosts above plus every other port the catalogue recognises (host_catalog.hpp), which can be
// selected so the launcher explains why it cannot join. "Custom host" stays last.
const std::vector<HostKind>& host_kinds() {
    static const std::vector<HostKind> all = [] {
        std::vector<HostKind> v(std::begin(kHosts), std::end(kHosts) - 1);
        for (const auto& p : sixm::launcher::hosts::ports()) {
            if (*p.host || std::any_of(v.begin(), v.end(), [&](const HostKind& h) { return std::string(h.id) == p.id; })) continue;
            v.push_back({p.id, p.label, "unsupported", *p.message ? p.message : p.reason}); // the player's sentence; details on hover
        }
        v.push_back(*(std::end(kHosts) - 1));
        return v;
    }();
    return all;
}
const HostKind* host_kind(const std::string& id) {
    for (const auto& h : host_kinds())
        if (id == h.id) return &h;
    return nullptr;
}
/// The catalogue's answer for a folder, for the page: which port it is and, if it is not this profile's
/// host, the host to choose (or why none can join).
Value port_json(const std::wstring& dir, bool read_build_ids) {
    const auto d = sixm::launcher::hosts::identify(fs::path(dir), read_build_ids);
    if (!d.found) return Value();
    return obj({{"id", d.id}, {"label", d.label}, {"family", d.family}, {"host", d.host.empty() ? Value() : Value(d.host)},
                {"version", d.version}, {"version_source", d.version_source}, {"reason", d.reason}, {"message", d.message},
                {"instead", d.instead_url.empty() ? Value() : obj({{"label", d.instead_label}, {"url", d.instead_url}})},
                {"root", utf8(d.root.wstring())}, {"selectable", host_kind(d.host.empty() ? d.id : d.host) != nullptr},
                // The host to choose in the Installations list.
                {"choice", !d.host.empty() && sixm::launcher::hosts::other_port(d.id) ? std::string(sixm::launcher::hosts::kOtherPort)
                           : d.id == "larp-more-better" || d.id == "vodka-rdna" ? d.id : d.host.empty() ? d.id : d.host}});
}

/// The same for an installation that is VODKA RDNA (chosen, or a release SixM knows): a VODKA folder without RDNA's marks
/// is then named VODKA RDNA too, as Prepare and Join treat it (-Fork vodka-rdna).
Value port_for(Value port, bool rdna) {
    if (rdna && port.is_object() && port.get_string("id") == "vodka")
        if (const auto* fork = sixm::launcher::hosts::port("vodka-rdna")) port.set("id", fork->id), port.set("label", fork->label);
    return port;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

/// The releases SixM prepares: SixM tools/hosts/host-profiles.json, hosts[].versions with a usable status. The packaged
/// launcher reads the copy shipped beside it (hosts\host-profiles.json, pinned by the runtime manifest and held open
/// with the runtime files); other builds, and a copy that cannot be read, use the table below. A new release is one row
/// in host-profiles.json, not a launcher change.
struct Releases {
    /// LarpCity, as BUILD.txt names it for every graphics package ("1.3.1", "1.4-rc.1"); Prepare and Join check the
    /// exact build by its hash.
    std::vector<std::string> larp = {"1.3.0", "1.3.1", "1.4-rc.1"};
    /// VODKA: the release tag commit vodka.exe carries as its build ID, and the version.
    std::vector<std::pair<std::string, std::string>> vodka = {
        {"8be93df575c3", "rdna-1.4.0"}, // VODKA RDNA 1.4.0 (VGLALALA/vodka-rdna), an AMD fork prepared like VODKA
        {"901ec6ca149c", "0.5.4"}, {"ad61e45734ef", "0.7.0"}, {"0585b4086b34", "0.7.1"}, {"eeb86aeed707", "0.7.2"}, {"8ae22b02f19c", "0.7.3"}, {"fba7fab2a79d", "0.7.4"}, {"926b76cb0a93", "0.7.5"},
        {"0f331e0875b1", "0.7.6"}, {"6a4f304a73eb", "0.7.7"}, {"7fc1ea06e380", "0.8.0"}, {"da4549a76632", "0.8.1"}};
    /// VODKA builds known by their build ID alone (host-profiles.json commit_only): named, but not tested by SixM.
    std::vector<std::pair<std::string, std::string>> named;
    /// Larp More Better, as SixM names it ("lmb-0.8.1").
    std::vector<std::string> lmb = {"lmb-0.6.0"};
    std::string source = "built in";
};
Releases& releases() {
    static Releases table;
    return table;
}
bool larp_release(const std::string& version) {
    const auto& v = releases().larp;
    return std::find(v.begin(), v.end(), version) != v.end();
}
/// Lenient host policy (0.2.41): a build of a known host that SixM has not reviewed is allowed with this
/// warning and prepared like the newest reviewed release (SixM tools/hosts/host-profiles.json "unreviewed_builds").
std::string unreviewed_warning(const std::string& host, const std::string& version) {
    return "SixM hasn't tested " + host + " " + (version.empty() ? std::string("this build") : version) + " yet: it should work; tell us if something breaks.";
}
bool lmb_release(const std::string& version) {
    const auto& v = releases().lmb;
    return std::find(v.begin(), v.end(), version) != v.end();
}
bool vodka_release(const std::string& version) {
    for (const auto& [commit, known] : releases().vodka)
        if (known == version) return true;
    return false;
}
/// VODKA RDNA (VGLALALA/vodka-rdna, the AMD fork), which SixM prepares and starts as host "vodka". A player's own folder
/// says which it is (hosts::vodka_rdna_folder: play.ps1, or the fork's README line "# vodka-rdna", beside vodka.exe; the
/// same rule as SixM's Prepare and Join scripts); a prepared copy by its release ("rdna-<version>") or by what the player
/// chose ("VODKA RDNA (AMD Radeon)"), which Prepare and Join are told (-Fork vodka-rdna, rdna_fork_arg).
bool rdna_folder(const std::wstring& host_dir) {
    return !host_dir.empty() && sixm::launcher::hosts::vodka_rdna_folder(fs::path(host_dir));
}
/// The rule below, for a folder that was already looked at (FolderFacts::rdna_marks).
bool rdna_by_marks(const std::string& host, bool chosen, bool marks, const std::string& version) {
    // Vodka Continued on a Radeon card with "VODKA RDNA" chosen is still Vodka Continued.
    return host == "vodka" && version.rfind("continued-", 0) != 0 && (chosen || version.rfind("rdna-", 0) == 0 || marks);
}
bool vodka_rdna(const std::string& host, bool chosen, const std::wstring& host_dir, const std::string& version) {
    if (host != "vodka") return false;
    // 0.2.41.8: what the player chose wins. Before, a folder with vodka.exe and no play.ps1 turned "VODKA RDNA (AMD
    // Radeon)" back into "VODKA (NVIDIA RTX)" at once, so an AMD player whose folder lacked play.ps1 could not pick it.
    if (chosen || version.rfind("rdna-", 0) == 0) return true;
    return rdna_folder(host_dir);
}
/// A VODKA folder that is not VODKA RDNA although RDNA is chosen: the Installations page says so. Only when its
/// vodka.exe is a VODKA (NVIDIA) release SixM knows by its build ID: a folder without RDNA's marks and with a build
/// SixM has not reviewed (a custom or newer RDNA build) can be VODKA RDNA, and the player's choice stands.
bool rdna_folder_mismatch(const std::string& host, bool rdna, const FolderFacts& folder, const std::string& version) {
    return host == "vodka" && rdna && folder.vodka_exe && !folder.rdna_marks && version.rfind("rdna-", 0) != 0 && vodka_release(version);
}
/// A release as players read it after its host's name: "rdna-1.4.0" is VODKA RDNA "1.4.0", "continued-1.1.1" Vodka Continued
/// "1.1.1", "lmb-0.8.1" Larp More Better "0.8.1".
std::string shown_version(const std::string& version) {
    for (const std::string prefix : {"rdna-", "continued-", "lmb-"})
        if (version.rfind(prefix, 0) == 0) return version.substr(prefix.size());
    return sixm::launcher::hosts::shown_port_version(version);  // "coroq-1.5.1"
}
/// Which port host "vodka" is, by name: another port's own name, VODKA RDNA (chosen or marked), Vodka Continued (its release or its renamed program), or VODKA.
std::string vodka_name(bool rdna, const FolderFacts& folder, const std::string& version) {
    if (!folder.other_label.empty()) return folder.other_label;
    if (version.rfind("continued-", 0) == 0 || folder.port_id == "vodka-continued") return "Vodka Continued";
    return rdna ? "VODKA RDNA" : "VODKA";
}
/// Larp More Better, prepared as host "larp-amd": chosen, its release, or the marks in the player's folder.
bool lmb_by_marks(const std::string& host, bool chosen, const FolderFacts& folder, const std::string& version) {
    return host == "larp-amd" && (chosen || version.rfind("lmb-", 0) == 0 || folder.port_id == "larp-more-better");
}
/// The host family a choice of the Installations list is prepared as.
std::string family_of(const std::string& choice) {
    return choice == "vodka-rdna" || choice == "vodka-continued" || sixm::launcher::hosts::other_port(choice) ? "vodka" : choice == "larp-more-better" ? "larp-amd" : choice;
}
constexpr const char* kOtherNote =
    "Coroq, Victory Bogdy, Kelvaroq, PegasusVI, Darner, TEQUILA, Nerr, Larp More Better 0.9 and most other ports. SixM makes a "
    "separate copy from your folder (no ZIP needed). Start the port once with its own launcher and load into the game first.";
constexpr const char* kLmbNote =
    "Larp More Better 0.6 to 0.8.1, for NVIDIA, AMD and Intel cards. SixM makes a separate copy from your folder (no ZIP needed). "
    "Start it once with its own launcher and load into the game first.";
constexpr const char* kRdnaNote =
    "VODKA RDNA is VODKA for AMD Radeon cards (VGLALALA/vodka-rdna; SixM reviewed 1.4.0). SixM prepares it like VODKA, "
    "from your VODKA RDNA folder (no ZIP needed). Start it once with its own launcher and load into the game first.";

/// A VODKA release (SixM host-profiles.json) from the 'VODKA-BUILD-ID:<commit12>-<stamp>;' marker
/// its release script embeds in vodka.exe. The file is read, never run. "" if absent or unknown;
/// "build <commit12>" for a build SixM has not reviewed.
std::string vodka_version(const fs::path& exe) {
    std::error_code ec;
    if (fs::file_size(exe, ec) > 128u*1024u*1024u || ec) return {};
    std::ifstream in(exe, std::ios::binary);
    const auto commit = sixm::launcher::discovery::build_id(in);
    if (commit.empty()) return {};
    for (const auto& [id, version] : releases().vodka)
        if (commit == id) return version;
    for (const auto& [id, version] : releases().named)
        if (commit == id) return version;
    return "build " + commit;
}

/// FileVersion / ProductVersion from a program's version resource (metadata only).
std::string file_version(const fs::path& exe) {
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(exe.c_str(), &handle);
    if (!size) return {};
    std::vector<unsigned char> data(size);
    if (!GetFileVersionInfoW(exe.c_str(), 0, size, data.data())) return {};
    VS_FIXEDFILEINFO* fixed = nullptr;
    UINT len = 0;
    if (VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&fixed), &len) && fixed && fixed->dwFileVersionMS) {
        return std::to_string(HIWORD(fixed->dwFileVersionMS)) + "." + std::to_string(LOWORD(fixed->dwFileVersionMS)) + "." +
               std::to_string(HIWORD(fixed->dwFileVersionLS)) + "." + std::to_string(LOWORD(fixed->dwFileVersionLS));
    }
    return {};
}

/// "v2.0", "2.1.3" ... in a folder name.
std::string version_in_name(const std::string& name) {
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(name[i])) || (i > 0 && std::isalnum(static_cast<unsigned char>(name[i - 1])) && name[i - 1] != 'v' && name[i - 1] != 'V'))
            continue;
        std::size_t j = i;
        while (j < name.size() && (std::isdigit(static_cast<unsigned char>(name[j])) || name[j] == '.')) ++j;
        std::string v = name.substr(i, j - i);
        while (!v.empty() && v.back() == '.') v.pop_back();
        if (v.find('.') != std::string::npos) return v;
        i = j;
    }
    return {};
}

/// XML attribute value from a small text file (package manifests), without a full parser.
std::string xml_attr(const std::string& xml, const std::string& element, const std::string& attr) {
    std::size_t e = 0;
    for (;; ++e) { // the whole element name: "<Executable " but not "<ExecutableList>"
        e = xml.find("<" + element, e);
        if (e == std::string::npos) return {};
        const char next = e + 1 + element.size() < xml.size() ? xml[e + 1 + element.size()] : '>';
        if (next == ' ' || next == '/' || next == '>' || next == '\t' || next == '\r' || next == '\n') break;
    }
    const std::size_t end = xml.find('>', e);
    const std::string tag = xml.substr(e, end == std::string::npos ? std::string::npos : end - e);
    const std::size_t a = tag.find(" " + attr + "=\"");
    if (a == std::string::npos) return {};
    const std::size_t v = a + attr.size() + 3;
    const std::size_t q = tag.find('"', v);
    return q == std::string::npos ? std::string() : trim_name(tag.substr(v, q - v), 128);
}

std::string read_small(const fs::path& p) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec) || fs::file_size(p, ec) > (1u << 20)) return {};
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

/// Reads the release table from SixM's host-profiles.json (see Releases). Leaves the built-in table when the file is
/// missing, unreadable, or lists nothing usable for a host.
void load_releases(const fs::path& file) {
    std::string text = read_small(file);
    if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
    const auto doc = ui::json::parse(text);
    const Value* hosts = doc && doc->is_object() ? doc->find("hosts") : nullptr;
    if (!hosts || !hosts->is_array()) return;
    const auto token = [](const std::string& v, std::size_t max) {
        return !v.empty() && v.size() <= max && v.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") == std::string::npos;
    };
    Releases loaded;
    loaded.larp.clear();
    loaded.vodka.clear();
    loaded.lmb.clear();
    for (const auto& h : hosts->as_array()) {
        if (!h.is_object()) continue;
        const Value* versions = h.find("versions");
        if (!versions || !versions->is_array()) continue;
        const std::string id = h.get_string("id");
        for (const auto& v : versions->as_array()) {
            if (!v.is_object()) continue;
            const std::string status = v.get_string("status"), version = v.get_string("version");
            if (!token(version, 24) || (status != "experimental" && status != "supported-unverified" && status != "verified-live" && status != "verified-runtime"))
                continue;
            if (id == "larp") {
                // "1.3.1-amd" and "1.4-rc.1-arc" are graphics packages of 1.3.1 and 1.4-rc.1: BUILD.txt names the release.
                std::string base = version;
                for (const char* gpu : {"-amd", "-arc"})
                    if (base.size() > 4 && base.compare(base.size() - 4, 4, gpu) == 0) base.erase(base.size() - 4);
                if (std::find(loaded.larp.begin(), loaded.larp.end(), base) == loaded.larp.end()) loaded.larp.push_back(base);
            } else if (id == "vodka") {
                const std::string commit = v.get_string("build_commit");
                if (commit.size() == 12 && commit.find_first_not_of("0123456789abcdef") == std::string::npos)
                    (v.get_bool("commit_only") ? loaded.named : loaded.vodka).emplace_back(commit, version);
            } else if (id == "larp-amd" && version.rfind("lmb-", 0) == 0) {
                loaded.lmb.push_back(version);
            }
        }
    }
    auto& table = releases();
    if (!loaded.larp.empty()) table.larp = loaded.larp;
    if (!loaded.vodka.empty()) table.vodka = loaded.vodka, table.named = loaded.named;
    if (!loaded.lmb.empty()) table.lmb = loaded.lmb;
    if (!loaded.larp.empty() || !loaded.vodka.empty()) table.source = utf8(file.wstring());
}

// Discovery reads local metadata only. Preparation verifies build and archive hashes before use.
bool local_directory(const fs::path& path) {
    if (!path.is_absolute() || path.native().rfind(L"\\\\", 0) == 0) return false;
    const auto attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attrs & FILE_ATTRIBUTE_REPARSE_POINT);
}

fs::file_time_type latest_save(const fs::path& host) {
    std::error_code ec;
    auto latest = fs::file_time_type::min();
    const auto root = host / L"data/7952987A/saves";
    if (!local_directory(root)) return latest;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
    for (unsigned count = 0; it != end && !ec && count < 1024; it.increment(ec), ++count) {
        const auto attrs = GetFileAttributesW(it->path().c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) {
            it.disable_recursion_pending();
            continue;
        }
        if (it.depth() >= 7) it.disable_recursion_pending();
        if (attrs & FILE_ATTRIBUTE_DIRECTORY) continue;
        const auto name = it->path().filename().wstring();
        if (name != L"manifest" && name.find_first_not_of(L"0123456789") != std::wstring::npos) continue;
        if (it->file_size(ec) > 0 && !ec) {
            const auto time = it->last_write_time(ec);
            if (!ec) latest = std::max(latest, time);
        }
    }
    return latest;
}

// Read the port's own game hint before suggesting folders found by the directory walk.
fs::path game_hint(const fs::path& folder, bool larp) {
    namespace scan = sixm::launcher::discovery;
    const auto game = [](const fs::path& path) {
        return scan::safe(path) && scan::regular(path / L"game_scarlett_master.exe");
    };
    const auto file = folder / (larp ? L"game-dir.txt" : L"launcher-config.json");
    if (!scan::safe(folder) || !scan::regular(file)) return {};
    auto text = read_small(file);
    if (text.rfind("\xef\xbb\xbf", 0) == 0) text.erase(0, 3);
    if (larp) {
        text.erase(text.find_last_not_of(" \r\n\t") + 1);
        const fs::path dir(wide(text));
        return game(dir) ? dir : fs::path{};
    }
    const auto doc = ui::json::parse(text);
    fs::path found;
    unsigned inspected = 0;
    std::function<void(const Value&, int)> walk = [&](const Value& v, int depth) {
        if (!found.empty() || depth > 4 || ++inspected > 256) return;
        if (v.is_string() && v.as_string().size() < 1024) {
            const fs::path dir(wide(v.as_string()));
            if (game(dir)) found = dir;
            else if (game(dir.parent_path())) found = dir.parent_path();
        } else if (v.is_object()) {
            for (const auto& pair : v.as_object()) walk(pair.second, depth + 1);
        } else if (v.is_array()) {
            for (const auto& item : v.as_array()) walk(item, depth + 1);
        }
    };
    if (doc) walk(doc.value(), 0);
    return found;
}

/// Another port (hosts::other_port) in a folder chosen as host "vodka", or in SixM's prepared copy of one: its marker names it.
struct OtherPort {
    bool found = false, prepared = false;
    std::string id, label, version, source, message;  // `message`: why SixM cannot use it as it is
    fs::path program;
};
OtherPort other_port_in(const fs::path& dir) {
    namespace hosts = sixm::launcher::hosts;
    OtherPort out;
    std::error_code ec;
    const auto data = read_small(dir.parent_path() / L"sixm-host-profile.json");
    if (const auto doc = ui::json::parse(data.rfind("\xEF\xBB\xBF", 0) == 0 ? data.substr(3) : data); doc && doc->is_object() && doc->get_string("host") == "vodka") {
        const Value* port = doc->find("port");
        const fs::path program = dir / L"bin" / L"vodka.exe";
        if (!port || !port->is_object() || !fs::is_regular_file(program, ec)) return out;
        const std::string version = doc->get_string("host_version");
        const bool plain = version.size() <= 64 && version.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") == std::string::npos;
        out = {true, true, doc->get_string("fork"), clean_text(port->get_string("label"), 40), plain ? version : std::string(), "SixM preparation", {}, program};
        return out;
    }
    auto d = hosts::identify(dir, false);
    // bin\larp.exe without LarpCity's own start script is another port's.
    if (d.id == "larp" && !fs::is_regular_file(d.root / L"bin" / L"launch.ps1", ec)) d = hosts::identify_unknown(d.root);
    if (!d.found || !hosts::other_port(d.id)) return out;
    out = {true, false, d.id, d.label, d.version_prefix + (d.version.empty() ? std::string("build") : d.version), d.version_source, d.message, d.program};
    return out;
}

/// What is in a host folder: the program (or configuration) that identifies the host, and its version.
Value inspect_host(const std::string& kind, const std::wstring& dir) {
    std::error_code ec;
    if (dir.empty()) return obj({{"state", "not_set"}});
    if (!fs::is_directory(dir, ec)) return obj({{"state", "missing"}, {"message", "This folder does not exist."}});
    // A port the launcher knows only from the catalogue: found when the catalogue names it in this folder.
    if (const auto* port = sixm::launcher::hosts::port(kind); port && !*port->host) {
        const auto d = sixm::launcher::hosts::identify(fs::path(dir), false);
        if (!d.found || d.id != kind)
            return obj({{"state", "not_recognised"}, {"message", "No " + std::string(port->label) + " files found here."}});
        return obj({{"state", "found"}, {"program", Value()}, {"marker", Value()}, {"version", d.version},
                    {"version_source", d.version_source}});
    }
    if (kind == "vodka") {
        if (const auto other = other_port_in(fs::path(dir)); other.found) {
            if (!other.message.empty()) return obj({{"state", "not_recognised"}, {"message", other.message}});
            return obj({{"state", "found"}, {"program", utf8(other.program.wstring())}, {"marker", Value()}, {"version", other.version}, {"version_source", other.source}});
        }
    }
    const std::string key = kind == "custom" ? std::string() : kind;
    fs::path program, marker;
    for (const fs::path sub : {fs::path(), fs::path(L"bin"), fs::path(L"target") / L"release"}) {
        const fs::path d = fs::path(dir) / sub;
        if (!fs::is_directory(d, ec)) continue;
        for (const auto& e : fs::directory_iterator(d, fs::directory_options::skip_permission_denied, ec)) {
            if (!e.is_regular_file(ec)) continue;
            const std::string name = lower(utf8(e.path().filename().wstring()));
            const std::string ext = lower(utf8(e.path().extension().wstring()));
            const bool named = key.empty() || name.find(key) != std::string::npos;
            if (ext == ".exe" && named && program.empty()) program = e.path();
            if (kind == "vodka" && name == "vodka.exe") program = sixm::launcher::hosts::vodka_program(d);
            if (kind == "vodka" && name == "vodka-continued.exe") program = e.path();
            if (kind == "larp-amd" && name == "larp.exe") program = e.path();
            // Whiplash ships configuration and run scripts beside or instead of the runner.
            if (kind == "whiplash" && marker.empty() &&
                (name == "whiplash.ini" || name == "whiplash.toml" || name == "run-whiplash.ps1"))
                marker = e.path();
        }
    }
    if (program.empty() && marker.empty())
        return obj({{"state", "not_recognised"},
                    {"message", kind == "custom" ? "No program found in this folder." : "No " + std::string(host_kind(kind)->label) + " files found here."}});
    std::string version = program.empty() ? std::string() : file_version(program);
    std::string source = version.empty() ? std::string() : "file version";
    if (kind == "vodka" && !program.empty()) {
        version = vodka_version(program);
        source = version.empty() ? std::string() : "build ID";
    }
    if (kind == "larp") {
        // B011: Larp releases name themselves on BUILD.txt's first line ("LarpCity v1.3.0 - ...").
        const std::string build = read_small(fs::path(dir) / L"BUILD.txt").substr(0, 200);
        const auto v = build.find(" v");
        if (v != std::string::npos) {
            std::size_t end = v + 2;
            while (end < build.size() && (std::isdigit(static_cast<unsigned char>(build[end])) || build[end] == '.')) ++end;
            // A pre-release names itself "v1.4-rc.1", its AMD and Arc packages "v1.4-amd-rc.1" and "v1.4-arc-rc.1".
            std::string found = build.substr(v + 2, end - v - 2);
            for (const char* infix : {"-rc.", "-amd-rc.", "-arc-rc."}) {
                const std::size_t n = std::char_traits<char>::length(infix);
                if (build.compare(end, n, infix) == 0 && end + n < build.size() && std::isdigit(static_cast<unsigned char>(build[end + n]))) {
                    std::size_t stop = end + n;
                    while (stop < build.size() && std::isdigit(static_cast<unsigned char>(build[stop]))) ++stop;
                    found += "-rc." + build.substr(end + n, stop - end - n);
                    break;
                }
            }
            const bool release = std::count(found.begin(), found.end(), '.') == 2 && std::isdigit(static_cast<unsigned char>(found.back()));
            const bool candidate = found.find("-rc.") != std::string::npos && std::isdigit(static_cast<unsigned char>(found.back()));
            if (release || candidate) version = found, source = "BUILD.txt";
        }
    }
    if (kind == "larp-amd") {
        // larp-amd has no version marker: a SixM-prepared copy names the release it was verified from.
        const auto data = read_small(fs::path(dir).parent_path() / L"sixm-host-profile.json");
        const auto doc = ui::json::parse(data.rfind("\xEF\xBB\xBF", 0) == 0 ? data.substr(3) : data);
        const std::string v = doc && doc->is_object() && doc->get_string("host") == "larp-amd" ? doc->get_string("host_version") : std::string();
        if (!v.empty() && v.size() <= 24 && v.find_first_not_of("abcdefghijklmnopqrstuvwxyz-0123456789.") == std::string::npos) version = v, source = "SixM preparation";
        // Larp More Better names its version in its folder (bin\version.json).
        else if (const auto d = sixm::launcher::hosts::identify(fs::path(dir), false); d.id == "larp-more-better" && !d.version.empty())
            version = "lmb-" + d.version, source = d.version_source;
    }
    if (version.empty() && kind != "vodka" && kind != "larp-amd") {
        version = version_in_name(utf8(fs::path(dir).filename().wstring()));
        if (!version.empty()) source = "folder name";
    }
    return obj({{"state", "found"},
                {"program", program.empty() ? Value() : Value(utf8(program.wstring()))},
                {"marker", marker.empty() ? Value() : Value(utf8(marker.filename().wstring()))},
                {"version", version},
                {"version_source", source}});
}

/// What is in a game folder, from its package metadata only. The game executable is looked
/// up by name and never opened, hashed or started.
Value inspect_game(const std::wstring& dir) {
    std::error_code ec;
    if (dir.empty()) return obj({{"state", "not_set"}});
    if (!fs::is_directory(dir, ec)) return obj({{"state", "missing"}, {"message", "This folder does not exist."}});
    std::string xml = read_small(fs::path(dir) / L"MicrosoftGame.config"), source = "MicrosoftGame.config";
    if (xml.empty()) xml = read_small(fs::path(dir) / L"appxmanifest.xml"), source = "appxmanifest.xml";
    if (xml.empty())
        return obj({{"state", "not_recognised"}, {"message", "No game package metadata (MicrosoftGame.config) in this folder."}});
    const std::string title = xml_attr(xml, "ShellVisuals", "DefaultDisplayName");
    const std::string identity = xml_attr(xml, "Identity", "Name");
    const std::string version = xml_attr(xml, "Identity", "Version");
    const std::string exe = xml_attr(xml, "Executable", "Name");
    const bool exe_ok = !exe.empty() && exe.find_first_of("\\/:") == std::string::npos;
    return obj({{"state", "found"},
                {"title", title.empty() ? identity : title},
                {"identity", identity},
                {"version", version},
                {"version_source", source},
                {"executable", exe},
                {"executable_present", exe_ok && fs::exists(fs::path(dir) / wide(exe), ec)}});
}

constexpr const char* kUnreachable = "This folder does not answer. Check that its drive or network share is connected, then press Validate.";
/// One look at a folder the player chose, on a worker thread. `kind`: "game", or the installation's host.
FolderFacts look_at(const std::string& kind, const std::wstring& dir) {
    namespace f = sixm::launcher::folders;
    FolderFacts out;
    if (f::reach(dir) == f::Reach::unreachable) {
        out.report = obj({{"state", "unreachable"}, {"message", kUnreachable}});
        return out;
    }
    std::error_code ec;
    if (kind == "game") {
        out.report = inspect_game(dir);
        out.canonical = fs::canonical(dir, ec).wstring();
    } else {
        out.report = inspect_host(kind, dir);
        out.port = port_json(dir, false);
        if (out.port.is_object()) out.port_id = out.port.get_string("id");
        if (kind == "vodka") {
            out.vodka_exe = fs::is_regular_file(sixm::launcher::hosts::vodka_program(dir), ec);
            out.rdna_marks = rdna_folder(dir);
            const auto program = fs::path(wide(out.report.get_string("program")));
            out.d3d12 = !program.empty() && fs::is_regular_file(program.parent_path() / L"D3D12/D3D12Core.dll", ec);
        }
    }
    out.right = f::known(kind) && f::matches(kind, dir);
    if (kind == "vodka")
        if (const auto other = other_port_in(fs::path(dir)); other.found) {
            // The right folder, also when SixM cannot use it as it is: the report then says why. Prepare copies or restores the
            // Direct3D 12 runtime of another port.
            out.right = out.d3d12 = true;
            out.other_label = other.label;
            if (other.id != "larp" && !other.id.empty()) out.port_id = other.id;
        }
    return out;
}

/// Folders named after a host in the usual places, two levels deep, read-only.
Value find_named(const std::vector<fs::path>& roots, const std::string& host) {
    Value found = Value::array();
    std::error_code ec;
    std::function<void(const fs::path&, int)> walk = [&](const fs::path& dir, int depth) {
        if (depth > 2 || found.as_array().size() >= 8) return;
        for (const auto& e : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
            if (!e.is_directory(ec)) continue;
            const std::string name = lower(utf8(e.path().filename().wstring()));
            if (name.find(host) != std::string::npos && inspect_host(host, e.path().wstring()).get_string("state") == "found")
                found.push(utf8(e.path().wstring()));
            else if (depth < 2)
                walk(e.path(), depth + 1);
            if (found.as_array().size() >= 8) return;
        }
    };
    for (const auto& root : roots)
        if (fs::is_directory(root, ec)) walk(root, 1);
    return found;
}

Value find_installations(std::vector<fs::path> roots, const fs::path& excluded, const std::string& kind,
                         bool all, bool deep, const std::string& vendor) {
    namespace scan = sixm::launcher::discovery;
    scan::install_records(roots);
    std::vector<fs::path> configs;
    for (const auto& folder : {FOLDERID_RoamingAppData, FOLDERID_LocalAppData}) {
        PWSTR local = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(folder, 0, nullptr, &local)) && local) {
            const fs::path base(local);
            for (const wchar_t* app : {L"app.skuza.vodka", L"app.vglalala.vodka-rdna"})
                configs.push_back(base / app);
            for (const wchar_t* name : {L"VODKA", L"vodka-rdna", L"LarpCity", L"Programs", L"Games"})
                roots.push_back(base / name);
        }
        CoTaskMemFree(local);
    }
    const DWORD drives = GetLogicalDrives();
    for (wchar_t letter = L'A'; letter <= L'Z'; ++letter) {
        if (!(drives & (1u << (letter - L'A')))) continue;
        const std::wstring drive = std::wstring(1, letter) + L":\\";
        if (GetDriveTypeW(drive.c_str()) != DRIVE_FIXED) continue;
        for (const wchar_t* name : {L"Games", L"XboxGames", L"SteamLibrary\\steamapps\\common", L"Downloads", L"Ports"})
            roots.emplace_back(drive + name);
        roots.emplace_back(drive);
    }
    auto matches = scan::scan(roots, deep, {excluded});
    Value choices = Value::array(), paths = Value::array(), games = Value::array();
    std::set<fs::path,scan::Less> seen;
    const auto addGame = [&](const fs::path& path) -> std::string {
        if (path.empty() || !scan::safe(path) || !scan::regular(path / L"game_scarlett_master.exe")) return {};
        const auto report = inspect_game(path.wstring());
        if (!report.get_bool("executable_present")) return {};
        const auto str = utf8(path.wstring());
        if (seen.insert(path).second)
            games.push(obj({{"path",str}, {"version",report.get_string("version")}}));
        return str;
    };
    std::string standard, rdna;
    for (const auto& dir : configs) {
        auto& hint = dir.filename() == L"app.skuza.vodka" ? standard : rdna;
        if (hint.empty()) hint = addGame(game_hint(dir,false));
    }
    const auto addPort = [&](const fs::path& dir) {
        if (scan::regular(dir.parent_path()/L"sixm-host-profile.json") || scan::regular(dir.parent_path()/L"runtime-manifest.json")) return;
        const auto port = sixm::launcher::hosts::identify(dir, false);
        if (port.host != "vodka" || !sixm::launcher::hosts::other_port(port.id)) return;
        std::string hint = addGame(game_hint(dir,false));
        if (hint.empty()) hint = addGame(dir.parent_path());
        const auto path = utf8(dir.wstring());
        paths.push(path);
        choices.push(obj({{"path",path},{"version",port.version},{"reviewed",false},{"has_save",true},{"host",sixm::launcher::hosts::kOtherPort},
                          {"label",port.label},{"game",hint}}));
    };
    const auto addHost = [&](const fs::path& dir, bool isLarp) {
        if (prepared_larp(dir) || scan::regular(dir.parent_path()/L"sixm-host-profile.json")) return;
        // SixM ships its own vodka.exe for the phone (<release>\handset): never offered as the player's VODKA.
        if (scan::regular(dir.parent_path()/L"runtime-manifest.json")) return;
        const bool hasSave = !isLarp || latest_save(dir) != fs::file_time_type::min();
        const std::string version = isLarp ? inspect_host("larp",dir.wstring()).get_string("version")
                                           : vodka_version(sixm::launcher::hosts::vodka_program(dir));
        const bool fork = !isLarp && vodka_rdna("vodka",false,dir.wstring(),version);
        const auto port = isLarp ? sixm::launcher::hosts::identify(dir, false) : sixm::launcher::hosts::Detected{};
        if (isLarp && sixm::launcher::hosts::other_port(port.id)) {  // Larp-Navi, LarpCeption, ... with LarpCity's bin\larp.exe
            if (all || kind == sixm::launcher::hosts::kOtherPort) addPort(dir);
            return;
        }
        const bool lmb = port.id == "larp-more-better";
        const std::string host = lmb ? "larp-more-better" : isLarp ? "larp" : fork ? "vodka-rdna" : "vodka";
        const bool reviewed = lmb ? lmb_release("lmb-" + port.version) : isLarp ? larp_release(version) :
            vodka_release(version) && (fork == (version.rfind("rdna-",0)==0));
        if (!all && host != kind) return;
        std::string hint = addGame(game_hint(dir,isLarp));
        if (hint.empty()) hint = addGame(dir.parent_path());
        if (hint.empty() && !isLarp) hint = fork ? rdna : standard;
        const auto path = utf8(dir.wstring());
        paths.push(path);
        choices.push(obj({{"path",path},{"version",lmb ? port.version : version},{"reviewed",reviewed},{"has_save",hasSave},{"host",host},{"game",hint}}));
    };
    const bool ports = kind == sixm::launcher::hosts::kOtherPort;
    if (all || kind == "larp" || ports) for (const auto& dir: matches.larp) addHost(dir,true);
    if (all || ports) for (const auto& dir: matches.ports) addPort(dir);
    if (all || (kind != "larp" && !ports)) for (const auto& dir: matches.vodka) addHost(dir,false);
    for (const auto& dir: matches.games) addGame(dir);
    // Never use an unrelated ZIP just because it happened to be the first file scanned.
    std::string archive;
    if (matches.archives.size()==1 && matches.larp.size()==1) {
        const auto& zip = matches.archives.front();
        for (const auto& choice : choices.as_array()) {
            if (choice.get_string("host") != "larp" || !choice.get_bool("reviewed")) continue;
            const auto expected = wide("larp-v" + choice.get_string("version") + "-windows-FULL.zip");
            if (!_wcsicmp(zip.filename().c_str(), expected.c_str()) &&
                (zip.parent_path()==matches.larp.front() || zip.parent_path()==matches.larp.front().parent_path()))
                archive=utf8(zip.wstring());
        }
    }
    return obj({{"candidates",paths},{"choices",choices},{"games",games},{"gpu",vendor},{"limited",matches.limited},
                {"archive",archive},{"game_dir",games.as_array().size()==1 ? games.as_array()[0].get_string("path") : std::string()}});
}

/// Compatibility status: never "supported" until SixM has verified a host/build.
Value compatibility(const std::string& kind, const FolderFacts& folder, const Value& game) {
    const Value& host = folder.report;
    const HostKind* h = host_kind(kind);
    Value reasons = Value::array();
    std::string level = h->status;
    // Lenient host policy (0.2.41): an unreviewed build stays selectable and joinable, with a warning. 0.2.41.1: a vodka.exe
    // without a release build ID (built from source, e.g. VODKA RDNA from its own launcher) is a custom build, with a warning.
    const std::string version = host.get_string("version");
    const std::string vodka = vodka_name(rdna_by_marks(kind, false, folder.rdna_marks, version), folder, version);
    for (const Value* report : {&host, &game})
        if (report->get_string("state") == "checking")
            return obj({{"level", "checking"}, {"label", "Checking\xE2\x80\xA6"}, {"reasons", Value::array({report->get_string("message")})}});
    if (kind == "vodka" && host.get_string("state") == "found" && host.get_string("version").empty()) {
        reasons.push(unreviewed_warning(vodka, "custom build"));
    } else if (kind == "vodka" && host.get_string("state") == "found" && !vodka_release(host.get_string("version"))) {
        reasons.push(unreviewed_warning(vodka, shown_version(version)));
    }
    if (lmb_by_marks(kind, false, folder, version) && host.get_string("state") == "found" && !lmb_release(version))
        reasons.push(unreviewed_warning("Larp More Better", shown_version(version)));
    if (kind == "larp" && host.get_string("state") == "found" && !host.get_string("version").empty() && !larp_release(host.get_string("version")))
        reasons.push(unreviewed_warning("LarpCity", host.get_string("version")));
    if (host.get_string("state") != "found") {
        level = "incomplete";
        reasons.push(host.get_string("state") == "not_set"       ? std::string("Choose the host folder.")
                     : host.get_string("state") == "unreachable" ? host.get_string("message")
                                                                 : std::string("The host was not found in its folder."));
    }
    if (game.get_string("state") != "found") {
        level = "incomplete";
        reasons.push(game.get_string("state") == "not_set"       ? std::string("Choose the game folder.")
                     : game.get_string("state") == "unreachable" ? game.get_string("message")
                                                                 : std::string("The game was not found in its folder."));
    } else if (!game.get_bool("executable_present")) {
        reasons.push("The game package names an executable that is not in the folder.");
    }
    reasons.push(h->note);
    if (!is_runtime_package()) reasons.push("This diagnostic build does not launch the game.");
    const std::string label = level == "incomplete" ? "Not set up" : level == "experimental" ? "Experimental" : "Unsupported";
    return obj({{"level", level}, {"label", label}, {"reasons", reasons}});
}
// B011: what the packaged runtime says about itself (freeroam-version.json beside the launcher), for display.
Value runtime_info(const fs::path& exe_dir, const char* launcher) {
    Value info = obj({{"launcher", launcher}});
    std::string text = read_small(exe_dir / L"freeroam-version.json");
    if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
    const auto doc = ui::json::parse(text);
    if (!doc || !doc->is_object()) return info;
    const auto field = [&](const char* key, std::size_t max) {
        const std::string v = doc->get_string(key);
        return v.size() <= max && v.find_first_of("<>\"\\") == std::string::npos ? v : std::string();
    };
    info.set("name", field("name", 64));
    info.set("protocol", field("protocol", 16));
    info.set("native", field("nativeSource", 64).substr(0, 7));
    info.set("launcher_source", field("launcherSource", 64).substr(0, 7));
    info.set("host", field("host", 32));
    info.set("game_build", field("gameBuild", 16));
    // The silent hotfix build (0.2.42.7): the installer's marker in this generation (tools/setup InstallStore
    // BuildMarker). Shown in About next to the visible version, which hotfixes never change. Only a build of this
    // launcher's own version is shown; a generation installed before hotfixes existed has no marker.
    std::string marker = read_small(exe_dir / L"sixm-build.json");
    if (marker.rfind("\xEF\xBB\xBF", 0) == 0) marker.erase(0, 3);
    if (const auto b = ui::json::parse(marker); b && b->is_object()) {
        const std::string v = b->get_string("version");
        const std::string visible = launcher ? launcher : "";
        bool ok = !v.empty() && v.size() <= 24 && v.rfind(visible + ".", 0) == 0;
        for (char c : v) ok = ok && ((c >= '0' && c <= '9') || c == '.');
        if (ok) info.set("build", v);
    }
    return info;
}
} // namespace

Backend::InstallProfile* Backend::find_install(const std::string& id) {
    for (auto& p : installs_)
        if (p.id == id) return &p;
    return nullptr;
}

bool Backend::owns_prepared_install(const InstallProfile& install, const fs::path& host) const {
    if (install.id.rfind("install-", 0) != 0 || install.id.size() < 9 || install.id.size() > 16 ||
        install.id.find_first_not_of("0123456789", 8) != std::string::npos) return false;
    const auto root = (hosts_root() / install.id).lexically_normal();
    const auto expected = root / L"Larp";
    if (_wcsicmp(host.lexically_normal().c_str(), expected.c_str()) != 0 || !prepared_larp(expected)) return false;
    const auto marker = root / L"sixm-host-profile.json";
    // A profile junction (or a linked module destination) must never redirect staging into an original host.
    for (auto component = expected; ; component = component.parent_path()) {
        const auto attributes = GetFileAttributesW(component.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        if (component == component.root_path()) break;
    }
    const auto vh = vicehook_dir(expected);
    for (const auto& file : {marker, expected / L"mods", expected / L"bin", expected / L"game-dir.txt",
                             vh / L"ViceHook.dll", vh / L"sixm-larp-callback.asi", vh / L"ViceHook.remotepeds"}) {
        const auto attributes = GetFileAttributesW(file.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            std::error_code ec;
            if (fs::hard_link_count(file, ec) != 1 || ec) return false;
        }
    }
    const auto data = read_small(marker);
    const auto json = ui::json::parse(data.starts_with("\xEF\xBB\xBF") ? data.substr(3) : data);
    if (!json || !json->is_object()) return false;
    // The copy holds the host this installation names (older markers have no host: LarpCity).
    if (json->get_string("host", "larp") != install.host) return false;
    const auto archive = json->get_string("archive_sha256");
    if (json->get_int("schema") != 1 || archive.size() != 64 ||
        archive.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos ||
        !fs::path(wide(json->get_string("save_host"))).is_absolute())
        return false;
    return game_is(install, wide(json->get_string("game")));
}

/// The prepared copy was made for this installation's game folder. By name first: the game can be on a drive that does not
/// answer, and this is asked on the UI thread all the time.
bool Backend::game_is(const InstallProfile& install, const fs::path& marker) const {
    if (install.game_dir.empty() || marker.empty()) return false;
    const auto same = [](fs::path a, fs::path b) {
        for (fs::path* p : {&a, &b}) {
            *p = p->lexically_normal();
            if (!p->has_filename() && p->has_relative_path()) *p = p->parent_path(); // a trailing backslash
        }
        return _wcsicmp(a.c_str(), b.c_str()) == 0;
    };
    const FolderFacts* game = folder_checks_.known(install.id + " game", L"game|" + install.game_dir);
    if (game && game->report.get_string("state") == "missing") return false;
    if (same(marker, install.game_dir)) return true;
    if (!game || game->canonical.empty()) return false;
    if (same(marker, game->canonical)) return true;
    using Lanes = sixm::launcher::folders::Lanes<FolderLook>;
    if (Lanes::lane(marker) != Lanes::lane(game->canonical)) return false; // another drive: not worth waiting for
    std::error_code ec;
    return fs::equivalent(marker, install.game_dir, ec) && !ec;
}

// ---- the player's folders, looked at away from the UI thread (folder_checks.hpp) ---------------------------------------
const FolderFacts& Backend::folder_facts(const std::string& slot, const std::string& kind, const std::wstring& dir) const {
    const auto only = [](const char* state, const char* message) {
        FolderFacts f;
        f.report = obj({{"state", state}});
        if (*message) f.report.set("message", message);
        return f;
    };
    static const FolderFacts not_set = only("not_set", ""), checking = only("checking", "Checking this folder\xE2\x80\xA6"),
                             silent = only("unreachable", kUnreachable);
    if (dir.empty()) {
        folder_checks_.forget(slot);
        return not_set;
    }
    using State = sixm::launcher::folders::Checks<FolderFacts>::State;
    const auto v = folder_checks_.get(slot, wide(kind) + L"|" + dir, Clock::now(), [&](std::uint64_t ticket) { folder_look({slot, kind, dir, ticket}); });
    return v.state == State::silent ? silent : v.state == State::checking ? checking : *v.facts;
}

void Backend::folder_look(FolderLook look) const {
    auto* self = const_cast<Backend*>(this); // the answer is handed to the UI thread, whoever asked
    const auto lane = sixm::launcher::folders::Lanes<FolderLook>::lane(look.dir);
    if (!folder_work_->lanes.push(lane, std::move(look))) return;
    auto alive = alive_;
    auto work = folder_work_;
    std::thread([self, alive, work, lane] {
        while (auto job = work->lanes.next(lane)) {
            FolderFacts facts;
            try {
                while (work->hold && alive->load()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
                facts = look_at(job->kind, job->dir);
            } catch (...) {
                facts.report = obj({{"state", "not_recognised"}, {"message", "SixM could not read this folder."}});
            }
            if (!alive->load()) return;
            try {
                self->ui_post(alive, "the folder check", [self, slot = job->slot, ticket = job->ticket, facts = std::move(facts)] {
                    self->folder_done(slot, ticket, facts);
                });
            } catch (...) {
                // out of memory: the folder counts as silent
            }
        }
    }).detach();
}

void Backend::folder_done(const std::string& slot, std::uint64_t ticket, FolderFacts facts) {
    if (folder_checks_.finish(slot, ticket, std::move(facts))) folders_changed();
    folder_waits_.run(Clock::now());
}

void Backend::folders_changed() {
    if (std::exchange(folder_emit_, true)) return; // one message for all that finished together
    ui_post(alive_, "the folder check", [this] {
        folder_emit_ = false;
        emit("launcher.installation", install_state_json());
    });
}

void Backend::folders_again(const InstallProfile& p) {
    for (const bool game : {false, true}) {
        const std::string slot = p.id + (game ? " game" : " host"), kind = game ? "game" : p.host;
        const std::wstring dir = game ? p.game_dir : p.host_dir;
        folder_facts(slot, kind, dir); // a new choice starts here
        folder_checks_.again(slot, Clock::now(), [&](std::uint64_t ticket) { folder_look({slot, kind, dir, ticket}); });
    }
}

void Backend::folders_forget(const std::string& id) {
    for (const char* what : {" host", " game", " source", " new host_dir", " new game_dir"}) folder_checks_.forget(id + what);
}

std::vector<std::string> Backend::folder_slots() const {
    std::vector<std::string> slots;
    for (const auto& p : installs_) slots.push_back(p.id + " host"), slots.push_back(p.id + " game");
    return slots;
}

void Backend::after_folders(std::vector<std::string> slots, bool first_only, std::chrono::milliseconds wait, std::function<void()> go) {
    const auto ready = [this, slots = std::move(slots), first_only] {
        return std::none_of(slots.begin(), slots.end(),
                            [&](const std::string& s) { return first_only ? folder_checks_.unknown(s) : folder_checks_.pending(s); });
    };
    if (folder_waits_.add(ready, Clock::now() + wait, std::move(go)) || wait >= std::chrono::seconds(1)) return; // tick_once looks every second
    auto alive = alive_;
    std::thread([this, alive, wait] {
        std::this_thread::sleep_for(wait);
        if (alive->load()) ui_post(alive, "the folder check", [this] { folder_waits_.run(Clock::now()); });
    }).detach();
}

void Backend::with_folders(const InstallProfile* p, bool source, std::function<void()> go) {
    if (!p) return go();
    folders_again(*p);
    std::vector<std::string> slots{p->id + " host", p->id + " game"};
    if (source) {
        const std::string slot = p->id + " source", kind = p->host;
        const std::wstring dir = install_source(*p);
        folder_facts(slot, kind, dir);
        folder_checks_.again(slot, Clock::now(), [&](std::uint64_t ticket) { folder_look({slot, kind, dir, ticket}); });
        slots.push_back(slot);
    }
    after_folders(std::move(slots), false, std::chrono::seconds(9), std::move(go)); // below the page's 10 s for a request
}

bool Backend::folders_ready(const InstallProfile& p, std::string& code, std::string& message) const {
    for (const bool game : {false, true}) {
        const std::string state = (game ? game_facts(p) : host_facts(p)).report.get_string("state");
        if (state == "checking")
            return code = "folder_checking", message = "SixM is still checking this installation's folders. Try again in a moment.", false;
        if (state == "unreachable")
            return code = "folder_unreachable",
                   message = std::string("SixM cannot reach the ") + (game ? "game" : "host") +
                             " folder. Check that its drive or network share is connected, then try again.", false;
    }
    return true;
}

/// For requests that go by the host's version: they wait for the first answer about the folders, never for a later one.
ui::MethodHandler Backend::after_first_look(ui::MethodHandler handler) {
    return [this, handler = std::move(handler)](const ui::RequestInfo& request, const Value& p, ui::Responder r) {
        const InstallProfile* install = p.is_object() ? find_install(p.get_string("install")) : nullptr;
        if (!install) install = find_install(active_install_);
        if (!install) return handler(request, p, r);
        host_facts(*install);
        after_folders({install->id + " host"}, true, std::chrono::seconds(9), [handler, request, p, r] { handler(request, p, r); });
    };
}

/// launcher.install "update", once its new folders answered or took too long. `choices`: which choice of each folder field
/// this is; the player may have made a newer one meanwhile.
void Backend::install_update(const Value& p, ui::Responder r, const std::map<std::string, std::uint64_t>& choices) {
    InstallProfile* ip = find_install(p.get_string("id"));
    if (!ip) return void(r.reject("not_found", "No such profile."));
    if (setup_child_ && setup_id_ == ip->id)
        return void(r.reject("setup_busy", "Wait for installation setup to finish before changing this profile."));
    const auto taken = [&](const char* key) -> const Value* {
        const auto it = choices.find(key);
        return it != choices.end() && folder_choice_[ip->id + " " + key] == it->second ? p.find(key) : nullptr;
    };
    bool names_rdna = false, names_other = false;
    std::string port_id;  // what the catalogue says is in the new host folder
    for (const char* key : {"host_dir", "game_dir"}) {
        const Value* v = taken(key);
        if (!v || v->as_string().empty()) continue;
        const bool game = std::string(key) == "game_dir";
        const std::string slot = ip->id + " new " + key, host = p.get_string("host", ip->host);
        const FolderFacts folder = folder_facts(slot, game ? "game" : family_of(host), wide(v->as_string()));
        const std::string state = folder.report.get_string("state");
        folder_checks_.forget(slot);
        if (state == "missing") return void(r.reject("invalid_folder", "That folder does not exist: " + v->as_string()));
        if (state == "unreachable")
            return void(r.reject("invalid_folder", "SixM cannot reach that folder. Check that its drive or network share is connected: " + v->as_string()));
        if (!game) names_rdna = folder.vodka_exe && folder.rdna_marks, port_id = folder.port_id,
                   // A port SixM cannot use as it is too: the page then says why.
                   names_other = sixm::launcher::hosts::other_port(folder.port_id);
    }
    if (const Value* v = p.find("name")) {
        const std::string name = trim_name(v->as_string(), 40);
        if (name.empty()) return void(r.reject("invalid_name", "Give the profile a name."));
        ip->name = name;
    }
    if (const Value* v = p.find("host")) {
        ip->host = v->as_string();
        ip->rdna = ip->host == "vodka-rdna";
        ip->lmb = ip->host == "larp-more-better";
        ip->other = sixm::launcher::hosts::other_port(ip->host);
        ip->host = family_of(ip->host);
    }
    if (const Value* v = p.find("custom_name")) ip->custom_name = trim_name(v->as_string(), 40);
    if (const Value* v = p.find("graphics_preset")) {
        if (!v->as_string().empty() && !gfx::find_preset(gfx_, v->as_string())) return void(r.reject("not_found", "No such graphics preset."));
        ip->graphics_preset = v->as_string();
    }
    // Browse looks again, also for the same folder.
    if (const Value* v = taken("host_dir")) {
        ip->host_dir = wide(v->as_string());
        folder_hints_.forget(ip->id + " host");
        folder_checks_.forget(ip->id + " host");
    }
    if (const Value* v = taken("game_dir")) {
        ip->game_dir = wide(v->as_string());
        folder_hints_.forget(ip->id + " game");
        folder_checks_.forget(ip->id + " game");
    }
    // A VODKA folder names its kind: VODKA RDNA has play.ps1 or the fork's README beside vodka.exe (rdna_folder).
    // 0.2.41.8: a new folder can name RDNA, never undo a choice made in this same update.
    if (names_rdna && !p.find("host") && ip->host == "vodka") ip->rdna = true;
    // Larp More Better has LarpCity's bin\larp.exe: chosen as LarpCity or larp-amd it could not be prepared as that, so its folder
    // names it. A real larp-amd folder takes the name back.
    if (port_id == "larp-more-better" && (ip->host == "larp" || ip->host == "larp-amd")) ip->host = "larp-amd", ip->lmb = true;
    else if (port_id == "larp-amd" && ip->host == "larp-amd") ip->lmb = false;
    // Another port's folder names it, whatever was chosen before; a VODKA folder takes the name back.
    if (names_other) ip->host = "vodka", ip->other = true, ip->rdna = ip->lmb = false;
    else if (port_id == "vodka" || port_id == "vodka-rdna" || port_id == "vodka-continued") ip->other = false;
    // B011: a different host, folder or preset needs the graphics written again.
    if (p.find("host") || p.find("host_dir") || p.find("graphics_preset")) ip->graphics_pending = true;
    save();
    reply_install_state(r);
}

void Backend::reply_install_state(ui::Responder r) {
    for (const auto& p : installs_) host_facts(p), game_facts(p); // new choices are looked at now
    after_folders(folder_slots(), false, folder_reply_, [this, r] { r.resolve(install_state_json()); });
}

std::wstring Backend::install_source(const InstallProfile& install) const {
    if (!owns_prepared_install(install, install.host_dir)) return install.host_dir;
    if (!install.source_dir.empty()) return install.source_dir;
    const auto marker = read_small(hosts_root() / wide(install.id) / L"sixm-host-profile.json");
    const auto doc = ui::json::parse(marker.rfind("\xEF\xBB\xBF", 0) == 0 ? marker.substr(3) : marker);
    return doc && doc->is_object() ? wide(doc->get_string("save_host")) : std::wstring();
}

Value Backend::folder_hint_json(const std::string& slot, const std::string& kind, const std::wstring& dir, bool right) {
    namespace f = sixm::launcher::folders;
    const auto hint = folder_hints_.get(slot, kind, fs::path(dir), right, [&](std::uint64_t ticket) {
        // Its own thread: a sleeping disk must hold up neither the window nor the account and latency workers.
        auto alive = alive_;
        std::thread([this, alive, slot, kind, chosen = fs::path(dir), ticket] {
            try {
                const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(1);
                auto found = f::search(kind, chosen, [until] { return std::chrono::steady_clock::now() > until; });
                if (!alive->load()) return;
                ui_post(alive, "the folder hint", [this, slot, ticket, found = std::move(found)] {
                    if (folder_hints_.finish(slot, ticket, found)) emit("launcher.installation", install_state_json());
                });
            } catch (...) {
                // no hint: the plain text stays
            }
        }).detach();
    });
    return hint.text.empty() ? Value() : obj({{"text", hint.text}, {"path", utf8(hint.path.wstring())}});
}

Value Backend::install_profile_json(const InstallProfile& p, bool with_report) {
    const FolderFacts &folder = host_facts(p), &game_folder = game_facts(p);
    const Value &host = folder.report, &game = game_folder.report;
    const bool rdna = rdna_by_marks(p.host, p.rdna, folder.rdna_marks, host.get_string("version"));
    const bool lmb = lmb_by_marks(p.host, p.lmb, folder, host.get_string("version"));
    const bool other = p.host == "vodka" && (p.other || !folder.other_label.empty());
    Value v = obj({{"id", p.id},
                   {"name", p.name},
                   {"host", p.host},
                   // The Installations choice: "vodka-rdna" is VODKA RDNA (AMD Radeon), prepared as host "vodka".
                   {"host_choice", other ? std::string(sixm::launcher::hosts::kOtherPort) : rdna ? std::string("vodka-rdna") : lmb ? std::string("larp-more-better") : p.host},
                   {"rdna", rdna},
                   {"rdna_release", std::string(sixm::launcher::hosts::release_page("VODKA RDNA"))},
                   {"other_port", other},
                   {"rdna_folder_mismatch", rdna_folder_mismatch(p.host, rdna, folder, host.get_string("version"))},
                   {"host_label", p.host == "custom" && !p.custom_name.empty() ? p.custom_name : other && folder.other_label.empty() ? std::string("Another port") : p.host == "vodka" ? vodka_name(rdna, folder, host.get_string("version"))
                                   : lmb ? std::string("Larp More Better") : std::string(host_kind(p.host)->label)},
                   {"custom_name", p.custom_name},
                   {"host_dir", utf8(p.host_dir)},
                   {"game_dir", utf8(p.game_dir)}});
    v.set("prepared", larp_family(p.host) && (development_profile_.empty() ? owns_prepared_install(p, p.host_dir) : prepared_larp(p.host_dir)));
    v.set("status", compatibility(p.host, folder, game));
    // B011: the multiplayer state, version, graphics assignment and last successful launch.
    v.set("multiplayer", multiplayer_status(p));
    v.set("version", host.get_string("version"));
    v.set("graphics_preset", p.graphics_preset.empty() ? gfx_.default_preset : p.graphics_preset);
    v.set("graphics_preset_own", !p.graphics_preset.empty());
    v.set("graphics_overrides", static_cast<std::int64_t>(p.graphics_overrides.size()));
    v.set("graphics_pending", p.graphics_pending);
    v.set("last_launch", p.last_launch);
    v.set("created", p.created);
    v.set("prepared_root", larp_family(p.host) && development_profile_.empty() && owns_prepared_install(p, p.host_dir)
                               ? Value(utf8((hosts_root() / wide(p.id)).wstring())) : Value());
    if (with_report) {
        v.set("host_report", host);
        v.set("game_report", game);
        // A folder beside the right one: say which, and offer it. SixM's own prepared copy needs no hint.
        const auto there = [](const Value& report) { const auto s = report.get_string("state"); return s == "found" || s == "not_recognised"; };
        if (!v.get_bool("prepared") && there(host)) v.set("host_hint", folder_hint_json(p.id + " host", other ? sixm::launcher::hosts::kOtherPort : p.host, p.host_dir, folder.right));
        if (there(game)) v.set("game_hint", folder_hint_json(p.id + " game", "game", p.game_dir, game_folder.right));
        v.set("port", port_for(folder.port, rdna));
    }
    return v;
}

Value Backend::install_state_json() {
    Value list = Value::array();
    for (const auto& p : installs_) list.push(install_profile_json(p, p.id == active_install_));
    Value hosts = Value::array();
    // "choice" is how the Installations list names a host for the player: VODKA and its AMD fork VODKA RDNA are two
    // clear choices (both prepared as host "vodka"), each with the graphics cards it is made for.
    for (const auto& h : host_kinds()) {
        const std::string id = h.id;
        const char* choice = id == "vodka" ? "VODKA or Vodka Continued (NVIDIA RTX)" : id == "larp" ? "LarpCity" : id == "larp-amd" ? "larp-amd (AMD Radeon)" : h.label;
        hosts.push(obj({{"id", h.id}, {"label", h.label}, {"choice", choice}, {"status", h.status}, {"note", h.note}}));
        if (id == "vodka")
            hosts.push(obj({{"id", "vodka-rdna"}, {"label", "VODKA RDNA"}, {"choice", "VODKA RDNA (AMD Radeon)"}, {"status", h.status},
                            {"note", kRdnaNote}, {"host", "vodka"}}));
        if (id == "vodka")
            hosts.push(obj({{"id", sixm::launcher::hosts::kOtherPort}, {"label", "Another port"}, {"choice", "Another port (Coroq, Victory Bogdy, PegasusVI, Darner, ...)"},
                            {"status", h.status}, {"note", kOtherNote}, {"host", "vodka"}}));
        if (id == "larp-amd")
            hosts.push(obj({{"id", "larp-more-better"}, {"label", "Larp More Better"}, {"choice", "Larp More Better 0.6 to 0.8.1 (NVIDIA, AMD, Intel Arc)"}, {"status", h.status},
                            {"note", kLmbNote}, {"host", "larp-amd"}}));
    }
    return obj({{"profiles", list}, {"active", active_install_}, {"hosts", hosts},
                {"setup_id", setup_id_}, {"setting_up", setup_child_ != nullptr}, {"setup_error", setup_error_}, {"setup_result", setup_result_},
                {"graphics", gfx::store_json(gfx_)},
                {"hardware", hw_detected_ ? gfx::hardware_json(hw_) : Value()}, {"runtime", runtime_info(exe_dir_, launcher_version)},
                {"development_profile", development_profile_},
                {"account_setup", is_runtime_package() && development_profile_.empty()}});
}

// ---- SixM account (B005) ---------------------------------------------------------------------

namespace {
// The session token is encrypted for the current Windows user (DPAPI) before it touches disk.
const char kTokenEntropy[] = "SixM launcher account session";

std::string percent_encode(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += static_cast<char>(c);
        else {
            char buf[4];
            std::snprintf(buf, sizeof buf, "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

bool loopback_url(const std::string& url) {
    return url.rfind("http://127.0.0.1:", 0) == 0 || url.rfind("http://localhost:", 0) == 0 ||
           url == "http://127.0.0.1" || url == "http://localhost";
}

/// Better Auth and account-service errors, in the launcher's words.
std::pair<std::string, std::string> account_error(int status, const Value& body, const std::string& transport) {
    if (!transport.empty()) return {"unreachable", "Can't reach the SixM account service: " + transport + "."};
    const std::string code = body.is_object() ? body.get_string("code") : std::string();
    if (status == 429) return {"rate_limited", "Too many attempts. Wait a minute and try again."};
    if (code == "EMAIL_NOT_VERIFIED") return {"unverified", "Verify your email address first. We can send the link again."};
    if (code == "INVALID_EMAIL_OR_PASSWORD" || status == 401) return {"invalid_credentials", "That email and password don't match."};
    if (code == "USER_ALREADY_EXISTS" || code == "USER_ALREADY_EXISTS_USE_ANOTHER_EMAIL")
        return {"email_taken", "There's already an account with that email. Sign in, or reset your password."};
    if (code == "PASSWORD_TOO_SHORT") return {"weak_password", "Use at least 10 characters for your password."};
    if (code == "PASSWORD_TOO_LONG") return {"weak_password", "Use at most 128 characters for your password."};
    if (code == "INVALID_EMAIL") return {"invalid_email", "That doesn't look like an email address."};
    if (code == "FAILED_TO_CREATE_USER" || code == "invalid_name")
        return {"invalid_name", "Display names are 3-24 letters, digits, spaces, '.', '_' or '-'."};
    const std::string msg = body.is_object() ? body.get_string("message") : std::string();
    return {"account_error", msg.empty() ? "The account service answered HTTP " + std::to_string(status) + "." : msg};
}
} // namespace

namespace {
#if SIXM_STAGING_ACCOUNTS
static_assert(SERVICE_HAS_STAGING, "service.json names no staging accounts");
constexpr char account_issuer[] = SERVICE_ACCOUNTS_STAGING;
constexpr char account_website[] = SERVICE_WEBSITE_STAGING;
#else
constexpr char account_issuer[] = SERVICE_ACCOUNTS;
constexpr char account_website[] = SERVICE_WEBSITE;
#endif
// The players' own account service, not staging or a local one.
bool production_accounts(std::string_view base) { return !base.empty() && base == SERVICE_ACCOUNTS; }
constexpr char accounts_closed[] = "Accounts aren\xe2\x80\x99t open yet.";
}

std::string Backend::account_base() const {
    if (is_runtime_package() && !development_profile_.empty())
        return loopback_url(settings_.account_url) ? settings_.account_url : std::string();
#if SIXM_STAGING_ACCOUNTS
    if (!is_runtime_package() && settings_.developer_mode)
        return loopback_url(settings_.account_url) ? settings_.account_url : "http://127.0.0.1:8787";
#endif
    return account_issuer;
}

Value Backend::account_json() const {
    return obj({{"state", account_base().empty() ? std::string("unavailable") : account_.state},
                {"service", account_base()},
                {"player_id", account_.player_id},
                {"display_name", account_.display_name},
                {"email", account_.email},
                {"verified", account_.verified},
                {"needs_public_username", account_.needs_public_username},
                {"member_since", account_.member_since},
                {"message", account_.message},
                {"problem", account_problem_},       // why the service cannot be reached, and what to try
                {"avatar", account_.avatar},
                {"updated_at", account_.updated_at},
                {"browser", browser_.active},        // B008: waiting for the browser sign-in
                {"browser_url", browser_.url},
                {"website", !account_web_.launcher_sign_in.empty() && account_web_.base == account_base()},
                {"browser_test", settings_.developer_mode && GetEnvironmentVariableW(L"SIXM_LAUNCHER_BROWSER", nullptr, 0) > 0},
                {"development", loopback_url(account_base())},
                {"saved", sixm::launcher::accounts::list_json(accounts_, account_base())}, // 0.2.41 Switch account
                {"saved_max", static_cast<std::int64_t>(sixm::launcher::accounts::kMax)}});
}

void Backend::account_load_token() {
    std::ifstream f(profile_dir_ / L"account.dat", std::ios::binary);
    if (!f) return;
    const std::string blob((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    DATA_BLOB in{static_cast<DWORD>(blob.size()), reinterpret_cast<BYTE*>(const_cast<char*>(blob.data()))};
    // A package can change its default issuer between releases. Old or other-issuer blobs require sign-in.
    auto scope = std::string(kTokenEntropy) + "\n" + account_base();
    DATA_BLOB entropy{static_cast<DWORD>(scope.size()), reinterpret_cast<BYTE*>(scope.data())};
    DATA_BLOB out{};
    if (CryptUnprotectData(&in, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        account_token_.assign(reinterpret_cast<char*>(out.pbData), out.cbData);
        SecureZeroMemory(out.pbData, out.cbData);
        LocalFree(out.pbData);
    }
}

void Backend::account_store_token(const std::string& token) {
    if (is_runtime_package() && development_profile_.empty() && !account_token_.empty() && account_token_ != token)
        disconnect("Account session changed");
    if (token != account_token_) profile_token_.clear(); // the profile shown is not this token's until /v1/me says so
    if (account_token_ != token) phone_.reset();
    account_token_ = token;
    std::error_code ec;
    const fs::path file = profile_dir_ / L"account.dat";
    if (token.empty()) {
        fs::remove(file, ec);
        return;
    }
    DATA_BLOB in{static_cast<DWORD>(token.size()), reinterpret_cast<BYTE*>(const_cast<char*>(token.data()))};
    auto scope = std::string(kTokenEntropy) + "\n" + account_base();
    DATA_BLOB entropy{static_cast<DWORD>(scope.size()), reinterpret_cast<BYTE*>(scope.data())};
    DATA_BLOB out{};
    if (!CryptProtectData(&in, L"SixM launcher", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        log("account", "could not protect the session token; you will need to sign in next time");
        return;
    }
    fs::create_directories(profile_dir_, ec);
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
}

void Backend::account_apply_profile(const Value& me) {
    account_.state = "signed_in";
    account_.player_id = me.get_string("player_id");
    auto identity = sixm::launcher::account_identity(me);
    account_.needs_public_username = identity.needsUsername;
    account_.display_name = std::move(identity.displayName);
    account_.email = me.get_string("email");
    account_.verified = me.get_bool("email_verified");
    account_.member_since = me.get_string("member_since");
    // B008: preset avatars only; anything else is drawn as the default monogram by the page.
    const std::string avatar = me.get_string("avatar");
    account_.avatar = avatar.size() < 64 && avatar.rfind("sixm-avatar:v1:", 0) == 0 ? avatar : std::string();
    account_.updated_at = me.get_string("updated_at");
    account_.message.clear();
    account_checked_ = Clock::now();
    profile_token_ = account_token_; // every caller applies the answer to /v1/me (or PATCH) made with this token
    account_take_look(account_.player_id); // 0.2.41: each account has its own look
    account_remember();
}

void Backend::run_task(std::function<void()> fn) {
    {
        std::lock_guard lock(ping_m_);
        PingJob job;
        job.kind = PingJob::Task;
        job.task = std::move(fn);
        ping_jobs_.push_front(std::move(job)); // account actions go before latency checks
    }
    ping_cv_.notify_one();
}

void Backend::check_newest(std::function<void(std::string version)> done) {
    if constexpr (sizeof SERVICE_UPDATE_FEED == 1) return done(""); // this launcher looks for no updates
    auto alive = alive_;
    run_task([this, alive, done = std::move(done)] {
        int status = 0;
        std::string body, error, version;
        if (http_request("GET", sixm::launcher::update_feed, "", "", "update feed", status, body, error, nullptr, 65536) && status == 200)
            version = sixm::launcher::version_from_feed(body);
        ui_post(alive, "the check for a newer SixM", [this, alive, done, version, error, status] {
            if (!alive->load()) return;
            if (version.empty()) log("update", "could not read the newest version: " + (error.empty() ? "answer " + std::to_string(status) : error));
            done(version);
        });
    });
}

void Backend::account_call(const std::string& method, const std::string& path, const Value& body, bool with_token,
                           AccountDone done) {
    const std::string url = account_base() + path;
    const std::string json_body = body.is_object() ? ui::json::serialize(body) : std::string();
    const std::string token = with_token ? account_token_ : std::string();
    // The SixM service only, and not while a game waits for its join ticket: the check takes seconds the controller's wait has
    // no room for (request_runtime_ticket asks for it afterwards).
    const bool service_call = url.rfind(std::string(account_issuer) + "/", 0) == 0, explain = service_call && path != "/v1/join-token";
    auto alive = alive_;
    run_task([this, alive, method, url, json_body, token, service_call, explain, done = std::move(done)] {
        int status = 0;
        std::string text, error, auth_token;
        sixm::launcher::net::Failure failure;
        const bool ok = http_request(method, url, json_body, token, "account service", status, text, error, &auth_token, 2u << 20, &failure);
        Value problem;
        if (!ok && failure.error && explain) {
            namespace net = sixm::launcher::net;
            const std::string service = std::string(account_issuer).substr(8);
            const auto found = sixm::launcher::closing::wait([service, failure] {
                return net::examine(wide(service), wide(std::string(account_website).substr(8)), failure.error, failure.tls);
            }, std::chrono::milliseconds(0));
            if (!found) return; // SixM closed meanwhile
            const auto& e = *found;
            const auto a = net::advice(net::classify(e), e.proxy);
            Value steps = Value::array();
            for (const char* s : a.steps) steps.push(s);
            problem = obj({{"id", a.id}, {"title", a.title}, {"text", a.text}, {"steps", steps}, {"detail", net::detail(service, e)}});
            error = a.title;
        }
        ui_post(alive, "the SixM account", [this, alive, ok, status, text, error, auth_token, service_call, problem, done] {
            if (!alive->load()) return;
            using sixm::launcher::net::Shown;
            if (sixm::launcher::net::after_call(service_call, ok || status > 0, problem.is_object()) != Shown::keep) {
                if (problem.is_object() && account_problem_.get_string("detail") != problem.get_string("detail"))
                    log("account", "sign-in service: " + problem.get_string("id") + " (" + problem.get_string("detail") + ")");
                const bool changed = problem.is_object() || account_problem_.is_object();
                account_problem_ = problem;
                if (changed) emit("launcher.account", account_json());
            }
            Value v;
            // A received 4xx must not become a retryable outage when only its
            // response body was interrupted. Never consume partial credentials.
            if (!ok) return done(status >= 400 ? status : 0, std::move(v), {}, error);
            if (auto parsed = ui::json::parse(text)) v = std::move(parsed.value());
            done(status, std::move(v), auth_token, {});
        });
    });
}

void Backend::account_refresh(std::function<void()> then) {
    if (account_base().empty() || account_token_.empty()) {
        if (!account_base().empty()) {
            account_ = Account{};
            emit("launcher.account", account_json());
        }
        if (then) then();
        return;
    }
    if (account_.state != "signed_in") account_.state = "checking"; // a background re-check keeps the profile shown
    account_checked_ = Clock::now();
    const std::string token = account_token_;
    account_call("GET", "/v1/me", Value(), true, [this, token, then](int status, Value body, std::string, std::string error) {
        if (account_token_ == token) { // a sign-in or sign-out meanwhile makes this answer stale
            if (status == 200 && body.is_object()) {
                account_apply_profile(body);
            } else if (status == 401) {
                if (profile_token_ == token) account_mark_expired(account_.player_id); // kept in Switch account, to sign in again
                account_store_token("");
                account_ = Account{};
                account_.message = "You were signed out: from the website, by a password or email change, or because the account was deleted. Sign in again.";
            } else if (sixm::launcher::admission::preserve_profile(status, account_.state, account_.verified,
                                                                   profile_token_ == token)) {
                account_.message = "Connection interrupted. Showing your last verified profile.";
            } else {
                account_.state = "offline";
                account_.message = account_error(status, body, error).second;
            }
            emit("launcher.account", account_json());
        }
        if (then) then();
    });
}
// ---- 0.2.41: saved accounts (Switch account) --------------------------------------------------------------------
// accounts.json (account_store.hpp) lists the accounts signed in on this PC. Each session is sealed exactly like
// account.dat: DPAPI for this Windows user, scoped to the account service. The email goes in the same sealed blob (for a
// prefilled sign-in once a session ends), so neither is ever in plain text on disk or shown in the page's list.
namespace accounts = sixm::launcher::accounts;

void Backend::accounts_load() {
    std::string error;
    accounts_ = accounts::load(accounts_file(), &error);
    if (!error.empty()) log("account", error + "; the saved accounts list starts empty and is rewritten at the next sign-in");
}

void Backend::accounts_save() {
    if (!accounts::save(accounts_file(), accounts_)) log("account", "could not save the list of saved accounts");
}

std::string Backend::account_seal(const std::string& token, const std::string& email) const {
    std::string plain = ui::json::serialize(obj({{"token", token}, {"email", email}}));
    DATA_BLOB in{static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE*>(plain.data())};
    auto scope = std::string(kTokenEntropy) + "\n" + account_base();
    DATA_BLOB entropy{static_cast<DWORD>(scope.size()), reinterpret_cast<BYTE*>(scope.data())};
    DATA_BLOB out{};
    const bool ok = CryptProtectData(&in, L"SixM launcher", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
    SecureZeroMemory(plain.data(), plain.size());
    if (!ok) return {};
    std::string blob(reinterpret_cast<char*>(out.pbData), out.cbData);
    LocalFree(out.pbData);
    return accounts::base64(blob);
}

bool Backend::account_unseal(const std::string& sealed, std::string& token, std::string& email) const {
    token.clear();
    email.clear();
    std::string blob;
    if (sealed.empty() || !accounts::unbase64(sealed, blob)) return false;
    DATA_BLOB in{static_cast<DWORD>(blob.size()), reinterpret_cast<BYTE*>(blob.data())};
    auto scope = std::string(kTokenEntropy) + "\n" + account_base();
    DATA_BLOB entropy{static_cast<DWORD>(scope.size()), reinterpret_cast<BYTE*>(scope.data())};
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return false;
    std::string plain(reinterpret_cast<char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    const auto v = ui::json::parse(plain);
    SecureZeroMemory(plain.data(), plain.size());
    if (!v || !v->is_object()) return false;
    token = v->get_string("token");
    email = v->get_string("email");
    return true;
}

void Backend::account_revoke(const std::string& token) {
    const std::string base = account_base();
    if (token.empty() || base.empty()) return;
    run_task([base, token] {
        int status = 0;
        std::string text, error;
        http_request("POST", base + "/api/auth/sign-out", "{}", token, "account service", status, text, error, nullptr);
    });
}

void Backend::account_remember() {
    const std::string base = account_base();
    if (base.empty() || !accounts::may_remember(account_token_, profile_token_, account_.player_id)) return;
    accounts::Saved* have = accounts::find(accounts_, base, account_.player_id);
    if (have && !have->expired && !have->sealed.empty() && accounts_sealed_ == account_token_ &&
        accounts_.current == account_.player_id && have->display_name == account_.display_name && have->avatar == account_.avatar)
        return;
    std::string sealed;
    if (have && !have->sealed.empty()) {
        std::string old, mail;
        if (account_unseal(have->sealed, old, mail) && old == account_token_ && mail == account_.email) sealed = have->sealed;
        else if (!old.empty() && old != account_token_) account_revoke(old); // the same account signed in again: its old session ends
        SecureZeroMemory(old.data(), old.size());
        SecureZeroMemory(mail.data(), mail.size());
    }
    accounts::Saved a;
    a.issuer = base;
    a.player_id = account_.player_id;
    a.display_name = account_.display_name;
    a.avatar = account_.avatar;
    a.sealed = sealed.empty() ? account_seal(account_token_, account_.email) : sealed;
    a.last_used = unix_ms();
    if (a.sealed.empty()) log("account", "could not protect the session for Switch account; this account will need a sign-in to switch back");
    accounts::Saved evicted;
    if (!accounts::upsert(accounts_, std::move(a), &evicted)) return;
    accounts_sealed_ = account_token_;
    if (!evicted.player_id.empty()) {
        log("account", "five accounts are saved on this PC; the one used longest ago was removed from the list and signed out");
        std::string old, mail;
        if (account_unseal(evicted.sealed, old, mail)) account_revoke(old);
        SecureZeroMemory(old.data(), old.size());
    }
    accounts_save();
}

void Backend::account_mark_expired(const std::string& player_id) {
    accounts::Saved* a = accounts::find(accounts_, account_base(), player_id);
    if (!a || a->expired) return;
    a->expired = true; // the sealed blob stays: its email prefills the next sign-in (development form)
    accounts_save();
}

// The look (launcher.look, sixm-look.json) belongs to one account. When another account signs in, the look so far goes
// with the account that made it and the new account gets its own back, or the story character if it has none yet: no
// character from one account shows for another. The first account after this update keeps the look the launcher had.
void Backend::account_take_look(const std::string& player_id) {
    if (!accounts::valid_player_id(player_id) || accounts_.look_owner == player_id) return;
    look_sync(); // a look saved in game (F8) since the launcher last read it goes with the account that made it
    if (accounts_.look_owner.empty()) {
        accounts_.look_owner = player_id;
        accounts_save();
        return;
    }
    for (auto& a : accounts_.list)
        if (a.player_id == accounts_.look_owner) a.look = look_json();
    Value next;
    if (accounts::Saved* mine = accounts::find(accounts_, account_base(), player_id)) {
        next = std::move(mine->look);
        mine->look = Value();
    }
    look_model_.clear();
    look_shape_ = sixm::launcher::LookShape{};
    look_outfit_.clear();
    look_pieces_.clear();
    look_ink_.clear();
    if (next.is_object() && valid_look_model(next.get_string("model"))) {
        look_model_ = next.get_string("model");
        if (!look_model_.empty()) {
            look_shape_ = sixm::launcher::look_shape_of(&next);
            look_outfit_ = sixm::launcher::look_outfit_of(next.find("outfit"));
            look_pieces_ = sixm::launcher::look_pieces_of(next.find("pieces"));
            look_ink_ = sixm::launcher::look_ink_of(next.find("ink"));
        }
    }
    look_serial_ = std::max<std::int64_t>(unix_ms(), look_serial_ + 1); // newer than any copy's file: this one wins
    accounts_.look_owner = player_id;
    accounts_save();
    save();
    look_write_all();
    emit("launcher.look", look_json()); // the creator page reloads this account's look
}

std::string Backend::account_switch_blocked() const {
    const char* busy = busy_reason();
    const bool game_open = (busy && std::string(busy) == "game") || selftest_game_running_ || game_pid() != 0;
    return accounts::switch_blocked(setup_child_ != nullptr, conn_.state, game_open);
}
// ---- B008: browser sign-in (RFC 8252 loopback + PKCE) and the website -----------------------------

namespace {
std::string b64url(const unsigned char* p, std::size_t n) {
    static const char* abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    for (std::size_t i = 0; i < n; i += 3) {
        const unsigned v = (p[i] << 16) | ((i + 1 < n ? p[i + 1] : 0) << 8) | (i + 2 < n ? p[i + 2] : 0);
        out += abc[(v >> 18) & 63];
        out += abc[(v >> 12) & 63];
        if (i + 1 < n) out += abc[(v >> 6) & 63];
        if (i + 2 < n) out += abc[v & 63];
    }
    return out;
}

bool random_b64url(std::size_t bytes, std::string& out) {
    std::vector<unsigned char> buf(bytes);
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, buf.data(), static_cast<ULONG>(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG))) return false;
    out = b64url(buf.data(), buf.size());
    SecureZeroMemory(buf.data(), buf.size());
    return true;
}

bool sha256_b64url(const std::string& text, std::string& out) {
    unsigned char digest[32];
    if (!BCRYPT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(text.data())),
                                   static_cast<ULONG>(text.size()), digest, sizeof digest)))
        return false;
    out = b64url(digest, sizeof digest);
    return true;
}

std::string url_param(const std::string& query, const std::string& key) {
    std::size_t at = 0;
    while (at <= query.size()) {
        const std::size_t end = std::min(query.find('&', at), query.size());
        const std::string part = query.substr(at, end - at);
        if (part.rfind(key + "=", 0) == 0) return part.substr(key.size() + 1);
        at = end + 1;
    }
    return {};
}

bool url_safe(const std::string& s, std::size_t min, std::size_t max) {
    if (s.size() < min || s.size() > max) return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_'; });
}

/// "SixM Launcher (<this PC's name>)" on the account's device list: letters, digits and a few marks.
std::string device_name() {
    wchar_t buf[MAX_COMPUTERNAME_LENGTH + 1]{};
    DWORD n = MAX_COMPUTERNAME_LENGTH + 1;
    std::string out;
    if (GetComputerNameW(buf, &n))
        for (DWORD i = 0; i < n && out.size() < 40; ++i)
            if (buf[i] < 128 && (std::isalnum(buf[i]) || buf[i] == '-' || buf[i] == '_' || buf[i] == '.')) out += static_cast<char>(buf[i]);
    return out.empty() ? "Windows" : out;
}

bool http_origin(const std::string& url) {
    return url.rfind("https://", 0) == 0 || url.rfind("http://127.0.0.1:", 0) == 0 || url.rfind("http://localhost:", 0) == 0;
}
} // namespace

void Backend::account_discover(std::function<void(std::string error)> then) {
    const std::string base = account_base();
    if (!account_web_.launcher_sign_in.empty() && account_web_.base == base) return then("");
    account_call("GET", "/.well-known/sixm-accounts", Value(), false, [this, base, then](int status, Value body, std::string, std::string error) {
        if (production_accounts(base) && (status == 404 || status >= 500)) return then(accounts_closed);
        if (status != 200 || !body.is_object()) return then(error.empty() ? "the account service answered HTTP " + std::to_string(status) : error);
        if (base != account_base()) return then("the account service changed");
        if (base == account_issuer && body.get_string("issuer") != base) return then("unexpected account issuer");
        const Value* web = body.find("web");
        if (!web || !web->is_object()) return then("this account service has no website for signing in");
        AccountWeb w;
        w.base = base;
        w.origin = web->get_string("origin");
        if (base == account_issuer && w.origin != account_website) return then("unexpected account website");
        // Every page the launcher opens must be on the website's own origin (no open redirects).
        auto page = [&](const char* key) {
            const std::string u = web->get_string(key);
            if (w.origin.empty() || !u.starts_with(w.origin + "/") || u.size() >= 512 ||
                u.find_first_of("\\#\"") != std::string::npos ||
                std::any_of(u.begin(), u.end(), [](unsigned char c) { return c <= 0x20 || c == 0x7f; })) return std::string();
            return u;
        };
        if (!http_origin(w.origin)) return then("the account service named an unsafe website");
        // An HTTPS account service only hands sign-in to an HTTPS website.
        if (base.rfind("https://", 0) == 0 && w.origin.rfind("https://", 0) != 0) return then("the account service named an insecure website");
        w.account = page("account");
        w.sign_in = page("sign_in");
        w.register_ = page("register");
        w.launcher_sign_in = page("launcher_sign_in");
        w.launcher_done = page("launcher_done");
        if (w.launcher_sign_in.empty() || w.launcher_done.empty()) return then("the account service's website pages are missing");
        account_web_ = w;
        then("");
    });
}

bool Backend::open_url(const std::string& url) {
    // Developer mode only: SIXM_LAUNCHER_BROWSER runs another browser (end-to-end tests drive a
    // headless one): "<program> [args] {url}". Otherwise the player's default browser.
    wchar_t custom[1024]{};
    if (settings_.developer_mode && GetEnvironmentVariableW(L"SIXM_LAUNCHER_BROWSER", custom, 1024) > 0) {
        std::wstring cmd = custom;
        const std::size_t at = cmd.find(L"{url}");
        if (at == std::wstring::npos) return false;
        cmd.replace(at, 5, L"\"" + wide(url) + L"\"");
        STARTUPINFOW si{sizeof si};
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        log("account", "opened the sign-in page with SIXM_LAUNCHER_BROWSER (developer mode)");
        return true;
    }
    return reinterpret_cast<INT_PTR>(ShellExecuteW(window_, L"open", wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

bool Backend::browser_start(std::string& code, std::string& message) {
    browser_stop();
    std::string verifier, challenge, state;
    if (!random_b64url(32, verifier) || !sha256_b64url(verifier, challenge) || !random_b64url(24, state))
        return code = "crypto_failed", message = "Windows could not generate a sign-in code.", false;
    // Loopback only, on a port Windows picks; nothing outside this PC can connect.
    SOCKET ls = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    int len = sizeof addr;
    BOOL excl = TRUE;
    if (ls == INVALID_SOCKET || setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&excl), sizeof excl) != 0 ||
        ::bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 || ::listen(ls, 4) != 0 ||
        getsockname(ls, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
        if (ls != INVALID_SOCKET) closesocket(ls);
        return code = "listen_failed", message = "The launcher could not listen on 127.0.0.1 for the browser's answer.", false;
    }
    const int port = ntohs(addr.sin_port);
    const auto& page = account_web_.launcher_sign_in;
    const std::string url = sixm::launcher::sign_in_link(page, port, state, challenge);
    browser_.active = true;
    browser_.state = state;
    browser_.port = port;
    browser_.url = url;
    browser_.cancel = std::make_shared<std::atomic<bool>>(false);
    const std::string done_page = account_web_.launcher_done, token_url = account_base() + "/api/auth/launcher/token";
    auto cancel = browser_.cancel;
    auto alive = alive_;
    browser_.listener = std::thread([this, alive, cancel, ls, state, verifier, done_page, token_url] {
        try {
            const auto deadline = Clock::now() + std::chrono::minutes(10);
            std::string token, error = "timeout";
            while (!cancel->load() && Clock::now() < deadline) {
                fd_set rd;
                FD_ZERO(&rd);
                FD_SET(ls, &rd);
                timeval tv{0, 250000};
                if (::select(0, &rd, nullptr, nullptr, &tv) <= 0) continue;
                SOCKET c = ::accept(ls, nullptr, nullptr);
                if (c == INVALID_SOCKET) continue;
                DWORD rcv_timeout = 1000;
                setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&rcv_timeout), sizeof rcv_timeout);
                std::string req;
                char buf[2048];
                // Audit B008-5: one connection gets 3 s in all, so a slow local client cannot hold the listener.
                const auto read_until = Clock::now() + std::chrono::seconds(3);
                while (req.size() < 8192 && req.find("\r\n\r\n") == std::string::npos && Clock::now() < read_until && !cancel->load()) {
                    const int n = ::recv(c, buf, sizeof buf, 0);
                    if (n <= 0) break;
                    req.append(buf, n);
                }
                auto reply = [&](const std::string& head) {
                    const std::string r = head + "\r\nContent-Length: 0\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n";
                    ::send(c, r.data(), static_cast<int>(r.size()), 0);
                    ::shutdown(c, SD_BOTH);
                    closesocket(c);
                };
                // GET /sixm/callback?code=...&state=... HTTP/1.1 ; anything else (a favicon) is not found.
                const std::string first = req.substr(0, req.find("\r\n"));
                const std::string prefix = "GET /sixm/callback?";
                if (first.rfind(prefix, 0) != 0) { reply("HTTP/1.1 404 Not Found"); continue; }
                const std::string query = first.substr(prefix.size(), first.find(' ', prefix.size()) - prefix.size());
                if (url_param(query, "state") != state) { reply("HTTP/1.1 400 Bad Request"); continue; } // not ours: keep waiting
                const std::string code = url_param(query, "code"), denied = url_param(query, "error");
                std::string result = "error";
                if (!denied.empty()) {
                    error = "denied", result = "denied";
                } else if (url_safe(code, 43, 43)) {
                    // Redeem the code now, so the page the browser lands on tells the truth.
                    int status = 0;
                    std::string text, err;
                    const std::string body = ui::json::serialize(obj({{"code", code}, {"code_verifier", verifier}, {"device", device_name()}}));
                    http_request("POST", token_url, body, "", "account service", status, text, err, nullptr);
                    Value v;
                    if (auto parsed = ui::json::parse(text)) v = std::move(parsed.value());
                    token = status == 200 && v.is_object() ? v.get_string("token") : std::string();
                    if (!token.empty() && token.size() < 512) error.clear(), result = "ok";
                    else error = err.empty() ? (v.is_object() && !v.get_string("message").empty() ? v.get_string("message") : "HTTP " + std::to_string(status)) : err, token.clear();
                } else {
                    error = "the browser returned a malformed code";
                }
                reply("HTTP/1.1 302 Found\r\nLocation: " + done_page + (done_page.find('?') == std::string::npos ? "?result=" : "&result=") + result);
                break;
            }
            closesocket(ls);
            if (cancel->load()) {
                // Audit B008-5: cancelled after the code was redeemed: end that session on the service
                // rather than leave it signed in for 30 days.
                if (!token.empty()) {
                    int st = 0;
                    std::string t2, e2;
                    http_request("POST", token_url.substr(0, token_url.find("/api/auth/")) + "/api/auth/sign-out", "{}", token, "account service", st, t2, e2, nullptr);
                }
                return;
            }
            ui_post(alive, "browser sign-in", [this, alive, cancel, token, error] {
                if (alive->load() && !cancel->load()) browser_done(token, error);
            });
        } catch (...) { // never out of the thread: that would end the launcher
            worker_fault(alive, "browser sign-in", std::current_exception());
        }
    });
    if (!open_url(url)) {
        browser_stop();
        return code = "browser_failed", message = "Windows could not open your browser.", false;
    }
    log("account", "waiting for the browser to finish signing in (127.0.0.1:" + std::to_string(port) + ")");
    emit("launcher.account", account_json());
    return true;
}

void Backend::browser_stop() {
    if (browser_.cancel) browser_.cancel->store(true);
    // Audit B008-5: not joined here, so a token exchange in flight (up to WinHTTP's timeouts)
    // never freezes the window. The thread notices the cancel, finishes on its own, and is
    // joined at shutdown.
    if (browser_.listener.joinable()) browser_retired_.push_back(std::move(browser_.listener));
    const bool was = browser_.active;
    browser_ = BrowserSignIn{};
    if (was && alive_->load()) emit("launcher.account", account_json());
}

void Backend::browser_done(const std::string& token, const std::string& error) {
    if (browser_.listener.joinable()) browser_.listener.join();
    browser_ = BrowserSignIn{};
    if (token.empty()) {
        account_.message = error == "denied" ? "Sign-in was cancelled in the browser."
                           : error == "timeout" ? "The browser sign-in timed out. Try again."
                                                : "Signing in through the browser failed: " + error + ".";
        log("account", account_.message);
        emit("launcher.account", account_json());
        return;
    }
    // 0.2.41: an added account does not replace the one the running game uses (the new session is not kept).
    if (!account_token_.empty() && account_token_ != token) {
        if (const auto why = account_switch_blocked(); !why.empty()) {
            account_.message = why + " Then add the account again.";
            log("account", "a browser sign-in finished while the game was busy; it was not used");
            emit("launcher.account", account_json());
            return;
        }
    }
    account_remember(); // the account in use stays saved (only if its profile was verified for its token)
    account_store_token(token);
    account_ = Account{}; // nothing of the previous account goes with the new session until /v1/me names it
    account_.state = "checking";
    emit("launcher.account", account_json());
    account_call("GET", "/v1/me", Value(), true, [this, token](int status, Value me, std::string, std::string err) {
        if (account_token_ != token) return;
        if (status == 200 && me.is_object()) {
            account_apply_profile(me);
            log("account", "signed in through the browser as " + account_.display_name + " (" + account_.player_id + ")");
        } else if (status == 401) {
            account_store_token("");
            account_ = Account{};
            account_.message = account_error(status, me, err).second;
        } else { // audit B008-5: keep the new session; the profile is read at the next check
            account_.state = "offline";
            account_.message = account_error(status, me, err).second;
        }
        emit("launcher.account", account_json());
    });
}

// ---- periodic --------------------------------------------------------------------------------

void Backend::tick() { guarded("the launcher's regular update", [this] { tick_once(); }); }

bool Backend::phone_current() const {
    return phone_.current(account_.player_id) && account_.verified && account_.state == "signed_in" &&
           !account_token_.empty() && account_token_ == profile_token_ &&
           client_ && client_->running() && !conn_.user_disconnect && runtime_trusted_ &&
           development_profile_.empty() && sizeof SERVICE_PHONE_MARKET > 1 && production_accounts(account_base());
}

void Backend::phone_tick() {
    if (!phone_.armed()) return;
    if (!phone_current() || (conn_.state != "connected" && conn_.state != "launching")) return phone_.reset();
    if (conn_.state != "connected") return;
    const auto request = phone_.poll(client_->runtime_job(), client_exe());
    if (!request) return;
    account_call("POST", "/v1/launcher/market-code", obj({{"audience", SERVICE_PHONE_MARKET}}), true,
        [this, request, attempt = join_generation_](int status, Value body, std::string, std::string) {
            if (attempt != join_generation_) return;
            if (!phone_current() || conn_.state != "connected" || status != 200 ||
                !body.is_object() || body.get_int("expires_in", 0) != 60) {
                phone_.finish(request, {}, {});
                return;
            }
            phone_.finish(request, body.get_string("code"), body.get_string("player"));
        });
}

void Backend::tick_once() {
    if (folder_checks_.overdue(Clock::now(), folder_silent_)) folders_changed();
    folder_waits_.run(Clock::now());
    phone_tick();
    // A child whose exit never reached the UI thread (posting it threw, e.g. out of memory): hand it over again, so the
    // launcher stops treating the game client (or Prepare, or the local test server) as running.
    for (auto [child, what] : {std::pair<Child*, const char*>{client_.get(), "the game client"}, {setup_child_.get(), "installation setup"},
                               {server_.get(), "the local test server"}}) {
        if (!child || !child->exit_lost() || !child->redeliver_exit()) continue;
        const std::string note = std::string("The end of ") + what + " did not reach the launcher at first (Windows may be low on memory); SixM has caught up.";
        log("launcher", std::string(what) + ": its exit was lost on the way to the UI thread and has been handed over again");
        diag_record(note);
    }
    if (is_runtime_package() && conn_.state == "launching" && Clock::now() > runtime_deadline_) {
        ++join_generation_;
        conn_.last_error = runtime_phase_ == "waiting_for_runtime" ? "The host did not report a controllable character after cold startup. Check the game and retry." : "This join step timed out. Check the server and host, then retry.";
        set_conn("failed", conn_.last_error);
        if (client_) {
            client_->write_line("");
            std::ofstream(cancel_file_, std::ios::binary).close();
            client_->terminate_after(runtime_cleanup_timeout);
        }
    }
    // Auto refresh, the directory and the account re-read run only while the window is on screen: a launcher waiting
    // in the tray all day (Start with Windows) or minimized under a game stays quiet, and is fresh again when shown.
    const bool shown = window_shown();
    if (shown && settings_.refresh_seconds > 0 && Clock::now() - last_refresh_ > std::chrono::seconds(settings_.refresh_seconds))
        ping_all(false);
    // The directory is read at start and then every 60 s (A009 drops servers silent for 90 s).
    if (shown && !directory_base().empty() && (last_directory_ == Clock::time_point{} || Clock::now() - last_directory_ > std::chrono::seconds(60)))
        fetch_directory();
    if (conn_.state == "connected") emit("launcher.connection", connection_json());
    native_play_online();
    if (play_flush_at_ != Clock::time_point{} && Clock::now() >= play_flush_at_) { // reports an earlier run left
        play_flush_at_ = {};
        play_send_next();
    }
    if (Clock::now() < perf_until_) sample_performance(); // B011: only while the page watches
    if (!retry_server_.empty() && Clock::now() >= retry_at_ && !client_) {
        const std::string id = retry_server_;
        std::string code, message;
        if (!connect(id, code, message, true)) set_conn("failed", message);
    }
    // B008: the website can rename the player, change the avatar or sign this launcher out;
    // re-read the profile every 2 minutes (the page also asks when the window regains focus).
    if (shown && (account_.state == "signed_in" || account_.state == "offline") && !account_token_.empty() &&
        Clock::now() - account_checked_ > std::chrono::minutes(2))
        account_refresh();
}

// SixM Online: Play Online chosen in the game's native pause menu (native_request.hpp). Taken only when the game
// this launcher started is open offline, after Leave Online or after a failed join that kept it, and nothing is joining; the join is the launcher's
// own Join of the selected server, with its signed-in account. The request file is consumed whatever it says.
void Backend::native_play_online() {
#ifdef SIXM_CONTROLLER_SHA256
    if (!is_runtime_package() || native_host_.empty() ||
        !sixm::launcher::can_consume_native_join(conn_.state, setup_child_ || client_)) return;
    const auto root = native_host_.parent_path();
    const auto text = sixm::launcher::read_native_record(root / L"sixm-native-request.json", true);
    sixm::launcher::NativeRequest request;
    if (!text || !sixm::launcher::parse_native_request(*text, request)) return;
    const auto mark = sixm::launcher::read_native_record(root / L"sixm-owned-game.json", false);
    if (!mark) return;
    const auto owner = ui::json::parse(*mark);
    if (!owner || !owner->is_object() || owner->get_int("pid") != request.pid) return;
    auto exe = prepared_program(native_host_);
    if (exe.empty()) return;
    const auto paired = (native_host_ / L"handset" / L"vodka.exe").make_preferred();
    exe.make_preferred();
    if (_wcsicmp(wide(owner->get_string("path")).c_str(), paired.c_str()) == 0) {
        if (!runtime_trusted_ || exe.filename() != L"vodka.exe") return;
        const char* hash = nullptr;
        for (const auto& pin : runtime_pins)
            if (std::wstring_view(pin.name) == L"handset/vodka.exe") hash = pin.sha256;
        if (!hash) return;
        const RuntimePin pin[] = {{L"handset/vodka.exe", hash}};
        std::vector<HANDLE> handles;
        const bool verified = lock_pins(native_host_, pin, handles);
        for (HANDLE h : handles) CloseHandle(h);
        if (!verified) return;
        exe = paired;
    }
    const auto started = sixm::launcher::native_process_start(request.pid, exe);
    if (started.empty() || started != owner->get_string("started") ||
        _wcsicmp(wide(owner->get_string("path")).c_str(), exe.c_str()) != 0) return;
    const auto nowMs = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
    const bool sameProcess = native_request_pid_ == request.pid && native_process_started_ == started;
    if (!sixm::launcher::accept_native_request(request, request.pid, nowMs, sameProcess ? native_request_serial_ : 0)) return;
    native_process_started_ = started;
    native_request_pid_ = request.pid;
    native_request_serial_ = request.serial;
    std::error_code ec;
    const auto* install = find_install(active_install_);
    if (!install || install->id != native_install_ || fs::canonical(install->host_dir, ec) != native_host_ || ec) {
        set_conn("failed", "Select the installation for the open game in Settings, then choose Play Online again.");
        return;
    }
    if (last_server_.empty()) {
        set_conn("failed", "Choose a server in the launcher, then choose Play Online again.");
        return;
    }
    std::string code, message;
    play_entry_ = "game_menu";
    // Native menu joins have no launcher prompt. Never inherit a previous Join's consent.
    stream_session_consent_ = "none";
    stream_approval_.clear();
    stream_server_id_.clear();
    if (!connect(last_server_, code, message, false)) set_conn("failed", message);
    play_entry_ = "launcher";
#endif
}

// ---- methods -----------------------------------------------------------------------------------



void Backend::manage_world(const Value& request_in, ui::Responder reply) {
    if (world_busy_) return void(reply.reject("busy", "A world operation is in progress."));
    const auto action = request_in.get_string("action");
    const auto id = request_in.get_string("id");
    if (action != "list" && action != "create" && (id.size() != 32 || id.find_first_not_of("0123456789abcdef") != std::string::npos))
        return void(reply.reject("invalid_world", "Choose a saved world."));
    // The F8 mod menu policy (gameplay.toml [menu]) is the launcher's part of the world: the hosting component
    // refuses settings it does not know, so it never sees "menu"; the launcher writes it beside that component.
    Value request = request_in;
    std::optional<MenuPolicy> menu;
    if (auto* settings = request.find("settings"); settings && settings->find("menu")) {
        std::string error;
        menu = menu_policy_from_json(*settings->find("menu"), error);
        if (!menu) return void(reply.reject("invalid_menu", error));
        auto& members = const_cast<Value*>(settings)->as_object();
        members.erase(std::remove_if(members.begin(), members.end(), [](const auto& m) { return m.first == "menu"; }), members.end());
    }
    const auto sid = "world-" + id;
    if ((action == "delete" || action == "configure") && conn_.server_id == sid &&
        (conn_.state == "launching" || conn_.state == "handshaking" || conn_.state == "connected" || conn_.state == "disconnecting"))
        return void(reply.reject("busy", "Disconnect from this world before changing it."));
    world_busy_ = true;
    auto alive = alive_;
    run_task([this, alive, request, action, id, sid, reply, menu] {
        const auto kit = exe_dir_ / L"hosting";
        const auto worlds = profile_dir_ / L"hosting" / L"worlds";
        const auto world_dir = [&](const std::string& world) { return worlds / std::wstring(world.begin(), world.end()); };
        // A policy saved before the world's first start waits for the gameplay.toml that start renders.
        bool first_start_menu = false;
        std::string menu_error;
        if ((action == "start" || action == "restart") && world_menu_pending(world_dir(id))) {
            if (!fs::exists(world_dir(id) / L"data" / L"gameplay.toml")) first_start_menu = true;
            else if (!apply_pending_world_menu(world_dir(id), menu_error))
                menu_error = "The mod menu settings could not be written: " + menu_error;
        }
        auto result = menu_error.empty() ? hosting_request(kit, profile_dir_, request)
                                         : Value::object({{"ok", false}, {"error", menu_error}});
        if (result.get_bool("ok")) {
            if (menu && (action == "create" || action == "configure")) {
                const auto* world = result.find("world");
                const auto target = action == "create" && world ? world->get_string("id") : id;
                if (target.size() == 32 && target.find_first_not_of("0123456789abcdef") == std::string::npos &&
                    !save_world_menu(world_dir(target), *menu, menu_error))
                    result = Value::object({{"ok", false}, {"error", "The world was saved, but its mod menu settings were not: " + menu_error}});
            }
            if (first_start_menu) {
                // Restarted once so the server reads the policy; later starts keep it (the hosting component
                // keeps gameplay.toml lines it does not own).
                if (!apply_pending_world_menu(world_dir(id), menu_error))
                    result = Value::object({{"ok", false}, {"error", "The world started without its mod menu settings: " + menu_error}});
                else
                    result = hosting_request(kit, profile_dir_, Value::object({{"action", "restart"}, {"id", id}}));
            }
            const auto describe = [&](Value& world) {
                const auto wid = world.get_string("id");
                if (wid.size() != 32 || wid.find_first_not_of("0123456789abcdef") != std::string::npos) return;
                const auto m = load_world_menu(world_dir(wid));
                if (m.policy) world.set("menu", menu_policy_to_json(*m.policy));
                else world.set("menuError", m.error);
                if (m.pending) world.set("menuPending", true);
            };
            if (auto* list = const_cast<Value*>(result.find("worlds")); list && list->is_array())
                for (auto& world : list->as_array()) describe(world);
            if (auto* world = const_cast<Value*>(result.find("world")); world && world->is_object()) describe(*world);
        }
        ui_post(alive, "saved worlds", [this, alive, action, id, sid, reply, result = std::move(result)]() mutable {
            if (!*alive) return;
            world_busy_ = false;
            if (!result.get_bool("ok")) return void(reply.reject("hosting_failed", result.get_string("error", "The world operation failed.")));
            if (action == "join") {
                const auto* world = result.find("world");
                if (!world || world->get_string("id") != id || !world->get_bool("running") ||
                    world->get_string("host") != "127.0.0.1" || !valid_pin(world->get_string("fingerprint")) ||
                    world->get_int("port") < 1 || world->get_int("port") > 65535)
                    return void(reply.reject("untrusted_world", "The running world's local endpoint could not be verified."));
                auto* server = find(sid);
                if (!server) { servers_.emplace_back(); server = &servers_.back(); }
                server->id = sid; server->source = "hosted";
                server->host = "127.0.0.1"; server->port = static_cast<int>(world->get_int("port"));
                server->directory_pin = world->get_string("fingerprint"); server->name = trim_name(world->get_string("name"), 64);
                result.set("server", server_json(*server));
            }
            if (action == "delete") {
                servers_.erase(std::remove_if(servers_.begin(), servers_.end(), [&](const Server& s){ return s.id == sid; }), servers_.end());
                favourites_.erase(std::remove(favourites_.begin(), favourites_.end(), sid), favourites_.end());
                recent_.erase(std::remove(recent_.begin(), recent_.end(), sid), recent_.end());
                if (last_server_ == sid) last_server_.clear();
                save();
            }
            reply.resolve(std::move(result));
        });
    });
}

bool Backend::register_methods() {
    bool ok = true;
    auto reg = [&](const char* name, const char* schema, ui::MethodHandler h) {
        ui::MethodOptions o;
        if (schema) o.params = ui::Schema::compile_text(schema).value();
        ok = host_.register_method(name, o, guard_method(name, std::move(h))).ok() && ok;
    };
    using ui::RequestInfo;
    using ui::Responder;

    reg("launcher.state", nullptr, [this](const RequestInfo&, const Value&, Responder r) { r.resolve(state_json()); });
    reg("launcher.manage_world", R"({"type":"object","additionalProperties":false,"required":["action"],
        "properties":{"action":{"type":"string","enum":["list","create","configure","start","stop","restart","join","backup","delete"]},
        "id":{"type":"string","maxLength":32},"confirmName":{"type":"string","maxLength":64},"settings":{"type":"object",
        "additionalProperties":false,"properties":{"name":{"type":"string","maxLength":64},"description":{"type":"string","maxLength":240},
        "maxPlayers":{"type":"integer","minimum":1,"maximum":64},"template":{"type":"string","enum":["online","freeroam","private","sandbox","empty"]},
        "network":{"type":"string","enum":["loopback","lan"]},"visibility":{"type":"string","enum":["private"]},
        "port":{"type":"integer","minimum":1024,"maximum":65535},"spawn":{"type":"string","enum":["marina"]},
        "persistent":{"type":"boolean"},"resources":{"type":"array","maxItems":3,"items":{"type":"string","enum":["gameplay.characters","gameplay.lifecycle","sandbox.freeroam"]}},
        "menu":{"type":"object","additionalProperties":false,"properties":{"mode":{"type":"string","enum":["everyone","roles","off"]},
        "roles":{"type":"array","maxItems":32,"items":{"type":"string","minLength":1,"maxLength":32}},
        "features":{"type":"object","additionalProperties":{"type":"object","additionalProperties":false,"required":["rule"],
        "properties":{"rule":{"type":"string","enum":["allow","deny","roles"]},"roles":{"type":"array","maxItems":32,"items":{"type":"string","minLength":1,"maxLength":32}}}}}}}}}}})",
        [this](const RequestInfo&, const Value& p, Responder r) { manage_world(p, r); });

    reg("launcher.refresh", nullptr, [this](const RequestInfo&, const Value&, Responder r) {
        ping_all(true); // every visible server, and the directory
        r.resolve(obj({{"refreshing", true}}));
    });

    reg("launcher.query", R"({"type":"object","required":["id"],"additionalProperties":false,
        "properties":{"id":{"type":"string","minLength":1,"maxLength":40}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            Server* s = find(p.get_string("id"));
            if (!s || !visible(*s)) return void(r.reject("not_found", "no such server"));
            ping(s->id); // the result arrives as launcher.server
            r.resolve(server_json(*s));
        });

    reg("launcher.favourite", R"({"type":"object","required":["id","on"],"additionalProperties":false,
        "properties":{"id":{"type":"string","minLength":1,"maxLength":40},"on":{"type":"boolean"}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string id = p.get_string("id");
            Server* s = find(id);
            if (!s) return void(r.reject("not_found", "no such server"));
            favourites_.erase(std::remove(favourites_.begin(), favourites_.end(), id), favourites_.end());
            if (p.get_bool("on")) favourites_.push_back(id);
            save();
            emit("launcher.server", server_json(*s));
            r.resolve(server_json(*s));
        });

    reg("launcher.add_server", R"({"type":"object","required":["host","port"],"additionalProperties":false,
        "properties":{"name":{"type":"string","maxLength":64},"trusted_pin":{"type":"string","maxLength":52},"host":{"type":"string","minLength":1,"maxLength":253},
                      "port":{"type":"integer","minimum":1,"maximum":65535}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string host = p.get_string("host");
            if (!valid_host(host)) return void(r.reject("invalid_host", "Use a host name or IP address (letters, digits, '.', '-', ':')."));
            const std::string pin = p.get_string("trusted_pin");
            if (!pin.empty() && !valid_pin(pin)) return void(r.reject("invalid_pin", "Enter the server owner's SHA-256 TLS key pin."));
            const int port = static_cast<int>(p.get_int("port"));
            for (auto& existing : servers_) {
                if ((existing.source != "official" && existing.source != "custom") ||
                    _stricmp(host.c_str(), existing.host.c_str()) != 0 || port != existing.port) continue;
                const auto saved = pins_.find(pin_key(existing));
                const auto current = !existing.directory_pin.empty() ? existing.directory_pin :
                    saved != pins_.end() ? saved->second : std::string();
                if (!pin.empty() && !current.empty() && pin != current)
                    return void(r.reject("pin_changed", "This address already has a different trusted key."));
                if (!pin.empty() && current.empty()) pins_[pin_key(existing)] = pin;
                if (existing.source == "custom" && !p.get_string("name").empty())
                    existing.name = trim_name(p.get_string("name"), 64);
                if (std::find(favourites_.begin(), favourites_.end(), existing.id) == favourites_.end())
                    favourites_.push_back(existing.id);
                save();
                r.resolve(server_json(existing));
                return;
            }
            std::size_t custom = 0;
            for (const auto& s : servers_) custom += s.source == "custom";
            if (custom >= 50) return void(r.reject("limit_exceeded", "At most 50 added servers."));
            Server s;
            s.id = "custom-" + std::to_string(next_custom_++);
            s.source = "custom";
            s.host = host;
            s.port = static_cast<int>(p.get_int("port"));
            s.name = trim_name(p.get_string("name"), 64);
            if (s.name.empty()) s.name = host + ":" + std::to_string(s.port);
            s.region = "";
            s.mode = "";
            s.description = "";
            s.version = "unknown";
            servers_.push_back(s);
            if (!pin.empty()) pins_[pin_key(s)] = pin;
            favourites_.push_back(s.id); // added servers start as favourites
            save();
            ping(s.id);
            log("launcher", "added server " + s.name);
            r.resolve(server_json(servers_.back()));
        });

    reg("launcher.remove_server", R"({"type":"object","required":["id"],"additionalProperties":false,
        "properties":{"id":{"type":"string","minLength":1,"maxLength":40}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string id = p.get_string("id");
            Server* s = find(id);
            if (!s || s->source != "custom") return void(r.reject("not_removable", "Only servers you added can be removed."));
            if (conn_.server_id == id && client_ && client_->running())
                return void(r.reject("busy", "Disconnect from this server first."));
            const auto key = pin_key(*s);
            servers_.erase(std::remove_if(servers_.begin(), servers_.end(), [&](const Server& x) { return x.id == id; }),
                           servers_.end());
            if (std::none_of(servers_.begin(),servers_.end(),[&](const Server& other){ return pin_key(other) == key; }))
                pins_.erase(key);
            favourites_.erase(std::remove(favourites_.begin(), favourites_.end(), id), favourites_.end());
            recent_.erase(std::remove(recent_.begin(), recent_.end(), id), recent_.end());
            kept_.forget(id); // its id can name another server later
            if (last_server_ == id) last_server_.clear();
            save();
            r.resolve(obj({{"removed", id}}));
        });

    reg("launcher.connect", R"({"type":"object","required":["id"],"additionalProperties":false,
        "properties":{"id":{"type":"string","minLength":1,"maxLength":40},"mods_preset":{"type":"string","maxLength":24},
        "mods_exclude":{"type":"array","maxItems":100,"items":{"type":"string","maxLength":24}},
        "stream_approval":{"type":"string","maxLength":128},
        "stream_consent":{"enum":["none","required","all"]}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            // Join opens the host and the game folder: only after a fresh answer that they are there.
            with_folders(is_runtime_package() ? find_install(active_install_) : nullptr, false, [this, p, r] {
            std::string code, message;
            // A duplicate click during backoff must not erase retry_server_ or
            // replace the content permissions of the join already in progress.
            if (sixm::launcher::admission::join_busy(client_ != nullptr, conn_.state))
                return void(r.reject("busy", "Disconnect or cancel the current join before starting another."));
            // Server-sent game content the player agreed to for this join (asked in the UI before Join).
            stream_server_id_ = p.get_string("id");
            stream_approval_ = p.get_string("stream_approval");
            stream_session_consent_ = p.find("stream_consent") ? p.get_string("stream_consent") : "none";
            // C017: a preset for this join only (the player chose it when the saved one is not permitted).
            mods_session_preset_ = p.get_string("mods_preset");
            mods_session_exclude_.clear(); // extensions turned off for this join only
            if (const Value* ex = p.find("mods_exclude"); ex && ex->is_array())
                for (const auto& x : ex->as_array())
                    if (x.is_string()) mods_session_exclude_.push_back(x.as_string());
            if (!connect(p.get_string("id"), code, message)) return void(r.reject(code, message));
            r.resolve(connection_json());
            });
        });

    // Character: the launcher's creator. get answers the current look (the newest of the launcher's and the game's);
    // set chooses a person (catalogue id, "" for the story character) for every prepared copy, with Body Fat and Muscle
    // and (0.2.40) the body type, parts and face (look_shape.hpp; left out: the saved ones stay; any of type, parts and
    // face replaces the saved detail; the story character has its own body and face), and the outfit, one of the
    // person's own looks (8 hex digits; "" none; left out: the saved one stays while the person stays), and (0.2.41.7)
    // the pieces worn over it ({slot: item or "off"}) and tattoos (item ids), SixM's look schema v3: each replaces the
    // saved one; left out, the saved one stays while the person stays.
    reg("launcher.look", R"({"type":"object","required":["action"],"additionalProperties":false,"properties":{
        "action":{"enum":["get","set"]},"model":{"type":"string","maxLength":64},
        "fat":{"type":"integer","minimum":-100,"maximum":100},"muscle":{"type":"integer","minimum":-40,"maximum":100},
        "type":{"type":"string","maxLength":16},"parts":{"type":"object"},"face":{"type":"object"},
        "outfit":{"type":"string","maxLength":8},"pieces":{"type":"object"},
        "ink":{"type":"array","maxItems":16,"items":{"type":"string","maxLength":8}}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            if (p.get_string("action") == "set") {
                const std::string m = p.get_string("model");
                if (!valid_look_model(m)) return void(r.reject("invalid", "That isn't one of the creator's people."));
                const auto shape = sixm::launcher::look_shape_of(&p, look_shape_);
                const Value* outfit = p.find("outfit");
                if (outfit && !outfit->as_string().empty() && sixm::launcher::look_outfit_of(outfit).empty())
                    return void(r.reject("invalid", "That isn't one of this person's outfits."));
                look_outfit_ = m.empty() ? std::string()
                               : outfit ? sixm::launcher::look_outfit_of(outfit)
                               : m == look_model_ ? look_outfit_ : std::string();
                const Value* pieces = p.find("pieces");
                const Value* ink = p.find("ink");
                look_pieces_ = m.empty() ? decltype(look_pieces_){}
                               : pieces ? sixm::launcher::look_pieces_of(pieces)
                               : m == look_model_ ? look_pieces_ : decltype(look_pieces_){};
                look_ink_ = m.empty() ? decltype(look_ink_){}
                            : ink ? sixm::launcher::look_ink_of(ink)
                            : m == look_model_ ? look_ink_ : decltype(look_ink_){};
                look_model_ = m;
                look_shape_ = m.empty() ? sixm::launcher::LookShape{} : shape;
                look_serial_ = std::max<std::int64_t>(unix_ms(), look_serial_ + 1);
                if (!save()) return void(r.reject("save_failed", "The launcher could not save your look."));
                look_write_all();
            } else {
                look_sync();
            }
            r.resolve(look_json());
        });

    // SixM Online: start the game without joining a server.
    reg("launcher.play_offline", R"({"type":"object","additionalProperties":false,"properties":{}})",
        [this](const RequestInfo&, const Value&, Responder r) {
            with_folders(is_runtime_package() ? find_install(active_install_) : nullptr, false, [this, r] {
                std::string code, message;
                if (!runtime_play_offline(code, message)) return void(r.reject(code, message));
                r.resolve(connection_json());
            });
        });

    // A011: the player accepts a server's new TLS key after its owner confirmed the change.
    reg("launcher.trust_pin", R"({"type":"object","required":["id"],"additionalProperties":false,
        "properties":{"id":{"type":"string","minLength":1,"maxLength":40}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            Server* s = find(p.get_string("id"));
            if (!s || !visible(*s)) return void(r.reject("not_found", "no such server"));
            const std::string sid = s->id;
            tls_probe(*s, [this, sid, r](std::string pin, std::string error, bool) {
                Server* sv = find(sid);
                if (!sv) return void(r.reject("not_found", "no such server"));
                if (pin.empty()) return void(r.reject("tls_failed", "Could not read the server's key: " + error + "."));
                pins_[pin_key(*sv)] = pin;
                if (pin_changed_ == sid) pin_changed_.clear();
                save();
                log("account", "trusting a new key for " + sv->name + ": " + pin);
                emit("launcher.server", server_json(*sv));
                emit("launcher.connection", connection_json());
                r.resolve(obj({{"pin", pin}}));
            });
        });

    reg("launcher.disconnect", nullptr, [this](const RequestInfo&, const Value&, Responder r) {
        if ((!client_ || !client_->running()) && conn_.state != "launching")
            return void(r.reject("not_connected", "There is no active connection."));
        disconnect("Disconnecting");
        r.resolve(connection_json());
    });

    reg("launcher.local", R"({"type":"object","required":["action"],"additionalProperties":false,
        "properties":{"action":{"enum":["start","stop"]}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            std::string msg;
            if (!settings_.developer_mode && p.get_string("action") == "start")
                return void(r.reject("developer_mode_off", "The local test server is a developer tool. Turn on developer mode in Settings."));
            if (p.get_string("action") == "start") {
                if (!start_local(msg)) return void(r.reject("start_failed", msg));
            } else {
                stop_local();
            }
            r.resolve(local_json());
        });

    // Settings > Storage: where SixM keeps its prepared copies (about 1 GB each). "move" moves every copy to
    // <chosen folder>\SixM Prepared (or back to the default with "reset") on a worker thread; Prepare, Play and saves
    // wait meanwhile (busy_reason "setup"). Only plain folders on fixed drives; a copy with a redirected file or folder
    // in it is never moved, and the old copies stay until the new ones are complete.
    reg("launcher.storage", R"({"type":"object","additionalProperties":false,"required":["action"],"properties":{
        "action":{"enum":["state","move","reset"]},"dir":{"type":"string","maxLength":1024}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const fs::path def = profile_dir_ / L"hosts";
            auto state = [this, def]() {
                const fs::path root = hosts_root();
                ULARGE_INTEGER free{};
                std::error_code ec;
                fs::path probe = root;
                while (!probe.empty() && !fs::exists(probe, ec) && probe != probe.root_path()) probe = probe.parent_path();
                const bool known = !probe.empty() && GetDiskFreeSpaceExW(probe.c_str(), &free, nullptr, nullptr);
                return obj({{"dir", utf8(root.wstring())}, {"default", utf8(def.wstring())}, {"custom", !settings_.hosts_dir.empty()},
                            {"moving", storage_moving_}, {"free_bytes", known ? Value(static_cast<std::int64_t>(free.QuadPart)) : Value()}});
            };
            const std::string action = p.get_string("action");
            if (action == "state") return void(r.resolve(state()));
            if (storage_moving_) return void(r.reject("busy", "SixM is already moving your prepared copies."));
            if (busy_reason() || selftest_game_running_) return void(r.reject("busy", "Close the game and wait for Prepare to finish first."));
            for (const auto& ip : installs_)
                if (find_process_in(hosts_root() / wide(ip.id), L"larp.exe") || find_process_in(hosts_root() / wide(ip.id), L"vodka.exe"))
                    return void(r.reject("busy", "Close the game first."));
            std::error_code ec;
            fs::path target;
            if (action == "reset") {
                target = def;
            } else {
                const fs::path chosen = fs::path(wide(p.get_string("dir"))).lexically_normal();
                if (chosen.empty() || !chosen.is_absolute() || !chosen.has_root_name() || chosen.root_name().native().size() != 2)
                    return void(r.reject("invalid_folder", "Choose a folder on a drive of this PC, for example D:\\Games."));
                if (!fs::is_directory(chosen, ec)) return void(r.reject("invalid_folder", "That folder does not exist."));
                const std::wstring drive = chosen.root_name().wstring() + L"\\";
                if (GetDriveTypeW(drive.c_str()) != DRIVE_FIXED)
                    return void(r.reject("invalid_folder", "Choose a folder on a drive inside this PC (not a USB stick, network or cloud drive)."));
                for (auto c = chosen; ; c = c.parent_path()) {
                    const DWORD a = GetFileAttributesW(c.c_str());
                    if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_REPARSE_POINT))
                        return void(r.reject("invalid_folder", "That folder is a link to another place. Choose a normal folder."));
                    if (c == c.root_path()) break;
                }
                target = chosen / L"SixM Prepared";
            }
            target = target.lexically_normal();
            const fs::path from = hosts_root().lexically_normal();
            auto inside = [](const fs::path& a, const fs::path& b) { // a is b or inside b (case-insensitive)
                const std::wstring x = a.wstring(), y = b.wstring();
                return x.size() >= y.size() && _wcsnicmp(x.c_str(), y.c_str(), y.size()) == 0 &&
                       (x.size() == y.size() || x[y.size()] == L'\\' || y.back() == L'\\');
            };
            if (_wcsicmp(target.c_str(), from.c_str()) == 0) return void(r.resolve(state()));
            if (inside(target, from) || inside(from, target))
                return void(r.reject("invalid_folder", "Choose a folder outside SixM's current folder."));
            for (const auto& ip : installs_)
                for (const auto& d : {fs::path(ip.game_dir), fs::path(ip.host_dir)})
                    if (!d.empty() && !inside(d, from) && (inside(target, d) || inside(d, target)))
                        return void(r.reject("invalid_folder", "Choose a folder outside your game and host folders."));
            try {
                const auto conflict = sixm::launcher::storage::blocker(target);
                if (!conflict.empty())
                    return void(r.reject("invalid_folder", "The destination contains '" + utf8(conflict.wstring()) + "'. Choose another folder."));
            } catch (const std::exception& e) {
                return void(r.reject("invalid_folder", e.what()));
            }
            // What moves: the whole folder of copies. Nothing redirected inside it, and enough room on the new drive.
            std::uintmax_t bytes = 0;
            if (fs::exists(from, ec)) {
                for (auto it = fs::recursive_directory_iterator(from, fs::directory_options::none, ec);
                     !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
                    const DWORD a = GetFileAttributesW(it->path().c_str());
                    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT))
                        return void(r.reject("redirected", "A prepared copy has a redirected file or folder in it, so SixM leaves it where it is."));
                    if (it->is_regular_file(ec)) bytes += it->file_size(ec);
                }
                if (ec) return void(r.reject("read_failed", "Could not read SixM's prepared copies: " + ec.message() + "."));
            }
            const bool same_volume = _wcsicmp(target.root_name().c_str(), from.root_name().c_str()) == 0;
            if (!same_volume) {
                ULARGE_INTEGER free{};
                const std::wstring drive = target.root_name().wstring() + L"\\";
                if (GetDiskFreeSpaceExW(drive.c_str(), &free, nullptr, nullptr) && free.QuadPart < bytes + (512ull << 20))
                    return void(r.reject("no_space", "That drive needs " + std::to_string((bytes >> 20) + 512) + " MB free."));
            }
            storage_moving_ = true;
            log("launcher", "moving prepared copies from " + utf8(from.wstring()) + " to " + utf8(target.wstring()) + " (" + std::to_string(bytes >> 20) + " MB)");
            emit("launcher.storage", state());
            auto alive = alive_;
            const bool reset = action == "reset";
            std::thread([this, alive, from, target, same_volume, reset, state]() {
                std::string error, leftover;
                try {
                    std::string nonce;
                    if (!random_b64url(16, nonce)) throw std::runtime_error("Could not create a temporary folder name.");
                    if (!sixm::launcher::storage::move(from, target, same_volume, wide(nonce))) leftover = utf8(from.wstring());
                } catch (const std::exception& e) {
                    error = std::string("Moving failed: ") + e.what();
                }
                ui_post(alive, "the storage move", [this, from, target, reset, error, leftover, state]() {
                    storage_moving_ = false;
                    if (error.empty()) {
                        settings_.hosts_dir = reset ? std::wstring() : target.wstring();
                        for (auto& ip : installs_) {
                            const fs::path old_root = from / wide(ip.id), new_root = target / wide(ip.id);
                            const std::wstring hd = fs::path(ip.host_dir).lexically_normal().wstring(), o = old_root.wstring();
                            if (hd.size() >= o.size() && _wcsnicmp(hd.c_str(), o.c_str(), o.size()) == 0 && (hd.size() == o.size() || hd[o.size()] == L'\\'))
                                ip.host_dir = new_root.wstring() + hd.substr(o.size());
                            // Prepare recognises its own copy by this file naming the copy's folder.
                            const fs::path owner = new_root / L"sixm-preparation-owner.txt";
                            std::error_code ec;
                            if (fs::is_regular_file(owner, ec) && fs::file_size(owner, ec) < 4096) {
                                std::ofstream f(owner, std::ios::binary | std::ios::trunc);
                                const std::string text = utf8(new_root.wstring());
                                f.write(text.data(), static_cast<std::streamsize>(text.size()));
                            }
                        }
                        save();
                        log("launcher", "prepared copies moved to " + utf8(target.wstring()) +
                                            (leftover.empty() ? std::string() : "; the old folder " + leftover + " could not be removed"));
                    } else {
                        log("launcher", "moving prepared copies failed: " + error);
                    }
                    Value s = state();
                    s.set("error", error.empty() ? Value() : Value(error));
                    emit("launcher.storage", s);
                    emit("launcher.installation", install_state_json());
                });
            }).detach();
            r.resolve(state());
        });

    reg("launcher.settings", R"({"type":"object","additionalProperties":false,"properties":{
        "sixm_root":{"type":"string","maxLength":1024},"adapter":{"enum":["marker","limited"]},
        "session_minutes":{"type":"integer","minimum":1,"maximum":60},
        "local_port":{"type":"integer","minimum":1,"maximum":65535},"local_hz":{"type":"integer","minimum":10,"maximum":120},
        "auto_start_local":{"type":"boolean"},"refresh_seconds":{"type":"integer","minimum":0,"maximum":600},
        "developer_mode":{"type":"boolean"},"show_dev_listings":{"type":"boolean"},"reduce_motion":{"type":"boolean"},
        "directory_url":{"type":"string","maxLength":512},"login":{"type":"string","maxLength":128},
        "directory_token":{"type":"string","maxLength":256},"account_url":{"type":"string","maxLength":512},
        "play_reports":{"type":"boolean"},"start_with_windows":{"type":"boolean"},"discord_presence":{"type":"boolean"},
        "map_tab":{"type":"boolean"},"creator_tip":{"type":"boolean"},"language":{"type":"string","maxLength":8},
        "stream_never":{"type":"boolean"},"save_notice_seen":{"type":"boolean"}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            if (const Value* v = p.find("stream_never"); v && v->as_bool() != kept_.stream_never) {
                kept_.stream_never = v->as_bool();
                if (!save()) { // a promise that ends with this window is none: say so
                    kept_.stream_never = !kept_.stream_never;
                    return void(r.reject("save_failed", "SixM could not save this choice. Check that its folder is not full or read-only."));
                }
            }
            if (const Value* v = p.find("save_notice_seen")) kept_.save_notice_seen = v->as_bool();
            if (const Value* v = p.find("sixm_root")) {
                const std::wstring root = wide(v->as_string());
                std::error_code ec;
                if (!root.empty() && !fs::exists(sixm_program(root, L"client", L"sixm-client.exe"), ec))
                    return void(r.reject("invalid_folder", "That folder has no client\\sixm-client.exe. Choose SixM's install folder (for example SixM\\out)."));
                settings_.sixm_root = root;
            }
            if (const Value* v = p.find("adapter")) settings_.adapter = v->as_string();
            if (const Value* v = p.find("session_minutes")) settings_.session_minutes = static_cast<int>(v->as_int());
            if (const Value* v = p.find("local_port")) settings_.local_port = static_cast<int>(v->as_int());
            if (const Value* v = p.find("local_hz")) settings_.local_hz = static_cast<int>(v->as_int());
            if (const Value* v = p.find("auto_start_local")) settings_.auto_start_local = v->as_bool();
            if (const Value* v = p.find("refresh_seconds")) settings_.refresh_seconds = static_cast<int>(v->as_int());
            if (const Value* v = p.find("directory_url")) {
                std::string url = v->as_string();
                while (!url.empty() && url.back() == '/') url.pop_back();
                if (!url.empty() && !valid_directory_url(url))
                    return void(r.reject("invalid_url", "Use an http:// or https:// address, for example http://127.0.0.1:30200."));
                if (url != settings_.directory_url) {
                    settings_.directory_url = url;
                    last_directory_ = {}; // read the new directory on the next tick
                    servers_.erase(std::remove_if(servers_.begin(), servers_.end(),
                                                  [](const Server& x) { return x.source == "directory"; }),
                                   servers_.end());
                    dir_ = Directory{};
                }
            }
            if (const Value* v = p.find("account_url")) {
                std::string url = v->as_string();
                if (is_runtime_package() && !development_profile_.empty() && !url.empty() && !loopback_url(url))
                    return void(r.reject("invalid_url", "A local development profile can use only a loopback account service."));
                while (!url.empty() && url.back() == '/') url.pop_back();
                if (!url.empty() && (!valid_directory_url(url) || (url.rfind("https://", 0) != 0 && !loopback_url(url))))
                    return void(r.reject("invalid_url", "Use HTTPS for the account service or a loopback development address."));
                if (!url.empty() && url != account_issuer &&
                    !(loopback_url(url) && (!development_profile_.empty() || (SIXM_STAGING_ACCOUNTS && !is_runtime_package()))))
                    return void(r.reject("invalid_url", "This build uses its configured account issuer."));
                const std::string before = account_base();
                settings_.account_url = url;
                if (account_base() != before) { // a session belongs to one account service
                    browser_stop();
                    account_store_token("");
                    account_ = Account{};
                }
            }
            if (const Value* v = p.find("directory_token")) {
                const std::string token = v->as_string();
                if (!token.empty() && !valid_token(token))
                    return void(r.reject("invalid_token", "A directory token is 16-256 visible characters without spaces."));
                if (token != settings_.directory_token) last_directory_ = {};
                settings_.directory_token = token;
            }
            if (const Value* v = p.find("login")) {
                const std::string login = v->as_string();
                if (!login.empty() && !valid_login(login))
                    return void(r.reject("invalid_login", "Use letters, digits and . _ - @ : only (for example synthetic:alex)."));
                settings_.login = login;
            }
            if (const Value* v = p.find("show_dev_listings")) settings_.show_dev_listings = v->as_bool();
            if (const Value* v = p.find("reduce_motion")) settings_.reduce_motion = v->as_bool();
            if (const Value* v = p.find("start_with_windows")) {
                settings_.start_with_windows = v->as_bool();
                apply_startup();
            }
            if (const Value* v = p.find("creator_tip")) settings_.creator_tip = v->as_bool();
            if (const Value* v = p.find("language")) settings_.language = v->as_string();
            if (const Value* v = p.find("discord_presence")) {
                settings_.discord_presence = v->as_bool();
                apply_presence();
            }
            if (const Value* v = p.find("map_tab")) {
                settings_.map_tab = v->as_bool();
                apply_map_tab();
            }
            if (const Value* v = p.find("play_reports")) {
                settings_.play_reports = v->as_bool();
                if (!settings_.play_reports) { // off: nothing more is recorded, and nothing waiting is sent
                    play_.active = false;
                    std::error_code ec;
                    fs::remove(play_outbox(), ec);
                }
            }
            if (const Value* v = p.find("developer_mode")) {
                const bool on = v->as_bool();
                if (!on && settings_.developer_mode) {
                    // Leaving developer mode: the test server stops; a session on it ends.
                    if (conn_.server_id == "local" && client_ && client_->running()) disconnect("Developer mode turned off");
                    stop_local();
                }
                if (on != settings_.developer_mode && settings_.directory_url.empty()) {
                    last_directory_ = {};
                    servers_.erase(std::remove_if(servers_.begin(), servers_.end(),
                                                  [](const Server& x) { return x.source == "directory"; }),
                                   servers_.end());
                    dir_ = Directory{};
                }
                const auto old_account_base = account_base();
                settings_.developer_mode = on;
                if (old_account_base != account_base()) {
                    browser_stop();
                    account_store_token("");
                    account_ = Account{};
                }
            }
            if (Server* s = find("local"); s && !local_.running) s->port = settings_.local_port;
            save();
            r.resolve(state_json());
        });

    // The answer to a server's content question, kept for the next join (kept_choices.hpp).
    reg("launcher.stream_answer", R"({"type":"object","required":["id","approval","answer"],"additionalProperties":false,
        "properties":{"id":{"type":"string","minLength":1,"maxLength":40},"approval":{"type":"string","maxLength":128},
        "answer":{"enum":["none","required","all"]}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string id = p.get_string("id");
            if (!find(id)) return void(r.reject("unknown_server", "That server is not in the list any more."));
            if (!kept_.remember(id, p.get_string("approval"), p.get_string("answer")))
                return void(r.reject("invalid_answer", "SixM cannot keep this answer."));
            if (!save()) return void(r.reject("save_failed", "SixM could not save this answer. It counts for this join only."));
            r.resolve(sixm::launcher::KeptChoices::answer_json(kept_.answer_for(id)));
        });

    reg("launcher.detect_sixm", nullptr, [this](const RequestInfo&, const Value&, Responder r) {
        r.resolve(obj({{"path", utf8(detect_sixm_root(exe_dir_))}}));
    });

    reg("launcher.pick_folder", R"({"type":"object","additionalProperties":false,"properties":{"purpose":{"enum":["sixm","host","game","archive","mod_file","mod_folder","storage"]}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
        const std::string purpose = p.is_object() ? p.get_string("purpose", "sixm") : std::string("sixm");
        // The launcher's own trusted page asks for the native folder picker.
        std::string picked;
        IFileOpenDialog* dlg = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
            DWORD opts = 0;
            dlg->GetOptions(&opts);
            const bool file = purpose == "archive" || purpose == "mod_file";
            dlg->SetOptions(opts | (file ? FOS_FILEMUSTEXIST : FOS_PICKFOLDERS) | FOS_FORCEFILESYSTEM);
            if (purpose == "archive") {
                const COMDLG_FILTERSPEC filter{L"Larp release archive", L"*.zip"};
                dlg->SetFileTypes(1, &filter);
            } else if (purpose == "mod_file") { // C017: packages SixM can inspect; nothing chosen here is run
                const COMDLG_FILTERSPEC filters[] = {{L"Mod packages and plugins", L"*.sixmod;*.zip;*.asi;*.dll;*.ini;*.json;*.toml"},
                                                     {L"All files", L"*.*"}};
                dlg->SetFileTypes(2, filters);
            }
            dlg->SetTitle(purpose == "archive" ? L"Choose your Larp 1.3.0 full release ZIP"
                          : purpose == "mod_file" ? L"Choose a mod package to import (it is copied and inspected, never run)"
                          : purpose == "mod_folder" ? L"Choose a mod folder to import (it is copied and inspected, never run)"
                          : purpose == "host"   ? L"Choose the compatibility host folder"
                          : purpose == "game" ? L"Choose the game installation folder"
                          : purpose == "storage" ? L"Choose where SixM keeps its prepared copies (a \"SixM Prepared\" folder is made inside)"
                                              : L"Choose the SixM folder (it contains client\\sixm-client.exe)");
            if (SUCCEEDED(dlg->Show(window_))) {
                IShellItem* item = nullptr;
                if (SUCCEEDED(dlg->GetResult(&item))) {
                    PWSTR path = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) picked = utf8(path);
                    CoTaskMemFree(path);
                    item->Release();
                }
            }
            dlg->Release();
        }
        r.resolve(obj({{"path", picked}}));
    });

    reg("launcher.diagnostics", nullptr, [this](const RequestInfo&, const Value&, Responder r) {
        Value lines = Value::array();
        for (const auto& l : log_) lines.push(obj({{"at", l.at}, {"source", l.source}, {"text", l.text}}));
        std::error_code ec;
        // Shown in Diagnostics: paths as the support bundle writes them, without the Windows user name.
        auto file = [&](const fs::path& p) {
            const bool exists = fs::exists(p, ec);
            return obj({{"path", sixm::launcher::hide_user_name(utf8(p.wstring()))},
                        {"exists", exists},
                        {"bytes", exists ? Value(static_cast<std::int64_t>(fs::file_size(p, ec))) : Value()}});
        };
        const auto caps = host_.capabilities();
        r.resolve(obj({{"launcher_version", launcher_version},
                       {"engine", caps.engine},
                       {"engine_version", caps.engine_version},
                       {"profile", sixm::launcher::hide_user_name(utf8(profile_dir_.wstring()))},
                       {"client", file(client_exe())},
                       {"server", file(server_exe())},
                       {"connection", connection_json()},
                       {"local", local_json()},
                       {"client_options", obj({{"host", client_options_.host}, {"adapter", client_options_.adapter},
                                               {"interactive", client_options_.interactive},
                                               {"query", client_options_.query}, {"login", client_options_.login}})},
                       {"directory", obj({{"state", dir_.state}, {"url", dir_.url}, {"message", dir_.message},
                                          {"count", dir_.count}, {"fetched_at", dir_.fetched_at}})},
                       {"client_pid", client_ && client_->running() ? Value(static_cast<std::int64_t>(client_->pid())) : Value()},
                       {"server_pid", server_ && server_->running() ? Value(static_cast<std::int64_t>(server_->pid())) : Value()},
                       {"log", lines}}));
    });

    reg("launcher.copy_text", R"({"type":"object","required":["text"],"additionalProperties":false,
        "properties":{"text":{"type":"string","maxLength":200000}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::wstring text = wide(p.get_string("text"));
            bool ok = false;
            if (OpenClipboard(window_)) {
                EmptyClipboard();
                if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t))) {
                    std::memcpy(GlobalLock(g), text.c_str(), (text.size() + 1) * sizeof(wchar_t));
                    GlobalUnlock(g);
                    ok = SetClipboardData(CF_UNICODETEXT, g) != nullptr;
                    if (!ok) GlobalFree(g);
                }
                CloseClipboard();
            }
            r.resolve(obj({{"copied", ok}}));
        });

    reg("launcher.support", R"({"type":"object","required":["action"],"additionalProperties":false,
        "properties":{"action":{"enum":["state","bundle","open_logs"]}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string action = p.get_string("action");
            const auto* install = find_install(active_install_);
            std::error_code ec;
            const auto present = [](const FolderFacts& f) { const auto s = f.report.get_string("state"); return s == "found" || s == "not_recognised"; };
            if (action == "open_logs") {
                fs::path dir = install && present(host_facts(*install)) ? fs::path(install->host_dir).parent_path() / L"diagnostics" : profile_dir_;
                if (!fs::is_directory(dir, ec)) dir = profile_dir_;
                if (dir.empty() || !fs::is_directory(dir, ec)) return void(r.reject("not_found", "No logs yet."));
                ShellExecuteW(window_, L"explore", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                return void(r.resolve(obj({{"opened", true}})));
            }
            if (action == "bundle") {
                fs::path folder; int redactions = 0; std::string message;
                if (!diag_bundle(folder, redactions, message)) return void(r.reject("bundle_failed", message));
                ShellExecuteW(window_, L"explore", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);  // review before sharing
                return void(r.resolve(obj({{"folder", utf8(folder.wstring())}, {"redactions", redactions}})));
            }
            Value errors = Value::array();
            for (const auto& e : diag_errors_) errors.push(obj({{"at", e.at}, {"code", e.code}, {"message", e.message}}));
            r.resolve(obj({{"launcher", std::string(launcher_version)}, {"runtime_trusted", runtime_trusted_},
                {"install", install ? install->name : std::string()}, {"host", install ? install->host : std::string()},
                {"host_present", install && present(host_facts(*install))},
                {"game_present", install && present(game_facts(*install))},
                {"connection", conn_.state}, {"errors", errors}}));
        });
    reg("launcher.open_folder", R"({"type":"object","required":["which"],"additionalProperties":false,
        "properties":{"which":{"enum":["sixm","profile"]}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const fs::path dir = p.get_string("which") == "profile" ? profile_dir_ : fs::path(settings_.sixm_root);
            std::error_code ec;
            if (dir.empty() || !fs::is_directory(dir, ec)) return void(r.reject("not_found", "That folder does not exist."));
            ShellExecuteW(window_, L"explore", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL); // a folder, never a program
            r.resolve(obj({{"opened", true}}));
        });
    // The launcher's public repository (service.json source_repository; About: Star on GitHub). A fixed address: the page cannot pass one.
    // "Learn more" links: a fixed list of SixM's own pages, never an address from the page.
    reg("launcher.open_docs", R"({"type":"object","required":["topic"],"additionalProperties":false,"properties":{
        "topic":{"enum":["getting-started","accounts","hosting","privacy","support"]}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string topic = p.get_string("topic");
            const char* url = topic == "getting-started" ? SERVICE_WEBSITE "/docs/getting-started"
                            : topic == "accounts"        ? SERVICE_WEBSITE "/docs/accounts"
                            : topic == "hosting"         ? SERVICE_WEBSITE "/docs/dedicated-server"
                            : topic == "privacy"         ? SERVICE_WEBSITE "/legal"
                                                         : SERVICE_WEBSITE "/support";
            if constexpr (sizeof SERVICE_WEBSITE == 1) return void(r.reject("no_website", "This launcher has no website."));
            if (!open_url(url)) return void(r.reject("browser_failed", "Windows could not open your browser."));
            r.resolve(obj({{"opened", true}}));
        });
    // When an update cannot arrive by itself (update_notice.hpp update_trouble): the page with the installer.
    reg("launcher.open_download", R"({"type":"object","additionalProperties":false,"properties":{}})",
        [this](const RequestInfo&, const Value&, Responder r) {
            if constexpr (sizeof SERVICE_WEBSITE == 1) return void(r.reject("no_website", "This launcher has no website."));
            if (!open_url(sixm::launcher::download_page)) return void(r.reject("browser_failed", "Windows could not open your browser."));
            r.resolve(obj({{"opened", true}}));
        });
    reg("launcher.open_github", R"({"type":"object","additionalProperties":false,"properties":{}})",
        [this](const RequestInfo&, const Value&, Responder r) {
            if constexpr (sizeof SERVICE_SOURCE_REPOSITORY == 1) return void(r.reject("no_website", "This launcher has no website."));
            if (!open_url(SERVICE_SOURCE_REPOSITORY)) return void(r.reject("browser_failed", "Windows could not open your browser."));
            r.resolve(obj({{"opened", true}}));
        });
    // ---- B006: game installation profiles ------------------------------------------------------
    reg("launcher.install", R"({"type":"object","required":["action"],"additionalProperties":false,"properties":{
        "action":{"enum":["state","create","update","delete","activate","detect","identify","check_source","prepare","content_repair","content_remove","content_rollback","duplicate","validate","open_release"]},"archive":{"type":"string","maxLength":2048},
        "all_hosts":{"type":"boolean"},"deep":{"type":"boolean"},
        "release":{"type":"string","maxLength":40},
        "graphics_preset":{"type":"string","maxLength":24},
        "id":{"type":"string","maxLength":24},"name":{"type":"string","maxLength":40},
        "host":{"enum":["whiplash","larp","vodka","darnier","foxhound","custom","vodka-rdna","vodka-continued","other-port","pengvin","larp-more-better","larp-more-better-native","whiskey","dukkan","tequila","clancy","thanos-larp","revive","minixs","bandaid","larp-amd","larp-amd-rdna1","smoothlarp","linux-only"]},"custom_name":{"type":"string","maxLength":40},
        "host_dir":{"type":"string","maxLength":1024},"game_dir":{"type":"string","maxLength":1024}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string action = p.get_string("action");
            if (action == "create") {
                if (installs_.size() >= 32) return void(r.reject("limit_exceeded", "At most 32 profiles."));
                InstallProfile n;
                if (is_runtime_package()) n.host = "larp";
                n.id = "install-" + std::to_string(next_install_++);
                n.created = unix_ms();
                n.name = trim_name(p.get_string("name"), 40);
                if (n.name.empty()) n.name = "Installation " + std::to_string(installs_.size() + 1);
                if (p.find("host")) n.host = p.get_string("host");
                // "VODKA RDNA (AMD Radeon)" is a choice of its own for the player, prepared as host "vodka".
                n.rdna = n.host == "vodka-rdna";
                n.lmb = n.host == "larp-more-better";
                n.other = sixm::launcher::hosts::other_port(n.host);
                n.host = family_of(n.host);
                installs_.push_back(n);
                active_install_ = n.id;
                save();
            } else if (action == "prepare" || action == "content_repair" || action == "content_rollback" || action == "content_remove") {
#ifdef SIXM_CONTROLLER_SHA256
                const auto* chosen = find_install(p.get_string("id"));
                if (!chosen) return void(r.reject("not_found", "Select an installation first."));
                return with_folders(chosen, action == "prepare", [this, p, r, action] {
                    auto* install = find_install(p.get_string("id"));
                    if (!install) return void(r.reject("not_found", "Select an installation first."));
                    std::string error;
                    if (!prepare_install(*install, p.get_string("archive"), action, error)) return void(r.reject("setup_failed", error));
                    r.resolve(install_state_json());
                });
#else
                return void(r.reject("unsupported", "Use the packaged freeroam launcher for installation setup."));
#endif
            } else if (action == "duplicate") {
                // B011: a new installation with the same host, folders and graphics. A SixM-prepared host
                // belongs to its own installation, so the copy points at the original host folder that
                // was prepared and needs its own preparation. Nothing is copied on disk.
                const InstallProfile* src = find_install(p.get_string("id"));
                if (!src) return void(r.reject("not_found", "No such installation."));
                if (installs_.size() >= 32) return void(r.reject("limit_exceeded", "At most 32 installations."));
                InstallProfile n = *src;
                n.gpu_exe.clear(); // the original's program stays the original's (the card choice itself is kept)
                n.id = "install-" + std::to_string(next_install_++);
                n.name = trim_name(src->name + " copy", 40);
                n.created = unix_ms();
                n.last_launch = 0;
                n.graphics_pending = true;
                if (larp_family(src->host) && owns_prepared_install(*src, src->host_dir)) {
                    const auto marker = read_small(hosts_root() / wide(src->id) / L"sixm-host-profile.json");
                    const auto doc = ui::json::parse(marker.rfind("\xEF\xBB\xBF", 0) == 0 ? marker.substr(3) : marker);
                    n.host_dir = doc && doc->is_object() ? wide(doc->get_string("save_host")) : std::wstring();
                }
                installs_.push_back(n);
                active_install_ = n.id;
                save();
            } else if (action == "validate") {
                const InstallProfile* ip = find_install(p.get_string("id"));
                if (!ip) return void(r.reject("not_found", "No such installation."));
                return with_folders(ip, false, [this, r, id = ip->id] {
                    const InstallProfile* checked = find_install(id);
                    if (!checked) return void(r.reject("not_found", "No such installation."));
                    r.resolve(obj({{"state", install_state_json()}, {"validation", validate_install(*checked)}}));
                });
            } else if (action == "update") {
                const InstallProfile* ip = find_install(p.get_string("id"));
                if (!ip) return void(r.reject("not_found", "No such profile."));
                // A folder is looked at first: one that is not there is not taken. One that does not answer at once is
                // taken and shown as "Checking...".
                std::map<std::string, std::uint64_t> choices;
                std::vector<std::string> slots;
                for (const std::string key : {"host_dir", "game_dir"}) {
                    const Value* v = p.find(key);
                    if (!v) continue;
                    choices[key] = folder_choice_[ip->id + " " + key] = ++folder_choice_last_;
                    if (v->as_string().empty()) continue;
                    const std::string host = p.get_string("host", ip->host), slot = ip->id + " new " + key;
                    folder_checks_.forget(slot);
                    folder_facts(slot, key == "game_dir" ? "game" : family_of(host), wide(v->as_string()));
                    slots.push_back(slot);
                }
                return after_folders(std::move(slots), false, folder_reply_, [this, p, r, choices] { install_update(p, r, choices); });
            } else if (action == "delete" || action == "activate") {
                if (setup_child_ && setup_id_ == p.get_string("id") && action != "activate")
                    return void(r.reject("setup_busy", "Wait for installation setup to finish before changing this profile."));
                InstallProfile* ip = find_install(p.get_string("id"));
                if (!ip) return void(r.reject("not_found", "No such profile."));
                if (action == "delete") {
                    const std::string id = ip->id;
                    folders_forget(id);
                    // 0.2.41: the GPU preference SixM set for this installation's copy goes with it.
                    if (!ip->gpu_exe.empty()) {
                        std::wstring last = ip->gpu_exe;
                        std::string why;
                        if (!gpu::apply(gpu_prefs(), last, 0, last, why)) log("graphics", "graphics card preference not removed: " + why);
                    }
                    installs_.erase(std::remove_if(installs_.begin(), installs_.end(), [&](const InstallProfile& x) { return x.id == id; }),
                                    installs_.end());
                    if (active_install_ == id) active_install_ = installs_.empty() ? std::string() : installs_.front().id;
                } else if (action == "activate") {
                    active_install_ = ip->id;
                }
                save();
            } else if (action == "open_release") {
                // What to install instead of a port SixM cannot run: only the release pages in the host catalogue.
                const std::string url = sixm::launcher::hosts::release_page(p.get_string("release"));
                if (url.empty()) return void(r.reject("not_found", "No such release."));
                if (!open_url(url)) return void(r.reject("browser_failed", "Windows could not open your browser."));
                return void(r.resolve(obj({{"opened", true}, {"url", url}})));
            } else if (action == "identify") {
                // Which port is in a folder the player picked (names and small files; build IDs read, never run).
                const std::wstring dir = wide(p.get_string("host_dir"));
                if (dir.empty()) return void(r.reject("invalid_folder", "That folder does not exist."));
                auto alive = alive_;
                std::thread([this, alive, r, dir] {
                    std::optional<Value> port;
                    try {
                        if (std::error_code ec; fs::is_directory(dir, ec)) port = port_json(dir, true);
                    } catch (...) {
                        port = Value();
                    }
                    if (!alive->load()) return;
                    ui_post(alive, "the folder check", [r, port = std::move(port)] {
                        if (!port) return void(r.reject("invalid_folder", "That folder does not exist."));
                        r.resolve(obj({{"found", !port->is_null()}, {"port", *port},
                            {"message", port->is_null() ? "No known GTA VI port was found in this folder." : ""}}));
                    });
                }).detach();
                return;
            } else if (action == "check_source") {
                // Inspect only the active copy's original folder. Detect must never
                // silently swap a prepared profile for a different installation.
                const auto* install = find_install(p.get_string("id"));
                if (!install || active_install_ != install->id || !development_profile_.empty() ||
                    install->host != "vodka" || !owns_prepared_install(*install, install->host_dir))
                    return void(r.reject("invalid_profile", "Select a prepared VODKA installation."));
                return with_folders(install, true, [this, r, id = install->id] {
                    const auto* prepared = find_install(id);
                    if (!prepared) return void(r.reject("invalid_profile", "Select a prepared VODKA installation."));
                    const auto source = install_source(*prepared);
                    const FolderFacts& folder = folder_facts(id + " source", prepared->host, source);
                    const bool local = source.size() >= 3 && source[1] == L':' && fs::path(source).is_absolute();
                    const std::string version = local && folder.vodka_exe ? folder.report.get_string("version") : std::string();
                    r.resolve(obj({{"version",version},{"reviewed",vodka_release(version) &&
                        !rdna_folder_mismatch("vodka",prepared->rdna,folder,version) &&
                        rdna_by_marks("vodka",prepared->rdna,folder.rdna_marks,version) == prepared->rdna}}));
                });
            } else if (action == "detect") {
                // Folders named after the host in the usual places (two levels deep, read-only).
                const std::string host = p.get_string("host", "whiplash");
                folder_hints_.forget_all();
                if (host == "custom") return void(r.resolve(obj({{"candidates", Value::array()}})));
                std::vector<fs::path> roots;
                for (const KNOWNFOLDERID* id : {&FOLDERID_Downloads, &FOLDERID_Desktop, &FOLDERID_Documents, &FOLDERID_ProgramFiles}) {
                    PWSTR path = nullptr;
                    if (SUCCEEDED(SHGetKnownFolderPath(*id, 0, nullptr, &path)) && path) roots.emplace_back(path);
                    CoTaskMemFree(path);
                }
                for (const wchar_t* extra : {L"C:\\Games", L"D:\\Games"}) roots.emplace_back(extra);
                std::error_code ec;
                if (host == "larp" || host == "vodka" || host == "vodka-rdna" || host == sixm::launcher::hosts::kOtherPort) {
                    const auto* profile = find_install(p.get_string("id"));
                    if (profile) {
                        const fs::path source(install_source(*profile));
                        if (!source.empty()) {
                            roots.insert(roots.begin(),source.parent_path());
                            roots.insert(roots.begin(),source);
                        }
                        if (!profile->game_dir.empty()) roots.push_back(fs::path(profile->game_dir).parent_path());
                    }
                    const auto excluded=hosts_root();
                    const auto vendor=hw_detected_ && hw_.known ? hw_.gpu_vendor : std::string();
                    const bool all=p.get_bool("all_hosts"), deep=p.get_bool("deep");
                    auto alive=alive_;
                    run_task([this,alive,r,roots,excluded,host,all,deep,vendor] {
                        try {
                            auto found=sixm::launcher::closing::wait([=] { return find_installations(roots,excluded,host,all,deep,vendor); }, std::chrono::milliseconds(0));
                            if (!found) return; // SixM closed meanwhile
                            ui_post(alive,"installation discovery",[alive,r,result=std::move(*found)] {
                                if (alive->load()) r.resolve(result);
                            });
                        } catch (...) {
                            ui_post(alive,"installation discovery",[alive,r] {
                                if (alive->load()) r.reject("detect_failed","Could not finish detection. Use Browse to choose the folder.");
                            });
                        }
                    });
                    return;
                }
                auto alive = alive_;
                run_task([this, alive, r, roots, host] {
                    Value found = Value::array();
                    try {
                        found = find_named(roots, host);
                    } catch (...) {
                        // nothing found: the page says to use Browse
                    }
                    ui_post(alive, "installation discovery", [r, found = std::move(found)] { r.resolve(obj({{"candidates", found}})); });
                });
                return;
            }
            if (action == "state") // the page is opened or reloaded: look again, the player may have changed the folders
                for (const auto& install : installs_) folders_again(install);
            reply_install_state(r);
        });
    // ---- B005: SixM account ---------------------------------------------------------------------
    // The password passes through here once, straight to the account service, and is never
    // stored or logged; only the resulting session token is kept (DPAPI-encrypted).
    reg("launcher.account", R"({"type":"object","required":["action"],"additionalProperties":false,"properties":{
        "action":{"enum":["status","refresh","sign_up","sign_in","sign_out","resend","forgot","rename","browser_sign_in","browser_cancel","open_web","check_browser","switch","add","forget"]},
        "id":{"type":"string","maxLength":64},
        "page":{"enum":["account","register","sign_in"]},"since":{"type":"integer","minimum":0},
        "email":{"type":"string","maxLength":254},"password":{"type":"string","maxLength":128},
        "name":{"type":"string","maxLength":24}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string action = p.get_string("action");
            if (action == "status") return void(r.resolve(account_json()));
            const std::string base = account_base();
            if (base.empty())
                return void(r.reject("no_account_service", "SixM accounts are not set up in this launcher yet."));
            if (action == "check_browser") {
                account_discover([this, r](std::string error) {
                    if (error == accounts_closed) return void(r.reject("accounts_closed", accounts_closed));
                    if (!error.empty()) return void(r.reject("discovery_failed", error));
                    r.resolve(obj({{"website", account_web_.launcher_sign_in}, {"register", account_web_.register_}, {"issuer", account_base()}}));
                });
                return;
            }
            if (action == "refresh") { // answers once the service has (or the check failed)
                // "since": the page's focus re-check skips the request if the profile is fresh.
                if (const Value* since = p.find("since"); since && account_.state == "signed_in" &&
                    Clock::now() - account_checked_ < std::chrono::seconds(since->as_int()))
                    return void(r.resolve(account_json()));
                account_refresh([this, r] { r.resolve(account_json()); });
                return;
            }
            // B008: sign in through the website in the player's browser; the result arrives as launcher.account.
            if (action == "browser_sign_in") {
                account_discover([this, r](std::string error) {
                    if (error == accounts_closed) return void(r.reject("accounts_closed", accounts_closed));
                    if (!error.empty()) return void(r.reject("no_website", "Browser sign-in is not available: " + error + "."));
                    std::string code, message;
                    if (!browser_start(code, message)) return void(r.reject(code, message));
                    r.resolve(account_json());
                });
                return;
            }
            if (action == "browser_cancel") {
                browser_stop();
                log("account", "browser sign-in cancelled");
                return void(r.resolve(account_json()));
            }
            if (action == "open_web") { // the website's own pages only, from the discovery document
                const std::string page = p.get_string("page");
                account_discover([this, r, page](std::string error) {
                    if (error == accounts_closed) return void(r.reject("accounts_closed", accounts_closed));
                    if (!error.empty()) return void(r.reject("no_website", "The SixM website is not available: " + error + "."));
                    const std::string url = page == "register" ? account_web_.register_ : page == "sign_in" ? account_web_.sign_in : account_web_.account;
                    if (url.empty() || !open_url(url)) return void(r.reject("browser_failed", "Windows could not open your browser."));
                    r.resolve(obj({{"opened", url}}));
                });
                return;
            }
            if (!loopback_url(base) && (action == "sign_up" || action == "sign_in" || action == "resend" || action == "forgot"))
                return void(r.reject("browser_required", "Open the SixM website to manage your account."));
            const std::string email = p.get_string("email"), password = p.get_string("password"), name = p.get_string("name");
            auto fail = [r, base](int status, const Value& body, const std::string& error) {
                if (production_accounts(base) && status >= 500)
                    return void(r.reject("accounts_closed", accounts_closed));
                const auto [code, message] = account_error(status, body, error);
                r.reject(code, message);
            };
            if (action == "sign_up") {
                if (email.find('@') == std::string::npos) return void(r.reject("invalid_email", "That doesn't look like an email address."));
                account_call("POST", "/api/auth/sign-up/email",
                             obj({{"email", email}, {"password", password}, {"name", name}, {"callbackURL", base + "/verified"}}), false,
                             [this, r, email, fail](int status, Value body, std::string, std::string error) {
                                 if (status != 200) return fail(status, body, error);
                                 log("account", "account created; verification email sent");
                                 r.resolve(obj({{"next", "verify_email"}, {"email", email}}));
                             });
                return;
            }
            if (action == "sign_in") {
                if (!account_token_.empty())
                    if (const auto why = account_switch_blocked(); !why.empty()) return void(r.reject("busy", why));
                browser_stop();
                account_.state = "checking";
                account_call("POST", "/api/auth/sign-in/email", obj({{"email", email}, {"password", password}}), false,
                             [this, r, fail](int status, Value body, std::string auth_token, std::string error) {
                                 if (status != 200 || auth_token.empty()) {
                                     account_.state = account_token_.empty() ? "signed_out" : account_.state;
                                     return fail(status, body, error);
                                 }
                                 account_remember();
                                 account_store_token(auth_token);
                                 account_ = Account{}; // the previous account's identity never goes with the new token
                                 account_.state = "checking";
                                 emit("launcher.account", account_json());
                                 account_call("GET", "/v1/me", Value(), true, [this, r, fail, auth_token](int s2, Value me, std::string, std::string e2) {
                                     if (account_token_ != auth_token) return void(r.reject("superseded", "Another sign-in happened meanwhile."));
                                     if (s2 != 200) {
                                         if (s2 == 401) {
                                             account_store_token("");
                                             account_ = Account{};
                                         } else {
                                             account_.state = "offline";
                                         }
                                         emit("launcher.account", account_json());
                                         return fail(s2, me, e2);
                                     }
                                     account_apply_profile(me);
                                     log("account", "signed in as " + account_.display_name + " (" + account_.player_id + ")");
                                     emit("launcher.account", account_json());
                                     r.resolve(account_json());
                                 });
                             });
                return;
            }
            if (action == "sign_out") {
                browser_stop();
                const std::string token = account_token_;
                // 0.2.41: signing out forgets this account on this PC; other saved accounts stay. Also any entry that holds
                // this session, for a launcher whose profile was never read (started offline, service down).
                const std::string verified = profile_token_ == token ? account_.player_id : std::string();
                const auto drop = accounts::sign_out_targets(accounts_, base, verified, [&](const accounts::Saved& a) {
                    std::string t, m;
                    const bool same = !token.empty() && account_unseal(a.sealed, t, m) && t == token;
                    SecureZeroMemory(t.data(), t.size());
                    return same;
                });
                for (const auto& id : drop) accounts::remove(accounts_, base, id);
                if (!drop.empty()) accounts_save();
                accounts_sealed_.clear();
                account_store_token("");
                account_ = Account{};
                emit("launcher.account", account_json());
                log("account", "signed out");
                if (token.empty()) return void(r.resolve(account_json()));
                // Revoke the session on the service too; the launcher is signed out either way.
                auto alive = alive_;
                run_task([this, alive, base, token, r] {
                    int status = 0;
                    std::string text, error;
                    http_request("POST", base + "/api/auth/sign-out", "{}", token, "account service", status, text, error, nullptr);
                    ui_post(alive, "signing out", [this, alive, r, status] {
                        if (!alive->load()) return;
                        if (status != 200) log("account", "the account service could not be told about the sign-out; the session expires on its own");
                        r.resolve(account_json());
                    });
                });
                return;
            }
            if (action == "resend") {
                account_call("POST", "/api/auth/send-verification-email", obj({{"email", email}, {"callbackURL", base + "/verified"}}), false,
                             [r, fail](int status, Value body, std::string, std::string error) {
                                 if (status != 200) return fail(status, body, error);
                                 r.resolve(obj({{"sent", true}}));
                             });
                return;
            }
            if (action == "forgot") {
                account_call("POST", "/api/auth/request-password-reset", obj({{"email", email}, {"redirectTo", base + "/reset"}}), false,
                             [r, fail](int status, Value body, std::string, std::string error) {
                                 if (status != 200) return fail(status, body, error);
                                 r.resolve(obj({{"sent", true}})); // the same answer whether or not the email has an account
                             });
                return;
            }
            // 0.2.41 Switch account. Switching (and adding, which ends in a switch) waits while the game, a join or
            // Prepare runs: the game holds the current account's session and character.
            if (action == "add") {
                if (const auto why = account_switch_blocked(); !why.empty()) return void(r.reject("busy", why));
                account_remember(); // the account in use stays one click away
                if (accounts::count(accounts_, base) >= accounts::kMax)
                    return void(r.reject("accounts_full", "Five accounts are saved on this PC. Remove one to add another."));
                return void(r.resolve(obj({{"browser", !loopback_url(base)}})));
            }
            if (action == "switch") {
                if (const auto why = account_switch_blocked(); !why.empty()) return void(r.reject("busy", why));
                const std::string id = p.get_string("id");
                const accounts::Saved* saved = accounts::find(accounts_, base, id);
                if (!saved) return void(r.reject("not_found", "That account is no longer saved on this PC."));
                if (id == account_.player_id && account_.state == "signed_in") return void(r.resolve(account_json()));
                const std::string saved_name = saved->display_name, avatar = saved->avatar;
                std::string token, saved_email;
                if (saved->expired || !account_unseal(saved->sealed, token, saved_email) || token.empty()) {
                    SecureZeroMemory(token.data(), token.size());
                    return void(r.resolve(obj({{"needs_sign_in", true}, {"display_name", saved_name},
                                               {"email", loopback_url(base) ? saved_email : std::string()}})));
                }
                account_remember(); // the account being left keeps its newest session
                browser_stop();
                account_store_token(token);
                accounts_sealed_ = token;
                profile_token_ = token; // sealed under this id after its profile was verified
                account_ = Account{};
                account_.state = "checking";
                account_.player_id = id;
                account_.display_name = saved_name;
                account_.avatar = avatar;
                emit("launcher.account", account_json());
                log("account", "switching account");
                account_call("GET", "/v1/me", Value(), true,
                    [this, r, token, id, saved_name, base, saved_email](int status, Value me, std::string, std::string error) {
                        if (account_token_ != token) return void(r.reject("superseded", "Another sign-in happened meanwhile."));
                        if (status == 200 && me.is_object()) {
                            account_apply_profile(me);
                            log("account", "switched to " + account_.display_name);
                        } else if (status == 401) {
                            account_mark_expired(id);
                            account_store_token("");
                            accounts_sealed_.clear();
                            account_ = Account{};
                            account_.message = "The session for " + saved_name + " has ended. Sign in again.";
                            emit("launcher.account", account_json());
                            return void(r.resolve(obj({{"needs_sign_in", true}, {"display_name", saved_name},
                                                       {"email", loopback_url(base) ? saved_email : std::string()}})));
                        } else { // keep the session; the profile is read at the next check
                            account_.state = "offline";
                            account_.message = account_error(status, me, error).second;
                        }
                        emit("launcher.account", account_json());
                        r.resolve(account_json());
                    });
                return;
            }
            if (action == "forget") {
                const std::string id = p.get_string("id");
                if (id == account_.player_id && !account_token_.empty())
                    return void(r.reject("current", "This is the account you are signed in with. Use Sign out."));
                const accounts::Saved* saved = accounts::find(accounts_, base, id);
                if (!saved) return void(r.resolve(account_json()));
                std::string token, saved_email;
                account_unseal(saved->sealed, token, saved_email);
                const bool had_look = accounts_.look_owner == id;
                if (had_look) look_sync();
                accounts::remove(accounts_, base, id);
                if (had_look) { // its look leaves with it
                    accounts_.look_owner.clear();
                    look_model_.clear();
                    look_shape_ = sixm::launcher::LookShape{};
                    look_outfit_.clear();
                    look_pieces_.clear();
                    look_ink_.clear();
                    look_serial_ = std::max<std::int64_t>(unix_ms(), look_serial_ + 1);
                    save();
                    look_write_all();
                    emit("launcher.look", look_json());
                }
                accounts_save();
                log("account", "removed a saved account from this PC");
                emit("launcher.account", account_json());
                r.resolve(account_json());
                account_revoke(token); // end that session on the service too; it expires on its own otherwise
                SecureZeroMemory(token.data(), token.size());
                SecureZeroMemory(saved_email.data(), saved_email.size());
                return;
            }
            if (action == "rename") {
                if (account_token_.empty()) return void(r.reject("signed_out", "Sign in first."));
                account_call("PATCH", "/v1/me", obj({{"display_name", name}}), true,
                             [this, r, fail](int status, Value body, std::string, std::string error) {
                                 if (status != 200) return fail(status, body, error);
                                 account_apply_profile(body);
                                 emit("launcher.account", account_json());
                                 r.resolve(account_json());
                             });
                return;
            }
            r.reject("bad_action", "unknown action");
        });

    ok = register_b011_methods() && ok;
    ok = register_c017_methods() && ok;
    ok = register_controls_methods() && ok;
    ok = register_starting_save_methods() && ok;

    // Developer mode, local account service only: the development outbox (the emails the service
    // would have sent) and following its links, so the whole flow works without email.
    reg("launcher.account_dev", R"({"type":"object","required":["action"],"additionalProperties":false,"properties":{
        "action":{"enum":["outbox","follow","open"]},"email":{"type":"string","maxLength":254},
        "link":{"type":"string","maxLength":2048}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string base = account_base();
            if (!settings_.developer_mode || !loopback_url(base))
                return void(r.reject("developer_mode_off", "Only in developer mode with a local account service."));
            const std::string action = p.get_string("action"), link = p.get_string("link");
            if (action != "outbox" && link.rfind(base + "/", 0) != 0)
                return void(r.reject("bad_link", "Only links to the local account service."));
            if (action == "open") { // the player's browser, as an email link would
                ShellExecuteW(window_, L"open", wide(link).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                return void(r.resolve(obj({{"opened", true}})));
            }
            const std::string url = action == "outbox" ? base + "/dev/outbox?to=" + percent_encode(p.get_string("email")) : link;
            auto alive = alive_;
            run_task([this, alive, url, r] {
                int status = 0;
                std::string text, error;
                http_request("GET", url, "", "", "account service", status, text, error, nullptr);
                ui_post(alive, "the SixM account", [alive, r, status, text, error] {
                    if (!alive->load()) return;
                    Value v;
                    if (auto parsed = ui::json::parse(text)) v = std::move(parsed.value());
                    r.resolve(obj({{"status", status}, {"body", v}, {"error", error}}));
                });
            });
        });
    return ok;
}


// ---- B011: installations, graphics, hardware and performance ------------------------------------------

namespace {
// Diagnostic exports and logs show folders relative to the user's profile, not the account name.
std::string mask_path(std::string path) {
    wchar_t buf[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
    if (n && n < MAX_PATH) {
        const std::string home = utf8(buf);
        if (!home.empty() && path.size() >= home.size() && _strnicmp(path.c_str(), home.c_str(), home.size()) == 0)
            path = "%USERPROFILE%" + path.substr(home.size());
    }
    return path;
}
bool plain_directory(const fs::path& dir) {
    const DWORD a = GetFileAttributesW(dir.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT);
}
std::optional<std::wstring> file_dialog(HWND owner, bool save, const wchar_t* title, const wchar_t* name) {
    IFileDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return std::nullopt;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | (save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST));
    const COMDLG_FILTERSPEC filter{L"SixM JSON", L"*.json"};
    dlg->SetFileTypes(1, &filter);
    dlg->SetDefaultExtension(L"json");
    dlg->SetTitle(title);
    if (name) dlg->SetFileName(name);
    std::optional<std::wstring> out;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) out = path;
            CoTaskMemFree(path);
            item->Release();
        }
    }
    dlg->Release();
    return out;
}
// Strips path separators and control characters from a suggested file name.
std::wstring file_name(const std::string& name) {
    std::wstring w = wide(name);
    for (auto& c : w)
        if (c < 32 || wcschr(L"\\/:*?\"<>|", c)) c = L'_';
    return w.empty() ? L"preset" : w;
}
} // namespace

std::string Backend::host_version(const InstallProfile& p) const { return host_facts(p).report.get_string("version"); }

const gfx::Adapter* Backend::graphics_adapter(const InstallProfile& p, std::string& why) const {
    return gfx::adapter_for(p.host, host_version(p), why);
}

gfx::Target Backend::graphics_target(const InstallProfile& p) const {
    gfx::Target t;
    const fs::path own = profile_dir_ / L"graphics" / wide(p.id);
    t.backups = own / L"backups" / wide(p.host); // one host's originals never meet another host's files
    t.record = own / wide(p.host + "-applied.json");
    if (p.host == "larp") {
        // The prepared host's own data folder (its launch.ps1 sets LARP_DATA_DIR=<Larp>\data) and options.ini.
        t.settings_ini = fs::path(p.host_dir) / L"data/7952987A/settings.ini";
        t.options_ini = fs::path(p.host_dir) / L"options.ini";
    } else if (p.host == "vodka") {
        // SixM's prepared copy: Start-VisibleGame.ps1 starts VODKA with LARP_DATA_DIR=<Larp>\data and reads launch-env.json
        // from the installation's profile folder (LARP_RESOLUTION, LARP_VSYNC).
        const fs::path root = hosts_root() / wide(p.id);
        t.settings_ini = root / L"Larp/data/7952987A/settings.ini";
        t.launch_env = root / L"launch-env.json";
    }
    // Keep an existing B011 development profile's undo history only for its original target.
    const auto legacy = own / L"applied.json";
    std::error_code ec;
    if (!fs::exists(t.record, ec) && fs::is_regular_file(legacy, ec)) {
        const auto doc = ui::json::parse(read_small(legacy));
        const auto* files = doc && doc->is_object() ? doc->find("files") : nullptr;
        if (files && files->is_object()) {
            for (const auto& [name, rec] : files->as_object()) {
                const auto& path = name == "settings.ini" ? t.settings_ini : t.options_ini;
                if ((name == "settings.ini" || name == "options.ini") && !path.empty() &&
                    rec.get_string("path") == utf8(path.wstring())) t.record = legacy;
            }
        }
    }
    return t;
}

bool Backend::graphics_writable(const InstallProfile& p, std::string& why) const {
    std::string reason;
    const gfx::Adapter* adapter = graphics_adapter(p, reason);
    if (!adapter) return why = reason, false;
    const auto target = graphics_target(p);
    for (auto dir : {target.settings_ini.parent_path(), target.backups, target.record.parent_path()}) {
        while (!dir.empty()) {
            const auto attrs = GetFileAttributesW(dir.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES) {
                const auto err = GetLastError();
                if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND)
                    return why = "Cannot inspect the profile folder.", false;
            } else if (!(attrs & FILE_ATTRIBUTE_DIRECTORY) || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) {
                return why = "Graphics changes require local profile folders without links.", false;
            }
            if (dir == dir.root_path()) break;
            dir = dir.parent_path();
        }
    }
    if (p.host == "larp") {
        const bool prepared = owns_prepared_install(p, p.host_dir);
        if (!prepared)
            return why = "Prepare this installation for multiplayer first. SixM writes graphics settings only into its own prepared host, never into your original Larp folder.", false;
        if (selftest_game_running_ || find_process_in(fs::path(p.host_dir), L"larp.exe") || find_process_in(fs::path(p.host_dir), L"vodka.exe"))
            return why = "Close the game first: Larp's in-game menu writes the same settings file.", false;
        return true;
    }
    if (p.host == "vodka") {
        if (!owns_prepared_install(p, p.host_dir))
            return why = "Prepare this installation for multiplayer first. SixM writes graphics settings only into its own prepared copy, never into your VODKA folder.", false;
        if (selftest_game_running_ || find_process_in(fs::path(p.host_dir), L"vodka.exe")) return why = "Close the game first.", false;
        return true; // only SixM's own copy for this installation is written
    }
    return why = "SixM does not configure this host.", false;
}

const gfx::Values& Backend::preset_values(const InstallProfile& p) const {
    static const gfx::Values empty;
    const gfx::Preset* preset = gfx::find_preset(gfx_, p.graphics_preset.empty() ? gfx_.default_preset : p.graphics_preset);
    if (!preset) preset = gfx::find_preset(gfx_, gfx_.default_preset);
    return preset ? preset->values : empty;
}

const gfx::Values& Backend::host_values(const InstallProfile& p) const {
    static const gfx::Values empty;
    const auto it = gfx_.host_overrides.find(p.host);
    return it == gfx_.host_overrides.end() ? empty : it->second;
}

Value Backend::graphics_state(const InstallProfile* p) const {
    Value v = obj({{"store", gfx::store_json(gfx_)}, {"hardware", hw_detected_ ? gfx::hardware_json(hw_) : Value()}});
    if (!p) return v;
    std::string why, writable_why;
    const gfx::Adapter* adapter = graphics_adapter(*p, why);
    const bool writable = graphics_writable(*p, writable_why);
    const auto* kind = host_kind(p->host);
    const std::string preset = p->graphics_preset.empty() ? gfx_.default_preset : p->graphics_preset;
    v.set("install", obj({{"id", p->id}, {"name", p->name}, {"host", p->host},
                          {"host_label", p->host == "custom" && !p->custom_name.empty() ? p->custom_name : std::string(kind ? kind->label : "")},
                          {"version", host_version(*p)}, {"preset", preset}, {"preset_own", !p->graphics_preset.empty()},
                          {"pending", p->graphics_pending}}));
    v.set("adapter", adapter ? obj({{"label", adapter->label}, {"note", adapter->note}, {"staged", adapter->staged}}) : Value());
    v.set("adapter_reason", why);
    v.set("writable", writable);
    v.set("writable_reason", writable_why);
    v.set("overrides", gfx::values_json(p->graphics_overrides));
    v.set("host_overrides", gfx::values_json(host_values(*p)));
    v.set("effective", gfx::effective_json(preset_values(*p), host_values(*p), p->graphics_overrides, adapter, why,
                                           graphics_hardware()));
    v.set("applied", adapter ? gfx::applied_json(graphics_target(*p)) : Value());
    v.set("gpu", gpu_state(*p));
    return v;
}

// ---- 0.2.41 graphics card ----------------------------------------------------------------------------------------
const std::vector<gpu::Gpu>& Backend::gpus() const {
    if (!gpus_listed_) {
        gpus_ = selftest_ ? std::vector<gpu::Gpu>{} : gpu::usable(gpu::list_adapters());
        gpus_listed_ = true;
    }
    return gpus_;
}

gpu::PrefStore& Backend::gpu_prefs() const {
    // Only a packaged launcher (the one that starts the game) writes Windows' preference; self-tests and diagnostic
    // builds keep it in memory.
    if (!gpu_prefs_) gpu_prefs_ = selftest_ || !is_runtime_package() ? std::make_unique<gpu::MemoryPrefStore>() : gpu::windows_store();
    return *gpu_prefs_;
}

std::wstring Backend::gpu_program(const InstallProfile& p) const {
    if (!larp_family(p.host) || !owns_prepared_install(p, p.host_dir)) return {};
    return gpu::exe_value_name(prepared_program(p.host_dir));
}

bool Backend::gpu_writable(const InstallProfile& p, std::string& why) const {
    if (!larp_family(p.host)) return why = "SixM chooses the graphics card only for LarpCity and VODKA installations.", false;
    if (gpu_program(p).empty())
        return why = "Prepare this installation for multiplayer first. SixM sets the graphics card only for its own prepared copy.", false;
    if (selftest_game_running_ || find_process_in(fs::path(p.host_dir), L"larp.exe") || find_process_in(fs::path(p.host_dir), L"vodka.exe"))
        return why = "Close the game first. The graphics card applies the next time the game starts.", false;
    return true;
}

bool Backend::apply_gpu(InstallProfile& p, std::string& why) {
    const auto exe = gpu_program(p);
    if (exe.empty()) return why = "Prepare this installation for multiplayer first.", false;
    const auto plan = gpu::plan_for(gpus(), p.gpu);
    std::wstring last = p.gpu_exe;
    const bool ok = gpu::apply(gpu_prefs(), exe, plan.preference, last, why);
    if (last != p.gpu_exe) {
        p.gpu_exe = last;
        save();
    }
    return ok;
}

Value Backend::gpu_state(const InstallProfile& p) const {
    const auto& list = gpus();
    const gpu::Gpu* first = gpu::host_pick(list);
    Value options = Value::array();
    for (const auto& g : list)
        options.push(obj({{"id", g.id}, {"name", g.name}, {"vendor", gpu::vendor_name(g.vendor)},
                          {"memory", static_cast<std::int64_t>(g.vram)}, {"integrated", gpu::integrated(g)},
                          {"windows_first", &g == first}}));
    const auto plan = gpu::plan_for(list, p.gpu);
    const auto exe = gpu_program(p);
    Value set;
    if (!exe.empty()) {
        std::optional<std::string> value;
        std::string error;
        if (gpu_prefs().read(exe, value, error)) set = Value(static_cast<std::int64_t>(value ? gpu::preference_in(*value) : 0));
    }
    // The card the game used at its last start: VODKA and LarpCity log it once per start (play.log is rewritten).
    Value used;
    if (larp_family(p.host) && host_facts(p).report.get_string("state") == "found") { // its drive answers
        const auto file = fs::path(p.host_dir) / L"logs/play.log";
        std::ifstream f(file, std::ios::binary);
        std::string head(1u << 20, '\0');
        f.read(head.data(), static_cast<std::streamsize>(head.size()));
        head.resize(static_cast<std::size_t>(std::max<std::streamsize>(0, f.gcount())));
        // The first adapter line belongs to the latest start; keep only the text up to the next one.
        if (const auto at = head.find(gpu::kLogMarker); at != std::string::npos) {
            const auto next = head.find(gpu::kLogMarker, at + 1);
            if (const auto u = gpu::used_from_log(head.substr(0, next))) {
                std::error_code ec;
                const auto when = fs::last_write_time(file, ec);
                const auto ms = ec ? 0 : std::chrono::duration_cast<std::chrono::milliseconds>(
                                             std::chrono::clock_cast<std::chrono::system_clock>(when).time_since_epoch()).count();
                used = obj({{"name", u->name}, {"vendor", u->vendor}, {"memory_mib", static_cast<std::int64_t>(u->vram_mib)},
                            {"at", static_cast<std::int64_t>(ms)}});
            }
        }
    }
    std::string why;
    const bool writable = gpu_writable(p, why);
    return obj({{"choice", p.gpu}, {"options", options}, {"suggested", gpu::suggested(list)},
                {"preference", static_cast<std::int64_t>(plan.preference)}, {"exact", plan.exact}, {"missing", plan.missing},
                {"expected", plan.expected}, {"note", plan.note}, {"program", utf8(exe)}, {"windows_preference", set},
                {"used", used}, {"writable", writable}, {"writable_reason", why}});
}

gfx::Hardware Backend::graphics_hardware() const {
    gfx::Hardware hw = hw_detected_ ? hw_ : gfx::Hardware{};
    if (hw.displays.empty() && !selftest_)
        if (auto d = gfx::primary_display(); d.width > 0 && d.height > 0) hw.displays.push_back(d);
    return hw;
}

bool Backend::apply_graphics(InstallProfile& p, Value& report, std::string& error) {
    if (!graphics_writable(p, error)) return false;
    std::string why;
    const gfx::Adapter* adapter = graphics_adapter(p, why);
    if (!adapter) return error = why, false;
    if (!gfx::apply(*adapter, preset_values(p), host_values(p), p.graphics_overrides, graphics_hardware(),
                    graphics_target(p), unix_ms(), report, error))
        return false;
    p.graphics_pending = false;
    save();
    const auto count = [&](const char* key) { return std::to_string(report.find(key)->as_array().size()); };
    log("graphics", p.name + ": " + count("written") + " written, " + count("restored") + " restored, " + count("skipped") + " skipped");
    return true;
}

void Backend::graphics_before_start(const std::string& install_id, const char* when) {
    InstallProfile* own = find_install(install_id);
    if (!own) return;
    const std::string at = when;
    // B011: graphics preferences changed since they were last written (pending) go into the prepared host now, while the
    // game is closed. Otherwise only the launch variables follow the monitor (Match monitor, and an unset resolution on
    // a monitor that is not 16:9), which can change without a preference changing; the settings files are left as they
    // are (a Restore stays in effect). A failure never blocks the start; it is logged.
    std::string why;
    if (const gfx::Adapter* adapter = graphics_adapter(*own, why); !adapter) {
        if (own->graphics_pending) log("graphics", "not applied before " + at + ": " + why);
    } else if (!graphics_writable(*own, why)) {
        if (own->graphics_pending) log("graphics", "not applied before " + at + ": " + why);
    } else {
        const bool pending = own->graphics_pending;
        Value report;
        bool changed = false;
        if (!gfx::before_start(*adapter, pending, preset_values(*own), host_values(*own), own->graphics_overrides,
                               graphics_hardware(), graphics_target(*own), unix_ms(), report, changed, why)) {
            log("graphics", std::string(pending ? "not applied" : "launch variables not updated") + " before " + at + ": " + why);
        } else if (pending) {
            own->graphics_pending = false;
            save();
            const auto count = [&](const char* key) { return std::to_string(report.find(key)->as_array().size()); };
            log("graphics", own->name + ": applied before " + at + ": " + count("written") + " written, " + count("restored") +
                                " restored, " + count("skipped") + " skipped");
        } else if (changed) {
            log("graphics", "launch variables updated before " + at);
        }
    }
    // 0.2.41: the chosen graphics card for the copy's program (its path can change with a new Prepare).
    if (larp_family(own->host)) {
        std::string gpu_why;
        if (gpu_writable(*own, gpu_why) && !apply_gpu(*own, gpu_why)) log("graphics", "graphics card not set before " + at + ": " + gpu_why);
    }
}

Value Backend::multiplayer_status(const InstallProfile& p) const {
    const FolderFacts& folder = host_facts(p);
    const Value& host = folder.report;
    const auto out = [](const char* state, const char* label, std::string reason, bool join) {
        return obj({{"state", state}, {"label", label}, {"reason", std::move(reason)}, {"join", join}});
    };
    const std::string version = host.get_string("version");
    const bool found = host.get_string("state") == "found";
    if (larp_family(p.host)) {
        std::string code, message;
        if (!folders_ready(p, code, message))
            return code == "folder_checking" ? out("checking", "Checking\xE2\x80\xA6", "SixM is checking this installation's folders.", false)
                                             : out("unreachable", "Folder not reachable", message, false);
    }
    if (p.host == "larp") {
        if (!found) return out("setup", "Not set up", "Choose the Larp folder and the game folder.", false);
        const std::string warning = !version.empty() && !larp_release(version) ? " " + unreviewed_warning("LarpCity", version) : std::string();
        if (!is_runtime_package())
            return out("diagnostic", "Recognised", "This diagnostic launcher does not start the game. Use the packaged private alpha to join.", false);
        const bool prepared = development_profile_.empty() ? owns_prepared_install(p, p.host_dir) : prepared_larp(p.host_dir);
        if (!prepared) return out("setup_required", "Setup required", "Run Prepare for multiplayer once for this installation.", false);
        if (!warning.empty())
            return out("supported", "Not tested yet", "LarpCity " + version + " is prepared for SixM." + warning, true);
        return out("supported", "Supported", "LarpCity " + (version.empty() ? std::string("1.3") : version) + " is prepared for SixM. Join still checks the exact host, game and runtime files.", true);
    }
    if (p.host == "vodka") {
        const bool is_rdna = rdna_by_marks(p.host, p.rdna, folder.rdna_marks, version);
        const std::string name = vodka_name(is_rdna, folder, version);
        const bool other = p.other || !folder.other_label.empty();
        if (!found && !folder.other_label.empty()) return out("setup", "Not set up", host.get_string("message"), false);
        if (!found && other) return out("setup", "Not set up", "Choose the folder of your port and the game folder.", false);
        if (!found) return out("setup", "Not set up", is_rdna ? "Choose your VODKA RDNA folder (the one with vodka.exe) and the game folder."
                                                               : "Choose the VODKA folder and the game folder.", false);
        // Lenient host policy (0.2.41): an unreviewed VODKA build joins, with a warning; 0.2.41.1: so does a custom build with
        // no release build ID (built from source), named "custom build".
        const bool custom = version.empty();
        const bool unreviewed = custom || !vodka_release(version);
        const std::string shown = custom ? std::string("custom build") : shown_version(version);
        const std::string rdna = is_rdna ? "VODKA RDNA " + shown : std::string();
        if (!folder.d3d12)
            return out("missing_dependencies", "Missing dependencies",
                       is_rdna ? "VODKA RDNA's Direct3D 12 runtime is missing beside vodka.exe. Start VODKA RDNA once with its own launcher (vodka-launcher.exe): it installs the runtimes."
                               : "The Direct3D 12 Agility SDK is missing beside vodka.exe. Install it with VODKA's own launcher (Runtimes) first.", false);
        if (!is_runtime_package())
            return out("diagnostic", "Recognised", "This diagnostic launcher does not start the game. Use the packaged private alpha to join.", false);
        const bool prepared = development_profile_.empty() ? owns_prepared_install(p, p.host_dir) : prepared_larp(p.host_dir);
        if (!prepared && other) return out("setup_required", "Setup required", "Run Prepare for multiplayer once for this installation (from your port's folder, no ZIP needed).", false);
        if (!prepared) return out("setup_required", "Setup required", is_rdna ? "Press Prepare once for this installation (from your VODKA RDNA folder, no ZIP)."
                                                                             : "Run Prepare for multiplayer once for this installation (from your VODKA folder; the ZIP only if SixM asks for it).", false);
        if (unreviewed) return out("supported", "Not tested yet", name + " " + shown + " is prepared for SixM. " + unreviewed_warning(name, shown), true);
        std::string reason = name + " " + shown + " is prepared for SixM (experimental: not yet verified in a live session).";
        if (rdna.empty() && hw_detected_ && hw_.known && hw_.gpu_vendor == "amd") reason += " VODKA supports NVIDIA RTX cards only: on AMD Radeon, use VODKA RDNA.";
        else if (rdna.empty() && hw_detected_ && hw_.known && hw_.gpu_vendor != "nvidia") reason += " VODKA supports NVIDIA RTX cards only.";
        if (!rdna.empty() && hw_detected_ && hw_.known && hw_.gpu_vendor != "amd") reason += " VODKA RDNA is made for AMD Radeon cards.";
        return out("supported", "Experimental", reason, true);
    }
    if (p.host == "larp-amd") {
        const bool lmb = lmb_by_marks(p.host, p.lmb, folder, version);
        const std::string name = lmb ? "Larp More Better" : "larp-amd", shown = shown_version(version);
        if (!found) return out("setup", "Not set up", 
            lmb ? "Choose the Larp More Better folder and the game folder." : "Choose the larp-amd folder and the game folder.", false);
        if (!is_runtime_package())
            return out("diagnostic", "Recognised", "This diagnostic launcher does not start the game. Use the packaged private alpha to join.", false);
        const bool prepared = development_profile_.empty() ? owns_prepared_install(p, p.host_dir) : prepared_larp(p.host_dir);
        if (!prepared) return out("setup_required", "Setup required", 
            lmb ? "Run Prepare for multiplayer once for this installation (from your Larp More Better folder; the ZIP only if SixM asks for it)."
                : "Run Prepare for multiplayer once for this installation (from your larp-amd folder; the ZIP only if SixM asks for it).", false);
        if (lmb && !lmb_release(version)) return out("supported", "Not tested yet", name + " " + shown + " is prepared for SixM. " + unreviewed_warning(name, shown), true);
        return out("supported", "Experimental", name + " " + shown + " is prepared for SixM (experimental: not yet verified in a live session).", true);
    }
    if (p.host == "whiplash")
        return out("unavailable", "Multiplayer unavailable",
                   "Whiplash has no supported extension-loading interface for the SixM runtime, so it cannot join.", false);
    return out("unsupported", "Unsupported", "SixM has not assessed this host.", false);
}

Value Backend::server_compat(const Server& s) const {
    if (s.requires_caps.empty() && s.allowed_hosts.empty()) return obj({{"state", "open"}, {"reasons", Value::array()}});
    const InstallProfile* p = nullptr;
    for (const auto& i : installs_)
        if (i.id == active_install_) p = &i;
    Value reasons = Value::array();
    std::string state = "ok";
    // Diagnostic launchers join with SixM's synthetic client, which names itself "headless".
    // larp-amd names itself larp/amd-4.7.x to the server: the larp family.
    const std::string family = !is_runtime_package() ? std::string("headless") : p ? (p->host == "larp-amd" ? std::string("larp") : p->host) : std::string();
    const auto* kind = host_kind(family);
    // The family of the user's own selected installation; never anything a client reports.
    // A server lists host families ("larp,vodka") or exact builds ("larp/1.3.0"): an exact entry admits only that build.
    // The exact build of a prepared copy, as its client names it to the server (host-profiles.json host_profile).
    std::string build;
    if (p && larp_family(p->host) && development_profile_.empty() && owns_prepared_install(*p, p->host_dir)) {
        const auto data = read_small(hosts_root() / wide(p->id) / L"sixm-host-profile.json");
        const auto doc = ui::json::parse(data.starts_with("\xEF\xBB\xBF") ? data.substr(3) : data);
        const std::string version = doc && doc->is_object() ? doc->get_string("host_version") : std::string();
        if (!version.empty() && version.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") == std::string::npos) build = family + "/" + version;
    }
    const bool admitted = std::any_of(s.allowed_hosts.begin(), s.allowed_hosts.end(), [&](const std::string& h) {
        return h == family || (!build.empty() && h == build);
    });
    if (!s.allowed_hosts.empty() && !admitted) {
        std::string list;
        for (const auto& h : s.allowed_hosts) list += (list.empty() ? "" : ", ") + h;
        reasons.push("This server admits " + list + " installations only; " +
                     (family == "headless" ? std::string("this launcher joins with SixM's headless test client.")
                                           : "the selected installation uses " + (kind ? std::string(kind->label) : std::string("no host")) + "."));
        state = "incompatible";
    }
    for (const auto& cap : s.requires_caps) {
        if (family == "headless") {
            if (state == "ok") state = "caution";
            reasons.push("Requires " + cap + ". The server checks it when the test client joins.");
        } else if (cap == "vehicles") {
            reasons.push("This server requires networked vehicles, which no supported host provides yet.");
            state = "incompatible";
        } else if (cap == "runtime-ready" || cap == "spawn-target") {
            // The packaged client provides both on the Larp family (LarpCity, VODKA: the same client and callback): the
            // verified production spawn path (first production spawn 2026-12-11), not a reason to warn.
            if (!larp_family(family)) {
                if (state == "ok") state = "caution";
                reasons.push("Requires " + cap + ", which only the LarpCity and VODKA path provides today.");
            }
        } else if (cap != "marker" && cap != "gameplay" && cap != "spatial" && cap != "player-tags" && cap != "jump") {
            if (state == "ok") state = "caution";
            reasons.push("Requires " + cap + ", which this launcher does not recognise. The server decides at Join.");
        }
    }
    return obj({{"state", state}, {"reasons", reasons}});
}

Value Backend::validate_install(const InstallProfile& p) const {
    Value checks = Value::array();
    const auto check = [&](const char* name, bool ok, std::string detail) {
        checks.push(obj({{"name", name}, {"ok", ok}, {"detail", std::move(detail)}}));
    };
    const FolderFacts& folder = host_facts(p);
    const Value &host = folder.report, &game = game_facts(p).report;
    const auto* kind = host_kind(p.host);
    check("Host folder", host.get_string("state") == "found",
          host.get_string("state") == "found"
              ? "Found " + std::string(kind ? kind->label : "") + (host.get_string("version").empty() ? "" : " " + host.get_string("version"))
              : host.get_string("message", "Choose the host folder."));
    check("Game folder", game.get_string("state") == "found" && game.get_bool("executable_present"),
          game.get_string("state") == "found"
              ? (game.get_bool("executable_present") ? "Game package " + game.get_string("version") : "The package names an executable that is missing.")
              : game.get_string("message", "Choose the game folder."));
    const Value mp = multiplayer_status(p);
    check("Multiplayer", mp.get_bool("join"), mp.get_string("label") + ": " + mp.get_string("reason"));
    std::string why, writable_why;
    const bool adapter = graphics_adapter(p, why) != nullptr;
    const bool writable = adapter && graphics_writable(p, writable_why);
    check("Graphics settings", writable, writable ? "SixM can write this installation's graphics settings." : (adapter ? writable_why : why));
    if (larp_family(p.host) && is_runtime_package())
        check("Runtime package", runtime_trusted_, runtime_trusted_ ? "Every pinned runtime file matches this launcher." : "Runtime files differ from this launcher build.");
    if (p.host == "vodka" && !p.other && folder.other_label.empty() && hw_detected_) {
        // VODKA needs NVIDIA RTX; VODKA RDNA is the same host built for AMD Radeon.
        const bool is_rdna = rdna_by_marks(p.host, p.rdna, folder.rdna_marks, host.get_string("version"));
        const char* vendor = is_rdna ? "amd" : "nvidia";
        check("Graphics card", !hw_.known || hw_.gpu_vendor == vendor,
              !hw_.known ? std::string("Not detected")
              : hw_.gpu_vendor == vendor ? hw_.gpu
              : is_rdna ? hw_.gpu + ": VODKA RDNA is made for AMD Radeon. On NVIDIA, use VODKA."
              : hw_.gpu_vendor == "amd" ? hw_.gpu + ": VODKA needs NVIDIA RTX. On AMD Radeon, use VODKA RDNA."
              : hw_.gpu + ": VODKA needs NVIDIA RTX.");
    }
    return checks;
}

DWORD Backend::game_pid() const {
    const InstallProfile* p = nullptr;
    const std::string id = conn_install_.empty() ? active_install_ : conn_install_;
    for (const auto& i : installs_)
        if (i.id == id) p = &i;
    if (!p || !larp_family(p->host) || p->host_dir.empty()) return 0;
    if (const DWORD pid = find_process_in(fs::path(p->host_dir), L"larp.exe")) return pid;
    return find_process_in(fs::path(p->host_dir), L"vodka.exe");
}

void Backend::sample_performance() {
    if (perf_sampling_) return;
    perf_sampling_ = true;
    const DWORD pid = game_pid();
    // While playing and watched, keep the server's round trip fresh: one status query every 10 s.
    if (conn_.state == "connected" && Clock::now() - perf_ping_ > std::chrono::seconds(10)) {
        perf_ping_ = Clock::now();
        if (find(conn_.server_id)) ping(conn_.server_id);
    }
    auto alive = alive_;
    run_task([this, alive, pid] {
        Sample s;
        {
            std::lock_guard lock(telemetry_m_);
            if (!telemetry_) telemetry_ = std::make_unique<Telemetry>();
            s = telemetry_->sample(pid);
        }
        ui_post(alive, "performance", [this, alive, s] {
            if (!alive->load()) return;
            perf_sampling_ = false;
            perf_.push_back(s);
            while (perf_.size() > 300) perf_.pop_front();
            emit("launcher.performance", performance_json());
        });
    });
}

Value Backend::performance_json() const {
    const auto opt = [](const std::optional<double>& v) { return v ? Value(*v) : Value(); };
    Value history = Value::array();
    const std::size_t from = perf_.size() > 120 ? perf_.size() - 120 : 0;
    for (std::size_t i = from; i < perf_.size(); ++i) {
        const auto& s = perf_[i];
        history.push(obj({{"at", static_cast<double>(s.at)}, {"cpu", opt(s.system_cpu)}, {"gpu", opt(s.gpu_util)},
                          {"game_cpu", opt(s.game_cpu)}, {"game_gpu", opt(s.game_gpu)}}));
    }
    // Averages over the last 60 samples (about a minute), from the samples that had the value; at least five.
    const auto average = [&](auto field) -> Value {
        double sum = 0;
        int n = 0;
        for (std::size_t i = perf_.size() > 60 ? perf_.size() - 60 : 0; i < perf_.size(); ++i)
            if (const auto v = field(perf_[i])) sum += *v, ++n;
        return n >= 5 ? Value(sum / n) : Value();
    };
    Value latest;
    if (!perf_.empty()) {
        const auto& s = perf_.back();
        latest = obj({{"at", static_cast<double>(s.at)}, {"system_cpu", opt(s.system_cpu)}, {"memory_used", opt(s.system_memory_used)},
                      {"memory_total", opt(s.system_memory_total)}, {"gpu", opt(s.gpu_util)}, {"gpu_memory", opt(s.gpu_memory)},
                      {"game_pid", s.game_pid ? Value(static_cast<std::int64_t>(s.game_pid)) : Value()}, {"game_cpu", opt(s.game_cpu)},
                      {"game_memory", opt(s.game_memory)}, {"game_gpu", opt(s.game_gpu)}, {"game_gpu_memory", opt(s.game_gpu_memory)}});
    }
    const InstallProfile* p = nullptr;
    const std::string id = conn_install_.empty() || conn_.state == "idle" || conn_.state == "failed" ? active_install_ : conn_install_;
    for (const auto& i : installs_)
        if (i.id == id) p = &i;
    const Server* srv = nullptr;
    for (const auto& s : servers_)
        if (s.id == conn_.server_id) srv = &s;
    const bool live = conn_.state == "connected";
    const bool joining = conn_.state == "launching" || conn_.state == "handshaking";
    const auto* kind = p ? host_kind(p->host) : nullptr;
    const gfx::Preset* preset = p ? gfx::find_preset(gfx_, p->graphics_preset.empty() ? gfx_.default_preset : p->graphics_preset) : nullptr;
    const Value session = obj({{"state", conn_.state}, {"detail", without_address(conn_.detail)}, {"readiness", runtime_phase_},
                               {"server", live || joining ? Value(conn_.server_name) : Value()},
                               {"players", srv && srv->players ? Value(*srv->players) : Value()},
                               {"max_players", srv && srv->max_players ? Value(srv->max_players) : Value()},
                               {"ping_ms", srv && srv->ping_ms ? Value(*srv->ping_ms) : Value()},
                               {"ping_checked_at", srv ? Value(srv->checked_at) : Value()},
                               {"duration_s", live ? Value(static_cast<std::int64_t>(
                                                         std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - conn_.connected).count()))
                                                   : Value()},
                               {"install", p ? Value(p->name) : Value()},
                               {"host", kind ? Value(std::string(kind->label)) : Value()},
                               {"version", p ? Value(host_version(*p)) : Value()},
                               {"preset", preset ? Value(preset->name) : Value()}});
    const std::string frames = "Larp and VODKA draw frame timing only in their own in-game panel (F9) and offer no interface to read it, so SixM does not show a number it cannot measure.";
    const std::string net = is_runtime_package() ? "The runtime controller does not report this to the launcher yet."
                                                 : "This diagnostic launcher's synthetic client does not report this.";
    std::int64_t visible = 0;
    for (const auto& [eid, seen] : conn_.remotes)
        if (Clock::now() - seen < std::chrono::seconds(2)) ++visible;
    const bool remotes_known = !is_runtime_package() && live;
    const Value unavailable = obj({{"fps", frames}, {"frame_time", frames}, {"lows", frames}, {"packet_loss", net},
                                   {"streamed_entities", net}, {"streamed_vehicles", net},
                                   {"streamed_players", remotes_known ? Value() : Value(net)}});
    return obj({{"sampling", Clock::now() < perf_until_}, {"latest", latest}, {"history", history},
                {"average", obj({{"system_cpu", average([](const Sample& s) { return s.system_cpu; })},
                                 {"gpu", average([](const Sample& s) { return s.gpu_util; })},
                                 {"game_cpu", average([](const Sample& s) { return s.game_cpu; })},
                                 {"game_gpu", average([](const Sample& s) { return s.game_gpu; })}})},
                {"session", session}, {"unavailable", unavailable},
                {"streamed_players", remotes_known ? Value(visible) : Value()}});
}

bool Backend::register_b011_methods() {
    bool ok = true;
    auto reg = [&](const char* name, const char* schema, ui::MethodHandler h) {
        ui::MethodOptions o;
        if (schema) o.params = ui::Schema::compile_text(schema).value();
        ok = host_.register_method(name, o, guard_method(name, std::move(h))).ok() && ok;
    };
    using ui::RequestInfo;
    using ui::Responder;

    // Graphics preferences: presets, host and installation overrides, and writing them to a host.
    reg("launcher.graphics", R"({"type":"object","required":["action"],"additionalProperties":false,"properties":{
        "action":{"enum":["state","save","apply","rollback","assign","preset_create","preset_rename","preset_duplicate",
                          "preset_delete","preset_default","preset_export","reset_store","gpu"]},
        "gpu":{"type":"string","maxLength":40},
        "install":{"type":"string","maxLength":24},"preset":{"type":"string","maxLength":24},
        "scope":{"enum":["preset","host","install"]},"values":{"type":"object"},"apply":{"type":"boolean"},
        "name":{"type":"string","maxLength":120}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string action = p.get_string("action");
            InstallProfile* install = find_install(p.get_string("install", active_install_));
            const auto reply = [&](Value extra = Value()) {
                Value v = graphics_state(install);
                if (!extra.is_null()) v.set("result", std::move(extra));
                r.resolve(std::move(v));
            };
            const auto store_changed = [&]() -> bool {
                if (gfx_.read_only) {
                    r.reject("read_only", "Your graphics preferences file could not be read (" + gfx_.load_error + "). Reset it on the Graphics page first.");
                    return false;
                }
                if (!gfx::save(gfx_, profile_dir_ / L"graphics.json")) {
                    r.reject("save_failed", "Could not save your graphics preferences.");
                    return false;
                }
                return true;
            };
            const auto touch = [&](const std::function<bool(const InstallProfile&)>& affected) {
                for (auto& i : installs_)
                    if (affected(i)) i.graphics_pending = true;
                save();
            };
            if (action == "state") {
                gpus_listed_ = false; // the page was opened: list the cards (and Windows' order) again
                return reply();
            }
            if (action == "gpu") {
                // 0.2.41: the graphics card for this installation's prepared copy. Only while the game is closed.
                if (!install) return void(r.reject("not_found", "Select an installation first."));
                gpus_listed_ = false;
                const std::string choice = p.get_string("gpu");
                const gpu::Gpu* card = gpu::find(gpus(), choice);
                if (choice != gpu::kAutomatic && !card) return void(r.reject("not_found", "That graphics card is not in this PC."));
                std::string why;
                if (!gpu_writable(*install, why)) return void(r.reject("apply_failed", why));
                const std::string previous = install->gpu;
                install->gpu = choice;
                if (!apply_gpu(*install, why)) {
                    install->gpu = previous;
                    return void(r.reject("apply_failed", why));
                }
                save();
                log("graphics", install->name + ": graphics card " + (card ? card->name : std::string("Automatic")) + " (applies next start)");
                return reply(obj({{"gpu_applied", true}}));
            }
            if (action == "reset_store") {
                if (!gfx_.read_only) return reply();
                std::error_code ec;
                const auto file = profile_dir_ / L"graphics.json";
                fs::rename(file, profile_dir_ / (L"graphics.json.invalid-" + std::to_wstring(unix_ms())), ec);
                if (ec) return void(r.reject("save_failed", "Could not move the unreadable graphics.json aside."));
                gfx::load(gfx_, file);
                log("graphics", "unreadable graphics.json moved aside; preferences reset");
                return reply();
            }
            if (action == "save") {
                gfx::Values values;
                std::string error;
                const Value* given = p.find("values");
                if (!gfx::parse_values(given ? *given : Value::object(), values, error)) return void(r.reject("invalid_values", error));
                const std::string scope = p.get_string("scope");
                if (scope == "install") {
                    if (!install) return void(r.reject("not_found", "Select an installation first."));
                    install->graphics_overrides = values;
                    install->graphics_pending = true;
                    save();
                } else if (scope == "host") {
                    if (!install) return void(r.reject("not_found", "Select an installation first."));
                    if (gfx_.read_only) return void(r.reject("read_only", "Reset your graphics preferences first."));
                    if (values.empty()) gfx_.host_overrides.erase(install->host);
                    else gfx_.host_overrides[install->host] = values;
                    if (!store_changed()) return;
                    const std::string host = install->host;
                    touch([&](const InstallProfile& i) { return i.host == host; });
                } else {
                    gfx::Preset* preset = gfx::find_preset(gfx_, p.get_string("preset"));
                    if (!preset) return void(r.reject("not_found", "No such preset."));
                    if (preset->builtin) return void(r.reject("builtin_preset", "Built-in presets cannot be changed. Save your changes as a new preset."));
                    preset->values = values;
                    if (!store_changed()) return;
                    const std::string id = preset->id;
                    touch([&](const InstallProfile& i) { return (i.graphics_preset.empty() ? gfx_.default_preset : i.graphics_preset) == id; });
                }
                if (!p.get_bool("apply") || !install) return reply();
                Value report;
                if (!apply_graphics(*install, report, error)) return reply(obj({{"applied", false}, {"error", error}}));
                return reply(obj({{"applied", true}, {"report", report}}));
            }
            if (action == "apply") {
                if (!install) return void(r.reject("not_found", "Select an installation first."));
                Value report;
                std::string error;
                if (!apply_graphics(*install, report, error)) return void(r.reject("apply_failed", error));
                return reply(obj({{"applied", true}, {"report", report}}));
            }
            if (action == "rollback") {
                if (!install) return void(r.reject("not_found", "Select an installation first."));
                std::string why;
                if (!graphics_writable(*install, why)) return void(r.reject("apply_failed", why));
                Value report;
                std::string error;
                if (!gfx::rollback(graphics_target(*install), report, error)) return void(r.reject("rollback_failed", error));
                install->graphics_pending = false; // Restore stays in effect until the user applies or changes preferences.
                save();
                log("graphics", install->name + ": restored the settings files as they were before SixM changed them");
                return reply(obj({{"rolled_back", true}, {"report", report}}));
            }
            if (action == "assign") {
                if (!install) return void(r.reject("not_found", "Select an installation first."));
                const std::string id = p.get_string("preset");
                if (!id.empty() && !gfx::find_preset(gfx_, id)) return void(r.reject("not_found", "No such preset."));
                install->graphics_preset = id;
                install->graphics_pending = true;
                save();
                emit("launcher.installation", install_state_json());
                return reply();
            }
            // Presets: the built-ins are fixed; the user's own are named, copied, deleted and exported.
            const auto unique_name = [&](std::string name) {
                const std::string base = name;
                for (int n = 2; n < 100 && std::any_of(gfx_.presets.begin(), gfx_.presets.end(), [&](const gfx::Preset& x) { return x.name == name; }); ++n)
                    name = gfx::clean_name(base.substr(0, 34) + " (" + std::to_string(n) + ")");
                return name;
            };
            const auto add_preset = [&](std::string name, gfx::Values values) -> std::string {
                if (std::count_if(gfx_.presets.begin(), gfx_.presets.end(), [](const gfx::Preset& x) { return !x.builtin; }) >= 32) {
                    r.reject("limit_exceeded", "At most 32 presets of your own.");
                    return {};
                }
                if (gfx_.read_only) {
                    r.reject("read_only", "Reset your graphics preferences first.");
                    return {};
                }
                gfx::Preset n;
                n.id = "custom-" + std::to_string(gfx_.next_custom++);
                n.name = unique_name(std::move(name));
                n.values = std::move(values);
                gfx_.presets.push_back(std::move(n));
                return gfx_.presets.back().id;
            };
            if (action == "preset_create") {
                const std::string name = gfx::clean_name(p.get_string("name"));
                if (name.empty()) return void(r.reject("invalid_name", "Give the preset a name."));
                gfx::Values values;
                std::string error;
                if (const Value* v = p.find("values"); v && !gfx::parse_values(*v, values, error)) return void(r.reject("invalid_values", error));
                const std::string id = add_preset(name, values);
                if (id.empty() || !store_changed()) return;
                if (install && p.get_bool("apply")) { // "Save as new preset": the installation it came from uses it
                    install->graphics_preset = id;
                    install->graphics_pending = true;
                    save();
                }
                return reply(obj({{"preset", id}}));
            }
            gfx::Preset* preset = gfx::find_preset(gfx_, p.get_string("preset"));
            if (!preset) return void(r.reject("not_found", "No such preset."));
            if (action == "preset_rename") {
                if (preset->builtin) return void(r.reject("builtin_preset", "Built-in presets keep their names."));
                const std::string name = gfx::clean_name(p.get_string("name"));
                if (name.empty()) return void(r.reject("invalid_name", "Give the preset a name."));
                if (name != preset->name) preset->name = unique_name(name);
                if (!store_changed()) return;
                return reply();
            }
            if (action == "preset_duplicate") {
                const auto values = preset->values;
                const std::string id = add_preset(preset->name + " copy", values);
                if (id.empty() || !store_changed()) return;
                return reply(obj({{"preset", id}}));
            }
            if (action == "preset_delete") {
                if (preset->builtin) return void(r.reject("builtin_preset", "Built-in presets cannot be deleted."));
                if (gfx_.read_only) return void(r.reject("read_only", "Reset your graphics preferences first."));
                const std::string id = preset->id;
                gfx_.presets.erase(std::remove_if(gfx_.presets.begin(), gfx_.presets.end(), [&](const gfx::Preset& x) { return x.id == id; }),
                                   gfx_.presets.end());
                if (gfx_.default_preset == id) gfx_.default_preset = "host-default";
                if (!store_changed()) return;
                for (auto& i : installs_)
                    if (i.graphics_preset == id) i.graphics_preset.clear(), i.graphics_pending = true;
                save();
                return reply();
            }
            if (action == "preset_default") {
                gfx_.default_preset = preset->id;
                if (!store_changed()) return;
                touch([](const InstallProfile& i) { return i.graphics_preset.empty(); });
                return reply();
            }
            if (action == "preset_export") {
                const std::string text = gfx::export_preset(*preset);
                if (selftest_) return reply(obj({{"text", text}}));
                const auto file = file_dialog(window_, true, L"Export graphics preset", (file_name(preset->name) + L".json").c_str());
                if (!file) return reply(obj({{"cancelled", true}}));
                std::string error;
                if (!gfx::atomic_write(*file, text, error)) return void(r.reject("export_failed", error));
                return reply(obj({{"exported", mask_path(utf8(*file))}}));
            }
            r.reject("bad_action", "unknown action");
        });

    // Importing a preset: a JSON file the user picks (the self-test passes its text instead).
    reg("launcher.graphics_import", R"({"type":"object","additionalProperties":false,"properties":{"text":{"type":"string","maxLength":65536}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            if (gfx_.read_only) return void(r.reject("read_only", "Reset your graphics preferences first."));
            std::string text;
            if (selftest_ && p.find("text")) text = p.get_string("text");
            else {
                const auto file = file_dialog(window_, false, L"Import graphics preset", nullptr);
                if (!file) return void(r.resolve(obj({{"cancelled", true}})));
                std::ifstream f(*file, std::ios::binary);
                text.resize(65537);
                f.read(text.data(), static_cast<std::streamsize>(text.size()));
                text.resize(static_cast<std::size_t>(f.gcount()));
            }
            std::string error;
            auto preset = gfx::parse_preset_file(text, error);
            if (!preset) return void(r.reject("invalid_preset", error));
            if (std::count_if(gfx_.presets.begin(), gfx_.presets.end(), [](const gfx::Preset& x) { return !x.builtin; }) >= 32)
                return void(r.reject("limit_exceeded", "At most 32 presets of your own."));
            preset->id = "custom-" + std::to_string(gfx_.next_custom++);
            std::string name = preset->name;
            for (int n = 2; n < 100 && std::any_of(gfx_.presets.begin(), gfx_.presets.end(), [&](const gfx::Preset& x) { return x.name == name; }); ++n)
                name = gfx::clean_name(preset->name.substr(0, 34) + " (" + std::to_string(n) + ")");
            preset->name = name;
            const std::string id = preset->id;
            gfx_.presets.push_back(std::move(*preset));
            if (!gfx::save(gfx_, profile_dir_ / L"graphics.json")) return void(r.reject("save_failed", "Could not save your graphics preferences."));
            log("graphics", "imported preset " + name);
            Value v = graphics_state(find_install(active_install_));
            v.set("result", obj({{"preset", id}}));
            r.resolve(std::move(v));
        });

    // Hardware: detected on a worker the first time it is asked for, again on request. Local only.
    reg("launcher.hardware", R"({"type":"object","additionalProperties":false,"properties":{"refresh":{"type":"boolean"}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            if (hw_detected_ && !p.get_bool("refresh")) return void(r.resolve(gfx::hardware_json(hw_)));
            auto alive = alive_;
            run_task([this, alive, r] {
                const gfx::Hardware hw = detect_hardware();
                ui_post(alive, "hardware detection", [this, alive, r, hw] {
                    if (!alive->load()) return;
                    hw_ = hw;
                    hw_detected_ = true;
                    r.resolve(gfx::hardware_json(hw_));
                });
            });
        });

    // Performance: sampled about once a second while the page holds a lease (watch), never otherwise.
    reg("launcher.performance", R"({"type":"object","required":["action"],"additionalProperties":false,"properties":{
        "action":{"enum":["watch","stop","state"]}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string action = p.get_string("action");
            if (action == "watch") {
                perf_until_ = Clock::now() + std::chrono::seconds(6);
                sample_performance();
            } else if (action == "stop") {
                perf_until_ = {};
            }
            r.resolve(performance_json());
        });

    // Folders that belong to an installation: opened in Explorer, never run.
    reg("launcher.installation_folder", R"({"type":"object","required":["id","which"],"additionalProperties":false,"properties":{
        "id":{"type":"string","maxLength":24},"which":{"enum":["host","game","prepared","logs","backups"]}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const InstallProfile* ip = find_install(p.get_string("id"));
            if (!ip) return void(r.reject("not_found", "No such installation."));
            const std::string which = p.get_string("which");
            const fs::path prepared = hosts_root() / wide(ip->id);
            fs::path dir = which == "host" ? fs::path(ip->host_dir)
                         : which == "game" ? fs::path(ip->game_dir)
                         : which == "prepared" ? prepared
                         : which == "backups" ? profile_dir_ / L"graphics" / wide(ip->id) / L"backups"
                                              : prepared / L"diagnostics";
            const std::string there = (which == "game" ? game_facts(*ip) : host_facts(*ip)).report.get_string("state");
            if (which != "prepared" && which != "backups" && (there == "checking" || there == "unreachable"))
                return void(r.reject("folder_unreachable", "SixM cannot reach that folder. Check that its drive or network share is connected."));
            if (which == "logs" && !plain_directory(dir) && !ip->host_dir.empty()) dir = fs::path(ip->host_dir).parent_path() / L"diagnostics";
            if (dir.empty() || !plain_directory(dir)) return void(r.reject("not_found", "That folder does not exist yet."));
            ShellExecuteW(window_, L"explore", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            r.resolve(obj({{"opened", true}}));
        });

    // A diagnostic report the user saves and shares: versions, hardware, installations, graphics and the
    // launcher log, with folders shown relative to %USERPROFILE%. No account details, keys or tokens.
    reg("launcher.diagnostics_export", nullptr, [this](const RequestInfo&, const Value&, Responder r) {
        Value installs = Value::array();
        for (const auto& i : installs_) {
            const Value& host = host_facts(i).report;
            installs.push(obj({{"id", i.id}, {"name", i.name}, {"host", i.host}, {"version", host.get_string("version")},
                               {"host_dir", mask_path(utf8(i.host_dir))}, {"game_dir", mask_path(utf8(i.game_dir))},
                               {"multiplayer", multiplayer_status(i)}, {"graphics_preset", i.graphics_preset},
                               {"graphics_overrides", gfx::values_json(i.graphics_overrides)}, {"last_launch", i.last_launch}}));
        }
        Value lines = Value::array();
        const std::size_t from = log_.size() > 200 ? log_.size() - 200 : 0;
        for (std::size_t i = from; i < log_.size(); ++i)
            lines.push(obj({{"at", log_[i].at}, {"source", log_[i].source},
                            // Account lines name the player: the report leaves them out.
                            {"text", log_[i].source == "account" ? std::string("(account line omitted)") : mask_path(log_[i].text)}}));
        Value graphics = graphics_state(find_install(active_install_));
        graphics.set("store", Value()); // presets are the user's; the effective values below are enough
        const Value doc = obj({{"report", "sixm.launcher-diagnostics.v1"}, {"created", static_cast<double>(unix_ms())},
                               {"launcher", launcher_version}, {"runtime", runtime_info(exe_dir_, launcher_version)},
                               {"runtime_package", is_runtime_package()}, {"runtime_trusted", runtime_trusted_},
                               {"hardware", hw_detected_ ? gfx::hardware_json(hw_) : Value()}, {"installations", installs},
                               {"active_installation", active_install_}, {"graphics", graphics},
                               {"mods", obj({{"preset", mods::preset_for(mods_, active_install_)}, {"library", static_cast<int>(mods_.records.size())},
                                             {"native_staging", mods::native_staging_enabled()}, {"last_session", mods_session_}})},
                               {"connection", obj({{"state", conn_.state}, {"detail", without_address(conn_.detail)}, {"last_error", without_address(conn_.last_error)}})},
                               {"log", lines}});
        const std::string text = ui::json::serialize(doc);
        if (selftest_) return void(r.resolve(obj({{"text", text}})));
        const auto file = file_dialog(window_, true, L"Save a diagnostic report", L"sixm-diagnostics.json");
        if (!file) return void(r.resolve(obj({{"cancelled", true}})));
        std::string error;
        if (!gfx::atomic_write(*file, text, error)) return void(r.reject("export_failed", error));
        r.resolve(obj({{"exported", mask_path(utf8(*file))}}));
    });

    // Self-test only: stage the prepared-host fixture into the temporary profile, and simulate states.
    if (selftest_) {
        reg("launcher.selftest_stage", R"({"type":"object","required":["kind"],"additionalProperties":false,"properties":{
            "kind":{"enum":["larp","vodka","releases","hardware_unknown","hardware_amd","game_running","read_settings","corrupt_settings","exists","server_status","fault","lost_exit","folders_silent"]},
            "id":{"type":"string","maxLength":24},"on":{"type":"boolean"},"path":{"type":"string","maxLength":1024},"status":{"type":"object"}}})",
            [this](const RequestInfo&, const Value& p, Responder r) {
                const std::string kind = p.get_string("kind");
                if (kind == "folders_silent") {
                    // The player's folders stop answering (a dead network drive), with the times cut short; off: they answer.
                    const bool on = p.get_bool("on");
                    folder_silent_ = on ? std::chrono::milliseconds(2500) : std::chrono::milliseconds(8000);
                    folder_reply_ = std::chrono::milliseconds(on ? 250 : 5000);
                    folder_work_->hold = on;
                    return void(r.resolve(obj({{"silent", on}})));
                }
                for (const auto& install : installs_) folders_forget(install.id); // whatever is staged is looked at anew
                if (kind == "fault") {
                    // Out of memory as on 2026-12-16: once in work handed back to the UI thread, once in this request.
                    // Both must end only their own step (launcher.fault twice, this request out_of_memory).
                    ui_post(alive_, "the self-test", [] { throw std::bad_alloc(); });
                    throw std::bad_alloc();
                }
                if (kind == "lost_exit") {
                    // A game client whose exit cannot be posted to the UI thread (out of memory): the launcher must
                    // still learn it ended (Child::redeliver_exit from tick_once). A stand-in child that exits at once.
                    if (client_) return void(r.reject("busy", "A client is running."));
                    wchar_t system[MAX_PATH]{};
                    const auto n = GetSystemDirectoryW(system, MAX_PATH);
                    if (!n || n >= MAX_PATH) return void(r.reject("unavailable", "No system folder."));
                    selftest_lose_exit_ = true;
                    std::string error;
                    if (!start_process(fs::path(system) / L"cmd.exe", L"/d /c exit 0", error)) {
                        selftest_lose_exit_ = false;
                        return void(r.reject("launch_failed", error));
                    }
                    return void(r.resolve(obj({{"started", true}})));
                }
                if (kind == "releases") {
                    // The release table from a file (as the packaged launcher reads SixM's), or back to the built-in one.
                    releases() = Releases{};
                    if (!p.get_string("path").empty()) load_releases(fs::path(wide(p.get_string("path"))));
                    Value vodka = Value::array();
                    for (const auto& [commit, version] : releases().vodka) vodka.push(version);
                    return void(r.resolve(obj({{"larp", str_list(releases().larp)}, {"vodka", vodka}, {"source", releases().source}})));
                }
                if (kind == "hardware_unknown") {
                    hw_ = gfx::Hardware{};
                    hw_detected_ = true;
                } else if (kind == "hardware_amd") {
                    hw_ = gfx::Hardware{};
                    hw_.known = true;
                    hw_.gpu = "Fixture Radeon";
                    hw_.gpu_vendor = "amd";
                    hw_detected_ = true;
                } else if (kind == "game_running") {
                    selftest_game_running_ = p.get_bool("on");
                } else if (kind == "exists") {
                    // Only inside the temporary self-test profile or the fixtures beside the launcher.
                    const fs::path path = wide(p.get_string("path"));
                    const auto inside = [&](const fs::path& root) {
                        const auto rel = path.lexically_normal().lexically_relative(root.lexically_normal());
                        return !rel.empty() && rel.native().rfind(L"..", 0) != 0;
                    };
                    if (!inside(profile_dir_) && !inside(exe_dir_ / L"launcher_fixtures")) return void(r.reject("bad_path", "outside the self-test"));
                    std::error_code ec;
                    return void(r.resolve(obj({{"exists", fs::exists(path, ec)}})));
                } else if (kind == "server_status") {
                    if (!find(p.get_string("id"))) return void(r.reject("not_found", "No such server."));
                    apply_status(p.get_string("id"), *p.find("status"));
                    return void(r.resolve(server_json(*find(p.get_string("id")))));
                } else if (kind == "read_settings" || kind == "corrupt_settings") {
                    InstallProfile* ip = find_install(p.get_string("id"));
                    if (!ip) return void(r.reject("not_found", "No such installation."));
                    const gfx::Target t = graphics_target(*ip);
                    if (kind == "corrupt_settings") {
                        std::ofstream(t.settings_ini, std::ios::binary | std::ios::app).write("\0\0bad", 5);
                        return void(r.resolve(obj({{"corrupted", true}})));
                    }
                    return void(r.resolve(obj({{"settings", read_small(t.settings_ini)}, {"options", read_small(t.options_ini)},
                                               {"launch_env", read_small(t.launch_env)}})));
                } else {
                    InstallProfile* ip = find_install(p.get_string("id"));
                    if (!ip) return void(r.reject("not_found", "No such installation."));
                    const fs::path fixture = exe_dir_ / L"launcher_fixtures/prepared";
                    const fs::path root = hosts_root() / wide(ip->id);
                    std::error_code ec;
                    fs::remove_all(root, ec); // inside the temporary self-test profile only
                    fs::create_directories(root, ec);
                    fs::copy(fixture / L"Larp", root / L"Larp", fs::copy_options::recursive, ec);
                    if (ec) return void(r.reject("stage_failed", ec.message()));
                    ip->game_dir = (exe_dir_ / L"launcher_fixtures/game").wstring();
                    Value marker = obj({{"schema", 1}, {"archive_sha256", std::string(64, 'a')},
                                        {"save_host", utf8((fixture / L"Larp").wstring())}, {"game", utf8(ip->game_dir)}});
                    if (kind == "vodka") {
                        // A prepared VODKA 0.7.3 copy (SixM Prepare-FreeroamHost.ps1 -HostId vodka): bin\vodka.exe with its
                        // release build ID and the Agility runtime beside it, mods, data and cache as for Larp.
                        fs::remove(root / L"Larp/bin/larp.exe", ec);
                        fs::remove(root / L"Larp/BUILD.txt", ec);
                        std::ofstream(root / L"Larp/bin/vodka.exe", std::ios::binary) << "MZ fixture VODKA-BUILD-ID:8ae22b02f19c-20261214120000;";
                        fs::create_directories(root / L"Larp/bin/D3D12", ec);
                        std::ofstream(root / L"Larp/bin/D3D12/D3D12Core.dll", std::ios::binary) << "fixture";
                        marker.set("host", "vodka");
                        marker.set("host_version", "0.7.3");
                    }
                    std::string error;
                    if (!gfx::atomic_write(root / L"sixm-host-profile.json", ui::json::serialize(marker), error))
                        return void(r.reject("stage_failed", error));
                    ip->host = kind == "vodka" ? "vodka" : "larp";
                    ip->host_dir = (root / L"Larp").wstring();
                    save();
                }
                r.resolve(obj({{"staged", kind}}));
            });
    }
    return ok;
}

// ---- C017: local mod library, presets and server modification policies -------------------------------
// Nothing here runs a package. Imports are copied into the profile and inspected; presets name packages by
// hash; a server's advertised policy is checked before Join; native extensions are not staged (see mods.hpp).

fs::path Backend::mods_store() const { return profile_dir_ / L"mods" / L"store"; }

mods::Target Backend::mods_target(const InstallProfile* p) const {
    mods::Target t;
    if (!p) return t;
    t.install_id = p->id;
    t.host = p->host;
    t.host_version = host_version(*p);
    return t;
}

bool Backend::save_mods() { return mods::save(mods_, profile_dir_ / L"mods" / L"library.json"); }

namespace {
bool defender_active() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return false;
    bool running = false;
    if (SC_HANDLE svc = OpenServiceW(scm, L"WinDefend", SERVICE_QUERY_STATUS)) {
        SERVICE_STATUS st{};
        running = QueryServiceStatus(svc, &st) && st.dwCurrentState == SERVICE_RUNNING;
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
    return running;
}
fs::path defender_cli() {
    wchar_t pf[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH)) return {};
    const fs::path p = fs::path(pf) / L"Windows Defender" / L"MpCmdRun.exe";
    std::error_code ec;
    return fs::is_regular_file(p, ec) ? p : fs::path();
}
} // namespace

Value Backend::mods_state(const InstallProfile* p) const {
    const mods::Target t = mods_target(p);
    Value records = Value::array();
    for (const auto& r : mods_.records) records.push(mods::record_json(r, t, mods_));
    Value presets = Value::array();
    for (const auto& pr : mods_.presets) {
        Value v = mods::preset_json(pr);
        v.set("check", mods::preset_check(mods_, pr, t));
        int installs = 0;
        for (const auto& i : installs_)
            if (mods::preset_for(mods_, i.id) == pr.id) ++installs;
        v.set("installs", installs);
        presets.push(std::move(v));
    }
    Value states = Value::array();
    for (const auto& [k, l] : mods::compat_states()) states.push(obj({{"id", k}, {"label", l}}));
    Value installs = Value::array();
    for (const auto& i : installs_)
        installs.push(obj({{"id", i.id}, {"name", i.name}, {"host", i.host}, {"preset", mods::preset_for(mods_, i.id)},
                           {"own", mods_.assignments.count(i.id) > 0}}));
    const bool av = defender_active() && !defender_cli().empty();
    return obj({{"records", records}, {"presets", presets}, {"states", states}, {"installs", installs},
                {"install", p ? Value(p->id) : Value()}, {"target", obj({{"host", t.host}, {"version", t.host_version}})},
                {"active_preset", mods::preset_for(mods_, p ? p->id : std::string())}, {"default_preset", mods_.default_preset},
                {"read_only", mods_.read_only}, {"load_error", mods_.load_error}, {"native_staging", mods::native_staging_enabled()},
                {"session", mods_session_}, {"scanner", av ? Value("Microsoft Defender") : Value()},
                {"formats", Value::array().push(".sixmod").push(".zip").push("folder").push(".asi").push(".dll").push("configuration file")}});
}

mods::SessionTarget Backend::mods_session_target(const InstallProfile& install, const fs::path& host) const {
    mods::SessionTarget t;
    t.mods_dir = vicehook_dir(host); // larp-amd: plugins beside ViceHook, which loads them
    t.record = profile_dir_ / L"mods" / (L"session-" + wide(install.id) + L".json");
    t.protected_names = {"vicehook.dll", "vicehook.remotepeds", "sixm-larp-callback.asi", "sixm-larp.dll", "sixmmenu.asi"};
    return t;
}

void Backend::cleanup_mods_session() {
    const InstallProfile* install = find_install(conn_install_.empty() ? active_install_ : conn_install_);
    if (!install || install->host_dir.empty()) return;
    std::error_code ec;
    const auto host = fs::canonical(install->host_dir, ec);
    if (ec) return;
    std::string error;
    const Value report = mods::cleanup(mods_session_target(*install, host), error);
    if (!report.find("removed")->as_array().empty() || !report.find("kept")->as_array().empty())
        log("mods", "session ended: removed " + std::to_string(report.find("removed")->as_array().size()) + " staged file(s)" +
                        (report.find("kept")->as_array().empty() ? "" : ", left " + std::to_string(report.find("kept")->as_array().size())));
    if (mods_session_.is_object()) mods_session_.set("cleanup", report);
}

Value Backend::prepare_mods_session(const InstallProfile& install, const Server& s, const fs::path& host) {
    const mods::SessionTarget target = mods_session_target(install, host);
    std::string error;
    // Whatever an earlier session left is removed first, so a clean join is clean.
    const Value cleaned = mods::cleanup(target, error);
    if (!error.empty() || cleaned.get_bool("unexpected_native")) {
        mods_session_ = obj({{"state", "prohibited"}, {"cleanup", cleaned},
                             {"summary", error.empty() ? "Unrecognised executable content in the prepared host. Repair the installation before joining." : error}});
        return mods_session_;
    }
    std::string preset_id = mods_session_preset_;
    const std::vector<std::string> exclude = std::move(mods_session_exclude_);
    mods_session_preset_.clear();
    mods_session_exclude_.clear();
    bool temporary = !preset_id.empty() && mods::find_preset(mods_, preset_id);
    if (!temporary) preset_id = mods::preset_for(mods_, install.id);
    const mods::Preset* saved_preset = mods::find_preset(mods_, preset_id);
    if (!saved_preset) saved_preset = mods::find_preset(mods_, "clean");
    // A session copy: the saved preset is never changed by a join.
    mods::Preset session = *saved_preset;
    const auto before = session.items.size();
    session.items.erase(std::remove_if(session.items.begin(), session.items.end(),
                                       [&](const mods::Preset::Item& i) { return std::find(exclude.begin(), exclude.end(), i.lid) != exclude.end(); }),
                        session.items.end());
    if (session.items.size() != before) temporary = true;
    const mods::Preset* preset = &session;
    const Value check = mods::policy_check(mods_, *preset, s.mod_policy);
    Value report = obj({{"server", s.name}, {"preset", preset->id}, {"preset_name", preset->name}, {"temporary", temporary},
                        {"excluded", static_cast<int>(before - session.items.size())},
                        {"policy", mods::policy_json(s.mod_policy)}, {"check", check}, {"cleanup", cleaned}, {"at", unix_ms()}});
    if (check.get_string("state") == "prohibited") {
        report.set("state", "prohibited");
        report.set("summary", "Your mod preset \"" + preset->name + "\" is not permitted on " + s.name + ". " + check.get_string("summary") +
                                  " Choose a compatible preset or Clean Multiplayer.");
        mods_session_ = report;
        log("mods", "Join refused: preset " + preset->id + " not permitted by the server's policy");
        return report;
    }
    const Value prepared = mods::prepare(mods_, *preset, mods_target(&install), s.mod_policy, target, mods_store(), error);
    report.set("state", prepared.get_bool("ok") ? "ok" : "prohibited");
    if (!prepared.get_bool("ok")) report.set("summary", error.empty() ? "Could not safely prepare the mod preset." : error);
    report.set("prepared", prepared);
    if (!error.empty()) report.set("error", error);
    mods_session_ = report;
    if (!preset->items.empty())
        log("mods", "preset " + preset->id + ": " + std::to_string(prepared.find("staged")->as_array().size()) + " staged, " +
                        std::to_string(prepared.find("skipped")->as_array().size()) + " not prepared");
    return report;
}

bool Backend::register_c017_methods() {
    bool ok = true;
    auto reg = [&](const char* name, const char* schema, ui::MethodHandler h) {
        ui::MethodOptions o;
        if (schema) o.params = ui::Schema::compile_text(schema).value();
        ok = host_.register_method(name, o, guard_method(name, std::move(h))).ok() && ok;
    };
    using ui::RequestInfo;
    using ui::Responder;

    reg("launcher.mods", R"({"type":"object","required":["action"],"additionalProperties":false,"properties":{
        "action":{"enum":["state","scan_folder","import","revalidate","remove","approve","unapprove","scan",
                          "open_location","open_source","check","reset_store",
                          "preset_create","preset_rename","preset_duplicate","preset_delete","preset_default","preset_assign",
                          "preset_add","preset_remove","preset_export","preset_import",
                          "selftest_native","selftest_prepare","selftest_cleanup"]},
        "lid":{"type":"string","maxLength":24},"preset":{"type":"string","maxLength":24},"install":{"type":"string","maxLength":24},
        "server":{"type":"string","maxLength":40},"name":{"type":"string","maxLength":120},"path":{"type":"string","maxLength":1024},
        "text":{"type":"string","maxLength":65536},"acknowledge":{"type":"boolean"},"on":{"type":"boolean"}}})",
        [this](const RequestInfo&, const Value& p, Responder r) {
            const std::string action = p.get_string("action");
            InstallProfile* install = find_install(p.get_string("install", active_install_));
            const auto reply = [&](Value extra = Value()) {
                Value v = mods_state(install);
                if (!extra.is_null()) v.set("result", std::move(extra));
                r.resolve(std::move(v));
            };
            const auto saved = [&]() -> bool {
                if (mods_.read_only) {
                    r.reject("read_only", "Your mod library file could not be read (" + mods_.load_error + "). Reset it on the Mods page first.");
                    return false;
                }
                if (!save_mods()) {
                    r.reject("save_failed", "Could not save your mod library.");
                    return false;
                }
                return true;
            };
            if (action == "state") return reply();
            if (action == "reset_store") {
                if (!mods_.read_only) return reply();
                std::error_code ec;
                const auto file = profile_dir_ / L"mods" / L"library.json";
                fs::rename(file, profile_dir_ / L"mods" / (L"library.json.invalid-" + std::to_wstring(unix_ms())), ec);
                if (ec) return void(r.reject("save_failed", "Could not move the unreadable library.json aside."));
                mods::load(mods_, file);
                log("mods", "unreadable library.json moved aside; mod library reset (stored copies kept)");
                return reply();
            }
            if (action == "scan_folder") {
                const fs::path folder = wide(p.get_string("path"));
                if (!folder.is_absolute()) return void(r.reject("bad_path", "Choose a folder."));
                return reply(obj({{"found", mods::scan_folder(folder)}}));
            }
            if (action == "import") {
                const fs::path source = wide(p.get_string("path"));
                if (!source.is_absolute()) return void(r.reject("bad_path", "Choose a file or folder."));
                if (mods_.read_only) return void(r.reject("read_only", "Reset your mod library first."));
                mods::Record rec;
                bool duplicate = false;
                std::string error;
                std::error_code ec;
                fs::create_directories(mods_store(), ec);
                if (!mods::import_package(mods_, source, mods_store(), unix_ms(), rec, duplicate, error))
                    return void(r.reject("import_failed", error));
                if (!duplicate && !saved()) return;
                log("mods", (duplicate ? "already in the library: " : "imported for inspection: ") + rec.lid + " (" + rec.security + ")");
                return reply(obj({{"lid", rec.lid}, {"duplicate", duplicate}, {"security", rec.security}}));
            }
            // Actions on presets.
            if (action.rfind("preset_", 0) == 0) {
                if (mods_.read_only) return void(r.reject("read_only", "Reset your mod library first."));
                const auto own = static_cast<int>(std::count_if(mods_.presets.begin(), mods_.presets.end(), [](const mods::Preset& x) { return !x.builtin; }));
                const auto unique_name = [&](std::string name) {
                    name = name.substr(0, 60);
                    const std::string base = name.substr(0, 52);
                    for (int n = 2; n < 100 && std::any_of(mods_.presets.begin(), mods_.presets.end(), [&](const mods::Preset& x) { return x.name == name; }); ++n)
                        name = base + " (" + std::to_string(n) + ")";
                    return name;
                };
                const auto add = [&](mods::Preset pr) {
                    pr.id = "custom-" + std::to_string(mods_.next_custom++);
                    pr.builtin = pr.locked = false;
                    pr.name = unique_name(pr.name);
                    mods_.presets.push_back(pr);
                    return pr.id;
                };
                if (action == "preset_create" || action == "preset_import") {
                    if (own >= 32) return void(r.reject("limit_exceeded", "At most 32 mod presets of your own."));
                    mods::Preset pr;
                    if (action == "preset_create") {
                        pr.name = p.get_string("name");
                        if (pr.name.empty() || pr.name.size() > 60) return void(r.reject("invalid_name", "Give the preset a name (at most 60 characters)."));
                    } else {
                        std::string text;
                        if (selftest_ && p.find("text")) text = p.get_string("text");
                        else {
                            const auto file = file_dialog(window_, false, L"Import a mod preset", nullptr);
                            if (!file) return void(r.resolve(obj({{"cancelled", true}})));
                            std::ifstream f(*file, std::ios::binary);
                            text.resize(65537);
                            f.read(text.data(), static_cast<std::streamsize>(text.size()));
                            text.resize(static_cast<std::size_t>(f.gcount()));
                        }
                        std::string error;
                        auto parsed = mods::parse_preset_file(text, error);
                        if (!parsed) return void(r.reject("invalid_preset", error));
                        pr = *parsed;
                    }
                    const std::string id = add(pr);
                    if (!saved()) return;
                    return reply(obj({{"preset", id}}));
                }
                mods::Preset* preset = mods::find_preset(mods_, p.get_string("preset"));
                if (!preset) return void(r.reject("not_found", "No such mod preset."));
                if (action == "preset_export") {
                    const std::string text = mods::export_preset(*preset);
                    if (selftest_) return reply(obj({{"text", text}}));
                    const auto file = file_dialog(window_, true, L"Export mod preset", (file_name(preset->name) + L".sixm-mods.json").c_str());
                    if (!file) return reply(obj({{"cancelled", true}}));
                    std::string error;
                    if (!gfx::atomic_write(*file, text, error)) return void(r.reject("export_failed", error));
                    return reply(obj({{"exported", mask_path(utf8(*file))}}));
                }
                if (action == "preset_duplicate") {
                    if (own >= 32) return void(r.reject("limit_exceeded", "At most 32 mod presets of your own."));
                    mods::Preset copy = *preset;
                    copy.name = preset->name + " copy";
                    const std::string id = add(copy);
                    if (!saved()) return;
                    return reply(obj({{"preset", id}}));
                }
                if (action == "preset_default") {
                    mods_.default_preset = preset->id;
                    if (!saved()) return;
                    return reply();
                }
                if (action == "preset_assign") {
                    if (!install) return void(r.reject("not_found", "Select an installation first."));
                    if (preset->id == mods_.default_preset) mods_.assignments.erase(install->id);
                    else mods_.assignments[install->id] = preset->id;
                    if (!saved()) return;
                    return reply();
                }
                if (preset->locked)
                    return void(r.reject("builtin_preset", "Clean Multiplayer always has no extensions. Duplicate a preset or create one to change it."));
                if (action == "preset_rename") {
                    const std::string name = p.get_string("name");
                    if (name.empty() || name.size() > 60) return void(r.reject("invalid_name", "Give the preset a name (at most 60 characters)."));
                    if (name != preset->name) preset->name = unique_name(name);
                    if (!saved()) return;
                    return reply();
                }
                if (action == "preset_delete") {
                    const std::string id = preset->id;
                    mods_.presets.erase(std::remove_if(mods_.presets.begin(), mods_.presets.end(), [&](const mods::Preset& x) { return x.id == id; }),
                                        mods_.presets.end());
                    if (mods_.default_preset == id) mods_.default_preset = "clean";
                    for (auto it = mods_.assignments.begin(); it != mods_.assignments.end();)
                        it = it->second == id ? mods_.assignments.erase(it) : std::next(it);
                    if (!saved()) return;
                    return reply();
                }
                const std::string lid = p.get_string("lid");
                if (action == "preset_remove") {
                    preset->items.erase(std::remove_if(preset->items.begin(), preset->items.end(), [&](const mods::Preset::Item& i) { return i.lid == lid; }),
                                        preset->items.end());
                    if (!saved()) return;
                    return reply();
                }
                if (action == "preset_add") {
                    const mods::Record* rec = mods::find(std::as_const(mods_), lid);
                    if (!rec) return void(r.reject("not_found", "No such package."));
                    if (rec->security == "blocked") return void(r.reject("blocked", "A blocked package cannot be selected."));
                    if (!rec->approval.approved) return void(r.reject("not_approved", "Approve the package for use first (in its details)."));
                    if (preset->items.size() >= 100) return void(r.reject("limit_exceeded", "At most 100 packages in a preset."));
                    if (std::none_of(preset->items.begin(), preset->items.end(), [&](const mods::Preset::Item& i) { return i.lid == lid; })) {
                        const auto& m = rec->inspection.manifest;
                        preset->items.push_back({lid, m ? m->id : std::string(), m ? m->version : std::string(), rec->inspection.sha256});
                    }
                    if (!saved()) return;
                    return reply();
                }
                return void(r.reject("bad_action", "unknown action"));
            }
            if (action == "check") {
                const Server* s = find(p.get_string("server"));
                if (!s) return void(r.reject("not_found", "No such server."));
                const std::string id = p.get_string("preset", mods::preset_for(mods_, install ? install->id : std::string()));
                const mods::Preset* preset = mods::find_preset(mods_, id);
                if (!preset) return void(r.reject("not_found", "No such mod preset."));
                Value compatible = Value::array();
                for (const auto& pr : mods_.presets)
                    if (mods::policy_check(mods_, pr, s->mod_policy).get_string("state") == "ok") compatible.push(obj({{"id", pr.id}, {"name", pr.name}}));
                return void(r.resolve(obj({{"policy", mods::policy_json(s->mod_policy)}, {"preset", preset->id}, {"preset_name", preset->name},
                                      {"check", mods::policy_check(mods_, *preset, s->mod_policy)},
                                      {"local", mods::preset_check(mods_, *preset, mods_target(install))}, {"compatible", compatible}})));
            }
            if (action == "selftest_native" || action == "selftest_prepare" || action == "selftest_cleanup") {
                if (!selftest_) return void(r.reject("selftest_only", "Self-test only."));
                if (action == "selftest_native") {
                    if (is_runtime_package()) return void(r.reject("selftest_only", "Native fixture staging is unavailable in packaged launchers."));
                    mods::enable_native_staging_for_selftest(p.get_bool("on"));
                    return reply();
                }
                if (!install) return void(r.reject("not_found", "No such installation."));
                std::error_code ec;
                const auto host = fs::canonical(install->host_dir, ec);
                const auto rel = host.lexically_relative(fs::canonical(profile_dir_, ec));
                if (ec || rel.empty() || rel.native().rfind(L"..", 0) == 0) return void(r.reject("bad_path", "Self-test hosts only."));
                if (action == "selftest_cleanup") {
                    std::string error;
                    return reply(mods::cleanup(mods_session_target(*install, host), error));
                }
                const Server* s = find(p.get_string("server"));
                if (!s) return void(r.reject("not_found", "No such server."));
                mods_session_preset_ = p.get_string("preset");
                return reply(prepare_mods_session(*install, *s, host));
            }
            // Actions on one package.
            mods::Record* rec = mods::find(mods_, p.get_string("lid"));
            if (!rec) return void(r.reject("not_found", "No such package."));
            const fs::path stored = mods_store() / wide(rec->lid);
            if (action == "open_location") {
                std::error_code ec;
                if (!rec->stored || !fs::is_directory(stored, ec)) return void(r.reject("not_stored", "Nothing is kept for this package."));
                if (!selftest_) ShellExecuteW(window_, L"explore", stored.c_str(), nullptr, nullptr, SW_SHOWNORMAL); // a folder, never a program
                return reply(obj({{"opened", true}}));
            }
            if (action == "open_source") {
                if (rec->source.rfind("https://", 0) != 0) return void(r.reject("no_source", "The package names no https source."));
                if (!selftest_) ShellExecuteW(window_, L"open", wide(rec->source).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                return reply(obj({{"opened", rec->source}}));
            }
            if (mods_.read_only) return void(r.reject("read_only", "Reset your mod library first."));
            if (action == "remove") {
                std::string error;
                const std::string lid = rec->lid;
                if (!mods::remove(mods_, lid, mods_store(), error)) return void(r.reject("remove_failed", error));
                if (!saved()) return;
                log("mods", "library copy removed: " + lid + " (the original was not touched)");
                return reply();
            }
            if (action == "revalidate") {
                std::string error;
                const bool fine = mods::revalidate(*rec, mods_store(), error);
                if (!saved()) return;
                return reply(obj({{"ok", fine}, {"error", error}}));
            }
            if (action == "approve" || action == "unapprove") {
                if (action == "unapprove") rec->approval = mods::Approval{};
                else {
                    if (rec->security == "blocked") return void(r.reject("blocked", "A blocked package cannot be approved."));
                    if (rec->security == "review_required" && !p.get_bool("acknowledge"))
                        return void(r.reject("acknowledge", "Review the findings first, then confirm that you approve this package anyway."));
                    rec->approval = mods::Approval{true, {"presets"}, unix_ms()};
                }
                rec->stage = rec->security == "blocked" ? "quarantined" : rec->approval.approved ? "approved" : rec->inspection.manifest ? "validated" : "imported";
                if (action == "unapprove")
                    for (auto& pr : mods_.presets) // an unapproved package leaves every preset (it would not be prepared anyway)
                        pr.items.erase(std::remove_if(pr.items.begin(), pr.items.end(), [&](const mods::Preset::Item& i) { return i.lid == rec->lid; }),
                                       pr.items.end());
                if (!saved()) return;
                return reply();
            }
            if (action == "scan") {
                // An explicit, local scan by Microsoft Defender when it is running. Never automatic; nothing is sent by SixM.
                const fs::path cli = defender_cli();
                std::error_code ec;
                if (!defender_active() || cli.empty()) return void(r.reject("no_scanner", "No running local antivirus scanner was found (Microsoft Defender is off or missing)."));
                if (!rec->stored || !fs::is_directory(stored, ec)) return void(r.reject("not_stored", "Nothing is kept for this package."));
                const std::string lid = rec->lid;
                auto alive = alive_;
                // The reply comes now; the result arrives as a launcher.mods_scan event (a scan can outlast a method call).
                rec->note = "Microsoft Defender scan running...";
                std::thread([this, alive, cli, stored, lid]() {
                    try {
                        std::wstring cmd = L"\"" + cli.wstring() + L"\" -Scan -ScanType 3 -File \"" + stored.wstring() + L"\" -DisableRemediation";
                        STARTUPINFOW si{sizeof(si)};
                        PROCESS_INFORMATION pi{};
                        DWORD code = 99;
                        if (CreateProcessW(cli.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                            if (WaitForSingleObject(pi.hProcess, 10 * 60 * 1000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
                            else TerminateProcess(pi.hProcess, 99);
                            CloseHandle(pi.hThread);
                            CloseHandle(pi.hProcess);
                        }
                        ui_post(alive, "the mod scan", [this, alive, lid, code]() {
                            if (!alive->load()) return;
                            mods::Record* rec = mods::find(mods_, lid);
                            if (!rec) return;
                            std::string result;
                            if (code == 0) result = "Microsoft Defender reported no threat. This does not prove the package is safe.";
                            else if (code == 2) {
                                result = "Microsoft Defender reported a threat in this package.";
                                rec->inspection.findings.push_back({"block", "av_detection", result});
                                rec->security = "blocked";
                                rec->approval = mods::Approval{};
                                rec->stage = "quarantined";
                            } else result = "The scan did not complete (code " + std::to_string(code) + ").";
                            rec->note = result;
                            save_mods();
                            log("mods", "Defender scan of " + lid + ": exit " + std::to_string(code));
                            emit("launcher.mods_scan", obj({{"lid", lid}, {"scan", result}, {"code", static_cast<int>(code)}}));
                        });
                    } catch (...) { // never out of the thread: that would end the launcher
                        worker_fault(alive, "the mod scan", std::current_exception());
                    }
                }).detach();
                return reply(obj({{"scan", "started"}}));
            }
            r.reject("bad_action", "unknown action");
        });
    return ok;
}

// ---- Play reports (play_report.hpp) -------------------------------------------------------------
// One small report per Play attempt, sent to the account service when it ends: the furthest stage,
// the SixM error code on failure, versions and time per stage. Sending never holds up Play: one
// request at a time, queued behind latency checks, and a report that cannot be sent is dropped.
namespace {
std::string random_attempt_id() {
    unsigned char bytes[16]{};
    if (BCryptGenRandom(nullptr, bytes, sizeof bytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return {};
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (const unsigned char b : bytes) out += hex[b >> 4], out += hex[b & 15];
    return out;
}
/// The Windows build number (for example 26100), from RtlGetVersion (GetVersionEx is shimmed).
std::int64_t windows_build() {
    static const std::int64_t build = [] {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        const auto fn = ntdll ? reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion"))) : nullptr;
        OSVERSIONINFOW info{};
        info.dwOSVersionInfoSize = sizeof info;
        return fn && fn(&info) == 0 ? static_cast<std::int64_t>(info.dwBuildNumber) : std::int64_t{-1};
    }();
    return build;
}
}  // namespace

void Backend::play_begin(const std::string& mode) {
    play_.active = false;
    if (!settings_.play_reports || !is_runtime_package() || selftest_) return; // a self-test is no player's attempt
    auto id = random_attempt_id();
    if (id.empty()) return;
    sixm::launcher::play::begin(play_, std::move(id), mode, play_entry_, unix_ms(), Clock::now());
    play_.launcher_version = SIXM_LAUNCHER_VERSION;
    play_.os_build = windows_build();
    play_.player_id = account_.state == "signed_in" ? account_.player_id : std::string();
    if (const auto* install = find_install(active_install_)) {
        play_.host = install->host;
        play_.game_build = game_facts(*install).report.get_string("version");
        std::string code, message;
        if (!folders_ready(*install, code, message)) return play_store();
        std::error_code ec;
        const auto host = fs::canonical(install->host_dir, ec);
        play_.content_installed = !ec && (!development_profile_.empty() || owns_prepared_install(*install, host));
    }
    play_store();
}

void Backend::play_stage(int stage) {
    if (sixm::launcher::play::advance(play_, stage, Clock::now())) play_store();
}

void Backend::play_end(const std::string& outcome, sixm::launcher::play::Failure failure) {
    if (!sixm::launcher::play::finish(play_, outcome, Clock::now(), std::move(failure))) return;
    play_store();
    play_send_next();
}

/// The attempt as it stands goes into the outbox, so a crash or a closed launcher still leaves it.
void Backend::play_store() {
    if (!settings_.play_reports || play_.id.empty()) return;
    auto list = sixm::launcher::play::load_outbox(play_outbox());
    sixm::launcher::play::upsert(list, {play_.player_id, play_.started_unix_ms, sixm::launcher::play::payload(play_, Clock::now())});
    sixm::launcher::play::save_outbox(play_outbox(), list);
}

void Backend::play_send_next() {
    namespace play = sixm::launcher::play;
    if (play_sending_ || !settings_.play_reports) return;
    const std::string base = account_base();
    if (base.empty()) return;
    auto list = play::load_outbox(play_outbox());
    const auto next = std::find_if(list.begin(), list.end(), [&](const play::Pending& p) { return !(play_.active && p.id() == play_.id); });
    if (next == list.end()) return;
    const std::string id = next->id();
    const Value body = play::body_for(*next, unix_ms());
    if (body.is_null()) { // older than the service keeps reports
        play::remove(list, id);
        play::save_outbox(play_outbox(), list);
        return play_send_next();
    }
    // The session goes with it only when it is the account that made the attempt.
    const bool same_account = !next->player.empty() && account_.state == "signed_in" && account_.player_id == next->player;
    const std::string token = same_account ? account_token_ : std::string();
    const std::string url = base + "/v1/launcher/play-report", text = ui::json::serialize(body);
    play_sending_ = true;
    auto alive = alive_;
    {
        std::lock_guard lock(ping_m_);
        PingJob job;
        job.kind = PingJob::Task;
        job.task = [this, alive, url, text, token, id] {
            int status = 0;
            std::string response, error;
            http_request("POST", url, text, token, "account service", status, response, error, nullptr);
            ui_post(alive, "play reports", [this, alive, id] {
                if (!alive->load()) return;
                play_sending_ = false;
                auto rest = sixm::launcher::play::load_outbox(play_outbox()); // sent or not: it is not tried again
                sixm::launcher::play::remove(rest, id);
                sixm::launcher::play::save_outbox(play_outbox(), rest);
                play_send_next();
            });
        };
        ping_jobs_.push_back(std::move(job)); // behind account actions and latency checks
    }
    ping_cv_.notify_one();
}

// ---- Controls (controls.hpp) -----------------------------------------------------------------------------------------
// The page reads the keys from the files SixM's programs read at start and writes them back there: sixm-client's
// keys.cfg and voice.cfg in %LOCALAPPDATA%\SixM, and the SixM Menu's settings.ini in every prepared copy. Only the
// player's own launcher touches the real files (as with presence.cfg); a self-test, screenshot or development profile
// uses a folder in its own profile.
Backend::ControlsFiles Backend::controls_files() const {
    ControlsFiles f;
    fs::path dir = profile_dir_ / L"controls-sandbox";
    if (manages_startup_) {
        PWSTR local = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)) && local) dir = fs::path(local) / L"" SERVICE_FOLDER;
        if (local) CoTaskMemFree(local);
    }
    f.keys = dir / L"keys.cfg";
    f.voice = dir / L"voice.cfg";
    for (const auto& p : installs_) {
        if (!larp_family(p.host) || p.host_dir.empty()) continue;
        const fs::path host(p.host_dir);
        const bool prepared = development_profile_.empty() ? owns_prepared_install(p, host) : prepared_larp(host);
        if (!prepared) continue;
        const fs::path ini = manages_startup_ ? vicehook_dir(host) / L"SixMMenu" / L"settings.ini"
                                              : dir / (L"SixMMenu-" + wide(p.id) + L".ini");
        f.menu.push_back(ini);
        if (p.id == active_install_ || f.menu_source.empty()) f.menu_source = ini;
    }
    return f;
}

bool Backend::controls_locked(std::string& why) const {
    // The client and the menu rewrite these files when a key changes in game, and read them only at start.
    bool open = selftest_game_running_ || (busy_reason() && std::string(busy_reason()) == "game");
    for (const auto& p : installs_) {
        if (open) break;
        if (!larp_family(p.host) || p.host_dir.empty()) continue;
        open = find_process_in(fs::path(p.host_dir), L"larp.exe") || find_process_in(fs::path(p.host_dir), L"vodka.exe");
    }
    if (open) why = "Close the game to change controls.";
    return open;
}

namespace {
namespace ctl = sixm::launcher::controls;
ctl::Bindings read_controls(const Backend::ControlsFiles& f) {
    auto b = ctl::defaults();
    ctl::read_keys_cfg(b, read_small(f.keys));
    ctl::read_voice_cfg(b, read_small(f.voice));
    if (!f.menu_source.empty()) ctl::read_menu_ini(b, read_small(f.menu_source));
    return b;
}
// Written beside the file and moved into place, so a program never reads half a file.
bool write_controls_file(const fs::path& file, const std::string& text) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path part = file;
    part += L".part";
    bool ok = false;
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out << text;
        ok = static_cast<bool>(out.flush());
    }
    ok = ok && MoveFileExW(part.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) fs::remove(part, ec);
    return ok;
}
} // namespace

Value Backend::controls_state() const {
    const auto files = controls_files();
    const auto b = read_controls(files);
    std::string why;
    const bool locked = controls_locked(why);
    Value list = Value::array();
    for (const auto& a : ctl::actions()) {
        const auto* x = ctl::binding(b, a.id);
        const bool menu = a.store == ctl::Store::menu_ini;
        list.push(obj({{"id", a.id}, {"label", a.label}, {"group", a.group},
                       {"key", static_cast<std::int64_t>(x->key)}, {"key_name", ctl::key_name(x->key)},
                       {"pad", static_cast<std::int64_t>(x->pad)}, {"pad_name", ctl::controller_name(*x)},
                       {"ps_mic", x->ps_mic}, {"has_ps_mic", ctl::ps_mic_allowed(a)},
                       {"has_pad", a.pad_field != nullptr}, {"key_required", a.key_required},
                       {"default_key", static_cast<std::int64_t>(a.default_key)}, {"default_pad", static_cast<std::int64_t>(a.default_pad)},
                       {"keys", a.keys == ctl::KeySet::page ? "page" : a.keys == ctl::KeySet::any ? "any" : "menu"},
                       {"available", !menu || !files.menu.empty()}}));
    }
    Value conflicts = Value::array();
    for (const auto& c : ctl::conflicts(b)) conflicts.push(obj({{"a", c.a}, {"b", c.b}, {"pad", c.pad}}));
    return obj({{"actions", std::move(list)}, {"conflicts", std::move(conflicts)}, {"locked", locked}, {"why", why},
                {"menu_copies", static_cast<std::int64_t>(files.menu.size())}});
}

bool Backend::register_controls_methods() {
    bool ok = true;
    auto reg = [&](const char* name, const char* schema, ui::MethodHandler h) {
        ui::MethodOptions o;
        if (schema) o.params = ui::Schema::compile_text(schema).value();
        ok = host_.register_method(name, o, guard_method(name, std::move(h))).ok() && ok;
    };
    // state; set {id, key | pad | ps_mic, swap}: one binding (swap: the action that has it takes this one's old key;
    // ps_mic: push to talk on the DualSense mic button, in place of a combination); reset {id?}: one action's defaults,
    // or every action's. ps_mic: the mic button now, read from HID for the next 1.5 s (the page asks again while it
    // waits for a button): {held, presses, pads, blocked, simple}.
    ps_mic_ = std::make_unique<sixm::ps_mic::Reader>();
    reg("launcher.controls", R"({"type":"object","required":["action"],"additionalProperties":false,"properties":{
        "action":{"enum":["state","set","reset","ps_mic"]},"id":{"type":"string","maxLength":32},
        "key":{"type":"integer","minimum":0,"maximum":254},"pad":{"type":"integer","minimum":0,"maximum":65535},
        "ps_mic":{"type":"boolean"},"swap":{"type":"boolean"}}})",
        [this](const ui::RequestInfo&, const Value& p, ui::Responder r) {
            const std::string action = p.get_string("action");
            if (action == "state") return void(r.resolve(controls_state()));
            if (action == "ps_mic") {
                ps_mic_->start(1500);
                const auto st = ps_mic_->status();
                return void(r.resolve(obj({{"held", ps_mic_->held()}, {"presses", static_cast<std::int64_t>(ps_mic_->presses())},
                                           {"pads", static_cast<std::int64_t>(st.pads)}, {"blocked", static_cast<std::int64_t>(st.blocked)},
                                           {"simple", st.simple}})));
            }
            std::string why;
            if (controls_locked(why)) return void(r.reject("busy", why));
            const auto files = controls_files();
            auto b = read_controls(files);
            const std::string id = p.get_string("id");
            const ctl::Action* a = id.empty() ? nullptr : ctl::find(id);
            if (!id.empty() && !a) return void(r.reject("not_found", "No such control."));
            if (action == "reset") {
                for (const auto& d : ctl::defaults())
                    if (!a || d.id == a->id) *ctl::binding(b, d.id) = d;
                // Defaults can clash with a key another action was moved to: that one goes back to its default too.
                for (const auto& c : ctl::conflicts(b))
                    for (const auto& other : {c.a, c.b})
                        if (!a || other != a->id) *ctl::binding(b, other) = *ctl::binding(ctl::defaults(), other);
            } else {
                if (!a) return void(r.reject("not_found", "No such control."));
                const bool pad = p.find("pad") != nullptr, mic = p.find("ps_mic") != nullptr;
                if (int(pad) + int(mic) + int(p.find("key") != nullptr) != 1)
                    return void(r.reject("invalid", "Send a key, a pad combination or the PS mic button."));
                const ctl::Action* owner = nullptr;
                const auto value = static_cast<std::uint32_t>(p.get_int(pad ? "pad" : "key", 0));
                if (mic ? !ctl::assign_ps_mic(b, *a, p.get_bool("ps_mic"), &why) : !ctl::assign(b, *a, value, pad, p.get_bool("swap"), &why, &owner))
                    return void(r.reject(owner ? "conflict" : "invalid", why));
                if (a->store == ctl::Store::menu_ini && files.menu.empty())
                    return void(r.reject("unavailable", "Prepare an installation first: the SixM Menu keeps its keys in it."));
            }
            bool written = write_controls_file(files.keys, ctl::write_keys_cfg(b, read_small(files.keys))) &&
                           write_controls_file(files.voice, ctl::write_voice_cfg(b, read_small(files.voice)));
            for (const auto& ini : files.menu) written = write_controls_file(ini, ctl::write_menu_ini(b, read_small(ini))) && written;
            if (!written) return void(r.reject("save_failed", "Could not save your controls."));
            log("controls", action == "reset" ? (a ? "reset " + id : std::string("reset all")) : "changed " + id);
            r.resolve(controls_state());
        });
    return ok;
}


// ---- Starting save (starting_save.hpp) -------------------------------------------------------------------------------
Value Backend::starting_save_state(const InstallProfile& p) const {
    namespace ss = sixm::launcher::starting_save;
    const bool prepared = larp_family(p.host) && development_profile_.empty() && owns_prepared_install(p, p.host_dir);
    const fs::path root = hosts_root() / wide(p.id);
    Value list = Value::array();
    for (const auto& s : ss::saves())
        list.push(obj({{"id", s.id}, {"label", s.label}, {"detail", s.detail}, {"size", static_cast<std::int64_t>(s.size)}}));
    const auto backups = prepared ? ss::backups(root) : std::vector<fs::path>{};
    std::string current = prepared ? read_small(ss::marker_file(root)) : std::string();
    if (!ss::find(current)) current.clear();
    return obj({{"install", p.id}, {"available", prepared}, {"saves", std::move(list)}, {"current", current},
                {"backups", static_cast<std::int64_t>(backups.size())},
                {"latest_backup", backups.empty() ? std::string() : utf8(backups.front().filename().wstring())},
                {"busy", save_busy_}});
}

bool Backend::register_starting_save_methods() {
    bool ok = true;
    auto reg = [&](const char* name, const char* schema, ui::MethodHandler h) {
        ui::MethodOptions o;
        if (schema) o.params = ui::Schema::compile_text(schema).value();
        ok = host_.register_method(name, o, guard_method(name, std::move(h))).ok() && ok;
    };
    // state {id}; apply {id, save}: downloads the save (SHA-256 checked), backs up the player's and puts it in place;
    // restore {id}: puts the newest backup back (after backing up what is there now); story {id}: is there a story save
    // (yes, no, unknown), asked once before Join.
    reg("launcher.starting_save", R"({"type":"object","required":["action","id"],"additionalProperties":false,"properties":{
        "action":{"enum":["state","apply","restore","story"]},"id":{"type":"string","maxLength":24},
        "save":{"enum":["chapter-1","chapter-2","chapter-3"]}}})",
        [this](const ui::RequestInfo&, const Value& p, ui::Responder r) {
            namespace ss = sixm::launcher::starting_save;
            const auto* install = find_install(p.get_string("id"));
            if (!install) return void(r.reject("not_found", "No such installation."));
            const std::string action = p.get_string("action");
            if (action == "state") return void(r.resolve(starting_save_state(*install)));
            if (action == "story") {
                if (!starting_save_state(*install).get_bool("available")) return void(r.resolve(obj({{"story", "unknown"}})));
                // Off the UI thread, for a second at most; the page waits no longer than that either.
                auto alive = alive_;
                std::thread([this, alive, r, root = hosts_root() / wide(install->id)] {
                    auto found = ss::Story::unknown;
                    try {
                        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(1);
                        // A running game writes its save as it plays: what the folder holds says nothing about it.
                        if (!find_process_in(root / L"Larp", L"larp.exe") && !find_process_in(root / L"Larp", L"vodka.exe"))
                            found = ss::story(root, [until] { return std::chrono::steady_clock::now() > until; });
                    } catch (...) {
                        found = ss::Story::unknown;
                    }
                    if (!alive->load()) return;
                    ui_post(alive, "the save check", [r, found] {
                        r.resolve(obj({{"story", found == ss::Story::yes ? "yes" : found == ss::Story::no ? "no" : "unknown"}}));
                    });
                }).detach();
                return;
            }
            if (!starting_save_state(*install).get_bool("available"))
                return void(r.reject("unavailable", "Prepare this installation first."));
            if (save_busy_) return void(r.reject("busy", "A save is already being changed."));
            const fs::path root = hosts_root() / wide(install->id);
            const char* busy = busy_reason();
            if ((busy && std::string(busy) != "server") || selftest_game_running_ || find_process_in(root / L"Larp", L"larp.exe") ||
                find_process_in(root / L"Larp", L"vodka.exe"))
                return void(r.reject("busy", "Close the game first."));
            const auto now = static_cast<std::int64_t>(std::time(nullptr));
            if (action == "restore") {
                const auto list = ss::backups(root);
                if (list.empty()) return void(r.reject("not_found", "There is no backup to restore."));
                std::string why;
                const fs::path target = list.front();
                if (ss::back_up(root, now, why, 6).empty() || !ss::restore(root, target, why))
                    return void(r.reject("restore_failed", "Could not restore your save: " + why + "."));
                std::error_code ec;
                fs::remove(ss::marker_file(root), ec);
                log("save", "restored the save backup " + utf8(target.filename().wstring()) + " for " + install->id);
                return void(r.resolve(starting_save_state(*install)));
            }
            const auto* save = ss::find(p.get_string("save"));
            if (!save) return void(r.reject("invalid", "Choose a chapter."));
            save_busy_ = true;
            const std::string id = install->id;
            const fs::path cache = profile_dir_ / L"save-cache" / (wide(save->id) + L".zip");
            auto alive = alive_;
            run_task([this, alive, r, root, cache, save, id, now] {
                // Off the UI thread: the download (or the cached copy), its hash, the ZIP's files and the copy.
                std::string data;
                {
                    std::error_code ec;
                    if (fs::is_regular_file(cache, ec) && fs::file_size(cache, ec) == save->size) {
                        std::ifstream in(cache, std::ios::binary);
                        data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                    }
                }
                std::string why;
                if (data.size() != save->size || sixm_launcher::mods::sha256_hex(data) != save->sha256) {
                    int status = 0;
                    data.clear();
                    if (!http_request("GET", save->url, "", "", "save download", status, data, why, nullptr, save->size + 1) || status != 200)
                        why = why.empty() ? "the download failed (HTTP " + std::to_string(status) + ")" : why;
                    else if (data.size() != save->size || sixm_launcher::mods::sha256_hex(data) != save->sha256)
                        why = "the download did not match SixM's copy";
                    else {
                        std::error_code ec;
                        fs::create_directories(cache.parent_path(), ec);
                        std::ofstream out(cache, std::ios::binary | std::ios::trunc);
                        out.write(data.data(), static_cast<std::streamsize>(data.size()));
                    }
                }
                ss::Files files;
                bool done = why.empty() && sixm_launcher::mods::unzip(data, files, why) && ss::check(files, why);
                if (done) done = !ss::back_up(root, now, why).empty() && ss::install(root, files, why);
                if (done) {
                    std::ofstream marker(ss::marker_file(root), std::ios::binary | std::ios::trunc);
                    marker << save->id;
                }
                ui_post(alive, "starting save", [this, alive, r, done, why, id, save] {
                    if (!alive->load()) return;
                    save_busy_ = false;
                    const auto* p = find_install(id);
                    if (!done) return void(r.reject("save_failed", "Could not set the starting save: " + why + "."));
                    log("save", std::string("starting save ") + save->id + " for " + id);
                    r.resolve(p ? starting_save_state(*p) : Value());
                });
            });
        });
    return ok;
}

} // namespace sixm_launcher
