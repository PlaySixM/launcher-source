#pragma once
// Sign-in cannot reach the account service: what is in the way, in the player's words. Players saw only "WinHTTP error
// 12175" (December 2026: DNS filters, provider "safe browsing", antivirus web protection), and staff had to explain it.
// Runs only after a request failed. It looks up the name, opens a TCP connection and closes it, and reads the verdict
// Windows already gave on the certificate (WINHTTP_CALLBACK_STATUS_SECURE_FAILURE). It never accepts a certificate Windows
// refused, sends nothing over the test connection and changes no setting. After a certificate that is out of date it asks
// the website for the time (one HTTP HEAD request).
// Our own service can be down too: the player's PC, DNS, filter, VPN or antivirus is named as the cause only when something
// seen here points to it. Everything else says first that SixM may be down.
#include "service.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <iphlpapi.h>

namespace sixm::launcher::net {

// Why one WinHTTP request failed. watch() has Windows' verdict on a refused certificate noted here; it stays refused.
struct Failure {
    DWORD error = 0;  // GetLastError
    DWORD tls = 0;    // WINHTTP_CALLBACK_STATUS_FLAG_*
};
inline void CALLBACK note_verdict(HINTERNET, DWORD_PTR context, DWORD status, LPVOID info, DWORD) {
    if (context && info && status == WINHTTP_CALLBACK_STATUS_SECURE_FAILURE)
        reinterpret_cast<Failure*>(context)->tls |= *static_cast<DWORD*>(info);
}
inline void watch(HINTERNET request, Failure& failure) {
    DWORD_PTR context = reinterpret_cast<DWORD_PTR>(&failure);
    if (WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context))
        WinHttpSetStatusCallback(request, note_verdict, WINHTTP_CALLBACK_FLAG_SECURE_FAILURE, 0);
}

// 0.2.48 (a player could not sign in: "did not answer in time", while the service answered in 0.15 s): a connection got 3 s,
// once. IPv6 that leads nowhere, a VPN that wakes up or a slow proxy search took longer. Now IPv4 is tried beside a slow IPv6,
// a connection gets longer, and a request that failed on its way is sent once more, without the proxy search.
// The connect time counts for each address of the service, so at most `addresses` are tried: a dead network is told within
// 40 s, and a join's ticket (one attempt) well within the 45 s its controller waits.
inline constexpr int attempts = 2, addresses = 3, once_more_ms = 20000;
struct Patience { int resolve, connect, send, receive; };
inline Patience patience(int attempt) { return attempt ? Patience{5000, 6000, 8000, 10000} : Patience{4000, 4000, 8000, 10000}; }
inline int longest_connect_ms(int attempt) { return patience(attempt).resolve + addresses * patience(attempt).connect; }
inline void be_patient(HINTERNET session, int attempt) {
#ifndef WINHTTP_OPTION_IPV6_FAST_FALLBACK
#define WINHTTP_OPTION_IPV6_FAST_FALLBACK 140
#endif
    BOOL on = TRUE; // Windows 10 2004 and later; refused before that, which changes nothing
    WinHttpSetOption(session, WINHTTP_OPTION_IPV6_FAST_FALLBACK, &on, sizeof on);
    const Patience p = patience(attempt);
    WinHttpSetTimeouts(session, p.resolve, p.connect, p.send, p.receive);
    DWORD tries = addresses;
    WinHttpSetOption(session, WINHTTP_OPTION_CONNECT_RETRIES, &tries, sizeof tries);
}
// `sent`: the whole request went out, so the service may have acted on it: only one that changes nothing is asked again.
inline bool once_more(int attempt, DWORD error, bool sent, bool reads_only, unsigned long long took_ms = 0) {
    if (attempt + 1 >= attempts || (sent && !reads_only) || took_ms > once_more_ms) return false;
    return error == ERROR_WINHTTP_TIMEOUT || error == ERROR_WINHTTP_CANNOT_CONNECT || error == ERROR_WINHTTP_NAME_NOT_RESOLVED ||
           error == ERROR_WINHTTP_CONNECTION_ERROR;
}

struct Evidence {
    DWORD error = 0;        // GetLastError of the failed request
    DWORD tls = 0;          // WINHTTP_CALLBACK_STATUS_FLAG_* of the certificate verdict
    bool resolved = false;  // the account service's name has an address
    bool local = false;     // that address is this PC, a private network or nowhere: a filter's answer
    bool ours = false;      // it is one of Cloudflare's, where SixM runs
    bool foreign = false;   // it is not, while the website's is: a provider or filter sends the player somewhere else
    bool reached = false;   // a TCP connection to it opened
    bool site = false;      // the website itself can be reached: the internet works
    bool offline = false;   // Windows itself reports no internet connection
    bool timed = false;     // the website told the time, asked after a certificate that is out of date
    std::int64_t clock_off_s = 0; // this PC's clock minus that time
    bool proxy = false;     // Windows is set to use a proxy
    std::string address;    // what the name led to, for support
};

