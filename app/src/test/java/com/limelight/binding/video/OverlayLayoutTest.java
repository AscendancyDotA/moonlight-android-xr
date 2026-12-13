package com.limelight.binding.video;

import com.limelight.capture.CaptureSource;

import org.junit.Test;

import java.util.ArrayList;
import java.util.List;
import java.util.Set;
import java.util.TreeSet;

import static com.limelight.binding.video.XrShared.*;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

/** The stats panel shows every line whole, at the longest values a session can have. */
public class OverlayLayoutTest {

    // Droid Sans Mono's advance over its size, near enough for every
    // monospace face a headset has
    private static final float ADVANCE = 0.6f;

    // Every line the overlay can carry at once, each at its longest
    static String longestStats() {
        Set<Integer> broken = new TreeSet<>();
        broken.add(1408);
        List<String> l = new ArrayList<>();
        l.add("23:59  Battery 100%");
        // The decoder's block, as Game builds it on a 4K HEVC HDR stream
        l.add("Video stream: 3840x2160 119.88 FPS (Codec: HEVC Main 10 HDR)");
        l.add("Incoming frame rate from network: 119.88 FPS");
        l.add("Rendering frame rate: 119.88 FPS");
        l.add("Frames dropped by your network connection: 100.00%");
        l.add("Average network latency: 999 ms (variance: 999 ms)");
        l.add("Host processing latency min/max/average: 99.9/99.9/99.9 ms");
        l.add("Average decoding time: 99.99 ms");
        l.add("Audio underruns: 99999 (99999 in the last minute)");
        l.add(CaptureSource.overlayLines(2560, 1440, new CaptureSource.FrameMeter(), 0, 3840, 2160,
                Boolean.FALSE));
        l.add("Display: 120 Hz, 90 asked");
        l.add("Warp GPU: 99.99 ms");
        l.add("Depth model: ZipDepth gpu, kernels compiled and saved, gpu refused this size");
        l.add(DepthDetail.overlayLine(DepthDetail.AUTO, new DepthSize(3840, 1440),
                "cpu (2 threads), gpu refused this size") + ", moved in 99999 ms");
        l.add("Depth model cache: 32/32 kept, 99999 hits, 99999 misses, last compile 99999 ms"
                + " (gpu, kernels compiled and saved), compiling 3840x1440");
        l.add("Warning: " + DepthDetailGuard.warning(1440, broken, 1408));
        l.add(HoleFill.overlayLine(HoleFill.INPAINT, true, EDGE_DILATION_MAX, 99.9f,
                (1440 << 16) | 3840, HoleFill.RATE_MAX));
        l.add(InpaintNet.overlayLine(new DepthSize(3840, 1472), 9999.9f, 999.9f, 0.25f,
                "building 3840x1472 in the background, fill meanwhile", 100));
        l.add("Inpaint net cache: 32/32 kept, 99999 hits, 99999 misses, last compile 99999 ms"
                + " (cpu (2 threads), gpu refused this size), compiling 3840x1472");
        l.add("Warning: " + InpaintNetGuard.warning(1440, broken, 1408));
        l.add("Crop: Auto " + XrCrop.describe(new float[] { 0.125f, 0.125f, 0.125f, 0.125f }));
        l.add(DepthRates.overlayLine(239.9f, 0.25f) + " auto");
        l.add("Depth inference: 99999.9 ms");
        l.add("Depth age: 99999 ms");
        l.add("Depth frames skipped: 9999999");
        return String.join("\n", l);
    }

    @Test
    public void everyLineIsShownWholeAtTheLongestValues() {
        String text = longestStats();
        OverlayLayout.Result r = OverlayLayout.layout(text, ADVANCE, OVERLAY_WIDTH,
                OVERLAY_HEIGHT);
        assertTrue(r.fits);
        assertTrue(r.height <= OVERLAY_HEIGHT && r.width <= OVERLAY_WIDTH);
        // Every line fits its width at the size drawn
        for (String line : r.lines) {
            assertTrue(line, line.length() * ADVANCE * r.textSize + 2 * OverlayLayout.PAD
                    <= OVERLAY_WIDTH + 0.5f);
        }
        // Nothing lost: the drawn lines put back together are the text
        assertEquals(squash(text), squash(String.join(" ", r.lines)));
        // And it still reads at the normal size
        assertEquals(OverlayLayout.TEXT_SIZE, r.textSize, 0.0f);
    }

    @Test
    public void theEdgeLineThatWasCutIsWhole() {
        String edges = HoleFill.overlayLine(HoleFill.INPAINT, true, 2, 0.7f, (216 << 16) | 384, 0);
        // Wider than the old 768 px texture's 57 columns
        assertTrue(edges.length() * ADVANCE * 22 + 16 > 768 || edges.length() > 50);
        OverlayLayout.Result r = OverlayLayout.layout(edges, ADVANCE, OVERLAY_WIDTH,
                OVERLAY_HEIGHT);
        assertEquals(1, r.lines.size());
        assertEquals(edges, r.lines.get(0));
    }

    @Test
    public void thePanelGrowsWithItsLines() {
        OverlayLayout.Result small = OverlayLayout.layout("Warp GPU: 1.00 ms", ADVANCE,
                OVERLAY_WIDTH, OVERLAY_HEIGHT);
        OverlayLayout.Result big = OverlayLayout.layout(longestStats(), ADVANCE, OVERLAY_WIDTH,
                OVERLAY_HEIGHT);
        assertTrue(small.width < big.width && small.height < big.height);
        assertEquals(1, small.lines.size());
    }

    @Test
    public void aLongLineWrapsAtACommaAndIndents() {
        List<String> parts = OverlayLayout.wrap("aaaa bbbb, cccc dddd, eeee ffff, gggg", 20);
        assertTrue(parts.size() > 1);
        for (int i = 0; i < parts.size(); i++) {
            assertTrue(parts.get(i).length() <= 20);
            if (i > 0) {
                assertTrue(parts.get(i).startsWith(OverlayLayout.CONTINUATION));
            }
        }
        assertEquals("aaaa bbbb, cccc", parts.get(0));
        // A word longer than the line is cut hard
        List<String> hard = OverlayLayout.wrap("x".repeat(50), 20);
        assertEquals(20, hard.get(0).length());
        assertEquals(squash("x".repeat(50)), squash(String.join("", hard)));
    }

    @Test
    public void tooManyLinesStepTheSizeDownRatherThanCutOne() {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < 60; i++) {
            sb.append("Line ").append(i).append('\n');
        }
        OverlayLayout.Result r = OverlayLayout.layout(sb.toString(), ADVANCE, OVERLAY_WIDTH,
                OVERLAY_HEIGHT);
        assertTrue(r.fits);
        assertEquals(60, r.lines.size());
        assertTrue(r.textSize < OverlayLayout.TEXT_SIZE);
        assertTrue(r.baseline(59) <= r.height);
    }

    private static String squash(String s) {
        return s.replaceAll("\\s+", "");
    }
}
