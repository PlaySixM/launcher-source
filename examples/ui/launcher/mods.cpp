// SixM launcher (C017): local mod library, presets, server modification policies. See mods.hpp.
#include "mods.hpp"
#include "inflate.hpp"

#include "graphics.hpp" // atomic_write, safe_destination

#include <windows.h>
#include <bcrypt.h>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <fstream>
#include <set>

namespace sixm_launcher::mods {

namespace fs = std::filesystem;
namespace json = msix::ui::json;

namespace {

Value obj(std::initializer_list<json::Member> m) { return Value::object(m); }

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool valid_utf8(const std::string& s) {
    const auto* p = reinterpret_cast<const unsigned char*>(s.data());
    std::size_t i = 0;
    while (i < s.size()) {
        const unsigned c = p[i];
        const std::size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!len || i + len > s.size()) return false;
        for (std::size_t k = 1; k < len; ++k)
            if ((p[i + k] >> 6) != 2) return false;
        i += len;
    }
    return true;
}
/// Text from a manifest or a server: valid UTF-8, no control characters, at most `max` bytes.
std::string clean(const std::string& s, std::size_t max) {
    if (!valid_utf8(s)) return {};
    std::string out;
    for (unsigned char c : s)
        if (c >= 0x20 && c != 0x7f) out += static_cast<char>(c);
    if (out.size() > max) {
        out.resize(max);
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();
        if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0) out.pop_back();
    }
    return out;
}
bool token(const std::string& s, std::size_t max = 64) {
    return !s.empty() && s.size() <= max &&
           s.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._-") == std::string::npos && s.front() != '.' && s.front() != '-';
}
bool hex64(const std::string& s) {
    return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}
/// A library identity: "m-" and 16 lower-case hex digits. It names a folder, so nothing else is accepted.
bool valid_lid(const std::string& s) {
    return s.size() == 18 && s.rfind("m-", 0) == 0 && s.find_first_not_of("0123456789abcdef", 2) == std::string::npos;
}
/// An https address that is safe to hand to the browser: RFC 3986 characters only, no quotes, spaces,
/// backslashes or other characters that could escape the browser's command line.
bool safe_url(const std::string& s) {
    if (s.size() < 12 || s.size() > 300 || s.rfind("https://", 0) != 0) return false;
    static const char* ok = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._~:/?#[]@!$&()*+,;=%";
    if (s.find_first_not_of(ok) != std::string::npos) return false;
    const std::string host = s.substr(8, s.find_first_of("/?#", 8) - 8);
    return !host.empty() && host.find('@') == std::string::npos && host.front() != '.' && host.front() != '-';
}
/// No folder between root (exclusive) and p (exclusive) is a link.
bool no_links_between(const fs::path& root, const fs::path& p) {
    const fs::path r = root.lexically_normal();
    for (fs::path q = p.lexically_normal().parent_path(); q != r && q.has_relative_path() && q != q.parent_path(); q = q.parent_path()) {
        const DWORD a = GetFileAttributesW(q.c_str());
        if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    }
    return true;
}
std::string hex(const unsigned char* p, std::size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (std::size_t i = 0; i < n; ++i) {
        s += d[p[i] >> 4];
        s += d[p[i] & 15];
    }
    return s;
}

// ---- SHA-256 (CNG) --------------------------------------------------------------------------------------
struct Sha256 {
    BCRYPT_HASH_HANDLE h = nullptr;
    Sha256() { BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h, nullptr, 0, nullptr, 0, 0); }
    ~Sha256() {
        if (h) BCryptDestroyHash(h);
    }
    void add(const void* p, std::size_t n) {
        if (h && n) BCryptHashData(h, static_cast<PUCHAR>(const_cast<void*>(p)), static_cast<ULONG>(n), 0);
    }
    std::string done() {
        unsigned char out[32]{};
        if (h) BCryptFinishHash(h, out, sizeof(out), 0);
        return hex(out, sizeof(out));
    }
};
std::string sha256_of(const std::string& data) {
    Sha256 s;
    s.add(data.data(), data.size());
    return s.done();
}
std::optional<std::string> sha256_file(const fs::path& p, std::uint64_t& size) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return std::nullopt;
    Sha256 s;
    std::vector<char> buf(1 << 16);
    size = 0;
    while (f) {
        f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const auto n = static_cast<std::size_t>(f.gcount());
        s.add(buf.data(), n);
        size += n;
    }
    return s.done();
}
std::optional<std::string> read_all(const fs::path& p, std::uint64_t limit) {
    std::error_code ec;
    const auto size = fs::file_size(p, ec);
    if (ec || size > limit) return std::nullopt;
    std::ifstream f(p, std::ios::binary);
    if (!f) return std::nullopt;
    std::string data(static_cast<std::size_t>(size), '\0');
    f.read(data.data(), static_cast<std::streamsize>(size));
    if (static_cast<std::uint64_t>(f.gcount()) != size) return std::nullopt;
    return data;
}

// ---- CRC-32 and DEFLATE (inflate.hpp), for reading ZIP archives without running anything ------------------
std::uint32_t crc32(const unsigned char* p, std::size_t n) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t c = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

/// Unpacks `in` into `out`, refusing more than `limit` bytes of output.
bool inflate(const unsigned char* in, std::size_t n, std::string& out, std::uint64_t limit) {
    out.clear();
    return !sixm::Inflater(in, n).run(out, limit);
}

// ---- ZIP central directory ------------------------------------------------------------------------------
struct ZipEntry {
    std::string name;
    std::uint16_t flags = 0, method = 0, made_by = 0;
    std::uint32_t crc = 0, external = 0;
    std::uint64_t csize = 0, usize = 0, local = 0, data = 0;
};
std::uint16_t u16(const std::string& d, std::size_t o) {
    return static_cast<std::uint16_t>(static_cast<unsigned char>(d[o]) | (static_cast<unsigned char>(d[o + 1]) << 8));
}
std::uint32_t u32(const std::string& d, std::size_t o) {
    return static_cast<std::uint32_t>(u16(d, o)) | (static_cast<std::uint32_t>(u16(d, o + 2)) << 16);
}
/// Reads the directory of an archive held in memory. Refuses what it cannot read safely.
bool zip_directory(const std::string& d, std::vector<ZipEntry>& out, std::string& why, const Limits& lim) {
    if (d.size() < 22) return why = "not a ZIP archive", false;
    std::size_t eocd = std::string::npos;
    const std::size_t stop = d.size() > 65557 ? d.size() - 65557 : 0;
    for (std::size_t i = d.size() - 22 + 1; i-- > stop;)
        if (u32(d, i) == 0x06054b50u) {
            eocd = i;
            break;
        }
    if (eocd == std::string::npos) return why = "not a ZIP archive (no directory)", false;
    const std::uint16_t disk = u16(d, eocd + 4), entries = u16(d, eocd + 10);
    const std::uint32_t cdsize = u32(d, eocd + 12), cdoff = u32(d, eocd + 16);
    if (entries == 0xFFFF || cdoff == 0xFFFFFFFFu || cdsize == 0xFFFFFFFFu) return why = "ZIP64 archives are not supported", false;
    if (disk != 0) return why = "multi-part archives are not supported", false;
    if (entries > lim.max_entries) return why = "more than " + std::to_string(lim.max_entries) + " entries", false;
    if (static_cast<std::uint64_t>(cdoff) + cdsize > eocd) return why = "the archive's directory is damaged", false;
    std::size_t p = cdoff;
    for (std::uint32_t i = 0; i < entries; ++i) {
        if (p + 46 > eocd || u32(d, p) != 0x02014b50u) return why = "the archive's directory is damaged", false;
        ZipEntry e;
        e.made_by = u16(d, p + 4);
        e.flags = u16(d, p + 8);
        e.method = u16(d, p + 10);
        e.crc = u32(d, p + 16);
        e.csize = u32(d, p + 20);
        e.usize = u32(d, p + 24);
        const std::uint16_t nl = u16(d, p + 28), xl = u16(d, p + 30), cl = u16(d, p + 32);
        e.external = u32(d, p + 38);
        e.local = u32(d, p + 42);
        if (p + 46 + nl + xl + cl > eocd) return why = "the archive's directory is damaged", false;
        e.name = d.substr(p + 46, nl);
        if (e.csize == 0xFFFFFFFFu || e.usize == 0xFFFFFFFFu || e.local == 0xFFFFFFFFu) return why = "ZIP64 entries are not supported", false;
        if (e.local + 30 > d.size() || u32(d, static_cast<std::size_t>(e.local)) != 0x04034b50u) return why = "an entry's header is damaged", false;
        e.data = e.local + 30 + u16(d, static_cast<std::size_t>(e.local) + 26) + u16(d, static_cast<std::size_t>(e.local) + 28);
        if (e.data + e.csize > d.size()) return why = "an entry runs past the end of the archive", false;
        out.push_back(std::move(e));
        p += 46u + nl + xl + cl;
    }
    // Entries may not share or overlap data (a classic way to make a small archive unpack huge).
    std::vector<std::pair<std::uint64_t, std::uint64_t>> spans;
    for (const auto& e : out) spans.emplace_back(e.local, e.data + e.csize);
    std::sort(spans.begin(), spans.end());
    for (std::size_t i = 1; i < spans.size(); ++i)
        if (spans[i].first < spans[i - 1].second) return why = "entries overlap inside the archive", false;
    return true;
}

// ---- signatures (Authenticode) ---------------------------------------------------------------------------
std::string signature_of(const fs::path& file) {
    WINTRUST_FILE_INFO fi{sizeof(fi)};
    const std::wstring path = file.wstring();
    fi.pcwszFilePath = path.c_str();
    WINTRUST_DATA wd{sizeof(wd)};
    wd.dwUIChoice = WTD_UI_NONE;
    wd.fdwRevocationChecks = WTD_REVOKE_NONE; // no network: revocation is not checked
    wd.dwUnionChoice = WTD_CHOICE_FILE;
    wd.pFile = &fi;
    wd.dwStateAction = WTD_STATEACTION_VERIFY;
    wd.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const LONG status = WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &wd);
    wd.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &wd);
    if (status == TRUST_E_NOSIGNATURE || status == TRUST_E_SUBJECT_FORM_UNKNOWN || status == TRUST_E_PROVIDER_UNKNOWN) return "unsigned";
    if (status != ERROR_SUCCESS) return "invalid";
    // The signer's display name.
    HCERTSTORE store = nullptr;
    HCRYPTMSG msg = nullptr;
    std::string subject;
    if (CryptQueryObject(CERT_QUERY_OBJECT_FILE, path.c_str(), CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED, CERT_QUERY_FORMAT_FLAG_BINARY, 0,
                         nullptr, nullptr, nullptr, &store, &msg, nullptr)) {
        DWORD size = 0;
        if (CryptMsgGetParam(msg, CMSG_SIGNER_INFO_PARAM, 0, nullptr, &size) && size) {
            std::vector<unsigned char> buf(size);
            if (CryptMsgGetParam(msg, CMSG_SIGNER_INFO_PARAM, 0, buf.data(), &size)) {
                auto* si = reinterpret_cast<CMSG_SIGNER_INFO*>(buf.data());
                CERT_INFO ci{};
                ci.Issuer = si->Issuer;
                ci.SerialNumber = si->SerialNumber;
                if (PCCERT_CONTEXT cert = CertFindCertificateInStore(store, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0, CERT_FIND_SUBJECT_CERT, &ci, nullptr)) {
                    wchar_t name[256]{};
                    CertGetNameStringW(cert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, name, 256);
                    subject = clean(utf8(name), 120);
                    CertFreeCertificateContext(cert);
                }
            }
        }
        if (msg) CryptMsgClose(msg);
        if (store) CertCloseStore(store, 0);
    }
    return "signed: " + (subject.empty() ? std::string("unknown signer") : subject);
}

