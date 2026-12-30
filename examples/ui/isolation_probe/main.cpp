// msix_ui_isolation_probe: runs a program (normally a CEF-based msix_ui application started
// through CEF's bootstrap) inside a stricter sandbox than the user's own, to find out what
// a separate UI-host process needs (the runtime's UI_PROCESS_CONTRACT, P-1).
//
//   msix_ui_isolation_probe appcontainer <exe> [args...]
//       AppContainer "MSix.UI.IsolationProbe" with no capabilities (no network, no user
//       files). The exe's folder is copied into the container's own folder first, because
//       an AppContainer cannot read ordinary build folders.
//   msix_ui_isolation_probe low <exe> [args...]
//       (append "-job" to either mode to run inside a job with UI restrictions)
//       The user's token lowered to Low integrity.
//
// Prints the child's output and its exit code; exits with the child's exit code.
#include <windows.h>

#include <sddl.h>
#include <userenv.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr wchar_t kContainer[] = L"MSix.UI.IsolationProbe";

/// Quotes one argument so CommandLineToArgvW reads it back unchanged (backslashes before a
/// quote, and at the end, are doubled).
std::wstring quote(const std::wstring& s) {
    if (!s.empty() && s.find_first_of(L" \t\n\v\"") == std::wstring::npos) return s;
    std::wstring out = L"\"";
    std::size_t backslashes = 0;
    for (wchar_t c : s) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
        } else {
            out.append(backslashes, L'\\');
        }
        backslashes = 0;
        out += c;
    }
    out.append(backslashes * 2, L'\\');
    return out + L"\"";
}

/// Copies `from` into `to`, skipping files that are already there with the same size and time.
bool mirror(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_directories(to, ec);
    std::uint64_t copied = 0;
    for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path dst = to / fs::relative(it->path(), from);
        if (it->is_directory()) {
            fs::create_directories(dst, ec);
            continue;
        }
        std::error_code e2;
        if (fs::exists(dst, e2) && fs::file_size(dst, e2) == it->file_size() &&
            fs::last_write_time(dst, e2) == it->last_write_time())
            continue;
        fs::copy_file(it->path(), dst, fs::copy_options::overwrite_existing, e2);
        if (e2) {
            std::fwprintf(stderr, L"copy %ls: %hs\n", it->path().c_str(), e2.message().c_str());
            return false;
        }
        ++copied;
    }
    std::printf("probe: %llu files copied into the container folder\n", static_cast<unsigned long long>(copied));
    return true;
}

bool g_job_ui_limits = false; // "-job" modes: run inside a job with UI restrictions (C's launcher)

