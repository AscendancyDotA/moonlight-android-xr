// Round 12: the app's C networks on inputs written by parity.py (features, log spread, summary per line of
// binary floats), printing log shift and log near for comparison with the trained PyTorch net.
#include <stdio.h>

#include "xr_depthrange.h"

int main(int argc, char** argv) {
    FILE* f = fopen(argv[1], "rb");
    float buf[RANGE_FEATURES + 1 + RANGE_EMBED];
    while (fread(buf, sizeof(float), RANGE_FEATURES + 1 + RANGE_EMBED, f) == RANGE_FEATURES + 1 + RANGE_EMBED) {
        float a, b, c, d;
        rangeNet12(buf, buf[RANGE_FEATURES], buf + RANGE_FEATURES + 1, &a, &b);
        rangeNet12(buf, buf[RANGE_FEATURES], NULL, &c, &d);
        printf("%.6f %.6f %.6f %.6f\n", a, b, c, d);
    }
    fclose(f);
    return 0;
}
