// Where everything around the picture sits and what the ray is over: the
// handles, the buttons under the bar, the panels, and the rows and cells
// on the settings panel.
#include "xr_renderer.h"

// Whether the panels hang against the stand in screen rather than the
// picture, which they do whenever a room is up. The picker, the settings
// panel, the keyboard, the exit prompt and the sheets are all placed and sized
// off it. The bar's row is not: it hangs under the picture as drawn, see
// barFrame.
int furnitureOnStandIn(XrCtx* ctx) {
    return roomEffective(ctx) > 0;
}

// Where that screen is: the picture's own pose outside a room, and the stand
// in's inside one
// Round 11: where the controls are (TUNE_UI_PLACE, xr_uiplace.h) as it can
// be this frame: a room keeps its own, and the hand needs a tracked left hand
// and the room's space (locked to the head it is Fixed)
int uiPlaceNow(XrCtx* ctx) {
    int place = ctx->dio.set.uiPlace;
    if (place == UI_PLACE_PICTURE || roomEffective(ctx) > 0 || !ctx->viewerValid
            || !ctx->placementValid) {
        return UI_PLACE_PICTURE;
    }
    if (place == UI_PLACE_HAND && (!ctx->uiHandValid || ctx->headLockedPref)) {
        return UI_PLACE_FIXED;
    }
    return place;
}

// The near copy of the picture the pointer lands on away from it
int uiNear(XrCtx* ctx, XrPosef* pose, float* width) {
    if (uiPlaceNow(ctx) == UI_PLACE_PICTURE) {
        *pose = ctx->screenPose;
        *width = ctx->screenWidth;
        return 0;
    }
    return uiNearFrame(ctx->screenPose, ctx->screenWidth, ctx->viewer, ctx->dio.set.pointerDist,
                       pose, width);
}

XrPosef furniturePose(XrCtx* ctx) {
    if (furnitureOnStandIn(ctx)) {
        return standInPose();
    }
    XrPosef pose;
    float width;
    uiNear(ctx, &pose, &width);
    return pose;
}

float furnitureWidth(XrCtx* ctx) {
    if (furnitureOnStandIn(ctx)) {
        return STAND_IN_WIDTH_M;
    }
    XrPosef pose;
    float width;
    uiNear(ctx, &pose, &width);
    return width;
}

// The same shape as the picture, so the furniture keeps the proportions it has
// outside a room at the same size
float furnitureHeight(XrCtx* ctx) {
    return furnitureWidth(ctx) * pictureAspect(ctx);
}

// The frame the bar's row is laid out in. In a room, under the room's picture
// at the size the bar has on the stand in, so a corner drag, the Size row and
// the room's own screen all carry it. Outside one, the picture as drawn: on a
// cylinder held under a full turn that is smaller than the placement, and the
// row follows it there too.
BarFrame barFrame(XrCtx* ctx) {
    float aspect = pictureAspect(ctx);
    if (roomEffective(ctx) > 0) {
        return roomBarFrame(ctx->screenPose, ctx->screenWidth * aspect, aspect);
    }
    BarFrame frame;
    memset(&frame, 0, sizeof(frame));
    // Round 11: under the near copy of the picture, or over the left hand
    int place = uiPlaceNow(ctx);
    if (place == UI_PLACE_HAND) {
        frame.pose = uiHandFrame(ctx->uiHand, ctx->viewer, aspect, BAR_DROP_FRAC, &frame.width);
        frame.height = frame.width * aspect;
        frame.detached = 1;
        return frame;
    }
    if (place == UI_PLACE_FIXED && uiNear(ctx, &frame.pose, &frame.width)) {
        frame.height = frame.width * aspect;
        return frame;
    }
    frame.pose = ctx->screenPose;
    frame.curved = effectiveCurvature(ctx) > 0.01f && ctx->cylinderSupported;
    frame.radius = ctx->screenRadius;
    float fit = frame.curved ? cylinderFit(ctx->screenWidth, ctx->screenRadius) : 1.0f;
    frame.width = ctx->screenWidth * fit;
    frame.height = frame.width * aspect;
    return frame;
}

// Whether a button in the bar's row is there to be hit: the picker, cog,
// keyboard and exit buttons always, the switches once their art has arrived,
// and head aim's only while it can act, which is the only time it is drawn
static int barSlotShown(XrCtx* ctx, int slot) {
    switch (slot) {
        case BAR_SLOT_PAD:
            return ctx->padButtonReady;
        case BAR_SLOT_AIM:
            return ctx->aimButtonReady && headAimCanAct(ctx);
        case BAR_SLOT_RAY:
            return ctx->rayButtonReady;
        case BAR_SLOT_STEREO:
            return ctx->stereoButtonReady;
        default:
            return 1;
    }
}

int barButtonHit(XrCtx* ctx, int slot, float u, float v, const BarFrame* frame) {
    return barSlotShown(ctx, slot) && barSlotHit(slot, u, v, frame->width, frame->height);
}

// How big the corner brackets are, in metres, and 0 where there are none. A
// room hangs its own picture, so only a room that lets it be resized has
// corners, and they are sized off the stand in rather than the picture, so
// they look the same wherever the room hangs it and however small it is.
float cornerSide(XrCtx* ctx) {
    int style = roomEffective(ctx);
    if (style > 0) {
        if (!roomResizable(style)) {
            return 0.0f;
        }
        XrVector3f p = ctx->screenPose.position;
        return roomCornerSide(sqrtf(p.x * p.x + p.y * p.y + p.z * p.z));
    }
    return CORNER_FRAC * ctx->screenWidth;
}

// The curve in force. The panel takes over from the preference the moment it
// is touched, and hands it back when the reset button clears it.
float effectiveCurvature(XrCtx* ctx) {
    return ctx->panelCurve >= 0.0f ? ctx->panelCurve : ctx->prefCurvature;
}

// A room places and sizes its own picture, so every row on the screen tab is
// dead while one is on, and the first tab is the Room tab instead. Which rows
// the panel shows, which the input side has to agree with.
int cogFace(XrCtx* ctx) {
    if (ctx->cogTab == COG_TAB_DIORAMA) {
        return ctx->tunePage == 1 ? COG_FACE_DIO_DEPTH
                : ctx->tunePage == 2 ? COG_FACE_DIO_RANGE
                : ctx->tunePage == 3 ? COG_FACE_DIO_STEADY
                : ctx->tunePage == 4 ? COG_FACE_DIO_WORLD
                : ctx->tunePage == TUNE_PAGE_PRESETS ? COG_FACE_DIO_PRESETS : COG_TAB_DIORAMA;
    }
    return ctx->cogTab == COG_TAB_SCREEN && roomEffective(ctx) > 0 ? COG_FACE_ROOM
                                                                    : ctx->cogTab;
}

// Which sheet shows them. In a room every tab is drawn with the Room tab's
// name over the first slot, and the Room tab itself greys its size row where
// the room will not have the picture resized. Outside one, a screen not
// locked to the head has the screen and display tabs with head aim's rows
// greyed, which the room's display tab always has.
int cogArt(XrCtx* ctx) {
    int style = roomEffective(ctx);
    if (ctx->cogTab == COG_TAB_DIORAMA) {
        int page = ctx->tunePage;
        if (style <= 0) {
            return page == 1 ? COG_ART_DIO_DEPTH : page == 2 ? COG_ART_DIO_RANGE
                    : page == 3 ? COG_ART_DIO_STEADY : page == 4 ? COG_ART_DIO_WORLD
                    : page == TUNE_PAGE_PRESETS ? COG_ART_DIO_PRESETS : COG_TAB_DIORAMA;
        }
        return page == 1 ? COG_ART_ROOM_DIO_DEPTH
                : page == 2 ? COG_ART_ROOM_DIO_RANGE
                : page == 3 ? COG_ART_ROOM_DIO_STEADY : page == 4 ? COG_ART_ROOM_DIO_WORLD
                : page == TUNE_PAGE_PRESETS ? COG_ART_ROOM_DIO_PRESETS : COG_ART_ROOM_DIORAMA;
    }
    if (style <= 0) {
        if (!ctx->headLockedPref && ctx->cogTab == COG_TAB_SCREEN) {
            return COG_ART_SCREEN_WORLD;
        }
        if (!ctx->headLockedPref && ctx->cogTab == COG_TAB_DISPLAY) {
            return COG_ART_DISPLAY_WORLD;
        }
        return ctx->cogTab;
    }
    if (ctx->cogTab == COG_TAB_DISPLAY) {
        return COG_ART_ROOM_DISPLAY;
    }
    if (ctx->cogTab == COG_TAB_3D) {
        return COG_ART_ROOM_3D;
    }
    if (ctx->cogTab == COG_TAB_PICTURE) {
        return COG_ART_ROOM_PICTURE;
    }
    if (ctx->cogTab == COG_TAB_ABOUT) {
        return COG_ART_ROOM_ABOUT;
    }
    return roomResizable(style) ? COG_ART_ROOM : COG_ART_ROOM_FIXED;
}

// The room the Room tab's rows belong to, or 0 with none up. Only ever a
// style the per room values can be read at.
static int roomFaceStyle(XrCtx* ctx) {
    int style = roomEffective(ctx);
    return style >= ROOM_STYLE_FIRST && style <= ROOM_STYLE_LAST ? style : 0;
}

// How far the screen's face is tipped up or down, in radians. Positive is
// looking up at it.
float screenPitch(XrCtx* ctx) {
    Vec3 back = { 0.0f, 0.0f, 1.0f };
    Vec3 fwd = quatRotate(ctx->screenPose.orientation, back);
    return atan2f(fwd.y, sqrtf(fwd.x * fwd.x + fwd.z * fwd.z));
}

// The three angles the screen is described by, built back into an orientation:
// yaw about world up, then pitch, then roll about the screen's own forward
// axis. Roll goes innermost on purpose. A turn about the forward axis leaves
// that axis where it is, so the pitch and yaw read back untouched however far
// the picture is rolled, which is what lets a drag hold one while recomputing
// the other. Pitch is negated for the same reason the tilt slider negates it:
// turning by +theta about local x takes the face downward.
XrQuaternionf screenOrient(float yaw, float pitch, float roll) {
    Vec3 up = { 0.0f, 1.0f, 0.0f };
    Vec3 right = { 1.0f, 0.0f, 0.0f };
    Vec3 fwd = { 0.0f, 0.0f, 1.0f };
    XrQuaternionf q = quatMul(axisAngleQuat(up, yaw), axisAngleQuat(right, -pitch));
    return quatNorm(quatMul(q, axisAngleQuat(fwd, roll)));
}