int run(HANDLE token, PSID container, const fs::path& exe, const std::wstring& args, const fs::path& cwd) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    CreatePipe(&read, &write, &sa, 0);
    SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);

    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 2, 0, &size);
    std::vector<unsigned char> attr_buf(size);
    auto* attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attr_buf.data());
    InitializeProcThreadAttributeList(attrs, 2, 0, &size);
    HANDLE inherit[] = {write};
    UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof inherit, nullptr, nullptr);
    SECURITY_CAPABILITIES caps{};
    if (container) {
        caps.AppContainerSid = container; // no capabilities at all
        UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &caps, sizeof caps, nullptr,
                                  nullptr);
    }
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdOutput = write;
    si.StartupInfo.hStdError = write;
    si.StartupInfo.hStdInput = nullptr;
    si.lpAttributeList = attrs;
    std::wstring cmd = quote(exe.wstring()) + (args.empty() ? L"" : L" " + args);
    PROCESS_INFORMATION pi{};
    const DWORD flags = EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED;
    const BOOL ok = token ? CreateProcessAsUserW(token, exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, flags, nullptr,
                                                 cwd.c_str(), &si.StartupInfo, &pi)
                          : CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, flags, nullptr, cwd.c_str(),
                                           &si.StartupInfo, &pi);
    CloseHandle(write);
    DeleteProcThreadAttributeList(attrs);
    if (!ok) {
        std::printf("probe: CreateProcess failed, error %lu\n", GetLastError());
        CloseHandle(read);
        return 200;
    }
    HANDLE job = nullptr;
    if (g_job_ui_limits) {
        // The UI limits the runtime's launcher applies, plus kill-on-close.
        job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_BASIC_UI_RESTRICTIONS ui{};
        ui.UIRestrictionsClass = JOB_OBJECT_UILIMIT_DESKTOP | JOB_OBJECT_UILIMIT_DISPLAYSETTINGS |
                                 JOB_OBJECT_UILIMIT_EXITWINDOWS | JOB_OBJECT_UILIMIT_GLOBALATOMS |
                                 JOB_OBJECT_UILIMIT_HANDLES | JOB_OBJECT_UILIMIT_READCLIPBOARD |
                                 JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS | JOB_OBJECT_UILIMIT_WRITECLIPBOARD;
        SetInformationJobObject(job, JobObjectBasicUIRestrictions, &ui, sizeof ui);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim{};
        lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &lim, sizeof lim);
        if (!AssignProcessToJobObject(job, pi.hProcess)) std::printf("probe: AssignProcessToJobObject failed %lu\n", GetLastError());
        else std::printf("probe: job with UI limits (desktop, display settings, exit, global atoms, handles, clipboard, system parameters)\n");
    }
    ResumeThread(pi.hThread);
    char buf[4096];
    DWORD n = 0;
    while (ReadFile(read, buf, sizeof buf, &n, nullptr) && n) fwrite(buf, 1, n, stdout);
    CloseHandle(read);
    if (WaitForSingleObject(pi.hProcess, 300000) == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 201);
        std::printf("probe: child timed out\n");
    }
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (job) CloseHandle(job);
    std::printf("probe: child exit code %lu (0x%08lx)\n", code, code);
    return static_cast<int>(code);
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc == 2 && std::wstring(argv[1]) == L"cleanup") {
        // Deletes the profile and its folder (including the copied runtime).
        const HRESULT hr = DeleteAppContainerProfile(kContainer);
        std::printf("probe: DeleteAppContainerProfile 0x%08lx\n", static_cast<unsigned long>(hr));
        return SUCCEEDED(hr) ? 0 : 1;
    }
    if (argc < 3) {
        std::printf("usage: msix_ui_isolation_probe appcontainer[-job]|low[-job] <exe> [args...]\n"
                    "       msix_ui_isolation_probe cleanup\n");
        return 2;
    }
    std::wstring mode = argv[1];
    if (mode.size() > 4 && mode.compare(mode.size() - 4, 4, L"-job") == 0) {
        g_job_ui_limits = true;
        mode.resize(mode.size() - 4);
    }
    const fs::path exe = fs::absolute(argv[2]);
    std::wstring args;
    for (int i = 3; i < argc; ++i) args += (i > 3 ? L" " : L"") + quote(argv[i]);

    if (mode == L"appcontainer") {
        PSID sid = nullptr;
        HRESULT hr = CreateAppContainerProfile(kContainer, L"MSix UI isolation probe", L"MSix UI isolation probe",
                                               nullptr, 0, &sid);
        if (hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)) hr = DeriveAppContainerSidFromAppContainerName(kContainer, &sid);
        if (FAILED(hr)) {
            std::printf("probe: cannot create the AppContainer profile (0x%08lx)\n", static_cast<unsigned long>(hr));
            return 2;
        }
        LPWSTR sid_text = nullptr;
        ConvertSidToStringSidW(sid, &sid_text);
        PWSTR folder = nullptr;
        if (FAILED(GetAppContainerFolderPath(sid_text, &folder))) {
            std::printf("probe: no container folder\n");
            return 2;
        }
        const fs::path bin = fs::path(folder) / L"probe-bin";
        std::printf("probe: AppContainer %ls\nprobe: container folder %ls\n", sid_text, folder);
        CoTaskMemFree(folder);
        LocalFree(sid_text);
        if (!mirror(exe.parent_path(), bin)) return 2;
        const int code = run(nullptr, sid, bin / exe.filename(), args, bin);
        FreeSid(sid);
        return code;
    }
    if (mode == L"low") {
        HANDLE self = nullptr, token = nullptr;
        OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &self);
        DuplicateTokenEx(self, TOKEN_ALL_ACCESS, nullptr, SecurityImpersonation, TokenPrimary, &token);
        CloseHandle(self);
        PSID low = nullptr;
        ConvertStringSidToSidW(L"S-1-16-4096", &low); // Low mandatory level
        TOKEN_MANDATORY_LABEL tml{};
        tml.Label.Attributes = SE_GROUP_INTEGRITY;
        tml.Label.Sid = low;
        if (!SetTokenInformation(token, TokenIntegrityLevel, &tml, sizeof tml + GetLengthSid(low))) {
            std::printf("probe: cannot lower the token (%lu)\n", GetLastError());
            return 2;
        }
        LocalFree(low);
        std::printf("probe: Low integrity\n");
        const int code = run(token, nullptr, exe, args, exe.parent_path());
        CloseHandle(token);
        return code;
    }
    std::printf("unknown mode\n");
    return 2;
}
