package com.limelight.binding.video;

import static com.limelight.binding.video.XrShared.*;

/**
 * Which part of the stream is picture, by the crop mode picked on the 3D tab
 * or in the settings: all of it, the bars the detector found, a 4:3 picture
 * pillarboxed in the frame, a cinema picture letterboxed in it, or the four
 * edges stored in the settings. A crop is four fractions cut off the frame,
 * left, top, right, bottom, which the renderer applies to the screen and to
 * the depth model's input alike.
 */
public final class XrCrop {

    public static final int OFF = CROP_MODE_OFF;
    public static final int AUTO = CROP_MODE_AUTO;
    public static final int FOUR_THREE = CROP_MODE_4_3;
    public static final int CINEMA = CROP_MODE_CINEMA;
    public static final int CUSTOM = CROP_MODE_CUSTOM;

    /** The width over height a cinema crop keeps: scope, as most films are. */
    public static final float CINEMA_ASPECT = 2.39f;
    /** The most of the frame the settings let one edge lose, in percent. */
    public static final int CUSTOM_MAX_PERCENT = 40;

    private static final String[] VALUES = { "off", "auto", "4_3", "cinema", "custom" };
    private static final String[] NAMES = { "Off", "Auto", "4:3", "Cinema", "Custom" };

    private XrCrop() {
    }

    public static int parse(String value) {
        for (int m = 0; m < VALUES.length; m++) {
            if (VALUES[m].equals(value)) {
                return m;
            }
        }
        return OFF;
    }

    public static String value(int mode) {
        return mode >= 0 && mode < VALUES.length ? VALUES[mode] : VALUES[OFF];
    }

    public static String name(int mode) {
        return mode >= 0 && mode < NAMES.length ? NAMES[mode] : NAMES[OFF];
    }

    public static float[] none() {
        return new float[4];
    }

    /** A centred crop that leaves a picture of aspect width over height. */
    static float[] toAspect(int videoW, int videoH, float aspect) {
        float[] c = none();
        if (videoW <= 0 || videoH <= 0 || aspect <= 0.0f) {
            return c;
        }
        float frame = videoW / (float)videoH;
        if (frame > aspect + 0.01f) {
            float side = (1.0f - aspect / frame) * 0.5f;
            c[0] = side;
            c[2] = side;
        }
        else if (frame < aspect - 0.01f) {
            float side = (1.0f - frame / aspect) * 0.5f;
            c[1] = side;
            c[3] = side;
        }
        return c;
    }

    /**
     * The crop a mode gives. custom is the settings' four edges in percent,
     * auto the detector's last bars, either null for none.
     */
    public static float[] forMode(int mode, int videoW, int videoH, int[] custom, float[] auto) {
        switch (mode) {
            case AUTO:
                return auto != null ? auto.clone() : none();
            case FOUR_THREE:
                return toAspect(videoW, videoH, 4.0f / 3.0f);
            case CINEMA:
                return toAspect(videoW, videoH, CINEMA_ASPECT);
            case CUSTOM: {
                float[] c = none();
                if (custom != null) {
                    for (int i = 0; i < 4 && i < custom.length; i++) {
                        c[i] = Math.max(0, Math.min(CUSTOM_MAX_PERCENT, custom[i])) / 100.0f;
                    }
                }
                return c;
            }
            default:
                return none();
        }
    }

    /**
     * A point on the screen as shown, u right and v down, back to the frame
     * as streamed, which is where the host's mouse goes. Written into out.
     */
    public static void mapPoint(float[] crop, float u, float v, float[] out) {
        out[0] = crop[0] + u * (1.0f - crop[0] - crop[2]);
        out[1] = crop[1] + v * (1.0f - crop[1] - crop[3]);
    }

    public static boolean isNone(float[] crop) {
        return crop[0] <= 0.0f && crop[1] <= 0.0f && crop[2] <= 0.0f && crop[3] <= 0.0f;
    }

    public static String describe(float[] c) {
        return String.format(java.util.Locale.US, "l %.3f t %.3f r %.3f b %.3f",
                c[0], c[1], c[2], c[3]);
    }
}