enum class Kind { offline, dns_blocked, redirected, not_found, down, other_site, inspected, clock, certificate, cut, busy };

inline bool secure_error(DWORD e) { return e == ERROR_WINHTTP_SECURE_FAILURE || e == ERROR_WINHTTP_SECURE_CHANNEL_ERROR; }

// The certificates are renewed weeks before they end, so a clock that is wrong by less than a day is not what Windows
// refused one for.
inline bool clock_wrong(const Evidence& e) { return e.timed && std::llabs(e.clock_off_s) > 24 * 3600; }

inline Kind classify(const Evidence& e) {
    if (e.foreign) return Kind::redirected;
    if (secure_error(e.error)) {
        // A block page has its own certificate (another name); a program that opens HTTPS has the right name and an unknown issuer.
        if (e.local || (e.tls & WINHTTP_CALLBACK_STATUS_FLAG_CERT_CN_INVALID)) return Kind::other_site;
        if (e.tls & WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA) return Kind::inspected;
        if (e.tls & WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID) return clock_wrong(e) ? Kind::clock : Kind::certificate;
        return Kind::cut;
    }
    if (e.local) return Kind::dns_blocked;
    if (e.reached) return e.error == ERROR_WINHTTP_CONNECTION_ERROR ? Kind::cut : Kind::busy;
    if (e.site) return e.resolved ? Kind::down : Kind::not_found;
    return e.offline ? Kind::offline : Kind::down;
}
// Nothing seen here tells our service from the player's connection: SixM comes first, the PC after it.
inline bool ambiguous(Kind k) { return k == Kind::not_found || k == Kind::down || k == Kind::certificate || k == Kind::cut || k == Kind::busy; }

struct Advice {
    const char* id;
    const char* title;
    const char* text;
    std::vector<const char*> steps;
};

inline Advice advice(Kind kind, bool proxy = false) {
    static constexpr const char* filter = "Turn off the web filter of your internet provider or router (Safe Browsing, Advanced Security, Parental Control), or allow " SERVICE_AUTH_NAME " in it.";
    static constexpr const char* dns = "Change your DNS: Windows Settings > Network & internet > your connection > DNS server assignment > Edit > Manual > IPv4 > Preferred DNS 1.1.1.1.";
    static constexpr const char* doh = "On Windows 11, set DNS over HTTPS to On (automatic template) in the same window: some providers change plain DNS answers.";
    static constexpr const char* hotspot = "Try a phone hotspot. If sign-in works there, your home connection is blocking SixM.";
    static constexpr const char* antivirus = "In your antivirus, allow " SERVICE_AUTH_NAME " in web protection (HTTPS scanning). Leave the antivirus on.";
    static constexpr const char* vpn = "If you use a VPN, turn it off and try again.";
    static constexpr const char* cable = "Check your network cable or Wi-Fi.";
    static constexpr const char* wait = "Wait a few minutes, then try again. For news about outages, check " SERVICE_CHAT_NAME ".";
    Advice a{};
    switch (kind) {
    case Kind::offline:
        a = {"offline", "No internet connection", "Windows reports that this PC has no internet connection.",
             {cable, vpn, "If other sites open, SixM may be down right now. Check " SERVICE_CHAT_NAME "."}};
        break;
    case Kind::dns_blocked:
        a = {"dns_blocked", "Your DNS is blocking SixM sign-in", "Your DNS gives a wrong address for " SERVICE_AUTH_NAME ". Your account is fine.",
             {filter, dns, hotspot}};
        break;
    case Kind::redirected:
        a = {"redirected", "Your internet connection is blocking SixM sign-in",
             "Your internet provider or DNS sends " SERVICE_AUTH_NAME " to an address that is not SixM's. SixM and your account are fine.",
             {dns, doh, hotspot, filter, "A VPN gets around the block too."}};
        break;
    case Kind::not_found:
        a = {"not_found", "The address of SixM sign-in was not found",
             "SixM's sign-in may be down right now. If other players can sign in, your DNS or a web filter is holding back " SERVICE_AUTH_NAME ".",
             {wait, filter, dns, hotspot}};
        break;
    case Kind::down:
        a = {"down", "SixM cannot be reached",
             "SixM's sign-in may be down right now. If other players can sign in, something on this PC or its network is in the way.",
             {wait, cable, "If other sites open, allow SixM in your firewall.", vpn, hotspot}};
        break;
    case Kind::other_site:
        a = {"other_site", "A web filter is blocking SixM sign-in", "Another site answered instead of " SERVICE_AUTH_NAME ", so SixM stopped. Your account is fine.",
             {filter, dns, antivirus, hotspot}};
        break;
    case Kind::inspected:
        a = {"inspected", "Something is opening SixM's secure connection", "Windows does not trust the certificate it received. This is usually antivirus web protection, or a work or school network.",
             {antivirus, vpn, "Install the latest Windows updates.", hotspot}};
        break;
    case Kind::clock:
        a = {"clock", "Check the date and time on this PC", "The clock of this PC is wrong, so Windows does not accept the certificate of " SERVICE_AUTH_NAME ".",
             {"Windows Settings > Time & language > Date & time > Sync now."}};
        break;
    case Kind::certificate:
        a = {"certificate", "SixM sign-in has a certificate problem", "SixM's sign-in may be down right now: the certificate of " SERVICE_AUTH_NAME " is not valid today.",
             {wait, "If the date or time of this PC is wrong, set it: Windows Settings > Time & language > Date & time > Sync now."}};
        break;
    case Kind::cut:
        a = {"cut", "The sign-in connection was cut off", "SixM's sign-in may be down right now. If other players can sign in, a web filter, a VPN or antivirus web protection is in the way.",
             {wait, vpn, antivirus, filter, hotspot}};
        break;
    case Kind::busy:
        a = {"busy", "SixM sign-in did not answer", "SixM's sign-in may be down right now: the connection works, but there was no answer in time.",
             {wait, hotspot}};
        break;
    }
    if (proxy && kind != Kind::clock && kind != Kind::certificate)
        a.steps.insert(a.steps.begin() + (ambiguous(kind) ? 1 : 0), "Windows is set to use a proxy. If you did not set it, turn it off: Settings > Network & internet > Proxy.");
    return a;
}

