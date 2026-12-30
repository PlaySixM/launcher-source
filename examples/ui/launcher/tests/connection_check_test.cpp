// What stands between the launcher and the account service (connection_check.hpp). No request leaves this PC: the lookups are
// for localhost, a name that cannot exist (.invalid) and a loopback port.
#include "../connection_check.hpp"

#include <cstdio>
#include <set>
#include <thread>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winhttp.lib")

namespace net = sixm::launcher::net;
static int failed = 0;
static void check(bool ok, const char* what) {
    std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what);
    if (!ok) ++failed;
}
static net::Evidence ev(DWORD error, DWORD tls = 0, bool resolved = true, bool reached = true, bool site = true, bool local = false) {
    net::Evidence e;
    e.error = error; e.tls = tls; e.resolved = resolved; e.reached = reached; e.site = site; e.local = local;
    return e;
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0); // a step that hangs shows its name
    using K = net::Kind;
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
    constexpr DWORD tls = ERROR_WINHTTP_SECURE_FAILURE, cn = WINHTTP_CALLBACK_STATUS_FLAG_CERT_CN_INVALID,
                    ca = WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA, date = WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID,
                    channel = WINHTTP_CALLBACK_STATUS_FLAG_SECURITY_CHANNEL_ERROR;
    check(net::classify(ev(tls, cn)) == K::other_site, "another name on the certificate (a DNS filter's block page)");
    check(net::classify(ev(tls, cn | ca)) == K::other_site, "a block page with its own issuer");
    check(net::classify(ev(tls, ca)) == K::inspected, "the right name from an unknown issuer (antivirus, a work proxy)");
    auto dated = ev(tls, date);
    check(net::classify(dated) == K::certificate, "a date outside the certificate's, the time not known: ours");
    dated.timed = true;
    dated.clock_off_s = 3600;
    check(net::classify(dated) == K::certificate, "the same with a right clock: our certificate is out of date");
    dated.clock_off_s = 40 * 86400;
    check(net::classify(dated) == K::clock, "a clock 40 days ahead");
    dated.clock_off_s = -400LL * 86400;
    check(net::classify(dated) == K::clock, "a clock a year behind");
    check(net::classify(ev(tls, channel)) == K::cut && net::classify(ev(tls)) == K::cut, "12175 without a certificate verdict");
    check(net::classify(ev(ERROR_WINHTTP_CONNECTION_ERROR)) == K::cut, "a connection reset during the handshake");
    check(net::classify(ev(ERROR_WINHTTP_NAME_NOT_RESOLVED, 0, false, false, true)) == K::not_found, "no address, the website works");
    auto gone = ev(ERROR_WINHTTP_NAME_NOT_RESOLVED, 0, false, false, false);
    check(net::classify(gone) == K::down, "no address, nothing works, Windows is online: SixM or the PC");
    gone.offline = true;
    check(net::classify(gone) == K::offline, "the same, and Windows reports no internet");
    check(net::classify(ev(ERROR_WINHTTP_CANNOT_CONNECT, 0, true, false, true, true)) == K::dns_blocked, "0.0.0.0 instead of the address");
    check(net::classify(ev(ERROR_WINHTTP_CANNOT_CONNECT, 0, true, false, false, true)) == K::dns_blocked, "0.0.0.0 for both names");
    check(net::classify(ev(ERROR_WINHTTP_CANNOT_CONNECT, 0, true, false, true)) == K::down, "no connection, the website works");
    check(net::classify(ev(ERROR_WINHTTP_TIMEOUT, 0, true, false, false)) == K::down, "no connection to either (Cloudflare down, or their addresses blocked)");
    check(net::no_internet(NetworkConnectivityLevelHintNone) && net::no_internet(NetworkConnectivityLevelHintLocalAccess) &&
              !net::no_internet(NetworkConnectivityLevelHintUnknown) && !net::no_internet(NetworkConnectivityLevelHintInternetAccess) &&
              !net::no_internet(NetworkConnectivityLevelHintConstrainedInternetAccess) && !net::no_internet(NetworkConnectivityLevelHintHidden),
          "offline only when Windows says so");
    check(net::classify(ev(ERROR_WINHTTP_TIMEOUT)) == K::busy, "it connects now: slow, not blocked");

    std::set<std::string> ids;
    bool words = true;
    bool ours_first = true;
    for (K k : {K::offline, K::dns_blocked, K::redirected, K::not_found, K::down, K::other_site, K::inspected, K::clock, K::certificate, K::cut, K::busy}) {
        const auto a = net::advice(k);
        // Whatever our own service can cause: that SixM may be down comes first, waiting is the first step (also with a
        // proxy), and the title accuses nothing on the PC.
        if (net::ambiguous(k)) {
            const std::string title = a.title;
            ours_first = ours_first && std::string(a.text).rfind("SixM's sign-in may be down right now", 0) == 0;
            for (const bool proxy : {false, true}) ours_first = ours_first && std::string(net::advice(k, proxy).steps[0]).rfind("Wait a few minutes", 0) == 0;
            for (const char* pc : {"DNS", "filter", "VPN", "antivirus", "PC", "clock", "internet"}) ours_first = ours_first && title.find(pc) == std::string::npos;
        }
        ids.insert(a.id);
        const std::string all = std::string(a.title) + a.text;
        words = words && !a.steps.empty() && all.find("WinHTTP") == std::string::npos && all.find("12175") == std::string::npos;
        for (const char* s : a.steps) words = words && std::string(s).find("disable") == std::string::npos;
    }
    check(ours_first, "a fault that can be ours: says so first, the PC steps come after waiting");
    check(ids.size() == 11 && words, "every cause has its own words and something to try, and none is an error number");
    check(net::advice(K::cut, true).steps.size() == net::advice(K::cut).steps.size() + 1, "a proxy set in Windows is named");
    check(std::string(net::advice(K::other_site, true).steps[0]).find("proxy") != std::string::npos, "first, when something on the PC is in the way");

    // The panel on Play: any answer from the service ends it, also to a join ticket (never looked into itself).
    using S = net::Shown;
    check(net::after_call(true, true, false) == S::clear, "an answer ends the problem");
    check(net::after_call(true, false, false) == S::keep, "a join ticket that failed leaves it");
    check(net::after_call(true, false, true) == S::replace, "a failure that was looked into replaces it");
    check(net::after_call(false, true, false) == S::keep, "another service says nothing about it");

    auto e = ev(tls, cn);
    e.address = "192.0.2.7";
    const auto line = net::detail("auth.example.test", e);
    check(line.find("12175") != std::string::npos && line.find("other name") != std::string::npos && line.find("192.0.2.7") != std::string::npos,
          "the line for support keeps the numbers");

    sockaddr_in a{};
    a.sin_family = AF_INET;
    const auto local = [&](const char* ip) { InetPtonA(AF_INET, ip, &a.sin_addr); return net::local_address(reinterpret_cast<sockaddr*>(&a)); };
    check(local("0.0.0.0") && local("127.0.0.1") && local("192.168.1.1") && local("172.16.0.1") && local("100.64.0.1"), "addresses a filter answers with");
    check(!local("104.21.3.4") && !local("172.67.1.1") && !local("172.32.0.1") && !local("100.128.0.1"), "public addresses are not");

    // A provider that blocks a site answers with an address of its own network, and nothing there answers in time (12002).
    const auto cf = [&](const char* ip) { InetPtonA(AF_INET, ip, &a.sin_addr); return net::cloudflare_address(reinterpret_cast<sockaddr*>(&a)); };
    check(cf("104.21.3.4") && cf("172.67.1.1") && cf("104.16.0.1") && cf("104.27.255.254") && cf("162.159.1.1") && cf("188.114.97.3") && cf("131.0.75.9"), "Cloudflare's addresses");
    check(!cf("203.0.113.181") && !cf("198.51.100.11") && !cf("104.28.0.1") && !cf("172.72.0.1") && !cf("198.18.0.5") && !cf("0.0.0.0"), "other addresses are not");
    sockaddr_in6 six{};
    six.sin6_family = AF_INET6;
    const auto cf6 = [&](const char* ip) { InetPtonA(AF_INET6, ip, &six.sin6_addr); return net::cloudflare_address(reinterpret_cast<sockaddr*>(&six)); };
    check(cf6("2606:4700:3031::ac43:1") && cf6("2a06:98c1:3120::3") && cf6("64:ff9b::6815:304") && !cf6("2a00:1450::1") && !cf6("64:ff9b::cb00:71b5"), "the same for IPv6");
    for (const DWORD error : {static_cast<DWORD>(ERROR_WINHTTP_TIMEOUT), static_cast<DWORD>(ERROR_WINHTTP_CANNOT_CONNECT), static_cast<DWORD>(ERROR_WINHTTP_SECURE_FAILURE)})
        for (const bool open : {false, true}) {
            auto moved = ev(error, error == ERROR_WINHTTP_SECURE_FAILURE ? cn : 0, true, open);
            moved.foreign = true;
            check(net::classify(moved) == K::redirected, "sent to an address that is not SixM's");
        }
    check(!net::ambiguous(K::redirected) && std::string(net::advice(K::redirected).steps[0]).find("1.1.1.1") != std::string::npos, "it says so plainly, DNS first");

    // Both IPv6 addresses first in the list: IPv4 is still tried, and each family once.
    {
        ADDRINFOW list[4]{};
        const int family[] = {AF_INET6, AF_INET6, AF_INET, AF_INET};
        for (int i = 0; i < 4; ++i) list[i].ai_family = family[i], list[i].ai_next = i < 3 ? &list[i + 1] : nullptr;
        const auto tries = net::one_of_each(list);
        check(tries.size() == 2 && tries[0] == &list[0] && tries[1] == &list[2], "one address of each family");
    }

    // The real probe, on this PC only.
    const SOCKET ls = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    InetPtonA(AF_INET, "127.0.0.1", &a.sin_addr);
    a.sin_port = 0;
    int len = sizeof a;
    ::bind(ls, reinterpret_cast<sockaddr*>(&a), sizeof a);
    ::listen(ls, 1);
    getsockname(ls, reinterpret_cast<sockaddr*>(&a), &len);
    const std::wstring port = std::to_wstring(ntohs(a.sin_port));
    net::Evidence r;
    check(net::reach(L"127.0.0.1", port.c_str(), 1000, &r) && r.resolved && r.local && r.address == "127.0.0.1", "an open port is reached");
    closesocket(ls);
    net::Evidence closed;
    check(!net::reach(L"127.0.0.1", port.c_str(), 1000, &closed) && closed.resolved, "a closed port is not");
    net::Evidence none;
    check(!net::reach(L"auth.sixm.invalid", L"443", 1000, &none) && !none.resolved, "a name without an address");
    // The clock against a site's Date header: a small HTTP server on this PC that says it is an hour earlier.
    {
        const SOCKET web = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        a.sin_port = 0;
        len = sizeof a;
        ::bind(web, reinterpret_cast<sockaddr*>(&a), sizeof a);
        ::listen(web, 2);
        getsockname(web, reinterpret_cast<sockaddr*>(&a), &len);
        std::thread server([web] {
            const SOCKET c = ::accept(web, nullptr, nullptr);
            char in[1024];
            ::recv(c, in, sizeof in, 0);
            FILETIME now;
            GetSystemTimeAsFileTime(&now);
            const auto then = ((static_cast<std::uint64_t>(now.dwHighDateTime) << 32) | now.dwLowDateTime) - 3600ULL * 10'000'000;
            const FILETIME ft{static_cast<DWORD>(then), static_cast<DWORD>(then >> 32)};
            SYSTEMTIME st;
            FileTimeToSystemTime(&ft, &st);
            wchar_t date[WINHTTP_TIME_FORMAT_BUFSIZE / sizeof(wchar_t)];
            WinHttpTimeFromSystemTime(&st, date);
            std::string head = "HTTP/1.1 301 Moved Permanently\r\nLocation: https://sixm.invalid/\r\nContent-Length: 0\r\nConnection: close\r\nDate: ";
            for (const wchar_t* p = date; *p; ++p) head += static_cast<char>(*p);
            head += "\r\n\r\n";
            ::send(c, head.data(), static_cast<int>(head.size()), 0);
            ::shutdown(c, SD_SEND);
            while (::recv(c, in, sizeof in, 0) > 0) {}
            closesocket(c);
        });
        std::int64_t off = 0;
        const bool told = net::ask_time(L"127.0.0.1", ntohs(a.sin_port), off);
        closesocket(web);
        server.join();
        check(told && off >= 3590 && off <= 3610, "the clock against the Date header, the redirect not followed");
        check(!net::ask_time(L"127.0.0.1", ntohs(a.sin_port), off), "no answer: the time is not known");
    }
    check(net::once_more(0, ERROR_WINHTTP_TIMEOUT, false, false) && net::once_more(0, ERROR_WINHTTP_CANNOT_CONNECT, false, false) &&
              net::once_more(0, ERROR_WINHTTP_NAME_NOT_RESOLVED, false, false) && net::once_more(0, ERROR_WINHTTP_TIMEOUT, true, true),
          "a request that failed on its way is sent once more, and so is a question");
    check(!net::once_more(0, ERROR_WINHTTP_TIMEOUT, true, false) && !net::once_more(1, ERROR_WINHTTP_TIMEOUT, false, true) &&
              !net::once_more(0, ERROR_WINHTTP_SECURE_FAILURE, false, true),
          "never a sign-in the service may have seen, never a third time, never after a refused certificate");
    check(!net::once_more(0, ERROR_WINHTTP_TIMEOUT, false, true, net::once_more_ms + 1), "a request that took long already is not sent again");
    check(net::longest_connect_ms(0) + net::longest_connect_ms(1) <= 40000 && net::longest_connect_ms(0) + net::patience(0).receive <= 30000,
          "a dead network is told within 40 s, and a join's ticket within its controller's wait");
    {
        const HINTERNET s = WinHttpOpen(L"SixM test", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        BOOL on = TRUE;
        net::be_patient(s, 0);
        check(s && WinHttpSetOption(s, WINHTTP_OPTION_IPV6_FAST_FALLBACK, &on, sizeof on), "Windows takes the IPv4 beside a slow IPv6");
        if (s) WinHttpCloseHandle(s);
    }
    WSACleanup();
    std::printf(failed ? "%d failed\n" : "connection check passed\n", failed);
    return failed ? 1 : 0;
}
