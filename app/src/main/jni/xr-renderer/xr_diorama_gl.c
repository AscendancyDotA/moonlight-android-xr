// The diorama's pass: the picture and its depth map as a relief standing where
// the screen is, drawn per eye into a projection layer of its own, cleared to
// nothing round it so passthrough and the rooms show through. A grid over the
// picture, each vertex moved along the screen's normal by the depth map the
// warp uses (already smoothed over time on the stage thread, and snapped to
// the colour edges by the upsample where that runs), the depth chosen as the
// screen plane on it, triangles across strong depth steps cut away, a dark or
// blurred backdrop on the far plane behind the cuts and an optional box round
// it all. The arithmetic is xr_diorama.c's; this is only the GL and OpenXR
// round it.
//
// Round 7: each eye is drawn with a field of view tight round the object at
// the stream's own pixel density (Resolution on the Diorama tab), the part of
// the swapchain that takes handed to the compositor with that field of view.
// Round 6 drew the whole view at the room's eye size, so the picture was
// resampled twice at about the display's density or below, and text that is
// sharp on the screen's own layer was not.
#include <time.h>

#include "xr_renderer.h"
#include "xr_shaders.h"

// Far enough for a picture pushed well back in a room
#define DIORAMA_FAR_M 100.0f
// The largest the swapchain gets per eye, and how much past the display's own
// pixels a tight view may be drawn at
#define DIORAMA_EYE_MAX 4096
#define DIORAMA_MAX_SUPER 2.0f
// The tight view's margin each side, a share of the object's span
#define DIORAMA_FOV_MARGIN 0.03f

// The swapchain's per eye side the settings want: the room's eye size for
// round 6's render, else the stream's long side at the density asked for,
// within DIORAMA_EYE_MAX and the runtime's own limit
static void dioramaWantedEye(XrCtx* ctx, int* w, int* h) {
    int ew, eh;
    worldEyeSize(ctx, &ew, &eh);
    float density = ctx->dio.set.density;
    if (density > 0.0f) {
        int streamLong = ctx->videoWidth > ctx->videoHeight ? ctx->videoWidth : ctx->videoHeight;
        int side = (int)ceilf((float)streamLong * density);
        side = side > DIORAMA_EYE_MAX ? DIORAMA_EYE_MAX : side;
        ew = side > ew ? side : ew;
        eh = side > eh ? side : eh;
    }
    if (ctx->maxEyeWidth > 0 && ew > ctx->maxEyeWidth) ew = ctx->maxEyeWidth;
    if (ctx->maxEyeHeight > 0 && eh > ctx->maxEyeHeight) eh = ctx->maxEyeHeight;
    *w = ew;
    *h = eh;
}

static int makeDioramaTarget(XrCtx* ctx, int eyeW, int eyeH) {
    if (!createArtSwapchain(ctx, eyeW * ROOM_EYES, eyeH, "create diorama swapchain",
                            &ctx->dio.swapchain, &ctx->dio.images, &ctx->dio.imageCount)) {
        return 0;
    }
    if (ctx->dio.depthBuffer == 0) {
        glGenRenderbuffers(1, &ctx->dio.depthBuffer);
    }
    glBindRenderbuffer(GL_RENDERBUFFER, ctx->dio.depthBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, eyeW * ROOM_EYES, eyeH);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    if (ctx->dio.fbo == 0) {
        glGenFramebuffers(1, &ctx->dio.fbo);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, ctx->dio.fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                              ctx->dio.depthBuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    ctx->dio.eyeW = eyeW;
    ctx->dio.eyeH = eyeH;
    return 1;
}

// A resolution that wants more than the swapchain holds grows it, between
// frames, once; a lower one keeps it
static void growDioramaTarget(XrCtx* ctx) {
    int w, h;
    dioramaWantedEye(ctx, &w, &h);
    if (w <= ctx->dio.eyeW && h <= ctx->dio.eyeH) {
        return;
    }
    w = w > ctx->dio.eyeW ? w : ctx->dio.eyeW;
    h = h > ctx->dio.eyeH ? h : ctx->dio.eyeH;
    destroyArtSwapchain(ctx, &ctx->dio.swapchain, &ctx->dio.images);
    if (!makeDioramaTarget(ctx, w, h)) {
        LOGEV("diorama: swapchain could not grow to %dx%d per eye, the screen instead", w, h);
        ctx->dio.passReady = 0;
        ctx->dio.passFailed = 1;
        return;
    }
    LOGEV("diorama swapchain grown to %dx%d per eye for resolution %.0f%%", w, h,
          ctx->dio.set.density * 100.0f);
}

// Round 10: the perspective's ratio of distances and its strength, cap and
// the relief's room in front, as DIORAMA_PERSP_GLSL takes them
static void setPerspUniforms(const DioramaPersp* p, GLint mob, GLint pv) {
    glUniform4f(mob, p->mob[0], p->mob[1], p->mob[2], p->mob[3]);
    glUniform4f(pv, p->strength, p->capR, p->gap, 0.0f);
}

// The perspective in force for this frame: the distances the last map's
// range mode stands for (Normalized's when there is none yet), and the World
// page's values
static void dioramaPerspNow(XrCtx* ctx, DioramaPersp* p) {
    const DioramaSettings* s = &ctx->dio.set;
    RangeOut o;
    if (depthDrawRange(ctx, &o)) {
        RangeParams rp;
        rangeParamsFromTune(ctx->tune, (float)ctx->rangeTauMs / 1000.0f, &rp);
        float capNear = rangeSoftCap(o.nearM, rp.capM, rp.knee);
        dioramaPerspDistances(o.mode, o.scaleKind, o.lo, o.hi, o.shift, capNear, o.capFarM,
                              s->ratio, p);
    }
    else {
        dioramaPerspDistances(RANGE_MODE_NORMALIZED, RANGE_SCALE_DISPARITY, 0.0f, 1.0f, 0.0f,
                              0.0f, 0.0f, s->ratio, p);
    }
    dioramaPerspFinish(p, s->projection, s->persp, s->fov, s->size, s->anchor, s->plane);
}

// Round 11: the nearest metres the learned range gives this map (capped the
// way the perspective reads them), 0 when the range has no metres
static float nearMetresNow(XrCtx* ctx) {
    RangeOut o;
    if (!depthDrawRange(ctx, &o) || o.mode != RANGE_MODE_LEARNED) {
        return 0.0f;
    }
    RangeParams rp;
    rangeParamsFromTune(ctx->tune, (float)ctx->rangeTauMs / 1000.0f, &rp);
    return rangeSoftCap(o.nearM, rp.capM, rp.knee);
}

// Round 9's cut hold: the flag of every grid vertex worked out again with
// hysteresis against the one the last frame left, into the other of two
// textures a texel a vertex. The depth map in force is on unit 1. Returns
// whether the relief should read its edges from it (bound on unit 3).
static int runCutHold(XrCtx* ctx, const DioramaSettings* s, float gamma, float hold) {
    if (!(hold > 0.0f) || !(s->cut > 0.0f) || ctx->dio.cutProgram == 0) {
        ctx->dio.cutSeed = 1;
        return 0;
    }
    int cols = ctx->dio.cols, rows = ctx->dio.rows;
    if (cols < 2 || rows < 2) {
        return 0;
    }
    if (ctx->dio.cutW != cols || ctx->dio.cutH != rows) {
        if (ctx->dio.cutTex[0] == 0) {
            glGenTextures(2, ctx->dio.cutTex);
            glGenFramebuffers(1, &ctx->dio.cutFbo);
        }
        for (int i = 0; i < 2; i++) {
            glBindTexture(GL_TEXTURE_2D, ctx->dio.cutTex[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, cols, rows, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                         NULL);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        ctx->dio.cutW = cols;
        ctx->dio.cutH = rows;
        ctx->dio.cutSeed = 1;
        LOGEV("diorama cut hold: %dx%d flags, hold %.0f%%", cols, rows, hold * 100.0f);
    }
    int read = ctx->dio.cutPing;
    int write = 1 - read;
    glBindFramebuffer(GL_FRAMEBUFFER, ctx->dio.cutFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           ctx->dio.cutTex[write], 0);
    glViewport(0, 0, cols, rows);
    glDisable(GL_DEPTH_TEST);
    glUseProgram(ctx->dio.cutProgram);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, ctx->dio.cutTex[read]);
    glUniform2f(ctx->dio.cutCellUniform, 1.0f / (float)(cols - 1), 1.0f / (float)(rows - 1));
    glUniform2f(ctx->dio.cutGridUniform, (float)cols, (float)rows);
    glUniform1f(ctx->dio.cutGammaUniform, gamma);
    glUniform1f(ctx->dio.cutCutUniform, s->cut);
    glUniform1f(ctx->dio.cutHoldUniform, hold);
    glUniform1f(ctx->dio.cutSeedUniform, ctx->dio.cutSeed ? 1.0f : 0.0f);
    setPerspUniforms(&ctx->dio.persp, ctx->dio.cutMobUniform, ctx->dio.cutPvUniform);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, VERTEX_DATA);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, VERTEX_DATA + 2);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(1);
    // What the relief reads, on the unit its vertex shader samples
    glBindTexture(GL_TEXTURE_2D, ctx->dio.cutTex[write]);
    glActiveTexture(GL_TEXTURE0);
    ctx->dio.cutPing = write;
    ctx->dio.cutSeed = 0;
    return 1;
}