// How far the screen is twisted about the axis it faces along, in radians.
// Positive raises its right edge. Measured by undoing the yaw and pitch rather
// than by reading how high the right edge sits, since those two only agree
// while the screen is level, and this one comes back out of screenOrient
// exactly at any pitch.
float screenRoll(XrCtx* ctx) {
    XrQuaternionf q = ctx->screenPose.orientation;
    Vec3 back = { 0.0f, 0.0f, 1.0f };
    Vec3 fwd = quatRotate(q, back);
    float yaw = atan2f(fwd.x, fwd.z);
    XrQuaternionf level = screenOrient(yaw, screenPitch(ctx), 0.0f);
    XrQuaternionf twist = quatMul(quatConj(level), q);
    // A quaternion and its negation are the same rotation, and with the screen
    // turned to face behind the viewer the rebuilt yaw lands on the other one.
    // Without this the answer comes back a full turn out.
    if (twist.w < 0.0f) {
        twist.z = -twist.z;
        twist.w = -twist.w;
    }
    return 2.0f * atan2f(twist.z, twist.w);
}

// The picker floats just in front of the screen, centred on it
XrPosef pickerPose(XrCtx* ctx, float* outWidth, float* outHeight) {
    float width = furnitureWidth(ctx) * PICKER_WIDTH_FRAC;
    *outWidth = width;
    *outHeight = width * (float)PICKER_TEX_H / (float)PICKER_TEX_W;

    XrPosef pose = furniturePose(ctx);
    Vec3 local = { 0.0f, 0.0f, 0.06f };
    Vec3 offset = quatRotate(pose.orientation, local);
    pose.position.x += offset.x;
    pose.position.y += offset.y;
    pose.position.z += offset.z;
    return pose;
}

// Round 9: the settings panel no longer stands over the picture on its cog
// button but beside the picture, right of it, top aligned, a little turned
// towards the seat (panelDefaultLocal), until it is grabbed and set down
// somewhere else, on the picture (tethered, following it) or free in the
// room, the keyboard's way (xr_panelplace.h). Its width is a share of the
// picture's furniture as before, times the scale a corner drag leaves.
// Round 11: a panel's placement as it applies now: one tethered to the
// picture hangs at its default place beside the near copy while the
// controls are apart from the picture (its offset was in the picture's
// metres); a free one stays where it is
PanelPlace panelPlaceNow(XrCtx* ctx, int panel) {
    PanelPlace p = ctx->panelPlace[panel];
    if (uiPlaceNow(ctx) != UI_PLACE_PICTURE && p.mode != KB_PLACE_FREE) {
        p.tetherValid = 0;
        p.scale = 1.0f;
    }
    return p;
}

float cogDefaultWidth(XrCtx* ctx) {
    return furnitureWidth(ctx) * COG_WIDTH_FRAC;
}

XrPosef cogPlacedPose(XrCtx* ctx, float* outWidth, float* outHeight) {
    float def = cogDefaultWidth(ctx);
    float aspect = (float)COG_TEX_H / (float)COG_TEX_W;
    XrPosef local = panelDefaultLocal(PANEL_COG, furnitureWidth(ctx), furnitureHeight(ctx), def,
                                      def * aspect);
    float w = def;
    PanelPlace place = panelPlaceNow(ctx, PANEL_COG);
    XrPosef pose = panelPlacePose(&place, furniturePose(ctx), local, def, &w);
    *outWidth = w;
    *outHeight = w * aspect;
    return pose;
}

XrPosef cogPanelPose(XrCtx* ctx, float* outWidth, float* outHeight) {
    return cogPlacedPose(ctx, outWidth, outHeight);
}

// Round 9: the stats left of the picture the same way. Their size follows
// their lines (OverlayLayout), so what is placed is the width a texture
// line of OVERLAY_REF_WIDTH pixels takes, by default the share of the
// picture it always had
float statsDefaultUnit(XrCtx* ctx) {
    return furnitureWidth(ctx) * OVERLAY_SCREEN_SHARE;
}

XrPosef statsPlacedPose(XrCtx* ctx, float* outWidth, float* outHeight) {
    int usedW = ctx->overlayUsedW > 0 ? ctx->overlayUsedW : OVERLAY_WIDTH;
    int usedH = ctx->overlayUsedH > 0 ? ctx->overlayUsedH : OVERLAY_HEIGHT;
    float def = statsDefaultUnit(ctx);
    float wFrac = (float)usedW / (float)OVERLAY_REF_WIDTH;
    float hFrac = (float)usedH / (float)OVERLAY_REF_WIDTH;
    XrPosef local = panelDefaultLocal(PANEL_STATS, furnitureWidth(ctx), furnitureHeight(ctx),
                                      def * wFrac, def * hFrac);
    float unit = def;
    PanelPlace place = panelPlaceNow(ctx, PANEL_STATS);
    XrPosef pose = panelPlacePose(&place, furniturePose(ctx), local, def, &unit);
    *outWidth = unit * wFrac;
    *outHeight = unit * hFrac;
    return pose;
}

// Keeps where a panel hangs now as its placement, and marks it for Java.
// Round 11: with the controls apart from the picture a panel set down stays
// where it was set in the room (free), since an offset from the near copy
// would mean nothing on the picture again
void panelStore(XrCtx* ctx, int panel) {
    if (uiPlaceNow(ctx) != UI_PLACE_PICTURE) {
        ctx->panelPlace[panel].mode = KB_PLACE_FREE;
    }
    if (panel == PANEL_COG) {
        panelPlaceStore(&ctx->panelPlace[PANEL_COG], furniturePose(ctx), ctx->cogPose, ctx->cogW,
                        cogDefaultWidth(ctx));
    }
    else {
        int usedW = ctx->overlayUsedW > 0 ? ctx->overlayUsedW : OVERLAY_WIDTH;
        float unit = ctx->statsW * (float)OVERLAY_REF_WIDTH / (float)usedW;
        panelPlaceStore(&ctx->panelPlace[PANEL_STATS], furniturePose(ctx), ctx->statsPose, unit,
                        statsDefaultUnit(ctx));
    }
    ctx->panelPlaceDirty |= 1 << panel;
}

// The width of the whole sheet, numpad and all, the keyboard opens at under
// the picture
float kbDefaultUnit(XrCtx* ctx) {
    return furnitureWidth(ctx) * KB_WIDTH_FRAC;
}

// The width of the whole sheet as it hangs now: a scale of the default on
// the picture, its own in metres free
float kbUnitWidth(XrCtx* ctx) {
    if (ctx->kbPlaceMode == KB_PLACE_FREE && ctx->kbFreeValid && ctx->kbFreeUnit > 0.0f) {
        return ctx->kbFreeUnit;
    }
    float scale = ctx->kbScale > 0.0f ? ctx->kbScale : 1.0f;
    return kbDefaultUnit(ctx) * scale;
}

// Keeps where the keyboard is now as its placement in the mode it is in, and
// marks it for Java to store
void kbStorePlacement(XrCtx* ctx) {
    // Round 11: set down while the controls are apart from the picture, it
    // stays where it was set (see panelStore)
    if (uiPlaceNow(ctx) != UI_PLACE_PICTURE && ctx->kbPlaceMode != KB_PLACE_FREE) {
        ctx->kbFreeUnit = kbUnitWidth(ctx);
        ctx->kbPlaceMode = KB_PLACE_FREE;
    }
    if (ctx->kbPlaceMode == KB_PLACE_FREE) {
        ctx->kbFreePose = ctx->kbPose;
        ctx->kbFreeUnit = kbUnitWidth(ctx);
        ctx->kbFreeValid = 1;
    }
    else {
        ctx->kbTetherLocal = kbRelative(furniturePose(ctx), ctx->kbPose);
        ctx->kbTetherValid = 1;
    }
    ctx->kbPlaceDirty = 1;
}

// On the picture or free, from where it is now, so switching never moves it
void kbSetPlaceMode(XrCtx* ctx, int mode) {
    if (mode == ctx->kbPlaceMode) {
        return;
    }
    float unit = kbUnitWidth(ctx);
    ctx->kbPlaceMode = mode;
    if (mode == KB_PLACE_FREE) {
        ctx->kbFreeUnit = unit;
    }
    else {
        ctx->kbScale = kbClampScale(unit / fmaxf(kbDefaultUnit(ctx), 1e-3f));
    }
    kbStorePlacement(ctx);
    LOGEV("keyboard %s, %.2f m wide", mode == KB_PLACE_FREE ? "free" : "on the picture", unit);
}

// The keyboard hangs under the screen, centred on it, in the band the move bar
// lives in, until it is grabbed and set down somewhere else. Wider than the
// settings panel and squarer, so it wants the middle rather than a corner. On
// the picture it keeps its place in the picture's frame and follows it; free
// it stays where it was set down.
XrPosef kbPanelPose(XrCtx* ctx, float* outWidth, float* outHeight) {
    float frameWidth = furnitureWidth(ctx);
    float width, height;
    kbPanelSize(kbUnitWidth(ctx), ctx->kbCropW[ctx->kbState], &width, &height);
    *outWidth = width;
    *outHeight = height;
    if (ctx->kbPlaceMode == KB_PLACE_FREE && ctx->kbFreeValid) {
        return ctx->kbFreePose;
    }
    if (ctx->kbPlaceMode == KB_PLACE_TETHERED && ctx->kbTetherValid
            && uiPlaceNow(ctx) == UI_PLACE_PICTURE) {
        return kbCompose(furniturePose(ctx), ctx->kbTetherLocal);
    }

    // Top edge the same distance under the picture that the bar sits at
    XrPosef local = kbDefaultLocal(frameWidth, furnitureHeight(ctx), height, BAR_GAP_FRAC);
    return kbCompose(furniturePose(ctx), local);
}

// Which key a point on the panel is inside, or -1. The rectangles are the
// whole of what this side knows about the layout, so a row of them is all
// there is to search. A blank on the sheet showing is no key at all.
int kbKeyAt(XrCtx* ctx, float u, float v) {
    int found = -1;
    int state = ctx->kbState;
    for (int i = 0; i < ctx->kbKeyCount[state]; i++) {
        if (ctx->kbCodes[state][i] == 0) {
            continue;
        }
        const float* r = &ctx->kbKeyRects[state][i * 4];
        if (u >= r[0] && u <= r[2] && v >= r[1] && v <= r[3]) {
            found = i;
        }
    }
    return found;
}

// Whether head aim can act at all: the screen locked to the head, which a
// room overrides. Its bar button only shows then, and its rows on the panel
// are greyed otherwise.
int headAimCanAct(XrCtx* ctx) {
    return ctx->headLockedPref && roomEffective(ctx) <= 0;
}

// Head aim on or off for the rest of the session, from the bar or the Display
// tab. Nothing is stored: the setting is what the next session starts from.
void setHeadAimOn(XrCtx* ctx, int on, const char* from) {
    on = on ? 1 : 0;
    if (headAimSwitchOn(ctx->headAimSetting, ctx->headAimFlipped) == on) {
        return;
    }
    ctx->headAimFlipped = headAimFlipFor(ctx->headAimSetting, on);
    LOGEV("head aim %s from %s", on ? "on" : "off", from);
}

