#pragma once
// Launcher Diagnostics: what a support bundle may carry (backend.cpp, launcher.diagnostics).
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <exception>
#include <filesystem>
#include <iterator>
#include <regex>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace sixm::launcher {
// Removes what a support bundle must never carry: e-mail addresses, credentials and tokens, long secret-like
// strings and the Windows user name in paths, however they are written: in summary.json (and any other JSON) each backslash is
// two. `profile_dir`: this user's own folder, for a name with spaces or a folder outside \Users. Counts what it removed.
inline std::string redact(std::string text, int& count, const std::string& profile_dir = {}) {
    std::string home; // the profile folder as a pattern: any slashes between its parts
    std::size_t parts = 0;
    for (std::size_t at = 0; at < profile_dir.size();) {
        const std::size_t end = std::min(profile_dir.find_first_of("\\/", at), profile_dir.size());
        if (end > at) {
            if (parts++) home += R"([\\/]+)";
            for (; at < end; ++at) {
                if (std::strchr(R"(^$\.*+?()[]{}|)", profile_dir[at])) home += '\\';
                home += profile_dir[at];
            }
        }
        at = end + 1;
    }
    if (parts > 1) {
        const std::regex own(home + "(?![A-Za-z0-9_-])", std::regex::icase);
        std::string next = std::regex_replace(text, own, "%USERPROFILE%");
        if (next != text) { ++count; text.swap(next); }
    }
    static const std::regex rules[] = {
        std::regex(R"([A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,})"),
        std::regex(R"(Bearer\s+[A-Za-z0-9._~+/=-]+)", std::regex::icase),
        std::regex(R"re(("?(?:token|access_token|refresh_token|password|secret|authorization|cookie|ticket|credential|api[_-]?key)"?\s*[:=]\s*)"?[^",;\s]+"?)re", std::regex::icase),
        std::regex(R"([A-Za-z0-9+/_=-]{48,})"),
        std::regex(R"re(([A-Za-z]:[\\/]+Users[\\/]+)(?:[^\\/:*?"<>|\r\n]{1,64}(?=[\\/])|[^\\/\s"]+))re", std::regex::icase),
    };
    static const char* with[] = {"<email>", "Bearer <redacted>", "$1<redacted>", "<redacted>", "$1<user>"};
    std::string out;
    size_t start = 0;
    while (start < text.size()) {  // line by line keeps the patterns cheap
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        bool whole = true;
        if (end - start > 4096) {  // one very long line (a JSON file): in parts, cut where no value is cut in two
            std::size_t cut = text.find_last_of(",;", start + 4095);
            if (cut == std::string::npos || cut < start + 512) {
                for (cut = start + 4095; cut > start + 512; --cut) {
                    if (text[cut] != ' ') continue;
                    const char before = text[cut - 1];
                    if (before != ':' && before != '=' && before != ' ' && !(before == 'r' || before == 'R')) break;  // "Bearer x"
                }
                if (cut <= start + 512) cut = start + 4095;
            }
            end = cut + 1, whole = false;
        }
        std::string line = text.substr(start, end - start);
        for (size_t i = 0; i < std::size(rules); ++i) {
            std::string next = std::regex_replace(line, rules[i], with[i]);
            if (next != line) { ++count; line.swap(next); }
        }
        out += line;
        if (whole && end < text.size()) out += '\n';
        start = whole ? end + 1 : end;
    }
    return out;
}

// A listed server's address out of a message the launcher shows, and out of a support bundle's files.
inline std::string hide_address(std::string text, const std::string& host, int port) {
    if (host.size() < 4) return text;
    for (const std::string& what : {host + ":" + std::to_string(port), host})
        for (std::size_t at = 0; (at = text.find(what, at)) != std::string::npos; at += 10) text.replace(at, what.size(), "the server");
    return text;
}

// Any IPv4 address with a port out of a support bundle, except this PC's own (127.x). Versions (0.2.46.1) have no port and stay.
inline std::string hide_endpoints(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    for (std::size_t i = 0; i < text.size();) {
        if (!digit(text[i]) || (i && (digit(text[i - 1]) || text[i - 1] == '.'))) { out += text[i++]; continue; }
        std::size_t at = i;
        int parts = 0;
        for (; parts < 5; ++parts) {
            const std::size_t from = at;
            while (at < text.size() && digit(text[at])) ++at;
            if (at == from || at - from > (parts == 4 ? 5u : 3u)) break;
            if (parts < 4 && (at >= text.size() || text[at] != (parts == 3 ? ':' : '.'))) break;
            if (parts < 4) ++at;
        }
        const bool endpoint = parts == 5 && (at >= text.size() || !digit(text[at])) && text.compare(i, 4, "127.") != 0;
        if (endpoint) { out += "<address>"; i = at; }
        else out += text[i++];
    }
    return out;
}

// Whether a failure is the one already recorded: the runtime reports it, and again when it ends (support bundles listed each
// error twice, player report 2026-12-25). A new attempt goes through other states first.
inline bool failed_again(const std::string& was, const std::string& last, const std::string& now) { return was == "failed" && last == now; }

// Cuts UTF-8 text to at most max bytes without splitting a character.
inline std::string utf8_prefix(std::string text, std::size_t max) {
    if (text.size() <= max) return text;
    std::size_t end = max;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
    text.resize(end);
    return text;
}

// The Windows user name out of paths, as the support bundle removes it: the profile folder C:\Users\<name> (either
// slash, any case, also a name with spaces) reads C:\Users\<user>, a profile folder elsewhere reads %USERPROFILE%, and
// any other C:\Users\<name> reads C:\Users\<user>. For what the launcher shows (Diagnostics, its log, setup errors).
inline std::string hide_user_name(std::string text, const std::string& profile_dir) {
    const auto fold = [](std::string s) {
        for (auto& c : s) c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    std::string home = profile_dir;
    while (home.size() > 3 && (home.back() == '\\' || home.back() == '/')) home.pop_back();
    if (home.size() > 3) {
        const std::string key = fold(home);
        const bool under_users = key.size() > 9 && key.compare(1, 8, ":\\users\\") == 0 && key.find('\\', 9) == std::string::npos;
        const std::string with = under_users ? home.substr(0, 9) + "<user>" : "%USERPROFILE%";
        std::string folded = fold(text);
        std::size_t at = folded.find(key);
        while (at != std::string::npos) {
            const std::size_t after = at + key.size();
            // A longer folder name that only starts the same (C:\Data\Sam2 for C:\Data\Sam) is not the profile.
            if (after < text.size() && (std::isalnum(static_cast<unsigned char>(text[after])) || text[after] == '_' || text[after] == '-')) {
                at = folded.find(key, at + 1);
                continue;
            }
            text.replace(at, key.size(), with);
            folded.replace(at, key.size(), fold(with));
            at = folded.find(key, at + with.size());
        }
    }
    if (fold(text).find(":\\users\\") != std::string::npos) {
        static const std::regex user(R"re(\b([A-Za-z]:[\\/]Users[\\/])[^\\/\s"',;]+)re", std::regex::icase);
        text = std::regex_replace(text, user, "$1<user>");
    }
    return text;
}
#ifdef _WIN32
inline std::string current_user_profile() {
    wchar_t buf[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
    if (!n || n >= MAX_PATH) return {};
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, buf, static_cast<int>(n), nullptr, 0, nullptr, nullptr);
    std::string out(bytes > 0 ? bytes : 0, '\0');
    if (bytes > 0) WideCharToMultiByte(CP_UTF8, 0, buf, static_cast<int>(n), out.data(), bytes, nullptr, nullptr);
    return out;
}
inline std::string hide_user_name(const std::string& text) { return hide_user_name(text, current_user_profile()); }
#endif

// Why host setup (Prepare-FreeroamHost.ps1) failed, from what it wrote to stderr: its own "SIXM-ERROR: <message>" line
// (script = true), or else the message of the PowerShell error that stopped it: the text before PowerShell's "At <file>"
// and "+ CategoryInfo" lines, its console wrapping undone. Execution policy refusals get a sentence a player can act on.
// Empty when stderr said nothing usable. At most 600 bytes.
struct SetupFailure {
    std::string text;
    bool script = false;
};
inline SetupFailure setup_failure_reason(const std::string& err) {
    const auto trim = [](std::string s) {
        const auto b = s.find_first_not_of(" \t\r\n");
        if (b == std::string::npos) return std::string();
        return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
    };
    std::vector<std::string> lines;
    for (std::size_t start = 0; start < err.size();) {
        std::size_t end = err.find('\n', start);
        if (end == std::string::npos) end = err.size();
        lines.push_back(err.substr(start, end - start));
        start = end + 1;
    }
    for (const auto& line : lines) {
        const auto t = trim(line);
        if (t.rfind("SIXM-ERROR:", 0) == 0) return {utf8_prefix(trim(t.substr(11)), 600), true};
    }
    std::string message;
    for (const auto& line : lines) {
        const auto t = trim(line);
        if (t.empty()) { if (message.empty()) continue; break; }
        const bool position = t.rfind("At ", 0) == 0 && (t.find(" char:") != std::string::npos || t.find("line:") != std::string::npos);
        if (position || t[0] == '+' || t.rfind("CategoryInfo", 0) == 0 || t.rfind("FullyQualifiedErrorId", 0) == 0) {
            if (message.empty()) continue;
            break;
        }
        if (!message.empty()) message += ' ';
        message += t;
    }
    // "C:\...\Prepare-FreeroamHost.ps1 : <message>": the script-level form (a parameter it could not take).
    if (const auto at = message.find(".ps1 : "); at != std::string::npos && at < 400) message = message.substr(at + 7);
    if (message.find("about_Execution_Policies") != std::string::npos || message.find("running scripts is disabled") != std::string::npos ||
        message.find("is not digitally signed") != std::string::npos)
        return {"Windows did not let SixM run its setup script (a PowerShell execution policy set for this PC, for example by "
                "Group Policy). Allow PowerShell scripts for SixM, or ask whoever manages this PC, then retry.", false};
    if (message.find("language mode") != std::string::npos)
        return {"Windows application control (for example AppLocker or Smart App Control) stopped SixM's setup script. Allow "
                "SixM, then retry.", false};
    return {utf8_prefix(message, 600), false};
}

#ifdef _WIN32
// Launcher crash notes: a fatal fault leaves <profile>/crashes/crash-<unix>.txt with the version, the exception
// code and the faulting module+offset, for a C++ exception (0xE06D7363) its type and message, and the faulting
// thread's call stack as module+offset (Windows' own crash dumps of the launcher can come without any stack).
// No memory dump, so nothing private; the support bundle includes the newest.
inline wchar_t g_crash_dir[1024];
inline char g_crash_version[64];

// "<module>+0x<offset>" for a code address ("?" outside any module).
inline void crash_where(const void* at, char* out, std::size_t size) {
    HMODULE module{};
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(at), &module))
        GetModuleFileNameA(module, name, MAX_PATH);
    const char* base = std::strrchr(name, '\\');
    _snprintf_s(out, size, _TRUNCATE, "%s+0x%llX", base ? base + 1 : name,
                static_cast<unsigned long long>(reinterpret_cast<const char*>(at) - reinterpret_cast<const char*>(module)));
}

// The type and message of an MSVC C++ exception (code 0xE06D7363), read from its ThrowInfo while the exception
// object is still alive (an exception filter, or on_crash): "std::bad_alloc: bad allocation". Empty for anything else.
// Parameters: [1] the thrown object, [2] its ThrowInfo, [3] the base its RVAs are relative to (x64).
inline void cxx_exception_text(const EXCEPTION_RECORD* r, char* out, std::size_t size) {
    out[0] = '\0';
    if (!r || r->ExceptionCode != 0xE06D7363 || r->NumberParameters < 3) return;
    __try {
        const char* base = r->NumberParameters >= 4 ? reinterpret_cast<const char*>(r->ExceptionInformation[3]) : nullptr;
        const auto* info = reinterpret_cast<const int*>(r->ExceptionInformation[2]); // attributes, unwind, forward, types
        const auto rva = [base](int v) { return base ? base + v : reinterpret_cast<const char*>(static_cast<std::intptr_t>(v)); };
        const auto* types = reinterpret_cast<const int*>(rva(info[3])); // count, then a CatchableType per type
        const char* first = nullptr;
        int exception_at = -1;
        for (int i = 0; i < types[0] && i < 32; ++i) {
            const auto* type = reinterpret_cast<const int*>(rva(types[1 + i])); // properties, TypeDescriptor, mdisp, ...
            const char* name = rva(type[1]) + 2 * sizeof(void*);              // TypeDescriptor: vftable, spare, name
            if (!first) first = name;
            if (std::strcmp(name, ".?AVexception@std@@") == 0) exception_at = type[2];
        }
        if (!first) return;
        // ".?AVbad_alloc@std@@" reads "std::bad_alloc"; anything else stays as the compiler wrote it.
        char type_name[160];
        const char* n = first + (std::strncmp(first, ".?AV", 4) == 0 || std::strncmp(first, ".?AU", 4) == 0 ? 4 : 0);
        const char* at = std::strstr(n, "@std@@");
        if (at && n != first && std::strchr(n, '@') == at)
            _snprintf_s(type_name, _TRUNCATE, "std::%.*s", static_cast<int>(at - n), n);
        else
            _snprintf_s(type_name, _TRUNCATE, "%s", first);
        const char* what = nullptr;
        if (exception_at >= 0 && r->ExceptionInformation[1])
            what = reinterpret_cast<const std::exception*>(reinterpret_cast<const char*>(r->ExceptionInformation[1]) + exception_at)->what();
        if (what) _snprintf_s(out, size, _TRUNCATE, "%s: %.200s", type_name, what);
        else _snprintf_s(out, size, _TRUNCATE, "%s", type_name);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        _snprintf_s(out, size, _TRUNCATE, "C++ exception (type unreadable)");
    }
}

// The call stack of the faulting thread from its context, one "  <module>+0x<offset>" line per frame (at most 32).
inline void crash_stack(const CONTEXT* faulting, char* out, std::size_t size) {
    out[0] = '\0';
#if defined(_M_X64)
    __try {
        CONTEXT c = *faulting;
        std::size_t used = 0;
        for (int i = 0; i < 32 && c.Rip; ++i) {
            char where[MAX_PATH + 32];
            crash_where(reinterpret_cast<const void*>(c.Rip), where, sizeof where);
            const int n = _snprintf_s(out + used, size - used, _TRUNCATE, "  %s\n", where);
            if (n < 0) break;
            used += static_cast<std::size_t>(n);
            DWORD64 image = 0;
            const PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c.Rip, &image, nullptr);
            if (!fn) { // a leaf function: the return address is on top of the stack
                c.Rip = *reinterpret_cast<const DWORD64*>(c.Rsp);
                c.Rsp += 8;
                continue;
            }
            void* handler_data = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, fn, &c, &handler_data, &frame, nullptr);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
#else
    (void)faulting;
    (void)size;
#endif
}

inline LONG WINAPI on_crash(EXCEPTION_POINTERS* info) {
    wchar_t path[1200];
    _snwprintf_s(path, _TRUNCATE, L"%s\\crash-%lld.txt", g_crash_dir, static_cast<long long>(std::time(nullptr)));
    FILE* f = nullptr;
    if (_wfopen_s(&f, path, L"wb") == 0 && f) {
        char where[MAX_PATH + 32];
        crash_where(info->ExceptionRecord->ExceptionAddress, where, sizeof where);
        std::fprintf(f, "SixM Launcher %s crashed\nexception 0x%08lX at %s\n", g_crash_version, info->ExceptionRecord->ExceptionCode, where);
        static char text[512]; // static: the stack may be nearly used up
        cxx_exception_text(info->ExceptionRecord, text, sizeof text);
        if (text[0]) std::fprintf(f, "C++ exception %s\n", text);
        static char stack[32 * (MAX_PATH + 40)];
        crash_stack(info->ContextRecord, stack, sizeof stack);
        if (stack[0]) std::fprintf(f, "stack (thread %lu):\n%s", GetCurrentThreadId(), stack);
        std::fclose(f);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
inline void install_crash_notes(const std::filesystem::path& dir, const char* version) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec || dir.wstring().size() >= std::size(g_crash_dir)) return;
    wcsncpy_s(g_crash_dir, dir.c_str(), _TRUNCATE);
    strncpy_s(g_crash_version, version, _TRUNCATE);
    SetUnhandledExceptionFilter(on_crash);
}
#endif

}  // namespace sixm::launcher