int dioramaWanted(XrCtx* ctx) {
    return ctx->dio.set.on && !ctx->dio.passFailed && ctx->stereoMode == DEPTH_MODE_MODEL
            && ctx->stereoLive && !ctx->stereoWaiting
            && !atomic_load_explicit(&ctx->depthGaveUp, memory_order_relaxed);
}

static GLuint dioramaProgram(const char* vsSrc, const char* fsSrc, const char* attrib,
                             const char* what) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc);
    if (vs == 0 || fs == 0) {
        return 0;
    }
    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glBindAttribLocation(program, 0, attrib);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint linked = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[512];
        glGetProgramInfoLog(program, sizeof(log), NULL, log);
        LOGE("%s program link failed: %s", what, log);
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

// Everything the pass draws with, the first frame it shows, as the controller
// models' pass does: a session that never shows it makes none of it
static int initDioramaPass(XrCtx* ctx) {
    if (ctx->dio.passReady) {
        return 1;
    }
    if (ctx->dio.passFailed || ctx->session == XR_NULL_HANDLE) {
        return 0;
    }
    ctx->dio.passFailed = 1;
    GLuint program = dioramaProgram(DIORAMA_VERTEX_SRC, DIORAMA_FRAGMENT_SRC, "a_uv",
                                    "diorama relief");
    GLuint flat = dioramaProgram(DIORAMA_FLAT_VERTEX_SRC, DIORAMA_FLAT_FRAGMENT_SRC,
                                 "a_position", "diorama back fill");
    if (program == 0 || flat == 0) {
        LOGEV("diorama: shaders would not build, the screen stays");
        return 0;
    }
    ctx->dio.program = program;
    ctx->dio.viewProjUniform = glGetUniformLocation(program, "u_viewproj");
    ctx->dio.modelUniform = glGetUniformLocation(program, "u_model");
    ctx->dio.texMatrixUniform = glGetUniformLocation(program, "u_texmatrix");
    ctx->dio.cellUniform = glGetUniformLocation(program, "u_cell");
    ctx->dio.gammaUniform = glGetUniformLocation(program, "u_gamma");
    ctx->dio.reliefUniform = glGetUniformLocation(program, "u_relief");
    ctx->dio.cutUniform = glGetUniformLocation(program, "u_cut");
    ctx->dio.planeUniform = glGetUniformLocation(program, "u_plane");
    ctx->dio.sharpenUniform = glGetUniformLocation(program, "u_sharpen");
    ctx->dio.texelUniform = glGetUniformLocation(program, "u_texel");
    ctx->dio.gradeOnUniform = glGetUniformLocation(program, "u_gradeOn");
    ctx->dio.gradeUniform = glGetUniformLocation(program, "u_grade");
    ctx->dio.holdUniform = glGetUniformLocation(program, "u_hold");
    ctx->dio.gridUniform = glGetUniformLocation(program, "u_grid");
    ctx->dio.mobUniform = glGetUniformLocation(program, "u_mob");
    ctx->dio.pvUniform = glGetUniformLocation(program, "u_pv");
    ctx->dio.pfUniform = glGetUniformLocation(program, "u_pf");
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "u_texture"), 0);
    glUniform1i(glGetUniformLocation(program, "u_depth"), 1);
    glUniform1i(glGetUniformLocation(program, "u_cutMask"), 3);
    glUniform1f(ctx->dio.holdUniform, 0.0f);
    // The cut hold's pass; without it the relief tests its edges as round 8
    GLuint cut = 0;
    if (linkProgram(&cut, DIORAMA_CUT_FRAGMENT_SRC, "diorama cut hold")) {
        ctx->dio.cutProgram = cut;
        ctx->dio.cutCellUniform = glGetUniformLocation(cut, "u_cell");
        ctx->dio.cutGridUniform = glGetUniformLocation(cut, "u_grid");
        ctx->dio.cutGammaUniform = glGetUniformLocation(cut, "u_gamma");
        ctx->dio.cutCutUniform = glGetUniformLocation(cut, "u_cut");
        ctx->dio.cutHoldUniform = glGetUniformLocation(cut, "u_hold");
        ctx->dio.cutSeedUniform = glGetUniformLocation(cut, "u_seed");
        ctx->dio.cutMobUniform = glGetUniformLocation(cut, "u_mob");
        ctx->dio.cutPvUniform = glGetUniformLocation(cut, "u_pv");
        glUseProgram(cut);
        glUniform1i(glGetUniformLocation(cut, "u_depth"), 1);
        glUniform1i(glGetUniformLocation(cut, "u_prev"), 3);
    }
    else {
        LOGEV("diorama: the cut hold's shader would not build, edges are tested as before");
    }
    ctx->dio.flatProgram = flat;
    ctx->dio.flatViewProjUniform = glGetUniformLocation(flat, "u_viewproj");
    ctx->dio.flatModelUniform = glGetUniformLocation(flat, "u_model");
    ctx->dio.flatTexMatrixUniform = glGetUniformLocation(flat, "u_texmatrix");
    ctx->dio.flatModeUniform = glGetUniformLocation(flat, "u_mode");
    ctx->dio.flatAspectUniform = glGetUniformLocation(flat, "u_aspect");
    ctx->dio.flatGradeOnUniform = glGetUniformLocation(flat, "u_gradeOn");
    ctx->dio.flatGradeUniform = glGetUniformLocation(flat, "u_grade");
    ctx->dio.flatColourUniform = glGetUniformLocation(flat, "u_colour");
    ctx->dio.flatScaleUniform = glGetUniformLocation(flat, "u_scale");
    glUseProgram(flat);
    glUniform1i(glGetUniformLocation(flat, "u_texture"), 0);
    glUniform1f(ctx->dio.flatScaleUniform, 1.0f);

    int eyeW;
    int eyeH;
    dioramaWantedEye(ctx, &eyeW, &eyeH);
    if (!makeDioramaTarget(ctx, eyeW, eyeH)) {
        return 0;
    }
    glGenBuffers(1, &ctx->dio.uvBuffer);
    glGenBuffers(1, &ctx->dio.indexBuffer);
    if (ctx->timerSupported) {
        pfnGenQueries(2, ctx->dio.timerQueries);
    }
    ctx->dio.passReady = 1;
    ctx->dio.passFailed = 0;
    LOGEV("diorama pass ready at %dx%d per eye, swapchains alive %d", eyeW, eyeH,
          ctx->swapchainsAlive);
    return 1;
}

// The grid for the map in force, rebuilt only when the long side or the
// map's shape moves. Kept out of the timer query: buffers made inside one
// spoil this driver's samples.
static int dioramaGrid(XrCtx* ctx, int mapW, int mapH) {
    if (ctx->dio.indexCount > 0 && ctx->dio.builtLong == ctx->dio.set.gridLong
            && ctx->dio.builtMapW == mapW && ctx->dio.builtMapH == mapH) {
        return 1;
    }
    int cols, rows;
    dioramaGridFor(ctx->dio.set.gridLong, mapW, mapH, &cols, &rows);
    size_t nv = dioramaVertexCount(cols, rows);
    size_t ni = dioramaIndexCount(cols, rows);
    float* uv = malloc(nv * 2 * sizeof(float));
    uint32_t* idx = malloc(ni * sizeof(uint32_t));
    if (uv == NULL || idx == NULL) {
        free(uv);
        free(idx);
        LOGE("diorama: no memory for a %dx%d grid", cols, rows);
        return ctx->dio.indexCount > 0;
    }
    int64_t t0 = nowNs();
    dioramaFillGrid(cols, rows, uv, idx);
    glBindBuffer(GL_ARRAY_BUFFER, ctx->dio.uvBuffer);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(nv * 2 * sizeof(float)), uv, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ctx->dio.indexBuffer);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(ni * sizeof(uint32_t)), idx,
                 GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    free(uv);
    free(idx);
    ctx->dio.cols = cols;
    ctx->dio.rows = rows;
    ctx->dio.indexCount = (GLsizei)ni;
    ctx->dio.builtLong = ctx->dio.set.gridLong;
    ctx->dio.builtMapW = mapW;
    ctx->dio.builtMapH = mapH;
    LOGEV("diorama grid %dx%d for a %dx%d depth map: %zu vertices, %zu triangles, built in "
          "%.1f ms", cols, rows, mapW, mapH, nv, ni / 3, (nowNs() - t0) / 1e6);
    return 1;
}

