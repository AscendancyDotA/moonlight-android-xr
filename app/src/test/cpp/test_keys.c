// The in world keyboard's states, its lit and locked modifiers, key repeat
// and the panel's size
#include "check.h"
#include "xr_keys.h"

// The codes a press on each kind of key carries, US virtual keys
#define KEY_C (KB_CODE_VK + 0x43)
#define KEY_D (KB_CODE_VK + 0x44)
#define KEY_Q (KB_CODE_VK + 0x51)
#define KEY_TAB (KB_CODE_VK + 0x09)
#define KEY_F4 (KB_CODE_VK + 0x73)
#define KEY_ESC (KB_CODE_VK + 0x1B)
#define KEY_BACK (KB_CODE_VK + 0x08)
#define KEY_LEFT (KB_CODE_VK + 0x25)
#define KEY_NUM7 (KB_CODE_VK + 0x67)

#define DE KB_LAYOUT_DE
#define US KB_LAYOUT_US

static void testStates(void) {
    CHECK(KB_STATE_COUNT == KB_LAYOUT_COUNT * 2);
    CHECK(kbStateOf(DE, 0) == 0);
    CHECK(kbStateOf(DE, 1) == 1);
    CHECK(kbStateOf(US, 0) == 2);
    CHECK(kbStateOf(US, 1) == 3);
    // A layout the build does not know falls back to German
    CHECK(kbStateOf(7, 1) == kbStateOf(DE, 1));
    for (int s = 0; s < KB_STATE_COUNT; s++) {
        CHECK(kbStateOf(kbStateLayout(s), kbStateHasNumpad(s)) == s);
    }

    // The numpad key flips the numpad and keeps the layout
    KbPress p = kbPress(kbStateOf(DE, 0), 0, 0, KB_CODE_NUMPAD, 0);
    CHECK(p.sheet == kbStateOf(DE, 1));
    CHECK(p.code == -1);
    p = kbPress(p.sheet, 0, 0, KB_CODE_NUMPAD, 0);
    CHECK(p.sheet == kbStateOf(DE, 0));

    // The layout key goes round the layouts and keeps the numpad
    p = kbPress(kbStateOf(DE, 1), 0, 0, KB_CODE_LAYOUT, 0);
    CHECK(p.sheet == kbStateOf(US, 1));
    p = kbPress(p.sheet, 0, 0, KB_CODE_LAYOUT, 0);
    CHECK(p.sheet == kbStateOf(DE, 1));

    // Neither types or touches the modifiers
    p = kbPress(kbStateOf(US, 0), KB_MOD_CTRL | KB_MOD_SHIFT, KB_MOD_SHIFT, KB_CODE_NUMPAD, 0);
    CHECK(p.code == -1);
    CHECK(p.mods == (KB_MOD_CTRL | KB_MOD_SHIFT));
    CHECK(p.locks == KB_MOD_SHIFT);
    CHECK(!p.hide);

    // A key that types keeps the state
    p = kbPress(kbStateOf(US, 1), 0, 0, KEY_NUM7, 0);
    CHECK(p.code == KEY_NUM7);
    CHECK(p.sheet == kbStateOf(US, 1));
}

