package com.limelight.binding.video;

import java.nio.ByteBuffer;
import java.util.Arrays;

/**
 * Finds black bars around the picture: a 4:3 show pillarboxed in a 16:9
 * stream, a film letterboxed, a window captured with black around it. Reads
 * the renderer's small uncropped sample of the frame, RGBA with the top row
 * first, and gives the bars as fractions of the frame cut off each edge.
 *
 * A row or column is bar when almost all of it is near black: its mean luma
 * under BAR_MEAN and no more than BAR_BRIGHT_SHARE of it brighter than
 * BAR_BRIGHT, so a channel logo in a bar or a bit of noise does not end it.
 * A flat dark grey line, every texel within GREY_SPREAD of the others and
 * the mean under GREY_MEAN, is bar too, which is what a player or a captured
 * panel letterboxes with when it does not use black.
 *
 * Scanning in from an edge, a run of up to GAP_SHARE of the axis that is not
 * bar but mostly dark (subtitles or a logo sitting in a letterbox bar) does
 * not end the bar, as long as bar goes on behind it.
 *
 * Bars come in pairs, so each axis takes the smaller of its two, which never
 * cuts picture off a frame that is dark down one side only. A side may go
 * further than its pair, up to its own bar, only where the bar ends on a hard
 * edge, a line of picture with at least EDGE_SHARE of it bright: a page or a
 * browser with its own chrome along one edge letterboxes its video on one
 * side only, while a dark scene fades into its edge. Bars under MIN_BAR are
 * none, and a frame that is bar end to end (a fade, a black screen) says
 * nothing and changes nothing.
 *
 * Steady across samples, one every two seconds or so: a crop that grows has
 * to be seen GROW_SAMPLES times in a row, within a texel, and the smallest of
 * those is taken, so a dark scene does not eat into the picture; a crop that
 * shrinks, picture where the bar was, goes after SHRINK_SAMPLES, since then
 * picture is being hidden. A side whose applied bar is still all bar in the
 * sample is not shrinking, even when its edge has gone soft for a moment.
 */
public final class BlackBarDetector {

    static final int BAR_MEAN = 24;
    static final int BAR_BRIGHT = 48;
    static final float BAR_BRIGHT_SHARE = 0.03f;
    static final int GREY_MEAN = 64;
    static final int GREY_SPREAD = 10;
    static final float GAP_SHARE = 0.08f;
    // A gap line needs this much of it dark to be a caption on a bar
    static final float GAP_DARK_SHARE = 0.6f;
    static final float EDGE_SHARE = 0.5f;
    static final float MIN_BAR = 0.02f;
    static final int GROW_SAMPLES = 3;
    static final int SHRINK_SAMPLES = 2;

    static final int TOP = 0;
    static final int BOTTOM = 1;
    static final int LEFT = 2;
    static final int RIGHT = 3;

    private static final int LINE_PICTURE = 0;
    private static final int LINE_BAR = 1;
    private static final int LINE_DARK = 2;

    // In the sample's texels, per side (TOP, BOTTOM, LEFT, RIGHT): the
    // applied bars, and the candidate waiting to be applied with how often
    // it has been seen
    private final int[] applied = new int[4];
    private int[] cand;
    private int seen;
    // The last sample's own bars per side, before pairing
    private int[] lastRaw = new int[4];
    private final int width;
    private final int height;

    public BlackBarDetector(int width, int height) {
        this.width = width;
        this.height = height;
    }

    /** Luma of a pixel, 0..255, from the sample's RGBA. */
    static int luma(int r, int g, int b) {
        return (r * 54 + g * 183 + b * 19) >> 8;
    }

    // What each line of one axis is, bar, dark or picture, and whether it
    // would make a hard edge for a bar ending on it
    private static final class Lines {
        final int[] kind;
        final boolean[] hard;

        Lines(int n) {
            kind = new int[n];
            hard = new boolean[n];
        }
    }

    private static Lines classify(int n, int len, int[] sum, int[] bright, int[] dark, int[] min,
                                  int[] max) {
        Lines lines = new Lines(n);
        for (int i = 0; i < n; i++) {
            boolean black = sum[i] < BAR_MEAN * len && bright[i] <= BAR_BRIGHT_SHARE * len;
            boolean grey = sum[i] < GREY_MEAN * len && max[i] - min[i] <= GREY_SPREAD;
            if (black || grey) {
                lines.kind[i] = LINE_BAR;
            }
            else if (dark[i] >= GAP_DARK_SHARE * len) {
                lines.kind[i] = LINE_DARK;
            }
            else {
                lines.kind[i] = LINE_PICTURE;
            }
            lines.hard[i] = bright[i] >= EDGE_SHARE * len;
        }
        return lines;
    }

    // Bar lines in from one end, stepping from start by step, crossing short
    // dark gaps with bar behind them. edge[0] says whether the line the bar
    // stops on is a hard edge.
    private static int run(Lines lines, int start, int step, int n, boolean[] edge) {
        int gapMax = Math.max(1, (int)(GAP_SHARE * n));
        int count = 0;
        int i = start;
        while (count < n) {
            if (lines.kind[i] == LINE_BAR) {
                count++;
                i += step;
                continue;
            }
            // A gap of dark lines, only once a bar has started, with bar
            // behind it inside the most a gap may be
            int g = 0;
            int j = i;
            while (count > 0 && g < gapMax && count + g < n && lines.kind[j] == LINE_DARK) {
                g++;
                j += step;
            }
            if (g > 0 && count + g < n && lines.kind[j] == LINE_BAR) {
                count += g;
                i = j;
                continue;
            }
            break;
        }
        edge[0] = count < n && lines.hard[start + step * count];
        return count;
    }

