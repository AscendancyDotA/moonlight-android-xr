// The depth model's staging: the frame is drawn small and read back for
// the model on the frame loop, the stage thread turns the readback into the
// model input, the depth thread runs the model in Java, and the stage thread
// normalises the result and uploads it as the map the warp samples. Each
// capture travels in one of DEPTH_PAIRS pairs of staging, so the stages of
// one map overlap the model's run on another.
#include "xr_renderer.h"
#include "xr_depthmap.h"
#include "xr_shaders.h"

#include <string.h>

// GL side of the depth model path: the downscale target the frame is
// rendered into, and the staging buffers it is read back through
int initDepthModel(XrCtx* ctx) {
    // nativeInit sets the size before any GL init runs, so a zero here means
    // that order broke
    if (ctx->depthTexW <= 0 || ctx->depthTexH <= 0) {
        LOGE("depth size not set before the depth model init");
        return 0;
    }
    const int w = ctx->depthTexW;
    const int h = ctx->depthTexH;
    // Every map the session can ask for fits in this many texels, whichever
    // way round the picture is. The CPU staging is reserved for all of it and
    // only the part a map reaches is ever touched, so the pages behind the
    // rest are never committed; GPU storage grows with the maps instead.
    const size_t count = (size_t)w * h;
    const int first = depthInitialEdge(w, h, 0);
    const int firstH = depthInitialEdge(w, h, 1);

    if (!linkProgram(&ctx->downscaleProgram, DOWNSCALE_FRAGMENT_SRC, "downscale")) {
        return 0;
    }
    ctx->downscaleTexMatrixUniform = glGetUniformLocation(ctx->downscaleProgram, "u_texmatrix");
    ctx->downscaleTexelUniform = glGetUniformLocation(ctx->downscaleProgram, "u_texel");
    glUseProgram(ctx->downscaleProgram);
    glUniform1i(glGetUniformLocation(ctx->downscaleProgram, "u_texture"), 0);

    glGenTextures(1, &ctx->downscaleTexture);
    glBindTexture(GL_TEXTURE_2D, ctx->downscaleTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, first, firstH, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    ctx->downscaleAllocW = first;
    ctx->downscaleAllocH = firstH;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glGenFramebuffers(1, &ctx->downscaleFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, ctx->downscaleFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           ctx->downscaleTexture, 0);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        LOGE("downscale framebuffer incomplete: 0x%x", status);
        return 0;
    }

    // The depth thread gets its own context in the same share group for the
    // model, and the stage thread another, so it can map the readbacks and
    // upload into the back depth texture while the frame loop draws and the
    // model runs
    const EGLint contextAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    const EGLint pbufferAttribs[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
    // Round 13: the model's context (the GPU delegate's own when it runs on
    // OpenGL, which takes the context current on its thread) below the frame
    // loop's, unless the GPU priority is Off
    const char* eglExts = eglQueryString(ctx->eglDisplay, EGL_EXTENSIONS);
    int lowModel = ctx->gpuPriorityMode != GPU_PRIORITY_OFF && eglExts != NULL
            && strstr(eglExts, "EGL_IMG_context_priority") != NULL;
    const EGLint lowAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_CONTEXT_PRIORITY_LEVEL_IMG,
                                  EGL_CONTEXT_PRIORITY_LOW_IMG, EGL_NONE };
    ctx->depthContext = eglCreateContext(ctx->eglDisplay, ctx->eglConfig, ctx->eglContext,
                                         lowModel ? lowAttribs : contextAttribs);
    if (ctx->depthContext == EGL_NO_CONTEXT && lowModel) {
        ctx->depthContext = eglCreateContext(ctx->eglDisplay, ctx->eglConfig, ctx->eglContext,
                                             contextAttribs);
    }
    if (ctx->depthContext == EGL_NO_CONTEXT) {
        LOGE("depth thread context creation failed: %d", eglGetError());
        return 0;
    }
    ctx->depthPbuffer = eglCreatePbufferSurface(ctx->eglDisplay, ctx->eglConfig, pbufferAttribs);
    if (ctx->depthPbuffer == EGL_NO_SURFACE) {
        LOGE("depth thread pbuffer creation failed: %d", eglGetError());
        return 0;
    }
    ctx->depthStageContext = eglCreateContext(ctx->eglDisplay, ctx->eglConfig, ctx->eglContext,
                                              contextAttribs);
    if (ctx->depthStageContext == EGL_NO_CONTEXT) {
        LOGE("depth stage context creation failed: %d", eglGetError());
        return 0;
    }
    ctx->depthStagePbuffer = eglCreatePbufferSurface(ctx->eglDisplay, ctx->eglConfig,
                                                     pbufferAttribs);
    if (ctx->depthStagePbuffer == EGL_NO_SURFACE) {
        LOGE("depth stage pbuffer creation failed: %d", eglGetError());
        return 0;
    }
    // A fourth for the inpaint network's thread. Without it that one hole
    // fill falls back to the fill, and the rest of the session goes on.
    netFillInitGl(ctx);

    // Slot 0 is what fillSyntheticDepth and depthReadIndex both start on, so
    // the first real upload has to land somewhere else
    ctx->depthWriteIndex = 1;
    atomic_init(&ctx->depthStagedIndex, 0);
    atomic_init(&ctx->depthLastPair, 0);

    // Storage only: each capture reads back into its pair's and the stage
    // thread maps it later, so nothing is ever uploaded into them
    glGenBuffers(DEPTH_PAIRS, ctx->depthPbos);
    for (int i = 0; i < DEPTH_PAIRS; i++) {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, ctx->depthPbos[i]);
        ctx->depthPboBytes[i] = (size_t)first * firstH * 4;
        glBufferData(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)ctx->depthPboBytes[i], NULL,
                     GL_STREAM_READ);
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

    int pairsOk = 1;
    for (int i = 0; i < DEPTH_PAIRS; i++) {
        ctx->modelInput[i] = malloc(count * 3 * sizeof(float));
        ctx->modelOutput[i] = malloc(count * sizeof(float));
        ctx->modelSummary[i] = calloc(RANGE_EMBED + 1, sizeof(float));
        ctx->guideRgba[i] = malloc(count * 4);
        pairsOk = pairsOk && ctx->modelInput[i] != NULL && ctx->modelOutput[i] != NULL
                && ctx->modelSummary[i] != NULL && ctx->guideRgba[i] != NULL;
    }
    ctx->depthUploadBuf = malloc(count * 4);
    ctx->depthNorm = malloc(count * sizeof(float));
    ctx->depthTau = malloc(count * sizeof(float));
    ctx->depthLow = malloc(count * sizeof(float));
    ctx->depthScratch = malloc(count * sizeof(float));
    ctx->depthColSums = malloc((size_t)(w > h ? w : h) * sizeof(float));
    ctx->depthDilate = malloc(count * sizeof(float));
    ctx->depthGuidePrev = malloc(count * 4);
    ctx->inputHeld = malloc(count * 4);
    ctx->inputPrev = malloc(count * 4);
    ctx->inputMask = malloc(count);
    ctx->inputTmp = malloc(count);
    ctx->rawPrev = malloc(count * sizeof(float));
    // Round 14: the gauge's last map and the pulse meter's
    ctx->gaugeRef = malloc(count * sizeof(float));
    ctx->meterPrev = malloc(count * sizeof(float));
    if (ctx->inputHeld == NULL || ctx->inputPrev == NULL || ctx->inputMask == NULL
            || ctx->inputTmp == NULL || ctx->rawPrev == NULL || ctx->gaugeRef == NULL
            || ctx->meterPrev == NULL) {
        LOGE("depth input hold allocation failed");
        return 0;
    }
    ctx->steadyX = malloc(count * sizeof(float));
    ctx->steadyDx = malloc(count * sizeof(float));
    ctx->steadyOut = malloc(count * sizeof(float));
    ctx->steadyMask = malloc(count);
    ctx->steadyTmp = malloc(count);
    if (ctx->steadyX == NULL || ctx->steadyDx == NULL || ctx->steadyOut == NULL
            || ctx->steadyMask == NULL || ctx->steadyTmp == NULL) {
        LOGE("depth steady filter allocation failed");
        return 0;
    }
    if (!pairsOk || ctx->depthUploadBuf == NULL || ctx->depthNorm == NULL ||
            ctx->depthGuidePrev == NULL ||
            ctx->depthTau == NULL || ctx->depthLow == NULL ||
            ctx->depthScratch == NULL || ctx->depthColSums == NULL
            || ctx->depthDilate == NULL) {
        LOGE("depth staging buffer allocation failed");
        return 0;
    }

    LOGI("depth model staging reserved for %zu texels (%dx%d), GPU storage from %dx%d",
         count, w, h, first, firstH);
    return 1;
}

