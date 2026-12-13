// The part of the stream that is picture: what the screen shows and what the
// depth model is run on. A crop is four fractions cut off the edges of the
// frame as it is streamed, in the picture's own sense (top is the top of the
// picture), set by hand from the panel or by the black bar detector in Java.
// Plain arithmetic, no GL, so the host tests reach all of it.

#ifndef XR_CROP_H
#define XR_CROP_H

// No edge loses more than this, and at least this much of each axis stays,
// so a wild setting can never leave a sliver or nothing at all
#define CROP_EDGE_MAX 0.45f
#define CROP_KEEP_MIN 0.10f
// Two crops this close are the same one, which keeps a detector that wobbles
// by a texel from redrawing the screen
#define CROP_SAME_EPS 0.002f

typedef struct {
    float left;
    float top;
    float right;
    float bottom;
} CropRect;

void cropInit(CropRect* c);

// Held to the limits above. Returns 1 when anything had to move.
int cropClamp(CropRect* c);

int cropIsFull(const CropRect* c);
int cropSame(const CropRect* a, const CropRect* b);

// What is left of each axis, 0..1
float cropKeepW(const CropRect* c);
float cropKeepH(const CropRect* c);

// The texture matrix that samples only the crop: in * C, where C takes the
// quad's (s, t), t up from the bottom as GL has it, into the crop's part of
// the frame. Column major like SurfaceTexture's.
void cropTexMatrix(const float in[16], const CropRect* c, float out[16]);

// Height over width of the picture the crop leaves, for a frame of w by h
float cropAspect(int w, int h, const CropRect* c);

// A point on the screen as shown, u right and v down, back to the same point
// on the frame as streamed, which is where the host's mouse goes
void cropMapPoint(const CropRect* c, float u, float v, float* outU, float* outV);

#endif