// Gamepad mode on or off for the rest of the session, from the shortcut on the
// controllers, the bar or the Display tab, and the toast says which. Nothing is
// stored: the next session starts as the pointer again. Going on, the input
// pass puts the panels away, since nothing on the controllers can reach one
// now. Going off, a trigger still held is taken as already down and kept from
// the host, so the pointer's first frame does not click wherever the ray
// happens to be.
void setPadMode(XrCtx* ctx, int on, const char* from) {
    on = on ? 1 : 0;
    if (ctx->padMode == on) {
        return;
    }
    ctx->padMode = on;
    if (on) {
        ctx->padPutAway = 1;
    }
    else {
        for (int h = 0; h < HAND_COUNT; h++) {
            if (ctx->profileKind[h] == PROFILE_CONTROLLER && ctx->padRead[h].trigger >= PRESS_ON) {
                ctx->triggerDown[h] = 1;
                ctx->triggerSwallowed[h] = 1;
            }
        }
    }
    LOGEV("controllers: %s from %s", on ? "gamepad mode" : "pointer mode", from);
    noticePush(&ctx->notices, on ? TOAST_GAMEPAD_MODE : TOAST_POINTER_MODE, 0);
}

// The ray on or off for the rest of the session, from the bar or the Display
// tab. Nothing is stored: the setting is what the next session starts from.
void setRayOn(XrCtx* ctx, int on, const char* from) {
    on = on ? 1 : 0;
    if (raySwitchOn(ctx->raySetting, ctx->rayFlipped) == on) {
        return;
    }
    ctx->rayFlipped = rayFlipFor(ctx->raySetting, on);
    LOGEV("ray %s from %s%s", on ? "on" : "off", from,
          on ? "" : ", the dot stays and presses land as before");
}

// Whether one of the panels is up: the settings panel, the picker, the
// keyboard, the exit prompt, the report sheet, the hand lock hint or the Ko-fi
// sheet. The ray comes back for them while it is switched off.
int panelUp(XrCtx* ctx) {
    return ctx->cogOpen || ctx->pickerOpen || ctx->kbOpen || ctx->exitConfirmOpen
            || ctx->reportOpen || ctx->hintOpen || ctx->kofiOpen;
}

// The 3D on or off for the rest of the session, from the bar or the 3D tab.
// Takes effect on the next draw, which is asked for now so a picture standing
// still shows it too. Coming back on with a model running, the warp waits
// flat for a map of what is on screen now rather than picking up with the
// one left from whenever it went off.
void setStereoLive(XrCtx* ctx, int on, const char* from) {
    on = on ? 1 : 0;
    if (ctx->stereoMode == DEPTH_MODE_OFF || ctx->stereoLive == on) {
        return;
    }
    ctx->stereoLive = on;
    ctx->warpRedraw = 1;
    ctx->stereoWaiting = on && ctx->stereoMode == DEPTH_MODE_MODEL;
    ctx->stereoWaitIndex = atomic_load_explicit(&ctx->depthStagedIndex, memory_order_acquire);
    ctx->stereoWaitNs = nowNs();
    // The shift test measures again in the new state
    ctx->barTestFramesLogged = 0;
    LOGEV("3d %s from %s", on ? "on" : "off", from);
}

// The prompt stands on the button that opened it, the way the settings panel
// stands on the cog. Frozen for as long as it is up for the same reason: the
// screen can still be dragged behind it, and the two buttons must not move out
// from under the ray on the way to a press.
XrPosef exitPromptPose(XrCtx* ctx, float* outWidth, float* outHeight) {
    float frameWidth = furnitureWidth(ctx);
    float width = frameWidth * EXIT_WIDTH_FRAC;
    float height = width * (float)EXIT_TEX_H / (float)EXIT_TEX_W;
    *outWidth = width;
    *outHeight = height;

    Vec3 button;
    float side;
    barSlotPlacement(BAR_SLOT_EXIT, frameWidth, furnitureHeight(ctx), &button, &side);

    Vec3 local;
    local.x = button.x;
    local.y = button.y + side * 0.5f + frameWidth * ENV_GAP_FRAC + height * 0.5f;
    local.z = 0.05f;

    XrPosef pose = furniturePose(ctx);
    Vec3 offset = quatRotate(pose.orientation, local);
    pose.position.x += offset.x;
    pose.position.y += offset.y;
    pose.position.z += offset.z;
    return pose;
}

// The report sheet stands over the middle of the picture's bottom edge, just
// clear of it, so the keyboard hanging under the picture is right below it
// and the two read as one form. Frozen while it is up, like the prompt.
XrPosef reportSheetPose(XrCtx* ctx, float* outWidth, float* outHeight) {
    float frameWidth = furnitureWidth(ctx);
    float width = frameWidth * REPORT_WIDTH_FRAC;
    float height = width * (float)REPORT_TEX_H / (float)REPORT_TEX_W;
    *outWidth = width;
    *outHeight = height;

    Vec3 local;
    local.x = 0.0f;
    local.y = -furnitureHeight(ctx) * 0.5f + height * 0.5f + frameWidth * 0.01f;
    local.z = 0.06f;

    XrPosef pose = furniturePose(ctx);
    Vec3 offset = quatRotate(pose.orientation, local);
    pose.position.x += offset.x;
    pose.position.y += offset.y;
    pose.position.z += offset.z;
    return pose;
}

// The hand lock hint stands over the middle of the picture, a little in front
// of it, where it is seen whatever the hand is pointing at. Frozen while it is
// up, like the prompt.
XrPosef handHintPose(XrCtx* ctx, float* outWidth, float* outHeight) {
    float width = furnitureWidth(ctx) * HINT_WIDTH_FRAC;
    float height = width * (float)HINT_TEX_H / (float)HINT_TEX_W;
    *outWidth = width;
    *outHeight = height;

    Vec3 local = { 0.0f, 0.0f, 0.06f };
    XrPosef pose = furniturePose(ctx);
    Vec3 offset = quatRotate(pose.orientation, local);
    pose.position.x += offset.x;
    pose.position.y += offset.y;
    pose.position.z += offset.z;
    return pose;
}

// The Ko-fi sheet stands where the hint does, over the middle of the picture
// and a little in front of it. Frozen while it is up, like the prompt.
XrPosef kofiSheetPose(XrCtx* ctx, float* outWidth, float* outHeight) {
    float width = furnitureWidth(ctx) * KOFI_WIDTH_FRAC;
    float height = width * (float)KOFI_TEX_H / (float)KOFI_TEX_W;
    *outWidth = width;
    *outHeight = height;

    Vec3 local = { 0.0f, 0.0f, 0.06f };
    XrPosef pose = furniturePose(ctx);
    Vec3 offset = quatRotate(pose.orientation, local);
    pose.position.x += offset.x;
    pose.position.y += offset.y;
    pose.position.z += offset.z;
    return pose;
}

// Which of the prompt's two buttons a point is on, in the sheet's own
// coordinates. Everything else on it is a question and a background.
int exitPromptZone(float u, float v) {
    if (v < EXIT_BTN_T || v > EXIT_BTN_B) {
        return EXIT_ZONE_NONE;
    }
    if (u >= EXIT_EXIT_L && u <= EXIT_EXIT_R) {
        return EXIT_ZONE_EXIT;
    }
    if (u >= EXIT_CANCEL_L && u <= EXIT_CANCEL_R) {
        return EXIT_ZONE_CANCEL;
    }
    return EXIT_ZONE_NONE;
}

// How many rows a face has, whatever kind they are
int cogTabRowCount(int face) {
    if (cogFaceIsDio(face)) {
        return cogDioPage(face) == TUNE_PAGE_PRESETS ? COG_PRESET_ROWS
                : 1 + tunePageRows(cogDioPage(face));
    }
    if (face == COG_TAB_SCREEN) {
        return COG_SCREEN_ROW_COUNT;
    }
    if (face == COG_TAB_3D) {
        return COG_ROW3D_COUNT;
    }
    if (face == COG_FACE_ROOM) {
        return COG_ROOM_ROW_COUNT;
    }
    if (face == COG_TAB_PICTURE) {
        return PICTURE_VALUES;
    }
    if (face == COG_TAB_ABOUT) {
        return 0;
    }
    // The option rows, then the glow level track under them
    return COG_DISPLAY_SLIDER_ROW + 1;
}

// Whether a row is a track to drag rather than a row of cells to press
int cogRowIsTrack(int face, int row) {
    if (cogFaceIsDio(face)) {
        return row != COG_DIO_ROW_PAGE && cogDioPage(face) != TUNE_PAGE_PRESETS;
    }
    if (face == COG_TAB_DISPLAY) {
        return row == COG_DISPLAY_SLIDER_ROW;
    }
    if (face == COG_FACE_ROOM) {
        return row != COG_ROOM_ROW_GLOW && row != COG_ROOM_ROW_LIGHT;
    }
    if (face == COG_TAB_3D) {
        return row == COG_ROW3D_SEPARATION || row == COG_ROW3D_CONVERGENCE;
    }
    return 1;
}

// How many cells a row of cells has, on whichever face it is
int cogRowCells(int face, int row) {
    if (cogFaceIsDio(face)) {
        return row == COG_DIO_ROW_PAGE ? COG_DIO_PAGES
                : row == COG_PRESET_ROW_BUILTIN ? TUNE_BUILTINS : TUNE_SLOTS;
    }
    if (face == COG_FACE_ROOM) {
        return COG_ROOM_SWITCH_CELLS;
    }
    if (face == COG_TAB_3D) {
        if (row == COG_ROW3D_DETAIL) {
            return DETAIL_CELLS;
        }
        if (row == COG_ROW3D_HOLES) {
            return HOLE_FILL_COUNT;
        }
        if (row == COG_ROW3D_NET) {
            return NET_CELLS;
        }
        if (row == COG_ROW3D_VIEW) {
            return DIORAMA_CELLS;
        }
        if (row == COG_ROW3D_CROP) {
            return CROP_MODE_COUNT;
        }
        if (row == COG_ROW3D_RATE) {
            return DEPTH_RATE_CELLS;
        }
        return row == COG_ROW3D_PRESET ? COG_PRESET_CELLS : COG_STEREO_CELLS;
    }
    return cogOptionCells(row);
}