static int pairOk(jint pair) {
    return pair >= 0 && pair < DEPTH_PAIRS;
}

// What the 3D tab's detail and crop rows ring, and whether the detail row can
// do anything with the model this session runs. Frame loop.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetDetailAndCrop(JNIEnv* env, jobject thiz,
                                                                   jlong handle, jint detail,
                                                                   jboolean detailLive,
                                                                   jint cropMode) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    ctx->depthDetailCell = detail >= 0 && detail < DETAIL_CELLS ? detail : -1;
    ctx->depthDetailLive = detailLive ? 1 : 0;
    ctx->cropModeCell = cropMode >= 0 && cropMode < CROP_MODE_COUNT ? cropMode : 0;
}

// The edge work around the warp: what fills the gaps beside near edges and
// whether it is merged in softly, iw3's edge dilation of the map, and the
// inpaint layer's short side and rate (INPAINT_RATE_DEPTH for one with every
// map). Frame loop; the dilation is read by the stage thread per map.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetHoles(JNIEnv* env, jobject thiz,
                                                           jlong handle, jint fill,
                                                           jboolean merge, jint dilation,
                                                           jint inpaintShort, jint inpaintRate) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    ctx->holeFill = fill >= 0 && fill < HOLE_FILL_COUNT ? fill : HOLE_FILL_OFF;
    ctx->holeMerge = merge ? 1 : 0;
    ctx->edgeDilation = dilation < 0 ? 0 : (dilation > EDGE_DILATION_MAX ? EDGE_DILATION_MAX
                                                                         : dilation);
    ctx->tune[TUNE_HOLES] = ctx->holeFill;
    ctx->tune[TUNE_MERGE] = ctx->holeMerge;
    ctx->tune[TUNE_DILATION] = ctx->edgeDilation;
    ctx->inpaintShort = inpaintShort;
    ctx->inpaintRate = inpaintRate < 0 ? INPAINT_RATE_DEPTH
                       : (inpaintRate > INPAINT_RATE_MAX ? INPAINT_RATE_MAX : inpaintRate);
}

// What the dilation took on the last map, ms
JNIEXPORT jfloat JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeGetDilateMs(JNIEnv* env, jobject thiz,
                                                              jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    return ctx != NULL ? ctx->depthDilateMs : 0.0f;
}

// The inpaint layer's size now, w and h packed as w * 65536 + h, 0 for none
JNIEXPORT jint JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeGetInpaintSize(JNIEnv* env, jobject thiz,
                                                                 jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    return ctx != NULL && ctx->inpaintW > 0 ? ctx->inpaintW * 65536 + ctx->inpaintH : 0;
}

// Which cell of the 3D tab's rate row rings, -1 for a rate none of them is
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetRateCell(JNIEnv* env, jobject thiz,
                                                              jlong handle, jint cell) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    ctx->depthRateCell = cell >= 0 && cell < DEPTH_RATE_CELLS ? cell : -1;
}

JNIEXPORT jobject JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeGetModelInput(JNIEnv* env, jobject thiz,
                                                                jlong handle, jint pair) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || !pairOk(pair) || ctx->modelInput[pair] == NULL) {
        return NULL;
    }
    return (*env)->NewDirectByteBuffer(env, ctx->modelInput[pair],
                                       (jlong)ctx->depthTexW * ctx->depthTexH * 3 * sizeof(float));
}

// Round 12: a pair's picture summary, the flag then RANGE_EMBED floats
JNIEXPORT jobject JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeGetModelSummary(JNIEnv* env, jobject thiz,
                                                                  jlong handle, jint pair) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || !pairOk(pair) || ctx->modelSummary[pair] == NULL) {
        return NULL;
    }
    return (*env)->NewDirectByteBuffer(env, ctx->modelSummary[pair],
                                       (jlong)(RANGE_EMBED + 1) * sizeof(float));
}

JNIEXPORT jobject JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeGetModelOutput(JNIEnv* env, jobject thiz,
                                                                 jlong handle, jint pair) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || !pairOk(pair) || ctx->modelOutput[pair] == NULL) {
        return NULL;
    }
    return (*env)->NewDirectByteBuffer(env, ctx->modelOutput[pair],
                                       (jlong)ctx->depthTexW * ctx->depthTexH * sizeof(float));
}

