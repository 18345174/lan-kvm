#pragma once

#include <cstdint>

namespace lan_kvm {

// macOS key codes are physical ANSI keyboard codes, while Windows uses
// virtual-key codes. Keep the conversion independent of either platform SDK
// so both adapters and the core tests use the same table.
constexpr uint16_t mac_keycode_to_windows_vk(uint16_t key) {
    switch (key) {
        case 0: return 'A'; case 1: return 'S'; case 2: return 'D'; case 3: return 'F';
        case 4: return 'H'; case 5: return 'G'; case 6: return 'Z'; case 7: return 'X';
        case 8: return 'C'; case 9: return 'V'; case 11: return 'B'; case 12: return 'Q';
        case 13: return 'W'; case 14: return 'E'; case 15: return 'R'; case 16: return 'Y';
        case 17: return 'T'; case 31: return 'O'; case 32: return 'U'; case 34: return 'I';
        case 35: return 'P'; case 37: return 'L'; case 38: return 'J'; case 40: return 'K';
        case 45: return 'N'; case 46: return 'M';

        // Number row.
        case 18: return '1'; case 19: return '2'; case 20: return '3'; case 21: return '4';
        case 23: return '5'; case 22: return '6'; case 26: return '7'; case 28: return '8';
        case 25: return '9'; case 29: return '0';

        // ANSI punctuation.
        case 24: return 0xBB; // VK_OEM_PLUS
        case 27: return 0xBD; // VK_OEM_MINUS
        case 30: return 0xDD; // VK_OEM_6 (])
        case 33: return 0xDB; // VK_OEM_4 ([)
        case 39: return 0xDE; // VK_OEM_7 (')
        case 41: return 0xBA; // VK_OEM_1 (;)
        case 42: return 0xDC; // VK_OEM_5 (\\)
        case 43: return 0xBC; // VK_OEM_COMMA
        case 44: return 0xBF; // VK_OEM_2 (/)
        case 47: return 0xBE; // VK_OEM_PERIOD
        case 50: return 0xC0; // VK_OEM_3 (`)

        // Main modifiers and editing keys. Both Command keys become Ctrl on
        // Windows so Command+C/V/X/A behave as Ctrl+C/V/X/A.
        case 54: case 55: return 0x11; // VK_CONTROL
        case 56: case 60: return 0x10; // VK_SHIFT
        case 58: case 61: return 0x12; // VK_MENU
        case 59: case 62: return 0x11; // VK_CONTROL
        case 36: return 0x0D; // VK_RETURN
        case 48: return 0x09; // VK_TAB
        case 49: return 0x20; // VK_SPACE
        case 51: return 0x08; // VK_BACK
        case 53: return 0x1B; // VK_ESCAPE
        case 57: return 0x14; // VK_CAPITAL
        case 114: return 0x2D; // VK_INSERT
        case 117: return 0x2E; // VK_DELETE
        case 115: return 0x24; // VK_HOME
        case 119: return 0x23; // VK_END
        case 116: return 0x21; // VK_PRIOR
        case 121: return 0x22; // VK_NEXT
        case 123: return 0x25; // VK_LEFT
        case 124: return 0x27; // VK_RIGHT
        case 125: return 0x28; // VK_DOWN
        case 126: return 0x26; // VK_UP

        // Function keys.
        case 122: return 0x70; case 120: return 0x71; case 99: return 0x72;
        case 118: return 0x73; case 96: return 0x74; case 97: return 0x75;
        case 98: return 0x76; case 100: return 0x77; case 101: return 0x78;
        case 109: return 0x79; case 103: return 0x7A; case 111: return 0x7B;
        case 105: return 0x7C; case 107: return 0x7D; case 113: return 0x7E;
        case 106: return 0x7F; case 64: return 0x80;

        // Numeric keypad.
        case 65: return 0x6E; case 67: return 0x6A; case 69: return 0x6B;
        case 71: return 0x0C; case 75: return 0x6F; case 76: return 0x0D;
        case 78: return 0x6D; case 81: return 0xBB;
        case 82: return 0x60; case 83: return 0x61; case 84: return 0x62;
        case 85: return 0x63; case 86: return 0x64; case 87: return 0x65;
        case 88: return 0x66; case 89: return 0x67; case 91: return 0x68;
        case 92: return 0x69;
        default: return 0;
    }
}

constexpr uint16_t windows_vk_to_mac_keycode(uint16_t vk, bool windows_shortcut_modifiers = false) {
    if (vk >= 'A' && vk <= 'Z') {
        constexpr uint16_t letters[] = {
            0, 11, 8, 2, 14, 3, 5, 4, 34, 38, 40, 37, 46,
            45, 31, 35, 12, 15, 1, 17, 32, 9, 13, 16, 6, 7
        };
        return letters[vk - 'A'];
    }
    if (vk >= '0' && vk <= '9') {
        constexpr uint16_t digits[] = {29, 18, 19, 20, 21, 23, 22, 26, 28, 25};
        return digits[vk - '0'];
    }
    switch (vk) {
        case 0x0D: return 36; // VK_RETURN
        case 0x09: return 48; // VK_TAB
        case 0x20: return 49; // VK_SPACE
        case 0x08: return 51; // VK_BACK
        case 0x1B: return 53; // VK_ESCAPE
        case 0x10: case 0xA0: return 56; // VK_SHIFT/VK_LSHIFT
        case 0xA1: return 60; // VK_RSHIFT
        case 0x11: case 0xA2: case 0xA3:
            return windows_shortcut_modifiers ? 55 : 59; // Ctrl or Command
        case 0x12: case 0xA4: return 58; // VK_MENU/VK_LMENU
        case 0xA5: return 61; // VK_RMENU
        case 0x14: return 57; // VK_CAPITAL
        case 0x5B: return 55; // VK_LWIN -> Command
        case 0x5C: return 54; // VK_RWIN -> Command
        case 0x2D: return 114; // VK_INSERT
        case 0x2E: return 117; // VK_DELETE
        case 0x24: return 115; // VK_HOME
        case 0x23: return 119; // VK_END
        case 0x21: return 116; // VK_PRIOR
        case 0x22: return 121; // VK_NEXT
        case 0x25: return 123; // VK_LEFT
        case 0x27: return 124; // VK_RIGHT
        case 0x28: return 125; // VK_DOWN
        case 0x26: return 126; // VK_UP
        case 0x70: return 122; case 0x71: return 120; case 0x72: return 99;
        case 0x73: return 118; case 0x74: return 96; case 0x75: return 97;
        case 0x76: return 98; case 0x77: return 100; case 0x78: return 101;
        case 0x79: return 109; case 0x7A: return 103; case 0x7B: return 111;
        case 0x7C: return 105; case 0x7D: return 107; case 0x7E: return 113;
        case 0x7F: return 106; case 0x80: return 64;
        case 0xBB: return 24; case 0xBD: return 27; case 0xDD: return 30;
        case 0xDB: return 33; case 0xDE: return 39; case 0xBA: return 41;
        case 0xDC: return 42; case 0xBC: return 43; case 0xBF: return 44;
        case 0xBE: return 47; case 0xC0: return 50;
        default: return 0;
    }
}

} // namespace lan_kvm
