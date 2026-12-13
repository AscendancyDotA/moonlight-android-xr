package com.limelight.binding.video;

import static com.limelight.binding.video.XrShared.*;

import java.util.Locale;

/**
 * iw3's light masked inpainting network (nunif, MIT, light_inpaint_v1) as a
 * hole fill: its settings, the window grids its export names, and when its
 * thread runs it. Plain values in and out, so the unit tests reach all of
 * it; xr_netfill_gl.c draws and uploads, InpaintNetSource runs the model.
 *
 * The network runs on each eye's warp in turn, the left eye mirrored, at a
 * short side of its own (any multiple of 32 from 32 to 1440, the picture's
 * shape, padded to multiples of 64 for the network) and at a rate of its
 * own in eye pairs a second, or one pair with every depth map. Nothing is
 * refused for being slow: a rate it cannot make only means it runs as often
 * as it can, and the warp falls back to the fill where its result is
 * missing, of another size or older than fillStaleNs.
 */
public final class InpaintNet {

    public static final int SHORT_DEFAULT = NET_FILL_SHORT_DEFAULT;
    /** The rate meaning one eye pair with every depth map. */
    public static final float RATE_DEPTH = NET_FILL_RATE_DEPTH;
    public static final float RATE_MIN = NET_FILL_RATE_MIN;
    public static final float RATE_MAX = NET_FILL_RATE_MAX;
    public static final int MOD = NET_FILL_MOD;

    public static final String ASSET = "light_inpaint_v1_fp16.tflite";
    /** The size tools/convert_light_inpaint.py writes the export at. */
    public static final int BASE_W = 704;
    public static final int BASE_H = 320;
    /** RGB and the hole mask in, the filled eye and iw3's soft mask out. */
    public static final int CHANNELS = 4;

    /** The 3D tab's rate steps; a typed rate between them steps to the next. */
    static final float[] RATE_STEPS = { 0.25f, 0.5f, 1, 2, 3, 4, 5, 6, 8, 10, 12, 15, 20, 25, 30,
            40, 50, 60, 90, 120, 180, 240 };
    /** Where the steps start from one pair with every depth map. */
    static final float RATE_FROM_DEPTH = 5;

    /** A capture older than this when the thread takes it is dropped. */
    public static final long JOB_STALE_NS = 250_000_000L;
    static final long FILL_STALE_MIN_NS = 400_000_000L;
    static final long FILL_STALE_MAX_NS = 4_000_000_000L;
    // A pair with every depth map, for the staleness, when the depth rate
    // is not known: 20 maps a second
    static final long DEPTH_PERIOD_GUESS_NS = 50_000_000L;

    private InpaintNet() {
    }

    /**
     * A rate as stored: 0 (or less, or not a number) for one pair with every
     * depth map, else RATE_MIN to RATE_MAX a second, fractions kept.
     */
    public static float clampRate(float rate) {
        return !(rate > 0.0f) ? RATE_DEPTH : Math.max(RATE_MIN, Math.min(RATE_MAX, rate));
    }

    /** A number field's text as a rate, a comma or a point for the fraction. */
    public static float parseRate(String text, float fallback) {
        if (text == null || text.trim().isEmpty()) {
            return fallback;
        }
        try {
            return clampRate(Float.parseFloat(text.trim().replace(',', '.')));
        } catch (NumberFormatException e) {
            return fallback;
        }
    }

    public static String rateName(float rate) {
        return rate <= 0 ? "with the depth" : DepthRates.format(rate) + "/s";
    }

    /** The next of the 3D tab's rate steps below or above a rate. */
    public static float rateStep(float rate, boolean up) {
        float from = rate <= 0 ? RATE_FROM_DEPTH : rate;
        if (up) {
            for (float step : RATE_STEPS) {
                if (step > from + 1e-4f) {
                    return step;
                }
            }
            return RATE_MAX;
        }
        for (int i = RATE_STEPS.length - 1; i >= 0; i--) {
            if (RATE_STEPS[i] < from - 1e-4f) {
                return RATE_STEPS[i];
            }
        }
        return RATE_STEPS[0];
    }

    /** A rate's period, ns, for a rate above 0. */
    static long periodNs(float rate) {
        return (long)(1e9 / rate + 0.5);
    }

    /** A short side a step of 32 down or up, kept to 32..1440. */
    public static int sideStep(int side, boolean up) {
        return DepthInput.clampShort(DepthInput.clampShort(side) + (up ? 1 : -1) * DepthInput.STEP);
    }

    /** A side padded up to the network's multiple of 64, as netFillPadded. */
    public static int padded(int side) {
        return side <= MOD ? MOD : (side + MOD - 1) / MOD * MOD;
    }

    /** The network's input for a capture of w x h. */
    public static DepthSize paddedSize(int w, int h) {
        return new DepthSize(padded(w), padded(h));
    }

    /**
     * The int32 runs that name the export's window grids for an input of
     * w x h (padded), as convert_light_inpaint.py's grid_runs: the vector's
     * length (4 in a shape, 16 bytes in a buffer), then 1, rows, cols and the
     * flattened window's channels, for the plain and the shifted windows of
     * both levels.
     */
    public static int[][] gridRuns(int w, int h) {
        int[][] runs = new int[8][];
        int i = 0;
        for (int k : new int[] { 256 * 2 * 96, 64 * 4 * 96 }) {
            for (int extra = 0; extra < 2; extra++) {
                for (int length : new int[] { 4, 16 }) {
                    runs[i++] = new int[] { length, 1, h / MOD + extra, w / MOD + extra, k };
                }
            }
        }
        return runs;
    }