// Draws the current frame into the downscale target and asks for it back into
// the pair's pixel buffer. Nothing waits here: a readback straight into memory
// drains the whole GPU queue, which at 90 Hz is most of a frame gone. The
// stage thread waits on the fence left behind here and maps the buffer into
// the pair's model input, in nativeFinishDepthCapture, on a thread with no
// frame deadline to miss. Java only hands over a pair nothing else is using.
JNIEXPORT jlong JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeCaptureDepthInput(JNIEnv* env, jobject thiz,
                                                                    jlong handle,
                                                                    jfloatArray texMatrixArr,
                                                                    jint pair, jint mapW,
                                                                    jint mapH) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || ctx->depthPbos[0] == 0 || !pairOk(pair)) {
        return 0;
    }
    // Any size the staging holds; anything else is the session's own
    if (!depthSizeOk(mapW, mapH)
            || (size_t)mapW * mapH > (size_t)ctx->depthTexW * ctx->depthTexH) {
        mapW = ctx->depthPairW[pair];
        mapH = ctx->depthPairH[pair];
        if (!depthSizeOk(mapW, mapH)) {
            return 0;
        }
    }
    const int w = mapW;
    const int h = mapH;
    // A map larger than any before it grows the GPU storage first. Both are
    // this thread's: the target is drawn here, and a pair's buffer is only
    // mapped by the stage thread after the capture below is fenced.
    if (w > ctx->downscaleAllocW || h > ctx->downscaleAllocH) {
        int aw = w > ctx->downscaleAllocW ? w : ctx->downscaleAllocW;
        int ah = h > ctx->downscaleAllocH ? h : ctx->downscaleAllocH;
        glBindTexture(GL_TEXTURE_2D, ctx->downscaleTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, aw, ah, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        ctx->downscaleAllocW = aw;
        ctx->downscaleAllocH = ah;
        LOGEV("depth downscale target grown to %dx%d", aw, ah);
    }
    if ((size_t)w * h * 4 > ctx->depthPboBytes[pair]) {
        ctx->depthPboBytes[pair] = (size_t)w * h * 4;
        glBindBuffer(GL_PIXEL_PACK_BUFFER, ctx->depthPbos[pair]);
        glBufferData(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)ctx->depthPboBytes[pair], NULL,
                     GL_STREAM_READ);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    }
    ctx->depthPairW[pair] = w;
    ctx->depthPairH[pair] = h;
    int64_t startNs = nowNs();
    // Round 13: the pacing probe's mark, the model runs from about now
    ctx->lastCaptureNs = startNs;

    // Only the picture the crop leaves goes to the model
    float rawMatrix[16], texMatrix[16];
    (*env)->GetFloatArrayRegion(env, texMatrixArr, 0, 16, rawMatrix);
    croppedTexMatrix(ctx, rawMatrix, texMatrix);

    glBindFramebuffer(GL_FRAMEBUFFER, ctx->downscaleFbo);
    glViewport(0, 0, w, h);
    if (ctx->srgbWriteControl) {
        glDisable(GL_FRAMEBUFFER_SRGB_EXT);
    }

    glUseProgram(ctx->downscaleProgram);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, ctx->oesTexture);
    glUniformMatrix4fv(ctx->downscaleTexMatrixUniform, 1, GL_FALSE, texMatrix);
    // One texel of the map on each axis, so the box filter spans one texel at
    // whatever size this capture is
    glUniform2f(ctx->downscaleTexelUniform, 1.0f / (float)w, 1.0f / (float)h);

    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, VERTEX_DATA);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, VERTEX_DATA + 2);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    glBindBuffer(GL_PIXEL_PACK_BUFFER, ctx->depthPbos[pair]);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    if (ctx->captureFences[pair] != NULL) {
        // Only reachable if Java handed out a pair still in use, and a fence
        // nothing ever waited on would otherwise leak here
        glDeleteSync(ctx->captureFences[pair]);
    }

    // Fence first, flush second, and the order is the whole point: a flush
    // only pushes out what is already in this context's queue, so flushing
    // before the fence exists leaves the fence itself sitting unflushed. The
    // stage thread waits on it from another context and cannot flush this
    // one on our behalf, so it would block until this thread happened to
    // flush for some unrelated reason.
    ctx->captureFences[pair] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

    return nowNs() - startNs;
}

// The scene cut detector, on the capture just copied into the pair's model
// input. Captures are finished in the order they were taken, so the detector
// steps through them in order, and what it finds stays with the pair until
// the map made from it goes up.
static void depthCutCheck(XrCtx* ctx, int pair, int w, int h) {
    int level = ctx->depthCutLevel;
    if (level == 0) {
        depthCutClear(&ctx->depthCut);
        return;
    }

    DepthThumb thumb;
    depthThumbMake(&thumb, ctx->modelInput[pair], w, h);
    // What the detector is about to judge, taken before the step moves it on
    int trace = level >= 2;
    float td = -1.0f, th = -1.0f, td2 = -1.0f, th2 = -1.0f, tcorr = 0.0f;
    float tout = 0.0f, tback = 0.0f;
    if (trace && ctx->depthCut.haveLast) {
        const DepthCut* c = &ctx->depthCut;
        td = depthThumbDiff(&thumb, &c->last);
        th = depthThumbHistDiff(&thumb, &c->last);
        tcorr = depthThumbCorr(&thumb, &c->last);
        tout = td / fmaxf(c->lastDiff, 1e-4f);
        if (c->haveOlder) {
            td2 = depthThumbDiff(&thumb, &c->older);
            th2 = depthThumbHistDiff(&thumb, &c->older);
            tback = td2 / fmaxf(td, 1e-4f);
        }
    }
    float diff, hist;
    int cut = depthCutStep(&ctx->depthCut, &thumb, &diff, &hist);
    ctx->depthCutChecks++;
    if (trace) {
        // One fixed line per capture, for a parser: the count of captures
        // checked, d and h against the last capture, d2 and h2 against the one
        // two back (-1 where there is none), the grid's correlation with the
        // last one's, out as d over the last step's d, back as d2 over d, and
        // what this capture fired. A confirmation's gates were measured on
        // the jump, so read them on the line before it.
        LOGI("depth cutv %ld d %.4f h %.4f d2 %.4f h2 %.4f corr %.3f out %.2f back %.2f "
             "jump %d cut %d", ctx->depthCutChecks, td, th, td2, th2, tcorr, tout, tback,
             (cut & DEPTH_CUT_JUMP) != 0, (cut & DEPTH_CUT_CONFIRMED) != 0);
    }
    depthResetsSet(&ctx->depthResets, pair, depthCutResets(cut));
    if (!(cut & DEPTH_CUT_CONFIRMED)) {
        return;
    }

    int64_t now = nowNs();
    if (ctx->depthCutLogNs != 0 && now - ctx->depthCutLogNs < DEPTH_CUT_LOG_NS) {
        ctx->depthCutUnlogged++;
        return;
    }
    if (ctx->depthCutUnlogged > 0) {
        LOGEV("depth cut: diff %.3f hist %.3f corr %.2f, %d more not logged", diff, hist,
              ctx->depthCut.corr, ctx->depthCutUnlogged);
    }
    else {
        LOGEV("depth cut: diff %.3f hist %.3f corr %.2f", diff, hist, ctx->depthCut.corr);
    }
    ctx->depthCutLogNs = now;
    ctx->depthCutUnlogged = 0;
}