static int locateDioramaViews(XrCtx* ctx, XrSpace space) {
    XrViewLocateInfo locateInfo = { XR_TYPE_VIEW_LOCATE_INFO };
    locateInfo.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    locateInfo.displayTime = ctx->predictedDisplayTime;
    locateInfo.space = space;
    XrViewState state = { XR_TYPE_VIEW_STATE };
    XrView views[ROOM_EYES];
    for (int eye = 0; eye < ROOM_EYES; eye++) {
        views[eye].type = XR_TYPE_VIEW;
        views[eye].next = NULL;
    }
    uint32_t count = 0;
    if (XR_FAILED(xrLocateViews(ctx->session, &locateInfo, &state, ROOM_EYES, &count, views))
            || count < ROOM_EYES) {
        return 0;
    }
    XrViewStateFlags needed = XR_VIEW_STATE_ORIENTATION_VALID_BIT
            | XR_VIEW_STATE_POSITION_VALID_BIT;
    if ((state.viewStateFlags & needed) != needed) {
        return 0;
    }
    for (int eye = 0; eye < ROOM_EYES; eye++) {
        ctx->dio.views[eye] = views[eye];
    }
    return 1;
}

static void collectDioramaTimer(XrCtx* ctx) {
    int other = ctx->dio.timerSlot;
    if (!ctx->dio.timerPending[other]) {
        return;
    }
    GLuint ready = 0;
    pfnGetQueryObjectuiv(ctx->dio.timerQueries[other], GL_QUERY_RESULT_AVAILABLE_EXT, &ready);
    if (ready) {
        GLuint64 elapsed = 0;
        pfnGetQueryObjectui64v(ctx->dio.timerQueries[other], GL_QUERY_RESULT_EXT, &elapsed);
        ctx->dio.timerPending[other] = 0;
        ctx->dio.timerPendingFrames[other] = 0;
        if (elapsed > 0 && elapsed < 50000000ull) {
            ctx->dio.gpuTotalNs += (int64_t)elapsed;
            ctx->dio.gpuSamples++;
        }
    }
    else if (++ctx->dio.timerPendingFrames[other] > 90) {
        ctx->dio.timerPending[other] = 0;
        ctx->dio.timerPendingFrames[other] = 0;
        LOGW("diorama: gave up on a GPU timer query that never landed");
    }
}

static const char* anchorName(int anchor) {
    return anchor == DIORAMA_ANCHOR_CAMERA ? "camera" : anchor == DIORAMA_ANCHOR_MIDDLE ? "middle"
            : "back";
}

static const char* backName(int back) {
    return back == DIORAMA_BACK_BLUR ? "blurred" : back == DIORAMA_BACK_DARK ? "dark" : "off";
}

static void sayActive(XrCtx* ctx, int active) {
    if (active == ctx->dio.activeSaid) {
        return;
    }
    ctx->dio.activeSaid = active;
    const DioramaSettings* s = &ctx->dio.set;
    if (active) {
        LOGEV("diorama shown: grid long side %d, relief %.2f widths, screen plane at %.0f%%, "
              "cut %.3f, curve %.2f, backdrop %s, box %.0f%%, sharpen %.0f%%, resolution %.0f%%",
              s->gridLong, s->relief, s->plane * 100.0f, s->cut, s->curve, backName(s->back),
              s->box * 100.0f, s->sharpen * 100.0f, s->density * 100.0f);
        LOGEV("diorama world: %s, perspective %.0f%%, field of view %.0f deg, size plane %.0f%%, "
              "far to near %.1f, anchor %s",
              s->projection == DIORAMA_PROJ_PERSPECTIVE ? "perspective" : "relief",
              s->persp * 100.0f, s->fov, s->size * 100.0f, s->ratio, anchorName(s->anchor));
    }
    else {
        LOGEV("diorama not shown (%s), the screen instead",
              !s->on ? "screen chosen" : ctx->dio.passFailed ? "its pass failed"
              : !ctx->stereoLive ? "3D off" : ctx->stereoWaiting ? "waiting for a map"
              : "no depth model");
    }
}

// FNV-1a over a value's bytes, for the picture's key
static uint64_t keyBytes(uint64_t key, const void* data, size_t size) {
    const unsigned char* p = data;
    for (size_t i = 0; i < size; i++) {
        key = (key ^ p[i]) * 1099511628211ULL;
    }
    return key;
}

// Where the scene stands this frame and how wide: the placed picture moved so
// the scene starts at its distance. scaled are the settings with the range
// mode's share of the relief.
static void placeScene(XrCtx* ctx, DioramaPersp* persp, XrSpace space, XrPosef* pose, float* width,
                       float* height, DioramaSettings* scaled) {
    // Round 11: Abstand and the true size. The width the hold has now sets
    // the relief's share (as the placed width did), the targets follow
    const DioramaSettings* set = &ctx->dio.set;
    int placing = set->distance >= 0.0f;
    float placedW = *width;
    float aspectH = *width > 1e-6f ? *height / *width : 0.5625f;
    float targetW = placing ? dioramaPlaceWidth(placedW, dioramaTrueWidth(persp, nearMetresNow(ctx)),
                                                set->trueScale) : placedW;
    float drawW = placing && ctx->dio.hold.valid ? dioramaHoldWidth(&ctx->dio.hold) : targetW;
    // Round 8: the range mode's share of the relief, for a relief this deep
    // in metres (relief is in widths of the object)
    *scaled = ctx->dio.set;
    scaled->relief *= depthReliefShare(ctx, ctx->dio.set.relief * drawW);
    ctx->dio.reliefNow = scaled->relief;
    Vec3 n = quatRotate(pose->orientation, (Vec3){ 0.0f, 0.0f, 1.0f });
    XrVector3f v = ctx->viewer;
    if (!ctx->viewerValid || space != ctx->localSpace) {
        // Locked to the head, or nothing measured yet: the eyes now
        XrVector3f a = ctx->dio.views[0].pose.position, b = ctx->dio.views[1].pose.position;
        v = (XrVector3f){ 0.5f * (a.x + b.x), 0.5f * (a.y + b.y), 0.5f * (a.z + b.z) };
    }
    float along = (v.x - pose->position.x) * n.x + (v.y - pose->position.y) * n.y
            + (v.z - pose->position.z) * n.z;
    if (placing) {
        float anchorZ = dioramaPerspAnchorZ(persp, scaled->relief, scaled->plane);
        float targetOff = dioramaPlaceOffset(along, set->distance, anchorZ, targetW);
        float dt = ctx->dio.holdTime != 0
                ? (float)(ctx->predictedDisplayTime - ctx->dio.holdTime) / 1e9f : 0.0f;
        ctx->dio.holdTime = ctx->predictedDisplayTime;
        dioramaHoldStep(&ctx->dio.hold, targetOff, targetW, dt, set->follow, 0);
        float off = ctx->dio.hold.off;
        *width = dioramaHoldWidth(&ctx->dio.hold);
        *height = *width * aspectH;
        pose->position.x += n.x * off;
        pose->position.y += n.y * off;
        pose->position.z += n.z * off;
        ctx->dio.placeOff = off;
        ctx->dio.placeEyeM = along - off;
        ctx->dio.placeW = *width;
        // Where the start stands from the eyes this frame
        ctx->dio.placeFrontM = along - off - anchorZ * *width;
        if (!ctx->dio.placeLogged) {
            ctx->dio.placeLogged = 1;
            LOGEV("diorama distance: start held %.2f m from the eyes (now %.2f m), %.2f m wide "
                  "(placed %.2f, true size %.0f%%), moved %.2f m along the picture's facing",
                  set->distance, ctx->dio.placeFrontM, *width, placedW, set->trueScale * 100.0f, off);
        }
    }
    else {
        ctx->dio.hold.valid = 0;
        ctx->dio.holdTime = 0;
        ctx->dio.placeOff = 0.0f;
        ctx->dio.placeEyeM = along;
        ctx->dio.placeW = *width;
    }
}

