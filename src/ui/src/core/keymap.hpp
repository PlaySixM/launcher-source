// Windows virtual-key codes to DOM KeyboardEvent.key / .code values, for engines that
// take synthesized keyboard events (DevTools protocol in WebView2; CEF takes VK codes).
#pragma once

#include <cstdint>
#include <string>

namespace msix::ui::detail {

struct DomKey {
    std::string key;  ///< e.g. "a", "A", "Enter", "ArrowLeft"; "Unidentified" if unknown
    std::string code; ///< e.g. "KeyA", "Enter", "ArrowLeft"; "" if unknown
};

DomKey dom_key_from_vk(std::uint32_t vk, std::uint32_t modifiers);

} // namespace msix::ui::detail
