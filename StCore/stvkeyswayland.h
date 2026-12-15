/**
 * StCore, window system independent C++ toolkit for writing OpenGL applications.
 * Copyright © 2024-2026 Kirill Gavrilov <kirill@sview.ru>
 *
 * This code is licensed under MIT license (see docs/license-mit.txt for details).
 */

#ifndef __stVKEYS_WAYLAND_H_
#define __stVKEYS_WAYLAND_H_

#include <StCore/StVirtualKeys.h>

#include <linux/input-event-codes.h>

#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-names.h>

/**
 * Map evdev keycode (the same numbering as wl_keyboard.key wire values) to sView virtual key.
 * Numpad keys are translated basing on NumLock state.
 */
static StVirtKey stWlKey2Vk(const uint32_t theCode,
                            const bool     theNumLock) {
    switch (theCode) {
        case KEY_ESC:        return ST_VK_ESCAPE;
        case KEY_1:          return ST_VK_1;
        case KEY_2:          return ST_VK_2;
        case KEY_3:          return ST_VK_3;
        case KEY_4:          return ST_VK_4;
        case KEY_5:          return ST_VK_5;
        case KEY_6:          return ST_VK_6;
        case KEY_7:          return ST_VK_7;
        case KEY_8:          return ST_VK_8;
        case KEY_9:          return ST_VK_9;
        case KEY_0:          return ST_VK_0;
        case KEY_GRAVE:      return ST_VK_TILDE;
        case KEY_MINUS:      return ST_VK_OEM_MINUS;
        case KEY_EQUAL:      return ST_VK_OEM_PLUS;
        case KEY_BACKSPACE:  return ST_VK_BACK;
        case KEY_TAB:        return ST_VK_TAB;
        case KEY_Q:          return ST_VK_Q;
        case KEY_W:          return ST_VK_W;
        case KEY_E:          return ST_VK_E;
        case KEY_R:          return ST_VK_R;
        case KEY_T:          return ST_VK_T;
        case KEY_Y:          return ST_VK_Y;
        case KEY_U:          return ST_VK_U;
        case KEY_I:          return ST_VK_I;
        case KEY_O:          return ST_VK_O;
        case KEY_P:          return ST_VK_P;
        case KEY_LEFTBRACE:  return ST_VK_BRACKETLEFT;
        case KEY_RIGHTBRACE: return ST_VK_BRACKETRIGHT;
        case KEY_ENTER:
        case KEY_KPENTER:    return ST_VK_RETURN;
        case KEY_LEFTCTRL:
        case KEY_RIGHTCTRL:  return ST_VK_CONTROL;
        case KEY_A:          return ST_VK_A;
        case KEY_S:          return ST_VK_S;
        case KEY_D:          return ST_VK_D;
        case KEY_F:          return ST_VK_F;
        case KEY_G:          return ST_VK_G;
        case KEY_H:          return ST_VK_H;
        case KEY_J:          return ST_VK_J;
        case KEY_K:          return ST_VK_K;
        case KEY_L:          return ST_VK_L;
        case KEY_SEMICOLON:  return ST_VK_SEMICOLON;
        case KEY_APOSTROPHE: return ST_VK_APOSTROPHE;
        case KEY_LEFTSHIFT:
        case KEY_RIGHTSHIFT: return ST_VK_SHIFT;
        case KEY_BACKSLASH:  return ST_VK_BACKSLASH;
        case KEY_Z:          return ST_VK_Z;
        case KEY_X:          return ST_VK_X;
        case KEY_C:          return ST_VK_C;
        case KEY_V:          return ST_VK_V;
        case KEY_B:          return ST_VK_B;
        case KEY_N:          return ST_VK_N;
        case KEY_M:          return ST_VK_M;
        case KEY_COMMA:      return ST_VK_COMMA;
        case KEY_DOT:        return ST_VK_PERIOD;
        case KEY_SLASH:      return ST_VK_SLASH;
        case KEY_KPASTERISK: return ST_VK_MULTIPLY;
        case KEY_LEFTALT:
        case KEY_RIGHTALT:   return ST_VK_MENU;
        case KEY_SPACE:      return ST_VK_SPACE;
        case KEY_CAPSLOCK:   return ST_VK_CAPITAL;
        case KEY_F1:         return ST_VK_F1;
        case KEY_F2:         return ST_VK_F2;
        case KEY_F3:         return ST_VK_F3;
        case KEY_F4:         return ST_VK_F4;
        case KEY_F5:         return ST_VK_F5;
        case KEY_F6:         return ST_VK_F6;
        case KEY_F7:         return ST_VK_F7;
        case KEY_F8:         return ST_VK_F8;
        case KEY_F9:         return ST_VK_F9;
        case KEY_F10:        return ST_VK_F10;
        case KEY_NUMLOCK:    return ST_VK_NUMLOCK;
        case KEY_SCROLLLOCK: return ST_VK_SCROLL;
        case KEY_KP7:        return theNumLock ? ST_VK_NUMPAD7 : ST_VK_HOME;
        case KEY_KP8:        return theNumLock ? ST_VK_NUMPAD8 : ST_VK_UP;
        case KEY_KP9:        return theNumLock ? ST_VK_NUMPAD9 : ST_VK_PRIOR;
        case KEY_KPMINUS:    return ST_VK_SUBTRACT;
        case KEY_KP4:        return theNumLock ? ST_VK_NUMPAD4 : ST_VK_LEFT;
        case KEY_KP5:        return theNumLock ? ST_VK_NUMPAD5 : ST_VK_CLEAR;
        case KEY_KP6:        return theNumLock ? ST_VK_NUMPAD6 : ST_VK_RIGHT;
        case KEY_KPPLUS:     return ST_VK_ADD;
        case KEY_KP1:        return theNumLock ? ST_VK_NUMPAD1 : ST_VK_END;
        case KEY_KP2:        return theNumLock ? ST_VK_NUMPAD2 : ST_VK_DOWN;
        case KEY_KP3:        return theNumLock ? ST_VK_NUMPAD3 : ST_VK_NEXT;
        case KEY_KP0:        return theNumLock ? ST_VK_NUMPAD0 : ST_VK_INSERT;
        case KEY_KPDOT:      return theNumLock ? ST_VK_DECIMAL : ST_VK_DELETE;
        case KEY_F11:        return ST_VK_F11;
        case KEY_F12:        return ST_VK_F12;
        case KEY_KPSLASH:    return ST_VK_DIVIDE;
        case KEY_HOME:       return ST_VK_HOME;
        case KEY_UP:         return ST_VK_UP;
        case KEY_PAGEUP:     return ST_VK_PRIOR;
        case KEY_LEFT:       return ST_VK_LEFT;
        case KEY_RIGHT:      return ST_VK_RIGHT;
        case KEY_END:        return ST_VK_END;
        case KEY_DOWN:       return ST_VK_DOWN;
        case KEY_PAGEDOWN:   return ST_VK_NEXT;
        case KEY_INSERT:     return ST_VK_INSERT;
        case KEY_DELETE:     return ST_VK_DELETE;
        case KEY_MUTE:       return ST_VK_VOLUME_MUTE;
        case KEY_VOLUMEDOWN: return ST_VK_VOLUME_DOWN;
        case KEY_VOLUMEUP:   return ST_VK_VOLUME_UP;
        case KEY_PAUSE:      return ST_VK_PAUSE;
        case KEY_LEFTMETA:   return ST_VK_LWIN;
        case KEY_RIGHTMETA:  return ST_VK_RWIN;
        case KEY_COMPOSE:    return ST_VK_APPS;
        case KEY_NEXTSONG:   return ST_VK_MEDIA_NEXT_TRACK;
        case KEY_PLAYPAUSE:  return ST_VK_MEDIA_PLAY_PAUSE;
        case KEY_PREVIOUSSONG: return ST_VK_MEDIA_PREV_TRACK;
        case KEY_STOPCD:     return ST_VK_MEDIA_STOP;
        default:             return ST_VK_NULL;
    }
}

