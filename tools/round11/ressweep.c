// Round 11's resolution sweep: the clips tools/round9/clip_maps.py made at
// one depth input short side each (and the still pictures of
// tools/round7/still_maps.py), run through the stage thread's own
// post-process the way tools/round9/steady.c does, under the raw pipeline and
// round 10's defaults, with what the diorama's grid sees on top of what one
// texel does. One line per directory, so a sweep over 320..576 is a table.
//
//   still std   per texel standard deviation over the maps after the first
//               second, mm of a 1.2 m wide diorama at 30 % relief times the
//               range's share, and % of the full range
//   grid std    the same at the grid's vertices (256 along the long side,
//               bilinear like the vertex shader), what the eye sees move
//   pan         per texel RMS of the second difference over time (tremble),
//               texel and grid
//   share       the relief share's standard deviation, still and pan
//   near        the learned range's nearest metres: mean and std over the
//               still clip as % of the mean (the scene's own placement)
//
//   ressweep <dir> [<dir> ...]
#define main steady_main
#include "../round9/steady.c"
#undef main

typedef struct {
    double stillMm, stillPct, gridStillMm, panMm, gridPanMm, shareStill, sharePan;
    double nearMean, nearStdPct, shareMean;
} Sweep;

static float sampleBil(const float* v, int w, int h, float u, float t) {
    float x = u * (w - 1), y = t * (h - 1);
    int x0 = (int)x, y0 = (int)y;
    int x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
    float fx = x - x0, fy = y - y0;
    float a = v[(size_t)y0 * w + x0] * (1 - fx) + v[(size_t)y0 * w + x1] * fx;
    float b = v[(size_t)y1 * w + x0] * (1 - fx) + v[(size_t)y1 * w + x1] * fx;
    return a * (1 - fy) + b * fy;
}

// Round 11's grid prefilter: taps x taps bilinear reads spread over spread of
// a grid cell round the vertex, averaged (1 tap = the plain read)
static int gTaps = 1;
static float gSpread = 0.0f;

static float sampleCell(const float* v, int w, int h, float u, float t, float du, float dt) {
    if (gTaps <= 1) {
        return sampleBil(v, w, h, u, t);
    }
    float acc = 0;
    for (int j = 0; j < gTaps; j++) {
        for (int i = 0; i < gTaps; i++) {
            float ou = ((i + 0.5f) / gTaps - 0.5f) * gSpread * du;
            float ot = ((j + 0.5f) / gTaps - 0.5f) * gSpread * dt;
            float uu = u + ou, tt = t + ot;
            uu = uu < 0 ? 0 : uu > 1 ? 1 : uu;
            tt = tt < 0 ? 0 : tt > 1 ? 1 : tt;
            acc += sampleBil(v, w, h, uu, tt);
        }
    }
    return acc / (gTaps * gTaps);
}

// The grid's view of a run: per vertex depth in mm, n x rows x cols
static float* gridOf(const Run* r, const Clip* c, int* cols, int* rows) {
    *cols = 256;
    *rows = (int)lroundf(256.0f * c->h / c->w);
    size_t count = (size_t)c->w * c->h, g = (size_t)*cols * *rows;
    float* out = malloc((size_t)c->n * g * sizeof(float));
    for (int i = 0; i < c->n; i++) {
        const float* v = r->v + (size_t)i * count;
        for (int y = 0; y < *rows; y++) {
            for (int x = 0; x < *cols; x++) {
                out[(size_t)i * g + (size_t)y * *cols + x] =
                        sampleCell(v, c->w, c->h, x / (float)(*cols - 1), y / (float)(*rows - 1),
                                   1.0f / (*cols - 1), 1.0f / (*rows - 1))
                        * DIO_MM * r->share[i];
            }
        }
    }
    return out;
}

static double seqStd(const float* s, int n, size_t count, int skip) {
    double acc = 0;
    for (size_t k = 0; k < count; k++) {
        double m = 0, m2 = 0;
        for (int i = skip; i < n; i++) { double z = s[(size_t)i * count + k]; m += z; m2 += z * z; }
        int u = n - skip;
        m /= u;
        double var = m2 / u - m * m;
        acc += var > 0 ? sqrt(var) : 0;
    }
    return acc / count;
}

static double seqTremble(const float* s, int n, size_t count, int skip) {
    double acc = 0;
    long cnt = 0;
    for (int i = skip + 1; i < n - 1; i++) {
        for (size_t k = 0; k < count; k++) {
            double d2 = s[(size_t)(i + 1) * count + k] - 2 * s[(size_t)i * count + k]
                    + s[(size_t)(i - 1) * count + k];
            acc += d2 * d2;
            cnt++;
        }
    }
    return sqrt(acc / cnt);
}

// The learned nearest metres over a clip, as the range mode gives them
static void nearStats(const Clip* c, double* mean, double* stdPct, double* shareMean) {
    int tune[TUNE_COUNT];
    for (int i = 0; i < TUNE_COUNT; i++) tune[i] = tuneDefault(i);
    RangeParams rp;
    rangeParamsFromTune(tune, 1.0f, &rp);
    RangeState rs;
    rangeReset(&rs);
    size_t count = (size_t)c->w * c->h;
    double m = 0, m2 = 0, sh = 0;
    int used = 0;
    for (int i = 0; i < c->n; i++) {
        RangeOut o;
        rangeStep(&rs, &rp, c->raw + (size_t)i * count, (int)count,
                  c->guide + (size_t)i * count * 4, c->w, c->h, 1.0f / RATE, i == 0, &o);
        if (i >= (int)RATE) {
            m += o.nearM; m2 += (double)o.nearM * o.nearM; sh += o.relief;
            used++;
        }
    }
    m /= used;
    double var = m2 / used - m * m;
    *mean = m;
    *stdPct = (var > 0 ? sqrt(var) : 0) / m * 100.0;
    *shareMean = sh / used;
}

