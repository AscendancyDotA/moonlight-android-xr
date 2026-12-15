// Round 9 preview helper: which rows tuneLive keeps live in the preview's
// three scenes, a bit a row, the same C the headset runs
#include <stdio.h>
#include "xr_shared.h"
#include "xr_tune.h"

static int mask(int page, const int* t, int dio) {
    int m = 0;
    for (int r = 0; r < tunePageRows(page); r++) {
        if (tuneLive(tuneIdAt(page, r), t, dio)) m |= 1 << r;
    }
    return m;
}

int main(void) {
    int t[TUNE_COUNT];
    for (int i = 0; i < TUNE_COUNT; i++) t[i] = tuneDefault(i);
    int a = mask(3, t, 1);
    t[TUNE_STEADY] = 0;
    int b = mask(3, t, 0);
    for (int i = 0; i < TUNE_COUNT; i++) t[i] = tuneDefault(i);
    t[TUNE_RANGE_MODE] = RANGE_MODE_FIXED;
    int c = mask(2, t, 1);
    // Round 10: the World page out of the box, and with the relief and the
    // normalised range, where the perspective's rows and the anchor wait
    for (int i = 0; i < TUNE_COUNT; i++) t[i] = tuneDefault(i);
    int d = mask(4, t, 1);
    t[TUNE_RANGE_MODE] = RANGE_MODE_NORMALIZED;
    t[TUNE_PROJECTION] = DIORAMA_PROJ_RELIEF;
    int e = mask(4, t, 1);
    printf("%d %d %d %d %d\n", a, b, c, d, e);
    return 0;
}