/**
 * Map keysym (returned by xkbcommon basing on the keymap provided by compositor)
 * to sView virtual key, like stvkeysxarray.h does for X11.
 */
static StVirtKey stWlKeysym2Vk(const xkb_keysym_t theSym) {
    // Latin digits and letters (keysyms match ASCII codes)
    if (theSym >= XKB_KEY_0 && theSym <= XKB_KEY_9) {
        return StVirtKey(ST_VK_0 + (theSym - XKB_KEY_0));
    }
    if (theSym >= XKB_KEY_A && theSym <= XKB_KEY_Z) {
        return StVirtKey(ST_VK_A + (theSym - XKB_KEY_A));
    }
    if (theSym >= XKB_KEY_a && theSym <= XKB_KEY_z) {
        return StVirtKey(ST_VK_A + (theSym - XKB_KEY_a));
    }
    switch(theSym) {
        case XKB_KEY_space:        return ST_VK_SPACE;
        case XKB_KEY_grave:        return ST_VK_TILDE;
        case XKB_KEY_backslash:    return ST_VK_BACKSLASH;
        case XKB_KEY_bracketleft:  return ST_VK_BRACKETLEFT;
        case XKB_KEY_bracketright: return ST_VK_BRACKETRIGHT;
        case XKB_KEY_semicolon:    return ST_VK_SEMICOLON;
        case XKB_KEY_apostrophe:   return ST_VK_APOSTROPHE;
        case XKB_KEY_comma:        return ST_VK_COMMA;
        case XKB_KEY_minus:        return ST_VK_OEM_MINUS;
        case XKB_KEY_period:       return ST_VK_PERIOD;
        case XKB_KEY_slash:        return ST_VK_SLASH;
        case XKB_KEY_equal:        return ST_VK_OEM_PLUS;
        case XKB_KEY_BackSpace:    return ST_VK_BACK;
        case XKB_KEY_Tab:          return ST_VK_TAB;
        case XKB_KEY_Return:
        case XKB_KEY_KP_Enter:     return ST_VK_RETURN;
        case XKB_KEY_Escape:       return ST_VK_ESCAPE;
        case XKB_KEY_Pause:        return ST_VK_PAUSE;
        case XKB_KEY_Insert:       return ST_VK_INSERT;
        case XKB_KEY_Delete:       return ST_VK_DELETE;
        case XKB_KEY_Home:         return ST_VK_HOME;
        case XKB_KEY_End:          return ST_VK_END;
        case XKB_KEY_Prior:        return ST_VK_PRIOR;  // Page Up
        case XKB_KEY_Next:         return ST_VK_NEXT;   // Page Down
        case XKB_KEY_Left:         return ST_VK_LEFT;
        case XKB_KEY_Up:           return ST_VK_UP;
        case XKB_KEY_Right:        return ST_VK_RIGHT;
        case XKB_KEY_Down:         return ST_VK_DOWN;
        case XKB_KEY_Menu:         return ST_VK_MENU;
        case XKB_KEY_Num_Lock:     return ST_VK_NUMLOCK;
        case XKB_KEY_Scroll_Lock:  return ST_VK_SCROLL;
        case XKB_KEY_Caps_Lock:    return ST_VK_CAPITAL;
        case XKB_KEY_Shift_L:
        case XKB_KEY_Shift_R:      return ST_VK_SHIFT;
        case XKB_KEY_Control_L:
        case XKB_KEY_Control_R:    return ST_VK_CONTROL;
        case XKB_KEY_Alt_L:
        case XKB_KEY_Alt_R:
        case XKB_KEY_ISO_Level3_Shift: return ST_VK_MENU;
        case XKB_KEY_KP_0:         return ST_VK_NUMPAD0;
        case XKB_KEY_KP_1:         return ST_VK_NUMPAD1;
        case XKB_KEY_KP_2:         return ST_VK_NUMPAD2;
        case XKB_KEY_KP_3:         return ST_VK_NUMPAD3;
        case XKB_KEY_KP_4:         return ST_VK_NUMPAD4;
        case XKB_KEY_KP_5:         return ST_VK_NUMPAD5;
        case XKB_KEY_KP_6:         return ST_VK_NUMPAD6;
        case XKB_KEY_KP_7:         return ST_VK_NUMPAD7;
        case XKB_KEY_KP_8:         return ST_VK_NUMPAD8;
        case XKB_KEY_KP_9:         return ST_VK_NUMPAD9;
        case XKB_KEY_KP_Decimal:   return ST_VK_DECIMAL;
        case XKB_KEY_KP_Divide:    return ST_VK_DIVIDE;
        case XKB_KEY_KP_Multiply:  return ST_VK_MULTIPLY;
        case XKB_KEY_KP_Subtract:  return ST_VK_SUBTRACT;
        case XKB_KEY_KP_Add:       return ST_VK_ADD;
        case XKB_KEY_KP_Separator: return ST_VK_SEPARATOR;
        case XKB_KEY_KP_Home:      return ST_VK_HOME;
        case XKB_KEY_KP_Left:      return ST_VK_LEFT;
        case XKB_KEY_KP_Up:        return ST_VK_UP;
        case XKB_KEY_KP_Right:     return ST_VK_RIGHT;
        case XKB_KEY_KP_Down:      return ST_VK_DOWN;
        case XKB_KEY_KP_Prior:     return ST_VK_PRIOR;
        case XKB_KEY_KP_Next:      return ST_VK_NEXT;
        case XKB_KEY_KP_End:       return ST_VK_END;
        case XKB_KEY_KP_Begin:     return ST_VK_CLEAR;
        case XKB_KEY_KP_Insert:    return ST_VK_INSERT;
        case XKB_KEY_KP_Delete:    return ST_VK_DELETE;
        case XKB_KEY_F1:           return ST_VK_F1;
        case XKB_KEY_F2:           return ST_VK_F2;
        case XKB_KEY_F3:           return ST_VK_F3;
        case XKB_KEY_F4:           return ST_VK_F4;
        case XKB_KEY_F5:           return ST_VK_F5;
        case XKB_KEY_F6:           return ST_VK_F6;
        case XKB_KEY_F7:           return ST_VK_F7;
        case XKB_KEY_F8:           return ST_VK_F8;
        case XKB_KEY_F9:           return ST_VK_F9;
        case XKB_KEY_F10:          return ST_VK_F10;
        case XKB_KEY_F11:          return ST_VK_F11;
        case XKB_KEY_F12:          return ST_VK_F12;
        case XKB_KEY_F13:          return ST_VK_F13;
        case XKB_KEY_F14:          return ST_VK_F14;
        case XKB_KEY_F15:          return ST_VK_F15;
        case XKB_KEY_F16:          return ST_VK_F16;
        case XKB_KEY_F17:          return ST_VK_F17;
        case XKB_KEY_F18:          return ST_VK_F18;
        case XKB_KEY_F19:          return ST_VK_F19;
        case XKB_KEY_F20:          return ST_VK_F20;
        case XKB_KEY_F21:          return ST_VK_F21;
        case XKB_KEY_F22:          return ST_VK_F22;
        case XKB_KEY_F23:          return ST_VK_F23;
        case XKB_KEY_F24:          return ST_VK_F24;
        case XKB_KEY_XF86AudioLowerVolume: return ST_VK_VOLUME_DOWN;
        case XKB_KEY_XF86AudioMute:        return ST_VK_VOLUME_MUTE;
        case XKB_KEY_XF86AudioRaiseVolume: return ST_VK_VOLUME_UP;
        case XKB_KEY_XF86AudioPlay:        return ST_VK_MEDIA_PLAY_PAUSE;
        case XKB_KEY_XF86AudioStop:        return ST_VK_MEDIA_STOP;
        case XKB_KEY_XF86AudioPrev:        return ST_VK_MEDIA_PREV_TRACK;
        case XKB_KEY_XF86AudioNext:        return ST_VK_MEDIA_NEXT_TRACK;
        case XKB_KEY_XF86Back:             return ST_VK_BROWSER_BACK;
        case XKB_KEY_XF86Forward:          return ST_VK_BROWSER_FORWARD;
        case XKB_KEY_XF86HomePage:         return ST_VK_BROWSER_HOME;
        case XKB_KEY_XF86Mail:             return ST_VK_LAUNCH_MAIL;
        default: break;
    }
    return ST_VK_NULL;
}

