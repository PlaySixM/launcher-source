#include "test_framework.hpp"

#include "msix/ui/content.hpp"

#include <windows.h>

#include <filesystem>
#include <fstream>

using namespace msix::ui;
namespace fs = std::filesystem;

MSIX_TEST(path_normalisation_accepts_clean_paths) {
    CHECK_EQ(normalise_resource_path("/").value(), std::string("index.html"));
    CHECK_EQ(normalise_resource_path("").value(), std::string("index.html"));
    CHECK_EQ(normalise_resource_path("/css/site.css").value(), std::string("css/site.css"));
    CHECK_EQ(normalise_resource_path("/a//b.js").value(), std::string("a/b.js"));
    CHECK_EQ(normalise_resource_path("/img/my%20car.png").value(), std::string("img/my car.png"));
    CHECK_EQ(normalise_resource_path("/sub/").value(), std::string("sub/index.html"));
    CHECK_EQ(normalise_resource_path("/.well-known/x.json").value(), std::string(".well-known/x.json"));
}

MSIX_TEST(path_normalisation_rejects_traversal_and_windows_tricks) {
    const char* bad[] = {
        "/../secret.txt", "/a/../../b", "/./a", "/%2e%2e/x", "/%2E%2e%2fx", "/a%2fb", "/a%5cb",
        "/a\\..\\b",      "/c:/windows/win.ini", "/a:stream", "/file.txt::$DATA", "/CON", "/nul.txt",
        "/com1.js",       "/lpt9", "/a./b", "/a /b", "/x%00.html", "/%zz", "/a\x01", "/a*b", "/a?b",
        "/a|b",           "/a<b", "/a\"b",
        "/%FF",           "/%C0%AF", "/x%E2%82", // decode to invalid UTF-8 (audit R-H1)
    };
    for (const char* b : bad) {
        if (normalise_resource_path(b).ok()) throw msix::test::Failure(__FILE__, __LINE__, std::string("accepted ") + b);
    }
    CHECK(!normalise_resource_path(std::string(2000, 'a')).ok());
}

MSIX_TEST(mime_types_are_allow_listed) {
    CHECK_EQ(mime_type_for("index.html"), std::string("text/html; charset=utf-8"));
    CHECK_EQ(mime_type_for("a/b.MJS"), std::string("text/javascript; charset=utf-8"));
    CHECK_EQ(mime_type_for("x.exe"), std::string("application/octet-stream"));
    CHECK_EQ(mime_type_for("noext"), std::string("application/octet-stream"));
    CHECK_EQ(mime_type_for("dir.d/file"), std::string("application/octet-stream"));
}

MSIX_TEST(memory_provider_serves_per_resource) {
    MemoryContentProvider p;
    p.add("bank", "index.html", "<p>bank</p>");
    CHECK(p.load("bank", "index.html").ok());
    CHECK(p.load("bank", "index.html")->mime_type.starts_with("text/html"));
    CHECK(p.load("shop", "index.html").error().code == Errc::not_found);
}

MSIX_TEST(directory_provider_stays_inside_resource_root) {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    const fs::path root = fs::path(tmp) / ("msix_ui_test_" + std::to_string(GetCurrentProcessId()));
    fs::remove_all(root);
    fs::create_directories(root / "shop" / "css");
    fs::create_directories(root / "bank");
    std::ofstream(root / "shop" / "index.html") << "<p>shop</p>";
    std::ofstream(root / "shop" / "css" / "a.css") << "p{}";
    std::ofstream(root / "bank" / "secret.json") << "{\"pin\":1234}";
    std::ofstream(root / "outside.txt") << "outside";
    {
        std::ofstream big(root / "shop" / "big.bin", std::ios::binary);
        big << std::string(2048, 'x');
    }
    DirectoryContentProvider p(root, 1024);
    CHECK_EQ(p.load("shop", "index.html")->body, std::string("<p>shop</p>"));
    CHECK(p.load("shop", "css/a.css").ok());
    CHECK(p.load("shop", "missing.html").error().code == Errc::not_found);
    CHECK(p.load("shop", "css").error().code == Errc::not_found); // directory
    CHECK(p.load("shop", "big.bin").error().code == Errc::limit_exceeded);
    // Even if a caller bypasses normalisation, the provider refuses to leave the root.
    CHECK(!p.load("shop", "../bank/secret.json").ok());
    CHECK(!p.load("shop", "../outside.txt").ok());
    CHECK(!p.load("shop", "..\\outside.txt").ok());
    // A junction inside the resource pointing elsewhere is refused after resolution.
    const fs::path link = root / "shop" / "link";
    const std::wstring cmd = L"cmd /c mklink /J \"" + link.wstring() + L"\" \"" + (root / "bank").wstring() + L"\" >nul";
    if (_wsystem(cmd.c_str()) == 0 && fs::exists(link)) {
        CHECK(!p.load("shop", "link/secret.json").ok());
    }
    fs::remove_all(root);
}