// ---- classification ------------------------------------------------------------------------------------
const std::set<std::string> kProtected = {"vicehook.dll", "vicehook.remotepeds", "sixm-larp-callback.asi", "sixm-larp.dll", "sixmmenu.asi",
                                          "sixm-client.exe", "sixm_launcher.exe", "larp.exe", "vodka.exe", "msix_ui.dll", "winmm.dll"};

std::string ext_of(const std::string& path) {
    const auto slash = path.find_last_of('/');
    const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const auto dot = name.find_last_of('.');
    return dot == std::string::npos ? "" : lower(name.substr(dot));
}
std::string base_of(const std::string& path) {
    const auto slash = path.find_last_of('/');
    return lower(slash == std::string::npos ? path : path.substr(slash + 1));
}

/// Packages are copied into the store only through this: `rel` must already be a validated relative path.
bool write_inside(const fs::path& root, const std::string& rel, const std::string& data, std::string& error) {
    const fs::path dest = (root / wide(rel)).lexically_normal();
    const auto check = dest.lexically_relative(root.lexically_normal());
    if (check.empty() || check.native().rfind(L"..", 0) == 0 || check.is_absolute()) return error = "path outside the library", false;
    std::error_code ec;
    fs::create_directories(dest.parent_path(), ec);
    if (ec) return error = "could not create a folder in the library", false;
    // Each folder on the way must be a plain folder SixM made (no junction planted meanwhile).
    for (fs::path p = dest.parent_path(); p.lexically_relative(root.lexically_normal()).native() != L"."; p = p.parent_path()) {
        const DWORD a = GetFileAttributesW(p.c_str());
        if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_REPARSE_POINT)) return error = "a folder in the library is a link", false;
        if (p == p.parent_path()) break;
    }
    if (fs::exists(dest, ec)) return error = "two files with the same name", false;
    HANDLE f = CreateFileW(dest.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return error = "could not write a file in the library", false;
    DWORD done = 0;
    const BOOL ok = WriteFile(f, data.data(), static_cast<DWORD>(data.size()), &done, nullptr) && done == data.size();
    CloseHandle(f);
    if (!ok) return error = "could not write a file in the library", false;
    return true;
}

const char* kKnownHosts[] = {"larp", "vodka", "whiplash"};

} // namespace

