// Round 9 test 2: the order layers go in when a frame is over the runtime's
// limit, and the frames the hover help has to survive: the settings panel,
// the keyboard and the stats all up, both hands' rays, the controller models
// and a toast, on every tab at its fullest. The frames are built in
// nativeEndFrame's push order (xr_layers.c) with each layer's rank as
// layerRankOf gives it.
#include <string.h>

#include "check.h"
#include "xr_layerbudget.h"
#include "xr_shared.h"

#define MAX_LAYERS 16
#define THUMB_SLOTS (COG_DISPLAY_SLIDER_ROW + 1 > COG_SCREEN_ROW_COUNT \
                     ? COG_DISPLAY_SLIDER_ROW + 1 : COG_SCREEN_ROW_COUNT)

// The kinds of layer a frame carries, for the test's own bookkeeping
enum {
    K_ROOM, K_GLOW, K_VIDEO, K_DIORAMA, K_STATS, K_COG_BUTTON, K_COG_PANEL, K_COG_CLOCK,
    K_COG_MARKS, K_RING, K_HOVER_RING, K_READOUT, K_THUMB, K_HELP, K_PANEL_HANDLE,
    K_PANEL_PIN, K_KB_PANEL, K_KB_MARK, K_KB_MARK2, K_KB_HANDLE, K_KB_PIN, K_MODELS, K_BEAM,
    K_DOT, K_BEAM2, K_DOT2, K_TOAST, K_COUNT
};

static int rankOf(int kind) {
    switch (kind) {
        case K_TOAST: return LAYER_RANK_TOAST;
        case K_KB_PIN: return LAYER_RANK_KB_PIN;
        case K_PANEL_PIN: return LAYER_RANK_PANEL_PIN;
        case K_PANEL_HANDLE: return LAYER_RANK_PANEL_HANDLE;
        case K_BEAM2: return LAYER_RANK_BEAM2;
        case K_DOT2: return LAYER_RANK_DOT2;
        case K_KB_MARK2: return LAYER_RANK_KB_MARK2;
        case K_MODELS: return LAYER_RANK_MODELS;
        case K_KB_HANDLE: return LAYER_RANK_KB_HANDLE;
        case K_HOVER_RING: return LAYER_RANK_HOVER_RING;
        case K_COG_BUTTON: return LAYER_RANK_COG_BUTTON;
        case K_COG_CLOCK: return LAYER_RANK_COG_CLOCK;
        case K_GLOW: return LAYER_RANK_GLOW;
        case K_KB_MARK: return LAYER_RANK_KB_MARK;
        case K_STATS: return LAYER_RANK_STATS;
        case K_THUMB: return LAYER_RANK_THUMB;
        case K_RING: return LAYER_RANK_RING;
        case K_HELP: return LAYER_RANK_HELP;
        default: return LAYER_RANK_KEEP;
    }
}

typedef struct {
    int kinds[64];
    int count;
} Frame;

static void push(Frame* f, int kind, int n) {
    for (int i = 0; i < n; i++) {
        f->kinds[f->count++] = kind;
    }
}

typedef struct {
    int room;       // a 3d room drawn (passthrough off)
    int diorama;    // the diorama in the picture's place
    int marksStrip; // the Display tab's strip of choices
    int rings;      // rings on cells in force
    int readout;    // the strip of values beside the tracks
    int thumbs;
} Tab;

// Everything up at once, in nativeEndFrame's order
static Frame fullFrame(Tab t, int help) {
    Frame f;
    f.count = 0;
    push(&f, K_ROOM, t.room);
    if (!t.diorama) {
        push(&f, K_GLOW, 1);
        push(&f, K_VIDEO, 2);
    }
    else {
        // Round 15: a quad an eye
        push(&f, K_DIORAMA, 2);
    }
    push(&f, K_STATS, 1);
    push(&f, K_COG_BUTTON, 1);
    push(&f, K_COG_PANEL, 1);
    push(&f, K_COG_CLOCK, 1);
    push(&f, K_COG_MARKS, t.marksStrip);
    push(&f, K_RING, t.rings);
    push(&f, K_HOVER_RING, 1);
    push(&f, K_READOUT, t.readout);
    push(&f, K_THUMB, t.thumbs);
    push(&f, K_HELP, help);
    push(&f, K_PANEL_HANDLE, 1);
    push(&f, K_PANEL_PIN, 1);
    push(&f, K_KB_PANEL, 1);
    push(&f, K_KB_MARK, 1);
    push(&f, K_KB_MARK2, 1);
    push(&f, K_KB_HANDLE, 1);
    push(&f, K_KB_PIN, 1);
    push(&f, K_MODELS, 1);
    push(&f, K_BEAM, 1);
    push(&f, K_DOT, 1);
    push(&f, K_BEAM2, 1);
    push(&f, K_DOT2, 1);
    push(&f, K_TOAST, 1);
    return f;
}

