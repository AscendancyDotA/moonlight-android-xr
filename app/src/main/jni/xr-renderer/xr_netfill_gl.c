// iw3's light masked inpainting network as a hole fill (HOLE_FILL_NET), the
// GL and the hand offs around its runs. The network runs in Java on a thread
// of its own with its own context in the share group, never on the frame
// loop, and nothing here makes the frame loop wait on it:
//
//   1. The thread asks for an eye at a short side (nativeNetFillRequest).
//   2. The frame loop, when it sees the request and only then, draws that
//      eye's warp at the network's size with no fill and the holes marked in
//      alpha, the left eye mirrored, and queues a readback behind a fence
//      (netFillCapture). A lock it cannot get at once leaves it for the next
//      frame.
//   3. The thread waits on the fence, packs the readback into the network's
//      input (nativeNetFillTake), runs the network, and uploads its output
//      into the eye's fill texture that is not shown, then publishes it with
//      the fence of that upload (nativeNetFillPut).
//   4. The warp reads the published fill in the holes while it is fresh and
//      the size asked for, and falls back to the fill everywhere else
//      (netFillBind and the shader's HOLE_FILL_NET branch).
#include "xr_renderer.h"

// The quad with its texture coordinates mirrored across, for the left eye's
// capture: the network only knows a right eye's holes, as iw3 runs it
static const float MIRRORED_DATA[16] = {
    -1.0f, -1.0f, 1.0f, 0.0f,
     1.0f, -1.0f, 0.0f, 0.0f,
    -1.0f,  1.0f, 1.0f, 1.0f,
     1.0f,  1.0f, 0.0f, 1.0f,
};

// How long the thread's wait for an upload's fence goes before it drops the
// result, which only happens with a GPU that has stopped
#define NET_FENCE_WAIT_NS 500000000LL

void netFillInit(XrCtx* ctx) {
    NetFill* n = &ctx->net;
    pthread_mutex_init(&n->lock, NULL);
    pthread_cond_init(&n->cond, NULL);
    n->state = NET_STATE_IDLE;
    n->context = EGL_NO_CONTEXT;
    n->pbuffer = EGL_NO_SURFACE;
    for (int e = 0; e < 2; e++) {
        atomic_init(&n->pub[e], -1);
        for (int s = 0; s < 2; s++) {
            atomic_init(&n->fence[e][s], (uintptr_t)0);
        }
    }
    atomic_init(&n->shortSide, NET_FILL_SHORT_DEFAULT);
    atomic_init(&n->staleNs, (int64_t)1000000000LL);
    atomic_init(&n->cell, NET_CELL_RATE_DEPTH);
    atomic_init(&n->framesFresh, 0);
    atomic_init(&n->framesStale, 0);
}