    /**
     * The bars this one sample shows, per side, TOP, BOTTOM, LEFT, RIGHT, in
     * texels: paired, or a side's own where it ends on a hard edge. Null
     * when the frame is bar end to end.
     */
    int[] measure(ByteBuffer rgba) {
        int[] rowSum = new int[height], colSum = new int[width];
        int[] rowBright = new int[height], colBright = new int[width];
        int[] rowDark = new int[height], colDark = new int[width];
        int[] rowMin = new int[height], colMin = new int[width];
        int[] rowMax = new int[height], colMax = new int[width];
        Arrays.fill(rowMin, 255);
        Arrays.fill(colMin, 255);
        int base = rgba.position();
        for (int y = 0; y < height; y++) {
            for (int x = 0; x < width; x++) {
                int i = base + (y * width + x) * 4;
                int l = luma(rgba.get(i) & 0xFF, rgba.get(i + 1) & 0xFF, rgba.get(i + 2) & 0xFF);
                rowSum[y] += l;
                colSum[x] += l;
                if (l > BAR_BRIGHT) {
                    rowBright[y]++;
                    colBright[x]++;
                }
                else {
                    rowDark[y]++;
                    colDark[x]++;
                }
                if (l < rowMin[y]) rowMin[y] = l;
                if (l > rowMax[y]) rowMax[y] = l;
                if (l < colMin[x]) colMin[x] = l;
                if (l > colMax[x]) colMax[x] = l;
            }
        }
        Lines rows = classify(height, width, rowSum, rowBright, rowDark, rowMin, rowMax);
        Lines cols = classify(width, height, colSum, colBright, colDark, colMin, colMax);
        int rowsBar = 0;
        for (int y = 0; y < height; y++) {
            rowsBar += rows.kind[y] == LINE_BAR ? 1 : 0;
        }
        if (rowsBar == height) {
            return null;
        }
        boolean[] edge = new boolean[1];
        int[] raw = new int[4];
        boolean[] hard = new boolean[4];
        raw[TOP] = run(rows, 0, 1, height, edge);
        hard[TOP] = edge[0];
        raw[BOTTOM] = run(rows, height - 1, -1, height, edge);
        hard[BOTTOM] = edge[0];
        raw[LEFT] = run(cols, 0, 1, width, edge);
        hard[LEFT] = edge[0];
        raw[RIGHT] = run(cols, width - 1, -1, width, edge);
        hard[RIGHT] = edge[0];
        lastRaw = raw;

        int[] out = new int[4];
        pairAxis(raw, hard, TOP, BOTTOM, height, out);
        pairAxis(raw, hard, LEFT, RIGHT, width, out);
        return out;
    }

    private static void pairAxis(int[] raw, boolean[] hard, int a, int b, int n, int[] out) {
        int pair = Math.min(raw[a], raw[b]);
        float min = MIN_BAR * n;
        int cap = (int)(n * 0.45f);
        for (int s : new int[] { a, b }) {
            int v = hard[s] && raw[s] >= min ? raw[s] : pair;
            // Never more than the crop allows, which keeps a tenth of each axis
            out[s] = v < min ? 0 : Math.min(v, cap);
        }
    }

    /**
     * One sample. Returns true when the applied bars changed, which bars()
     * then gives.
     */
    public boolean feed(ByteBuffer rgba) {
        int[] m = measure(rgba);
        if (m == null) {
            seen = 0;
            return false;
        }
        // A side whose applied bar is still all bar keeps it
        for (int s = 0; s < 4; s++) {
            if (m[s] < applied[s] && lastRaw[s] >= applied[s]) {
                m[s] = applied[s];
            }
        }
        boolean shrink = false;
        boolean same = true;
        for (int s = 0; s < 4; s++) {
            shrink |= m[s] < applied[s];
            same &= m[s] == applied[s];
        }
        if (same) {
            seen = 0;
            cand = null;
            return false;
        }
        boolean close = cand != null;
        for (int s = 0; close && s < 4; s++) {
            close = Math.abs(m[s] - cand[s]) <= 1;
        }
        if (close) {
            // The smallest bars seen while the candidate held
            for (int s = 0; s < 4; s++) {
                cand[s] = Math.min(cand[s], m[s]);
            }
            seen++;
        }
        else {
            cand = m.clone();
            seen = 1;
        }
        if (seen < (shrink ? SHRINK_SAMPLES : GROW_SAMPLES)) {
            return false;
        }
        System.arraycopy(cand, 0, applied, 0, 4);
        cand = null;
        seen = 0;
        return true;
    }

    /** The applied bars as a crop: left, top, right, bottom, fractions of the frame. */
    public float[] bars() {
        return new float[] {
            applied[LEFT] / (float)width,
            applied[TOP] / (float)height,
            applied[RIGHT] / (float)width,
            applied[BOTTOM] / (float)height,
        };
    }

    public void reset() {
        Arrays.fill(applied, 0);
        cand = null;
        seen = 0;
    }
}
