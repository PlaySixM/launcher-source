#include "core/keymap.hpp"

#include "msix/ui/input.hpp"

namespace msix::ui::detail {

DomKey dom_key_from_vk(std::uint32_t vk, std::uint32_t modifiers) {
    const bool shift = (modifiers & mod_shift) != 0;
    if (vk >= 'A' && vk <= 'Z') {
        const char c = static_cast<char>(shift ? vk : vk - 'A' + 'a');
        return {std::string(1, c), std::string("Key") + static_cast<char>(vk)};
    }
    if (vk >= '0' && vk <= '9') {
        static const char* shifted = ")!@#$%^&*(";
        return {shift ? std::string(1, shifted[vk - '0']) : std::string(1, static_cast<char>(vk)),
                std::string("Digit") + static_cast<char>(vk)};
    }
    if (vk >= 0x70 && vk <= 0x87) { // F1..F24
        const std::string f = "F" + std::to_string(vk - 0x70 + 1);
        return {f, f};
    }
    if (vk >= 0x60 && vk <= 0x69) { // numpad digits
        const char c = static_cast<char>('0' + (vk - 0x60));
        return {std::string(1, c), std::string("Numpad") + c};
    }
    switch (vk) {
    case 0x08: return {"Backspace", "Backspace"};
    case 0x09: return {"Tab", "Tab"};
    case 0x0D: return {"Enter", "Enter"};
    case 0x10: return {"Shift", "ShiftLeft"};
    case 0x11: return {"Control", "ControlLeft"};
    case 0x12: return {"Alt", "AltLeft"};
    case 0x13: return {"Pause", "Pause"};
    case 0x14: return {"CapsLock", "CapsLock"};
    case 0x1B: return {"Escape", "Escape"};
    case 0x20: return {" ", "Space"};
    case 0x21: return {"PageUp", "PageUp"};
    case 0x22: return {"PageDown", "PageDown"};
    case 0x23: return {"End", "End"};
    case 0x24: return {"Home", "Home"};
    case 0x25: return {"ArrowLeft", "ArrowLeft"};
    case 0x26: return {"ArrowUp", "ArrowUp"};
    case 0x27: return {"ArrowRight", "ArrowRight"};
    case 0x28: return {"ArrowDown", "ArrowDown"};
    case 0x2D: return {"Insert", "Insert"};
    case 0x2E: return {"Delete", "Delete"};
    case 0x5B: return {"Meta", "MetaLeft"};
    case 0x5C: return {"Meta", "MetaRight"};
    case 0x6A: return {"*", "NumpadMultiply"};
    case 0x6B: return {"+", "NumpadAdd"};
    case 0x6D: return {"-", "NumpadSubtract"};
    case 0x6E: return {".", "NumpadDecimal"};
    case 0x6F: return {"/", "NumpadDivide"};
    case 0xA0: return {"Shift", "ShiftLeft"};
    case 0xA1: return {"Shift", "ShiftRight"};
    case 0xA2: return {"Control", "ControlLeft"};
    case 0xA3: return {"Control", "ControlRight"};
    case 0xA4: return {"Alt", "AltLeft"};
    case 0xA5: return {"Alt", "AltRight"};
    case 0xBA: return {shift ? ":" : ";", "Semicolon"};
    case 0xBB: return {shift ? "+" : "=", "Equal"};
    case 0xBC: return {shift ? "<" : ",", "Comma"};
    case 0xBD: return {shift ? "_" : "-", "Minus"};
    case 0xBE: return {shift ? ">" : ".", "Period"};
    case 0xBF: return {shift ? "?" : "/", "Slash"};
    case 0xC0: return {shift ? "~" : "`", "Backquote"};
    case 0xDB: return {shift ? "{" : "[", "BracketLeft"};
    case 0xDC: return {shift ? "|" : "\\", "Backslash"};
    case 0xDD: return {shift ? "}" : "]", "BracketRight"};
    case 0xDE: return {shift ? "\"" : "'", "Quote"};
    default: return {"Unidentified", ""};
    }
}

} // namespace msix::ui::detail