static int fit(const Frame* f, unsigned char* keep) {
    int ranks[64];
    for (int i = 0; i < f->count; i++) {
        ranks[i] = rankOf(f->kinds[i]);
    }
    return layerBudgetFit(ranks, f->count, MAX_LAYERS, keep);
}

static int keptOf(const Frame* f, const unsigned char* keep, int kind) {
    int n = 0;
    for (int i = 0; i < f->count; i++) {
        n += keep[i] && f->kinds[i] == kind;
    }
    return n;
}

static void checkHelpFrame(const char* name, Tab t) {
    Frame f = fullFrame(t, 1);
    unsigned char keep[64];
    int kept = fit(&f, keep);
    printf("  %-28s asked %2d, kept %2d, help %s\n", name, f.count, kept,
           keptOf(&f, keep, K_HELP) ? "kept" : "DROPPED");
    CHECK(kept <= MAX_LAYERS);
    CHECK(keptOf(&f, keep, K_HELP) == 1);
    // What is never dropped: the picture, the panels, the main ray
    CHECK(keptOf(&f, keep, K_VIDEO) == (t.diorama ? 0 : 2));
    CHECK(keptOf(&f, keep, K_DIORAMA) == 2 * t.diorama);
    CHECK(keptOf(&f, keep, K_ROOM) == t.room);
    CHECK(keptOf(&f, keep, K_COG_PANEL) == 1);
    CHECK(keptOf(&f, keep, K_KB_PANEL) == 1);
    CHECK(keptOf(&f, keep, K_BEAM) == 1);
    CHECK(keptOf(&f, keep, K_DOT) == 1);
    CHECK(keptOf(&f, keep, K_READOUT) == t.readout);
    CHECK(keptOf(&f, keep, K_COG_MARKS) == t.marksStrip);
}

// Round 9's first test's order, for the record: a fixed chain, then the
// help first of the last resorts. The 3D tab in stereo with the stats up
// already lost it there.
static void testRound9FirstOrderLostTheHelp(void) {
    static const int OLD[] = {
        K_TOAST, K_KB_PIN, K_PANEL_PIN, K_PANEL_HANDLE, K_BEAM2, K_DOT2, K_KB_MARK2, K_MODELS,
        K_KB_HANDLE, K_HOVER_RING, K_COG_BUTTON, K_COG_CLOCK, K_HELP, K_GLOW, K_KB_MARK, K_STATS
    };
    // 3D tab, no keyboard: glow, both eyes, the stats, the cog button, the
    // panel, the clock, rings on its eight rows of cells, two thumbs, the
    // help, the models, the ray and the cursor
    int kinds[] = { K_GLOW, K_VIDEO, K_VIDEO, K_STATS, K_COG_BUTTON, K_COG_PANEL, K_COG_CLOCK,
                    K_RING, K_RING, K_RING, K_RING, K_RING, K_RING, K_RING, K_RING, K_THUMB,
                    K_THUMB, K_HELP, K_MODELS, K_BEAM, K_DOT };
    int count = (int)(sizeof(kinds) / sizeof(kinds[0]));
    int up[K_COUNT];
    memset(up, 0, sizeof(up));
    for (int i = 0; i < count; i++) {
        up[kinds[i]]++;
    }
    int n = count;
    for (size_t i = 0; i < sizeof(OLD) / sizeof(OLD[0]) && n > MAX_LAYERS; i++) {
        if (up[OLD[i]] > 0) {
            up[OLD[i]]--;
            n--;
        }
    }
    CHECK(up[K_HELP] == 0);

    // The new order keeps it, and takes the stats and a ring instead
    int ranks[32];
    unsigned char keep[32];
    for (int i = 0; i < count; i++) {
        ranks[i] = rankOf(kinds[i]);
    }
    int kept = layerBudgetFit(ranks, count, MAX_LAYERS, keep);
    CHECK(kept == MAX_LAYERS);
    CHECK(keep[17] == 1);
}

