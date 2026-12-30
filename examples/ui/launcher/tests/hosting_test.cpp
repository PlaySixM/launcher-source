#include "../hosting.hpp"
#include <winsock2.h>
#include <windows.h>
#include <objbase.h>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using msix::ui::json::Value;
using sixm_launcher::hosting_request;

void check(bool success, const char* message) { if (!success) throw std::runtime_error(message); }
int free_port() {
    WSADATA data{};
    check(WSAStartup(MAKEWORD(2,2), &data) == 0, "Winsock unavailable");
    const SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int length = sizeof(address);
    const bool ok = listener != INVALID_SOCKET && bind(listener,reinterpret_cast<sockaddr*>(&address),length) == 0 &&
                    getsockname(listener,reinterpret_cast<sockaddr*>(&address),&length) == 0;
    if (listener != INVALID_SOCKET) closesocket(listener);
    WSACleanup();
    check(ok,"No loopback port available");
    return ntohs(address.sin_port);
}
int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    GUID id{};
    wchar_t guid[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, guid, 40)) return 1;
    const auto root = fs::temp_directory_path() / (std::wstring(L"sixm-host-test-") + guid);
    if (!fs::create_directory(root)) return 1;
    int status = 0;
    const auto kit = root / L"kit", profile = root / L"profile";
    std::string runningId;
    try {
        fs::create_directory(kit);
        for (const auto* file : {L"SixM-World.ps1", L"host-package.json"}) fs::copy_file(fs::path(argv[1]) / file, kit / file);
        std::ifstream manifest(kit / L"host-package.json", std::ios::binary);
        const std::string manifestText((std::istreambuf_iterator<char>(manifest)), {});
        auto inventory = msix::ui::json::parse(manifestText);
        check(inventory.ok(),"Invalid test inventory");
        const fs::path archive = inventory.value().get_string("archive");
        check(archive.has_filename() && archive == archive.filename(),"Invalid host archive name");
        const bool offlineArchive = fs::is_regular_file(fs::path(argv[1]) / archive);
        if (offlineArchive) {
            const auto downloads = profile / L"hosting" / L"downloads";
            fs::create_directories(downloads);
            fs::copy_file(fs::path(argv[1]) / archive,downloads / archive);
        }
        auto request = [&](Value v) {
            auto result = hosting_request(kit, profile, v);
            if (!result.get_bool("ok")) throw std::runtime_error(result.get_string("error","unusable response"));
            return result;
        };
        auto list = [&] { return request(Value::object({{"action","list"}})); };
        const auto empty = list();
        check(empty.find("worlds") && empty.find("worlds")->as_array().empty(), "fresh profile");
        const auto created = request(Value::object({{"action","create"},{"settings", Value::object({{"name","Hosting integration"},{"port",free_port()}})}}));
        const auto* world = created.find("world");
        check(world && !world->get_bool("running") && world->get_string("network") == "loopback", "private default world");
        const auto worldId = world->get_string("id");
        auto rename = request(Value::object({{"action","configure"},{"id",worldId},{"settings",Value::object({{"name","Renamed integration"}})}}));
        check(rename.find("world") && rename.find("world")->get_string("name") == "Renamed integration","rename");
        check(!hosting_request(kit, profile, Value::object({{"action","join"},{"id",worldId}})).get_bool("ok"),"stopped world joined");
        check(!hosting_request(kit, profile, Value::object({{"action","delete"},{"id",worldId},{"confirmName","wrong"}})).get_bool("ok"),"delete confirmation");
        if (offlineArchive) {
            runningId = worldId;
            request(Value::object({{"action","start"},{"id",worldId}}));
            auto ready = request(Value::object({{"action","join"},{"id",worldId}}));
            const auto* endpoint = ready.find("world");
            check(endpoint && endpoint->get_bool("running") && endpoint->get_string("host") == "127.0.0.1" &&
                  endpoint->get_string("fingerprint").rfind("sha256/",0) == 0,"missing local listener");
            request(Value::object({{"action","stop"},{"id",worldId}}));
            runningId.clear();
            std::cout << "Verified dedicated listener start, join endpoint and clean stop.\n";
        }
        if (offlineArchive) {
            // The SixM Online freeroam preset from the host package, as a community realm.
            const auto online = request(Value::object({{"action","create"},{"settings",Value::object({{"name","Online preset"},{"template","online"},{"port",free_port()}})}}));
            const auto onlineId = online.find("world")->get_string("id");
            runningId = onlineId;
            request(Value::object({{"action","start"},{"id",onlineId}}));
            auto ready = request(Value::object({{"action","join"},{"id",onlineId}}));
            const auto* endpoint = ready.find("world");
            check(endpoint && endpoint->get_bool("running") && endpoint->get_string("template") == "online" &&
                  endpoint->get_string("fingerprint").rfind("sha256/",0) == 0,"online preset world did not start");
            const std::string text = [&] {  // closed before the world folder is archived below
                std::ifstream gameplay(profile / L"hosting" / L"worlds" / fs::path(onlineId) / L"data" / L"gameplay.toml", std::ios::binary);
                return std::string((std::istreambuf_iterator<char>(gameplay)), {});
            }();
            check(text.find("realm = \"community\"") != std::string::npos && text.find("\"vehicles.freeroam\"") != std::string::npos,
                  "online preset world is not the community SixM Online preset");
            request(Value::object({{"action","stop"},{"id",onlineId}}));
            runningId.clear();
            request(Value::object({{"action","delete"},{"id",onlineId},{"confirmName","Online preset"}}));
            std::cout << "Verified the SixM Online freeroam preset world: start, join endpoint, community realm, stop.\n";
        }
        check(request(Value::object({{"action","backup"},{"id",worldId}})).find("backup"), "backup missing");
        check(request(Value::object({{"action","delete"},{"id",worldId},{"confirmName","Renamed integration"}})).get_bool("archived"),"archive");
        const auto final = list();
        check(final.find("worlds") && final.find("worlds")->as_array().empty(), "archived world stayed listed");
        std::ofstream(kit / L"host-package.json",std::ios::app) << ' ';
        check(!hosting_request(kit, profile, Value::object({{"action","list"}})).get_bool("ok"),"modified manifest was accepted");
        fs::copy_file(fs::path(argv[1]) / L"host-package.json", kit / L"host-package.json",fs::copy_options::overwrite_existing);
        std::ofstream(kit / L"SixM-World.ps1",std::ios::app) << ' ';
        check(!hosting_request(kit, profile, Value::object({{"action","list"}})).get_bool("ok"),"modified helper was accepted");
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; status = 1; }
    if (!runningId.empty()) {
        const auto stop = hosting_request(kit,profile,Value::object({{"action","stop"},{"id",runningId}}));
        if (!stop.get_bool("ok")) { std::wcerr << L"Retained test profile: " << root.wstring() << L'\n'; return 1; }
    }
    fs::remove_all(root);
    return status;
}