/**
 * Map key press to sView virtual key using keysym of the first (base) keyboard layout.
 * Numpad keys are resolved through the active state instead,
 * as their level is shifted by the NumLock modifier rather than by the layout.
 * Compositors may provide a keymap without a Latin layout at all - physical key mapping is used as fallback.
 */
static StVirtKey stWlKeymapKey2Vk(xkb_keymap*   theKeymap,
                                  xkb_state*    theState,
                                  xkb_keycode_t theKey) {
    if (theKeymap != nullptr) {
        const xkb_keysym_t* aSyms = nullptr;
        if (xkb_keymap_key_get_syms_by_level(theKeymap, theKey, 0, 0, &aSyms) >= 1
         && aSyms != nullptr) {
            if (aSyms[0] >= XKB_KEY_KP_Space && aSyms[0] <= XKB_KEY_KP_Equal) {
                return (theState != nullptr)
                     ? stWlKeysym2Vk(xkb_state_key_get_one_sym(theState, theKey))
                     : stWlKeysym2Vk(aSyms[0]);
            }
            const StVirtKey aVk = stWlKeysym2Vk(aSyms[0]);
            if (aVk != ST_VK_NULL) {
                return aVk;
            }
        }
    }
    // physical (US) key mapping; numpad keys basing on NumLock state
    const bool toNumLock = theState != nullptr
                        && xkb_state_mod_name_is_active(theState, XKB_MOD_NAME_NUM, XKB_STATE_MODS_LOCKED) > 0;
    return stWlKey2Vk(theKey - 8, toNumLock);
}

