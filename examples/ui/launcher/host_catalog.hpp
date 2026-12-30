#pragma once
// Which GTA VI port is installed in a folder (VODKA, LarpCity NVIDIA/AMD/Arc, Smoothlarp, larp-amd, MiniXS, ...).
// It reads file names and small text files only, and the build-ID text inside VODKA-family programs; it never
// runs, loads or changes anything. The table mirrors SixM tools/hosts/host-profiles.json "ports" (the source of
// truth, with upstream links): first match wins, so forks come before the host they fork. A port with a `host`
// is one the launcher already has a host profile for (larp, vodka, whiplash), which then decides its version and
// whether it can join; any other port is recognised and reported unsupported with its reason.
#include <filesystem>
#include <string>
#include <vector>

namespace sixm::launcher::hosts {

struct Port {
    const char* id;
    const char* label;
    const char* family; ///< larp | vodka | victory | other
    const char* host;   ///< "" or the launcher host profile that handles it
    const char* reason; ///< why it cannot join (ports without a host), for the details
    const char* message = "";       ///< one plain sentence for the player: why not, and what to install instead
    const char* instead_label = ""; ///< what to install instead ("LarpCity 1.3.1")
    const char* instead_url = "";   ///< its official release page; the launcher opens only these links
};

/// The official release page of a build SixM prepares ("" for anything else): the only links the launcher opens.
const char* release_page(const std::string& label);

/// Every recognised port, in match order.
const std::vector<Port>& ports();
/// The port with this id, or nullptr.
const Port* port(const std::string& id);

struct Detected {
    bool found = false;
    std::string id, label, family, host, version, version_source, reason, message, instead_label, instead_url;
    std::filesystem::path root; ///< the folder that matched (the picked folder, or its Larp\ subfolder)
    // Another port, prepared as host "vodka" (other_port): its program, and what stands before its version in the name SixM
    // prepares it under ("coroq-1.5.1").
    std::filesystem::path program;
    std::string version_prefix;
};

/// "Another port" of the Installations list: Coroq, Victory Bogdy, PegasusVI, Darner and every other port without a host profile
/// of its own, prepared as host "vodka" (SixM tools/hosts/host-profiles.json "forks").
inline constexpr const char* kOtherPort = "other-port";
/// Whether this catalogue id is one of those (or kOtherPort itself).
bool other_port(const std::string& id);
/// "coroq-1.5.1" as players read it after the port's name: "1.5.1".
std::string shown_port_version(const std::string& version);
/// A port the catalogue does not know, by a program that takes SixM's module like the known ones; nothing otherwise.
Detected identify_unknown(const std::filesystem::path& root);

/// The program of a VODKA folder: vodka-continued.exe (Vodka Continued) when it is there, else vodka.exe. The same rule as
/// SixM's Prepare-FreeroamHost.ps1 and tools/hosts/SixMHosts.psm1 (Get-VodkaProgram).
std::filesystem::path vodka_program(const std::filesystem::path& dir);

/// A VODKA RDNA folder (VGLALALA/vodka-rdna, the AMD fork prepared as host "vodka"): vodka.exe with play.ps1, or with a
/// README.md line that is exactly "# vodka-rdna". The one folder rule for the launcher (catalogue, Installations, folder
/// discovery) and SixM's Prepare and Join scripts, which use the same rule when the launcher does not name the fork.
bool vodka_rdna_folder(const std::filesystem::path& dir);

/// Identifies the port in `dir`. `read_build_ids`: also scan VODKA-family programs (up to 128 MB) for their
/// build ID; leave it off where the call repeats often.
Detected identify(const std::filesystem::path& dir, bool read_build_ids = true);

} // namespace sixm::launcher::hosts
