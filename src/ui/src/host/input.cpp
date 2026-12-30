// Win32 keyboard message translation (input.hpp).
#include "msix/ui/input.hpp"

#include <windows.h>

namespace msix::ui {

std::uint32_t current_modifiers() noexcept {
    std::uint32_t m = 0;
    if (GetKeyState(VK_SHIFT) & 0x8000) m |= mod_shift;
    if (GetKeyState(VK_CONTROL) & 0x8000) m |= mod_ctrl;
    if (GetKeyState(VK_MENU) & 0x8000) m |= mod_alt;
    if ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) m |= mod_meta;
    if (GetKeyState(VK_LBUTTON) & 0x8000) m |= mod_left_button;
    if (GetKeyState(VK_RBUTTON) & 0x8000) m |= mod_right_button;
    if (GetKeyState(VK_MBUTTON) & 0x8000) m |= mod_middle_button;
    return m;
}

std::optional<KeyEvent> key_event_from_win32(std::uint32_t message, std::uintptr_t wparam, std::intptr_t lparam) {
    thread_local wchar_t pending_high_surrogate = 0;
    KeyEvent e;
    e.modifiers = current_modifiers();
    switch (message) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        e.kind = KeyEventKind::down;
        e.virtual_key = static_cast<std::uint32_t>(wparam);
        e.scan_code = static_cast<std::uint32_t>((lparam >> 16) & 0xFF);
        e.repeat = (lparam & (1 << 30)) != 0;
        return e;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        e.kind = KeyEventKind::up;
        e.virtual_key = static_cast<std::uint32_t>(wparam);
        e.scan_code = static_cast<std::uint32_t>((lparam >> 16) & 0xFF);
        return e;
    case WM_CHAR: {
        const auto ch = static_cast<wchar_t>(wparam);
        if (ch >= 0xD800 && ch <= 0xDBFF) {
            pending_high_surrogate = ch;
            return std::nullopt;
        }
        wchar_t buf[2] = {ch, 0};
        int len = 1;
        if (ch >= 0xDC00 && ch <= 0xDFFF) {
            if (!pending_high_surrogate) return std::nullopt;
            buf[0] = pending_high_surrogate;
            buf[1] = ch;
            len = 2;
        }
        pending_high_surrogate = 0;
        if (len == 1 && ch < 0x20 && ch != L'\t' && ch != L'\r') return std::nullopt;
        char out[8];
        const int n = WideCharToMultiByte(CP_UTF8, 0, buf, len, out, sizeof out, nullptr, nullptr);
        if (n <= 0) return std::nullopt;
        e.kind = KeyEventKind::text;
        e.text.assign(out, static_cast<std::size_t>(n));
        return e;
    }
    default: return std::nullopt;
    }
}

} // namespace msix::ui

namespace msix::ui {

CursorShape cursor_shape_from_system_id(std::uint32_t id) noexcept {
    switch (id) {
    case 32513: return CursorShape::ibeam;       // IDC_IBEAM
    case 32514: return CursorShape::wait;        // IDC_WAIT
    case 32515: return CursorShape::crosshair;   // IDC_CROSS
    case 32642: return CursorShape::resize_nwse; // IDC_SIZENWSE
    case 32643: return CursorShape::resize_nesw; // IDC_SIZENESW
    case 32644: return CursorShape::resize_ew;   // IDC_SIZEWE
    case 32645: return CursorShape::resize_ns;   // IDC_SIZENS
    case 32646: return CursorShape::move;        // IDC_SIZEALL
    case 32648: return CursorShape::not_allowed; // IDC_NO
    case 32649: return CursorShape::hand;        // IDC_HAND
    case 32650: return CursorShape::progress;    // IDC_APPSTARTING
    case 32651: return CursorShape::help;        // IDC_HELP
    default: return CursorShape::pointer;        // IDC_ARROW and anything else
    }
}

} // namespace msix::ui