static void testOneShot(void) {
    int s = kbStateOf(DE, 0);
    // Ctrl+C: lit, c goes with it and it goes out
    KbPress p = kbPress(s, 0, 0, KB_CODE_CTRL, 0);
    CHECK(p.mods == KB_MOD_CTRL);
    CHECK(p.code == -1);
    p = kbPress(p.sheet, p.mods, p.locks, KEY_C, 0);
    CHECK(p.code == KEY_C);
    CHECK(p.codeMods == KB_MOD_CTRL);
    CHECK(p.mods == 0);

    // Shift for a capital, one shot
    p = kbPress(s, 0, 0, KB_CODE_SHIFT, 0);
    CHECK(p.mods == KB_MOD_SHIFT);
    p = kbPress(p.sheet, p.mods, p.locks, KEY_Q, 0);
    CHECK(p.codeMods == KB_MOD_SHIFT);
    CHECK(p.mods == 0);

    // AltGr for the @ on the Q key of a German keyboard
    p = kbPress(s, 0, 0, KB_CODE_ALTGR, 0);
    CHECK(p.mods == KB_MOD_ALTGR);
    p = kbPress(p.sheet, p.mods, p.locks, KEY_Q, 0);
    CHECK(p.code == KEY_Q);
    CHECK(p.codeMods == KB_MOD_ALTGR);
    CHECK(p.mods == 0);

    // Ctrl and Alt together, then F4
    p = kbPress(s, 0, 0, KB_CODE_CTRL, 0);
    p = kbPress(p.sheet, p.mods, p.locks, KB_CODE_ALT, 0);
    CHECK(p.mods == (KB_MOD_CTRL | KB_MOD_ALT));
    p = kbPress(p.sheet, p.mods, p.locks, KEY_F4, 0);
    CHECK(p.code == KEY_F4);
    CHECK(p.codeMods == (KB_MOD_CTRL | KB_MOD_ALT));
    CHECK(p.mods == 0);

    // Win+D
    p = kbPress(s, 0, 0, KB_CODE_WIN, 0);
    p = kbPress(p.sheet, p.mods, p.locks, KEY_D, 0);
    CHECK(p.codeMods == KB_MOD_WIN);

    // A slow second tap puts it out with nothing sent
    p = kbPress(s, KB_MOD_WIN, 0, KB_CODE_WIN, 0);
    CHECK(p.mods == 0);
    CHECK(p.locks == 0);
    CHECK(p.code == -1);

    // A key with nothing lit goes with nothing
    p = kbPress(s, 0, 0, KEY_ESC, 0);
    CHECK(p.code == KEY_ESC);
    CHECK(p.codeMods == 0);

    // A blank does nothing at all
    p = kbPress(s, KB_MOD_ALT, 0, 0, 0);
    CHECK(p.code == -1);
    CHECK(p.mods == KB_MOD_ALT);
    CHECK(p.sheet == s);
}

static void testLocks(void) {
    int s = kbStateOf(DE, 0);
    // A double tap on Shift locks it: it goes with every key until tapped
    // again
    KbPress p = kbPress(s, 0, 0, KB_CODE_SHIFT, 0);
    p = kbPress(p.sheet, p.mods, p.locks, KB_CODE_SHIFT, 1);
    CHECK(p.mods == KB_MOD_SHIFT);
    CHECK(p.locks == KB_MOD_SHIFT);
    p = kbPress(p.sheet, p.mods, p.locks, KEY_Q, 0);
    CHECK(p.codeMods == KB_MOD_SHIFT);
    CHECK(p.mods == KB_MOD_SHIFT);
    p = kbPress(p.sheet, p.mods, p.locks, KEY_C, 0);
    CHECK(p.codeMods == KB_MOD_SHIFT);
    CHECK(p.mods == KB_MOD_SHIFT);

    // A one shot Ctrl on top goes with the next key alone, the lock stays
    p = kbPress(p.sheet, p.mods, p.locks, KB_CODE_CTRL, 0);
    CHECK(p.mods == (KB_MOD_SHIFT | KB_MOD_CTRL));
    p = kbPress(p.sheet, p.mods, p.locks, KEY_TAB, 0);
    CHECK(p.codeMods == (KB_MOD_SHIFT | KB_MOD_CTRL));
    CHECK(p.mods == KB_MOD_SHIFT);
    CHECK(p.locks == KB_MOD_SHIFT);

    // Tapped once more, even quickly, the lock goes out
    p = kbPress(p.sheet, p.mods, p.locks, KB_CODE_SHIFT, 1);
    CHECK(p.mods == 0);
    CHECK(p.locks == 0);

    // A lock is only ever one of the lit ones
    p = kbPress(s, 0, KB_MOD_ALT, KEY_C, 0);
    CHECK(p.codeMods == 0);
    CHECK(p.locks == 0);

    // Hiding the keyboard lets go of everything, locks too
    p = kbPress(s, KB_MOD_CTRL | KB_MOD_WIN, KB_MOD_WIN, KB_CODE_HIDE, 0);
    CHECK(p.hide);
    CHECK(p.mods == 0);
    CHECK(p.locks == 0);
    CHECK(p.code == -1);
}