// Round 18: the flat screen as large and as far as the diorama's scene. Like a
// room (applyRoomPlacement) it takes the placed screen's place while it is on
// and gives it back after, so the pointer, the bar and the grab all have it.
void applyRealScreen(XrCtx* ctx, XrSpace space, int roomOn, float aspect, int reseeded) {
    XrPosef* at = &ctx->screenPose;
    int on = ctx->realSize && !roomOn && ctx->stereoMode == DEPTH_MODE_MODEL && ctx->stereoLive;
    if (!on) {
        if (ctx->real.holding) {
            ctx->real.holding = 0;
            // (a room has put the real screen aside as the placement: it gets the placed one)
            XrPosef* back = ctx->roomHoldingScreen ? &ctx->savedScreenPose : at;
            *back = ctx->real.basePose;
            *(ctx->roomHoldingScreen ? &ctx->savedScreenWidth : &ctx->screenWidth) =
                    ctx->real.baseWidth;
            *(ctx->roomHoldingScreen ? &ctx->savedScreenRadius : &ctx->screenRadius) =
                    ctx->real.baseRadius;
        }
        ctx->real.valid = 0;
        return;
    }
    if (!ctx->real.holding || reseeded) {
        ctx->real.holding = 1;
        ctx->real.basePose = *at;
        ctx->real.baseWidth = ctx->screenWidth;
        ctx->real.baseRadius = ctx->screenRadius;
        ctx->real.hold.valid = 0;
        ctx->real.scale = 0.0f;
    }
    else if (memcmp(at, &ctx->real.put, sizeof(*at)) != 0 || ctx->screenWidth != ctx->real.width) {
        // Moved, turned or resized by a grab, a slider or a recentre since
        // it was put here: the placed screen goes the same way
        Vec3 n = quatRotate(at->orientation, (Vec3){ 0.0f, 0.0f, 1.0f });
        ctx->real.basePose.orientation = at->orientation;
        ctx->real.basePose.position.x = at->position.x - n.x * ctx->real.shift;
        ctx->real.basePose.position.y = at->position.y - n.y * ctx->real.shift;
        ctx->real.basePose.position.z = at->position.z - n.z * ctx->real.shift;
        if (ctx->real.width > 0.01f) {
            float grown = ctx->screenWidth / ctx->real.width;
            ctx->real.baseWidth *= grown;
            ctx->real.baseRadius *= grown;
        }
    }
    if (ctx->grabMode != GRAB_NONE) {
        // In the hand: it stays where the hand has it until it is let go
        ctx->real.width = ctx->screenWidth;
        ctx->real.put = *at;
        return;
    }
    if (!locateDioramaViews(ctx, space)) {
        return;
    }
    DioramaPersp persp;
    dioramaPerspNow(ctx, &persp);
    XrPosef pose = ctx->real.basePose;
    float width = ctx->real.baseWidth;
    float height = width * aspect;
    DioramaSettings scaled;
    placeScene(ctx, &persp, space, &pose, &width, &height, &scaled);
    XrVector3f l = ctx->dio.views[0].pose.position, r = ctx->dio.views[1].pose.position;
    float ipd = sqrtf((l.x - r.x) * (l.x - r.x) + (l.y - r.y) * (l.y - r.y)
                      + (l.z - r.z) * (l.z - r.z));
    RealScreen real;
    if (!dioramaRealScreen(&persp, scaled.relief, scaled.plane, width, ctx->dio.placeEyeM, ipd,
                           &real)) {
        return;
    }
    // The range behind it breathes with the scene. A flat screen must not:
    // a new size is only taken when it is clearly another one, and glided to
    float scale = real.width / ctx->real.baseWidth;
    if (!(ctx->real.scale > 0.0f) || fabsf(scale / ctx->real.scale - 1.0f) > REAL_SCREEN_SLACK
            || fabsf(real.dist / ctx->real.dist - 1.0f) > REAL_SCREEN_SLACK) {
        ctx->real.scale = scale;
        ctx->real.dist = real.dist;
        LOGEV("real size screen: %.2f m wide at %.2f m (placed %.2f m), separation %.4f, "
              "convergence %.2f, eyes %.1f mm apart", real.width, real.dist, ctx->real.baseWidth,
              real.sep, real.conv, ipd * 1000.0f);
    }
    float along = ctx->dio.placeEyeM + ctx->dio.placeOff;
    float dt = ctx->real.time != 0
            ? (float)(ctx->predictedDisplayTime - ctx->real.time) / 1e9f : 0.0f;
    ctx->real.time = ctx->predictedDisplayTime;
    dioramaHoldStep(&ctx->real.hold, along - ctx->real.dist,
                    ctx->real.baseWidth * ctx->real.scale, dt, REAL_SCREEN_GLIDE_S, 0);
    ctx->real.shift = ctx->real.hold.off;
    ctx->real.width = dioramaHoldWidth(&ctx->real.hold);
    Vec3 n = quatRotate(ctx->real.basePose.orientation, (Vec3){ 0.0f, 0.0f, 1.0f });
    *at = ctx->real.basePose;
    at->position.x += n.x * ctx->real.shift;
    at->position.y += n.y * ctx->real.shift;
    at->position.z += n.z * ctx->real.shift;
    ctx->real.put = *at;
    ctx->screenWidth = ctx->real.width;
    ctx->screenRadius = ctx->real.baseRadius * ctx->real.width / ctx->real.baseWidth;
    if (!ctx->real.valid || fabsf(real.sep - ctx->real.sep) > 0.0004f
            || fabsf(real.conv - ctx->real.conv) > 0.01f) {
        // A picture standing still is warped again for the new depth
        ctx->real.sep = real.sep;
        ctx->real.conv = real.conv;
        ctx->real.valid = 1;
        ctx->warpRedraw = 1;
    }
}