// The thread's context, made beside the depth threads' when the depth model
// is set up. Frame loop, once.
int netFillInitGl(XrCtx* ctx) {
    NetFill* n = &ctx->net;
    const EGLint contextAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    const EGLint pbufferAttribs[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
    n->context = eglCreateContext(ctx->eglDisplay, ctx->eglConfig, ctx->eglContext,
                                  contextAttribs);
    if (n->context == EGL_NO_CONTEXT) {
        LOGW("inpaint network context creation failed: %d, the network will not run",
             eglGetError());
        return 0;
    }
    n->pbuffer = eglCreatePbufferSurface(ctx->eglDisplay, ctx->eglConfig, pbufferAttribs);
    if (n->pbuffer == EGL_NO_SURFACE) {
        LOGW("inpaint network pbuffer creation failed: %d, the network will not run",
             eglGetError());
        eglDestroyContext(ctx->eglDisplay, n->context);
        n->context = EGL_NO_CONTEXT;
        return 0;
    }
    glGenFramebuffers(1, &n->capFbo);
    glGenTextures(1, &n->capTex);
    glGenBuffers(1, &n->pbo);
    return 1;
}

// With the session, on the frame loop, after the thread has ended
void netFillDestroy(XrCtx* ctx) {
    NetFill* n = &ctx->net;
    if (n->capFence != NULL) {
        glDeleteSync(n->capFence);
        n->capFence = NULL;
    }
    for (int e = 0; e < 2; e++) {
        for (int s = 0; s < 2; s++) {
            GLsync f = (GLsync)atomic_exchange(&n->fence[e][s], (uintptr_t)0);
            if (f != NULL) {
                glDeleteSync(f);
            }
        }
        glDeleteTextures(2, n->tex[e]);
    }
    glDeleteTextures(1, &n->capTex);
    glDeleteFramebuffers(1, &n->capFbo);
    glDeleteBuffers(1, &n->pbo);
    if (n->pbuffer != EGL_NO_SURFACE) {
        eglDestroySurface(ctx->eglDisplay, n->pbuffer);
        n->pbuffer = EGL_NO_SURFACE;
    }
    if (n->context != EGL_NO_CONTEXT) {
        eglDestroyContext(ctx->eglDisplay, n->context);
        n->context = EGL_NO_CONTEXT;
    }
    free(n->upload);
    n->upload = NULL;
    pthread_cond_destroy(&n->cond);
    pthread_mutex_destroy(&n->lock);
}

// The size the network runs at for the short side asked for and the
// picture's shape now, before its padding
static void netTargetSize(XrCtx* ctx, int shortSide, int* w, int* h) {
    depthShapedSize(shortSide, pictureAspect(ctx), w, h);
}

// Draws the eye the thread asked for, if it asked, at the network's size,
// and queues its readback. Frame loop, after the eyes, with the warp program
// still in use and its textures and uniforms set for the frame; leaves the
// default framebuffer bound and the program's per eye uniforms for the next
// frame to set again.
void netFillCapture(XrCtx* ctx, float separation) {
    NetFill* n = &ctx->net;
    if (n->context == EGL_NO_CONTEXT || pthread_mutex_trylock(&n->lock) != 0) {
        return;
    }
    int wanted = n->state == NET_STATE_REQUESTED;
    int eye = n->reqEye;
    int shortSide = n->reqShort;
    pthread_mutex_unlock(&n->lock);
    if (!wanted) {
        return;
    }

    int w, h;
    netTargetSize(ctx, shortSide, &w, &h);
    if (w != n->capTexW || h != n->capTexH) {
        glBindTexture(GL_TEXTURE_2D, n->capTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, n->capFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, n->capTex,
                               0);
        GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
            LOGW("inpaint network capture %dx%d cannot be drawn into: 0x%x", w, h, status);
            n->capTexW = n->capTexH = 0;
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            return;
        }
        n->capTexW = w;
        n->capTexH = h;
        LOGEV("inpaint network capture now %dx%d", w, h);
    }
    size_t bytes = (size_t)w * h * 4;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, n->pbo);
    if (bytes > n->pboBytes) {
        glBufferData(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)bytes, NULL, GL_STREAM_READ);
        n->pboBytes = bytes;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, n->capFbo);
    glViewport(0, 0, w, h);
    glUniform1f(ctx->disparityUniform, eye == 0 ? separation : -separation);
    glUniform1f(ctx->eyeIndexUniform, (float)eye);
    glUniform1f(ctx->barTestUniform, 0.0f);
    glUniform3f(ctx->tintUniform, 1.0f, 1.0f, 1.0f);
    // The fill is graded with the rest of the eye where it is drawn in
    glUniform1f(ctx->gradeOnUniform, 0.0f);
    glUniform1f(n->captureUniform, 1.0f);
    if (eye == 0) {
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, MIRRORED_DATA);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, MIRRORED_DATA + 2);
    }
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    GLsync fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();

    glUniform1f(n->captureUniform, 0.0f);
    setGradeUniforms(ctx, ctx->gradeOnUniform, ctx->gradeUniform, ctx->gradeOn);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, VERTEX_DATA);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, VERTEX_DATA + 2);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    pthread_mutex_lock(&n->lock);
    if (n->state == NET_STATE_REQUESTED) {
        n->state = NET_STATE_CAPTURED;
        n->capEye = eye;
        n->capW = w;
        n->capH = h;
        n->capNs = nowNs();
        n->capFence = fence;
        fence = NULL;
        pthread_cond_broadcast(&n->cond);
    }
    pthread_mutex_unlock(&n->lock);
    if (fence != NULL) {
        // Called off while it was drawn
        glDeleteSync(fence);
    }
}