// Waits for a pair's readback to land, then copies it out of the pixel buffer
// into the pair's model input. Rows are flipped on the way: GL hands back the
// bottom row first and the model wants the image the right way up, since
// monocular depth leans heavily on which way is down. Runs on the stage thread
// as soon as the capture is queued, while the model runs the other pair, and
// the scene cut detector looks at it there. Returns the time it took, or -1
// when the buffer could not be mapped and there is nothing to run the model
// on.
JNIEXPORT jlong JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeFinishDepthCapture(JNIEnv* env, jobject thiz,
                                                                     jlong handle, jint pair) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || ctx->depthPbos[0] == 0 || !pairOk(pair)) {
        return -1;
    }
    const int w = ctx->depthPairW[pair];
    const int h = ctx->depthPairH[pair];
    int64_t startNs = nowNs();
    const int slot = pair;
    // Nothing found yet, so a capture that cannot be mapped carries nothing
    depthResetsSet(&ctx->depthResets, pair, 0);

    GLsync fence = ctx->captureFences[slot];
    if (fence != NULL) {
        // Checked rather than discarded: on a timeout the map below still
        // hands back a buffer, so the frame would be normalised from whatever
        // the transfer had managed and the depth map would go subtly wrong
        // with nothing in the log to say why. Half a second is long past
        // anything a readback this small can take, so this firing means the
        // fence never landed rather than that the GPU was busy.
        if (glClientWaitSync(fence, 0, CAPTURE_FENCE_TIMEOUT_NS) == GL_TIMEOUT_EXPIRED) {
            LOGW("depth capture: readback fence timed out, frame may be torn");
        }
        glDeleteSync(fence);
        ctx->captureFences[slot] = NULL;
    }

    glBindBuffer(GL_PIXEL_PACK_BUFFER, ctx->depthPbos[slot]);
    const unsigned char* pixels = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0,
                                                   (GLsizeiptr)w * h * 4, GL_MAP_READ_BIT);
    if (pixels == NULL) {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        LOGW("depth readback could not be mapped: 0x%x", glGetError());
        return -1;
    }

    // Round 11: the probe on the input (how much it moved since the last
    // capture as it came), then the hold, which keeps what did not move
    // past it as the model last saw it
    const unsigned char* src = pixels;
    int hold = ctx->tune[TUNE_INPUT_HOLD];
    int probeThresh = hold > 0 ? hold : 2;
    if (ctx->inputPrevW == w && ctx->inputPrevH == h) {
        depthInputChange(pixels, ctx->inputPrev, w, h, probeThresh, &ctx->probeInLevels,
                         &ctx->probeInOver);
    }
    memcpy(ctx->inputPrev, pixels, (size_t)w * h * 4);
    ctx->inputPrevW = w;
    ctx->inputPrevH = h;
    if (hold > 0) {
        // A scene cut moves nearly every texel past the hold, so only a new
        // size starts it again
        int seed = ctx->inputHeldW != w || ctx->inputHeldH != h;
        int taken = depthInputHold(pixels, ctx->inputHeld, ctx->inputMask, ctx->inputTmp, w, h,
                                   hold, DEPTH_INPUT_HOLD_RADIUS, seed);
        ctx->inputHeldW = w;
        ctx->inputHeldH = h;
        ctx->probeTaken = (float)taken / (float)(w * h);
        src = ctx->inputHeld;
    }
    else {
        ctx->inputHeldW = 0;
        ctx->probeTaken = 1.0f;
    }
    memcpy(ctx->guideRgba[pair], src, (size_t)w * h * 4);
    depthUnpackRgba(src, ctx->modelInput[pair], w, h);

    glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    depthCutCheck(ctx, pair, w, h);
    return nowNs() - startNs;
}

static void destroyContext(XrCtx* ctx, EGLContext* context, EGLSurface* surface) {
    if (*surface != EGL_NO_SURFACE) {
        eglDestroySurface(ctx->eglDisplay, *surface);
        *surface = EGL_NO_SURFACE;
    }
    if (*context != EGL_NO_CONTEXT) {
        eglDestroyContext(ctx->eglDisplay, *context);
        *context = EGL_NO_CONTEXT;
    }
    eglReleaseThread();
}

static jboolean bindContext(XrCtx* ctx, EGLContext* context, EGLSurface* surface,
                            const char* who) {
    if (!eglMakeCurrent(ctx->eglDisplay, *surface, *surface, *context)) {
        LOGE("%s eglMakeCurrent failed: %d", who, eglGetError());
        // The thread gives up without the unbind that would free them, so
        // they go here
        destroyContext(ctx, context, surface);
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

static void unbindContext(XrCtx* ctx, EGLContext* context, EGLSurface* surface) {
    eglMakeCurrent(ctx->eglDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    destroyContext(ctx, context, surface);
}

// Binds the depth thread's context. Called once from that thread before it
// touches GL or creates the delegate.
JNIEXPORT jboolean JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeBindDepthContext(JNIEnv* env, jobject thiz, jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return JNI_FALSE;
    }
    return bindContext(ctx, &ctx->depthContext, &ctx->depthPbuffer, "depth thread");
}

JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeUnbindDepthContext(JNIEnv* env, jobject thiz, jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    unbindContext(ctx, &ctx->depthContext, &ctx->depthPbuffer);
}

// The model will make no map this session, so the splash stops waiting for
// one. Any thread.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeDepthGaveUp(JNIEnv* env, jobject thiz,
                                                              jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx != NULL) {
        atomic_store_explicit(&ctx->depthGaveUp, 1, memory_order_relaxed);
    }
}

// The same for the stage thread, called once from it before it touches GL
JNIEXPORT jboolean JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeBindDepthStageContext(JNIEnv* env, jobject thiz,
                                                                        jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return JNI_FALSE;
    }
    return bindContext(ctx, &ctx->depthStageContext, &ctx->depthStagePbuffer, "depth stage");
}

JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeUnbindDepthStageContext(JNIEnv* env,
                                                                          jobject thiz,
                                                                          jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    unbindContext(ctx, &ctx->depthStageContext, &ctx->depthStagePbuffer);
}

// The model output averaged per texel over real time, alpha = 1 - exp(-dt /
// tau) with dt the time since the last map, so the settling time is the same
// whatever rate the model manages. It runs on the raw output, ahead of the
// range, since the range is smoothed over a history of its own and has to be
// found on the map that is drawn. Hands back the map to normalise, which is
// the model output itself when nothing averages.
//
// Round 7: with the Diorama tab's still value up, a texel whose colour has
// not moved since the last map is averaged that much more slowly (5 s more
// at 100 %), which is what takes the model's own noise off an unchanged
// picture; with freeze on, a picture still for DEPTH_STILL_HOLD_S keeps its
// map as it stands (*frozen) until something in it moves.
static const float* depthTauMap(XrCtx* ctx, int pair, int w, int h, int64_t now,
                                int* frozen) {
    const float* output = ctx->modelOutput[pair];
    const int count = w * h;
    int tauMs = ctx->depthTauMs;
    int still = ctx->tune[TUNE_STILL];
    int freeze = ctx->tune[TUNE_FREEZE];
    *frozen = 0;
    float dt = (float)(now - ctx->depthTauNs) / 1e9f;
    const unsigned char* guide = ctx->guideRgba[pair];
    const unsigned char* prev = ctx->depthGuidePrevW == w && ctx->depthGuidePrevH == h
            ? ctx->depthGuidePrev : NULL;
    const float* result = output;
    if (still > 0 || freeze) {
        int seed = !ctx->depthTauValid;
        float aMove = tauMs > 0 ? depthTauAlpha(dt, (float)tauMs / 1000.0f) : 1.0f;
        float aStill = still > 0
                ? depthTauAlpha(dt, (float)tauMs / 1000.0f + 5.0f * (float)still / 100.0f)
                : aMove;
        int moving = depthStillBlend(ctx->depthTau, output, guide, prev, w, h, aMove, aStill,
                                     DEPTH_STILL_TEXEL_DIFF, seed);
        ctx->depthMovingShare = count > 0 ? (float)moving / (float)count : 1.0f;
        ctx->depthTauValid = 1;
        result = ctx->depthTau;
        if (freeze) {
            *frozen = depthStillStep(&ctx->depthStill, prev != NULL ? moving : count, count, dt,
                                     DEPTH_STILL_HOLD_S);
        }
        else {
            ctx->depthStill.frozen = 0;
            ctx->depthStill.stillSec = 0.0f;
        }
    }
    else if (tauMs > 0) {
        int seed = !ctx->depthTauValid;
        float alpha = seed ? 1.0f : depthTauAlpha(dt, (float)tauMs / 1000.0f);
        depthTauBlend(ctx->depthTau, output, count, alpha, seed);
        ctx->depthTauValid = 1;
        result = ctx->depthTau;
    }
    else {
        ctx->depthTauValid = 0;
    }
    ctx->depthTauNs = now;
    return result;
}

