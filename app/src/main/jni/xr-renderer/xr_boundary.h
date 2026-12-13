// Whether the guardian's boundary is asked to stay hidden, the way Virtual
// Desktop hides it while passthrough is showing. Meta's runtime only lets an
// app suppress it while the real room is visible, and puts it back by itself
// the moment the app goes opaque, so the request follows the blend mode
// frame by frame. Plain state with no OpenXR calls, so the host tests reach
// all of it; xr_session.c makes the call and hands the answer back.

#ifndef XR_BOUNDARY_H
#define XR_BOUNDARY_H

#include <stdint.h>

// XrBoundaryVisibilityMETA's values, kept here so the tests need no headers
#define BOUNDARY_NONE 0
#define BOUNDARY_SHOWN 1
#define BOUNDARY_HIDDEN 2

// A refusal is asked again after this long, since the runtime says it may
// accept a later request once its own conditions are met (passthrough fully
// up, the cameras running)
#define BOUNDARY_RETRY_NS 2000000000LL
// And given up on for the session after this many refusals in a row, so a
// runtime that never allows it is not asked every two seconds for hours
#define BOUNDARY_MAX_REFUSALS 5

typedef struct {
    // The runtime offers XR_META_boundary_visibility and the system says it
    // supports it
    int offered;
    // The preference: hide the boundary while passthrough is showing
    int hideWanted;
    // What the runtime last accepted, BOUNDARY_NONE before anything was
    // asked, which is the runtime's own shown
    int granted;
    // A refused hide waits for this before it is asked again
    int64_t retryNs;
    int refusals;
} BoundaryState;

void boundaryInit(BoundaryState* b, int offered, int hideWanted);

// What the boundary should be with passthrough showing or not
int boundaryWanted(const BoundaryState* b, int passthroughShown);

// The request to make this frame, BOUNDARY_NONE for none: the wanted value
// when it differs from what was granted, unless a refused hide is still
// waiting out its retry or has been given up on
int boundaryRequest(const BoundaryState* b, int passthroughShown, int64_t nowNs);

// The runtime's answer to a request: accepted, or refused (the qualified
// success XR_BOUNDARY_VISIBILITY_SUPPRESSION_NOT_ALLOWED_META, or an error).
// Returns 1 when this answer is worth a log line: the first of a kind.
int boundaryAnswered(BoundaryState* b, int asked, int accepted, int64_t nowNs);

// The runtime's own word on what it is showing now, from its event. It puts
// the boundary back by itself when passthrough goes, which this records so
// the next hide is asked for again.
void boundaryChanged(BoundaryState* b, int visibility);

#endif
