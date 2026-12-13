// The sample the black bar detector in Java reads: the frame whole and
// uncropped, boxed down to BARS_W by BARS_H and read back through a pixel
// buffer. The depth model's own input cannot serve, since it is already
// cropped, and a bar that has gone away would never be seen again through it.
// Asked for every couple of seconds at most, and read back on the next ask,
// long after the GPU finished with it, so neither end stalls the frame loop.
#include "xr_renderer.h"
#include "xr_shaders.h"

static int initBars(XrCtx* ctx) {
    if (ctx->barsPbo != 0) {
        return 1;
    }
    if (ctx->barsFailed) {
        return 0;
    }
    ctx->barsFailed = 1;
    if (!linkProgram(&ctx->barsProgram, DOWNSCALE_FRAGMENT_SRC, "bar sample")) {
        return 0;
    }
    ctx->barsTexMatrixUniform = glGetUniformLocation(ctx->barsProgram, "u_texmatrix");
    glUseProgram(ctx->barsProgram);
    glUniform1i(glGetUniformLocation(ctx->barsProgram, "u_texture"), 0);
    glUniform2f(glGetUniformLocation(ctx->barsProgram, "u_texel"),
                1.0f / (float)BARS_W, 1.0f / (float)BARS_H);

    glGenTextures(1, &ctx->barsTexture);
    glBindTexture(GL_TEXTURE_2D, ctx->barsTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, BARS_W, BARS_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenFramebuffers(1, &ctx->barsFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, ctx->barsFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           ctx->barsTexture, 0);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        LOGE("bar sample framebuffer incomplete: 0x%x", status);
        return 0;
    }
    glGenBuffers(1, &ctx->barsPbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, ctx->barsPbo);
    glBufferData(GL_PIXEL_PACK_BUFFER, BARS_W * BARS_H * 4, NULL, GL_STREAM_READ);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    ctx->barsFailed = 0;
    LOGI("bar sample ready at %dx%d", BARS_W, BARS_H);
    return 1;
}

// Hands the last sample to Java, top row first, and asks for the next one
// from the frame now latched, uncropped. False when there was no sample yet
// to hand over. Frame loop only.
JNIEXPORT jboolean JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSampleBars(JNIEnv* env, jobject thiz,
                                                             jlong handle,
                                                             jfloatArray texMatrixArr,
                                                             jobject dst) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || !initBars(ctx)) {
        return JNI_FALSE;
    }
    jboolean handed = JNI_FALSE;
    unsigned char* out = dst != NULL ? (*env)->GetDirectBufferAddress(env, dst) : NULL;
    jlong cap = dst != NULL ? (*env)->GetDirectBufferCapacity(env, dst) : 0;
    if (ctx->barsPending && out != NULL && cap >= BARS_W * BARS_H * 4) {
        glBindBuffer(GL_PIXEL_PACK_BUFFER, ctx->barsPbo);
        const unsigned char* px = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, BARS_W * BARS_H * 4,
                                                   GL_MAP_READ_BIT);
        if (px != NULL) {
            // GL hands the bottom row back first
            for (int y = 0; y < BARS_H; y++) {
                memcpy(out + (size_t)y * BARS_W * 4, px + (size_t)(BARS_H - 1 - y) * BARS_W * 4,
                       BARS_W * 4);
            }
            glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            handed = JNI_TRUE;
        }
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    }
    ctx->barsPending = 0;

    float texMatrix[16];
    (*env)->GetFloatArrayRegion(env, texMatrixArr, 0, 16, texMatrix);
    glBindFramebuffer(GL_FRAMEBUFFER, ctx->barsFbo);
    glViewport(0, 0, BARS_W, BARS_H);
    if (ctx->srgbWriteControl) {
        glDisable(GL_FRAMEBUFFER_SRGB_EXT);
    }
    glDisable(GL_BLEND);
    glUseProgram(ctx->barsProgram);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, ctx->oesTexture);
    glUniformMatrix4fv(ctx->barsTexMatrixUniform, 1, GL_FALSE, texMatrix);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, VERTEX_DATA);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, VERTEX_DATA + 2);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, ctx->barsPbo);
    glReadPixels(0, 0, BARS_W, BARS_H, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    ctx->barsPending = 1;
    return handed;
}

// The crop in force, from Java: the panel's choice, the detector's finding or
// the stored custom one. The screen takes its shape from it and the next draw
// shows it, so a picture standing still changes too. Frame loop only.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetCrop(JNIEnv* env, jobject thiz,
                                                          jlong handle, jfloat left, jfloat top,
                                                          jfloat right, jfloat bottom) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    CropRect c = { left, top, right, bottom };
    cropClamp(&c);
    if (cropSame(&c, &ctx->crop)) {
        return;
    }
    ctx->crop = c;
    ctx->warpRedraw = 1;
    LOGEV("picture crop: left %.3f top %.3f right %.3f bottom %.3f, aspect %.3f", c.left, c.top,
          c.right, c.bottom, 1.0f / pictureAspect(ctx));
}

// Height over width of the picture as shown: the stream's, less the crop
float pictureAspect(XrCtx* ctx) {
    return cropAspect(ctx->videoWidth, ctx->videoHeight, &ctx->crop);
}

// The frame's texture matrix with the crop applied, for every pass that shows
// the picture or feeds the depth model
void croppedTexMatrix(XrCtx* ctx, const float in[16], float out[16]) {
    if (cropIsFull(&ctx->crop)) {
        memcpy(out, in, 16 * sizeof(float));
        return;
    }
    cropTexMatrix(in, &ctx->crop, out);
}