// Whether a row can do anything here. A dead row is drawn greyed, carries no
// thumb and takes no press, so the art, the layers and the hit test all ask.
int cogRowLive(XrCtx* ctx, int face, int row) {
    // The pages always switch; every value needs the depth model, in either
    // view, and is live in both
    // Round 9: and a value that waits on another (tuneLive) is greyed until
    // that one lets it act, as the presets are always live
    if (cogFaceIsDio(face)) {
        if (row == COG_DIO_ROW_PAGE || cogDioPage(face) == TUNE_PAGE_PRESETS) {
            return 1;
        }
        int id = cogDioTune(face, row);
        return ctx->stereoMode == DEPTH_MODE_MODEL && id >= 0
                && tuneLive(id, ctx->tune, ctx->dio.set.on);
    }
    // Curving needs a layer type this runtime may not have
    if (face == COG_TAB_SCREEN && row == COG_SLIDER_CURVE) {
        return ctx->cylinderSupported;
    }
    // Head aim only acts with the screen locked to the head, which on the
    // screen tab is never in a room, since that face is the Room tab there
    if (face == COG_TAB_SCREEN
            && (row == COG_SLIDER_AIM_SENSITIVITY || row == COG_SLIDER_AIM_DEADZONE)) {
        return ctx->headLockedPref;
    }
    if (face == COG_TAB_DISPLAY && row == COG_OPTION_HEAD_AIM) {
        return headAimCanAct(ctx);
    }
    // The crop is the picture's, so it is live with or without the 3D
    if (face == COG_TAB_3D && row == COG_ROW3D_CROP) {
        return 1;
    }
    if (face == COG_TAB_3D && row == COG_ROW3D_DETAIL) {
        return ctx->stereoMode == DEPTH_MODE_MODEL && ctx->depthDetailLive;
    }
    if (face == COG_TAB_3D
            && (row == COG_ROW3D_RATE || row == COG_ROW3D_HOLES || row == COG_ROW3D_NET
                || row == COG_ROW3D_VIEW)) {
        return ctx->stereoMode == DEPTH_MODE_MODEL;
    }
    // With stereo off there is nothing for any 3D row to move or switch
    if (face == COG_TAB_3D) {
        return ctx->stereoMode != DEPTH_MODE_OFF;
    }
    // A room built around its picture keeps it at the whole of its anchor
    if (face == COG_FACE_ROOM && row == COG_ROOM_ROW_SIZE) {
        return roomResizable(roomFaceStyle(ctx));
    }
    return 1;
}

// Where a slider's thumb sits along its track, 0 at the left end and 1 at the
// right. Read back from the thing the slider controls rather than stored, so
// dragging the screen about cannot leave the panel disagreeing with it.
float cogSliderValue(XrCtx* ctx, int face, int slider) {
    XrVector3f p = ctx->screenPose.position;
    float t = 0.0f;

    if (cogFaceIsDio(face)) {
        int id = cogDioTune(face, slider);
        t = id >= 0 ? tunePlace(id, tuneGet(ctx, id)) : 0.0f;
    }
    else if (face == COG_TAB_DISPLAY) {
        // Only one row on this tab has a thumb, so which one it is does not
        // need asking
        t = ctx->ambiIntensity;
    }
    else if (face == COG_FACE_ROOM) {
        // The room showing's own values, so the thumbs move when the picker
        // moves to another room
        int style = roomFaceStyle(ctx);
        if (style == 0) {
            return 0.0f;
        }
        if (slider == COG_ROOM_ROW_BRIGHTNESS) {
            t = lanePlace(ctx->roomBrightness[style], ROOM_BRIGHTNESS_MIN, ROOM_BRIGHTNESS_MAX);
        }
        else if (slider == COG_ROOM_ROW_LIGHT_LEVEL) {
            t = lanePlace(ctx->roomLightLevel[style], ROOM_LIGHT_MIN, ROOM_LIGHT_MAX);
        }
        else if (slider == COG_ROOM_ROW_SIZE) {
            // A quarter of the room's screen at the left end, all of it at the
            // right
            t = lanePlace(roomScreenPercent(ctx, style), ROOM_SCREEN_MIN, ROOM_SCREEN_MAX);
        }
    }
    else if (face == COG_TAB_3D) {
        if (slider == COG_ROW3D_SEPARATION) {
            t = ctx->separationCurrent / COG_SEP_MAX;
        }
        else if (slider == COG_ROW3D_CONVERGENCE) {
            t = ctx->convergence;
        }
    }
    else if (face == COG_TAB_PICTURE) {
        if (slider >= 0 && slider < PICTURE_VALUES) {
            t = lanePlace(ctx->pictureUnits[slider], pictureMin(slider), pictureMax(slider));
        }
    }
    else if (slider == COG_SLIDER_DISTANCE) {
        float d = sqrtf(p.x * p.x + p.y * p.y + p.z * p.z);
        t = (d - COG_DIST_MIN) / (COG_DIST_MAX - COG_DIST_MIN);
    }
    else if (slider == COG_SLIDER_HEIGHT) {
        t = (p.y - COG_HEIGHT_MIN) / (COG_HEIGHT_MAX - COG_HEIGHT_MIN);
    }
    else if (slider == COG_SLIDER_TILT) {
        // Level sits at the middle of the track
        t = (screenPitch(ctx) + COG_TILT_MAX) / (2.0f * COG_TILT_MAX);
    }
    else if (slider == COG_SLIDER_ROTATE) {
        // Reversed against the others: the right hand end turns the picture
        // clockwise, which lowers the right edge that screenRoll counts as
        // positive. Level sits at the middle either way.
        t = (COG_ROLL_MAX - screenRoll(ctx)) / (2.0f * COG_ROLL_MAX);
    }
    else if (slider == COG_SLIDER_CURVE) {
        t = effectiveCurvature(ctx);
    }
    else if (slider == COG_SLIDER_SIZE) {
        t = (ctx->screenWidth - SCREEN_MIN_WIDTH) / (SCREEN_MAX_WIDTH - SCREEN_MIN_WIDTH);
    }
    else if (slider == COG_SLIDER_AIM_SENSITIVITY) {
        t = lanePlace(ctx->headAimSensitivity, HEAD_AIM_SENSITIVITY_MIN,
                      HEAD_AIM_SENSITIVITY_MAX);
    }
    else if (slider == COG_SLIDER_AIM_DEADZONE) {
        t = lanePlace(ctx->headAimDeadZone, HEAD_AIM_DEADZONE_MIN, HEAD_AIM_DEADZONE_MAX);
    }

    return t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
}

// Applies a point on the track to whatever the row controls. The run the
// thumb travels stops short of the track's ends, where the step buttons are.
void cogApplySlider(XrCtx* ctx, int face, int slider, float pu) {
    float t = cogRunPlace(pu);

    // Whole units of the value's lane, in force at once in either view
    if (cogFaceIsDio(face)) {
        int id = cogDioTune(face, slider);
        if (id >= 0) {
            tuneSet(ctx, id, tuneUnitsAt(id, t));
        }
        return;
    }

    if (face == COG_FACE_ROOM) {
        // Whole units, the ones each preference is stored in, so the thumb
        // shows exactly what gets written when the drag ends. All three are
        // read afresh every frame, so the room changes under the thumb.
        int style = roomFaceStyle(ctx);
        if (style == 0) {
            return;
        }
        if (slider == COG_ROOM_ROW_BRIGHTNESS) {
            ctx->roomBrightness[style] = laneUnits(t, ROOM_BRIGHTNESS_MIN, ROOM_BRIGHTNESS_MAX);
        }
        else if (slider == COG_ROOM_ROW_LIGHT_LEVEL) {
            ctx->roomLightLevel[style] = laneUnits(t, ROOM_LIGHT_MIN, ROOM_LIGHT_MAX);
        }
        else if (slider == COG_ROOM_ROW_SIZE && roomResizable(style)) {
            // About the picture's centre, which the room keeps where it was
            ctx->roomScreen[style] = laneUnits(t, ROOM_SCREEN_MIN, ROOM_SCREEN_MAX);
        }
        return;
    }

    if (face == COG_TAB_DISPLAY) {
        // Five percent steps, so the thumb shows exactly what the preference
        // will be written with when the drag ends
        int units = (int)roundf(t * 20.0f) * 5;
        ctx->ambiIntensity = units / 100.0f;
        return;
    }

    if (face == COG_TAB_PICTURE) {
        // Whole units, so the thumb and the readout show exactly what gets
        // written when the drag ends. The grade is read every frame, so the
        // picture changes under the thumb.
        if (slider >= 0 && slider < PICTURE_VALUES) {
            pictureSet(ctx, slider, laneUnits(t, pictureMin(slider), pictureMax(slider)));
        }
        return;
    }

    if (face == COG_TAB_3D) {
        // Both tracks move something only the 3D shows, so taking hold of
        // either brings it back if it was switched off
        setStereoLive(ctx, 1, "the 3D tab's tracks");
        if (slider == COG_ROW3D_SEPARATION) {
            // Snapped to the units the preference is stored in, so what the
            // thumb shows is exactly what gets written when the drag ends
            ctx->panelSeparation = separationOf(laneUnits(t, 0, COG_SEP_STEPS));
            ctx->separationCurrent = ctx->panelSeparation;
        }
        else if (slider == COG_ROW3D_CONVERGENCE) {
            // Whole percent, same reason
            int units = (int)roundf(t * 100.0f);
            ctx->convergence = units / 100.0f;
        }
        return;
    }

    // Head aim's two, in the whole units they are stored in, read every
    // frame, so the next turn already goes at what the thumb shows
    if (slider == COG_SLIDER_AIM_SENSITIVITY) {
        ctx->headAimSensitivity = laneUnits(t, HEAD_AIM_SENSITIVITY_MIN,
                                            HEAD_AIM_SENSITIVITY_MAX);
        return;
    }
    if (slider == COG_SLIDER_AIM_DEADZONE) {
        ctx->headAimDeadZone = laneUnits(t, HEAD_AIM_DEADZONE_MIN, HEAD_AIM_DEADZONE_MAX);
        return;
    }

    if (slider == COG_SLIDER_DISTANCE) {
        XrVector3f p = ctx->screenPose.position;
        float d = sqrtf(p.x * p.x + p.y * p.y + p.z * p.z);
        float wanted = COG_DIST_MIN + t * (COG_DIST_MAX - COG_DIST_MIN);
        if (d > 0.01f) {
            // Straight out along the line it already sits on, so only how far
            // away it is changes
            float scale = wanted / d;
            ctx->screenPose.position.x = p.x * scale;
            ctx->screenPose.position.y = p.y * scale;
            ctx->screenPose.position.z = p.z * scale;
            // Keeping the arc the same shape as it moves, same reason as the
            // resize path
            ctx->screenRadius *= scale;
        }
        else {
            // Sitting on top of the viewer, so there is no line to follow and
            // straight ahead is the only sensible answer
            ctx->screenPose.position.x = 0.0f;
            ctx->screenPose.position.y = 0.0f;
            ctx->screenPose.position.z = -wanted;
        }
    }
    else if (slider == COG_SLIDER_HEIGHT) {
        // Straight up and down, so raising the screen does not also bring it
        // nearer the way an arc about the viewer would
        ctx->screenPose.position.y = COG_HEIGHT_MIN + t * (COG_HEIGHT_MAX - COG_HEIGHT_MIN);
    }
    else if (slider == COG_SLIDER_TILT) {
        float target = -COG_TILT_MAX + t * (2.0f * COG_TILT_MAX);
        // Level is worth being able to land on exactly, same as the roll row
        if (fabsf(target) < COG_TILT_SNAP) {
            target = 0.0f;
        }
        // Rebuilt from the three angles rather than turned about the local x
        // axis, which stops being horizontal once the picture has been rolled
        // and would swing it round instead of tipping it. Identical result on
        // a level screen, and it lands on the target in one step.
        Vec3 back = { 0.0f, 0.0f, 1.0f };
        Vec3 fwd = quatRotate(ctx->screenPose.orientation, back);
        float yaw = atan2f(fwd.x, fwd.z);
        float roll = screenRoll(ctx);
        // Position untouched, so it tilts about its own centre rather than
        // swinging around the viewer
        ctx->screenPose.orientation = screenOrient(yaw, target, roll);
    }
    else if (slider == COG_SLIDER_ROTATE) {
        // Dragging right turns the picture clockwise as the viewer sees it,
        // the way a rotate right button does. The forward axis points out at
        // the viewer, so a right handed turn about it reads anticlockwise, and
        // the track runs from +max down to -max to match.
        float target = COG_ROLL_MAX - t * (2.0f * COG_ROLL_MAX);
        // Level is the whole point of the row and the track is far too coarse
        // to land on it by hand, so the middle of it clips to exactly zero
        if (fabsf(target) < COG_ROLL_SNAP) {
            target = 0.0f;
        }
        float delta = target - screenRoll(ctx);
        Vec3 fwd = { 0.0f, 0.0f, 1.0f };
        Vec3 axis = quatRotate(ctx->screenPose.orientation, fwd);
        XrQuaternionf turn = axisAngleQuat(axis, delta);
        // Turning about the axis it already faces along leaves the facing
        // alone, so this only rolls: the tilt and the yaw come back unchanged
        ctx->screenPose.orientation = quatNorm(quatMul(turn, ctx->screenPose.orientation));
    }
    else if (slider == COG_SLIDER_CURVE) {
        ctx->panelCurve = t;
        // The radius updatePlacement would have picked for this curve, so a
        // reseed later agrees with what is on screen now
        XrVector3f p = ctx->screenPose.position;
        float d = sqrtf(p.x * p.x + p.y * p.y + p.z * p.z);
        ctx->screenRadius = d * (1.0f + 3.0f * (1.0f - t));
    }
    else if (slider == COG_SLIDER_SIZE) {
        float wanted = SCREEN_MIN_WIDTH + t * (SCREEN_MAX_WIDTH - SCREEN_MIN_WIDTH);
        if (ctx->screenWidth > 0.01f) {
            // Keeping the arc the same shape rather than flattening as it
            // grows, same rule the corner resize follows
            ctx->screenRadius *= wanted / ctx->screenWidth;
        }
        // Centre and facing untouched, so it grows about the middle rather
        // than away from a corner
        ctx->screenWidth = wanted;
    }
}