// One line for a screenshot or a support message: nothing about the player.
inline std::string detail(const std::string& host, const Evidence& e) {
    std::string out = host + " \xc2\xb7 WinHTTP " + std::to_string(e.error);
    if (secure_error(e.error)) {
        if (e.tls & WINHTTP_CALLBACK_STATUS_FLAG_CERT_CN_INVALID) out += " \xc2\xb7 other name";
        if (e.tls & WINHTTP_CALLBACK_STATUS_FLAG_INVALID_CA) out += " \xc2\xb7 unknown issuer";
        if (e.tls & WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID) out += " \xc2\xb7 date";
        if (e.tls & WINHTTP_CALLBACK_STATUS_FLAG_SECURITY_CHANNEL_ERROR) out += " \xc2\xb7 no TLS";
    }
    out += e.resolved ? " \xc2\xb7 DNS " + e.address : std::string(" \xc2\xb7 no DNS answer");
    if (e.foreign) out += " \xc2\xb7 not SixM's address";
    out += e.reached ? " \xc2\xb7 TCP ok" : " \xc2\xb7 TCP failed";
    out += e.site ? " \xc2\xb7 " SERVICE_SITE_NAME " ok" : " \xc2\xb7 " SERVICE_SITE_NAME " failed";
    if (e.offline) out += " \xc2\xb7 Windows: no internet";
    if (e.timed) out += " \xc2\xb7 clock off by " + std::to_string(e.clock_off_s) + " s";
    if (e.proxy) out += " \xc2\xb7 proxy";
    return out;
}

// 127.x, 0.x, 10.x, 172.16-31.x, 192.168.x, 169.254.x, 100.64-127.x; ::, ::1, fc00::/7, fe80::/10, mapped IPv4.
inline bool local_v4(const unsigned char* b) {
    return b[0] == 0 || b[0] == 127 || b[0] == 10 || (b[0] == 172 && (b[1] & 0xF0) == 16) || (b[0] == 192 && b[1] == 168) ||
           (b[0] == 169 && b[1] == 254) || (b[0] == 100 && (b[1] & 0xC0) == 64);
}
inline bool local_address(const sockaddr* a) {
    if (a->sa_family == AF_INET) return local_v4(reinterpret_cast<const unsigned char*>(&reinterpret_cast<const sockaddr_in*>(a)->sin_addr));
    if (a->sa_family != AF_INET6) return false;
    const auto& v6 = reinterpret_cast<const sockaddr_in6*>(a)->sin6_addr;
    if (IN6_IS_ADDR_V4MAPPED(&v6)) return local_v4(v6.u.Byte + 12);
    return IN6_IS_ADDR_UNSPECIFIED(&v6) || IN6_IS_ADDR_LOOPBACK(&v6) || (v6.u.Byte[0] & 0xFE) == 0xFC || IN6_IS_ADDR_LINKLOCAL(&v6);
}