    /**
     * How old a fill may be and still be shown: four of the pair's periods,
     * which is the rate's, or twice a run where the network cannot keep that,
     * between 0.4 and 4 s. With the depth it is the depth's period.
     */
    public static long fillStaleNs(float rate, long runNs, long depthPeriodNs) {
        long period = rate > 0 ? periodNs(rate)
                : (depthPeriodNs > 0 ? depthPeriodNs : DEPTH_PERIOD_GUESS_NS);
        long base = Math.max(period, 2 * Math.max(0, runNs));
        // A rate slower than a pair every few seconds still keeps its fill
        // until the next one is up
        long most = Math.max(FILL_STALE_MAX_NS, period + period / 2 + 2 * Math.max(0, runNs));
        return Math.max(FILL_STALE_MIN_NS, Math.min(most, 4 * base));
    }

    /** Whether a capture this old when taken is dropped rather than run. */
    public static boolean staleJob(long ageNs) {
        return ageNs > JOB_STALE_NS;
    }

    /** What a cell of the 3D tab's network row makes of a short side and rate: {side, rate}. */
    public static float[] applyCell(int cell, int side, float rate) {
        switch (cell) {
            case NET_CELL_SIDE_DOWN:
                return new float[] { sideStep(side, false), rate };
            case NET_CELL_SIDE_UP:
                return new float[] { sideStep(side, true), rate };
            case NET_CELL_RATE_DEPTH:
                return new float[] { side, RATE_DEPTH };
            case NET_CELL_RATE_DOWN:
                return new float[] { side, rateStep(rate, false) };
            case NET_CELL_RATE_UP:
                return new float[] { side, rateStep(rate, true) };
            default:
                return new float[] { side, rate };
        }
    }

    /** The cell of the network row that rings: the rate with the depth, or none. */
    public static int cellInForce(float rate) {
        return rate <= 0 ? NET_CELL_RATE_DEPTH : -1;
    }

    /** The 3D tab's words for the network row, NET_CELL_ order. */
    public static String[] cellWords(String depth) {
        return new String[] { "\u2212" + DepthInput.STEP, "+" + DepthInput.STEP, depth,
                "\u2212/s", "+/s" };
    }

    /**
     * The overlay's line: the network's size, what a run took, the pairs it
     * made a second against the rate asked, where it runs and the share of
     * frames that showed its fill.
     */
    public static String overlayLine(DepthSize size, float runMs, float pairsPerSecond, float rate,
                                     String runtime, int shownPercent) {
        StringBuilder sb = new StringBuilder("Inpaint net: ");
        if (size == null) {
            sb.append("waiting");
        }
        else {
            sb.append(size).append(String.format(Locale.US, " %.1f ms, %.1f/s of %s", runMs,
                    pairsPerSecond, rateName(rate)));
        }
        if (runtime != null) {
            sb.append(", ").append(runtime);
        }
        if (shownPercent >= 0) {
            sb.append(", shown ").append(shownPercent).append('%');
        }
        return sb.toString();
    }

    /**
     * When the thread runs the network: one eye at a time, the left first,
     * the right straight after it, and the next pair when the rate's period
     * has gone by since the last pair started, or with the depth when a new
     * depth map has come since. Never two jobs at once; a job that was
     * dropped is asked for again, for the same eye.
     */
    public static final class Schedule {
        private float rate;
        private int nextEye;
        private boolean busy;
        private long pairStartNs = -1;
        private long pairDepthMaps = -1;

        public Schedule(float rate) {
            this.rate = clampRate(rate);
        }

        public void setRate(float rate) {
            this.rate = clampRate(rate);
        }

        public float rate() {
            return rate;
        }

        public boolean busy() {
            return busy;
        }

        /** Whether a job is due now, with depthMaps the maps made so far. */
        public boolean due(long nowNs, long depthMaps) {
            if (busy) {
                return false;
            }
            if (nextEye == 1) {
                return true;
            }
            if (rate <= 0) {
                return depthMaps != pairDepthMaps;
            }
            return pairStartNs < 0 || nowNs - pairStartNs >= periodNs(rate);
        }

        /** How long until due, ns, for the thread's wait; 0 when it is. */
        public long waitNs(long nowNs, long depthMaps) {
            if (due(nowNs, depthMaps) || busy) {
                return 0;
            }
            if (rate <= 0) {
                return DEPTH_PERIOD_GUESS_NS / 5;
            }
            return Math.max(0, pairStartNs + periodNs(rate) - nowNs);
        }

        /** Starts the due job and says its eye. */
        public int start(long nowNs, long depthMaps) {
            if (nextEye == 0) {
                pairStartNs = nowNs;
                pairDepthMaps = depthMaps;
            }
            busy = true;
            return nextEye;
        }

        /** The job is over: made a fill, or dropped and to be asked for again. */
        public void finished(boolean made) {
            busy = false;
            if (made) {
                nextEye = 1 - nextEye;
            }
        }

        /** Back to a left eye at once, after a pause or a change of size. */
        public void reset() {
            busy = false;
            nextEye = 0;
            pairStartNs = -1;
            pairDepthMaps = -1;
        }
    }
}