// ---- public: paths and roles ---------------------------------------------------------------------------
bool safe_relative_path(const std::string& raw, std::string& why, const Limits& lim) {
    if (raw.empty()) return why = "an empty name", false;
    if (!valid_utf8(raw)) return why = "a name that is not valid UTF-8", false;
    if (raw.size() > lim.max_path) return why = "a path longer than " + std::to_string(lim.max_path) + " characters", false;
    if (raw.find('\\') != std::string::npos) return why = "a path with backslashes", false;
    if (raw.front() == '/') return why = "an absolute path (" + clean(raw, 80) + ")", false;
    if (raw.find(':') != std::string::npos) return why = "a drive letter or alternate data stream (" + clean(raw, 80) + ")", false;
    std::size_t depth = 0;
    std::size_t start = 0;
    const std::string s = raw.back() == '/' ? raw.substr(0, raw.size() - 1) : raw;
    for (;;) {
        const auto slash = s.find('/', start);
        const std::string seg = s.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        if (seg.empty()) return why = "an empty folder name in " + clean(raw, 80), false;
        if (seg == "." || seg == "..") return why = "a path that climbs out of the package (" + clean(raw, 80) + ")", false;
        for (unsigned char c : seg)
            if (c < 0x20 || std::strchr("<>\"|?*", c)) return why = "a character Windows does not allow in " + clean(raw, 80), false;
        if (seg.back() == '.' || seg.back() == ' ') return why = "a name ending in a dot or space (" + clean(raw, 80) + ")", false;
        std::string stem = lower(seg.substr(0, seg.find('.')));
        static const std::set<std::string> reserved = {"con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7",
                                                       "com8", "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"};
        if (reserved.count(stem)) return why = "a reserved device name (" + clean(seg, 40) + ")", false;
        if (++depth > lim.max_depth) return why = "folders nested deeper than " + std::to_string(lim.max_depth) + " levels", false;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    return true;
}

std::string role_of(const std::string& path) {
    const std::string e = ext_of(path), b = base_of(path);
    static const std::set<std::string> plugin = {".asi", ".dll"};
    static const std::set<std::string> program = {".exe", ".com", ".scr", ".msi", ".msix", ".appx", ".sys", ".drv", ".cpl", ".ocx", ".pif"};
    static const std::set<std::string> script = {".ps1", ".psm1", ".psd1", ".bat", ".cmd", ".vbs", ".vbe", ".js", ".jse", ".wsf", ".wsh",
                                                 ".hta", ".reg", ".lnk", ".url", ".scf", ".inf", ".application", ".jar", ".py", ".pyw", ".sh"};
    static const std::set<std::string> config = {".ini", ".json", ".toml", ".cfg", ".conf", ".yaml", ".yml", ".xml"};
    static const std::set<std::string> text = {".txt", ".md", ".rst", ".log", ".csv", ".license", ".patch", ".diff"};
    static const std::set<std::string> media = {".png", ".jpg", ".jpeg", ".dds", ".bmp", ".gif", ".webp", ".tga", ".ogg", ".wav", ".mp3",
                                                ".ttf", ".otf", ".woff", ".woff2", ".gfx", ".swf", ".ytd", ".ico"};
    static const std::set<std::string> ui = {".html", ".htm", ".css", ".svg", ".mjs"};
    static const std::set<std::string> source = {".rs", ".c", ".cc", ".cpp", ".h", ".hpp", ".cs", ".hx", ".lock", ".lua", ".luau", ".ts",
                                                 ".go", ".java", ".kt", ".gitignore", ".gitlab-ci.yml", ".cmake", ".rc"};
    static const std::set<std::string> archive = {".zip", ".rar", ".7z", ".tar", ".gz", ".tgz", ".bz2", ".xz", ".cab", ".iso", ".sixmod"};
    if (plugin.count(e)) return "plugin";
    if (program.count(e)) return "program";
    if (script.count(e)) return "script";
    if (archive.count(e)) return "archive";
    if (config.count(e)) return "config";
    if (text.count(e) || b == "license" || b == "copying" || b == "readme" || b == "notice" || b == "authors") return "text";
    if (media.count(e)) return "media";
    if (ui.count(e)) return "ui";
    if (source.count(e) || b == "makefile" || b == "dockerfile" || b == "cargo.toml") return "source";
    return "other";
}

bool Inspection::blocked() const {
    return std::any_of(findings.begin(), findings.end(), [](const Finding& f) { return f.severity == "block"; });
}

// ---- manifests ------------------------------------------------------------------------------------------
std::optional<Manifest> parse_manifest(const std::string& text, std::string& error) {
    if (text.size() > 64 * 1024) return error = "sixm-mod.json is larger than 64 KiB", std::nullopt;
    const auto doc = json::parse(text);
    if (!doc || !doc->is_object()) return error = "sixm-mod.json is not valid JSON", std::nullopt;
    static const std::set<std::string> known = {"schema", "id", "name", "version", "author", "description", "category", "source",
                                                "licence", "license", "hosts", "game_builds", "dependencies", "permissions",
                                                "conflicts", "multiplayer"};
    for (const auto& [k, v] : doc->as_object())
        if (!known.count(k)) return error = "sixm-mod.json has an unknown field \"" + clean(k, 40) + "\"", std::nullopt;
    if (doc->get_string("schema") != kManifestSchema) return error = "sixm-mod.json is not " + std::string(kManifestSchema), std::nullopt;
    Manifest m;
    m.id = doc->get_string("id");
    if (!token(m.id)) return error = "id must be 1-64 characters a-z 0-9 . _ -", std::nullopt;
    m.name = clean(doc->get_string("name"), 80);
    m.version = clean(doc->get_string("version"), 32);
    if (m.name.empty() || m.version.empty() || !token(m.version, 32)) return error = "name and version are required (version: a-z 0-9 . _ -)", std::nullopt;
    m.author = clean(doc->get_string("author"), 80);
    m.description = clean(doc->get_string("description"), 600);
    m.category = doc->get_string("category", "other");
    static const std::set<std::string> cats = {"camera", "visual", "diagnostics", "interface", "gameplay", "audio", "world", "developer", "other"};
    if (!cats.count(m.category)) return error = "category must be one of camera, visual, diagnostics, interface, gameplay, audio, world, developer, other", std::nullopt;
    m.source = doc->get_string("source");
    if (!m.source.empty() && !safe_url(m.source)) return error = "source must be a plain https:// address", std::nullopt;
    m.licence = clean(doc->get_string("licence", doc->get_string("license")), 64);
    const auto strings = [&](const char* key, std::vector<std::string>& out, std::size_t max, std::size_t len) -> bool {
        const Value* v = doc->find(key);
        if (!v) return true;
        if (!v->is_array() || v->as_array().size() > max) return error = std::string(key) + " must be a list", false;
        for (const auto& x : v->as_array()) {
            if (!x.is_string() || !token(x.as_string(), len)) return error = std::string(key) + " entries must be short names (a-z 0-9 . _ -)", false;
            out.push_back(x.as_string());
        }
        return true;
    };
    if (const Value* hs = doc->find("hosts")) {
        if (!hs->is_array() || hs->as_array().size() > 8) return error = "hosts must be a list", std::nullopt;
        for (const auto& h : hs->as_array()) {
            if (!h.is_object() || !token(h.get_string("host"), 24)) return error = "each host needs \"host\"", std::nullopt;
            Manifest::Host host;
            host.host = h.get_string("host");
            if (const Value* vs = h.find("versions")) {
                if (!vs->is_array() || vs->as_array().size() > 16) return error = "host versions must be a list", std::nullopt;
                for (const auto& x : vs->as_array()) {
                    if (!x.is_string() || !token(x.as_string(), 32)) return error = "host versions must be version names", std::nullopt;
                    host.versions.push_back(x.as_string());
                }
            }
            m.hosts.push_back(std::move(host));
        }
    }
    if (!strings("game_builds", m.game_builds, 8, 32) || !strings("permissions", m.permissions, 16, 32) ||
        !strings("conflicts", m.conflicts, 32, 64))
        return std::nullopt;
    if (const Value* ds = doc->find("dependencies")) {
        if (!ds->is_array() || ds->as_array().size() > 16) return error = "dependencies must be a list", std::nullopt;
        for (const auto& x : ds->as_array()) {
            if (!x.is_object() || !token(x.get_string("id"))) return error = "each dependency needs \"id\"", std::nullopt;
            const std::string ver = x.get_string("version");
            if (!ver.empty() && !token(ver, 32)) return error = "a dependency version must be a version name", std::nullopt;
            m.dependencies.push_back({x.get_string("id"), ver});
        }
    }
    m.multiplayer = doc->get_bool("multiplayer");
    return m;
}

// ---- inspection -----------------------------------------------------------------------------------------
namespace {
void add(Inspection& in, const char* sev, const char* code, std::string msg) { in.findings.push_back({sev, code, std::move(msg)}); }

void classify(Inspection& in, const std::string& manifest_text, bool has_manifest) {
    std::set<std::string> seen;
    int plugins = 0, programs = 0, scripts = 0, archives = 0, others = 0, sources = 0, uis = 0;
    bool ui_manifest = false;
    for (auto& f : in.files) {
        const std::string key = lower(f.path);
        if (!seen.insert(key).second) add(in, "block", "duplicate", "Two files with the same name (" + clean(f.path, 80) + ").");
        f.role = role_of(f.path);
        if (kProtected.count(base_of(f.path)))
            add(in, "block", "protected", "Contains " + clean(base_of(f.path), 60) + ", a component SixM or its host provides. A package may never replace it.");
        if (f.role == "plugin") ++plugins;
        else if (f.role == "program") ++programs;
        else if (f.role == "script") ++scripts;
        else if (f.role == "archive") ++archives;
        else if (f.role == "source") ++sources;
        else if (f.role == "ui") ++uis;
        else if (f.role == "other") ++others;
        if (base_of(f.path) == "manifest.json") ui_manifest = true;
    }
    // A SixM UI resource (manifest.json with an entry page) may carry its own scripts (.js) for its pages.
    bool ui_resource = false;
    if (ui_manifest && !has_manifest) {
        const auto doc = json::parse(manifest_text);
        ui_resource = doc && doc->is_object() && doc->find("entry") && doc->find("permissions");
    }
    if (ui_resource) {
        scripts = 0;
        for (auto& f : in.files)
            if (f.role == "script" && ext_of(f.path) == ".js") f.role = "ui";
        for (auto& f : in.files)
            if (f.role == "script") ++scripts;
    }
    for (const auto& f : in.files) {
        if (f.role == "program")
            add(in, "block", "program", clean(f.path, 80) + " is a program. SixM never runs programs from mods: a package that brings its own launcher, injector or patcher is not a supported extension.");
        else if (f.role == "script")
            add(in, "block", "script", clean(f.path, 80) + " is a script or installer (" + ext_of(f.path) + "). Packages may not carry scripts, installers or shortcuts: SixM never runs them.");
    }
    if (archives) add(in, "review", "nested_archive", std::to_string(archives) + " archive(s) inside the package were not opened or checked.");
    if (others) add(in, "review", "unknown_files", std::to_string(others) + " file(s) of a kind SixM does not recognise.");
    if (sources) add(in, "info", "source", std::to_string(sources) + " source file(s): kept for reference, never built or used by SixM.");
    if (plugins) {
        add(in, "info", "native_code", std::to_string(plugins) + " native plugin(s) (.asi/.dll). Native code runs with your Windows rights; these checks cannot tell what it does.");
        if (!has_manifest) add(in, "review", "undescribed", "No sixm-mod.json: nothing says which hosts, game builds or dependencies it supports.");
    }
    if (ui_resource) in.payload = "ui-resource";
    else if (plugins && (programs || scripts)) in.payload = "mixed";
    else if (plugins) in.payload = "host-plugin";
    else if (!in.files.empty() && !programs && !scripts) in.payload = "config";
    else if (programs || scripts) in.payload = "mixed";
    else in.payload = "none";
    if (in.files.empty()) add(in, "block", "empty", "The package contains no files.");
}
} // namespace

Inspection inspect(const fs::path& source, const Limits& lim) {
    Inspection in;
    std::error_code ec;
    const DWORD attrs = GetFileAttributesW(source.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        add(in, "block", "missing", "The file or folder does not exist.");
        return in;
    }
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) {
        add(in, "block", "link", "The selected item is a link (junction or symbolic link). Import the real file or folder.");
        return in;
    }
    std::string manifest_text, ui_manifest_text;
    bool has_manifest = false;
    const auto take_manifest = [&](const std::string& path, const std::string& data) {
        if (lower(path) == "sixm-mod.json") {
            has_manifest = true;
            manifest_text = data;
        } else if (lower(path) == "manifest.json") {
            ui_manifest_text = data;
        }
    };
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        in.kind = "folder";
        std::vector<std::pair<std::string, std::string>> list; // path, hash
        auto it = fs::recursive_directory_iterator(source, fs::directory_options::none, ec);
        for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            const fs::path p = it->path();
            const DWORD a = GetFileAttributesW(p.c_str());
            const std::string rel = utf8(p.lexically_relative(source).generic_wstring());
            if (a & FILE_ATTRIBUTE_REPARSE_POINT) {
                add(in, "block", "link", clean(rel, 80) + " is a link (junction or symbolic link).");
                if (a & FILE_ATTRIBUTE_DIRECTORY) it.disable_recursion_pending();
                continue;
            }
            if (a & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::string why;
            if (!safe_relative_path(rel, why, lim)) {
                add(in, "block", "path", "Refused: " + why + ".");
                continue;
            }
            if (in.files.size() >= lim.max_entries) {
                add(in, "block", "too_many", "More than " + std::to_string(lim.max_entries) + " files.");
                break;
            }
            FileEntry f;
            f.path = rel;
            const auto h = sha256_file(p, f.size);
            if (!h) {
                add(in, "block", "unreadable", clean(rel, 80) + " could not be read.");
                continue;
            }
            f.sha256 = *h;
            in.unpacked += f.size;
            if (f.size > lim.max_file || in.unpacked > lim.max_total) {
                add(in, "block", "too_large", "More than the size limit (" + std::to_string(lim.max_total >> 20) + " MiB).");
                break;
            }
            const std::string lc = lower(rel);
            if ((lc == "sixm-mod.json" || lc == "manifest.json") && f.size <= 64 * 1024)
                if (auto t = read_all(p, 64 * 1024)) take_manifest(rel, *t);
            if (role_of(rel) == "plugin" || role_of(rel) == "program") f.signature = signature_of(p);
            list.emplace_back(rel, f.sha256);
            in.files.push_back(std::move(f));
        }
        if (ec) add(in, "block", "unreadable", "The folder could not be read completely.");
        in.packed = in.unpacked;
        std::sort(list.begin(), list.end());
        std::string all;
        for (const auto& [p, h] : list) all += p + "\n" + h + "\n";
        in.sha256 = sha256_of(all);
    } else {
        std::uint64_t size = 0;
        const auto fsize = fs::file_size(source, ec);
        if (ec || fsize > lim.max_package) {
            add(in, "block", "too_large", "Larger than " + std::to_string(lim.max_package >> 20) + " MiB.");
            return in;
        }
        const std::string e = lower(source.extension().string());
        if (e == ".zip" || e == ".sixmod") {
            in.kind = "zip";
            const auto data = read_all(source, lim.max_package);
            if (!data) {
                add(in, "block", "unreadable", "The archive could not be read.");
                return in;
            }
            in.packed = data->size();
            in.sha256 = sha256_of(*data);
            std::vector<ZipEntry> entries;
            std::string why;
            if (!zip_directory(*data, entries, why, lim)) {
                add(in, "block", "archive", "Refused: " + why + ".");
                return in;
            }
            for (const auto& z : entries) {
                const bool dir = !z.name.empty() && z.name.back() == '/';
                const bool utf = (z.flags & 0x0800) != 0;
                if (!utf && std::any_of(z.name.begin(), z.name.end(), [](char c) { return static_cast<unsigned char>(c) >= 0x80; })) {
                    add(in, "block", "path", "A file name in an unknown character set.");
                    continue;
                }
                std::string why2;
                if (!safe_relative_path(z.name, why2, lim)) {
                    add(in, "block", "path", "Refused: " + why2 + ".");
                    continue;
                }
                // A Unix-made archive marks links in its attributes.
                if ((z.made_by >> 8) == 3 && ((z.external >> 16) & 0170000) == 0120000) {
                    add(in, "block", "link", clean(z.name, 80) + " is a symbolic link.");
                    continue;
                }
                if (dir) continue;
                if (z.flags & 0x0001) {
                    add(in, "block", "encrypted", clean(z.name, 80) + " is encrypted.");
                    continue;
                }
                if (z.method != 0 && z.method != 8) {
                    add(in, "block", "method", clean(z.name, 80) + " uses a compression method SixM does not read.");
                    continue;
                }
                if (z.usize > lim.max_file || in.unpacked + z.usize > lim.max_total) {
                    add(in, "block", "too_large", "Unpacks to more than the size limit (" + std::to_string(lim.max_total >> 20) + " MiB).");
                    break;
                }
                if (z.usize > (1u << 20) && z.usize > static_cast<std::uint64_t>(lim.max_ratio) * std::max<std::uint64_t>(z.csize, 1)) {
                    add(in, "block", "ratio", clean(z.name, 80) + " expands more than " + std::to_string(lim.max_ratio) + " times (a compression bomb?).");
                    continue;
                }
                if (in.files.size() >= lim.max_entries) {
                    add(in, "block", "too_many", "More than " + std::to_string(lim.max_entries) + " files.");
                    break;
                }
                std::string body;
                const auto* src = reinterpret_cast<const unsigned char*>(data->data()) + z.data;
                if (z.method == 0) {
                    if (z.csize != z.usize) {
                        add(in, "block", "archive", clean(z.name, 80) + " is damaged.");
                        continue;
                    }
                    body.assign(reinterpret_cast<const char*>(src), static_cast<std::size_t>(z.csize));
                } else if (!inflate(src, static_cast<std::size_t>(z.csize), body, z.usize)) {
                    add(in, "block", "archive", clean(z.name, 80) + " could not be unpacked (damaged, or larger than it says).");
                    continue;
                }
                if (body.size() != z.usize || crc32(reinterpret_cast<const unsigned char*>(body.data()), body.size()) != z.crc) {
                    add(in, "block", "archive", clean(z.name, 80) + " fails its checksum.");
                    continue;
                }
                FileEntry f;
                f.path = z.name;
                f.size = body.size();
                f.sha256 = sha256_of(body);
                in.unpacked += f.size;
                take_manifest(z.name, body);
                in.files.push_back(std::move(f));
            }
            if (in.packed && in.unpacked > static_cast<std::uint64_t>(lim.max_ratio) * in.packed && in.unpacked > (8u << 20))
                add(in, "block", "ratio", "The archive expands more than " + std::to_string(lim.max_ratio) + " times.");
        } else {
            in.kind = "file";
            const std::string name = utf8(source.filename().wstring());
            std::string why;
            if (!safe_relative_path(name, why, lim)) {
                add(in, "block", "path", "Refused: " + why + ".");
                return in;
            }
            FileEntry f;
            f.path = name;
            if (fsize > lim.max_file) {
                add(in, "block", "too_large", "Larger than " + std::to_string(lim.max_file >> 20) + " MiB.");
                return in;
            }
            const auto h = sha256_file(source, size);
            if (!h) {
                add(in, "block", "unreadable", "The file could not be read.");
                return in;
            }
            f.sha256 = *h;
            f.size = size;
            in.sha256 = *h;
            in.packed = in.unpacked = size;
            if (role_of(name) == "plugin" || role_of(name) == "program") f.signature = signature_of(source);
            if (lower(name) == "sixm-mod.json" || lower(name) == "manifest.json")
                if (auto t = read_all(source, 64 * 1024)) take_manifest(name, *t);
            in.files.push_back(std::move(f));
        }
    }
    if (has_manifest) {
        std::string err;
        in.manifest = parse_manifest(manifest_text, err);
        if (!in.manifest) {
            in.manifest_error = err;
            add(in, "review", "manifest", "sixm-mod.json was not accepted: " + err + ".");
        }
    }
    classify(in, ui_manifest_text, has_manifest);
    for (const auto& f : in.files)
        if (!f.signature.empty() && f.signature == "invalid")
            add(in, "review", "bad_signature", clean(f.path, 80) + " carries a signature that does not verify.");
    return in;
}

