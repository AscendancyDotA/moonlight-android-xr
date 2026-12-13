package com.limelight.binding.video;

/**
 * Auto depth rate: the highest number of maps a second, from MIN to MAX in
 * steps of STEP, that the model and the frame budget hold. The 3D tab's rate
 * row picks a fixed rate or this.
 *
 * Judged a window at a time, about two seconds of maps each, on the model's
 * own time and on the native governor, which cuts the rate under the cap it
 * is given when the frame budget slips or the runtime throttles:
 * <ul>
 * <li>Short: the native governor has cut the rate, or the model takes more
 * than SHORT_SHARE of the period the rate gives it. DOWN_WINDOWS short
 * windows in a row step the rate down.</li>
 * <li>Headroom: the model would still fit inside HEADROOM_SHARE of the next
 * rate's period, and nothing is cut. That has to hold for the whole of the
 * up wait, which starts at UP_WAIT_MS and doubles, up to UP_WAIT_MAX_MS,
 * every time a step up is given back within FAIL_MS.</li>
 * </ul>
 * With the detail on Auto too the detail moves first, as its governor
 * already does with a fixed rate: the rate only steps down once the detail
 * cannot, and only steps up once the detail is at the top of its range. So
 * spare time goes to a sharper map before it goes to more of them.
 *
 * After any step the windows of SETTLE_MS are thrown away. Plain arithmetic
 * over the numbers handed in, so the unit tests reach all of it.
 */
public final class DepthRateGovernor {

    public static final int HOLD = 0;
    public static final int DOWN = 1;
    public static final int UP = 2;

    public static final int MIN = XrShared.DEPTH_RATE_CELL0;
    public static final int STEP = XrShared.DEPTH_RATE_CELL_STEP;
    public static final int MAX = XrShared.DEPTH_RATE_AUTO_MAX;

    static final float SHORT_SHARE = 0.9f;
    static final float HEADROOM_SHARE = 0.75f;
    static final int DOWN_WINDOWS = 2;
    static final long SETTLE_MS = 4000;
    static final long UP_WAIT_MS = 10000;
    static final long UP_WAIT_MAX_MS = 80000;
    static final long FAIL_MS = 30000;
    static final int MIN_MAPS = 3;

    private int rate;
    private int shortWindows;
    private long headroomSinceMs = -1;
    private long changedMs = Long.MIN_VALUE / 2;
    private long raisedMs = -1;
    private long upWaitMs = UP_WAIT_MS;

    /** Starts at a setting, which may be any rate: Auto's range takes the step at or below it. */
    public DepthRateGovernor(float start) {
        rate = clamp((int)Math.floor(start));
    }

    /** A rate in range and on a step, rounding down between steps. */
    static int clamp(int perSecond) {
        int r = Math.max(MIN, Math.min(MAX, perSecond));
        return MIN + (r - MIN) / STEP * STEP;
    }

    public int rate() {
        return rate;
    }

    public long upWaitMs() {
        return upWaitMs;
    }

    private void changed(long nowMs) {
        changedMs = nowMs;
        shortWindows = 0;
        headroomSinceMs = -1;
    }

    /**
     * One window: maps made in it and their mean inference time, the rate
     * the native governor runs at now, and whether the detail governor can
     * still step down or up (false for both with a fixed detail).
     */
    public int window(long nowMs, int maps, float inferenceMs, float nativeTarget,
                      boolean detailCanDrop, boolean detailCanRise) {
        if (nowMs - changedMs < SETTLE_MS) {
            shortWindows = 0;
            headroomSinceMs = -1;
            return HOLD;
        }
        if (raisedMs >= 0 && nowMs - raisedMs >= FAIL_MS) {
            raisedMs = -1;
            upWaitMs = UP_WAIT_MS;
        }
        boolean cut = nativeTarget < rate;
        if (maps < MIN_MAPS && !cut) {
            headroomSinceMs = -1;
            return HOLD;
        }
        boolean slow = maps >= MIN_MAPS && inferenceMs > SHORT_SHARE * 1000.0f / rate;
        if (cut || slow) {
            headroomSinceMs = -1;
            if (++shortWindows < DOWN_WINDOWS || detailCanDrop || rate <= MIN) {
                return HOLD;
            }
            if (raisedMs >= 0 && nowMs - raisedMs < FAIL_MS) {
                upWaitMs = Math.min(UP_WAIT_MAX_MS, upWaitMs * 2);
            }
            raisedMs = -1;
            rate -= STEP;
            changed(nowMs);
            return DOWN;
        }
        shortWindows = 0;
        int next = rate + STEP;
        if (next > MAX || detailCanRise || inferenceMs > HEADROOM_SHARE * 1000.0f / next) {
            headroomSinceMs = -1;
            return HOLD;
        }
        if (headroomSinceMs < 0) {
            headroomSinceMs = nowMs;
        }
        if (nowMs - headroomSinceMs < upWaitMs) {
            return HOLD;
        }
        rate = next;
        raisedMs = nowMs;
        changed(nowMs);
        return UP;
    }
}
