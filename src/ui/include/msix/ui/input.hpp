// MSix UI — engine-independent input events.
//
// The host application owns the OS input and forwards it to msix_ui: mouse events to
// the view under the cursor (Host::hit_test), keyboard events to the focused view.
// This is the same model a game runtime integration uses, so the standalone host and a
// future in-game host drive views identically. Coordinates are physical pixels relative
// to the view's top-left corner.
#pragma once

#include "msix/ui/export.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace msix::ui {

enum class MouseEventKind : std::uint8_t { move, down, up, wheel, hwheel, leave };
enum class MouseButton : std::uint8_t { none, left, right, middle, x1, x2 };

/// Modifier and button-state flags (bitwise OR).
enum Modifier : std::uint32_t {
    mod_none = 0,
    mod_shift = 1u << 0,
    mod_ctrl = 1u << 1,
    mod_alt = 1u << 2,
    mod_meta = 1u << 3,
    mod_left_button = 1u << 4,
    mod_right_button = 1u << 5,
    mod_middle_button = 1u << 6,
};

struct MouseEvent {
    MouseEventKind kind = MouseEventKind::move;
    MouseButton button = MouseButton::none; ///< For down/up.
    int x = 0;
    int y = 0;
    int wheel_delta = 0;          ///< For wheel/hwheel, in WHEEL_DELTA units (120 per notch).
    std::uint32_t modifiers = 0;  ///< Modifier flags, including buttons held during a move.
};

enum class KeyEventKind : std::uint8_t {
    down,  ///< Key pressed (WM_KEYDOWN / WM_SYSKEYDOWN).
    up,    ///< Key released.
    text,  ///< Committed text (WM_CHAR, IME result); `text` holds UTF-8.
};
/// Mouse cursor a page asks for, as a stable value that can cross a process boundary
/// (HostEvents::on_cursor_shape). Values are part of the ABI: never renumbered, only appended.
/// Cursors without a match (custom images, panning, zoom) are reported as `pointer`.
enum class CursorShape : std::uint32_t {
    pointer = 0,
    crosshair = 1,
    hand = 2,
    ibeam = 3,
    wait = 4,
    help = 5,
    resize_ew = 6,
    resize_ns = 7,
    resize_nesw = 8,
    resize_nwse = 9,
    move = 10,
    not_allowed = 11,
    progress = 12,
    none = 13, ///< Hidden cursor.
};

/// Maps a Win32 system cursor id (IDC_* value, e.g. 32512 for IDC_ARROW) to a CursorShape.
MSIX_UI_API CursorShape cursor_shape_from_system_id(std::uint32_t id) noexcept;


struct KeyEvent {
    KeyEventKind kind = KeyEventKind::down;
    std::uint32_t virtual_key = 0;  ///< Windows virtual-key code (down/up).
    std::uint32_t scan_code = 0;
    std::uint32_t modifiers = 0;
    bool repeat = false;
    std::string text;               ///< For kind == text.
};

/// Translates a Win32 keyboard message (WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN,
/// WM_SYSKEYUP, WM_CHAR) into a KeyEvent; nullopt for other messages, for the
/// high surrogate half of a character (held until the low half arrives) and for
/// control characters below U+0020 other than Tab and Enter.
MSIX_UI_API std::optional<KeyEvent> key_event_from_win32(std::uint32_t message, std::uintptr_t wparam,
                                                         std::intptr_t lparam);

/// Current modifier flags from the keyboard state (GetKeyState).
MSIX_UI_API std::uint32_t current_modifiers() noexcept;

} // namespace msix::ui
