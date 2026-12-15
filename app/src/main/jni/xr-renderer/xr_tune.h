// The Diorama tab's values (TUNE_ in xr_shared.h): each a lane of whole units
// with a default, a step and an off, the page and row it sits on, the A/B
// flip and how a value is packed for Java. Pure, so the host tests reach it.
#ifndef XR_TUNE_H
#define XR_TUNE_H

#include "xr_shared.h"

int tuneMin(int id);
int tuneMax(int id);
int tuneDefault(int id);
int tuneStep(int id);
// The units that switch the value off (or, for a value with no off, back to
// round 6's way), which the A/B button flips to
int tuneOff(int id);
int tuneClamp(int id, int units);
// How many steps of tuneStep the lane has, for the track
int tuneSteps(int id);
// A place along the track, 0..1, and back, snapped to whole steps
float tunePlace(int id, int units);
int tuneUnitsAt(int id, float t);

// The rows of a page, and which value a row of it is, -1 past them
int tunePageRows(int page);
int tuneIdAt(int page, int row);
// The page a value is on, -1 for none
int tunePageOf(int id);

// What the A/B button does to a value: off when it is on, back to where it
// was (saved, or its default when nothing was saved or that was off too)
// when it is off. *saved takes the value it left.
int tuneFlip(int id, int units, int* saved);

// The value as IN_SETTING_VALUE carries it, and back; 0 on a bad pack
float tunePack(int id, int units);
int tuneUnpack(float packed, int* id, int* units);

// Round 9: whether a value does anything with the others as they stand
// (tune, every value's units) in the view in force (dioramaOn): a diorama
// value in the screen view, the hole fill in the diorama, Fixed scale's two
// in another range mode and so on are greyed on the tab, and its help says
// which value they wait on
int tuneLive(int id, const int* tune, int dioramaOn);

// The value a greyed one waits on, -1 for none (or when live)
int tuneLiveNeeds(int id, const int* tune, int dioramaOn);

// Short names, for the log
const char* tuneName(int id);

#endif