void renderDiorama(XrCtx* ctx, const float* texMatrix, XrSpace space, XrPosef pose,
                   float width, float height) {
    if (ctx->dio.passReady && ctx->timerSupported) {
        collectDioramaTimer(ctx);
    }
    int wanted = dioramaWanted(ctx);
    ctx->dio.rendered = 0;
    ctx->dio.active = 0;
    if (!wanted || !initDioramaPass(ctx)) {
        sayActive(ctx, 0);
        return;
    }
    if (!locateDioramaViews(ctx, space)) {
        return;
    }
    // Round 18: a screen locked to the head has its diorama in the head's own
    // space, eyes, layer and all, so it stands as still before them as the
    // screen does instead of following a frame behind
    if (space != ctx->dio.space) {
        ctx->dio.space = space;
        ctx->dio.faceValid = 0;
        ctx->dio.heldValid[0] = ctx->dio.heldValid[1] = 0;
        ctx->dio.shown.valid = 0;
    }
    int read = ctx->depthReadIndex;
    int mapW = ctx->depthSlotW[read];
    int mapH = ctx->depthSlotH[read];
    if (!dioramaGrid(ctx, mapW, mapH)) {
        return;
    }
    growDioramaTarget(ctx);
    if (!ctx->dio.passReady) {
        return;
    }
    if (ctx->dioStallKnob > 0 && ++ctx->dioStallFrame >= 30) {
        // Round 15's proof by doing: every thirtieth frame made late on
        // purpose by this many ms. As a projection the diorama then pulsed
        // at that beat and for that long, as quads it did not.
        struct timespec nap = { 0, (long)ctx->dioStallKnob * 1000000L };
        nanosleep(&nap, NULL);
        ctx->dioStallFrame = 0;
    }
    int64_t drawStartNs = nowNs();
    // Round 15's knob for telling the app's part of a pulse from the
    // compositor's: no third picture inside 1.7 refreshes (1), or one picture
    // drawn and handed in again from then on (2). The pulse stayed with both,
    // so it is not in what is drawn.
    if (ctx->dioThinKnob != 0 && ctx->dio.drawnChain == ctx->dio.swapchain
            && ctx->dio.swapchain != XR_NULL_HANDLE && ctx->displayPeriodNs > 0
            && (drawStartNs - ctx->dio.drawNs[1] < ctx->displayPeriodNs * 17 / 10
                || ctx->dioThinKnob == 2)) {
        ctx->dio.thinned++;
        ctx->dio.logThinned++;
        ctx->dio.rendered = 1;
        ctx->dio.active = 1;
        return;
    }
    // Round 10: the perspective and anchor this frame
    DioramaPersp* persp = &ctx->dio.persp;
    dioramaPerspNow(ctx, persp);
    DioramaSettings scaled;
    placeScene(ctx, persp, space, &pose, &width, &height, &scaled);
    const DioramaSettings* s = &scaled;
    float backScale = dioramaPerspBackScale(persp);
    float frontScale = dioramaPerspFrontScale(persp);
    float model[16];
    dioramaModelMatrix(pose, width, height, model);
    // The part of each eye's view the object takes, and the pixels for it
    float zBack = dioramaPerspBackZ(persp, s->relief, s->plane) - DIORAMA_BACK_GAP;
    float zFront = dioramaPerspFrontZ(persp, s->relief, s->plane);
    // The tight view round the box as it is drawn: with the perspective a
    // frustum, the far face backScale wide and the nearest frontScale. Round
    // 15/16 widened the whole box by backScale, the nearest face too, so the
    // view and the pixels followed the far plane and the nearest face (the
    // stream's whole width) got 1/backScale of the pixels asked for.
    const DioramaBox box = dioramaBoxOf(zBack, backScale, zFront, frontScale);
    int legacyW, legacyH;
    worldEyeSize(ctx, &legacyW, &legacyH);
    // Round 9: the eye size asked for, which the diorama's cap of twice the
    // display's density reads as the display
    int display = ctx->eyeTargetW > 0 ? ctx->eyeTargetW
            : ctx->recommendedEyeWidth > 0 ? ctx->recommendedEyeWidth : legacyW;
    // Round 15: the frame the layer is drawn in, held (xr_diorama.h). The
    // orientation first, one for both eyes, from between them at the middle
    // of the box.
    int layerMode = ctx->dioLayerKnob;
    if (layerMode != ctx->dio.heldMode) {
        ctx->dio.heldMode = layerMode;
        ctx->dio.faceValid = 0;
        ctx->dio.heldValid[0] = ctx->dio.heldValid[1] = 0;
    }
    int facing = (layerMode == 0 || layerMode == 4) && s->density > 0.0f;
    if (facing) {
        XrVector3f a = ctx->dio.views[0].pose.position, b = ctx->dio.views[1].pose.position;
        XrVector3f mid = { 0.5f * (a.x + b.x), 0.5f * (a.y + b.y), 0.5f * (a.z + b.z) };
        float zMid = 0.5f * (zBack + zFront);
        XrVector3f centre = { model[8] * zMid + model[12], model[9] * zMid + model[13],
                              model[10] * zMid + model[14] };
        if (!ctx->dio.faceValid
                || !dioramaFacingHolds(ctx->dio.faceQ, mid, centre, DIORAMA_FACE_SLACK)) {
            ctx->dio.faceQ = dioramaFacing(mid, centre,
                                           (XrVector3f){ model[4], model[5], model[6] },
                                           (XrVector3f){ model[0], model[1], model[2] });
            ctx->dio.faceValid = 1;
            ctx->dio.heldValid[0] = ctx->dio.heldValid[1] = 0;
        }
        // A corner of the box behind either eye in that frame, and the frame
        // is the eye's own again for this picture
        const XrFovf wide = { -DIORAMA_FACE_HALF_FOV, DIORAMA_FACE_HALF_FOV,
                              DIORAMA_FACE_HALF_FOV, -DIORAMA_FACE_HALF_FOV };
        for (int eye = 0; eye < ROOM_EYES && facing; eye++) {
            XrPosef p = { ctx->dio.faceQ, ctx->dio.views[eye].pose.position };
            XrFovf probe;
            facing = dioramaTightFovBox(model, p, wide, &box, DIORAMA_FOV_MARGIN_OUT, &probe);
        }
        if (!facing) {
            ctx->dio.faceValid = 0;
            ctx->dio.heldValid[0] = ctx->dio.heldValid[1] = 0;
        }
    }
    int holding = facing || (layerMode == 3 && s->density > 0.0f);
    for (int eye = 0; eye < ROOM_EYES; eye++) {
        XrFovf view = ctx->dio.views[eye].fov;
        XrPosef drawPose = ctx->dio.views[eye].pose;
        XrFovf bounds = view;
        if (facing) {
            drawPose.orientation = ctx->dio.faceQ;
            bounds = (XrFovf){ -DIORAMA_FACE_HALF_FOV, DIORAMA_FACE_HALF_FOV,
                               DIORAMA_FACE_HALF_FOV, -DIORAMA_FACE_HALF_FOV };
        }
        XrFovf fov = view;
        int rw, rh;
        XrFovf inner, outer;
        if (holding && dioramaTightFovBox(model, drawPose, bounds, &box, DIORAMA_FOV_MARGIN_IN,
                                          &inner)
                && dioramaTightFovBox(model, drawPose, bounds, &box, DIORAMA_FOV_MARGIN_OUT,
                                      &outer)) {
            int refit = !ctx->dio.heldValid[eye]
                    || !dioramaFovHolds(ctx->dio.heldFov[eye], inner, outer)
                    || ctx->dio.heldW[eye] > ctx->dio.eyeW || ctx->dio.heldH[eye] > ctx->dio.eyeH;
            if (refit) {
                dioramaTightFovBox(model, drawPose, bounds, &box, DIORAMA_FOV_MARGIN_FIT, &fov);
                ctx->dio.heldFov[eye] = fov;
                ctx->dio.heldPlane[eye] = dioramaBoxPlaneBox(model, drawPose, &box);
                ctx->dio.heldValid[eye] = 1;
                ctx->dio.refits++;
                ctx->dio.logRefits++;
            }
            fov = ctx->dio.heldFov[eye];
            // Round 17: the pixels for the held view worked out every
            // picture, from the nearest face's own width, and the held
            // rectangle taken anew as soon as they differ by more than a
            // sway's worth: a new stream size, resolution or eye buffer
            // shows at once instead of with the next refit
            float objTanW = dioramaPictureTanW(model, drawPose, &box);
            if (!(objTanW > 1e-4f)) {
                objTanW = (tanf(fov.angleRight) - tanf(fov.angleLeft))
                        / (1.0f + 2.0f * DIORAMA_FOV_MARGIN_FIT);
            }
            dioramaRenderSize(fov, view, display, objTanW, ctx->videoWidth, s->density,
                              DIORAMA_MAX_SUPER, ctx->dio.eyeW, ctx->dio.eyeH, &rw, &rh);
            if (refit || !dioramaHeldSizeHolds(ctx->dio.heldW[eye], ctx->dio.heldH[eye], rw, rh)) {
                ctx->dio.heldW[eye] = rw;
                ctx->dio.heldH[eye] = rh;
            }
            rw = ctx->dio.heldW[eye];
            rh = ctx->dio.heldH[eye];
            // And the plane the quad hangs at, as the box's depth changes
            float planeNow = dioramaBoxPlaneBox(model, drawPose, &box);
            if (!dioramaPlaneHolds(ctx->dio.heldPlane[eye], planeNow)) {
                ctx->dio.heldPlane[eye] = planeNow;
            }
        }
        else {
            ctx->dio.heldValid[eye] = 0;
            int tight = layerMode != 2 && s->density > 0.0f
                    && dioramaTightFovBox(model, drawPose, bounds, &box, DIORAMA_FOV_MARGIN, &fov);
            if (tight) {
                float objTanW = dioramaPictureTanW(model, drawPose, &box);
                if (!(objTanW > 1e-4f)) {
                    objTanW = (tanf(fov.angleRight) - tanf(fov.angleLeft))
                            / (1.0f + 2.0f * DIORAMA_FOV_MARGIN);
                }
                dioramaRenderSize(fov, view, display, objTanW, ctx->videoWidth, s->density,
                                  DIORAMA_MAX_SUPER, ctx->dio.eyeW, ctx->dio.eyeH, &rw, &rh);
            }
            else {
                fov = view;
                rw = legacyW < ctx->dio.eyeW ? legacyW : ctx->dio.eyeW;
                rh = legacyH < ctx->dio.eyeH ? legacyH : ctx->dio.eyeH;
            }
        }
        ctx->dio.drawPose[eye] = drawPose;
        ctx->dio.fov[eye] = fov;
        ctx->dio.rectW[eye] = rw;
        ctx->dio.rectH[eye] = rh;
    }
    // The layer as a quad an eye, hung in the room where the box is: the
    // picture just as the projection would show it from where it was drawn,
    // and placed by the compositor itself every refresh like the screen is.
    // Round 17: only with each eye clearly in front of its quad
    // (dioramaQuadClear), else a projection for both.
    int quads = facing && layerMode == 0 && ctx->dio.heldValid[0] && ctx->dio.heldValid[1]
            && ctx->dio.heldPlane[0] > 0.0f && ctx->dio.heldPlane[1] > 0.0f;
    for (int eye = 0; eye < ROOM_EYES && quads; eye++) {
        dioramaQuadFor(ctx->dio.drawPose[eye], ctx->dio.fov[eye], ctx->dio.heldPlane[eye],
                       &ctx->dio.quadPose[eye], &ctx->dio.quadW[eye], &ctx->dio.quadH[eye]);
        quads = dioramaQuadClear(ctx->dio.quadPose[eye], ctx->dio.views[eye].pose.position,
                                 ctx->dio.heldPlane[eye]);
    }
    if (quads != ctx->dio.asQuads) {
        ctx->dio.logSwitches++;
    }
    ctx->dio.asQuads = quads;
    // What the nearest face gets of the stream's width in the left eye's
    // picture, for the log
    {
        float tanW = tanf(ctx->dio.fov[0].angleRight) - tanf(ctx->dio.fov[0].angleLeft);
        float faceTanW = dioramaPictureTanW(model, ctx->dio.drawPose[0], &box);
        ctx->dio.frontPx = tanW > 1e-4f && faceTanW > 1e-4f
                ? (float)ctx->dio.rectW[0] * faceTanW / tanW : 0.0f;
    }

    if (ctx->dioLogKnob) {
        // Round 15: everything this picture is drawn from, against the last
        // one's. A line for what differs, and one for a frame that came late.
        static const char* const NAMES[] = {
            "poseX", "poseY", "poseZ", "width", "height", "holdOff", "relief", "plane", "mob0",
            "mob1", "mob2", "mob3", "capR", "farR", "frontR", "refR", "tanW", "strength", "gap",
            "zBack", "zFront", "backScale", "slot", "mapW", "mapH", "upsampled", "rampT",
            "tex0", "tex5", "tex12", "tex13", "fovL0", "fovR0", "fovU0", "fovD0", "rectW0",
            "rectH0", "fovL1", "fovR1", "rectW1", "faceX", "faceY", "faceZ", "faceW", "cut",
            "filter", "upsampleRuns",
        };
        float now[] = {
            pose.position.x, pose.position.y, pose.position.z, width, height, ctx->dio.placeOff,
            s->relief, s->plane, persp->mob[0], persp->mob[1], persp->mob[2], persp->mob[3],
            persp->capR, persp->farR, persp->frontR, persp->refR, persp->tanW, persp->strength,
            persp->gap, zBack, zFront, backScale, (float)read, (float)mapW, (float)mapH,
            (float)(ctx->upsampleEnabled && ctx->upsampleTexture != 0), ctx->depthRampT,
            texMatrix[0], texMatrix[5], texMatrix[12], texMatrix[13],
            ctx->dio.fov[0].angleLeft, ctx->dio.fov[0].angleRight, ctx->dio.fov[0].angleUp,
            ctx->dio.fov[0].angleDown, (float)ctx->dio.rectW[0], (float)ctx->dio.rectH[0],
            ctx->dio.fov[1].angleLeft, ctx->dio.fov[1].angleRight, (float)ctx->dio.rectW[1],
            ctx->dio.drawPose[0].orientation.x, ctx->dio.drawPose[0].orientation.y,
            ctx->dio.drawPose[0].orientation.z, ctx->dio.drawPose[0].orientation.w, s->cut,
            s->filter, (float)ctx->upsampleRuns,
        };
        int count = (int)(sizeof(now) / sizeof(now[0]));
        char said[900];
        int n = 0;
        said[0] = '\0';
        if (ctx->dioLogCount == count) {
            for (int i = 0; i < count && n < (int)sizeof(said) - 60; i++) {
                float was = ctx->dioLogWas[i];
                if (fabsf(now[i] - was) > 1e-6f * fmaxf(1.0f, fabsf(was))) {
                    n += snprintf(said + n, sizeof(said) - (size_t)n, " %s %.6g->%.6g", NAMES[i],
                                  was, now[i]);
                }
            }
        }
        float gapMs = ctx->dioLogNs != 0 ? (float)(drawStartNs - ctx->dioLogNs) / 1e6f : 0.0f;
        float periodMs = (float)ctx->displayPeriodNs / 1e6f;
        int late = periodMs > 0.0f && gapMs > 1.6f * periodMs;
        if (late) {
            ctx->dioLogBurst = 8;
        }
        if (n > 0 || late || ctx->dioLogBurst > 0) {
            // The left eye's place in mm against where the log began, the step
            // of the predicted display time in refreshes, and how far ahead of
            // now that time is
            XrVector3f e = ctx->dio.views[0].pose.position;
            if (ctx->dioLogFrame == 0 || ctx->dioLogEyeSet == 0) {
                ctx->dioLogEye0 = e;
                ctx->dioLogEyeSet = 1;
            }
            double stepR = ctx->dioLogTime != 0 && ctx->displayPeriodNs > 0
                    ? (double)(ctx->predictedDisplayTime - ctx->dioLogTime)
                      / (double)ctx->displayPeriodNs : 0.0;
            LOGI("dio %ld gap %.1f ms, time step %.2f refreshes, eye %.2f %.2f %.2f mm:%s",
                 ctx->dioLogFrame, gapMs, stepR, (e.x - ctx->dioLogEye0.x) * 1000.0f,
                 (e.y - ctx->dioLogEye0.y) * 1000.0f, (e.z - ctx->dioLogEye0.z) * 1000.0f,
                 n > 0 ? said : " nothing changed");
            if (ctx->dioLogBurst > 0) {
                ctx->dioLogBurst--;
            }
        }
        ctx->dioLogTime = ctx->predictedDisplayTime;
        memcpy(ctx->dioLogWas, now, sizeof(now));
        ctx->dioLogCount = count;
        ctx->dioLogNs = drawStartNs;
        ctx->dioLogFrame++;
    }

    // Round 16: whether the last picture does for this refresh as well
    // (xr_diorama.h). Everything this picture would be drawn from but where
    // the eyes are, hashed; the stream's picture and the depth map only
    // change in a frame that draws them anew.
    uint64_t key = 1469598103934665603ULL;
    #define KEY(v) key = keyBytes(key, &(v), sizeof(v))
    KEY(pose); KEY(width); KEY(height); KEY(scaled); KEY(*persp); KEY(zBack); KEY(zFront);
    KEY(backScale); KEY(read); KEY(mapW); KEY(mapH); KEY(ctx->depthRampT); KEY(ctx->videoDraws);
    KEY(ctx->upsampleEnabled); KEY(ctx->upsampleTexture); KEY(ctx->dio.fov); KEY(ctx->dio.rectW);
    KEY(ctx->dio.rectH); KEY(ctx->dio.asQuads); KEY(ctx->dio.heldPlane); KEY(ctx->dio.faceQ);
    KEY(ctx->dio.cols); KEY(ctx->dio.rows); KEY(ctx->dio.eyeW); KEY(ctx->dio.eyeH);
    KEY(ctx->videoWidth); KEY(ctx->videoHeight); KEY(ctx->gradeOn); KEY(ctx->grade);
    KEY(ctx->tune[TUNE_CUT_HOLD]); KEY(ctx->dio.swapchain); KEY(layerMode);
    key = keyBytes(key, texMatrix, 16 * sizeof(float));
    for (int eye = 0; eye < ROOM_EYES; eye++) {
        KEY(ctx->dio.drawPose[eye].orientation);
    }
    #undef KEY
    int everyRefresh = ctx->dioRateKnob == 1 || (ctx->dioRateKnob == 0 && ctx->dio.everyRefresh);
    // And the eyes still where the last picture was drawn from, near enough
    // that no point of the box is off by more than a fraction of a pixel
    int eyesRest = ctx->dio.shown.valid;
    for (int eye = 0; eye < ROOM_EYES && eyesRest; eye++) {
        float spread = dioramaBoxSpreadBox(model, ctx->dio.drawPose[eye], &box);
        float tanW = tanf(ctx->dio.fov[eye].angleRight) - tanf(ctx->dio.fov[eye].angleLeft);
        eyesRest = spread > 0.0f && tanW > 1e-4f
                && dioramaAgainError(ctx->dio.drawPose[eye].position,
                                     ctx->dio.shown.drawPose[eye].position, spread,
                                     (float)ctx->dio.rectW[eye] / tanW) <= DIORAMA_AGAIN_MAX_PX;
    }
    if (!everyRefresh && eyesRest && ctx->dio.shown.key == key
            && ctx->dio.drawnChain == ctx->dio.swapchain && !ctx->captureRequested
            && dioramaShowAgain(ctx->predictedDisplayTime - ctx->dio.shown.displayTime,
                                ctx->displayPeriodNs)) {
        // The layer as the picture in the swapchain was drawn, not as this
        // frame's eyes would have had it
        memcpy(ctx->dio.drawPose, ctx->dio.shown.drawPose, sizeof(ctx->dio.drawPose));
        memcpy(ctx->dio.fov, ctx->dio.shown.fov, sizeof(ctx->dio.fov));
        memcpy(ctx->dio.rectW, ctx->dio.shown.rectW, sizeof(ctx->dio.rectW));
        memcpy(ctx->dio.rectH, ctx->dio.shown.rectH, sizeof(ctx->dio.rectH));
        memcpy(ctx->dio.quadPose, ctx->dio.shown.quadPose, sizeof(ctx->dio.quadPose));
        memcpy(ctx->dio.quadW, ctx->dio.shown.quadW, sizeof(ctx->dio.quadW));
        memcpy(ctx->dio.quadH, ctx->dio.shown.quadH, sizeof(ctx->dio.quadH));
        ctx->dio.asQuads = ctx->dio.shown.asQuads;
        ctx->dio.again++;
        ctx->dio.logAgain++;
        ctx->dio.rendered = 1;
        ctx->dio.active = 1;
        return;
    }
    ctx->dio.shown.valid = 0;

    uint32_t index = 0;
    XrSwapchainImageAcquireInfo acquire = { XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
    if (!checkXr(xrAcquireSwapchainImage(ctx->dio.swapchain, &acquire, &index),
                 "acquire diorama image")) {
        return;
    }
    XrSwapchainImageWaitInfo wait = { XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
    wait.timeout = XR_INFINITE_DURATION;
    xrWaitSwapchainImage(ctx->dio.swapchain, &wait);

    int timing = ctx->timerSupported && !ctx->captureRequested
            && !ctx->dio.timerPending[ctx->dio.timerSlot];
    if (timing) {
        pfnBeginQuery(GL_TIME_ELAPSED_EXT, ctx->dio.timerQueries[ctx->dio.timerSlot]);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, ctx->dio.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           ctx->dio.images[index].image, 0);
    if (ctx->srgbWriteControl) {
        glDisable(GL_FRAMEBUFFER_SRGB_EXT);
    }
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClearDepthf(1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisableVertexAttribArray(1);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, ctx->oesTexture);
    glActiveTexture(GL_TEXTURE1);
    waitForDepthSlot(ctx);
    int snapped = ctx->upsampleEnabled && ctx->upsampleTexture != 0;
    glBindTexture(GL_TEXTURE_2D, snapped ? ctx->upsampleTexture : ctx->depthTextures[read]);
    glActiveTexture(GL_TEXTURE0);

    float gamma = dioramaGamma(s->curve);
    // Round 9: the cut flags with their hysteresis, before the eyes, then the
    // eyes' framebuffer back
    int held = runCutHold(ctx, s, gamma, (float)ctx->tune[TUNE_CUT_HOLD] / 100.0f);
    if (held) {
        glBindFramebuffer(GL_FRAMEBUFFER, ctx->dio.fbo);
        glEnable(GL_DEPTH_TEST);
    }
    // Round 10: the box is the scene's own frustum, the far plane to the
    // nearest point (a cuboid for the relief), the anchor's room left open
    float lines[72];
    dioramaFrustumLines(dioramaPerspBackZ(persp, s->relief, s->plane), backScale, zFront,
                        dioramaPerspFrontScale(persp), lines);
    // The backdrop on the far plane, which moves back with the farthest depth
    // as the screen plane moves forward through the relief, as large as it
    const float hb = 0.5f * backScale;
    const float BACK[12] = {
        -hb, -hb, zBack, hb, -hb, zBack,
        -hb, hb, zBack, hb, hb, zBack
    };
    float texelX = ctx->videoWidth > 0 ? 1.0f / (float)ctx->videoWidth : 0.0f;
    float texelY = ctx->videoHeight > 0 ? 1.0f / (float)ctx->videoHeight : 0.0f;

    for (int eye = 0; eye < ROOM_EYES; eye++) {
        glViewport(eye * ctx->dio.eyeW, 0, ctx->dio.rectW[eye], ctx->dio.rectH[eye]);
        float proj[16];
        float view[16];
        float viewProj[16];
        projectionFromFov(proj, ctx->dio.fov[eye], ROOM_NEAR_M, DIORAMA_FAR_M);
        viewFromPose(view, ctx->dio.drawPose[eye]);
        matMul(viewProj, proj, view);

        // The relief, from the grid in its buffers
        glUseProgram(ctx->dio.program);
        glUniformMatrix4fv(ctx->dio.viewProjUniform, 1, GL_FALSE, viewProj);
        glUniformMatrix4fv(ctx->dio.modelUniform, 1, GL_FALSE, model);
        glUniformMatrix4fv(ctx->dio.texMatrixUniform, 1, GL_FALSE, texMatrix);
        glUniform2f(ctx->dio.cellUniform, 1.0f / (float)(ctx->dio.cols - 1),
                    1.0f / (float)(ctx->dio.rows - 1));
        glUniform1f(ctx->dio.gammaUniform, gamma);
        glUniform1f(ctx->dio.reliefUniform, s->relief);
        glUniform1f(ctx->dio.cutUniform, s->cut);
        glUniform1f(ctx->dio.planeUniform, s->plane);
        glUniform1f(ctx->dio.sharpenUniform, s->sharpen);
        glUniform2f(ctx->dio.texelUniform, texelX, texelY);
        glUniform1f(ctx->dio.holdUniform, held ? 1.0f : 0.0f);
        glUniform2f(ctx->dio.gridUniform, (float)ctx->dio.cols, (float)ctx->dio.rows);
        setPerspUniforms(persp, ctx->dio.mobUniform, ctx->dio.pvUniform);
        glUniform4f(ctx->dio.pfUniform, persp->refR, 1.0f / (persp->tanW * persp->refR),
                    persp->farR - s->plane * (persp->farR - persp->frontR), s->filter);
        setGradeUniforms(ctx, ctx->dio.gradeOnUniform, ctx->dio.gradeUniform, ctx->gradeOn);
        glBindBuffer(GL_ARRAY_BUFFER, ctx->dio.uvBuffer);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ctx->dio.indexBuffer);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, (const void*)0);
        glEnableVertexAttribArray(0);
        glDrawElements(GL_TRIANGLES, ctx->dio.indexCount, GL_UNSIGNED_INT, (const void*)0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);

        // Then what is behind it, after, so the depth test leaves it only
        // where the relief was cut; then the box's edges
        if (s->back != DIORAMA_BACK_OFF || s->box > 0.0f) {
            glUseProgram(ctx->dio.flatProgram);
            glUniformMatrix4fv(ctx->dio.flatViewProjUniform, 1, GL_FALSE, viewProj);
            glUniformMatrix4fv(ctx->dio.flatModelUniform, 1, GL_FALSE, model);
            glUniformMatrix4fv(ctx->dio.flatTexMatrixUniform, 1, GL_FALSE, texMatrix);
            glUniform1f(ctx->dio.flatAspectUniform, height > 0.0f ? width / height : 1.0f);
            setGradeUniforms(ctx, ctx->dio.flatGradeOnUniform, ctx->dio.flatGradeUniform,
                             ctx->gradeOn);
            if (s->back != DIORAMA_BACK_OFF) {
                glUniform1i(ctx->dio.flatModeUniform, s->back);
                glUniform1f(ctx->dio.flatScaleUniform, backScale);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, BACK);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                glUniform1f(ctx->dio.flatScaleUniform, 1.0f);
            }
            if (s->box > 0.0f) {
                // Premultiplied over what is drawn, the layer's own blend
                glUniform1i(ctx->dio.flatModeUniform, 3);
                glUniform4f(ctx->dio.flatColourUniform, 0.9f, 0.92f, 0.96f, s->box);
                glEnable(GL_BLEND);
                glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                glDepthMask(GL_FALSE);
                glLineWidth((float)s->boxWidth);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, lines);
                glDrawArrays(GL_LINES, 0, 24);
                glDepthMask(GL_TRUE);
                glDisable(GL_BLEND);
            }
        }
    }

    if (timing) {
        pfnEndQuery(GL_TIME_ELAPSED_EXT);
        ctx->dio.timerPending[ctx->dio.timerSlot] = 1;
        ctx->dio.timerPendingFrames[ctx->dio.timerSlot] = 0;
        ctx->dio.timerSlot = 1 - ctx->dio.timerSlot;
    }

    // Handed back as the other passes expect to find it: no buffers bound,
    // the first two attribute arrays on, unit 0 active
    glDisable(GL_DEPTH_TEST);
    glEnableVertexAttribArray(1);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    XrSwapchainImageReleaseInfo release = { XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO };
    xrReleaseSwapchainImage(ctx->dio.swapchain, &release);
    ctx->dio.drawNs[1] = ctx->dio.drawNs[0];
    ctx->dio.drawNs[0] = drawStartNs;
    ctx->dio.drawnChain = ctx->dio.swapchain;
    ctx->dio.shown.key = key;
    ctx->dio.shown.displayTime = ctx->predictedDisplayTime;
    memcpy(ctx->dio.shown.drawPose, ctx->dio.drawPose, sizeof(ctx->dio.drawPose));
    memcpy(ctx->dio.shown.fov, ctx->dio.fov, sizeof(ctx->dio.fov));
    memcpy(ctx->dio.shown.rectW, ctx->dio.rectW, sizeof(ctx->dio.rectW));
    memcpy(ctx->dio.shown.rectH, ctx->dio.rectH, sizeof(ctx->dio.rectH));
    memcpy(ctx->dio.shown.quadPose, ctx->dio.quadPose, sizeof(ctx->dio.quadPose));
    memcpy(ctx->dio.shown.quadW, ctx->dio.quadW, sizeof(ctx->dio.quadW));
    memcpy(ctx->dio.shown.quadH, ctx->dio.quadH, sizeof(ctx->dio.quadH));
    ctx->dio.shown.asQuads = ctx->dio.asQuads;
    ctx->dio.shown.valid = 1;
    ctx->dio.drawn++;
    ctx->dio.logDrawn++;
    if (ctx->dio.asQuads) {
        ctx->dio.logQuadPics++;
    }
    ctx->dio.rendered = 1;
    ctx->dio.active = 1;
    sayActive(ctx, 1);
}