static void testOrder(void) {
    // Lowest rank first, the last pushed first among equals, nothing past
    // the keepers
    int ranks[] = { LAYER_RANK_KEEP, LAYER_RANK_THUMB, LAYER_RANK_THUMB, LAYER_RANK_TOAST,
                    LAYER_RANK_HELP, LAYER_RANK_KEEP };
    unsigned char keep[6];
    CHECK(layerBudgetFit(ranks, 6, 6, keep) == 6);
    CHECK(layerBudgetFit(ranks, 6, 5, keep) == 5);
    CHECK(keep[3] == 0);
    CHECK(layerBudgetFit(ranks, 6, 4, keep) == 4);
    CHECK(keep[2] == 0 && keep[1] == 1);
    CHECK(layerBudgetFit(ranks, 6, 3, keep) == 3);
    CHECK(keep[1] == 0 && keep[4] == 1);
    CHECK(layerBudgetFit(ranks, 6, 2, keep) == 2);
    CHECK(keep[4] == 0 && keep[0] == 1 && keep[5] == 1);
    // Only keepers left: over the limit, said in the log, never cut
    CHECK(layerBudgetFit(ranks, 6, 1, keep) == 2);
    CHECK(layerBudgetFit(ranks, 0, 16, keep) == 0);
}

static void testEveryTabWithHelp(void) {
    printf("cog + keyboard + stats + both rays + models + toast, limit %d:\n", MAX_LAYERS);
    //                              room dio strip rings readout thumbs
    Tab screen = { 0, 0, 0, 0, 1, COG_SCREEN_ROW_COUNT };
    Tab screenRoom = { 1, 0, 0, 0, 1, COG_SCREEN_ROW_COUNT };
    Tab display = { 1, 0, 1, 0, 0, 1 };
    Tab threeD = { 1, 0, 0, COG_ROW3D_COUNT - 2, 0, 2 };
    Tab threeDDiorama = { 0, 1, 0, COG_ROW3D_COUNT - 2, 0, 2 };
    Tab dioramaTab = { 1, 0, 0, 1, 1, 0 };
    Tab presets = { 1, 1, 0, 3, 0, 0 };
    Tab worst = { 1, 0, 1, COG_OPTION_COUNT, 1, THUMB_SLOTS };
    checkHelpFrame("Screen tab", screen);
    checkHelpFrame("Screen tab in a room", screenRoom);
    checkHelpFrame("Display tab in a room", display);
    checkHelpFrame("3D tab in a room", threeD);
    checkHelpFrame("3D tab, diorama", threeDDiorama);
    checkHelpFrame("Diorama tab in a room", dioramaTab);
    checkHelpFrame("Presets page, diorama", presets);
    checkHelpFrame("every ring and thumb at once", worst);
}

static void testWithoutHelpNothingChangesBelowTheLimit(void) {
    // The Diorama tab without the keyboard fits whole: nothing dropped
    int kinds[] = { K_GLOW, K_VIDEO, K_VIDEO, K_STATS, K_COG_BUTTON, K_COG_PANEL, K_COG_CLOCK,
                    K_RING, K_HOVER_RING, K_READOUT, K_HELP, K_MODELS, K_BEAM, K_DOT };
    int count = (int)(sizeof(kinds) / sizeof(kinds[0]));
    int ranks[32];
    unsigned char keep[32];
    for (int i = 0; i < count; i++) {
        ranks[i] = rankOf(kinds[i]);
    }
    CHECK(layerBudgetFit(ranks, count, MAX_LAYERS, keep) == count);
}

int main(void) {
    testOrder();
    testRound9FirstOrderLostTheHelp();
    testEveryTabWithHelp();
    testWithoutHelpNothingChangesBelowTheLimit();
    return checksDone("layerbudget");
}