// ---- library persistence --------------------------------------------------------------------------------
namespace {
Value strings_json(const std::vector<std::string>& v) {
    Value a = Value::array();
    for (const auto& s : v) a.push(s);
    return a;
}
std::vector<std::string> strings_of(const Value* v, std::size_t max = 64) {
    std::vector<std::string> out;
    if (v && v->is_array())
        for (const auto& x : v->as_array())
            if (x.is_string() && out.size() < max) out.push_back(x.as_string());
    return out;
}
Value manifest_json(const Manifest& m) {
    Value hosts = Value::array();
    for (const auto& h : m.hosts) hosts.push(obj({{"host", h.host}, {"versions", strings_json(h.versions)}}));
    Value deps = Value::array();
    for (const auto& d : m.dependencies) deps.push(obj({{"id", d.id}, {"version", d.version}}));
    return obj({{"schema", kManifestSchema}, {"id", m.id}, {"name", m.name}, {"version", m.version}, {"author", m.author},
                {"description", m.description}, {"category", m.category}, {"source", m.source}, {"licence", m.licence},
                {"hosts", hosts}, {"game_builds", strings_json(m.game_builds)}, {"dependencies", deps},
                {"permissions", strings_json(m.permissions)}, {"conflicts", strings_json(m.conflicts)}, {"multiplayer", m.multiplayer}});
}
Value inspection_store_json(const Inspection& in) {
    Value files = Value::array();
    for (const auto& f : in.files)
        files.push(obj({{"path", f.path}, {"size", static_cast<double>(f.size)}, {"sha256", f.sha256}, {"role", f.role}, {"signature", f.signature}}));
    Value findings = Value::array();
    for (const auto& f : in.findings) findings.push(obj({{"severity", f.severity}, {"code", f.code}, {"message", f.message}}));
    return obj({{"kind", in.kind}, {"sha256", in.sha256}, {"packed", static_cast<double>(in.packed)}, {"unpacked", static_cast<double>(in.unpacked)},
                {"files", files}, {"findings", findings}, {"payload", in.payload}, {"manifest_error", in.manifest_error},
                {"manifest", in.manifest ? manifest_json(*in.manifest) : Value()}});
}
Inspection inspection_from(const Value& v) {
    Inspection in;
    in.kind = v.get_string("kind");
    in.sha256 = v.get_string("sha256");
    in.packed = static_cast<std::uint64_t>(v.get_number("packed"));
    in.unpacked = static_cast<std::uint64_t>(v.get_number("unpacked"));
    in.payload = v.get_string("payload");
    in.manifest_error = v.get_string("manifest_error");
    if (const Value* fl = v.find("files"); fl && fl->is_array())
        for (const auto& f : fl->as_array()) {
            // library.json is a file on disk: a path that is not a plain relative one blocks the package.
            std::string why;
            if (!safe_relative_path(f.get_string("path"), why) || !hex64(f.get_string("sha256"))) {
                in.findings.push_back({"block", "changed", "The library's record of this package is damaged."});
                continue;
            }
            in.files.push_back({f.get_string("path"), static_cast<std::uint64_t>(f.get_number("size")), f.get_string("sha256"),
                                role_of(f.get_string("path")), clean(f.get_string("signature"), 160)});
        }
    if (const Value* fd = v.find("findings"); fd && fd->is_array())
        for (const auto& f : fd->as_array()) in.findings.push_back({f.get_string("severity"), f.get_string("code"), f.get_string("message")});
    if (const Value* m = v.find("manifest"); m && m->is_object()) {
        std::string err;
        in.manifest = parse_manifest(json::serialize(*m), err);
    }
    return in;
}
std::string security_of(const Inspection& in) {
    if (in.blocked()) return "blocked";
    for (const auto& f : in.findings)
        if (f.severity == "review") return "review_required";
    return "no_problem_found";
}
std::string stage_of(const Record& r) {
    if (r.security == "blocked") return "quarantined";
    if (r.approval.approved) return "approved";
    if (!r.inspection.manifest) return "imported";
    return "validated";
}
} // namespace

void ensure_builtins(Library& lib) {
    if (!find_preset(lib, "clean"))
        lib.presets.insert(lib.presets.begin(), Preset{"clean", "Clean Multiplayer", "No extensions. The default, and the only preset every server accepts.", true, true, {}});
    // Starting points the user can change or delete (created once).
    const auto starter = [&](const char* id, const char* name, const char* about) {
        if (!find_preset(lib, id)) lib.presets.push_back(Preset{id, name, about, false, false, {}});
    };
    if (lib.next_custom == 1 && lib.presets.size() == 1) {
        starter("freeroam", "Modded Freeroam", "Approved extensions for servers that permit modded freeroam.");
        starter("cinematic", "Cinematic", "Approved camera, visual and content-creation tools.");
        starter("developer", "Developer Testing", "Approved diagnostic tools, for developer servers.");
        lib.next_custom = 2;
    }
    if (!find_preset(lib, lib.default_preset)) lib.default_preset = "clean";
}

void load(Library& lib, const fs::path& file) {
    lib = Library{};
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        ensure_builtins(lib);
        return;
    }
    const auto fail = [&](std::string why) {
        lib = Library{};
        lib.read_only = true;
        lib.load_error = std::move(why);
        ensure_builtins(lib);
    };
    const auto text = read_all(file, 32ull << 20);
    if (!text) return fail("mods/library.json could not be read.");
    const auto doc = json::parse(*text);
    if (!doc || !doc->is_object()) return fail("mods/library.json is not valid JSON.");
    const std::string schema = doc->get_string("schema");
    if (schema != kLibrarySchema) {
        if (schema.rfind("sixm.mods.v", 0) == 0) return fail("mods/library.json was written by a newer SixM launcher.");
        return fail("mods/library.json has an unknown format.");
    }
    if (const Value* rs = doc->find("records"); rs && rs->is_array())
        for (const auto& r : rs->as_array()) {
            Record rec;
            rec.lid = r.get_string("lid");
            if (!valid_lid(rec.lid) || find(lib, rec.lid)) continue;
            rec.name = clean(r.get_string("name"), 80);
            rec.version = clean(r.get_string("version"), 32);
            rec.author = clean(r.get_string("author"), 80);
            rec.description = clean(r.get_string("description"), 600);
            rec.category = r.get_string("category", "other");
            rec.source = r.get_string("source");
            if (!safe_url(rec.source)) rec.source.clear();
            rec.licence = clean(r.get_string("licence"), 64);
            rec.original = r.get_string("original");
            rec.original_name = clean(r.get_string("original_name"), 200);
            rec.imported = r.get_int("imported");
            rec.stored = r.get_bool("stored");
            rec.note = clean(r.get_string("note"), 400);
            if (const Value* in = r.find("inspection"); in && in->is_object()) rec.inspection = inspection_from(*in);
            if (const Value* ap = r.find("approval"); ap && ap->is_object()) {
                rec.approval.approved = ap->get_bool("approved");
                rec.approval.uses = strings_of(ap->find("uses"), 8);
                rec.approval.at = ap->get_int("at");
            }
            rec.security = security_of(rec.inspection);
            if (rec.security == "blocked") rec.approval = Approval{};
            rec.stage = stage_of(rec);
            lib.records.push_back(std::move(rec));
        }
    if (const Value* ps = doc->find("presets"); ps && ps->is_array())
        for (const auto& p : ps->as_array()) {
            Preset pr;
            pr.id = p.get_string("id");
            if (!token(pr.id, 24) || find_preset(lib, pr.id)) continue;
            pr.name = clean(p.get_string("name"), 60);
            pr.about = clean(p.get_string("about"), 200);
            pr.builtin = pr.id == "clean";
            pr.locked = pr.id == "clean";
            if (const Value* it = p.find("items"); it && it->is_array() && !pr.locked)
                for (const auto& x : it->as_array())
                    if (pr.items.size() < 100 && valid_lid(x.get_string("lid")) && hex64(x.get_string("sha256")))
                        pr.items.push_back({x.get_string("lid"), x.get_string("id"), x.get_string("version"), x.get_string("sha256")});
            lib.presets.push_back(std::move(pr));
        }
    lib.default_preset = doc->get_string("default_preset", "clean");
    lib.next_custom = static_cast<int>(std::clamp<std::int64_t>(doc->get_int("next_custom", 1), 1, 1000000));
    if (const Value* as = doc->find("assignments"); as && as->is_object())
        for (const auto& [k, v] : as->as_object())
            if (v.is_string() && k.size() <= 24) lib.assignments[k] = v.as_string();
    ensure_builtins(lib);
}

