// Support bundle redaction (diagnostics.hpp).
#include "../diagnostics.hpp"
#include <chrono>
#include <cstdio>
#include <new>
#include <stdexcept>
static int failures = 0;
static void check(bool ok, const char* what) { if (!ok) { std::printf("FAIL %s\n", what); ++failures; } }
static bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }
#ifdef _WIN32
// Crash notes (on_crash): what an exception filter reads from a C++ exception while it is still alive.
static char g_text[512], g_stack[8192];
static int capture(EXCEPTION_POINTERS* p) {
    sixm::launcher::cxx_exception_text(p->ExceptionRecord, g_text, sizeof g_text);
    sixm::launcher::crash_stack(p->ContextRecord, g_stack, sizeof g_stack);
    return EXCEPTION_EXECUTE_HANDLER;
}
__declspec(noinline) static void throw_bad_alloc() { throw std::bad_alloc(); }
__declspec(noinline) static void throw_runtime_error() { throw std::runtime_error("disk full"); }
__declspec(noinline) static void throw_int() { throw 7; }
static void raise_in(void (*fn)()) {
    g_text[0] = g_stack[0] = '\0';
    __try { fn(); } __except (capture(GetExceptionInformation())) {}
}
#endif

int main() {
    using sixm::launcher::redact;
    int n = 0;
    auto r = redact("player jane.doe@example.com joined\n{\"token\":\"abc.def.ghi\",\"password\": \"hunter2\"}\nAuthorization: Bearer eyJhbGciOiJ.x.y\n"
                    "key ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwx0123\nC:\\Users\\Alex\\AppData\\Local\\SixM\\x.log\n"
                    "ticket=0123456789abcdef; server 203.0.113.46:30122 state connected\n", n);
    check(!has(r, "jane.doe") && has(r, "<email>"), "e-mail removed");
    check(!has(r, "abc.def.ghi") && !has(r, "hunter2"), "token and password values removed");
    check(!has(r, "eyJhbGciOiJ"), "bearer token removed");
    check(!has(r, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwx0123"), "long secret-like string removed");
    check(!has(r, "Alex") && has(r, "C:\\Users\\<user>\\AppData"), "Windows user name removed from paths");
    check(!has(r, "0123456789abcdef"), "ticket value removed");
    check(has(r, "state connected") && has(r, "joined"), "ordinary text kept");
    check(n >= 6, "redactions counted");
    // summary.json holds the errors' messages as JSON, where C:\Users\jane reads C:\\Users\\jane.
    for (const char* line : {R"(cannot open C:\Users\jane\AppData\x.log)", R"({"message":"cannot open C:\\Users\\jane\\AppData\\x.log"})",
                             R"({"message":"cannot open C:/Users/jane/AppData/x.log"})", R"(cannot open c:\users\jane)", R"({"message":"C:\\Users\\jane"})",
                             R"(cannot open C:\Users\jane smith\x.log)", R"({"message":"C:\\Users\\jane smith\\x.log"})", R"(C:/Users/jane smith/x.log)"}) {
        n = 0;
        const auto s = redact(line, n);
        check(!has(s, "jane") && !has(s, "smith") && has(s, "<user>") && n == 1, line);
    }
    for (const char* line : {R"(at C:\Users\Jane (PC) Doe)", R"({"message":"C:\\Users\\Jane (PC) Doe"})", "c:/users/jane (pc) doe/x.log"}) {
        n = 0;
        const auto s = redact(line, n, "C:\\Users\\Jane (PC) Doe\\");
        check(!has(s, "ane") && !has(s, "Doe") && !has(s, "doe") && has(s, "%USERPROFILE%") && n == 1, line);
    }
    n = 0;
    check(!has(redact(R"({"m":"D:\\Home\\sam\\larp"})", n, "D:\\Home\\sam"), "sam") && has(redact(R"(D:\Home\sam2\larp)", n, "D:\\Home\\sam"), "sam2"),
          "a profile folder outside \\Users, and not one that only starts the same");
    // One line without an end (a JSON file): quick, whole, and no value cut in two where the line is taken in parts.
    for (const std::string gap : {", ", " "}) {
        std::string one, clean;
        for (int i = 0; one.size() < 200000; ++i) {
            const std::string plain = "\"row" + std::to_string(i) + "\": \"all is well here\"" + gap;
            one += plain + "\"token\": \"hush" + std::to_string(i) + "\"" + gap, clean += plain;
        }
        const auto began = std::chrono::steady_clock::now();
        const auto s = redact(one, n);
        const auto took = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - began).count();
        check(!has(s, "hush") && !has(s, "\n") && has(s, "\"row0\": \"all is well here\"") && has(s, "\"row1500\": \"all is well here\""), "a long line: values removed, the rest kept");
        check(took < 20, "a long line does not take minutes");
    }
    using sixm::launcher::hide_address;
    check(hide_address("started for 192.0.2.7:30122; 192.0.2.7 did not answer", "192.0.2.7", 30122) == "started for the server; the server did not answer",
          "a listed server's address is not shown");
    check(hide_address("no server", "", 0) == "no server" && hide_address("play.example.test:1", "play.example.test", 2) == "the server:1", "nothing else changes");

    using sixm::launcher::hide_endpoints;
    check(hide_endpoints("joining 192.0.2.7:30122, then 198.51.100.20:4430.") == "joining <address>, then <address>.", "no server address in a support bundle");
    for (const char* line : {"launcher 0.2.46.1 at 12:04", "local 127.0.0.1:30122", "1.2.3.4.5:6", "300 1234.5.6.7:8", "192.0.2.7", "a:1.2:3", ""})
        check(hide_endpoints(line) == line, line);
    using sixm::launcher::failed_again;
    check(failed_again("failed", "SIXM-GAME-1002: x", "SIXM-GAME-1002: x") && !failed_again("launching", "", "SIXM-GAME-1002: x") && !failed_again("failed", "a", "b"),
          "a failure the runtime reports and then ends with is recorded once");

    // What Diagnostics, the launcher log and setup errors show: no Windows user name (as the support bundle).
    using sixm::launcher::hide_user_name;
    const auto v = hide_user_name("started; profile C:\\Users\\Jane Doe\\AppData\\Local\\SixM\\Launcher and c:/users/jane/x.log", "C:\\Users\\Jane Doe");
    check(!has(v, "Jane") && !has(v, "jane") && !has(v, "Doe") && has(v, "C:\\Users\\<user>\\AppData\\Local\\SixM\\Launcher") && has(v, "c:/users/<user>/x.log"),
          "user name removed from shown paths, either slash");
    const auto elsewhere = hide_user_name("saves in D:\\Home\\sam\\larp; D:\\Home\\sam2 stays", "D:\\Home\\sam\\");
    check(has(elsewhere, "%USERPROFILE%\\larp") && has(elsewhere, "D:\\Home\\sam2 stays"), "a profile folder outside \\Users reads %USERPROFILE%");
    check(hide_user_name("server 203.0.113.46:30122 joined", "C:\\Users\\x") == "server 203.0.113.46:30122 joined", "other log text unchanged");

    // Why Prepare-FreeroamHost.ps1 failed, from its stderr (backend.cpp prepare_install).
    using sixm::launcher::setup_failure_reason;
    auto f = setup_failure_reason("SIXM-ERROR: Select the official vodka-win64.zip of a VODKA release SixM supports (0.7.3).\r\n");
    check(f.script && f.text == "Select the official vodka-win64.zip of a VODKA release SixM supports (0.7.3).", "the script's SIXM-ERROR line is the reason, as written");
    // A throw outside the script's own handling, as Windows PowerShell 5.1 prints it to a pipe (wrapped at 120 columns).
    f = setup_failure_reason(
        "Load and save a free-roam game in your own LarpCity or VODKA first, then select that folder. This sentence is long \r\n"
        "enough to wrap the console line for sure.\r\n"
        "At C:\\Users\\<user>\\AppData\\Local\\SixM\\Prepare-FreeroamHost.ps1:2 char:1\r\n"
        "+ throw \"Load and save a free-roam game in your own LarpCity or VODKA f ...\r\n"
        "+ ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~\r\n"
        "    + CategoryInfo          : OperationStopped: (Load and save a... line for sure.:String) [], RuntimeException\r\n"
        "    + FullyQualifiedErrorId : Load and save a free-roam game in your own LarpCity or VODKA first, then select that fol \r\n"
        "   der. This sentence is long enough to wrap the console line for sure.\r\n \r\n");
    check(!f.script && f.text == "Load and save a free-roam game in your own LarpCity or VODKA first, then select that folder. This sentence is long "
                                 "enough to wrap the console line for sure.", "a PowerShell error: its message, wrapping undone, without position lines");
    f = setup_failure_reason(
        "C:\\SixM\\Prepare-FreeroamHost.ps1 : Cannot validate argument on parameter \r\n'HostId'. The argument \"c\" does not belong to the set \"a,b\".\r\n"
        "    + CategoryInfo          : InvalidData: (:) [Prepare-FreeroamHost.ps1], ParentContainsErrorRecordException\r\n");
    check(f.text == "Cannot validate argument on parameter 'HostId'. The argument \"c\" does not belong to the set \"a,b\".", "a parameter error without the script path");
    f = setup_failure_reason(
        "File C:\\SixM\\Prepare-FreeroamHost.ps1 cannot be loaded because running \r\nscripts is disabled on this system. For more information, see "
        "about_Execution_Policies at \r\nhttps:/go.microsoft.com/fwlink/?LinkID=135170.\r\n    + CategoryInfo          : SecurityError: (:) [], "
        "ParentContainsErrorRecordException\r\n    + FullyQualifiedErrorId : UnauthorizedAccess\r\n");
    check(has(f.text, "execution policy") && !has(f.text, "LinkID"), "an execution policy refusal says what to do");
    check(setup_failure_reason("").text.empty() && setup_failure_reason("\r\n \r\n").text.empty(), "nothing on stderr: no reason");
    check(setup_failure_reason("SIXM-ERROR: " + std::string(700, 'x')).text.size() == 600, "a reason is at most 600 bytes");
    check(sixm::launcher::utf8_prefix("ab\xC3\xA9", 3) == "ab", "cut on a character boundary");
#ifdef _WIN32
    raise_in(throw_bad_alloc);
    check(std::string(g_text) == "std::bad_alloc: bad allocation", "crash note: the C++ type and message of a std::bad_alloc");
    check(has(g_stack, "sixm_diagnostics_test.exe+0x") && has(g_stack, "KERNELBASE.dll+0x"), "crash note: the faulting thread's stack, module+offset");
    raise_in(throw_runtime_error);
    check(std::string(g_text) == "std::runtime_error: disk full", "crash note: a std::exception's message");
    raise_in(throw_int);
    check(std::string(g_text) == ".H", "crash note: a type that is no std::exception keeps the compiler's name");
    EXCEPTION_RECORD access{};
    access.ExceptionCode = EXCEPTION_ACCESS_VIOLATION;
    sixm::launcher::cxx_exception_text(&access, g_text, sizeof g_text);
    check(!g_text[0], "crash note: no C++ text for an access violation");
#endif
    std::printf(failures ? "%d failure(s)\n" : "diagnostics redaction: all checks passed\n", failures);
    return failures ? 1 : 0;
}