// This map's guide kept as the last one, for the next map's colour tests,
// once every filter that compares the two has run
static void keepGuide(XrCtx* ctx, int pair, int w, int h) {
    memcpy(ctx->depthGuidePrev, ctx->guideRgba[pair], (size_t)w * h * 4);
    ctx->depthGuidePrevW = w;
    ctx->depthGuidePrevH = h;
}

// Round 9: the Steady filter (xr_steady.h) on the map the round 7 average
// left, per texel with a cutoff that rises with the texel's own speed, so a
// still picture holds still and a moving one is not trailed. Its speed and
// dead band are in shares of the last map's range. Hands back what to draw.
static const float* steadyMap(XrCtx* ctx, const float* raw, int pair, int w, int h, float dt,
                              int reset) {
    SteadyParams sp;
    steadyParamsFromTune(ctx->tune, &sp);
    if (!steadyOn(&sp)) {
        ctx->steadyValid = 0;
        ctx->steadyPassShare = 0.0f;
        ctx->steadyMs = 0.0f;
        return raw;
    }
    int64_t startNs = nowNs();
    const int count = w * h;
    float span = ctx->rangeOutValid ? ctx->rangeOut.hi - ctx->rangeOut.lo : 0.0f;
    if (!(span > 0.0f) || !isfinite(span)) {
        float lo, hi;
        robustRange(raw, count, &lo, &hi);
        span = hi - lo;
    }
    const unsigned char* prev = ctx->depthGuidePrevW == w && ctx->depthGuidePrevH == h
            ? ctx->depthGuidePrev : NULL;
    int seed = !ctx->steadyValid || reset;
    int passed = steadyBlend(ctx->steadyX, ctx->steadyDx, ctx->steadyOut, raw,
                             ctx->guideRgba[pair], prev, ctx->steadyMask, ctx->steadyTmp, w, h,
                             dt, span, &sp, seed);
    ctx->steadyValid = 1;
    ctx->steadyPassShare = count > 0 ? (float)passed / (float)count : 0.0f;
    ctx->steadyMs = (float)(nowNs() - startNs) / 1e6f;
    return ctx->steadyOut;
}

// ---- Round 14: the pulse test and the pulse meter ----

int pulseTestMode(XrCtx* ctx) {
    return ctx->tune[TUNE_PULSE_TEST];
}

static const char* pulseTestName(int mode) {
    switch (mode) {
        case PULSE_TEST_HOLD_ALL: return "HOLD ALL";
        case PULSE_TEST_MODEL_PAUSED: return "MODEL PAUSED";
        case PULSE_TEST_HOLD_RANGE: return "HOLD RANGE";
        case PULSE_TEST_HOLD_MAP: return "HOLD MAP";
        default: return "off";
    }
}

// The test switched: the range in force now is the one a hold keeps
void pulseTestSet(XrCtx* ctx) {
    // The panel sets the value on every frame of a drag: only a change counts
    if (pulseTestMode(ctx) == ctx->pulseTestWas) {
        return;
    }
    ctx->pulseTestWas = pulseTestMode(ctx);
    ctx->rangeHeld = ctx->rangeOut;
    ctx->rangeHeldValid = ctx->rangeOutValid;
    LOGEV("pulse test: %s", pulseTestName(pulseTestMode(ctx)));
}

int depthDrawRange(XrCtx* ctx, RangeOut* out) {
    int test = pulseTestMode(ctx);
    if ((test == PULSE_TEST_HOLD_ALL || test == PULSE_TEST_HOLD_RANGE) && ctx->rangeHeldValid) {
        *out = ctx->rangeHeld;
        return 1;
    }
    if (!ctx->rangeOutValid) {
        return 0;
    }
    *out = ctx->rangeOut;
    return 1;
}

static float meterEase(float mean2, float v) {
    return mean2 + 0.1f * (v * v - mean2);
}

// What moved with this map, into running mean squares over about the last
// ten maps: what the gauge took out, the range's ends, the learned shift and
// distance, and the map as it is drawn (ctx->depthNorm, every other texel).
// The stage thread's; the stats read it without a lock, a torn float being
// one odd reading in a line that is redrawn every second.
static void pulseMeterStep(XrCtx* ctx, int w, int h, int64_t now) {
    const RangeOut* o = &ctx->rangeOut;
    if (ctx->meterRangeValid && ctx->meterW == w && ctx->meterH == h) {
        const RangeOut* p = &ctx->meterRange;
        float span = fmaxf(p->hi - p->lo, 1e-9f);
        float dLo = (o->lo - p->lo) / span, dHi = (o->hi - p->hi) / span;
        ctx->meterEnds2 = meterEase(ctx->meterEnds2, sqrtf(0.5f * (dLo * dLo + dHi * dHi)));
        float dShift = o->shift > 0.0f && p->shift > 0.0f ? logf(o->shift / p->shift) : 0.0f;
        float dNear = o->nearM > 0.0f && p->nearM > 0.0f ? logf(o->nearM / p->nearM) : 0.0f;
        ctx->meterLearned2 = meterEase(ctx->meterLearned2, dShift);
        ctx->meterNear2 = meterEase(ctx->meterNear2, dNear);
        double sum = 0.0;
        long n = 0;
        for (int y = 0; y < h; y += 2) {
            const float* a = ctx->depthNorm + (size_t)y * w;
            const float* b = ctx->meterPrev + (size_t)y * w;
            for (int x = 0; x < w; x += 2) {
                sum += fabsf(a[x] - b[x]);
                n++;
            }
        }
        ctx->meterMap2 = meterEase(ctx->meterMap2, n > 0 ? (float)(sum / (double)n) : 0.0f);
        ctx->meterScale2 = meterEase(ctx->meterScale2, ctx->gauge.tookScale);
        ctx->meterShift2 = meterEase(ctx->meterShift2, ctx->gauge.tookShift);
    }
    ctx->meterCorr = ctx->gauge.corr;
    ctx->meterRange = *o;
    ctx->meterRangeValid = 1;
    memcpy(ctx->meterPrev, ctx->depthNorm, (size_t)w * h * sizeof(float));
    ctx->meterW = w;
    ctx->meterH = h;
    ctx->meterMaps++;
    // Into the log every ten seconds, so a report from the headset has it
    if (now - ctx->meterLogNs > 10000000000LL) {
        ctx->meterLogNs = now;
        char lines[700];
        pulseLines(ctx, lines, sizeof(lines));
        LOGEV("%s", lines);
    }
}

