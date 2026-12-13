package com.limelight.binding.video;

/**
 * Auto detail: which ZipDepth export to run so the depth model holds the rate
 * the settings ask for and the display holds its own. Spends the detail
 * before the rate: the native governor still cuts the depth rate, and then the
 * display rate, when the frame budget slips, but a cut it makes while a
 * smaller export is left is taken back here and paid for with a step down in
 * detail instead. Only at Low is the rate cut left standing.
 *
 * Judged a window at a time, about two seconds of maps each, on the model's
 * own time rather than on the maps that came out, since a desktop standing
 * still sends no frames and makes no maps however fast the model is:
 * <ul>
 * <li>Short: the model takes more than SHORT_SHARE of the period the rate
 * gives it, or the native governor has cut the rate. DOWN_WINDOWS short
 * windows in a row step down.</li>
 * <li>Headroom: the next step up, its time scaled from this one's by the
 * pixels, would still fit inside HEADROOM_SHARE of the period, and the rate
 * is uncut. That has to hold for the whole of the up wait before a step up,
 * which starts at UP_WAIT_MS and doubles, up to UP_WAIT_MAX_MS, every time a
 * step up is given back within FAIL_MS.</li>
 * </ul>
 * After any step the windows of SETTLE_MS are thrown away: the switch itself
 * builds a new interpreter, and the maps around it say nothing.
 *
 * Plain arithmetic over the numbers handed in, so the unit tests reach all
 * of it.
 */
public final class DepthDetailGovernor {

    public static final int HOLD = 0;
    public static final int DOWN = 1;
    public static final int UP = 2;

    static final float SHORT_SHARE = 0.9f;
    static final float HEADROOM_SHARE = 0.7f;
    static final int DOWN_WINDOWS = 2;
    static final long SETTLE_MS = 4000;
    static final long UP_WAIT_MS = 20000;
    static final long UP_WAIT_MAX_MS = 160000;
    static final long FAIL_MS = 30000;
    // A window with fewer maps than this says nothing about the model
    static final int MIN_MAPS = 3;

    private int detail;
    private int lowest = DepthDetail.LOW;
    private int highest = DepthDetail.NATIVE;
    private int shortWindows;
    private long headroomSinceMs = -1;
    private long changedMs = Long.MIN_VALUE / 2;
    private long raisedMs = -1;
    private long upWaitMs = UP_WAIT_MS;
    // Why the last step down was taken, for the caller's log and its undo of
    // the native cut
    private boolean lastDownForRate;

    public DepthDetailGovernor(int start) {
        detail = clampStep(start);
    }

    private int clampStep(int d) {
        return Math.max(lowest, Math.min(highest, DepthDetail.isStep(d) ? d : DepthDetail.AUTO_START));
    }

    public int detail() {
        return detail;
    }

    public long upWaitMs() {
        return upWaitMs;
    }

    /** Whether there is a step under this one left to go to. */
    public boolean canStepDown() {
        return detail > lowest;
    }

    /**
     * Whether a step up is coming: there is one left, and the last window had
     * the headroom for it, so the wait towards it is running.
     */
    public boolean climbing() {
        return detail < highest && headroomSinceMs >= 0;
    }

    /** Whether the last DOWN was the native governor's rate cut being taken back. */
    public boolean lastDownForRate() {
        return lastDownForRate;
    }

    /**
     * A step that could not be loaded is out for the session: the range is
     * narrowed past it and the governor moved off it.
     */
    public void dropStep(int step, long nowMs) {
        if (step >= highest && step > lowest) {
            highest = step - 1;
        }
        else if (step <= lowest && step < highest) {
            lowest = step + 1;
        }
        int before = detail;
        detail = clampStep(detail);
        if (detail != before) {
            changed(nowMs);
        }
    }

    /**
     * The highest step Auto may climb to, for the steps the detail guard
     * keeps out. Never under the lowest.
     */
    public void capAt(int top, long nowMs) {
        if (top < lowest || top >= highest) {
            return;
        }
        highest = top;
        int before = detail;
        detail = clampStep(detail);
        if (detail != before) {
            changed(nowMs);
        }
    }

    private void changed(long nowMs) {
        changedMs = nowMs;
        shortWindows = 0;
        headroomSinceMs = -1;
    }

    /**
     * One window. maps is how many the model made in it and inferenceMs their
     * mean time; rateCap is the maps a second the settings ask for and
     * rateTarget what the native governor runs at now.
     */
    public int window(long nowMs, int maps, float inferenceMs, int rateCap, int rateTarget) {
        if (nowMs - changedMs < SETTLE_MS) {
            shortWindows = 0;
            headroomSinceMs = -1;
            return HOLD;
        }
        // A step up that has held long enough is not going to be given back,
        // so the wait goes back to where it started
        if (raisedMs >= 0 && nowMs - raisedMs >= FAIL_MS) {
            raisedMs = -1;
            upWaitMs = UP_WAIT_MS;
        }
        boolean rateCut = rateTarget < rateCap;
        if (maps < MIN_MAPS && !rateCut) {
            // Nothing to judge the model by, and nothing to give back either
            headroomSinceMs = -1;
            return HOLD;
        }
        float periodMs = 1000.0f / Math.max(1, rateCap);
        boolean slow = maps >= MIN_MAPS && inferenceMs > SHORT_SHARE * periodMs;
        if (rateCut || slow) {
            headroomSinceMs = -1;
            if (++shortWindows < DOWN_WINDOWS || detail <= lowest) {
                return HOLD;
            }
            if (raisedMs >= 0 && nowMs - raisedMs < FAIL_MS) {
                upWaitMs = Math.min(UP_WAIT_MAX_MS, upWaitMs * 2);
            }
            raisedMs = -1;
            lastDownForRate = rateCut;
            detail--;
            changed(nowMs);
            return DOWN;
        }
        shortWindows = 0;
        if (detail >= highest) {
            headroomSinceMs = -1;
            return HOLD;
        }
        float scale = DepthDetail.size(detail + 1).pixels()
                / (float)DepthDetail.size(detail).pixels();
        if (inferenceMs * scale > HEADROOM_SHARE * periodMs) {
            headroomSinceMs = -1;
            return HOLD;
        }
        if (headroomSinceMs < 0) {
            headroomSinceMs = nowMs;
        }
        if (nowMs - headroomSinceMs < upWaitMs) {
            return HOLD;
        }
        detail++;
        raisedMs = nowMs;
        changed(nowMs);
        return UP;
    }
}