// The eye's fill for the warp on texture unit 4, and whether it is read:
// with the network chosen, a fill published, fresh and at the size asked
// for now. Frame loop, before the eye's draw.
void netFillBind(XrCtx* ctx, int eye, int on) {
    NetFill* n = &ctx->net;
    int use = 0;
    int slot = on ? atomic_load_explicit(&n->pub[eye], memory_order_acquire) : -1;
    if (slot >= 0) {
        int w, h;
        netTargetSize(ctx, atomic_load_explicit(&n->shortSide, memory_order_relaxed), &w, &h);
        use = n->texW[eye][slot] == w && n->texH[eye][slot] == h
                && netFillFresh(nowNs(), n->madeNs[eye][slot],
                                atomic_load_explicit(&n->staleNs, memory_order_relaxed));
        if (use) {
            GLsync f = (GLsync)atomic_exchange(&n->fence[eye][slot], (uintptr_t)0);
            if (f != NULL) {
                glWaitSync(f, 0, GL_TIMEOUT_IGNORED);
                glDeleteSync(f);
            }
        }
        atomic_fetch_add_explicit(use ? &n->framesFresh : &n->framesStale, 1,
                                  memory_order_relaxed);
    }
    else if (on) {
        atomic_fetch_add_explicit(&n->framesStale, 1, memory_order_relaxed);
    }
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, use ? n->tex[eye][slot] : 0);
    glActiveTexture(GL_TEXTURE0);
    glUniform1f(n->fillOnUniform, use ? 1.0f : 0.0f);
}

static NetFill* netOf(jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    return ctx != NULL ? &ctx->net : NULL;
}

// Binds the thread's context, once from that thread before it touches GL or
// makes a GPU delegate. False leaves the network off for the session.
JNIEXPORT jboolean JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeBindNetContext(JNIEnv* env, jobject thiz,
                                                                 jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || ctx->net.context == EGL_NO_CONTEXT) {
        return JNI_FALSE;
    }
    if (!eglMakeCurrent(ctx->eglDisplay, ctx->net.pbuffer, ctx->net.pbuffer,
                        ctx->net.context)) {
        LOGE("inpaint network eglMakeCurrent failed: %d", eglGetError());
        return JNI_FALSE;
    }
    return JNI_TRUE;
}

// Called as the thread ends. The context itself goes with the session.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeUnbindNetContext(JNIEnv* env, jobject thiz,
                                                                   jlong handle) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    glFinish();
    eglMakeCurrent(ctx->eglDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglReleaseThread();
}

// The short side the network runs at, for the warp to know a fill of
// another size is not to be shown, and how old a fill may be. Any thread.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeNetFillSet(JNIEnv* env, jobject thiz,
                                                             jlong handle, jint shortSide,
                                                             jfloat rate, jlong staleNs) {
    NetFill* n = netOf(handle);
    if (n == NULL) {
        return;
    }
    atomic_store_explicit(&n->shortSide, shortSide, memory_order_relaxed);
    atomic_store_explicit(&n->staleNs, (int64_t)staleNs, memory_order_relaxed);
    // The 3D tab's network row rings its rate cell only with the depth
    atomic_store_explicit(&n->cell, rate <= NET_FILL_RATE_DEPTH ? NET_CELL_RATE_DEPTH : -1,
                          memory_order_relaxed);
}

// Asks the frame loop for an eye's capture at a short side. False while the
// last one is not yet taken. The network's thread.
JNIEXPORT jboolean JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeNetFillRequest(JNIEnv* env, jobject thiz,
                                                                 jlong handle, jint eye,
                                                                 jint shortSide) {
    NetFill* n = netOf(handle);
    if (n == NULL) {
        return JNI_FALSE;
    }
    jboolean ok = JNI_FALSE;
    pthread_mutex_lock(&n->lock);
    if (n->state == NET_STATE_IDLE) {
        n->state = NET_STATE_REQUESTED;
        n->reqEye = eye == 0 ? 0 : 1;
        n->reqShort = shortSide;
        ok = JNI_TRUE;
    }
    pthread_mutex_unlock(&n->lock);
    return ok;
}

