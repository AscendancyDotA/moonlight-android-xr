package com.limelight.binding.video;

import java.util.Collections;
import java.util.Locale;
import java.util.Set;
import java.util.TreeSet;

/**
 * Remembers which depth input sizes took the app down, by short side, and
 * which have run. The GPU delegate is native code, and a size its graph is
 * too much for on a headset ends the process rather than throwing, as the
 * 768x448 step did on a Quest 3 in round 1. So before a short side runs its
 * first maps it is written down as on trial, synchronously, and the mark is
 * taken off again once it has made PROVEN_MAPS maps or the session ends
 * cleanly, which also raises the largest side known to run here. A mark
 * still there when the next session starts means the app died with that
 * side running, and it goes on the broken list.
 *
 * A side chosen by hand is never refused, broken or not: the session runs
 * it and the overlay and a notice say it ended the app before, or that it is
 * above the largest that has run here. Only Auto keeps under every broken
 * side.
 *
 * Plain values in and out, so the unit tests reach all of it; the renderer
 * keeps them in its preferences.
 */
public final class DepthDetailGuard {

    /** Maps a side has to make before it counts as one that runs. */
    public static final int PROVEN_MAPS = 20;
    /** The short side on trial, an int, -1 or missing for none. */
    public static final String TRIAL_PREF = "vr_depth_short_trial";
    /** The broken sides, as format() writes them. */
    public static final String BROKEN_PREF = "vr_depth_short_broken";
    /** The largest short side that has made PROVEN_MAPS maps here, 0 for none yet. */
    public static final String STABLE_PREF = "vr_depth_short_stable";

    private DepthDetailGuard() {
    }

    static boolean isSide(int side) {
        return side >= DepthInput.SHORT_MIN && side <= DepthInput.SHORT_MAX;
    }

    /** The broken list as stored, comma separated short sides, back to a set. */
    public static Set<Integer> parse(String stored) {
        Set<Integer> out = new TreeSet<>();
        if (stored == null || stored.isEmpty()) {
            return out;
        }
        for (String part : stored.split(",")) {
            try {
                int side = Integer.parseInt(part.trim());
                if (isSide(side)) {
                    out.add(side);
                }
            } catch (NumberFormatException ignored) {
                // Anything else is not ours
            }
        }
        return out;
    }

    public static String format(Set<Integer> broken) {
        StringBuilder sb = new StringBuilder();
        for (int side : broken) {
            if (sb.length() > 0) {
                sb.append(',');
            }
            sb.append(side);
        }
        return sb.toString();
    }

    /**
     * What a new session makes of the stored mark: the broken list with the
     * side that was on trial when the last one ended added, if any.
     */
    public static Set<Integer> afterStart(Set<Integer> broken, int trial) {
        Set<Integer> out = new TreeSet<>(broken);
        if (isSide(trial)) {
            out.add(trial);
        }
        return out;
    }

    /**
     * The highest of Auto's steps under every broken side, or LOW when even
     * that is not: Auto has to run something, and a size under the smallest
     * that ever ran is the best there is.
     */
    public static int highestAllowed(Set<Integer> broken) {
        int smallest = broken.isEmpty() ? Integer.MAX_VALUE : Collections.min(broken);
        for (int s = DepthDetail.NATIVE; s >= DepthDetail.LOW; s--) {
            if (DepthDetail.side(s) < smallest) {
                return s;
            }
        }
        return DepthDetail.LOW;
    }

    /**
     * The short side a session starts on for a choice: the choice itself
     * when it is one, never refused, or for Auto its start held under every
     * broken side.
     */
    public static int startSide(int choice, Set<Integer> broken) {
        if (!DepthDetail.isAuto(choice)) {
            return DepthInput.clampShort(choice);
        }
        return DepthDetail.side(Math.min(DepthDetail.AUTO_START, highestAllowed(broken)));
    }

    /** The largest side known to run, with one more that has. */
    public static int proven(int stable, int side) {
        return Math.max(stable, side);
    }

    /**
     * What to warn about before a short side runs, or null for nothing: it
     * ended the app before, a smaller one did, it is above the largest that
     * has run here, or nothing has run yet and it is experimental.
     */
    public static String warning(int side, Set<Integer> broken, int stable) {
        if (broken.contains(side)) {
            return String.format(Locale.US, "%d ended the app before", side);
        }
        for (int b : broken) {
            if (b < side) {
                return String.format(Locale.US, "%d is above %d, which ended the app before",
                        side, b);
            }
        }
        if (stable > 0 && side > stable) {
            return String.format(Locale.US, "%d is above %d, the largest that has run here",
                    side, stable);
        }
        if (stable <= 0 && DepthInput.experimental(side)) {
            return String.format(Locale.US, "%d is experimental", side);
        }
        return null;
    }
}