// The stats' lines: the meter, and the test while one is on
void pulseLines(XrCtx* ctx, char* out, size_t size) {
    int n = snprintf(out, size,
                     "Pulse meter, per depth map: drawn map moved %.2f%% of its range; gauge "
                     "%d%% took scale %.2f%% and shift %.2f%% out (maps %.3f alike); range ends "
                     "moved %.2f%%, learned shift %.2f%%, distance %.2f%%; input moved %.2f "
                     "levels; %ld maps\n",
                     sqrtf(ctx->meterMap2) * 100.0f, ctx->tune[TUNE_GAUGE],
                     sqrtf(ctx->meterScale2) * 100.0f, sqrtf(ctx->meterShift2) * 100.0f,
                     ctx->meterCorr, sqrtf(ctx->meterEnds2) * 100.0f,
                     sqrtf(ctx->meterLearned2) * 100.0f, sqrtf(ctx->meterNear2) * 100.0f,
                     ctx->probeInLevels, ctx->meterMaps);
    int test = pulseTestMode(ctx);
    if (test != PULSE_TEST_OFF && n > 0 && (size_t)n < size) {
        static const char* SAYS[] = {
            "",
            "map and range held, the model still runs: a pulse you still see is NOT the depth",
            "no captures, the model is idle: a pulse gone only here comes from the model's load",
            "new maps drawn with the range as it was: a pulse gone here is the range",
            "the map held, the range follows: a pulse still here is the range",
        };
        snprintf(out + n, size - (size_t)n, "PULSE TEST %s: %s\n", pulseTestName(test),
                 SAYS[test >= 0 && test <= PULSE_TEST_HOLD_MAP ? test : 0]);
    }
}

