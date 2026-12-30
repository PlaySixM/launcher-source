// cl /std:c++20 /EHsc /I.. native_request_test.cpp && native_request_test.exe
#include "../native_request.hpp"
#ifdef _WIN32
#include "../native_request_win.hpp"
#include <fstream>
#endif
#include <cstdio>

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) { std::printf("FAIL %s\n", what); ++failures; }
}

int wmain(int argc, wchar_t** argv) {
    using namespace sixm::launcher;
    if (argc == 4) {
        const auto started = native_process_start(static_cast<DWORD>(std::stoul(argv[1])), argv[2]);
        return !started.empty() && std::wstring(started.begin(), started.end()) == argv[3] ? 0 : 1;
    }
    check(can_consume_native_join("idle", false), "rejoin after launcher Leave without a final progress event");
    check(can_consume_native_join("failed", false), "retry after failure before the controller launched");
    for (const char* state : {"launching", "handshaking", "disconnecting", "connected"})
        check(!can_consume_native_join(state, false), "a session in progress cannot take a menu request");
    check(!can_consume_native_join("failed", true), "wait for the old controller to release its profile");
#ifdef _WIN32
    wchar_t executable[MAX_PATH]{}, temp[MAX_PATH]{}, name[MAX_PATH]{};
    check(GetModuleFileNameW(nullptr, executable, MAX_PATH) != 0, "test process path");
    const auto start = native_process_start(GetCurrentProcessId(), executable);
    check(std::regex_match(start, std::regex(R"([0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{7}Z)")), "Windows process returns controller-compatible UTC creation time");
    check(native_process_start(GetCurrentProcessId(), L"unrelated.exe").empty(), "a different executable cannot rejoin");
    if (GetTempPathW(MAX_PATH, temp) && GetTempFileNameW(temp, L"smr", 0, name)) {
        const std::filesystem::path path(name);
        { std::ofstream out(path, std::ios::binary); out << "record"; }
        check(read_native_record(path, false) == "record", "ownership record can be retained");
        check(read_native_record(path, true) == "record" && !std::filesystem::exists(path), "request consumed by handle");
        { std::ofstream out(path, std::ios::binary); out << std::string(257, 'X'); }
        check(!read_native_record(path, true) && !std::filesystem::exists(path), "oversized request discarded");
        check(!read_native_record(path, true), "no replay");
    } else check(false, "temporary request file available");
#endif
    NativeRequest r;
    const std::string good = R"({"schema":"sixm.native-request.v1","action":"play_online","serial":42,"pid":1234,"stamp":1765500000000})";
    check(parse_native_request(good, r) && r.serial == 42 && r.pid == 1234 && r.stampMs == 1765500000000ull, "the module's request");
    for (const char* bad : {
             R"({"schema":"sixm.native-request.v1","action":"leave","serial":42,"pid":1234,"stamp":1})",
             R"({"schema":"sixm.native-request.v2","action":"play_online","serial":42,"pid":1234,"stamp":1})",
             R"({"schema":"sixm.native-request.v1","action":"play_online","serial":0,"pid":1234,"stamp":1})",
             R"({"schema":"sixm.native-request.v1","action":"play_online","serial":42,"pid":0,"stamp":1})",
             R"({"schema":"sixm.native-request.v1","action":"play_online","serial":42,"pid":99999999999,"stamp":1})",
             R"( {"schema":"sixm.native-request.v1","action":"play_online","serial":42,"pid":1234,"stamp":1})",
             R"({"schema":"sixm.native-request.v1","action":"play_online","serial":42,"pid":1234,"stamp":1,"x":1})",
             "", "{}"}) {
        check(!parse_native_request(bad, r), bad);
    }
    parse_native_request(good, r);
    const std::uint64_t now = 1765500010000ull;
    check(accept_native_request(r, 1234, now, 0), "fresh request from the owned game");
    check(!accept_native_request(r, 999, now, 0), "another process");
    check(!accept_native_request(r, 0, now, 0), "no owned game");
    check(!accept_native_request(r, 1234, now, 43), "older request replayed");
    check(!accept_native_request(r, 1234, now, 42), "the same serial again");
    check(!accept_native_request(r, 1234, r.stampMs + 31000, 0), "stale");
    check(!accept_native_request(r, 1234, r.stampMs - 6000, 0), "from the future");
    check(accept_native_request(r, 1234, r.stampMs - 2000, 0), "small clock slack");
    std::printf(failures ? "%d failure(s)\n" : "native request: all checks passed\n", failures);
    return failures ? 1 : 0;
}
