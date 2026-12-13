package com.limelight.binding.video;

import static com.limelight.binding.video.XrShared.*;

/**
 * ZipDepth's detail on a Gen 2 headset: which of its four exports the model
 * runs, Low to Native, or Auto, which steps between them to hold the depth
 * rate the settings ask for (see DepthDetailGovernor). Every export has the
 * same weights; only the input size differs, a multiple of 32 on both sides
 * and as near 16:9 as that allows. Native is 384 on the short side, the input
 * ZipDepth itself is published at. Measured on a desktop CPU the model's time
 * follows the pixels: Low 0.6, Medium 1, High 1.33, Native 1.6 times Medium's.
 *
 * There was a 768x448 Ultra step above Native. It closed the app on a Quest 3
 * (High ran at full rate), with nothing on our side sized short of it: the
 * staging, the warp and the upsample all take 768x448 and run it on a
 * desktop. What is left is the GPU delegate's own native code on its largest
 * graph, which no Java catch can stop, so the step is gone and every step a
 * session has not yet seen through its first maps is guarded by
 * DepthDetailGuard instead.
 */
public final class DepthDetail {

    public static final int AUTO = DEPTH_DETAIL_AUTO;
    public static final int LOW = DEPTH_DETAIL_LOW;
    public static final int MEDIUM = DEPTH_DETAIL_MEDIUM;
    public static final int HIGH = DEPTH_DETAIL_HIGH;
    public static final int NATIVE = DEPTH_DETAIL_NATIVE;

    /** Where Auto starts, the export every session ran before there was a choice. */
    public static final int AUTO_START = MEDIUM;

    // The preference's values, in DEPTH_DETAIL_ order
    private static final String[] VALUES = { "auto", "low", "medium", "high", "native" };
    private static final String[] NAMES = { "Auto", "Low", "Medium", "High", "Native" };
    // What the top step was stored as while it was Ultra, read as Native
    private static final String OLD_ULTRA = "ultra";
    private static final DepthSize[] SIZES = {
        null,
        new DepthSize(384, 224),
        new DepthSize(512, 288),
        new DepthSize(640, 352),
        new DepthSize(672, 384),
    };

    private DepthDetail() {
    }

    /** The largest map any step makes, which the staging is allocated for. */
    public static DepthSize largest() {
        return SIZES[NATIVE];
    }

    /** A step's map size; Auto has none of its own and reads as where it starts. */
    public static DepthSize size(int detail) {
        return SIZES[isStep(detail) ? detail : AUTO_START];
    }

    /** The asset a step runs. */
    public static String asset(int detail) {
        DepthSize size = size(detail);
        return "zipdepth_"+size.width+"x"+size.height+"_fp16.tflite";
    }

    /** Low to Native, not Auto and nothing out of range. */
    public static boolean isStep(int detail) {
        return detail >= LOW && detail <= NATIVE;
    }

    /** The step a map size is, or -1 for a size none of them makes. */
    public static int stepFor(DepthSize size) {
        for (int d = LOW; d <= NATIVE; d++) {
            if (SIZES[d].equals(size)) {
                return d;
            }
        }
        return -1;
    }

    /** The preference's value read back, Auto for anything it does not know. */
    public static int parse(String value) {
        if (OLD_ULTRA.equals(value)) {
            return NATIVE;
        }
        for (int d = 0; d < VALUES.length; d++) {
            if (VALUES[d].equals(value)) {
                return d;
            }
        }
        return AUTO;
    }

    public static String value(int detail) {
        return detail >= 0 && detail < VALUES.length ? VALUES[detail] : VALUES[AUTO];
    }

    public static String name(int detail) {
        return detail >= 0 && detail < NAMES.length ? NAMES[detail] : NAMES[AUTO];
    }

    /** The overlay's line: the map running now, and the choice behind it. */
    public static String overlayLine(int choice, int running) {
        String line = "Depth detail: "+size(running)+" "+name(running);
        return choice == AUTO ? line+" (auto)" : line;
    }

    /**
     * The same with what the model input does to the picture's shape. Every
     * export is 16:9, so a picture the crop leaves at another shape is
     * stretched into it and its map stretched back over it. That was
     * measured against ZipDepth run at the picture's own shape, on 4:3 and
     * 2.39:1 photos (tools/aspect_check.py): stretching scores within 0.004
     * correlation of an export at the picture's shape at every step, and
     * padding the picture in shape into the 16:9 input scores worst at every
     * step, so stretching stays and no exports per shape are shipped.
     */
    public static String overlayLine(int choice, int running, float pictureAspect) {
        return overlayLine(choice, running)+aspectNote(size(running), pictureAspect);
    }

    /** How the picture's width over height fits the input's: empty when it is the same shape. */
    static String aspectNote(DepthSize input, float pictureAspect) {
        if (!(pictureAspect > 0.0f)) {
            return "";
        }
        float ratio = (input.width / (float)input.height) / pictureAspect;
        if (Math.abs(ratio - 1.0f) < 0.03f) {
            return "";
        }
        return String.format(java.util.Locale.US, ", picture %s stretched %.2fx %s",
                aspectName(pictureAspect), Math.max(ratio, 1.0f / ratio),
                ratio > 1.0f ? "wide" : "tall");
    }

    /** A width over height as the shape it is known by, or as N.NN:1. */
    static String aspectName(float aspect) {
        String[] names = { "1:1", "4:3", "3:2", "16:10", "16:9", "21:9", "2.39:1" };
        float[] values = { 1.0f, 4.0f / 3.0f, 1.5f, 1.6f, 16.0f / 9.0f, 7.0f / 3.0f, 2.39f };
        for (int i = 0; i < names.length; i++) {
            if (Math.abs(aspect / values[i] - 1.0f) < 0.015f) {
                return names[i];
            }
        }
        return String.format(java.util.Locale.US, "%.2f:1", aspect);
    }
}
