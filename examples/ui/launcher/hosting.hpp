#pragma once
#include "msix/ui/json.hpp"
#include <filesystem>

namespace sixm_launcher {
msix::ui::json::Value hosting_request(const std::filesystem::path& kit, const std::filesystem::path& profile,
                                     const msix::ui::json::Value& request);
}
