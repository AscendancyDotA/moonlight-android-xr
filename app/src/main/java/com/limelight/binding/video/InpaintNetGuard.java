package com.limelight.binding.video;

import java.util.Locale;
import java.util.Set;

/**
 * DepthDetailGuard's bookkeeping for the inpaint network's short sides, under
 * preferences of its own: a side goes on trial, written at once, before the
 * network's first run at it, comes off after PROVEN_RUNS runs or a clean end,
 * and a trial still there at the next start means the app died running it.
 * Nothing is refused; a side that ended the app before, or one above the
 * largest that has run here, is only warned about.
 */
public final class InpaintNetGuard {

    /** Runs a side has to make before it counts as one that runs. */
    public static final int PROVEN_RUNS = 20;
    public static final String TRIAL_PREF = "vr_inpaint_net_short_trial";
    public static final String BROKEN_PREF = "vr_inpaint_net_short_broken";
    public static final String STABLE_PREF = "vr_inpaint_net_short_stable";

    private InpaintNetGuard() {
    }

    /**
     * What to warn about before a short side runs, or null: it ended the app
     * before, a smaller one did, or it is above the largest that has run here.
     * Nothing ran yet is no warning: every side is new to the network.
     */
    public static String warning(int side, Set<Integer> broken, int stable) {
        if (broken.contains(side)) {
            return String.format(Locale.US, "inpaint net %d ended the app before", side);
        }
        for (int b : broken) {
            if (b < side) {
                return String.format(Locale.US, "inpaint net %d is above %d, which ended the app"
                        + " before", side, b);
            }
        }
        if (stable > 0 && side > stable) {
            return String.format(Locale.US, "inpaint net %d is above %d, the largest that has run"
                    + " here", side, stable);
        }
        return null;
    }
}