// The address ranges Cloudflare publishes (cloudflare.com/ips), where the official services run; also behind NAT64.
inline bool cloudflare_address(const sockaddr* a) {
    struct V4 { unsigned long net; int bits; };
    static constexpr V4 v4[] = {{0xADF53000, 20}, {0x6715F400, 22}, {0x6716C800, 22}, {0x671F0400, 22}, {0x8D654000, 18}, {0x6CA2C000, 18}, {0xBE5DF000, 20}, {0xBC726000, 20},
                                {0xC5EAF000, 22}, {0xC6298000, 17}, {0xA29E0000, 15}, {0x68100000, 13}, {0x68180000, 14}, {0xAC400000, 13}, {0x83004800, 22}};
    const auto in_v4 = [](const unsigned char* b) {
        const unsigned long ip = static_cast<unsigned long>(b[0]) << 24 | b[1] << 16 | b[2] << 8 | b[3];
        for (const auto& r : v4)
            if ((ip ^ r.net) >> (32 - r.bits) == 0) return true;
        return false;
    };
    if (a->sa_family == AF_INET) return in_v4(reinterpret_cast<const unsigned char*>(&reinterpret_cast<const sockaddr_in*>(a)->sin_addr));
    if (a->sa_family != AF_INET6) return false;
    const auto& v6 = reinterpret_cast<const sockaddr_in6*>(a)->sin6_addr;
    const unsigned char* b = v6.u.Byte;
    static constexpr unsigned char nat64[12] = {0x00, 0x64, 0xff, 0x9b};
    if (IN6_IS_ADDR_V4MAPPED(&v6) || std::equal(nat64, nat64 + 12, b)) return in_v4(b + 12);
    const unsigned long head = static_cast<unsigned long>(b[0]) << 24 | b[1] << 16 | b[2] << 8 | b[3];
    for (const unsigned long net : {0x2400CB00ul, 0x26064700ul, 0x2803F800ul, 0x2405B500ul, 0x24058100ul, 0x2C0FF248ul})
        if (head == net) return true;
    return (head & 0xFFFFFFF8ul) == 0x2A0698C0ul;
}

// The addresses to try: the first of each family, so that a broken IPv6 route never hides a working IPv4 one.
inline std::vector<const ADDRINFOW*> one_of_each(const ADDRINFOW* list) {
    std::vector<const ADDRINFOW*> out;
    for (const ADDRINFOW* a = list; a; a = a->ai_next) {
        bool have = a->ai_family != AF_INET && a->ai_family != AF_INET6;
        for (const auto* b : out) have = have || b->ai_family == a->ai_family;
        if (!have) out.push_back(a);
    }
    return out;
}

// Looks a name up and opens one TCP connection, closed again without sending anything. At most `wait_ms` for each address,
// one address of each family.
inline bool reach(const std::wstring& host, const wchar_t* port, int wait_ms, Evidence* e) {
    ADDRINFOW hints{}, *list = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_ADDRCONFIG;
    if (GetAddrInfoW(host.c_str(), port, &hints, &list) != 0 || !list) return false;
    bool ok = false;
    const auto tries = one_of_each(list);
    if (e) {
        e->resolved = !tries.empty();
        for (const auto* a : tries) {
            char text[64]{};
            const void* raw = a->ai_family == AF_INET ? static_cast<const void*>(&reinterpret_cast<sockaddr_in*>(a->ai_addr)->sin_addr)
                                                      : &reinterpret_cast<sockaddr_in6*>(a->ai_addr)->sin6_addr;
            InetNtopA(a->ai_family, raw, text, sizeof text);
            if (!e->address.empty()) e->address += ' ';
            e->address += text;
            e->local = e->local || local_address(a->ai_addr);
            e->ours = e->ours || cloudflare_address(a->ai_addr);
        }
    }
    for (const auto* a : tries) {
        if (ok) break;
        const SOCKET s = ::socket(a->ai_family, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) continue;
        u_long nonblocking = 1;
        ioctlsocket(s, FIONBIO, &nonblocking);
        if (::connect(s, a->ai_addr, static_cast<int>(a->ai_addrlen)) == 0) ok = true;
        else if (WSAGetLastError() == WSAEWOULDBLOCK) {
            fd_set writable, failed;
            FD_ZERO(&writable);
            FD_ZERO(&failed);
            FD_SET(s, &writable);
            FD_SET(s, &failed);
            timeval wait{wait_ms / 1000, (wait_ms % 1000) * 1000};
            ok = ::select(0, nullptr, &writable, &failed, &wait) > 0 && FD_ISSET(s, &writable);
        }
        closesocket(s);
    }
    FreeAddrInfoW(list);
    return ok;
}