// Normalizes a pair's model output to 0..1 and uploads it as the depth map the
// warp samples. Both models emit relative inverse depth on an arbitrary
// scale, so the range has to be found per frame. Rows flip back here.
//
// Two separate temporal filters, each a one pole over real time. The model
// output is averaged per texel ahead of everything else so raw model flicker
// does not reach the eyes, and the range is smoothed on its own so the
// mapping does not jump when the scene changes. A scene cut found on this
// map's capture starts them again instead. The guide colour rides along in
// RGB so the upsampling pass gets the exact frame the depth came from.
//
// Runs on the stage thread while the model runs the other pair, and in
// capture order, so a map from a capture taken before a cut can never land
// after the map the cut starts the averages on. It writes the next slot in
// a fixed rotation, never the one the frame loop is reading, then publishes
// it behind a fence. This used to finish instead, which stalled the thread
// until the GPU was idle and still did not promise the frame loop's context,
// a different one in the same share group, would see the result. A fence is
// something that context can wait on itself, at the point it samples the
// texture.
JNIEXPORT jlong JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeUploadDepth(JNIEnv* env, jobject thiz,
                                                              jlong handle, jint pair) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || !pairOk(pair) || ctx->modelOutput[pair] == NULL) {
        return 0;
    }
    const int w = ctx->depthPairW[pair];
    const int h = ctx->depthPairH[pair];
    int64_t startNs = nowNs();

    // Whatever the cut check found on this map's capture, or on an earlier
    // one whose model run made no map
    int resets = depthResetsTake(&ctx->depthResets, pair);
    // The averages are per texel of the last map, so a map of another size
    // starts them again the way a scene cut does
    if (w != ctx->depthMapW || h != ctx->depthMapH) {
        if (ctx->depthMapW != 0) {
            LOGEV("depth map now %dx%d, was %dx%d", w, h, ctx->depthMapW, ctx->depthMapH);
        }
        resets |= DEPTH_RESET_TEXEL | DEPTH_RESET_RANGE;
        ctx->depthMapW = w;
        ctx->depthMapH = h;
    }
    if (resets & DEPTH_RESET_TEXEL) {
        ctx->depthTauValid = 0;
        ctx->depthStill.stillSec = 0.0f;
        ctx->depthStill.frozen = 0;
        ctx->depthGuidePrevW = 0;
    }
    if (resets & DEPTH_RESET_RANGE) {
        ctx->depthRange.valid = 0;
    }

    // Round 11's probe on the model: how far its raw map moved since the
    // last, as a share of the range in force
    {
        const float* rawNow = ctx->modelOutput[pair];
        if (ctx->rawPrevW == w && ctx->rawPrevH == h && ctx->rangeOutValid) {
            float span = ctx->rangeOut.hi - ctx->rangeOut.lo;
            ctx->probeRaw = depthRawChange(rawNow, ctx->rawPrev, w * h, span);
        }
        memcpy(ctx->rawPrev, rawNow, (size_t)w * h * sizeof(float));
        ctx->rawPrevW = w;
        ctx->rawPrevH = h;
    }
    // Round 14: the map put on the scale and shift of the one before it,
    // ahead of every filter and the range, in place (the probe above read the
    // model's own). The same scene's maps then differ only where the picture's
    // depth really does.
    int sameScene = 0;
    {
        int gaugeReset = (resets & DEPTH_RESET_TEXEL) != 0 || ctx->gaugeW != w || ctx->gaugeH != h;
        float gaugeDt = ctx->depthTauNs != 0 ? (float)(startNs - ctx->depthTauNs) / 1e9f : 0.0f;
        sameScene = depthGaugeStep(&ctx->gauge, ctx->modelOutput[pair], ctx->gaugeRef, w, h,
                                   (float)ctx->tune[TUNE_GAUGE] / 100.0f, gaugeDt, gaugeReset);
        ctx->gaugeW = w;
        ctx->gaugeH = h;
    }
    int frozen = 0;
    float tauDt = (float)(startNs - ctx->depthTauNs) / 1e9f;
    const float* raw = depthTauMap(ctx, pair, w, h, startNs, &frozen);
    raw = steadyMap(ctx, raw, pair, w, h, tauDt, (resets & DEPTH_RESET_TEXEL) != 0);
    keepGuide(ctx, pair, w, h);
    // A still picture keeps the map already up, which then cannot wobble
    int staged = atomic_load_explicit(&ctx->depthStagedIndex, memory_order_relaxed);
    if (frozen && ctx->depthPublished && ctx->depthSlotW[staged] == w
            && ctx->depthSlotH[staged] == h) {
        ctx->depthFrozenMaps++;
        ctx->rangeNs = startNs;
        return nowNs() - startNs;
    }
    // Round 8: the range mode. Normalized with nothing on top is round 7's
    // path as it was; every other choice goes through xr_depthrange.c
    // Round 14: on one scene the range follows no faster than
    // GAUGE_RANGE_TAU_S (the gauge's word for it), whatever its own time says
    float rangeTauS = (float)ctx->rangeTauMs / 1000.0f;
    if (sameScene && rangeTauS < GAUGE_RANGE_TAU_S) {
        rangeTauS = GAUGE_RANGE_TAU_S;
    }
    RangeParams rp;
    rangeParamsFromTune(ctx->tune, rangeTauS, &rp);
    // Round 12: the picture summary the model wrote with this map, if any
    const float* summary = ctx->modelSummary[pair];
    rp.embed = summary != NULL && summary[0] == 1.0f ? summary + 1 : NULL;
    float rangeDt = (float)(startNs - ctx->rangeNs) / 1e9f;
    int64_t rangeStartNs = nowNs();
    if (rangeIsLegacy(&rp)) {
        float lo, hi;
        robustRange(raw, w * h, &lo, &hi);
        depthRangeStep(&ctx->depthRange, lo, hi, rangeDt, rangeTauS);
        // Round 9's range lock on the ends, which round 7's range has as its
        // only state; at 0 the path is round 7's bit for bit
        DepthRange held = ctx->depthRange;
        float oneShare = 1.0f;
        steadyLockStep(&ctx->steadyLock, &held.lo, &held.hi, &oneShare,
                       (float)ctx->tune[TUNE_RANGE_LOCK] / 100.0f, rangeDt,
                       (resets & DEPTH_RESET_RANGE) != 0);
        const float rangeLo = held.lo;
        const float scale = depthRangeScale(&held);
        depthNormalize(raw, ctx->depthNorm, w, h, lo, rangeLo, scale);
        RangeOut legacy;
        memset(&legacy, 0, sizeof(legacy));
        legacy.mode = RANGE_MODE_NORMALIZED;
        legacy.lo = held.lo;
        legacy.hi = held.hi;
        legacy.span = legacy.hi - legacy.lo;
        legacy.relief = 1.0f;
        ctx->rangeOut = legacy;
        // The modes start afresh when picked again
        ctx->rangeState.valid = 0;
        ctx->rangeState.learnedValid = 0;
        ctx->rangeState.flatValid = 0;
        ctx->rangeState.lastMode = RANGE_MODE_NORMALIZED;
    }
    else {
        RangeOut out;
        rangeStep(&ctx->rangeState, &rp, raw, w * h, ctx->guideRgba[pair], w, h, rangeDt,
                  (resets & DEPTH_RESET_RANGE) != 0, &out);
        // Round 9's range lock: the ends and the relief share held inside a
        // band, taken at once past it and on a confirmed cut. Real size works
        // its share out at draw time, so only its ends are held.
        steadyLockStep(&ctx->steadyLock, &out.lo, &out.hi, &out.relief,
                       (float)ctx->tune[TUNE_RANGE_LOCK] / 100.0f, rangeDt,
                       (resets & DEPTH_RESET_RANGE) != 0);
        rangeApply(&out, &rp, raw, ctx->depthNorm, w, h);
        ctx->rangeOut = out;
        // Round 7's range starts afresh on a switch back
        ctx->depthRange.valid = 0;
    }
    ctx->rangeOutValid = 1;
    ctx->rangeMs = (float)(nowNs() - rangeStartNs) / 1e6f;
    ctx->rangeNs = startNs;

    // The Diorama tab's filters, each off at 0: the bowl a flat picture gets
    // taken out, then a median, a colour guided bilateral and the edge
    // anti-aliasing, all on the normalised map ahead of iw3's dilation.
    // depthLow is free until the low pass below.
    int64_t filterNs = nowNs();
    depthFlatten(ctx->depthNorm, w, h, (float)ctx->tune[TUNE_FLATTEN] / 100.0f, NULL);
    depthMedian3(ctx->depthNorm, ctx->depthLow, w, h, (float)ctx->tune[TUNE_MEDIAN] / 100.0f);
    depthJointBilateral(ctx->depthNorm, ctx->guideRgba[pair], ctx->depthLow, w, h,
                        (float)ctx->tune[TUNE_BILATERAL] / 100.0f);
    depthEdgeAntiAlias(ctx->depthNorm, ctx->depthLow, w, h,
                       (float)ctx->tune[TUNE_DEPTH_AA] / 100.0f);
    ctx->depthFilterMs = (float)(nowNs() - filterNs) / 1e6f;

    // iw3's edge dilation, on the normalised map so its weights see the
    // same edges whatever scale the model put out
    int dilation = ctx->edgeDilation;
    if (dilation > 0) {
        int64_t dilateNs = nowNs();
        depthEdgeDilate(ctx->depthNorm, ctx->depthLow, ctx->depthScratch, ctx->depthDilate,
                        w, h, dilation > EDGE_DILATION_MAX ? EDGE_DILATION_MAX : dilation);
        ctx->depthDilateMs = (float)(nowNs() - dilateNs) / 1e6f;
    }
    else {
        ctx->depthDilateMs = 0.0f;
    }

    float kg = ctx->depthGlobal;
    float kl = ctx->depthLocal;
    float conv = ctx->convergence;

    // The low pass is only needed to split the map into overall shape and
    // local detail, so skip it when the remap is doing nothing. It costs
    // about 10 ms on this thread, which is latency the depth map cannot
    // afford for an effect measured to be invisible.
    int remapping = kg < 0.995f || kg > 1.005f || kl < 0.995f || kl > 1.005f;
    if (remapping) {
        // Scaled with the map on each axis, so the split covers the same part
        // of the picture at any size
        lowPass(ctx->depthNorm, ctx->depthLow, ctx->depthScratch, ctx->depthColSums, w, h,
                DEPTH_LOWPASS_RADIUS * w / DEPTH_TEX_SIZE_DEFAULT,
                DEPTH_LOWPASS_RADIUS * h / DEPTH_TEX_SIZE_DEFAULT);
    }

    depthPackBytes(ctx->guideRgba[pair], ctx->depthNorm, remapping ? ctx->depthLow : NULL,
                   ctx->depthUploadBuf, w, h, conv, kg, kl);

    pulseMeterStep(ctx, w, h, startNs);
    // Round 14's pulse test: with the map held nothing new goes up, though
    // the capture, the model and all of the above ran
    {
        int test = pulseTestMode(ctx);
        if (test == PULSE_TEST_HOLD_ALL || test == PULSE_TEST_HOLD_MAP) {
            return nowNs() - startNs;
        }
    }

    int writeIndex = ctx->depthWriteIndex;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, ctx->depthTextures[writeIndex]);
    if (ctx->depthSlotW[writeIndex] != w || ctx->depthSlotH[writeIndex] != h) {
        // Never the slot the frame loop reads, so it can take new storage.
        // Its size goes out with the index below.
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     ctx->depthUploadBuf);
        ctx->depthSlotW[writeIndex] = w;
        ctx->depthSlotH[writeIndex] = h;
    }
    else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE,
                        ctx->depthUploadBuf);
    }

    if (ctx->depthFences[writeIndex] != NULL) {
        // The frame loop normally takes a slot's fence the frame after it is
        // published, so a live one here means it never got that far. Not a
        // rare path: frames are only rendered while the runtime asks for
        // them, while captures follow every decoded frame, so a headset off
        // the head publishes slots nothing adopts for as long as it lasts.
        glDeleteSync(ctx->depthFences[writeIndex]);
    }

    // Fence before flush, for the same reason as in the capture: a fence left
    // unflushed in this queue is one the frame loop may never see satisfied
    GLsync fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
    ctx->depthFences[writeIndex] = fence;

    // Index and fence go out together under one release store, so the frame
    // loop can never see the new index without the fence that belongs to it
    atomic_store_explicit(&ctx->depthStagedIndex, writeIndex, memory_order_release);
    atomic_store_explicit(&ctx->depthLastPair, pair, memory_order_relaxed);
    // Counted for the splash, which waits for the first
    atomic_fetch_add_explicit(&ctx->depthMapsStaged, 1, memory_order_relaxed);
    ctx->depthPublished = 1;

    // Always the next slot in the rotation, never a function of where the
    // frame loop currently is, which is what keeps this from landing on a slot
    // it could still have a draw in flight against
    ctx->depthWriteIndex = (writeIndex + 1) % DEPTH_TEX_COUNT;

    return nowNs() - startNs;
}

