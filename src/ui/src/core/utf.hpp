// UTF-8 <-> UTF-16 conversion for the Windows and WebView2 APIs.
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace msix::ui::detail {

/// UTF-8 to UTF-16. Invalid input yields U+FFFD replacements.
std::wstring widen(std::string_view s);
/// UTF-16 to UTF-8. nullopt when `s` contains an unpaired surrogate (possible in
/// JavaScript strings); callers treat that as a malformed message.
std::optional<std::string> narrow_strict(std::wstring_view s);
/// UTF-16 to UTF-8 with U+FFFD replacement (for diagnostics and URLs).
std::string narrow(std::wstring_view s);

} // namespace msix::ui::detail
