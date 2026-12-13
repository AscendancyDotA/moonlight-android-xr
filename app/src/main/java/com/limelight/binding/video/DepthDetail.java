package com.limelight.binding.video;

import static com.limelight.binding.video.XrShared.*;

/**
 * ZipDepth's detail on a Gen 2 headset: which of its four exports the model
 * runs, Low to Ultra, or Auto, which steps between them to hold the depth
 * rate the settings ask for (see DepthDetailGovernor). Every export has the
 * same weights; only the input size differs, a multiple of 32 on both sides
 * and as near 16:9 as that allows. Measured on a desktop CPU the model's time
 * follows the pixels: Low 0.6, Medium 1, High 1.33, Ultra 2.0 times Medium's.
 */
public final class DepthDetail {

    public static final int AUTO = DEPTH_DETAIL_AUTO;
    public static final int LOW = DEPTH_DETAIL_LOW;
    public static final int MEDIUM = DEPTH_DETAIL_MEDIUM;
    public static final int HIGH = DEPTH_DETAIL_HIGH;
    public static final int ULTRA = DEPTH_DETAIL_ULTRA;

    /** Where Auto starts, the export every session ran before there was a choice. */
    public static final int AUTO_START = MEDIUM;

    // The preference's values, in DEPTH_DETAIL_ order
    private static final String[] VALUES = { "auto", "low", "medium", "high", "ultra" };
    private static final String[] NAMES = { "Auto", "Low", "Medium", "High", "Ultra" };
    private static final DepthSize[] SIZES = {
        null,
        new DepthSize(384, 224),
        new DepthSize(512, 288),
        new DepthSize(640, 352),
        new DepthSize(768, 448),
    };

    private DepthDetail() {
    }

    /** The largest map any step makes, which the staging is allocated for. */
    public static DepthSize largest() {
        return SIZES[ULTRA];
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

    /** Low to Ultra, not Auto and nothing out of range. */
    public static boolean isStep(int detail) {
        return detail >= LOW && detail <= ULTRA;
    }

    /** The step a map size is, or -1 for a size none of them makes. */
    public static int stepFor(DepthSize size) {
        for (int d = LOW; d <= ULTRA; d++) {
            if (SIZES[d].equals(size)) {
                return d;
            }
        }
        return -1;
    }

    /** The preference's value read back, Auto for anything it does not know. */
    public static int parse(String value) {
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
}