// The option rows on the display tab are a row of cells rather than a track
int cogOptionCells(int option) {
    if (option == COG_OPTION_SHARPEN) {
        return COG_SHARPEN_CELLS;
    }
    if (option == COG_OPTION_SUPERSAMPLE) {
        return COG_SUPERSAMPLE_CELLS;
    }
    if (option == COG_OPTION_HEAD_LOCK) {
        return COG_HEAD_LOCK_CELLS;
    }
    if (option == COG_OPTION_HEAD_AIM) {
        return COG_HEAD_AIM_CELLS;
    }
    if (option == COG_OPTION_GAMEPAD) {
        return COG_GAMEPAD_CELLS;
    }
    if (option == COG_OPTION_POINTER_SLEEP) {
        return COG_POINTER_SLEEP_CELLS;
    }
    if (option == COG_OPTION_RAY) {
        return COG_RAY_CELLS;
    }
    if (option == COG_OPTION_CONTROLLERS) {
        return COG_CONTROLLERS_CELLS;
    }
    if (option == COG_OPTION_CLICK_SOUND) {
        return COG_CLICK_SOUND_CELLS;
    }
    if (option == COG_OPTION_AMBILIGHT) {
        return COG_AMBI_CELLS;
    }
    if (option == COG_OPTION_ROOM_LIGHT) {
        return COG_ROOM_LIGHT_CELLS;
    }
    return COG_STATS_CELLS;
}

// Which cell of a row is the one in force. Head lock is the one value this side
// does not keep: it arrives with the frame, and reading it back means the ring
// still tells the truth if something outside the panel changes it.
int cogOptionValue(XrCtx* ctx, int option, int headLocked) {
    if (option == COG_OPTION_SHARPEN) {
        return ctx->sharpenMode;
    }
    if (option == COG_OPTION_SUPERSAMPLE) {
        return ctx->supersampleMode;
    }
    if (option == COG_OPTION_HEAD_LOCK) {
        return headLocked ? 1 : 0;
    }
    if (option == COG_OPTION_HEAD_AIM) {
        // The switch as it stands, whether or not it can act just now
        return headAimSwitchOn(ctx->headAimSetting, ctx->headAimFlipped);
    }
    if (option == COG_OPTION_GAMEPAD) {
        return ctx->padMode ? 1 : 0;
    }
    if (option == COG_OPTION_POINTER_SLEEP) {
        return ctx->pointerSleepOn ? 1 : 0;
    }
    if (option == COG_OPTION_RAY) {
        // The switch as it stands, with no regard for the panel that is up
        // and bringing the beam back while it is
        return raySwitchOn(ctx->raySetting, ctx->rayFlipped);
    }
    if (option == COG_OPTION_CONTROLLERS) {
        return ctx->modelOn ? 1 : 0;
    }
    if (option == COG_OPTION_CLICK_SOUND) {
        return ctx->clickSoundOn ? 1 : 0;
    }
    if (option == COG_OPTION_AMBILIGHT) {
        // The switch in force, which in a room is the room's own
        return roomGlowOn(ctx, roomEffective(ctx)) ? 1 : 0;
    }
    if (option == COG_OPTION_ROOM_LIGHT) {
        return ctx->roomLightOn ? 1 : 0;
    }
    return ctx->overlayVisible ? 1 : 0;
}

// Takes effect here and now, and hands back the setting id so the frame can
// tell Java to store it too. Both of these are read fresh every frame by the
// code that acts on them, so there is nothing to restart.
int cogApplyOption(XrCtx* ctx, int option, int cell) {
    if (option == COG_OPTION_SHARPEN) {
        ctx->sharpenMode = cell;
        return SETTING_SHARPEN;
    }
    if (option == COG_OPTION_SUPERSAMPLE) {
        ctx->supersampleMode = cell;
        return SETTING_SUPERSAMPLE;
    }
    if (option == COG_OPTION_STATS) {
        ctx->overlayVisible = cell != 0;
        return SETTING_STATS;
    }
    if (option == COG_OPTION_HEAD_LOCK) {
        // Nothing to set here: Java writes the preference it already hands down
        // every frame, and the space is picked from that value on the next one.
        // Left live inside a room like the screen light row, since the picker
        // can drop the room at any moment. In one the wall wins and the screen
        // stays put whatever this says.
        LOGEV("head lock %s from the panel", cell != 0 ? "on" : "off");
        return SETTING_HEAD_LOCK;
    }
    if (option == COG_OPTION_HEAD_AIM) {
        // The bar button's switch, for this session only, so nothing goes to
        // Java to store
        setHeadAimOn(ctx, cell != 0, "the Display tab");
        return -1;
    }
    if (option == COG_OPTION_GAMEPAD) {
        // The bar button's switch too. Gamepad puts the panel away with the
        // others, since the controllers cannot reach it any more.
        setPadMode(ctx, cell != 0, "the Display tab");
        return -1;
    }
    if (option == COG_OPTION_POINTER_SLEEP) {
        // Set here as well as handed to Java, which hands it back down with
        // the next frame, so the ring moves on the press
        ctx->pointerSleepOn = cell != 0;
        LOGEV("pointer sleep %s from the panel", cell != 0 ? "on" : "off");
        return SETTING_POINTER_SLEEP;
    }
    if (option == COG_OPTION_RAY) {
        // The bar button's switch, for this session only, so nothing goes to
        // Java to store
        setRayOn(ctx, cell != 0, "the Display tab");
        return -1;
    }
    if (option == COG_OPTION_CONTROLLERS) {
        // Drawn from the next frame, and stored like the rows around it
        ctx->modelOn = cell != 0;
        LOGEV("controller model %s from the panel", cell != 0 ? "on" : "off");
        return SETTING_CONTROLLER_MODEL;
    }
    if (option == COG_OPTION_CLICK_SOUND) {
        // Java plays it, and takes the switch from the setting this hands it
        ctx->clickSoundOn = cell != 0;
        LOGEV("click sound %s from the panel", cell != 0 ? "on" : "off");
        return SETTING_CLICK_SOUND;
    }
    if (option == COG_OPTION_AMBILIGHT) {
        // In a room this is the same switch the Room tab's glow row is, so the
        // two can never disagree about what is on
        int style = roomFaceStyle(ctx);
        if (style != 0) {
            ctx->roomGlow[style] = cell != 0;
            LOGEV("room %d glow %s from the panel", style, cell != 0 ? "on" : "off");
            return SETTING_ROOM_GLOW;
        }
        ctx->ambilightOn = cell != 0;
        LOGEV("ambilight %s from the panel", ctx->ambilightOn ? "on" : "off");
        return SETTING_AMBILIGHT;
    }
    if (option == COG_OPTION_ROOM_LIGHT) {
        ctx->roomLightOn = cell != 0;
        LOGEV("room light %s from the panel", ctx->roomLightOn ? "on" : "off");
        return SETTING_ROOM_LIGHT;
    }
    return -1;
}

// The Room tab's two rows of cells: the room's own glow, and the screen light,
// which is one switch for every room and the same one the display tab has
int cogRoomCellValue(XrCtx* ctx, int row) {
    if (row == COG_ROOM_ROW_GLOW) {
        return roomGlowOn(ctx, roomEffective(ctx)) ? 1 : 0;
    }
    return ctx->roomLightOn ? 1 : 0;
}

// Applied here and now, and handed to Java to store in the same frame. The
// glow is written under the room showing, which IN_SETTING_ROOM names.
void cogApplyRoomCell(XrCtx* ctx, int row, int cell, float* out) {
    int id = row == COG_ROOM_ROW_GLOW ? cogApplyOption(ctx, COG_OPTION_AMBILIGHT, cell)
                                      : cogApplyOption(ctx, COG_OPTION_ROOM_LIGHT, cell);
    out[IN_SETTING] = (float)id;
    out[IN_SETTING_VALUE] = (float)cell;
}