/**
 * Approximate character produced by a key press using US keyboard layout.
 * Used as a fallback when xkbcommon is not available.
 */
static uint32_t stWlKey2Char(const uint32_t theCode,
                             const bool    theToShift) {
    switch(theCode) {
        case KEY_SPACE: return ' ';
        case KEY_TAB:   return '\t';
        case KEY_ENTER:
        case KEY_KPENTER: return '\n';
        case KEY_1: return theToShift ? '!' : '1';
        case KEY_2: return theToShift ? '@' : '2';
        case KEY_3: return theToShift ? '#' : '3';
        case KEY_4: return theToShift ? '$' : '4';
        case KEY_5: return theToShift ? '%' : '5';
        case KEY_6: return theToShift ? '^' : '6';
        case KEY_7: return theToShift ? '&' : '7';
        case KEY_8: return theToShift ? '*' : '8';
        case KEY_9: return theToShift ? '(' : '9';
        case KEY_0: return theToShift ? ')' : '0';
        case KEY_MINUS:     return theToShift ? '_' : '-';
        case KEY_EQUAL:     return theToShift ? '+' : '=';
        case KEY_Q: return theToShift ? 'Q' : 'q';
        case KEY_W: return theToShift ? 'W' : 'w';
        case KEY_E: return theToShift ? 'E' : 'e';
        case KEY_R: return theToShift ? 'R' : 'r';
        case KEY_T: return theToShift ? 'T' : 't';
        case KEY_Y: return theToShift ? 'Y' : 'y';
        case KEY_U: return theToShift ? 'U' : 'u';
        case KEY_I: return theToShift ? 'I' : 'i';
        case KEY_O: return theToShift ? 'O' : 'o';
        case KEY_P: return theToShift ? 'P' : 'p';
        case KEY_A: return theToShift ? 'A' : 'a';
        case KEY_S: return theToShift ? 'S' : 's';
        case KEY_D: return theToShift ? 'D' : 'd';
        case KEY_F: return theToShift ? 'F' : 'f';
        case KEY_G: return theToShift ? 'G' : 'g';
        case KEY_H: return theToShift ? 'H' : 'h';
        case KEY_J: return theToShift ? 'J' : 'j';
        case KEY_K: return theToShift ? 'K' : 'k';
        case KEY_L: return theToShift ? 'L' : 'l';
        case KEY_Z: return theToShift ? 'Z' : 'z';
        case KEY_X: return theToShift ? 'X' : 'x';
        case KEY_C: return theToShift ? 'C' : 'c';
        case KEY_V: return theToShift ? 'V' : 'v';
        case KEY_B: return theToShift ? 'B' : 'b';
        case KEY_N: return theToShift ? 'N' : 'n';
        case KEY_M: return theToShift ? 'M' : 'm';
        case KEY_COMMA:     return theToShift ? '<' : ',';
        case KEY_DOT:       return theToShift ? '>' : '.';
        case KEY_SLASH:     return theToShift ? '?' : '/';
        case KEY_SEMICOLON: return theToShift ? ':' : ';';
        case KEY_APOSTROPHE: return theToShift ? '"' : '\'';
        case KEY_LEFTBRACE:  return theToShift ? '{' : '[';
        case KEY_RIGHTBRACE: return theToShift ? '}' : ']';
        case KEY_BACKSLASH:  return theToShift ? '|' : '\\';
        case KEY_GRAVE:      return theToShift ? '~' : '`';
        case KEY_KP1: return '1';
        case KEY_KP2: return '2';
        case KEY_KP3: return '3';
        case KEY_KP4: return '4';
        case KEY_KP5: return '5';
        case KEY_KP6: return '6';
        case KEY_KP7: return '7';
        case KEY_KP8: return '8';
        case KEY_KP9: return '9';
        case KEY_KP0: return '0';
        case KEY_KPDOT:      return '.';
        case KEY_KPASTERISK: return '*';
        case KEY_KPPLUS:     return '+';
        case KEY_KPMINUS:    return '-';
        case KEY_KPSLASH:    return '/';
        default: return 0;
    }
}

#endif // __stVKEYS_WAYLAND_H_
