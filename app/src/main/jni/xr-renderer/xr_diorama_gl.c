// The diorama's pass: the picture and its depth map as a relief standing where
// the screen is, drawn per eye into a projection layer of its own, cleared to
// nothing round it so passthrough and the rooms show through. A grid over the
// picture, each vertex pushed toward the viewer by the depth map the warp
// uses (already smoothed over time on the stage thread, and snapped to the
// colour edges by the upsample where that runs), triangles across strong
// depth steps cut away, a dark or blurred copy of the picture behind the cuts
// and an optional box round it all. The arithmetic is xr_diorama.c's; this is
// only the GL and OpenXR round it.
#include "xr_renderer.h"
#include "xr_shaders.h"

// Far enough for a picture pushed well back in a room
#define DIORAMA_FAR_M 100.0f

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
    ctx->dio.gradeOnUniform = glGetUniformLocation(program, "u_gradeOn");
    ctx->dio.gradeUniform = glGetUniformLocation(program, "u_grade");
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "u_texture"), 0);
    glUniform1i(glGetUniformLocation(program, "u_depth"), 1);
    ctx->dio.flatProgram = flat;
    ctx->dio.flatViewProjUniform = glGetUniformLocation(flat, "u_viewproj");
    ctx->dio.flatModelUniform = glGetUniformLocation(flat, "u_model");
    ctx->dio.flatTexMatrixUniform = glGetUniformLocation(flat, "u_texmatrix");
    ctx->dio.flatModeUniform = glGetUniformLocation(flat, "u_mode");
    ctx->dio.flatAspectUniform = glGetUniformLocation(flat, "u_aspect");
    ctx->dio.flatGradeOnUniform = glGetUniformLocation(flat, "u_gradeOn");
    ctx->dio.flatGradeUniform = glGetUniformLocation(flat, "u_grade");
    glUseProgram(flat);
    glUniform1i(glGetUniformLocation(flat, "u_texture"), 0);

    int eyeW;
    int eyeH;
    worldEyeSize(ctx, &eyeW, &eyeH);
    if (!createArtSwapchain(ctx, eyeW * ROOM_EYES, eyeH, "create diorama swapchain",
                            &ctx->dio.swapchain, &ctx->dio.images, &ctx->dio.imageCount)) {
        return 0;
    }
    glGenRenderbuffers(1, &ctx->dio.depthBuffer);
    glBindRenderbuffer(GL_RENDERBUFFER, ctx->dio.depthBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, eyeW * ROOM_EYES, eyeH);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glGenFramebuffers(1, &ctx->dio.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, ctx->dio.fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                              ctx->dio.depthBuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glGenBuffers(1, &ctx->dio.uvBuffer);
    glGenBuffers(1, &ctx->dio.indexBuffer);
    if (ctx->timerSupported) {
        pfnGenQueries(2, ctx->dio.timerQueries);
    }
    ctx->dio.eyeW = eyeW;
    ctx->dio.eyeH = eyeH;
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

static int locateDioramaViews(XrCtx* ctx) {
    XrViewLocateInfo locateInfo = { XR_TYPE_VIEW_LOCATE_INFO };
    locateInfo.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    locateInfo.displayTime = ctx->predictedDisplayTime;
    locateInfo.space = ctx->localSpace;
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
        LOGEV("diorama shown: grid long side %d, relief %.2f widths, cut %.3f, curve %.2f, "
              "back fill %s, box %s", s->gridLong, s->relief, s->cut, s->curve,
              backName(s->back), s->box ? "on" : "off");
    }
    else {
        LOGEV("diorama not shown (%s), the screen instead",
              !s->on ? "screen chosen" : ctx->dio.passFailed ? "its pass failed"
              : !ctx->stereoLive ? "3D off" : ctx->stereoWaiting ? "waiting for a map"
              : "no depth model");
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
    if (!locateDioramaViews(ctx)) {
        return;
    }
    // A screen locked to the head is placed on it: the relief goes where the
    // head puts it this frame, in the room's space its layer is drawn in
    if (space != ctx->localSpace) {
        XrSpaceLocation loc = { XR_TYPE_SPACE_LOCATION };
        if (XR_FAILED(xrLocateSpace(space, ctx->localSpace, ctx->predictedDisplayTime, &loc))
                || !(loc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) {
            return;
        }
        pose = dioramaPoseIn(loc.pose, pose);
    }
    int read = ctx->depthReadIndex;
    int mapW = ctx->depthSlotW[read];
    int mapH = ctx->depthSlotH[read];
    if (!dioramaGrid(ctx, mapW, mapH)) {
        return;
    }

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

    const DioramaSettings* s = &ctx->dio.set;
    float model[16];
    dioramaModelMatrix(pose, width, height, model);
    float gamma = dioramaGamma(s->curve);
    float lines[72];
    dioramaBoxLines(s->relief, lines);
    static const float BACK[12] = {
        -0.5f, -0.5f, -DIORAMA_BACK_GAP, 0.5f, -0.5f, -DIORAMA_BACK_GAP,
        -0.5f, 0.5f, -DIORAMA_BACK_GAP, 0.5f, 0.5f, -DIORAMA_BACK_GAP
    };

    for (int eye = 0; eye < ROOM_EYES; eye++) {
        glViewport(eye * ctx->dio.eyeW, 0, ctx->dio.eyeW, ctx->dio.eyeH);
        float proj[16];
        float view[16];
        float viewProj[16];
        projectionFromFov(proj, ctx->dio.views[eye].fov, ROOM_NEAR_M, DIORAMA_FAR_M);
        viewFromPose(view, ctx->dio.views[eye].pose);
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
        if (s->back != DIORAMA_BACK_OFF || s->box) {
            glUseProgram(ctx->dio.flatProgram);
            glUniformMatrix4fv(ctx->dio.flatViewProjUniform, 1, GL_FALSE, viewProj);
            glUniformMatrix4fv(ctx->dio.flatModelUniform, 1, GL_FALSE, model);
            glUniformMatrix4fv(ctx->dio.flatTexMatrixUniform, 1, GL_FALSE, texMatrix);
            glUniform1f(ctx->dio.flatAspectUniform, height > 0.0f ? width / height : 1.0f);
            setGradeUniforms(ctx, ctx->dio.flatGradeOnUniform, ctx->dio.flatGradeUniform,
                             ctx->gradeOn);
            if (s->back != DIORAMA_BACK_OFF) {
                glUniform1i(ctx->dio.flatModeUniform, s->back);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, BACK);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            }
            if (s->box) {
                glUniform1i(ctx->dio.flatModeUniform, 3);
                glLineWidth(2.0f);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, lines);
                glDrawArrays(GL_LINES, 0, 24);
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
    ctx->dio.rendered = 1;
    ctx->dio.active = 1;
    sayActive(ctx, 1);
}

void releaseDiorama(XrCtx* ctx) {
    destroyArtSwapchain(ctx, &ctx->dio.swapchain, &ctx->dio.images);
}

// The settings, at the start of the session and whenever the 2d settings or
// the 3D tab move one. The mode is in force from the next frame; a new grid
// is built on the frame loop when it next draws.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetDiorama(JNIEnv* env, jobject thiz,
                                                             jlong handle, jboolean on,
                                                             jint gridLong, jfloat relief,
                                                             jfloat cut, jfloat curve, jint back,
                                                             jboolean box) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    DioramaSettings s = { on ? 1 : 0, gridLong, relief, cut, curve, back, box ? 1 : 0 };
    dioramaSettingsClamp(&s);
    int switched = s.on != ctx->dio.set.on;
    ctx->dio.set = s;
    // The screen's warp draws both eyes again at once, a still picture too
    if (switched) {
        ctx->warpRedraw = 1;
    }
    LOGEV("diorama settings: %s, grid long side %d, relief %.2f widths, cut %.3f, curve %.2f, "
          "back fill %s, box %s", s.on ? "diorama" : "screen", s.gridLong, s.relief, s.cut,
          s.curve, backName(s.back), s.box ? "on" : "off");
}

// The stats line, or null while the screen shows: the grid, its triangles,
// the pass's GPU time since the last call, and the values in force
JNIEXPORT jstring JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeGetDioramaLine(JNIEnv* env, jobject thiz,
                                                                 jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || !ctx->dio.set.on) {
        return NULL;
    }
    if (ctx->dio.gpuSamples > 0) {
        ctx->dio.gpuMs = (float)(ctx->dio.gpuTotalNs / (double)ctx->dio.gpuSamples / 1e6);
        ctx->dio.gpuTotalNs = 0;
        ctx->dio.gpuSamples = 0;
    }
    char line[200];
    const DioramaSettings* s = &ctx->dio.set;
    if (!ctx->dio.active) {
        snprintf(line, sizeof(line), "Diorama: not shown (%s)",
                 ctx->dio.passFailed ? "pass failed, screen instead"
                 : !ctx->stereoLive ? "3D off" : "waiting for depth");
    }
    else {
        snprintf(line, sizeof(line),
                 "Diorama: grid %dx%d, %d k triangles, GPU %.2f ms, relief %.0f%%, cut %.0f%%, "
                 "curve %+.0f%%", ctx->dio.cols, ctx->dio.rows, (int)(ctx->dio.indexCount / 3000),
                 ctx->dio.gpuMs, s->relief * 100.0f, s->cut * 100.0f, s->curve * 100.0f);
    }
    return (*env)->NewStringUTF(env, line);
}