// Which cell of a row of cells on the Room or 3D tab is in force, or -1 where
// none is. A separation dragged to somewhere between the presets is none of
// them, so their row carries no ring.
int cogCellInForce(XrCtx* ctx, int face, int row) {
    if (cogFaceIsDio(face)) {
        return row == COG_DIO_ROW_PAGE ? cogDioPage(face) : -1;
    }
    if (face == COG_FACE_ROOM) {
        return cogRoomCellValue(ctx, row);
    }
    if (face == COG_TAB_3D && row == COG_ROW3D_PRESET) {
        return cogPresetAt(separationUnits(ctx->separationCurrent), ctx->presetUnits);
    }
    if (face == COG_TAB_3D && row == COG_ROW3D_SWITCH) {
        return ctx->stereoLive ? 1 : 0;
    }
    if (face == COG_TAB_3D && row == COG_ROW3D_DETAIL) {
        return ctx->depthDetailCell;
    }
    if (face == COG_TAB_3D && row == COG_ROW3D_CROP) {
        return ctx->cropModeCell;
    }
    if (face == COG_TAB_3D && row == COG_ROW3D_RATE) {
        return ctx->depthRateCell;
    }
    if (face == COG_TAB_3D && row == COG_ROW3D_HOLES) {
        return ctx->holeFill;
    }
    if (face == COG_TAB_3D && row == COG_ROW3D_NET) {
        return atomic_load_explicit(&ctx->net.cell, memory_order_relaxed);
    }
    if (face == COG_TAB_3D && row == COG_ROW3D_VIEW) {
        return ctx->dio.set.on ? DIORAMA_CELL_DIORAMA
                : ctx->realSize ? DIORAMA_CELL_REAL : DIORAMA_CELL_SCREEN;
    }
    return -1;
}

// The switch is the bar button's, for this session only, so nothing goes to
// Java to store. A preset writes its separation the way letting go of the
// track there would, so it goes to the preference by the same road, and it
// brings the 3D back if it was off, since a strength is something to see.
static void cogApply3dCell(XrCtx* ctx, int row, int cell, float* out) {
    static const char* const PRESET_NAMES[COG_PRESET_CELLS] = {
        "Comfort", "Balanced", "Strong"
    };
    if (row == COG_ROW3D_SWITCH) {
        setStereoLive(ctx, cell != 0, "the 3D tab");
        return;
    }
    // Both go to Java, which swaps the model's export or works the crop out
    // and stores the choice; the ring moves here at once
    // The step cells move whatever runs and never ring, so Java sets the
    // ring back once it has worked the new short side out
    if (row == COG_ROW3D_DETAIL && cell >= 0 && cell < DETAIL_CELLS) {
        if (cell != DETAIL_CELL_DOWN && cell != DETAIL_CELL_UP) {
            ctx->depthDetailCell = cell;
        }
        out[IN_SETTING] = (float)SETTING_DEPTH_DETAIL;
        out[IN_SETTING_VALUE] = (float)cell;
        LOGEV("depth detail %d from the panel", cell);
        return;
    }
    if (row == COG_ROW3D_CROP && cell >= 0 && cell < CROP_MODE_COUNT) {
        ctx->cropModeCell = cell;
        out[IN_SETTING] = (float)SETTING_CROP_MODE;
        out[IN_SETTING_VALUE] = (float)cell;
        LOGEV("picture crop mode %d from the panel", cell);
        return;
    }
    // Takes effect here at once; Java only stores it
    if (row == COG_ROW3D_HOLES && cell >= 0 && cell < HOLE_FILL_COUNT) {
        ctx->holeFill = cell;
        ctx->tune[TUNE_HOLES] = cell;
        out[IN_SETTING] = (float)SETTING_HOLE_FILL;
        out[IN_SETTING_VALUE] = (float)cell;
        LOGEV("hole fill %d from the panel", cell);
        return;
    }
    // Java steps the network's short side or rate, stores them and says so;
    // the ring follows once it has set the rate
    if (row == COG_ROW3D_NET && cell >= 0 && cell < NET_CELLS) {
        out[IN_SETTING] = (float)SETTING_NET_FILL;
        out[IN_SETTING_VALUE] = (float)cell;
        LOGEV("inpaint net cell %d from the panel", cell);
        return;
    }
    // The mode is in force here at once and Java stores it; the steps of the
    // grid, relief, cut and curve are Java's, which hands the values back
    if (row == COG_ROW3D_VIEW && cell >= 0 && cell < DIORAMA_CELLS) {
        if (cell == DIORAMA_CELL_SCREEN || cell == DIORAMA_CELL_DIORAMA
                || cell == DIORAMA_CELL_REAL) {
            setView(ctx, cell == DIORAMA_CELL_DIORAMA ? VIEW_DIORAMA
                    : cell == DIORAMA_CELL_REAL ? VIEW_REAL : VIEW_SCREEN);
        }
        out[IN_SETTING] = (float)SETTING_DIORAMA;
        out[IN_SETTING_VALUE] = (float)cell;
        LOGEV("view cell %d from the panel", cell);
        return;
    }
    // Java sets the rate, or hands it to its governor for Auto
    if (row == COG_ROW3D_RATE && cell >= 0 && cell < DEPTH_RATE_CELLS) {
        ctx->depthRateCell = cell;
        out[IN_SETTING] = (float)SETTING_DEPTH_RATE;
        out[IN_SETTING_VALUE] = (float)cell;
        LOGEV("depth rate cell %d from the panel", cell);
        return;
    }
    if (row != COG_ROW3D_PRESET || cell < 0 || cell >= COG_PRESET_CELLS) {
        return;
    }
    int units = ctx->presetUnits[cell];
    ctx->panelSeparation = separationOf(units);
    ctx->separationCurrent = ctx->panelSeparation;
    out[IN_SETTING] = (float)SETTING_SEPARATION;
    out[IN_SETTING_VALUE] = (float)units;
    LOGEV("3d preset %s from the panel, separation %d", PRESET_NAMES[cell], units);
    setStereoLive(ctx, 1, "a preset");
}

// A press on a cell, whichever tab it is on, applied here and now and handed
// to Java to store in the same frame
void cogApplyCell(XrCtx* ctx, int face, int row, int cell, float* out) {
    // The page switch is this session's only
    if (cogFaceIsDio(face)) {
        if (row == COG_DIO_ROW_PAGE && cell >= 0 && cell < COG_DIO_PAGES) {
            ctx->tunePage = cell;
            ctx->cogHoverSlider = -1;
        }
        else if (cogDioPage(face) == TUNE_PAGE_PRESETS && row > COG_DIO_ROW_PAGE
                 && row < COG_PRESET_ROWS && cell >= 0 && cell < cogRowCells(face, row)) {
            // Java holds the sets and the slots; it applies one and hands
            // every value back down, or stores the values in force
            out[IN_SETTING] = (float)SETTING_TUNE_PRESET;
            out[IN_SETTING_VALUE] = (float)(row * 16 + cell);
            LOGEV("presets page: row %d cell %d", row, cell);
        }
        return;
    }
    if (face == COG_FACE_ROOM) {
        cogApplyRoomCell(ctx, row, cell, out);
        return;
    }
    if (face == COG_TAB_3D) {
        cogApply3dCell(ctx, row, cell, out);
        return;
    }
    int id = cogApplyOption(ctx, row, cell);
    if (id >= 0) {
        out[IN_SETTING] = (float)id;
        out[IN_SETTING_VALUE] = (float)cell;
    }
}

// The picture rows' settings and names, in the PICTURE_ order
static const int PICTURE_SETTINGS[PICTURE_VALUES] = {
    SETTING_PICTURE_BRIGHTNESS, SETTING_PICTURE_CONTRAST, SETTING_PICTURE_GAMMA,
    SETTING_PICTURE_SATURATION
};
static const char* const PICTURE_NAMES[PICTURE_VALUES] = {
    "brightness", "contrast", "gamma", "saturation"
};

// Letting go of a slider, either on purpose or because focus went away mid
// drag. Persisting where it ended up rather than every frame on the way there
// is the same policy a grab uses, so this is where the writing happens.
void cogDragEnded(XrCtx* ctx, float* out) {
    int slider = ctx->cogDragSlider;
    int face = ctx->cogDragFace;
    ctx->cogDragSlider = -1;
    ctx->cogDragHand = -1;
    ctx->cogDragFace = -1;
    ctx->cogDragByGaze = 0;

    if (slider < 0) {
        return;
    }
    if (cogFaceIsDio(face)) {
        int id = cogDioTune(face, slider);
        if (id >= 0) {
            int units = tuneGet(ctx, id);
            if (id != ctx->tuneLast) {
                ctx->tuneLast = id;
                ctx->tuneSaved = tuneOff(id);
            }
            out[IN_SETTING] = (float)SETTING_TUNE;
            out[IN_SETTING_VALUE] = tunePack(id, units);
            LOGEV("diorama tab: %s %d from the panel", tuneName(id), units);
        }
        return;
    }
    if (face == COG_TAB_SCREEN && slider == COG_SLIDER_AIM_SENSITIVITY) {
        out[IN_SETTING] = (float)SETTING_HEAD_AIM_SENSITIVITY;
        out[IN_SETTING_VALUE] = (float)ctx->headAimSensitivity;
        LOGEV("head aim %d px a degree from the panel", ctx->headAimSensitivity);
    }
    else if (face == COG_TAB_SCREEN && slider == COG_SLIDER_AIM_DEADZONE) {
        out[IN_SETTING] = (float)SETTING_HEAD_AIM_DEADZONE;
        out[IN_SETTING_VALUE] = (float)ctx->headAimDeadZone;
        LOGEV("head aim dead zone %d deg/s from the panel", ctx->headAimDeadZone);
    }
    else if (face == COG_TAB_SCREEN) {
        // The placement is saved from the pose the frame hands back
        ctx->poseDirty = 1;
    }
    else if (face == COG_FACE_ROOM) {
        // The room's own units, written under the room showing. A room gone
        // from under the drag leaves nothing to write it to.
        int style = roomFaceStyle(ctx);
        if (style == 0) {
            return;
        }
        int setting = -1;
        int value = 0;
        const char* what = "";
        if (slider == COG_ROOM_ROW_BRIGHTNESS) {
            setting = SETTING_ROOM_BRIGHTNESS;
            value = ctx->roomBrightness[style];
            what = "brightness";
        }
        else if (slider == COG_ROOM_ROW_LIGHT_LEVEL) {
            setting = SETTING_ROOM_LIGHT_LEVEL;
            value = ctx->roomLightLevel[style];
            what = "light level";
        }
        else if (slider == COG_ROOM_ROW_SIZE) {
            setting = SETTING_ROOM_SCREEN;
            value = roomScreenPercent(ctx, style);
            what = "screen percent";
        }
        if (setting >= 0) {
            out[IN_SETTING] = (float)setting;
            out[IN_SETTING_VALUE] = (float)value;
            LOGEV("room %d %s %d from the panel", style, what, value);
        }
    }
    else if (face == COG_TAB_3D) {
        if (slider == COG_ROW3D_SEPARATION) {
            out[IN_SETTING] = (float)SETTING_SEPARATION;
            // Tenths of a percent of frame width, the preference's units
            out[IN_SETTING_VALUE] = (float)separationUnits(ctx->separationCurrent);
        }
        else if (slider == COG_ROW3D_CONVERGENCE) {
            out[IN_SETTING] = (float)SETTING_CONVERGENCE;
            out[IN_SETTING_VALUE] = roundf(ctx->convergence * 100.0f);
        }
    }
    else if (face == COG_TAB_DISPLAY) {
        out[IN_SETTING] = (float)SETTING_AMBI_LEVEL;
        // Whole percent, the preference's units
        out[IN_SETTING_VALUE] = roundf(ctx->ambiIntensity * 100.0f);
    }
    else if (face == COG_TAB_PICTURE && slider < PICTURE_VALUES) {
        out[IN_SETTING] = (float)PICTURE_SETTINGS[slider];
        out[IN_SETTING_VALUE] = (float)ctx->pictureUnits[slider];
        LOGEV("picture %s %d from the panel, grade %s", PICTURE_NAMES[slider],
              ctx->pictureUnits[slider], ctx->gradeOn ? "on" : "off");
    }
}

