package com.limelight.binding.video;

import java.util.Arrays;
import java.util.Locale;

/**
 * Round 11: two maps of the same input compared, for the depth model's
 * repeat check (MidasDepthSource): the largest and the mean difference, as
 * shares of the first map's 2..98 % span. Plain arrays, so the unit tests
 * reach it.
 */
final class RepeatCheck {

    static final class Result {
        final float maxShare;
        final float meanShare;
        final int differing;
        final int count;

        Result(float maxShare, float meanShare, int differing, int count) {
            this.maxShare = maxShare;
            this.meanShare = meanShare;
            this.differing = differing;
            this.count = count;
        }

        boolean identical() {
            return differing == 0;
        }

        @Override
        public String toString() {
            if (identical()) {
                return "bit for bit the same map";
            }
            return String.format(Locale.ROOT,
                    "%d of %d texels differ, max %.4f%% and mean %.5f%% of the range",
                    differing, count, maxShare * 100.0f, meanShare * 100.0f);
        }
    }

    private RepeatCheck() {
    }

    static Result compare(float[] a, float[] b) {
        int n = Math.min(a.length, b.length);
        if (n == 0) {
            return new Result(0.0f, 0.0f, 0, 0);
        }
        float[] sorted = Arrays.copyOf(a, n);
        Arrays.sort(sorted);
        float lo = sorted[(int)(0.02 * (n - 1))];
        float hi = sorted[(int)(0.98 * (n - 1))];
        float span = Math.max(hi - lo, 1e-9f);
        double sum = 0.0;
        float max = 0.0f;
        int differing = 0;
        for (int i = 0; i < n; i++) {
            if (Float.floatToRawIntBits(a[i]) != Float.floatToRawIntBits(b[i])) {
                differing++;
            }
            float d = Math.abs(a[i] - b[i]);
            if (!Float.isNaN(d)) {
                sum += d;
                max = Math.max(max, d);
            }
        }
        return new Result(max / span, (float)(sum / n / span), differing, n);
    }
}