// What Windows says about this PC's connection (the network icon): only "none" and "local network only" count as offline.
// Loaded by name: Windows 10 before 2004 does not have it, and "not known" is not offline.
inline bool no_internet(int level) { return level == NetworkConnectivityLevelHintNone || level == NetworkConnectivityLevelHintLocalAccess; }
inline bool windows_offline() {
    const HMODULE dll = LoadLibraryExW(L"iphlpapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) return false;
    NL_NETWORK_CONNECTIVITY_HINT hint{};
    const auto ask = reinterpret_cast<DWORD(WINAPI*)(NL_NETWORK_CONNECTIVITY_HINT*)>(
        reinterpret_cast<void*>(GetProcAddress(dll, "GetNetworkConnectivityHint")));
    const bool offline = ask && ask(&hint) == NO_ERROR && no_internet(hint.ConnectivityLevel);
    FreeLibrary(dll);
    return offline;
}

// This PC's clock against the Date header of a site, over plain HTTP: with a wrong clock no HTTPS site can be reached.
// Used for the advice only, never to accept a certificate.
inline bool ask_time(const std::wstring& site, INTERNET_PORT port, std::int64_t& off_s) {
    const HINTERNET session = WinHttpOpen(L"SixM-Launcher/0.3", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return false;
    WinHttpSetTimeouts(session, 2500, 2500, 2500, 2500);
    bool ok = false;
    const HINTERNET conn = WinHttpConnect(session, site.c_str(), port, 0);
    const HINTERNET req = conn ? WinHttpOpenRequest(conn, L"HEAD", L"/", nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0) : nullptr;
    if (req) {
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER; // the answer is a redirect to https; its header is enough
        WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy);
        SYSTEMTIME said{};
        DWORD size = sizeof said;
        FILETIME theirs{}, ours{};
        if (WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(req, nullptr) &&
            WinHttpQueryHeaders(req, WINHTTP_QUERY_DATE | WINHTTP_QUERY_FLAG_SYSTEMTIME, WINHTTP_HEADER_NAME_BY_INDEX, &said, &size, WINHTTP_NO_HEADER_INDEX) &&
            SystemTimeToFileTime(&said, &theirs)) {
            GetSystemTimeAsFileTime(&ours);
            const auto ticks = [](const FILETIME& t) { return static_cast<std::int64_t>((static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime); };
            off_s = (ticks(ours) - ticks(theirs)) / 10'000'000;
            ok = true;
        }
        WinHttpCloseHandle(req);
    }
    if (conn) WinHttpCloseHandle(conn);
    WinHttpCloseHandle(session);
    return ok;
}

// A problem shown on the page: every answer from the service ends it, a failure that was not looked into leaves it alone.
enum class Shown { keep, clear, replace };
inline Shown after_call(bool our_service, bool answered, bool looked_into) {
    return !our_service ? Shown::keep : looked_into ? Shown::replace : answered ? Shown::clear : Shown::keep;
}

inline Evidence examine(const std::wstring& host, const std::wstring& site, DWORD error, DWORD tls) {
    Evidence e;
    e.error = error;
    e.tls = tls;
    e.reached = reach(host, L"443", 2500, &e);
    Evidence home;
    e.site = reach(site, L"443", 2500, &home);
    // Only while the website itself is where it should be: a VPN's stand-in addresses, or SixM moving, are no block.
    e.foreign = e.resolved && !e.local && !e.ours && home.ours;
    if (!e.reached && !e.site) e.offline = windows_offline();
    if (secure_error(error) && (tls & WINHTTP_CALLBACK_STATUS_FLAG_CERT_DATE_INVALID)) e.timed = ask_time(site, INTERNET_DEFAULT_HTTP_PORT, e.clock_off_s);
    WINHTTP_CURRENT_USER_IE_PROXY_CONFIG proxy{};
    if (WinHttpGetIEProxyConfigForCurrentUser(&proxy)) {
        e.proxy = proxy.lpszProxy && *proxy.lpszProxy;
        for (LPWSTR p : {proxy.lpszAutoConfigUrl, proxy.lpszProxy, proxy.lpszProxyBypass})
            if (p) GlobalFree(p);
    }
    return e;
}

}  // namespace sixm::launcher::net