bool save(const Library& lib, const fs::path& file) {
    if (lib.read_only) return false;
    Value recs = Value::array();
    for (const auto& r : lib.records)
        recs.push(obj({{"lid", r.lid}, {"name", r.name}, {"version", r.version}, {"author", r.author}, {"description", r.description},
                       {"category", r.category}, {"source", r.source}, {"licence", r.licence}, {"original", r.original},
                       {"original_name", r.original_name}, {"imported", r.imported}, {"stored", r.stored}, {"note", r.note},
                       {"inspection", inspection_store_json(r.inspection)},
                       {"approval", obj({{"approved", r.approval.approved}, {"uses", strings_json(r.approval.uses)}, {"at", r.approval.at}})}}));
    Value presets = Value::array();
    for (const auto& p : lib.presets) {
        Value items = Value::array();
        for (const auto& i : p.items) items.push(obj({{"lid", i.lid}, {"id", i.id}, {"version", i.version}, {"sha256", i.sha256}}));
        presets.push(obj({{"id", p.id}, {"name", p.name}, {"about", p.about}, {"items", items}}));
    }
    Value assign = Value::object();
    for (const auto& [k, v] : lib.assignments) assign.set(k, v);
    const Value doc = obj({{"schema", kLibrarySchema}, {"records", recs}, {"presets", presets}, {"default_preset", lib.default_preset},
                           {"next_custom", lib.next_custom}, {"assignments", assign}});
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::string error;
    return gfx::atomic_write(file, json::serialize(doc), error);
}

Record* find(Library& lib, const std::string& lid) {
    for (auto& r : lib.records)
        if (r.lid == lid) return &r;
    return nullptr;
}
const Record* find(const Library& lib, const std::string& lid) {
    for (const auto& r : lib.records)
        if (r.lid == lid) return &r;
    return nullptr;
}
Preset* find_preset(Library& lib, const std::string& id) {
    for (auto& p : lib.presets)
        if (p.id == id) return &p;
    return nullptr;
}
const Preset* find_preset(const Library& lib, const std::string& id) {
    for (const auto& p : lib.presets)
        if (p.id == id) return &p;
    return nullptr;
}
std::string preset_for(const Library& lib, const std::string& install_id) {
    if (auto it = lib.assignments.find(install_id); it != lib.assignments.end() && find_preset(lib, it->second)) return it->second;
    return lib.default_preset;
}

// ---- import -------------------------------------------------------------------------------------------
bool import_package(Library& lib, const fs::path& source, const fs::path& store_root, std::int64_t now_ms, Record& out,
                    bool& duplicate, std::string& error, const Limits& lim) {
    duplicate = false;
    if (lib.read_only) return error = "Your mod library file could not be read; reset it first.", false;
    if (lib.records.size() >= 500) return error = "The library holds at most 500 packages.", false;
    // Never import from inside the library itself.
    std::error_code ec;
    const auto rel = fs::weakly_canonical(source, ec).lexically_relative(fs::weakly_canonical(store_root, ec));
    if (!rel.empty() && rel.native().rfind(L"..", 0) != 0) return error = "That is already inside the SixM mod library.", false;
    Record rec;
    rec.inspection = inspect(source, lim);
    if (rec.inspection.sha256.empty()) {
        error = rec.inspection.findings.empty() ? "The package could not be read." : rec.inspection.findings.front().message;
        return false;
    }
    rec.lid = "m-" + rec.inspection.sha256.substr(0, 16);
    if (const Record* existing = find(lib, rec.lid)) {
        duplicate = true;
        out = *existing;
        return true;
    }
    const Manifest* m = rec.inspection.manifest ? &*rec.inspection.manifest : nullptr;
    rec.original = utf8(source.wstring());
    rec.original_name = clean(utf8(source.filename().wstring()), 200);
    rec.name = m ? m->name : clean(utf8(source.stem().wstring()), 80);
    rec.version = m ? m->version : "";
    rec.author = m ? m->author : "";
    rec.description = m ? m->description : "";
    rec.category = m ? m->category : (rec.inspection.payload == "ui-resource" ? "interface" : "other");
    rec.source = m ? m->source : "";
    rec.licence = m ? m->licence : "";
    rec.imported = now_ms;
    rec.security = security_of(rec.inspection);
    // The same mod id and version from different bytes: a conflict worth saying out loud.
    if (m)
        for (const auto& r : lib.records)
            if (r.inspection.manifest && r.inspection.manifest->id == m->id && r.inspection.manifest->version == m->version)
                rec.inspection.findings.push_back({"review", "same_version_other_bytes",
                                                   "Another package in your library claims to be " + m->id + " " + m->version + " but has different contents."});
    rec.security = security_of(rec.inspection);
    if (rec.security != "blocked") {
        // Copy the files into a new folder, then rename it into place: an interrupted import leaves no half package.
        const fs::path tmp = store_root / (wide(rec.lid) + L".tmp-" + std::to_wstring(now_ms));
        const fs::path dest = store_root / wide(rec.lid);
        fs::remove_all(tmp, ec);
        fs::create_directories(tmp, ec);
        if (ec) return error = "Could not create the library folder.", false;
        const auto fail = [&](const std::string& why) {
            fs::remove_all(tmp, ec);
            error = why;
            return false;
        };
        if (rec.inspection.kind == "zip") {
            const auto data = read_all(source, lim.max_package);
            std::vector<ZipEntry> entries;
            std::string why;
            if (!data || sha256_of(*data) != rec.inspection.sha256 || !zip_directory(*data, entries, why, lim))
                return fail("The archive changed while it was being imported.");
            std::size_t n = 0;
            for (const auto& z : entries) {
                if (!z.name.empty() && z.name.back() == '/') continue;
                std::string body;
                const auto* src = reinterpret_cast<const unsigned char*>(data->data()) + z.data;
                if (z.method == 0) body.assign(reinterpret_cast<const char*>(src), static_cast<std::size_t>(z.csize));
                else if (!inflate(src, static_cast<std::size_t>(z.csize), body, z.usize)) return fail("The archive could not be unpacked.");
                if (n >= rec.inspection.files.size() || rec.inspection.files[n].path != z.name || sha256_of(body) != rec.inspection.files[n].sha256)
                    return fail("The archive changed while it was being imported.");
                if (!write_inside(tmp, z.name, body, why)) return fail("Could not store " + clean(z.name, 80) + ": " + why + ".");
                ++n;
            }
        } else if (rec.inspection.kind == "folder") {
            for (const auto& f : rec.inspection.files) {
                const auto body = read_all(source / wide(f.path), lim.max_file);
                std::string why;
                if (!body || sha256_of(*body) != f.sha256) return fail("The folder changed while it was being imported.");
                if (!write_inside(tmp, f.path, *body, why)) return fail("Could not store " + clean(f.path, 80) + ": " + why + ".");
            }
        } else {
            const auto body = read_all(source, lim.max_file);
            std::string why;
            if (!body || sha256_of(*body) != rec.inspection.files.front().sha256) return fail("The file changed while it was being imported.");
            if (!write_inside(tmp, rec.inspection.files.front().path, *body, why)) return fail("Could not store the file: " + why + ".");
        }
        // Signatures of program and plugin files, checked on the stored copy (archives cannot be checked inside).
        for (auto& f : rec.inspection.files)
            if ((f.role == "plugin" || f.role == "program") && f.signature.empty()) f.signature = signature_of(tmp / wide(f.path));
        fs::rename(tmp, dest, ec);
        if (ec) return fail("Could not move the package into the library.");
        rec.stored = true;
    }
    rec.stage = stage_of(rec);
    lib.records.push_back(rec);
    out = rec;
    return true;
}

bool revalidate(Record& rec, const fs::path& store_root, std::string& error) {
    if (!rec.stored) {
        rec.security = security_of(rec.inspection);
        rec.stage = stage_of(rec);
        return true;
    }
    const fs::path root = store_root / wide(rec.lid);
    for (const auto& f : rec.inspection.files) {
        std::uint64_t size = 0;
        const auto h = sha256_file(root / wide(f.path), size);
        if (!h || *h != f.sha256) {
            rec.inspection.findings.push_back({"block", "changed", clean(f.path, 80) + " in the library copy is missing or changed since it was imported."});
            rec.security = "blocked";
            rec.approval = Approval{};
            rec.stage = stage_of(rec);
            error = "The library copy changed since it was imported. Remove it and import the package again.";
            return false;
        }
    }
    // Inspect the stored files again (folder form), keeping the package's identity.
    Inspection again = inspect(root);
    for (auto& f : again.files) {
        auto it = std::find_if(rec.inspection.files.begin(), rec.inspection.files.end(), [&](const FileEntry& x) { return x.path == f.path; });
        if (it != rec.inspection.files.end() && f.signature.empty()) f.signature = it->signature;
    }
    again.kind = rec.inspection.kind;
    again.sha256 = rec.inspection.sha256;
    again.packed = rec.inspection.packed;
    rec.inspection = std::move(again);
    rec.security = security_of(rec.inspection);
    if (rec.security == "blocked") rec.approval = Approval{};
    rec.stage = stage_of(rec);
    return true;
}

bool remove(Library& lib, const std::string& lid, const fs::path& store_root, std::string& error) {
    auto it = std::find_if(lib.records.begin(), lib.records.end(), [&](const Record& r) { return r.lid == lid; });
    if (it == lib.records.end()) return error = "No such package.", false;
    std::error_code ec;
    const fs::path dir = store_root / wide(lid);
    // Only the library copy: a folder SixM made, never followed through a link.
    if (fs::exists(dir, ec)) {
        const DWORD a = GetFileAttributesW(dir.c_str());
        if (a & FILE_ATTRIBUTE_REPARSE_POINT) return error = "The library folder is a link; it was left in place.", false;
        fs::remove_all(dir, ec);
        if (ec) return error = "Could not delete the library copy (is a file open?).", false;
    }
    for (auto& p : lib.presets)
        p.items.erase(std::remove_if(p.items.begin(), p.items.end(), [&](const Preset::Item& i) { return i.lid == lid; }), p.items.end());
    lib.records.erase(it);
    return true;
}

