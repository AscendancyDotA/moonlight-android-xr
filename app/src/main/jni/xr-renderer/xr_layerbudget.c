// Round 9 test 2: the frame's layer budget (xr_layerbudget.h)
#include "xr_layerbudget.h"

int layerBudgetFit(const int* ranks, int count, int max, unsigned char* keep) {
    int kept = 0;
    for (int i = 0; i < count; i++) {
        keep[i] = 1;
        kept++;
    }
    while (kept > max) {
        // The lowest rank still up, the last pushed among equals
        int pick = -1;
        for (int i = 0; i < count; i++) {
            if (!keep[i] || ranks[i] <= LAYER_RANK_KEEP) {
                continue;
            }
            if (pick < 0 || ranks[i] <= ranks[pick]) {
                pick = i;
            }
        }
        if (pick < 0) {
            break;
        }
        keep[pick] = 0;
        kept--;
    }
    return kept;
}