// Takes back a request, drawn or not, so the next can be made. The
// network's thread, on its own context, when it goes idle, drops a job or
// ends.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeNetFillCancel(JNIEnv* env, jobject thiz,
                                                                jlong handle) {
    NetFill* n = netOf(handle);
    if (n == NULL) {
        return;
    }
    GLsync fence = NULL;
    pthread_mutex_lock(&n->lock);
    if (n->state == NET_STATE_REQUESTED || n->state == NET_STATE_CAPTURED) {
        fence = n->capFence;
        n->capFence = NULL;
        n->state = NET_STATE_IDLE;
    }
    pthread_mutex_unlock(&n->lock);
    if (fence != NULL) {
        glDeleteSync(fence);
    }
}

// Waits up to timeoutMs for the capture asked for and says its eye, width
// and height packed as nativeNetFillTake does, without taking it, so the
// thread can make its interpreter that size first; 0 for nothing yet. The
// network's thread.
JNIEXPORT jint JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeNetFillWait(JNIEnv* env, jobject thiz,
                                                              jlong handle, jint timeoutMs) {
    NetFill* n = netOf(handle);
    if (n == NULL) {
        return -1;
    }
    pthread_mutex_lock(&n->lock);
    if (n->state == NET_STATE_REQUESTED) {
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        int64_t ns = until.tv_nsec + (int64_t)timeoutMs * 1000000LL;
        until.tv_sec += (time_t)(ns / 1000000000LL);
        until.tv_nsec = (long)(ns % 1000000000LL);
        while (n->state == NET_STATE_REQUESTED) {
            if (pthread_cond_timedwait(&n->cond, &n->lock, &until) != 0) {
                break;
            }
        }
    }
    jint result = n->state == NET_STATE_CAPTURED
            ? (n->capEye << 30) | (n->capW << 15) | n->capH
            : (n->state == NET_STATE_REQUESTED ? 0 : -1);
    pthread_mutex_unlock(&n->lock);
    return result;
}

// Waits up to timeoutMs for the capture asked for, then for its readback,
// and packs it into the network's input, padded. The capture's eye, width
// and height packed as eye << 30 | w << 15 | h, 0 when nothing came in time
// and -1 when the capture could not be read or the input is too small. The
// network's thread, on its own context.
JNIEXPORT jint JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeNetFillTake(JNIEnv* env, jobject thiz,
                                                              jlong handle, jobject input,
                                                              jint timeoutMs) {
    NetFill* n = netOf(handle);
    if (n == NULL) {
        return -1;
    }
    pthread_mutex_lock(&n->lock);
    if (n->state != NET_STATE_CAPTURED) {
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        int64_t ns = until.tv_nsec + (int64_t)timeoutMs * 1000000LL;
        until.tv_sec += (time_t)(ns / 1000000000LL);
        until.tv_nsec = (long)(ns % 1000000000LL);
        while (n->state != NET_STATE_CAPTURED) {
            if (pthread_cond_timedwait(&n->cond, &n->lock, &until) != 0) {
                break;
            }
        }
    }
    if (n->state != NET_STATE_CAPTURED) {
        pthread_mutex_unlock(&n->lock);
        return 0;
    }
    n->state = NET_STATE_TAKING;
    int eye = n->capEye, w = n->capW, h = n->capH;
    int64_t capNs = n->capNs;
    GLsync fence = n->capFence;
    n->capFence = NULL;
    pthread_mutex_unlock(&n->lock);

    jint result = -1;
    int pw = netFillPadded(w), ph = netFillPadded(h);
    float* dst = input != NULL ? (*env)->GetDirectBufferAddress(env, input) : NULL;
    jlong capacity = input != NULL ? (*env)->GetDirectBufferCapacity(env, input) : 0;
    GLenum waited = fence != NULL
            ? glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, NET_FENCE_WAIT_NS)
            : GL_WAIT_FAILED;
    if (fence != NULL) {
        glDeleteSync(fence);
    }
    if (dst == NULL || capacity < (jlong)pw * ph * 4 * (jlong)sizeof(float)) {
        LOGW("inpaint network input holds %lld bytes, a %dx%d capture needs %lld", (long long)capacity,
             w, h, (long long)pw * ph * 4 * (long long)sizeof(float));
    }
    else if (waited != GL_ALREADY_SIGNALED && waited != GL_CONDITION_SATISFIED) {
        LOGW("inpaint network capture never finished: 0x%x", waited);
    }
    else {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, n->pbo);
        const unsigned char* pixels = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0,
                                                       (GLsizeiptr)w * h * 4, GL_MAP_READ_BIT);
        if (pixels == NULL) {
            LOGW("inpaint network readback could not be mapped: 0x%x", glGetError());
        }
        else {
            netFillPack(pixels, w, h, dst, pw, ph);
            glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            result = (eye << 30) | (w << 15) | h;
        }
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    }

    pthread_mutex_lock(&n->lock);
    n->state = NET_STATE_IDLE;
    n->takenNs = capNs;
    pthread_mutex_unlock(&n->lock);
    return result;
}