// ---- compatibility ------------------------------------------------------------------------------------
const std::vector<std::pair<std::string, std::string>>& compat_states() {
    static const std::vector<std::pair<std::string, std::string>> s = {
        {"imported", "Imported"},
        {"review_required", "Review required"},
        {"compatible", "Compatible"},
        {"experimental", "Experimental"},
        {"unsupported_host", "Unsupported host"},
        {"unsupported_build", "Unsupported game build"},
        {"missing_dependency", "Missing dependency"},
        {"conflicting", "Conflicting extension"},
        {"multiplayer_not_established", "Multiplayer use not established"},
        {"blocked", "Blocked"},
        {"quarantined", "Quarantined"},
    };
    return s;
}
namespace {
std::string label_of(const std::string& state) {
    for (const auto& [k, l] : compat_states())
        if (k == state) return l;
    return state;
}
// Packages SixM has verified itself, by hash, with the hosts they were verified on. None today: a
// third-party package's own manifest is a claim, not evidence.
const std::vector<std::pair<std::string, std::string>> kVerified = {};
bool dependency_present(const Library& lib, const Manifest::Dep& d) {
    for (const auto& r : lib.records)
        if (r.inspection.manifest && r.inspection.manifest->id == d.id && (d.version.empty() || r.inspection.manifest->version == d.version) &&
            r.security != "blocked")
            return true;
    return false;
}
} // namespace

Compat assess(const Record& rec, const Target& t, const Library& lib) {
    Compat c;
    c.evidence = "none";
    c.multiplayer = "not established";
    const auto done = [&](const std::string& state) {
        c.state = state;
        c.label = label_of(state);
        return c;
    };
    if (rec.security == "blocked") {
        for (const auto& f : rec.inspection.findings)
            if (f.severity == "block") c.reasons.push_back(f.message);
        return done(rec.stored ? "blocked" : "quarantined");
    }
    const Manifest* m = rec.inspection.manifest ? &*rec.inspection.manifest : nullptr;
    if (!m) {
        c.reasons.push_back(rec.inspection.payload == "host-plugin"
                                ? "No sixm-mod.json: nothing states which hosts, game builds or dependencies it supports."
                                : "No sixm-mod.json describes this package.");
        return done(rec.inspection.payload == "config" || rec.inspection.payload == "ui-resource" ? "imported" : "review_required");
    }
    c.evidence = "declared";
    if (m->multiplayer) c.multiplayer = "declared by the author, not established";
    if (!t.host.empty()) {
        const auto host = std::find_if(m->hosts.begin(), m->hosts.end(), [&](const Manifest::Host& h) { return h.host == t.host; });
        if (host == m->hosts.end()) {
            std::string list;
            for (const auto& h : m->hosts) list += (list.empty() ? "" : ", ") + h.host;
            c.reasons.push_back("It names " + (list.empty() ? std::string("no host") : list) + "; the selected installation uses " + t.host + ".");
            return done("unsupported_host");
        }
        if (!host->versions.empty() && std::find(host->versions.begin(), host->versions.end(), t.host_version) == host->versions.end()) {
            std::string list;
            for (const auto& v : host->versions) list += (list.empty() ? "" : ", ") + v;
            c.reasons.push_back("It names " + t.host + " " + list + "; the selected installation is " +
                                (t.host_version.empty() ? std::string("an undetected version") : t.host_version) + ".");
            return done("unsupported_host");
        }
        if (!m->game_builds.empty() && !t.game_build.empty() &&
            std::find(m->game_builds.begin(), m->game_builds.end(), t.game_build) == m->game_builds.end()) {
            c.reasons.push_back("It names game build(s) other than " + t.game_build + ".");
            return done("unsupported_build");
        }
    }
    for (const auto& d : m->dependencies)
        if (!dependency_present(lib, d)) c.reasons.push_back("Needs " + d.id + (d.version.empty() ? "" : " " + d.version) + ", which is not in your library.");
    if (!c.reasons.empty()) return done("missing_dependency");
    if (rec.security == "review_required") {
        for (const auto& f : rec.inspection.findings)
            if (f.severity == "review") c.reasons.push_back(f.message);
        return done("review_required");
    }
    for (const auto& [hash, host] : kVerified)
        if (hash == rec.inspection.sha256 && host == t.host) {
            c.evidence = "sixm-verified";
            return done("compatible");
        }
    c.reasons.push_back("Its manifest declares support for " + (t.host.empty() ? std::string("the hosts listed") : t.host) +
                        ". SixM has not verified it.");
    return done("experimental");
}

Value matrix_json(const Record& rec) {
    Value rows = Value::array();
    const Manifest* m = rec.inspection.manifest ? &*rec.inspection.manifest : nullptr;
    for (const char* host : kKnownHosts) {
        std::string versions = "—", state = "Not declared";
        if (m)
            for (const auto& h : m->hosts)
                if (h.host == host) {
                    versions.clear();
                    for (const auto& v : h.versions) versions += (versions.empty() ? "" : ", ") + v;
                    if (versions.empty()) versions = "any version (unstated)";
                    state = "Declared by the author";
                }
        if (rec.security == "blocked") state = "Blocked";
        rows.push(obj({{"host", host}, {"versions", versions}, {"state", state},
                       {"builds", m ? strings_json(m->game_builds) : Value::array()}}));
    }
    return rows;
}

// ---- presets ------------------------------------------------------------------------------------------
std::optional<Preset> parse_preset_file(const std::string& text, std::string& error) {
    if (text.size() > 64 * 1024) return error = "A preset file is at most 64 KiB.", std::nullopt;
    const auto doc = json::parse(text);
    if (!doc || !doc->is_object()) return error = "Not a SixM mod preset (not JSON).", std::nullopt;
    for (const auto& [k, v] : doc->as_object())
        if (k != "schema" && k != "name" && k != "about" && k != "mods") return error = "Unknown field \"" + clean(k, 40) + "\": presets hold mod identities only.", std::nullopt;
    if (doc->get_string("schema") != kPresetSchema) return error = "Not a SixM mod preset (" + std::string(kPresetSchema) + ").", std::nullopt;
    Preset p;
    p.name = clean(doc->get_string("name"), 60);
    p.about = clean(doc->get_string("about"), 200);
    if (p.name.empty()) return error = "The preset has no name.", std::nullopt;
    const Value* mods = doc->find("mods");
    if (!mods || !mods->is_array() || mods->as_array().size() > 100) return error = "mods must be a list of at most 100 entries.", std::nullopt;
    for (const auto& x : mods->as_array()) {
        if (!x.is_object()) return error = "Each mod is an object.", std::nullopt;
        for (const auto& [k, v] : x.as_object())
            if (k != "id" && k != "version" && k != "sha256" && k != "name") return error = "Unknown mod field \"" + clean(k, 40) + "\".", std::nullopt;
        const std::string sha = x.get_string("sha256");
        if (!hex64(sha)) return error = "Each mod needs its package's sha256 (64 lower-case hex).", std::nullopt;
        const std::string id = x.get_string("id");
        if (!id.empty() && !token(id)) return error = "A mod id is not valid.", std::nullopt;
        const std::string ver = x.get_string("version");
        if (!ver.empty() && !token(ver, 32)) return error = "A mod version is not valid.", std::nullopt;
        p.items.push_back({"m-" + sha.substr(0, 16), id, ver, sha});
    }
    return p;
}

std::string export_preset(const Preset& p) {
    Value mods = Value::array();
    for (const auto& i : p.items) mods.push(obj({{"id", i.id}, {"version", i.version}, {"sha256", i.sha256}}));
    return json::serialize(obj({{"schema", kPresetSchema}, {"name", p.name}, {"about", p.about}, {"mods", mods}}));
}

Value preset_check(const Library& lib, const Preset& p, const Target& t) {
    Value items = Value::array();
    int problems = 0;
    std::set<std::string> ids;
    for (const auto& i : p.items) {
        const Record* r = find(lib, i.lid);
        if (r && r->inspection.manifest) ids.insert(r->inspection.manifest->id);
    }
    for (const auto& i : p.items) {
        const Record* r = find(lib, i.lid);
        std::string state, why;
        if (!r) {
            state = "missing";
            why = "Not in your library (" + (i.id.empty() ? i.sha256.substr(0, 12) : i.id + " " + i.version) + "). Import it yourself; SixM downloads nothing.";
        } else if (r->inspection.sha256 != i.sha256) {
            state = "changed";
            why = "The library copy is not the package this preset names.";
        } else {
            const Compat c = assess(*r, t, lib);
            state = c.state;
            why = c.reasons.empty() ? "" : c.reasons.front();
            if (state == "experimental" && r->inspection.manifest)
                for (const auto& other : r->inspection.manifest->conflicts)
                    if (ids.count(other)) {
                        state = "conflicting";
                        why = "Cannot run with " + other + ", which is also in this preset.";
                    }
            if (r->inspection.manifest && state == "experimental")
                for (const auto& d : r->inspection.manifest->dependencies)
                    if (!ids.count(d.id)) {
                        state = "missing_dependency";
                        why = "Needs " + d.id + " in the same preset.";
                    }
            if (!r->approval.approved && state != "blocked" && state != "quarantined") why = (why.empty() ? "" : why + " ") + "Not approved by you yet.";
        }
        const bool ok = r && (state == "compatible" || state == "experimental") && r->approval.approved;
        if (!ok) ++problems;
        items.push(obj({{"lid", i.lid}, {"name", r ? Value(r->name) : Value(i.id)}, {"state", state}, {"label", label_of(state)},
                        {"approved", r && r->approval.approved}, {"ok", ok}, {"reason", why}}));
    }
    return obj({{"items", items}, {"problems", problems}, {"count", static_cast<int>(p.items.size())}});
}

Value preset_json(const Preset& p) {
    Value items = Value::array();
    for (const auto& i : p.items) items.push(obj({{"lid", i.lid}, {"id", i.id}, {"version", i.version}, {"sha256", i.sha256}}));
    return obj({{"id", p.id}, {"name", p.name}, {"about", p.about}, {"builtin", p.builtin}, {"locked", p.locked}, {"items", items}});
}

