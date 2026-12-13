// The keyboard's states, its held and locked modifiers, and key repeat. See
// xr_keys.h.
#include "xr_keys.h"

#define MS_NS 1000000LL

int kbModifierBit(int code) {
    switch (code) {
        case KB_CODE_SHIFT:
            return KB_MOD_SHIFT;
        case KB_CODE_CTRL:
            return KB_MOD_CTRL;
        case KB_CODE_ALT:
            return KB_MOD_ALT;
        case KB_CODE_WIN:
            return KB_MOD_WIN;
        case KB_CODE_ALTGR:
            return KB_MOD_ALTGR;
        default:
            return 0;
    }
}

int kbStateLayout(int sheet) {
    return sheet / 2;
}

int kbStateHasNumpad(int sheet) {
    return (sheet & KB_STATE_NUMPAD) != 0;
}

int kbStateOf(int layout, int numpad) {
    if (layout < 0 || layout >= KB_LAYOUT_COUNT) {
        layout = KB_LAYOUT_DE;
    }
    return layout * 2 + (numpad ? KB_STATE_NUMPAD : 0);
}

KbPress kbPress(int sheet, int mods, int locks, int code, int doubleTap) {
    KbPress p;
    p.sheet = sheet;
    p.mods = mods;
    p.locks = locks & mods;
    p.code = -1;
    p.codeMods = 0;
    p.hide = 0;

    int bit = kbModifierBit(code);
    if (bit != 0) {
        if (p.locks & bit) {
            p.locks &= ~bit;
            p.mods &= ~bit;
        }
        else if (p.mods & bit) {
            if (doubleTap) {
                p.locks |= bit;
            }
            else {
                p.mods &= ~bit;
            }
        }
        else {
            p.mods |= bit;
        }
    }
    else if (code == KB_CODE_NUMPAD) {
        p.sheet = sheet ^ KB_STATE_NUMPAD;
    }
    else if (code == KB_CODE_LAYOUT) {
        int layout = (kbStateLayout(sheet) + 1) % KB_LAYOUT_COUNT;
        p.sheet = kbStateOf(layout, kbStateHasNumpad(sheet));
    }
    else if (code == KB_CODE_HIDE) {
        p.hide = 1;
        p.mods = 0;
        p.locks = 0;
    }
    else if (code > 0) {
        p.code = code;
        p.codeMods = mods;
        p.mods = p.locks;
    }
    return p;
}

int kbRepeats(int code) {
    switch (code - KB_CODE_VK) {
        case 0x08: // Backspace
        case 0x2E: // Delete
        case 0x25: // the arrows
        case 0x26:
        case 0x27:
        case 0x28:
        case 0x21: // Page Up and Down
        case 0x22:
            return 1;
        default:
            return 0;
    }
}

void kbPanelSize(float fullWidth, int cropPx, float* width, float* height) {
    if (cropPx <= 0 || cropPx > KB_TEX_W) {
        cropPx = KB_TEX_W;
    }
    *width = fullWidth * (float)cropPx / (float)KB_TEX_W;
    *height = fullWidth * (float)KB_TEX_H / (float)KB_TEX_W;
}

void kbRepeatStart(int64_t pressedNs, int64_t* next) {
    *next = pressedNs + KB_REPEAT_DELAY_MS * MS_NS;
}

int kbRepeatDue(int64_t now, int64_t* next) {
    if (now < *next) {
        return 0;
    }
    *next += KB_REPEAT_EVERY_MS * MS_NS;
    if (*next <= now) {
        *next = now + KB_REPEAT_EVERY_MS * MS_NS;
    }
    return 1;
}