// A press on one of a track's step buttons: one step that way, applied at once
// the way a drag is and written at once the way letting go of one is. Held
// down it does not repeat.
void cogStepTrack(XrCtx* ctx, int face, int row, int dir, float* out) {
    int steps = cogTrackSteps(face, row);
    if (steps <= 0) {
        return;
    }
    float before = cogSliderValue(ctx, face, row);
    int step = cogStepIndex(before, steps, dir);
    cogApplySlider(ctx, face, row, cogRunU((float)step / (float)steps));
    float after = cogSliderValue(ctx, face, row);
    LOGEV("track step %s: face %d row %d, step %.2f to %.2f of %d", dir > 0 ? "up" : "down",
          face, row, before * steps, after * steps, steps);
    ctx->cogDragSlider = row;
    ctx->cogDragFace = face;
    ctx->cogDragHand = -1;
    cogDragEnded(ctx, out);
}

// Which cell of a row the ray is on, or -1 off the ends
int cogCellAt(float pu, int cells) {
    if (pu < COG_TRACK_L || pu > COG_TRACK_R) {
        return -1;
    }
    int cell = (int)((pu - COG_TRACK_L) / (COG_TRACK_R - COG_TRACK_L) * cells);
    if (cell < 0) cell = 0;
    if (cell >= cells) cell = cells - 1;
    return cell;
}

// What the strip beside the Room, Picture or Screen tab's tracks should say,
// in IN_READOUT order: which tab it is for, or -1 first while none is up, then
// a value a row and -1 past the rows. The Room tab's size says nothing in a
// room that keeps its picture whole, where its row is greyed, and the Screen
// tab says nothing while head aim's rows are.
void cogReadouts(XrCtx* ctx, int* values) {
    for (int i = 0; i < READOUT_VALUES; i++) {
        values[i] = -1;
    }
    // Still up while the panel fades out, so the strip goes with it
    int showing = ctx->cogOpen || ctx->panelFades[FADE_COG].level > 0.0f;
    if (!showing) {
        return;
    }
    int face = cogFace(ctx);
    if (cogFaceIsDio(face)) {
        values[0] = READOUT_TUNE + cogDioPage(face);
        // Round 9: the page switch's place carries which rows are live, a bit
        // a row, so the strip greys the rest and is drawn again when one
        // comes or goes
        int live = 0;
        int rows = cogTabRowCount(face);
        for (int row = 1; row < rows && 1 + row < READOUT_VALUES; row++) {
            if (cogDioPage(face) != TUNE_PAGE_PRESETS) {
                values[1 + row] = tuneGet(ctx, cogDioTune(face, row));
            }
            if (cogRowLive(ctx, face, row)) {
                live |= 1 << row;
            }
        }
        values[1] = live;
        return;
    }
    if (face == COG_TAB_PICTURE) {
        values[0] = READOUT_PICTURE;
        for (int row = 0; row < PICTURE_VALUES; row++) {
            values[1 + row] = ctx->pictureUnits[row];
        }
        return;
    }
    // Head aim's two, while their rows are live; the placement rows have none
    if (face == COG_TAB_SCREEN) {
        if (cogRowLive(ctx, face, COG_SLIDER_AIM_SENSITIVITY)) {
            values[0] = READOUT_SCREEN;
            values[1] = ctx->headAimSensitivity;
            values[2] = ctx->headAimDeadZone;
        }
        return;
    }
    int style = roomFaceStyle(ctx);
    if (face != COG_FACE_ROOM || style == 0) {
        return;
    }
    values[0] = READOUT_ROOM;
    values[1] = lanePercent(ctx->roomBrightness[style], ROOM_BRIGHTNESS_MIN,
                            ROOM_BRIGHTNESS_MAX);
    values[2] = lanePercent(ctx->roomLightLevel[style], ROOM_LIGHT_MIN, ROOM_LIGHT_MAX);
    values[3] = roomResizable(style) ? roomScreenPercent(ctx, style) : -1;
}

// Held on the depth track, which is all the panel can show or write
static int onSeparationTrack(int units) {
    return units < 0 ? 0 : (units > COG_SEP_STEPS ? COG_SEP_STEPS : units);
}

// The running model's own pair and the separations its presets write, all in
// the preferences' units and the presets in cell order, handed down once
// before the first frame. The 3D tab's reset goes back to the pair.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetDepthDefaults(JNIEnv* env, jobject thiz,
                                                                   jlong handle, jint separation,
                                                                   jint convergence,
                                                                   jintArray presets) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    int units = onSeparationTrack(separation);
    int percent = convergence < 0 ? 0 : (convergence > 100 ? 100 : convergence);
    ctx->defaultSeparation = separationOf(units);
    ctx->defaultConvergence = percent / 100.0f;
    if (presets != NULL && (*env)->GetArrayLength(env, presets) >= COG_PRESET_CELLS) {
        int values[COG_PRESET_CELLS];
        (*env)->GetIntArrayRegion(env, presets, 0, COG_PRESET_CELLS, values);
        for (int i = 0; i < COG_PRESET_CELLS; i++) {
            ctx->presetUnits[i] = onSeparationTrack(values[i]);
        }
    }
    LOGEV("3d defaults: separation %d, convergence %d, presets %d %d %d", units, percent,
          ctx->presetUnits[COG_PRESET_COMFORT], ctx->presetUnits[COG_PRESET_BALANCED],
          ctx->presetUnits[COG_PRESET_STRONG]);
}

// Whether a press ticks, which only the display tab's ring reads on this
// side. Handed down before the first frame.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetClickSound(JNIEnv* env, jobject thiz,
                                                                jlong handle, jboolean on) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx != NULL) {
        ctx->clickSoundOn = on;
    }
}

// Whether the ray shows, the setting each session starts from, which the bar
// button and the Display tab's row then turn over for the session. Handed
// down before the first frame.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetShowRay(JNIEnv* env, jobject thiz,
                                                             jlong handle, jboolean on) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    ctx->raySetting = on ? 1 : 0;
    ctx->rayFlipped = 0;
    LOGEV("ray %s at the start of the session", on ? "shown" : "hidden");
}

// Head aim's setting, which each session starts from, and its pixels a degree
// and dead zone in degrees a second, each held to its lane. Handed down before
// the first frame.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetHeadAim(JNIEnv* env, jobject thiz,
                                                             jlong handle, jboolean on,
                                                             jint sensitivity, jint deadZone) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    ctx->headAimSetting = on ? 1 : 0;
    ctx->headAimFlipped = 0;
    ctx->headAimSensitivity = headAimSensitivityClamp(sensitivity);
    ctx->headAimDeadZone = headAimDeadZoneClamp(deadZone);
    LOGEV("head aim %s at the start of the session, %d px a degree, dead zone %d deg/s",
          on ? "on" : "off", ctx->headAimSensitivity, ctx->headAimDeadZone);
}

// The shortcut that switches gamepad mode, said the way the toast says it
const char* padShortcutName(int shortcut) {
    switch (shortcut) {
        case PAD_SHORTCUT_STICKS: return "both thumbsticks";
        case PAD_SHORTCUT_TRIGGERS_GRIPS: return "both triggers and both grips";
        default: return "the left menu button and grip";
    }
}

// Gamepad mode's shortcut and the sticks' dead zone in the whole percent the
// settings keep for a real pad. Handed down before the first frame. Every
// session starts as the pointer: the mode is only ever entered from inside
// one, where the toast says how to get back.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetGamepad(JNIEnv* env, jobject thiz,
                                                             jlong handle, jint shortcut,
                                                             jint deadzonePercent) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    ctx->padMode = 0;
    ctx->padShortcut = shortcut == PAD_SHORTCUT_STICKS || shortcut == PAD_SHORTCUT_TRIGGERS_GRIPS
            ? shortcut : PAD_SHORTCUT_MENU_GRIP;
    ctx->padDeadzone = padDeadzoneFromPercent(deadzonePercent);
    LOGEV("controllers start as the pointer, gamepad mode shortcut %s, stick dead zone %.0f%%",
          padShortcutName(ctx->padShortcut), ctx->padDeadzone * 100.0f);
}

// One row of the picture grade to a value in its own whole units, held to its
// lane, with the grade worked out again. Off once every row is back at its
// default, which is all the shaders look at before skipping it.
void pictureSet(XrCtx* ctx, int row, int units) {
    if (row < 0 || row >= PICTURE_VALUES) {
        return;
    }
    ctx->pictureUnits[row] = pictureClamp(row, units);
    ctx->grade = pictureGradeFor(ctx->pictureUnits);
    ctx->gradeOn = !pictureNeutral(ctx->pictureUnits);
}

// The Picture tab's reset: all four back to the picture as streamed, which
// turns the grade off
void pictureReset(XrCtx* ctx) {
    for (int row = 0; row < PICTURE_VALUES; row++) {
        pictureSet(ctx, row, pictureDefault(row));
    }
    LOGEV("picture reset from the panel, grade %s", ctx->gradeOn ? "on" : "off");
}

// The four picture values from the preferences, in PICTURE_ order, handed down
// before the first frame
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetPicture(JNIEnv* env, jobject thiz,
                                                             jlong handle, jintArray values) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || values == NULL || (*env)->GetArrayLength(env, values) < PICTURE_VALUES) {
        return;
    }
    int units[PICTURE_VALUES];
    (*env)->GetIntArrayRegion(env, values, 0, PICTURE_VALUES, units);
    for (int row = 0; row < PICTURE_VALUES; row++) {
        pictureSet(ctx, row, units[row]);
    }
    LOGEV("picture: brightness %d, contrast %d, gamma %d, saturation %d, grade %s",
          ctx->pictureUnits[PICTURE_BRIGHTNESS], ctx->pictureUnits[PICTURE_CONTRAST],
          ctx->pictureUnits[PICTURE_GAMMA], ctx->pictureUnits[PICTURE_SATURATION],
          ctx->gradeOn ? "on" : "off");
}

// ---- The Diorama tab's values (TUNE_ in xr_shared.h) ----

