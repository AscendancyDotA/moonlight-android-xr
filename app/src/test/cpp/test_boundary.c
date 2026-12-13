// The boundary's visibility: asked hidden only while passthrough shows and
// the preference wants it, asked shown again when passthrough goes, a refusal
// retried a while later and given up on after a few
#include "check.h"
#include "xr_boundary.h"

#define S 1000000000LL

static void testNotOffered(void) {
    BoundaryState b;
    boundaryInit(&b, 0, 1);
    CHECK(boundaryRequest(&b, 1, 0) == BOUNDARY_NONE);
    CHECK(boundaryRequest(&b, 0, 0) == BOUNDARY_NONE);
}

static void testFollowsPassthrough(void) {
    BoundaryState b;
    boundaryInit(&b, 1, 1);
    // Opaque from the start is the runtime's own default, nothing to ask
    CHECK(boundaryRequest(&b, 0, 0) == BOUNDARY_NONE);
    CHECK(boundaryRequest(&b, 1, 0) == BOUNDARY_HIDDEN);
    CHECK(boundaryAnswered(&b, BOUNDARY_HIDDEN, 1, 0));
    CHECK(boundaryRequest(&b, 1, S) == BOUNDARY_NONE);
    // Passthrough goes: shown again
    CHECK(boundaryRequest(&b, 0, 2 * S) == BOUNDARY_SHOWN);
    boundaryAnswered(&b, BOUNDARY_SHOWN, 1, 2 * S);
    CHECK(boundaryRequest(&b, 0, 3 * S) == BOUNDARY_NONE);
    // And back on: hidden again
    CHECK(boundaryRequest(&b, 1, 4 * S) == BOUNDARY_HIDDEN);
}

static void testPreferenceOff(void) {
    BoundaryState b;
    boundaryInit(&b, 1, 0);
    CHECK(boundaryWanted(&b, 1) == BOUNDARY_SHOWN);
    CHECK(boundaryRequest(&b, 1, 0) == BOUNDARY_NONE);
    // Turned off while hidden: shown at once
    boundaryInit(&b, 1, 1);
    boundaryAnswered(&b, BOUNDARY_HIDDEN, 1, 0);
    b.hideWanted = 0;
    CHECK(boundaryRequest(&b, 1, S) == BOUNDARY_SHOWN);
}

static void testRefusalRetried(void) {
    BoundaryState b;
    boundaryInit(&b, 1, 1);
    CHECK(boundaryAnswered(&b, BOUNDARY_HIDDEN, 0, 0));
    // Not again until the retry is due
    CHECK(boundaryRequest(&b, 1, BOUNDARY_RETRY_NS - 1) == BOUNDARY_NONE);
    CHECK(boundaryRequest(&b, 1, BOUNDARY_RETRY_NS) == BOUNDARY_HIDDEN);
    // The second refusal is not news, the one that gives up is
    int64_t t = BOUNDARY_RETRY_NS;
    int said = 0;
    for (int i = 1; i < BOUNDARY_MAX_REFUSALS; i++) {
        said += boundaryAnswered(&b, BOUNDARY_HIDDEN, 0, t);
        t += BOUNDARY_RETRY_NS;
    }
    CHECK(said == 1);
    CHECK(b.refusals == BOUNDARY_MAX_REFUSALS);
    CHECK(boundaryRequest(&b, 1, t + 100 * S) == BOUNDARY_NONE);
    // An accepted hide puts the count back
    boundaryInit(&b, 1, 1);
    boundaryAnswered(&b, BOUNDARY_HIDDEN, 0, 0);
    boundaryAnswered(&b, BOUNDARY_HIDDEN, 1, BOUNDARY_RETRY_NS);
    CHECK(b.refusals == 0);
}

static void testRuntimeShowsItAgain(void) {
    BoundaryState b;
    boundaryInit(&b, 1, 1);
    boundaryAnswered(&b, BOUNDARY_HIDDEN, 1, 0);
    // The runtime put it back by itself, say on a trip to the home screen
    boundaryChanged(&b, BOUNDARY_SHOWN);
    CHECK(boundaryRequest(&b, 1, S) == BOUNDARY_HIDDEN);
    // Nonsense from the runtime changes nothing
    boundaryChanged(&b, 7);
    CHECK(b.granted == BOUNDARY_SHOWN);
}

int main(void) {
    testNotOffered();
    testFollowsPassthrough();
    testPreferenceOff();
    testRefusalRetried();
    testRuntimeShowsItAgain();
    return checksDone("xr_boundary");
}
