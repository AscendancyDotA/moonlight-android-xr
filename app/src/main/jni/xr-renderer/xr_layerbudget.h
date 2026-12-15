// Round 9 test 2: which composition layers a frame keeps when it carries
// more than the runtime takes (16 on Quest and Pico). Each layer the frame
// pushes has a rank: 0 for one that is never dropped (the picture, the room,
// the panels themselves, the ray), else the order it goes in, the lowest
// first and, among layers of one rank, the one pushed last first (so the
// thumbs and rings go from the bottom row up). Kept apart from xr_layers.c
// so the order, and the count a full frame comes to, can be tested on the
// desktop.
#ifndef XR_LAYERBUDGET_H
#define XR_LAYERBUDGET_H

#define LAYER_RANK_KEEP 0
// A few seconds of words that stay true without being read
#define LAYER_RANK_TOAST 1
// The keyboard's and the panels' pins and handles: they still work undrawn
#define LAYER_RANK_KB_PIN 2
#define LAYER_RANK_PANEL_PIN 3
#define LAYER_RANK_PANEL_HANDLE 4
// The second hand's ray, cursor and key ring
#define LAYER_RANK_BEAM2 5
#define LAYER_RANK_DOT2 6
#define LAYER_RANK_KB_MARK2 7
#define LAYER_RANK_MODELS 8
#define LAYER_RANK_KB_HANDLE 9
// The hover ring on the settings panel: the cursor shows where the ray is
#define LAYER_RANK_HOVER_RING 10
#define LAYER_RANK_COG_BUTTON 11
#define LAYER_RANK_COG_CLOCK 12
#define LAYER_RANK_GLOW 13
#define LAYER_RANK_KB_MARK 14
// The stats, beside the picture
#define LAYER_RANK_STATS 15
// The settings panel's thumbs, then the rings on the cells in force
#define LAYER_RANK_THUMB 16
#define LAYER_RANK_RING 17
// The help sheet goes last of all: it is only up while the ray rests on a
// row, and it was the first to go in round 9's first test, which is why it
// was never seen
#define LAYER_RANK_HELP 18

// Drops layers until no more than max are kept, or nothing droppable is
// left. ranks holds one rank per layer in push order; keep gets 1 for a
// kept layer and 0 for a dropped one. Returns how many are kept.
int layerBudgetFit(const int* ranks, int count, int max, unsigned char* keep);

#endif