// The view, kept in step with the tab's first value, and the screen's warp
// drawn again at once so a still picture shows the switch
void setView(XrCtx* ctx, int view) {
    int on = view == VIEW_DIORAMA;
    int real = view == VIEW_REAL;
    ctx->tune[TUNE_VIEW] = view;
    if (on != ctx->dio.set.on || real != ctx->realSize) {
        ctx->dio.set.on = on;
        ctx->realSize = real;
        ctx->warpRedraw = 1;
    }
}

// A value as it is in force now: the ones the 3D tab and the 2d settings move
// as well are read where they live
int tuneGet(XrCtx* ctx, int id) {
    switch (id) {
        case TUNE_VIEW: return ctx->tune[TUNE_VIEW];
        case TUNE_HOLES: return ctx->holeFill;
        case TUNE_MERGE: return ctx->holeMerge;
        case TUNE_DILATION: return ctx->edgeDilation;
        case TUNE_TEMPORAL: return ctx->depthTauMs;
        case TUNE_RANGE: return ctx->rangeTauMs;
        default: return id >= 0 && id < TUNE_COUNT ? ctx->tune[id] : 0;
    }
}

// One value put in force at once: the diorama's on its next frame, the depth
// filters on the stage thread's next map, the hole fill on the warp's next
// draw
void tuneSet(XrCtx* ctx, int id, int units) {
    if (id < 0 || id >= TUNE_COUNT) {
        return;
    }
    units = tuneClamp(id, units);
    ctx->tune[id] = units;
    if (id >= TUNE_PAGE4_FIRST) {
        // Round 10's World page: the diorama's geometry, on its next frame
        int on = ctx->dio.set.on;
        dioramaSettingsFromTune(ctx->tune, &ctx->dio.set);
        ctx->dio.set.on = on;
        // Round 11: a new distance or place of the controls is measured
        // from where the eyes are now; the hold glides there
        if (id == TUNE_DISTANCE || id == TUNE_UI_PLACE || id == TUNE_POINTER_DIST) {
            ctx->viewerValid = 0;
            ctx->dio.placeLogged = 0;
        }
        if (id == TUNE_PULSE_TEST) {
            pulseTestSet(ctx);
        }
        if (id == TUNE_INPUT_HOLD || id == TUNE_GRID_FILTER) {
            ctx->depthStill.stillSec = 0.0f;
            ctx->depthStill.frozen = 0;
        }
        return;
    }
    if (id >= TUNE_PAGE2_FIRST) {
        // A still picture's frozen map is made again under the new range,
        // and the screen drawn again with the new share of the relief
        ctx->depthStill.stillSec = 0.0f;
        ctx->depthStill.frozen = 0;
        ctx->warpRedraw = 1;
        return;
    }
    switch (id) {
        case TUNE_VIEW:
            setView(ctx, units);
            return;
        case TUNE_HOLES:
            ctx->holeFill = units;
            return;
        case TUNE_MERGE:
            ctx->holeMerge = units;
            return;
        case TUNE_DILATION:
            ctx->edgeDilation = units;
            return;
        case TUNE_TEMPORAL:
            ctx->depthTauMs = units;
            return;
        case TUNE_RANGE:
            ctx->rangeTauMs = units;
            return;
        default:
            break;
    }
    if (id < TUNE_PAGE0_ROWS) {
        int on = ctx->dio.set.on;
        dioramaSettingsFromTune(ctx->tune, &ctx->dio.set);
        ctx->dio.set.on = on;
    }
}

// Every value at once, from Java at the start of the session
void tuneSetAll(XrCtx* ctx, const int* units) {
    for (int id = 0; id < TUNE_COUNT; id++) {
        ctx->tune[id] = tuneClamp(id, units[id]);
    }
    // Round 14: the pulse test is a moment's tool, never a setting
    ctx->tune[TUNE_PULSE_TEST] = PULSE_TEST_OFF;
    int on = ctx->tune[TUNE_VIEW];
    dioramaSettingsFromTune(ctx->tune, &ctx->dio.set);
    ctx->dio.set.on = 0;
    setView(ctx, on);
    ctx->holeFill = ctx->tune[TUNE_HOLES];
    ctx->holeMerge = ctx->tune[TUNE_MERGE];
    ctx->edgeDilation = ctx->tune[TUNE_DILATION];
    ctx->depthTauMs = ctx->tune[TUNE_TEMPORAL];
    ctx->rangeTauMs = ctx->tune[TUNE_RANGE];
}

// Round 9: a page of the Diorama tab back to its defaults, in force at once;
// the Presets page puts every page back. Java stores them and hands the lot
// down again, which settles the values the 3D tab and the 2d settings share.
void tuneResetPage(XrCtx* ctx, int page) {
    for (int id = 0; id < TUNE_COUNT; id++) {
        int onPage = page == TUNE_PAGE_PRESETS;
        for (int row = 0; !onPage && row < tunePageRows(page); row++) {
            onPage = tuneIdAt(page, row) == id;
        }
        // The view is the 3D tab's and the bar's to switch, so a reset keeps it
        if (onPage && id != TUNE_VIEW) {
            tuneSet(ctx, id, tuneDefault(id));
        }
    }
    ctx->tuneLast = -1;
    LOGEV("diorama tab: page %d back to its defaults", page);
}

// Round 9: the Display tab's stored rows back to the 2d settings' defaults
// (PreferenceConfiguration), in force at once; head lock follows from the
// preference Java resets. The session's switches (head aim, gamepad, ray)
// are not stored and stay as they are.
void displayReset(XrCtx* ctx) {
    ctx->sharpenMode = 2;
    ctx->supersampleMode = 0;
    ctx->overlayVisible = 0;
    ctx->pointerSleepOn = 1;
    ctx->modelOn = 0;
    ctx->clickSoundOn = 1;
    ctx->ambilightOn = 1;
    ctx->roomLightOn = 1;
    ctx->ambiIntensity = 0.5f;
    LOGEV("display tab back to its defaults");
}

// Round 9: the room showing's rows back to how it was baked
void roomReset(XrCtx* ctx) {
    static const int BRIGHT[ROOM_STYLE_LAST + 1] = {
        0, ROOM_THEATER_BRIGHTNESS, ROOM_GRAND_CINEMA_BRIGHTNESS, ROOM_SYNTHWAVE_BRIGHTNESS
    };
    static const int SCREEN[ROOM_STYLE_LAST + 1] = {
        0, ROOM_THEATER_SCREEN, ROOM_GRAND_CINEMA_SCREEN, ROOM_SYNTHWAVE_SCREEN
    };
    static const int GLOW[ROOM_STYLE_LAST + 1] = {
        0, ROOM_THEATER_GLOW, ROOM_GRAND_CINEMA_GLOW, ROOM_SYNTHWAVE_GLOW
    };
    int style = roomFaceStyle(ctx);
    if (style == 0) {
        return;
    }
    ctx->roomBrightness[style] = BRIGHT[style];
    ctx->roomScreen[style] = SCREEN[style];
    ctx->roomGlow[style] = GLOW[style];
    ctx->roomLightLevel[style] = ROOM_LIGHT_DEFAULT;
    ctx->roomLightOn = 1;
    LOGEV("room %d back to how it was baked", style);
}

// Round 9: the eye buffers' size from the 2d settings, and the panel's own
// size off the headset's model, before the first frame or at once when the
// runtime has said what it recommends already. The diorama grows into it on
// its next frame; a room and the controller models take it when they are
// next made.
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetEyeRes(JNIEnv* env, jobject thiz,
                                                           jlong handle, jint mode, jint value,
                                                           jint panelW, jint panelH) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL) {
        return;
    }
    ctx->eyeResMode = mode;
    ctx->eyeResValue = value;
    ctx->panelEyeW = panelW;
    ctx->panelEyeH = panelH;
    if (ctx->recommendedEyeWidth > 0) {
        eyeSizeFor(mode, value, ctx->recommendedEyeWidth, ctx->recommendedEyeHeight,
                   ctx->maxEyeWidth, ctx->maxEyeHeight, panelW, panelH, &ctx->eyeTargetW,
                   &ctx->eyeTargetH);
    }
    LOGEV("eye buffers asked for: setting %d/%d, panel %dx%d, now %dx%d per eye", mode, value,
          panelW, panelH, ctx->eyeTargetW, ctx->eyeTargetH);
}

// The A/B button: the last value moved flipped between where it is and off
// (round 6's way for the values with no off), in force and stored at once
void tuneAb(XrCtx* ctx, float* out) {
    int id = ctx->tuneLast;
    if (id < 0) {
        LOGEV("diorama tab: A/B with nothing moved yet");
        return;
    }
    int before = tuneGet(ctx, id);
    int after = tuneFlip(id, before, &ctx->tuneSaved);
    tuneSet(ctx, id, after);
    out[IN_SETTING] = (float)SETTING_TUNE_AB;
    out[IN_SETTING_VALUE] = tunePack(id, tuneGet(ctx, id));
    LOGEV("diorama tab: A/B %s %d to %d", tuneName(id), before, tuneGet(ctx, id));
}

// Every value of the Diorama tab, TUNE_ order, handed down at the start of
// the session and whenever Java moves one (the 3D tab's view steps, the 2d
// settings)
JNIEXPORT void JNICALL
Java_com_limelight_binding_video_XrRenderer_nativeSetTune(JNIEnv* env, jobject thiz, jlong handle,
                                                          jintArray values) {
    XrCtx* ctx = (XrCtx*)(intptr_t)handle;
    if (ctx == NULL || values == NULL || (*env)->GetArrayLength(env, values) < TUNE_COUNT) {
        return;
    }
    int units[TUNE_COUNT];
    (*env)->GetIntArrayRegion(env, values, 0, TUNE_COUNT, units);
    tuneSetAll(ctx, units);
    const DioramaSettings* s = &ctx->dio.set;
    LOGEV("diorama tab: %s, grid %d, relief %.2f, plane %.2f, cut %.3f, curve %.2f, backdrop %d, "
          "box %.2f x%d, sharpen %.2f, resolution %.2f, flatten %d; depth: temporal %d ms, "
          "range %d ms, still %d%%, freeze %d, median %d, bilateral %d, edge aa %d, dilation %d, "
          "hole fill %d, merge %d", s->on ? "diorama" : "screen", s->gridLong, s->relief,
          s->plane, s->cut, s->curve, s->back, s->box, s->boxWidth, s->sharpen, s->density,
          ctx->tune[TUNE_FLATTEN], ctx->tune[TUNE_TEMPORAL], ctx->tune[TUNE_RANGE],
          ctx->tune[TUNE_STILL], ctx->tune[TUNE_FREEZE], ctx->tune[TUNE_MEDIAN],
          ctx->tune[TUNE_BILATERAL], ctx->tune[TUNE_DEPTH_AA], ctx->tune[TUNE_DILATION],
          ctx->tune[TUNE_HOLES], ctx->tune[TUNE_MERGE]);
}