static void testModifierBits(void) {
    CHECK(kbModifierBit(KB_CODE_SHIFT) == KB_MOD_SHIFT);
    CHECK(kbModifierBit(KB_CODE_CTRL) == KB_MOD_CTRL);
    CHECK(kbModifierBit(KB_CODE_ALT) == KB_MOD_ALT);
    CHECK(kbModifierBit(KB_CODE_WIN) == KB_MOD_WIN);
    CHECK(kbModifierBit(KB_CODE_ALTGR) == KB_MOD_ALTGR);
    CHECK(kbModifierBit(KB_CODE_NUMPAD) == 0);
    CHECK(kbModifierBit(KEY_C) == 0);
}

static void testRepeat(void) {
    CHECK(kbRepeats(KEY_BACK));
    CHECK(kbRepeats(KEY_LEFT));
    CHECK(kbRepeats(KB_CODE_VK + 0x2E));
    CHECK(!kbRepeats(KEY_C));
    CHECK(!kbRepeats(KEY_TAB));
    CHECK(!kbRepeats(KB_CODE_SHIFT));
    CHECK(!kbRepeats(KB_CODE_HIDE));

    const int64_t ms = 1000000;
    int64_t next;
    kbRepeatStart(1000 * ms, &next);
    // Nothing before the delay
    CHECK(!kbRepeatDue(1000 * ms + (KB_REPEAT_DELAY_MS - 1) * ms, &next));
    // Then one at the delay and one an interval later
    int64_t t = 1000 * ms + KB_REPEAT_DELAY_MS * ms;
    CHECK(kbRepeatDue(t, &next));
    CHECK(!kbRepeatDue(t + (KB_REPEAT_EVERY_MS - 1) * ms, &next));
    CHECK(kbRepeatDue(t + KB_REPEAT_EVERY_MS * ms, &next));
    // A stall of a second fires once, not a burst
    t += 1000 * ms;
    CHECK(kbRepeatDue(t, &next));
    CHECK(!kbRepeatDue(t + ms, &next));
    CHECK(next == t + KB_REPEAT_EVERY_MS * ms);
}

static void testPanelSize(void) {
    float w, h;
    // The whole sheet keeps its own shape
    kbPanelSize(2.0f, KB_TEX_W, &w, &h);
    CHECK_NEAR(w, 2.0f, 1e-6);
    CHECK_NEAR(h, 2.0f * KB_TEX_H / KB_TEX_W, 1e-6);
    // Cropped it is narrower and just as tall, so the keys stay the same size
    float fullH = h;
    kbPanelSize(2.0f, KB_TEX_W / 2, &w, &h);
    CHECK_NEAR(w, 1.0f, 1e-6);
    CHECK_NEAR(h, fullH, 1e-6);
    // Nothing sent, or nonsense, shows the whole sheet
    kbPanelSize(2.0f, 0, &w, &h);
    CHECK_NEAR(w, 2.0f, 1e-6);
    kbPanelSize(2.0f, KB_TEX_W * 3, &w, &h);
    CHECK_NEAR(w, 2.0f, 1e-6);
}

static void testCodes(void) {
    // The codes ride in floats, and the highest virtual key has to come back
    // exactly
    float top = (float)(KB_CODE_VK + 0xFF);
    CHECK((int)top == KB_CODE_VK + 0xFF);
    // And the bits are the host protocol's own
    CHECK(KB_MOD_SHIFT == 0x01);
    CHECK(KB_MOD_CTRL == 0x02);
    CHECK(KB_MOD_ALT == 0x04);
    CHECK(KB_MOD_WIN == 0x08);
    // The full keyboard's sheet is crisp enough to read and inside any GPU's
    // texture limit
    CHECK(KB_TEX_W <= 4096);
    CHECK(KB_TEX_W * KB_TEX_H * 4 <= 8 * 1024 * 1024);
}

int main(void) {
    testStates();
    testOneShot();
    testLocks();
    testModifierBits();
    testRepeat();
    testPanelSize();
    testCodes();
    return checksDone("xr_keys");
}
