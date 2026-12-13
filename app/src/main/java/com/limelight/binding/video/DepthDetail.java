package com.limelight.binding.video;

import static com.limelight.binding.video.XrShared.*;

import java.util.Locale;

/**
 * ZipDepth's detail on a Gen 2 headset, as the short side of the model's
 * input (see DepthInput): Auto, which steps between AUTO_SIDES to hold the
 * depth rate the settings ask for (see DepthDetailGovernor), or any short side
 * from 32 to 1440 chosen by hand, from the 3D tab's cells, its step cells or
 * the 2d settings' number field. A choice is 0 for Auto, else the short side.
 *
 * Auto's steps are the four of round 2 by their short sides, Low 224 to
 * Native 384, so the governor still works on steps. Above 384 nothing ran on
 * a headset before: the 768x448 Ultra of round 1 closed the app on a Quest 3
 * inside the GPU delegate. Those sides are experimental, guarded by
 * DepthDetailGuard and never reached by Auto.
 */
public final class DepthDetail {

    public static final int AUTO = DEPTH_DETAIL_AUTO;
    public static final int LOW = DEPTH_DETAIL_LOW;
    public static final int MEDIUM = DEPTH_DETAIL_MEDIUM;
    public static final int HIGH = DEPTH_DETAIL_HIGH;
    public static final int NATIVE = DEPTH_DETAIL_NATIVE;

    /** Where Auto starts, the short side every session ran before there was a choice. */
    public static final int AUTO_START = MEDIUM;

    // Auto's steps by their short sides, in DEPTH_DETAIL_ order
    private static final int[] AUTO_SIDES = { 0, 224, 288, 352, 384 };
    // What the 3D tab's cells pick, in DETAIL_CELL_ order; the last two step
    private static final int[] CELL_SIDES = { AUTO, 288, 384, 512 };
    // What the steps were stored as before short sides, Ultra read as Native
    private static final String[] OLD_VALUES = { "low", "medium", "high", "native", "ultra" };
    private static final int[] OLD_SIDES = { 224, 288, 352, 384, 384 };
    private static final String AUTO_VALUE = "auto";

    private DepthDetail() {
    }

    /** Low to Native, Auto's steps, not Auto and nothing out of range. */
    public static boolean isStep(int detail) {
        return detail >= LOW && detail <= NATIVE;
    }

    /** One of Auto's steps as its short side; anything else reads as where Auto starts. */
    public static int side(int step) {
        return AUTO_SIDES[isStep(step) ? step : AUTO_START];
    }

    /** Auto's step with this short side, or -1. */
    public static int stepFor(int shortSide) {
        for (int d = LOW; d <= NATIVE; d++) {
            if (AUTO_SIDES[d] == shortSide) {
                return d;
            }
        }
        return -1;
    }

    /** Auto's step nearest a short side, for Auto taking over from a choice by hand. */
    public static int nearestStep(int shortSide) {
        int best = LOW;
        for (int d = LOW; d <= NATIVE; d++) {
            if (Math.abs(AUTO_SIDES[d] - shortSide) < Math.abs(AUTO_SIDES[best] - shortSide)) {
                best = d;
            }
        }
        return best;
    }

    /** How many times the pixels one step has over another's, at the same shape. */
    public static float pixelRatio(int fromStep, int toStep) {
        float r = side(toStep) / (float)side(fromStep);
        return r * r;
    }

    /** Whether a choice is Auto. */
    public static boolean isAuto(int choice) {
        return choice == AUTO;
    }

    /** A choice as it can run: Auto, or a short side clamped and rounded. */
    public static int clampChoice(int choice) {
        return choice == AUTO ? AUTO : DepthInput.clampShort(choice);
    }

    /**
     * The preference's value read back: "auto", a short side, or a step's
     * name from before short sides. Auto for anything it does not know.
     */
    public static int parse(String value) {
        if (value == null) {
            return AUTO;
        }
        String v = value.trim().toLowerCase(Locale.US);
        for (int i = 0; i < OLD_VALUES.length; i++) {
            if (OLD_VALUES[i].equals(v)) {
                return OLD_SIDES[i];
            }
        }
        try {
            int side = Integer.parseInt(v);
            return side > 0 ? DepthInput.clampShort(side) : AUTO;
        } catch (NumberFormatException e) {
            return AUTO;
        }
    }

    public static String value(int choice) {
        return choice == AUTO ? AUTO_VALUE : Integer.toString(DepthInput.clampShort(choice));
    }

    /** Auto, or the short side, the way the overlay and the log name it. */
    public static String name(int choice) {
        return choice == AUTO ? "Auto" : Integer.toString(choice);
    }

    /** The 3D tab's cell that rings for a choice, or -1 for a side no cell names. */
    public static int cellFor(int choice) {
        for (int c = 0; c < CELL_SIDES.length; c++) {
            if (CELL_SIDES[c] == choice) {
                return c;
            }
        }
        return -1;
    }

    /**
     * What a press on one of the 3D tab's cells chooses: Auto, a preset, or
     * for the step cells the short side running now a step of 32 down or up.
     * -1 for no cell.
     */
    public static int choiceForCell(int cell, int runningSide) {
        if (cell >= 0 && cell < CELL_SIDES.length) {
            return CELL_SIDES[cell];
        }
        if (cell == DETAIL_CELL_DOWN) {
            return DepthInput.clampShort(runningSide - DepthInput.STEP);
        }
        if (cell == DETAIL_CELL_UP) {
            return DepthInput.clampShort(runningSide + DepthInput.STEP);
        }
        return -1;
    }

    /** The 3D tab's words for its cells, in DETAIL_CELL_ order. */
    public static String[] cellWords(String auto) {
        String[] words = new String[DETAIL_CELLS];
        words[DETAIL_CELL_AUTO] = auto;
        for (int c = 1; c < CELL_SIDES.length; c++) {
            words[c] = CELL_SIDES[c] + (DepthInput.experimental(CELL_SIDES[c]) ? "*" : "");
        }
        words[DETAIL_CELL_DOWN] = "\u2212" + DepthInput.STEP;
        words[DETAIL_CELL_UP] = "+" + DepthInput.STEP;
        return words;
    }

    /**
     * The overlay's line: the input running now and its short side, the
     * choice behind it, and what the runtime is, with a note where the input
     * is experimental.
     */
    public static String overlayLine(int choice, DepthSize running, String runtime) {
        int side = DepthInput.shortSide(running);
        StringBuilder sb = new StringBuilder("Depth input: ").append(running)
                .append(" short ").append(side);
        if (choice == AUTO) {
            sb.append(" (auto)");
        }
        if (runtime != null) {
            sb.append(' ').append(runtime);
        }
        if (DepthInput.experimental(side)) {
            sb.append(", experimental");
        }
        return sb.toString();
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
        return String.format(Locale.US, "%.2f:1", aspect);
    }
}
