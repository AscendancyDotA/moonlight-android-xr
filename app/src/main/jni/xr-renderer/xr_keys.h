// The in world keyboard's own rules: which state a press leaves it in, which
// modifiers are lit or locked, what goes to the host with them, and which keys
// repeat while held. Plain arithmetic over the codes Java's layout hands down,
// no context, so the host tests reach all of it.

#ifndef XR_KEYS_H
#define XR_KEYS_H

#include <stdint.h>

#include "xr_shared.h"

// What one press does
typedef struct {
    // The state after it, layout * 2 + numpad
    int sheet;
    // The modifiers lit after it, KB_MOD_ bits, and those of them locked on
    int mods;
    int locks;
    // What to type, or -1 for nothing, and the modifiers held while it goes
    int code;
    int codeMods;
    // 1 if it put the keyboard away
    int hide;
} KbPress;

// A press on a key with this code, in this state, with these modifiers lit and
// locked. doubleTap says the same modifier key was tapped a moment ago.
//
// A modifier key lights its bit for the next key only. Tapped again quickly
// while lit it locks on, and a tap on a locked one, or a slow second tap,
// puts it out. Any key that types goes with whatever is lit and puts out all
// but the locked ones. The numpad and layout keys change the state and leave
// the modifiers alone; hiding the keyboard lets go of everything.
KbPress kbPress(int sheet, int mods, int locks, int code, int doubleTap);

// The modifier a key code lights, a KB_MOD_ bit, or 0
int kbModifierBit(int code);

// 1 for the keys that repeat while held: Backspace, Delete, the arrows and
// the page keys
int kbRepeats(int code);

// Whether a held key is due to go again at now, all in nanoseconds. *next is
// when it is due, set from the press with kbRepeatStart, and is moved on by
// one interval each time this says yes, or to an interval from now when the
// frames have fallen behind, so a stall never fires a burst.
void kbRepeatStart(int64_t pressedNs, int64_t* next);
int kbRepeatDue(int64_t now, int64_t* next);

// The layout and numpad halves of a state, and the state they make
int kbStateLayout(int sheet);
int kbStateHasNumpad(int sheet);
int kbStateOf(int layout, int numpad);

// The panel's width and height for a whole sheet fullWidth wide showing only
// the left cropPx of its KB_TEX_W pixels, the height the whole sheet's. A crop
// out of range shows the whole sheet.
void kbPanelSize(float fullWidth, int cropPx, float* width, float* height);

#endif
