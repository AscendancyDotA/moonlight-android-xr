package com.limelight.binding.video;

import java.util.Set;
import java.util.TreeSet;

/**
 * Keeps a detail step that took the app down out of the next sessions. The
 * GPU delegate is native code, and a step its graph is too much for on a
 * headset ends the process rather than throwing, as the old 768x448 step did
 * on a Quest 3. So before a step runs its first maps it is written down as
 * on trial, synchronously, and the mark is taken off again once it has made
 * PROVEN_MAPS maps or the session ends cleanly. A mark still there when the
 * next session starts means the app died with that step running, and the
 * step goes on the broken list: Auto never climbs to it and a session that
 * asks for it runs the next step down. Picking it on the 3D tab by hand
 * takes it off the list and tries it again, since that is the user asking.
 *
 * Plain values in and out, so the unit tests reach all of it; the renderer
 * keeps the two in its preferences.
 */
public final class DepthDetailGuard {

    /** Maps a step has to make before it counts as one that runs. */
    public static final int PROVEN_MAPS = 20;
    /** The step on trial, an int, -1 or missing for none. */
    public static final String TRIAL_PREF = "vr_depth_detail_trial";
    /** The broken steps, as format() writes them. */
    public static final String BROKEN_PREF = "vr_depth_detail_broken";

    private DepthDetailGuard() {
    }

    /** The broken list as stored, comma separated steps, back to a set. */
    public static Set<Integer> parse(String stored) {
        Set<Integer> out = new TreeSet<>();
        if (stored == null || stored.isEmpty()) {
            return out;
        }
        for (String part : stored.split(",")) {
            try {
                int step = Integer.parseInt(part.trim());
                if (DepthDetail.isStep(step)) {
                    out.add(step);
                }
            } catch (NumberFormatException ignored) {
                // Anything else is not ours
            }
        }
        return out;
    }

    public static String format(Set<Integer> broken) {
        StringBuilder sb = new StringBuilder();
        for (int step : broken) {
            if (sb.length() > 0) {
                sb.append(',');
            }
            sb.append(step);
        }
        return sb.toString();
    }

    /**
     * What a new session makes of the stored mark: the broken list with the
     * step that was on trial when the last one ended added, if any.
     */
    public static Set<Integer> afterStart(Set<Integer> broken, int trial) {
        Set<Integer> out = new TreeSet<>(broken);
        if (DepthDetail.isStep(trial)) {
            out.add(trial);
        }
        return out;
    }

    /**
     * The step a session runs for the choice: the choice itself, or for one
     * that is broken the nearest step under it that is not, or over it when
     * nothing under it is left. Auto starts where DepthDetail says, moved
     * the same way.
     */
    public static int startStep(int choice, Set<Integer> broken) {
        int want = DepthDetail.isStep(choice) ? choice : DepthDetail.AUTO_START;
        for (int s = want; s >= DepthDetail.LOW; s--) {
            if (!broken.contains(s)) {
                return s;
            }
        }
        for (int s = want + 1; s <= DepthDetail.NATIVE; s++) {
            if (!broken.contains(s)) {
                return s;
            }
        }
        return DepthDetail.LOW;
    }

    /** The highest step Auto may climb to, or -1 when every step is broken. */
    public static int highestAllowed(Set<Integer> broken) {
        for (int s = DepthDetail.NATIVE; s >= DepthDetail.LOW; s--) {
            if (!broken.contains(s)) {
                return s;
            }
        }
        return -1;
    }
}