void releaseDiorama(XrCtx* ctx) {
    destroyArtSwapchain(ctx, &ctx->dio.swapchain, &ctx->dio.images);
}

// The stats line, or null while the screen shows: the grid, its triangles,
// the pass's GPU time since the last call, and the values in force
JNIEXPORT jstring JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeGetDioramaLine(JNIEnv* env, jobject thiz,
                                                                 jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || ctx->stereoMode != DEPTH_MODE_MODEL) {
        return NULL;
    }
    // Round 8: the range mode's line ahead of the view's own
    char range[2600] = "";
    if (ctx->rangeOutValid) {
        RangeParams rp;
        rangeParamsFromTune(ctx->tune, (float)ctx->rangeTauMs / 1000.0f, &rp);
        RangeOut o = ctx->rangeOut;
        float share = ctx->dio.set.on && ctx->dio.set.relief > 0.0f
                ? ctx->dio.reliefNow / ctx->dio.set.relief
                : depthReliefShare(ctx, ctx->dio.set.relief * ctx->rangeScreenWidth);
        rangeDescribe(&o, &rp, share, range, sizeof(range));
        size_t n = strlen(range);
        snprintf(range + n, sizeof(range) - n, ", %.1f ms\n", ctx->rangeMs);
    }
    // Round 9: the Steady page's line, both views
    {
        size_t n = strlen(range);
        snprintf(range + n, sizeof(range) - n,
                 "Steady: filter %d%% (%.1f ms, %.0f%% passed on colour), cut hold %d%%, "
                 "ramp %d%% (now %.0f%%, maps %.0f ms apart), range lock %d%%; eye buffers "
                 "%dx%d (recommended %dx%d)\n"
                 "Jitter probe: input moved %.2f levels a channel, %.1f%% of texels past %d; "
                 "hold %d let %.1f%% through; model moved %.3f%% of the range; grid "
                 "prefilter %d%%\n",
                 ctx->tune[TUNE_STEADY], ctx->steadyMs, ctx->steadyPassShare * 100.0f,
                 ctx->tune[TUNE_CUT_HOLD],
                 ctx->dio.set.on ? ctx->tune[TUNE_MESH_RAMP] : ctx->tune[TUNE_SCREEN_RAMP],
                 ctx->depthRampT * 100.0f, ctx->depthPeriodS * 1000.0f, ctx->tune[TUNE_RANGE_LOCK],
                 ctx->eyeTargetW, ctx->eyeTargetH, ctx->recommendedEyeWidth,
                 ctx->recommendedEyeHeight, ctx->probeInLevels, ctx->probeInOver * 100.0f,
                 ctx->tune[TUNE_INPUT_HOLD] > 0 ? ctx->tune[TUNE_INPUT_HOLD] : 2,
                 ctx->tune[TUNE_INPUT_HOLD], ctx->probeTaken * 100.0f, ctx->probeRaw * 100.0f,
                 ctx->tune[TUNE_GRID_FILTER]);
        // Round 13: the frame pacing, which the diorama shows as a pulse with
        // every map when frames miss the display around a model run
        n = strlen(range);
        snprintf(range + n, sizeof(range) - n,
                 "Pacing: %ld of %ld refreshes missed (%ld within %d ms of a depth capture), "
                 "longest run %ld; %ld maps taken, %ld frames waited for an upload; GPU priority "
                 "%s (frame %s, model's OpenCL %s)\n",
                 ctx->paceMissed, ctx->paceFrames + ctx->paceMissed, ctx->paceMissedNearMap,
                 (int)(DEPTH_PACE_WINDOW_NS / 1000000), ctx->paceWorstRun, ctx->paceAdopted,
                 ctx->paceAdoptWaits, gpuPriorityName(ctx->gpuPriorityMode),
                 eglPriorityName(ctx->framePriorityGot),
                 getenv("MOONLIGHT_CL_PRIORITY_GOT") != NULL ? getenv("MOONLIGHT_CL_PRIORITY_GOT")
                 : "not asked yet");
        ctx->paceMissed = 0;
        ctx->paceWorstRun = 0;
        ctx->paceMissedNearMap = 0;
        ctx->paceFrames = 0;
        ctx->paceAdopted = 0;
        ctx->paceAdoptWaits = 0;
        // Round 14: what moved with the last maps, and the pulse test
        n = strlen(range);
        pulseLines(ctx, range + n, sizeof(range) - n);
    }
    if (!ctx->dio.set.on) {
        // The screen view: only the Diorama tab's depth filters, which run
        // for it too
        char depth[200];
        snprintf(depth, sizeof(depth),
                 "Depth filters: %.1f ms a map, %s, %.1f%% of texels moving, %ld maps kept "
                 "still", ctx->depthFilterMs,
                 ctx->depthStill.frozen ? "frozen (still picture)" : "live",
                 ctx->depthMovingShare * 100.0f, ctx->depthFrozenMaps);
        char both[2900];
        snprintf(both, sizeof(both), "%s%s", range, depth);
        return (*env)->NewStringUTF(env, both);
    }
    if (ctx->dio.gpuSamples > 0) {
        ctx->dio.gpuMs = (float)(ctx->dio.gpuTotalNs / (double)ctx->dio.gpuSamples / 1e6);
        ctx->dio.gpuTotalNs = 0;
        ctx->dio.gpuSamples = 0;
    }
    char line[1100];
    const DioramaSettings* s = &ctx->dio.set;
    if (!ctx->dio.active) {
        snprintf(line, sizeof(line), "Diorama: not shown (%s)",
                 ctx->dio.passFailed ? "pass failed, screen instead"
                 : !ctx->stereoLive ? "3D off" : "waiting for depth");
    }
    else {
        // Round 10: the World page in force: what the perspective made of
        // the scene (far over near, the nearest point's size against the
        // placed picture) and whether the anchor had metres to act on
        const DioramaPersp* p = &ctx->dio.persp;
        char world[400];
        if (p->strength > 0.0f) {
            snprintf(world, sizeof(world),
                     "World: perspective %.0f%%, fov %.0f, far/near %.2f, near size %.0f%%, far "
                     "size %.0f%%, anchor %s%s", p->strength * 100.0f, s->fov, p->farR,
                     dioramaPerspFrontScale(p) * 100.0f, dioramaPerspBackScale(p) * 100.0f,
                     anchorName(s->anchor), p->metric ? "" : " (needs Learned, back used)");
        }
        else {
            snprintf(world, sizeof(world), "World: relief, anchor %s%s", anchorName(s->anchor),
                     p->metric ? "" : " (needs Learned, back used)");
        }
        // Round 11: Abstand and the controls
        size_t wn = strlen(world);
        if (s->distance >= 0.0f) {
            snprintf(world + wn, sizeof(world) - wn,
                     "; start %.2f m from the eyes (held at %.2f), %.2f m wide, true size %.0f%%",
                     ctx->dio.placeFrontM, s->distance, ctx->dio.placeW, s->trueScale * 100.0f);
        }
        else {
            snprintf(world + wn, sizeof(world) - wn, "; distance off (on the placed picture)");
        }
        wn = strlen(world);
        static const char* PLACES[] = { "on the picture", "fixed in front", "on the hand" };
        int up = uiPlaceNow(ctx);
        snprintf(world + wn, sizeof(world) - wn, "; controls %s%s", PLACES[up],
                 up != s->uiPlace ? " (asked otherwise, not possible now)" : "");
        snprintf(line, sizeof(line),
                 "Diorama: grid %dx%d, %d k triangles, GPU %.2f ms, drawn %dx%d of %dx%d per eye, "
                 "relief %.0f%%, plane %.0f%%, depth filters %.1f ms, %s; layer %s, its frame taken "
                 "anew %ld times in %ld pictures, %ld refreshes showed the last one again (%s)\n%s",
                 ctx->dio.cols, ctx->dio.rows, (int)(ctx->dio.indexCount / 3000),
                 ctx->dio.gpuMs, ctx->dio.rectW[0], ctx->dio.rectH[0], ctx->dio.eyeW,
                 ctx->dio.eyeH, s->relief * 100.0f, s->plane * 100.0f, ctx->depthFilterMs,
                 ctx->depthStill.frozen ? "depth frozen (still picture)" : "depth live",
                 ctx->dio.asQuads ? "a quad an eye in the room, held"
                 : ctx->dio.faceValid ? "a projection, held facing the box"
                 : ctx->dio.heldValid[0] ? "a projection, held the eye's way"
                 : "a projection, the eye's own every picture",
                 ctx->dio.refits, ctx->dio.drawn, ctx->dio.again + ctx->dio.thinned,
                 ctx->dioRateKnob == 1 || (ctx->dioRateKnob == 0 && ctx->dio.everyRefresh)
                 ? "a picture every refresh" : "the head at rest", world);
        ctx->dio.refits = 0;
        ctx->dio.drawn = 0;
        ctx->dio.thinned = 0;
        ctx->dio.again = 0;
    }
    char both[3900];
    snprintf(both, sizeof(both), "%s%s", range, line);
    return (*env)->NewStringUTF(env, both);
}