// ---- server policies -----------------------------------------------------------------------------------
Policy parse_policy(const Value* v) {
    Policy p;
    if (!v || !v->is_object()) return p;
    p.advertised = true;
    if (v->find("schema") && v->get_string("schema") != "sixm.mod-policy.v1") {
        p.note = "The server supplied an unsupported mod policy version.";
        return p;
    }
    const std::string mode = v->get_string("mode");
    if (mode == "vanilla" || mode == "approved" || mode == "freeroam" || mode == "custom" || mode == "developer") p.mode = mode;
    p.extensions = p.mode != "vanilla" && v->get_bool("extensions");
    const auto names = [](const Value* a, std::vector<std::string>& out, std::size_t max, std::size_t len) {
        if (!a || !a->is_array()) return;
        for (const auto& x : a->as_array())
            if (x.is_string() && out.size() < max && token(x.as_string(), len)) out.push_back(x.as_string());
    };
    if (const Value* list = v->find("allowed")) {
        const auto reject = [&] {
            p.extensions = false;
            p.allowed.clear();
            p.note = "The server supplied an invalid package approval list.";
            return p;
        };
        if (!list->is_array() || list->as_array().size() > 24) return reject();
        std::set<std::string> ids;
        for (const auto& item : list->as_array()) {
            Policy::Allowed a;
            a.id = item.get_string("id");
            const auto* versions = item.find("versions");
            const auto* hashes = item.find("sha256");
            if (!item.is_object() || !token(a.id) || !ids.insert(a.id).second ||
                !versions || !versions->is_array() || versions->as_array().empty() || versions->as_array().size() > 8 ||
                !hashes || !hashes->is_array() || hashes->as_array().empty() || hashes->as_array().size() > 8) return reject();
            for (const auto& version : versions->as_array()) {
                if (!version.is_string() || !token(version.as_string(), 32)) return reject();
                a.versions.push_back(version.as_string());
            }
            for (const auto& h : hashes->as_array()) {
                if (!h.is_string() || !hex64(h.as_string())) return reject();
                a.sha256.push_back(h.as_string());
            }
            p.allowed.push_back(std::move(a));
        }
    }
    names(v->find("categories"), p.categories, 16, 24);
    names(v->find("gameplay"), p.gameplay, 32, 40);
    names(v->find("restricted"), p.restricted, 32, 40);
    p.note = clean(v->get_string("note"), 200);
    return p;
}

Value policy_json(const Policy& p) {
    Value allowed = Value::array();
    for (const auto& a : p.allowed) allowed.push(obj({{"id", a.id}, {"versions", strings_json(a.versions)}, {"sha256", strings_json(a.sha256)}}));
    static const std::map<std::string, std::string> labels = {{"vanilla", "Standard"}, {"approved", "Approved extensions"},
                                                              {"freeroam", "Modded freeroam"}, {"custom", "Custom rules"},
                                                              {"developer", "Developer testing"}};
    return obj({{"advertised", p.advertised}, {"mode", p.mode}, {"label", labels.at(p.mode)}, {"extensions", p.extensions},
                {"modded", p.mode == "freeroam" || p.mode == "custom" || p.mode == "developer" || (p.extensions && p.mode == "approved")},
                {"allowed", allowed}, {"categories", strings_json(p.categories)}, {"gameplay", strings_json(p.gameplay)},
                {"restricted", strings_json(p.restricted)}, {"note", p.note}});
}

Value policy_check(const Library& lib, const Preset& preset, const Policy& policy) {
    Value items = Value::array();
    if (preset.items.empty())
        return obj({{"state", "ok"}, {"summary", "No extensions selected: every server accepts this preset."}, {"items", items}});
    int prohibited = 0;
    for (const auto& i : preset.items) {
        const Record* r = find(lib, i.lid);
        const Manifest* m = r && r->inspection.manifest ? &*r->inspection.manifest : nullptr;
        bool allowed = false;
        std::string why;
        if (!policy.extensions) {
            why = policy.advertised ? (policy.note.empty() ? "This server allows no client extensions." : policy.note)
                                    : "This server does not say it allows extensions, so none are assumed allowed.";
        } else if (!m) {
            why = "Undescribed packages (no sixm-mod.json) cannot match a server's list.";
        } else {
            const auto rule = std::find_if(policy.allowed.begin(), policy.allowed.end(), [&](const auto& a) { return a.id == m->id; });
            if (rule != policy.allowed.end()) {
                allowed = std::find(rule->versions.begin(), rule->versions.end(), m->version) != rule->versions.end() &&
                          std::find(rule->sha256.begin(), rule->sha256.end(), r->inspection.sha256) != rule->sha256.end();
            }
            // Category-only rules cover strictly local declarative settings. A
            // model or native plugin cannot opt out of byte-level approval by
            // declaring itself a camera extension.
            const bool localSettings = !m->multiplayer && r->inspection.payload == "config" &&
                (m->category == "camera" || m->category == "visual" || m->category == "audio" || m->category == "diagnostics") &&
                std::all_of(r->inspection.files.begin(), r->inspection.files.end(), [](const FileEntry& f) {
                    const auto extension = ext_of(f.path);
                    return lower(f.path) == "sixm-mod.json" || f.role == "text" ||
                           (f.role == "config" && (extension == ".ini" || extension == ".cfg" || extension == ".conf"));
                });
            if (allowed) why = "Approved by the server (" + m->id + " " + m->version + ").";
            else if (rule != policy.allowed.end()) why = "The server requires another version or SHA-256 digest for this package.";
            else if (policy.mode != "approved" && localSettings &&
                     std::find(policy.categories.begin(), policy.categories.end(), m->category) != policy.categories.end()) {
                allowed = true;
                why = "The server allows " + m->category + " extensions.";
            } else {
                why = localSettings ? "The server has not approved this local settings package or its category."
                                    : "The server must approve this package's exact ID, version and SHA-256 digest.";
            }
        }
        if (!allowed) ++prohibited;
        items.push(obj({{"lid", i.lid}, {"name", r ? Value(r->name) : Value(i.id)}, {"allowed", allowed}, {"reason", why}}));
    }
    const std::string state = prohibited ? "prohibited" : "ok";
    const std::string summary = prohibited ? std::to_string(prohibited) + " of " + std::to_string(preset.items.size()) +
                                                 " selected extension(s) are not permitted on this server."
                                           : "Every selected extension is permitted by this server's advertised policy.";
    return obj({{"state", state}, {"summary", summary}, {"items", items}});
}

// ---- session preparation -----------------------------------------------------------------------------
namespace {
std::atomic<bool> g_native_staging{false};
constexpr char kSessionSchema[] = "sixm.mod-session.v1";
bool inside(const fs::path& root, const fs::path& p) {
    const auto rel = p.lexically_normal().lexically_relative(root.lexically_normal());
    return !rel.empty() && rel.native().rfind(L"..", 0) != 0 && !rel.is_absolute() && rel.native() != L".";
}
} // namespace

bool native_staging_enabled() { return g_native_staging.load(); }
void enable_native_staging_for_selftest(bool on) { g_native_staging = on; }

