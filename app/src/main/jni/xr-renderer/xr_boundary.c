#include "xr_boundary.h"

void boundaryInit(BoundaryState* b, int offered, int hideWanted) {
    b->offered = offered ? 1 : 0;
    b->hideWanted = hideWanted ? 1 : 0;
    b->granted = BOUNDARY_NONE;
    b->retryNs = 0;
    b->refusals = 0;
}

int boundaryWanted(const BoundaryState* b, int passthroughShown) {
    return b->hideWanted && passthroughShown ? BOUNDARY_HIDDEN : BOUNDARY_SHOWN;
}

int boundaryRequest(const BoundaryState* b, int passthroughShown, int64_t nowNs) {
    if (!b->offered) {
        return BOUNDARY_NONE;
    }
    int want = boundaryWanted(b, passthroughShown);
    // Nothing asked yet is the runtime's default, which is shown
    int have = b->granted == BOUNDARY_NONE ? BOUNDARY_SHOWN : b->granted;
    if (want == have) {
        return BOUNDARY_NONE;
    }
    if (want == BOUNDARY_HIDDEN) {
        if (b->refusals >= BOUNDARY_MAX_REFUSALS) {
            return BOUNDARY_NONE;
        }
        if (b->retryNs != 0 && nowNs < b->retryNs) {
            return BOUNDARY_NONE;
        }
    }
    return want;
}

int boundaryAnswered(BoundaryState* b, int asked, int accepted, int64_t nowNs) {
    if (accepted) {
        int news = b->granted != asked;
        b->granted = asked;
        b->retryNs = 0;
        if (asked == BOUNDARY_HIDDEN) {
            b->refusals = 0;
        }
        return news;
    }
    if (asked == BOUNDARY_HIDDEN) {
        b->refusals++;
        b->retryNs = nowNs + BOUNDARY_RETRY_NS;
        // The first refusal and the one that gives up are worth saying
        return b->refusals == 1 || b->refusals == BOUNDARY_MAX_REFUSALS;
    }
    return 1;
}

void boundaryChanged(BoundaryState* b, int visibility) {
    if (visibility == BOUNDARY_SHOWN || visibility == BOUNDARY_HIDDEN) {
        b->granted = visibility;
    }
}