// How long ago the capture last taken was drawn, ns. The network's thread.
JNIEXPORT jlong JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeNetFillCaptureAgeNs(JNIEnv* env,
                                                                      jobject thiz,
                                                                      jlong handle) {
    NetFill* n = netOf(handle);
    if (n == NULL || n->takenNs <= 0) {
        return -1;
    }
    return nowNs() - n->takenNs;
}

// The network's output for a capture (w x h of a pw wide padded run, four
// floats a pixel) into the eye's fill that is not shown, published behind
// the fence of its upload. The fill's age counts from the capture. The
// network's thread, on its own context.
JNIEXPORT jboolean JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeNetFillPut(JNIEnv* env, jobject thiz,
                                                             jlong handle, jobject output,
                                                             jint eye, jint w, jint h) {
    NetFill* n = netOf(handle);
    if (n == NULL || output == NULL || w <= 0 || h <= 0 || eye < 0 || eye > 1) {
        return JNI_FALSE;
    }
    int pw = netFillPadded(w), ph = netFillPadded(h);
    const float* src = (*env)->GetDirectBufferAddress(env, output);
    jlong capacity = (*env)->GetDirectBufferCapacity(env, output);
    if (src == NULL || capacity < (jlong)pw * ph * 4 * (jlong)sizeof(float)) {
        LOGW("inpaint network output holds %lld bytes, short of a %dx%d run", (long long)capacity,
             pw, ph);
        return JNI_FALSE;
    }
    size_t bytes = (size_t)w * h * 4;
    if (bytes > n->uploadBytes) {
        unsigned char* grown = realloc(n->upload, bytes);
        if (grown == NULL) {
            LOGW("inpaint network: no memory for a %dx%d upload", w, h);
            return JNI_FALSE;
        }
        n->upload = grown;
        n->uploadBytes = bytes;
    }
    netFillUnpack(src, pw, w, h, n->upload);

    int shown = atomic_load_explicit(&n->pub[eye], memory_order_acquire);
    int slot = shown == 0 ? 1 : 0;
    GLsync old = (GLsync)atomic_exchange(&n->fence[eye][slot], (uintptr_t)0);
    if (old != NULL) {
        glDeleteSync(old);
    }
    if (n->tex[eye][slot] == 0) {
        glGenTextures(1, &n->tex[eye][slot]);
    }
    glBindTexture(GL_TEXTURE_2D, n->tex[eye][slot]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (n->texW[eye][slot] != w || n->texH[eye][slot] != h) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, n->upload);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        n->texW[eye][slot] = w;
        n->texH[eye][slot] = h;
    }
    else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, n->upload);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    GLsync fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
    n->madeNs[eye][slot] = n->takenNs;
    atomic_store_explicit(&n->fence[eye][slot], (uintptr_t)fence, memory_order_relaxed);
    atomic_store_explicit(&n->pub[eye], slot, memory_order_release);
    return JNI_TRUE;
}

// The share of the frames' eyes that read a fresh fill since this was last
// asked, percent, -1 for none drawn with the network chosen. Overlay.
JNIEXPORT jint JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeNetFillShown(JNIEnv* env, jobject thiz,
                                                               jlong handle) {
    NetFill* n = netOf(handle);
    if (n == NULL) {
        return -1;
    }
    int fresh = atomic_exchange_explicit(&n->framesFresh, 0, memory_order_relaxed);
    int stale = atomic_exchange_explicit(&n->framesStale, 0, memory_order_relaxed);
    return fresh + stale == 0 ? -1 : fresh * 100 / (fresh + stale);
}