Value cleanup(const SessionTarget& t, std::string& error) {
    Value removed = Value::array(), kept = Value::array(), unknown = Value::array();
    bool unexpected_native = false;
    Value remaining = Value::array(); // staged files that could not be removed now (in use): kept in the record
    std::error_code ec;
    if (const auto text = read_all(t.record, 1 << 20)) {
        const auto doc = json::parse(*text);
        if (doc && doc->is_object() && doc->get_string("schema") == kSessionSchema)
            if (const Value* st = doc->find("staged"); st && st->is_array())
                for (const auto& s : st->as_array()) {
                    const std::string rel = s.get_string("path");
                    std::string why;
                    const fs::path p = t.mods_dir / wide(rel);
                    if (!safe_relative_path(rel, why) || !inside(t.mods_dir, p) || kProtected.count(base_of(rel)) ||
                        std::find(t.protected_names.begin(), t.protected_names.end(), base_of(rel)) != t.protected_names.end()) continue;
                    std::uint64_t size = 0;
                    const auto h = sha256_file(p, size);
                    if (!h) continue; // already gone
                    const DWORD a = GetFileAttributesW(p.c_str());
                    if (*h == s.get_string("sha256") && !(a & FILE_ATTRIBUTE_REPARSE_POINT) && no_links_between(t.mods_dir, p)) {
                        fs::remove(p, ec);
                        if (ec) {
                            kept.push(obj({{"path", rel}, {"why", "could not be deleted (in use?); removed next time"}}));
                            remaining.push(obj({{"path", rel}, {"sha256", s.get_string("sha256")}}));
                        } else {
                            removed.push(rel);
                            // Folders SixM created for it, once empty.
                            for (fs::path d = p.parent_path(); inside(t.mods_dir, d) && fs::is_empty(d, ec) && !ec; d = d.parent_path()) fs::remove(d, ec);
                        }
                    } else {
                        kept.push(obj({{"path", rel}, {"why", "changed since SixM staged it; left in place"}}));
                    }
                }
        if (remaining.as_array().empty()) fs::remove(t.record, ec);
        else {
            std::string e;
            gfx::atomic_write(t.record, json::serialize(obj({{"schema", kSessionSchema}, {"staged", remaining}})), e);
        }
        if (ec) error = "Could not clear the session record.";
    }
    // Anything else in the host's extension folder that is not a SixM component.
    if (fs::is_directory(t.mods_dir, ec))
        for (const auto& e : fs::directory_iterator(t.mods_dir, ec)) {
            const std::string name = lower(utf8(e.path().filename().wstring()));
            if (std::find(t.protected_names.begin(), t.protected_names.end(), name) != t.protected_names.end()) continue;
            if (name.size() > 4 && name.compare(name.size() - 4, 4, ".log") == 0) continue; // the host's own logs
            const auto ext = ext_of(name);
            if (ext == ".dll" || ext == ".asi" || ext == ".exe") {
                // Existing private profiles may already have their reviewed native frontend loader in use.
                if (name == "winmm.dll" && !(GetFileAttributesW(e.path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)) {
                    // 0.2.33 ships the same loader with the build machine's folder name neutralised (04d679f1...);
                    // 0.2.40 leaves the Scaleform URL slot to the host's prompts (40bc91f5...);
                    // 0.2.47 also serves files the game opens by row (b21edea3...). A crashed or killed game
                    // leaves it here until the next start removes it (Install-GameContent.ps1, Remove-GameContent).
                    constexpr const char *reviewed[] = {"8d8c77134cd99fe5047ae771959e05a6ab7edf3bd801f87f70f2251b166cc38d",
                                                        "04d679f1f006aade0f66dd04a385cfd6e5b6ba4fdac5225ae0424793ef8c3ec7",
                                                        "40bc91f5e17a3c3d31b9dadd3dae38350a66d5bf64deaa9ba460249593133ca1",
                                                        "b21edea3a9ce9f4f23fbe6f38d3b6412436821186ff51640759aa93a3786865b"};
                    if (const auto bytes = read_all(e.path(), 1048576);
                        bytes && std::find(std::begin(reviewed), std::end(reviewed), sha256_of(*bytes)) != std::end(reviewed)) continue;
                }
                // SixM Online's approved mod menu: the player's own Kerosene 0.11.0-alpha (MIT), copied from their Larp
                // folder by Start-VisibleGame only when it is this reviewed release.
                if (name == "kerosene.asi" && !(GetFileAttributesW(e.path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)) {
                    constexpr auto kerosene = "65ef4e2d21a098cb4f0428e9150aa8d1cf9281b55786291babaf91e718362e28";
                    if (const auto bytes = read_all(e.path(), 8u << 20); bytes && sha256_of(*bytes) == kerosene) continue;
                }
                unexpected_native = true;
            }
            if (unknown.as_array().size() < 32) unknown.push(utf8(e.path().filename().wstring()));
        }
    return obj({{"removed", removed}, {"kept", kept}, {"unknown", unknown}, {"unexpected_native", unexpected_native}});
}

Value prepare(const Library& lib, const Preset& preset, const Target& target, const Policy& policy, const SessionTarget& t,
              const fs::path& store_root, std::string& error) {
    Value staged = Value::array(), skipped = Value::array();
    Value record_list = Value::array();
    std::error_code ec;
    const Value check = policy_check(lib, preset, policy);
    const auto save_record = [&]() -> bool {
        std::string e;
        fs::create_directories(t.record.parent_path(), ec);
        return gfx::atomic_write(t.record, json::serialize(obj({{"schema", kSessionSchema}, {"staged", record_list}})), e);
    };
    for (const auto& item : preset.items) {
        const Record* r = find(lib, item.lid);
        const auto skip = [&](const std::string& why) { skipped.push(obj({{"name", r ? r->name : item.id}, {"why", why}})); };
        if (!r || r->inspection.sha256 != item.sha256) {
            skip("not in your library as this preset names it");
            continue;
        }
        const Compat c = assess(*r, target, lib);
        if (!r->approval.approved) {
            skip("not approved by you");
            continue;
        }
        if (c.state != "compatible" && c.state != "experimental") {
            skip(c.label + (c.reasons.empty() ? "" : ": " + c.reasons.front()));
            continue;
        }
        bool permitted = false;
        if (const Value* items = check.find("items"))
            for (const auto& x : items->as_array())
                if (x.get_string("lid") == r->lid) permitted = x.get_bool("allowed");
        if (!permitted) {
            skip("not permitted by the server");
            continue;
        }
        if (r->inspection.payload != "host-plugin" && r->inspection.payload != "config") {
            skip("this kind of package (" + r->inspection.payload + ") is not prepared for sessions");
            continue;
        }
        if (r->inspection.payload == "host-plugin" && !native_staging_enabled()) {
            skip("native extensions are not prepared: their safe coexistence with SixM's multiplayer runtime is not established");
            continue;
        }
        // Copy plugin and configuration files; never over anything, never a SixM component.
        bool fine = true;
        for (const auto& f : r->inspection.files) {
            if (f.role != "plugin" && f.role != "config") continue;
            if (lower(f.path) == "sixm-mod.json") continue;
            const fs::path dest = t.mods_dir / wide(f.path);
            std::string why;
            if (!safe_relative_path(f.path, why) || !inside(t.mods_dir, dest) || kProtected.count(base_of(f.path))) {
                fine = false;
                skip(clean(f.path, 80) + ": refused");
                break;
            }
            if (fs::exists(dest, ec)) {
                fine = false;
                skip(clean(f.path, 80) + " already exists in the host's extension folder; nothing was overwritten");
                break;
            }
            const auto body = read_all(store_root / wide(r->lid) / wide(f.path), 128ull << 20);
            if (!body || sha256_of(*body) != f.sha256) {
                fine = false;
                skip("the library copy of " + clean(f.path, 80) + " is missing or changed");
                break;
            }
            // Record first, then write: an interruption leaves a record the next cleanup can act on.
            record_list.push(obj({{"path", f.path}, {"sha256", f.sha256}}));
            if (!save_record()) {
                error = "Could not write the session record.";
                return obj({{"staged", staged}, {"skipped", skipped}, {"ok", false}});
            }
            fs::create_directories(dest.parent_path(), ec);
            HANDLE h = CreateFileW(dest.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            DWORD done = 0;
            const bool wrote = h != INVALID_HANDLE_VALUE && WriteFile(h, body->data(), static_cast<DWORD>(body->size()), &done, nullptr) && done == body->size();
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            if (!wrote) {
                fine = false;
                skip("could not write " + clean(f.path, 80));
                break;
            }
            staged.push(f.path);
        }
        (void)fine;
    }
    return obj({{"staged", staged}, {"skipped", skipped}, {"ok", true}, {"native_staging", native_staging_enabled()}});
}

// ---- JSON for the page ---------------------------------------------------------------------------------
Value inspection_json(const Inspection& in) {
    Value v = inspection_store_json(in);
    // The page needs counts by role, not every hash.
    std::map<std::string, int> roles;
    for (const auto& f : in.files) roles[f.role]++;
    Value r = Value::object();
    for (const auto& [k, n] : roles) r.set(k, n);
    v.set("roles", r);
    return v;
}

Value record_json(const Record& rec, const Target& t, const Library& lib) {
    const Compat c = assess(rec, t, lib);
    Value reasons = Value::array();
    for (const auto& s : c.reasons) reasons.push(s);
    Value in_presets = Value::array();
    for (const auto& p : lib.presets)
        for (const auto& i : p.items)
            if (i.lid == rec.lid) in_presets.push(p.id);
    // The original location, with the user's profile folder masked.
    std::string orig = rec.original;
    wchar_t profile[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH)) {
        const std::string pf = utf8(profile);
        if (!pf.empty() && lower(orig).rfind(lower(pf), 0) == 0) orig = "%USERPROFILE%" + orig.substr(pf.size());
    }
    const Manifest* m = rec.inspection.manifest ? &*rec.inspection.manifest : nullptr;
    Value deps = Value::array();
    if (m)
        for (const auto& d : m->dependencies) deps.push(obj({{"id", d.id}, {"version", d.version}, {"present", dependency_present(lib, d)}}));
    Value lifecycle = Value::array();
    const bool validated = rec.security != "blocked" && (m || rec.inspection.payload == "config" || rec.inspection.payload == "ui-resource");
    lifecycle.push(obj({{"step", "Detected"}, {"done", true}}));
    lifecycle.push(obj({{"step", "Imported for inspection"}, {"done", true}}));
    lifecycle.push(obj({{"step", "Format validated"}, {"done", validated}}));
    lifecycle.push(obj({{"step", "Compatibility assessed"}, {"done", c.evidence != "none"}}));
    lifecycle.push(obj({{"step", "Security reviewed (static checks)"}, {"done", rec.security == "no_problem_found"}}));
    lifecycle.push(obj({{"step", "Approved for use"}, {"done", rec.approval.approved}}));
    lifecycle.push(obj({{"step", "Selected in a preset"}, {"done", !in_presets.as_array().empty()}}));
    lifecycle.push(obj({{"step", "Prepared for a session"}, {"done", false}}));
    return obj({{"lid", rec.lid}, {"name", rec.name}, {"version", rec.version}, {"author", rec.author}, {"description", rec.description},
                {"category", rec.category}, {"source", rec.source}, {"licence", rec.licence}, {"original", orig},
                {"original_name", rec.original_name}, {"imported", rec.imported}, {"stored", rec.stored}, {"note", rec.note},
                {"id", m ? Value(m->id) : Value()}, {"stage", rec.stage}, {"security", rec.security},
                {"approval", obj({{"approved", rec.approval.approved}, {"uses", strings_json(rec.approval.uses)}, {"at", rec.approval.at}})},
                {"compat", obj({{"state", c.state}, {"label", c.label}, {"reasons", reasons}, {"evidence", c.evidence}, {"multiplayer", c.multiplayer}})},
                {"permissions", m ? strings_json(m->permissions) : Value::array()}, {"conflicts", m ? strings_json(m->conflicts) : Value::array()},
                {"dependencies", deps}, {"matrix", matrix_json(rec)}, {"presets", in_presets}, {"lifecycle", lifecycle},
                {"inspection", inspection_json(rec.inspection)}});
}

Value scan_folder(const fs::path& folder) {
    Value out = Value::array();
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) return out;
    for (const auto& e : fs::directory_iterator(folder, ec)) {
        if (out.as_array().size() >= 200) break;
        const DWORD a = GetFileAttributesW(e.path().c_str());
        if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        const std::string name = utf8(e.path().filename().wstring());
        std::string kind;
        if (a & FILE_ATTRIBUTE_DIRECTORY) {
            bool manifest = fs::exists(e.path() / L"sixm-mod.json", ec), plugin = false;
            for (const auto& f : fs::directory_iterator(e.path(), ec)) {
                const std::string ext = lower(f.path().extension().string());
                if (ext == ".asi" || ext == ".dll") plugin = true;
            }
            if (manifest) kind = "SixM package folder";
            else if (plugin) kind = "folder with plugins";
            else continue;
        } else {
            const std::string ext = lower(e.path().extension().string());
            if (ext == ".sixmod") kind = "SixM package";
            else if (ext == ".zip") kind = "ZIP archive";
            else if (ext == ".asi" || ext == ".dll") kind = "plugin file";
            else continue;
        }
        std::uint64_t size = 0;
        if (!(a & FILE_ATTRIBUTE_DIRECTORY)) size = fs::file_size(e.path(), ec);
        out.push(obj({{"name", name}, {"path", utf8(e.path().wstring())}, {"kind", kind}, {"size", static_cast<double>(size)}}));
    }
    return out;
}

bool unzip(const std::string& data, std::vector<std::pair<std::string, std::string>>& files, std::string& why, const Limits& limits) {
    std::vector<ZipEntry> entries;
    if (!zip_directory(data, entries, why, limits)) return false;
    std::uint64_t total = 0;
    for (const auto& z : entries) {
        if (!z.name.empty() && z.name.back() == '/') continue;
        if (z.flags & 1) return why = "encrypted entries are not supported", false;
        if (z.usize > limits.max_file || (total += z.usize) > limits.max_total) return why = "the archive unpacks too large", false;
        std::string body;
        const auto* src = reinterpret_cast<const unsigned char*>(data.data()) + z.data;
        if (z.method == 0) body.assign(reinterpret_cast<const char*>(src), static_cast<std::size_t>(z.csize));
        else if (z.method != 8 || !inflate(src, static_cast<std::size_t>(z.csize), body, z.usize)) return why = "an entry could not be unpacked", false;
        if (body.size() != z.usize) return why = "an entry has the wrong size", false;
        files.emplace_back(z.name, std::move(body));
    }
    return true;
}

std::string sha256_hex(const std::string& data) { return sha256_of(data); }

} // namespace sixm_launcher::mods
