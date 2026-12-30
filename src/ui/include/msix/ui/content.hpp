// MSix UI — content providers: where a resource's HTML, scripts, styles and assets come from.
//
// The browser never reads the filesystem. Every request for a resource's origin is
// answered by the host through a ContentProvider, after msix_ui has normalised the
// path (percent-decoding, '.'/'..' rejection, no backslashes, no drive letters, no NUL,
// no Windows device names, no alternate data streams). Providers receive only clean
// relative paths such as "css/site.css".
//
// The shared MSix resource system (Assignment 004) will supply its own provider; the
// providers here are msix_ui's stand-ins for development and tests.
#pragma once

#include "msix/ui/export.hpp"
#include "msix/ui/result.hpp"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace msix::ui {

struct Content {
    std::string body;      ///< Raw bytes.
    std::string mime_type; ///< e.g. "text/html; charset=utf-8".
};

/// Thread-safety: load() is called on the host's UI thread only.
class MSIX_UI_API ContentProvider {
public:
    virtual ~ContentProvider() = default;
    /// `path` is already normalised (see normalise_resource_path). Return Errc::not_found
    /// for missing files; any other error becomes HTTP 500 without details.
    virtual Result<Content> load(std::string_view resource_id, std::string_view path) = 0;
};

/// MIME type from a file extension (allow-list; unknown -> application/octet-stream).
MSIX_UI_API std::string mime_type_for(std::string_view path);

/// Normalises a URL path ("/a/b%20c.png") into a provider path ("a/b c.png"). Rejects
/// traversal, encoded separators, control characters, backslashes, ':' (drive letters,
/// alternate data streams), Windows device names and trailing dots or spaces in
/// segments. An empty path or one ending in '/' gets "index.html" appended.
MSIX_UI_API Result<std::string> normalise_resource_path(std::string_view url_path);

/// In-memory provider for tests and generated content.
class MSIX_UI_API MemoryContentProvider final : public ContentProvider {
public:
    MemoryContentProvider();
    ~MemoryContentProvider() override;
    MemoryContentProvider(const MemoryContentProvider&) = delete;
    MemoryContentProvider& operator=(const MemoryContentProvider&) = delete;

    /// Adds or replaces a file. The MIME type defaults to mime_type_for(path).
    void add(std::string_view resource_id, std::string_view path, std::string body,
             std::string_view mime_type = {});
    Result<Content> load(std::string_view resource_id, std::string_view path) override;

private:
    struct Impl;
    Impl* impl_;
};

/// Serves <root>/<resource_id>/<path> from disk. The resolved file must stay inside
/// <root>/<resource_id> after following links, must be a regular file and at most
/// `max_file_bytes` long.
class MSIX_UI_API DirectoryContentProvider final : public ContentProvider {
public:
    explicit DirectoryContentProvider(std::filesystem::path root, std::size_t max_file_bytes = 32u << 20);
    ~DirectoryContentProvider() override;
    DirectoryContentProvider(const DirectoryContentProvider&) = delete;
    DirectoryContentProvider& operator=(const DirectoryContentProvider&) = delete;

    Result<Content> load(std::string_view resource_id, std::string_view path) override;

private:
    struct Impl;
    Impl* impl_;
};

} // namespace msix::ui
