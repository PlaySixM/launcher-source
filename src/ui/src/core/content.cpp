// Content providers and resource path normalisation (content.hpp).
#include "msix/ui/content.hpp"

#include "core/url.hpp"
#include "msix/ui/json.hpp"

#include <array>
#include <fstream>
#include <map>
#include <mutex>
#include <system_error>

namespace msix::ui {

namespace {

std::string lower_ascii(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

std::filesystem::path u8p(std::string_view s) {
    return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

bool is_device_name(std::string_view segment) {
    // Windows reserves these names in every directory, with or without an extension.
    std::string base = lower_ascii(segment.substr(0, segment.find('.')));
    static constexpr std::array<std::string_view, 6> plain{"con", "prn", "aux", "nul", "conin$", "conout$"};
    for (auto n : plain)
        if (base == n) return true;
    if (base.size() == 4 && (base.starts_with("com") || base.starts_with("lpt")) &&
        ((base[3] >= '0' && base[3] <= '9') || static_cast<unsigned char>(base[3]) >= 0x80))
        return true;
    return false;
}

} // namespace

std::string mime_type_for(std::string_view path) {
    const std::size_t dot = path.rfind('.');
    const std::size_t slash = path.rfind('/');
    if (dot == std::string_view::npos || (slash != std::string_view::npos && dot < slash))
        return "application/octet-stream";
    const std::string ext = lower_ascii(path.substr(dot + 1));
    static const std::map<std::string, std::string, std::less<>> types{
        {"html", "text/html; charset=utf-8"},   {"htm", "text/html; charset=utf-8"},
        {"js", "text/javascript; charset=utf-8"}, {"mjs", "text/javascript; charset=utf-8"},
        {"css", "text/css; charset=utf-8"},     {"json", "application/json"},
        {"map", "application/json"},            {"txt", "text/plain; charset=utf-8"},
        {"svg", "image/svg+xml"},               {"png", "image/png"},
        {"jpg", "image/jpeg"},                  {"jpeg", "image/jpeg"},
        {"gif", "image/gif"},                   {"webp", "image/webp"},
        {"avif", "image/avif"},                 {"ico", "image/x-icon"},
        {"woff", "font/woff"},                  {"woff2", "font/woff2"},
        {"ttf", "font/ttf"},                    {"otf", "font/otf"},
        {"wasm", "application/wasm"},           {"mp3", "audio/mpeg"},
        {"ogg", "audio/ogg"},                   {"wav", "audio/wav"},
        {"mp4", "video/mp4"},                   {"webm", "video/webm"},
        {"ts", "application/octet-stream"}, // never execute TypeScript sources
    };
    const auto it = types.find(ext);
    return it == types.end() ? "application/octet-stream" : it->second;
}

Result<std::string> normalise_resource_path(std::string_view url_path) {
    if (url_path.size() > 1024) return make_error(Errc::invalid_argument, "path too long");
    // Encoded separators and dots are rejected before decoding so "%2e%2e%2f" cannot
    // smuggle traversal past the segment checks below.
    const std::string lowered = lower_ascii(url_path);
    for (std::string_view bad : {"%2f", "%5c", "%00", "%2e"})
        if (lowered.find(bad) != std::string::npos) return make_error(Errc::invalid_argument, "encoded separator or dot");
    auto decoded = detail::percent_decode(url_path);
    if (!decoded) return make_error(Errc::invalid_argument, "malformed percent-encoding");
    std::string p = std::move(decoded).value();
    // Decoded bytes must be UTF-8: they become a std::filesystem::path, which throws on
    // invalid sequences (audit R-H1).
    if (!json::is_valid_utf8(p)) return make_error(Errc::invalid_argument, "path is not valid UTF-8");

    std::string out;
    std::size_t start = 0;
    while (start <= p.size()) {
        std::size_t slash = p.find('/', start);
        if (slash == std::string::npos) slash = p.size();
        const std::string_view seg(p.data() + start, slash - start);
        start = slash + 1;
        if (seg.empty()) {
            if (slash == p.size()) break;
            continue; // "//" or leading '/'
        }
        if (seg == "." || seg == "..") return make_error(Errc::invalid_argument, "dot segment");
        for (char c : seg) {
            const auto u = static_cast<unsigned char>(c);
            if (u < 0x20 || u == 0x7F || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' ||
                c == '>' || c == '|')
                return make_error(Errc::invalid_argument, "forbidden character in path");
        }
        if (seg.back() == '.' || seg.back() == ' ') return make_error(Errc::invalid_argument, "trailing dot or space");
        if (is_device_name(seg)) return make_error(Errc::invalid_argument, "reserved device name");
        if (!out.empty()) out.push_back('/');
        out.append(seg);
        if (slash == p.size()) break;
    }
    if (out.empty() || (!p.empty() && p.back() == '/')) {
        if (!out.empty()) out.push_back('/');
        out += "index.html";
    }
    if (out.size() > 512) return make_error(Errc::invalid_argument, "path too long");
    return out;
}

// ---- MemoryContentProvider --------------------------------------------------------------

struct MemoryContentProvider::Impl {
    std::mutex m;
    std::map<std::string, Content, std::less<>> files; // "<resource>/<path>"
};

MemoryContentProvider::MemoryContentProvider() : impl_(new Impl) {}
MemoryContentProvider::~MemoryContentProvider() { delete impl_; }

void MemoryContentProvider::add(std::string_view resource_id, std::string_view path, std::string body,
                                std::string_view mime_type) {
    std::lock_guard lock(impl_->m);
    std::string key = std::string(resource_id) + "/" + std::string(path);
    impl_->files[key] = Content{std::move(body), mime_type.empty() ? mime_type_for(path) : std::string(mime_type)};
}

Result<Content> MemoryContentProvider::load(std::string_view resource_id, std::string_view path) {
    std::lock_guard lock(impl_->m);
    const auto it = impl_->files.find(std::string(resource_id) + "/" + std::string(path));
    if (it == impl_->files.end()) return make_error(Errc::not_found);
    return it->second;
}

// ---- DirectoryContentProvider -----------------------------------------------------------

struct DirectoryContentProvider::Impl {
    std::filesystem::path root;
    std::size_t max_bytes;
};

DirectoryContentProvider::DirectoryContentProvider(std::filesystem::path root, std::size_t max_file_bytes)
    : impl_(new Impl{std::move(root), max_file_bytes}) {}
DirectoryContentProvider::~DirectoryContentProvider() { delete impl_; }

Result<Content> DirectoryContentProvider::load(std::string_view resource_id, std::string_view path) try {
    namespace fs = std::filesystem;
    std::error_code ec;
    // Resource ids are validated DNS labels and paths are normalised by msix_ui, but the
    // provider re-checks containment after resolving links (junctions, symlinks).
    const fs::path base = fs::weakly_canonical(impl_->root / u8p(resource_id), ec);
    if (ec) return make_error(Errc::not_found);
    const fs::path file = fs::weakly_canonical(base / u8p(path), ec);
    if (ec) return make_error(Errc::not_found);
    const auto rel = file.lexically_relative(base);
    if (rel.empty() || rel.native().starts_with(L"..") || rel.is_absolute())
        return make_error(Errc::permission_denied, "outside resource root");
    if (!fs::is_regular_file(file, ec)) return make_error(Errc::not_found);
    const auto size = fs::file_size(file, ec);
    if (ec) return make_error(Errc::io_error);
    if (size > impl_->max_bytes) return make_error(Errc::limit_exceeded, "file too large");
    std::ifstream in(file, std::ios::binary);
    if (!in) return make_error(Errc::io_error);
    Content c;
    c.body.resize(static_cast<std::size_t>(size));
    if (size != 0 && !in.read(c.body.data(), static_cast<std::streamsize>(size))) return make_error(Errc::io_error);
    c.mime_type = mime_type_for(path);
    return c;
} catch (const std::exception&) {
    return make_error(Errc::io_error); // never let a filesystem exception reach the engine
}

} // namespace msix::ui
