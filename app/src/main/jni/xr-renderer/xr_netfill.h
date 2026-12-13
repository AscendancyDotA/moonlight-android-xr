// The plain sums around the inpaint network's runs: its input's padded
// size, the readback packed into its input and its output back into an
// upload, and whether a cached fill is still fresh enough to show. No GL,
// so the unit tests reach all of it; xr_netfill_gl.c does the rest.
#ifndef XR_NETFILL_H
#define XR_NETFILL_H

#include <stdint.h>

// A side padded up to the network's multiple, NET_FILL_MOD, at least one
int netFillPadded(int side);

// A capture's readback, RGBA8 with rows bottom up and the hole flag in
// alpha, into the network's input: rows top down, w x h placed in pw x ph
// with the last column and row repeated out to the padding, as iw3 pads,
// RGB in 0..1 and the mask 0 or 1, four floats a pixel
void netFillPack(const unsigned char* rgba, int w, int h, float* out, int pw, int ph);

// The network's output, pw wide with rows top down and four floats a pixel
// (the filled eye and iw3's soft hole mask), back into an upload of w x h,
// RGBA8 with rows bottom up, alpha the soft mask
void netFillUnpack(const float* in, int pw, int w, int h, unsigned char* rgba);

// Whether a fill made at madeNs is still shown at now: there is one, it is
// not from the future and it is younger than staleNs
int netFillFresh(int64_t now, int64_t madeNs, int64_t staleNs);

// Where across a cached fill an eye's pixel at u reads: the left eye ran
// mirrored, since the network only knows a right eye's holes
float netFillU(float u, int eye);

#endif
