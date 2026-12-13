package com.limelight.binding.video;

/**
 * Holds a new input shape back until the picture has kept it a while, so a
 * crop that jitters between two shapes (the bar detector half seeing a
 * caption, a fade to black) does not ask for a model at each of them. A
 * change of the short side (the detail, by hand or Auto) is not the
 * picture's doing and goes through at once.
 */
public final class ShapeHold {

    /** How long a new shape has to be wanted without a break. */
    public static final long HOLD_MS = 1500;

    private DepthSize pending;
    private long sinceMs;

    /**
     * What to ask for now: want once it has been wanted HOLD_MS in a row,
     * or at once for another short side or with nothing running; running
     * until then.
     */
    public DepthSize next(DepthSize running, DepthSize want, long nowMs) {
        if (running == null || want.equals(running)
                || DepthInput.shortSide(want) != DepthInput.shortSide(running)) {
            pending = null;
            return want;
        }
        if (!want.equals(pending)) {
            pending = want;
            sinceMs = nowMs;
            return running;
        }
        return nowMs - sinceMs >= HOLD_MS ? want : running;
    }
}