// Round 13: a context of its own, low priority, for each thread the depth
// model's sizes are built and run on, made current there before the GPU
// delegate is made (on OpenGL the delegate runs in the context current on
// its thread, else it makes one at the default priority). 0 with the GPU
// priority Off, without the extension, or when it fails: the delegate then
// makes its own as before.
typedef struct {
    EGLDisplay display;
    EGLContext context;
    EGLSurface surface;
} ModelGl;

JNIEXPORT jlong JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeBindModelGl(JNIEnv* env, jobject thiz,
                                                              jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || ctx->gpuPriorityMode == GPU_PRIORITY_OFF
            || eglGetCurrentContext() != EGL_NO_CONTEXT) {
        return 0;
    }
    const char* exts = eglQueryString(ctx->eglDisplay, EGL_EXTENSIONS);
    if (exts == NULL || strstr(exts, "EGL_IMG_context_priority") == NULL) {
        return 0;
    }
    const EGLint attribs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_CONTEXT_PRIORITY_LEVEL_IMG,
                               EGL_CONTEXT_PRIORITY_LOW_IMG, EGL_NONE };
    const EGLint pbufferAttribs[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
    ModelGl* gl = calloc(1, sizeof(ModelGl));
    if (gl == NULL) {
        return 0;
    }
    gl->display = ctx->eglDisplay;
    gl->context = eglCreateContext(gl->display, ctx->eglConfig, EGL_NO_CONTEXT, attribs);
    gl->surface = gl->context != EGL_NO_CONTEXT
            ? eglCreatePbufferSurface(gl->display, ctx->eglConfig, pbufferAttribs) : EGL_NO_SURFACE;
    if (gl->surface == EGL_NO_SURFACE
            || !eglMakeCurrent(gl->display, gl->surface, gl->surface, gl->context)) {
        LOGW("depth model: no low priority context (0x%x), the delegate makes its own",
             eglGetError());
        if (gl->surface != EGL_NO_SURFACE) eglDestroySurface(gl->display, gl->surface);
        if (gl->context != EGL_NO_CONTEXT) eglDestroyContext(gl->display, gl->context);
        free(gl);
        return 0;
    }
    EGLint got = 0;
    eglQueryContext(gl->display, gl->context, EGL_CONTEXT_PRIORITY_LEVEL_IMG, &got);
    if (got != ctx->depthPriorityGot) {
        ctx->depthPriorityGot = got;
        LOGEV("depth model thread context at %s priority", eglPriorityName(got));
    }
    return (jlong)(intptr_t)gl;
}

JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeUnbindModelGl(JNIEnv* env, jobject thiz,
                                                                jlong glHandle) {
    ModelGl* gl = (ModelGl*)(intptr_t)glHandle;
    if (gl == NULL) {
        return;
    }
    eglMakeCurrent(gl->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(gl->display, gl->surface);
    eglDestroyContext(gl->display, gl->context);
    free(gl);
}

// A capture that made no map, its readback unmappable or its model run
// failed, in its turn among the maps. Whatever its cut check found goes to
// the next map made.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeDropDepth(JNIEnv* env, jobject thiz,
                                                            jlong handle, jint pair) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || !pairOk(pair)) {
        return;
    }
    depthResetsDrop(&ctx->depthResets, pair);
}

// Waits, once, for the fence guarding the slot the frame loop is about to
// sample, then discards it. Once the wait is in this context's queue every
// later command is ordered behind the stage thread's upload by the queue
// itself, so a second site in the same frame, or the same slot next frame,
// has nothing left to wait for.
// The share of the relief (screen separation or diorama relief) the last
// map's range mode gives, for a relief reliefDepthM metres deep in the room
float depthReliefShare(XrCtx* ctx, float reliefDepthM) {
    RangeOut o;
    if (!depthDrawRange(ctx, &o)) {
        return 1.0f;
    }
    RangeParams rp;
    rangeParamsFromTune(ctx->tune, (float)ctx->rangeTauMs / 1000.0f, &rp);
    float r = rangeRelief(&o, &rp, reliefDepthM);
    return isfinite(r) && r >= 0.0f ? r : 1.0f;
}

// Round 13: with the GPU priority on, a staged slot is only taken once the
// stage thread's upload into it has finished on the GPU, asked without
// waiting. Waiting on it (glWaitSync, round 12) held the whole frame on the
// GPU until the upload was done, and the upload, in another context, could
// sit behind a depth model run: the frame that took a new map was late for
// the display, every map. A slot not ready yet is asked again next frame.
int depthSlotReady(XrCtx* ctx, int slot) {
    if (ctx->gpuPriorityMode == GPU_PRIORITY_OFF) {
        return 1;
    }
    GLsync fence = ctx->depthFences[slot];
    if (fence == NULL) {
        return 1;
    }
    GLint status = GL_UNSIGNALED;
    GLsizei len = 0;
    glGetSynciv(fence, GL_SYNC_STATUS, 1, &len, &status);
    if (status != GL_SIGNALED) {
        return 0;
    }
    glDeleteSync(fence);
    ctx->depthFences[slot] = NULL;
    return 1;
}

void waitForDepthSlot(XrCtx* ctx) {
    GLsync fence = ctx->depthFences[ctx->depthReadIndex];
    if (fence != NULL) {
        glWaitSync(fence, 0, GL_TIMEOUT_IGNORED);
        glDeleteSync(fence);
        ctx->depthFences[ctx->depthReadIndex] = NULL;
    }
}