// A reference directory's clips (the same pictures without the hold), for
// the lag the hold costs: maps until an object that appears has 90 % of its
// depth, and the share of a moving edge still owed a map later
static const char* gRef = NULL;
// The Steady filter's strength and follow speed for the r10 rows (round 10's
// defaults unless given)
static int gSteady = 80, gSpeed = 30;

static void lagAgainst(const Post* p, const char* dir, int* stepMaps, double* owed) {
    *stepMaps = -1;
    *owed = -1;
    if (gRef == NULL) {
        return;
    }
    Clip step, move, rstep, rmove;
    loadClip(dir, "step", &step);
    loadClip(dir, "move", &move);
    loadClip(gRef, "step", &rstep);
    loadClip(gRef, "move", &rmove);
    static const Post RAW0 = { "raw", 0, 0, 0, 0, 0, 0, 0, 0 };
    Run a, b, ra, rb;
    runPost(p, &step, &a);
    runPost(p, &move, &b);
    runPost(&RAW0, &rstep, &ra);
    runPost(&RAW0, &rmove, &rb);
    *stepMaps = stepLag(&a, &ra, &step);
    *owed = moveOwed(&b, &rb, &move, (int)RATE);
    freeRun(&a); freeRun(&b); freeRun(&ra); freeRun(&rb);
}

static void sweep(const Post* p, const Clip* still, const Clip* pan, Sweep* s) {
    int skip = (int)RATE;
    Run a, b;
    runPost(p, still, &a);
    runPost(p, pan, &b);
    double px, px2;
    s->stillMm = stillStd(&a, still, skip, &s->stillPct, &px);
    s->panMm = tremble(&b, pan, skip, &px2);
    int cols, rows;
    float* ga = gridOf(&a, still, &cols, &rows);
    s->gridStillMm = seqStd(ga, still->n, (size_t)cols * rows, skip);
    free(ga);
    float* gb = gridOf(&b, pan, &cols, &rows);
    s->gridPanMm = seqTremble(gb, pan->n, (size_t)cols * rows, skip);
    free(gb);
    s->shareStill = seriesStd(a.share, skip, still->n);
    s->sharePan = seriesStd(b.share, skip, pan->n);
    nearStats(still, &s->nearMean, &s->nearStdPct, &s->shareMean);
    freeRun(&a);
    freeRun(&b);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: ressweep [--taps N --spread S] dir...\n");
        return 2;
    }
    int first = 1;
    while (first + 1 < argc && strncmp(argv[first], "--", 2) == 0) {
        if (strcmp(argv[first], "--taps") == 0) gTaps = atoi(argv[first + 1]);
        if (strcmp(argv[first], "--spread") == 0) gSpread = (float)atof(argv[first + 1]);
        if (strcmp(argv[first], "--ref") == 0) gRef = argv[first + 1];
        if (strcmp(argv[first], "--steady") == 0) gSteady = atoi(argv[first + 1]);
        if (strcmp(argv[first], "--speed") == 0) gSpeed = atoi(argv[first + 1]);
        first += 2;
    }
    printf("grid read: %d x %d taps over %.2f of a cell; steady %d%%, speed %d\n", gTaps, gTaps,
           gSpread, gSteady, gSpeed);
    static const Post RAW = { "raw", 0, 0, 0, 0, 0, 0, 0, 0 };
    Post R10 = { "round 10 default", 0, 0, 1, 80, 30, 0, 96, 50 };
    // The same without the still freeze, which holds a still clip's map
    // outright and so hides what the filters leave of its noise
    Post R10M = { "round 10, no freeze", 0, 0, 0, 80, 30, 0, 96, 50 };
    R10.steady = R10M.steady = gSteady;
    R10.speed = R10M.speed = gSpeed;
    printf("%-34s %-9s | still std mm  %%rng  grid mm | pan tremble mm grid mm | share std still pan "
           "| near m (std %%) share | step maps owed\n", "clips", "pipeline");
    for (int d = first; d < argc; d++) {
        Clip still, pan;
        loadClip(argv[d], "still", &still);
        loadClip(argv[d], "pan", &pan);
        const Post* posts[3] = { &RAW, &R10, &R10M };
        static const char* TAGS[3] = { "raw", "r10", "r10-nofrz" };
        for (int k = 0; k < 3; k++) {
            Sweep s;
            sweep(posts[k], &still, &pan, &s);
            char name[64];
            snprintf(name, sizeof(name), "%dx%d %s", still.w, still.h,
                     strrchr(argv[d], '/') ? strrchr(argv[d], '/') + 1 : argv[d]);
            int lag;
            double owed;
            lagAgainst(posts[k], argv[d], &lag, &owed);
            printf("%-34s %-9s | %10.3f %6.3f %8.3f | %14.3f %7.3f | %9.4f %.4f | %5.2f (%4.1f) %.3f "
                   "| %2d %5.2f\n",
                   name, TAGS[k], s.stillMm, s.stillPct, s.gridStillMm, s.panMm,
                   s.gridPanMm, s.shareStill, s.sharePan, s.nearMean, s.nearStdPct, s.shareMean,
                   lag, owed);
            fflush(stdout);
        }
    }
    return 0;
}
