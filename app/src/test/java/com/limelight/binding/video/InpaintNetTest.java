package com.limelight.binding.video;

import org.junit.Test;

import java.io.File;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;

import static com.limelight.binding.video.XrShared.*;
import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

/**
 * iw3's inpainting network as a hole fill: its free short side and rate and
 * the 3D tab's steps through them, its padding, the window grids its export
 * names, when its thread runs it and how old its results may get.
 */
public class InpaintNetTest {

    private static final long S = 1_000_000_000L;

    @Test
    public void anyRateIsKeptAndNothingIsRefused() {
        assertEquals(InpaintNet.RATE_DEPTH, InpaintNet.clampRate(0), 0f);
        assertEquals(InpaintNet.RATE_DEPTH, InpaintNet.clampRate(-3), 0f);
        assertEquals(InpaintNet.RATE_DEPTH, InpaintNet.clampRate(Float.NaN), 0f);
        assertEquals(1, InpaintNet.clampRate(1), 0f);
        assertEquals(7, InpaintNet.clampRate(7), 0f);
        assertEquals(0.25f, InpaintNet.clampRate(0.25f), 0f);
        assertEquals(0.25f, InpaintNet.clampRate(0.1f), 0f);
        assertEquals(2.5f, InpaintNet.clampRate(2.5f), 0f);
        assertEquals(240, InpaintNet.clampRate(240), 0f);
        assertEquals(InpaintNet.RATE_MAX, InpaintNet.clampRate(5000), 0f);
        assertEquals("with the depth", InpaintNet.rateName(0));
        assertEquals("7/s", InpaintNet.rateName(7));
        assertEquals("0.25/s", InpaintNet.rateName(0.25f));
        assertEquals(0.5f, InpaintNet.parseRate("0,5", 0), 0f);
        assertEquals(0f, InpaintNet.parseRate("", 0), 0f);
        assertEquals(3f, InpaintNet.parseRate("x", 3), 0f);
    }

    @Test
    public void theSidesAreTheDepthInputsAnyThirtyTwoStep() {
        // Typed numbers keep any multiple of 32 from 32 to 1440
        assertEquals(32, DepthInput.clampShort(1));
        assertEquals(1440, DepthInput.clampShort(9999));
        assertEquals(416, DepthInput.clampShort(410));
        assertEquals(224, InpaintNet.sideStep(256, false));
        assertEquals(288, InpaintNet.sideStep(256, true));
        assertEquals(32, InpaintNet.sideStep(32, false));
        assertEquals(1440, InpaintNet.sideStep(1440, true));
    }

    @Test
    public void theNetworkGetsMultiplesOfSixtyFour() {
        assertEquals(64, InpaintNet.padded(32));
        assertEquals(64, InpaintNet.padded(64));
        assertEquals(320, InpaintNet.padded(288));
        assertEquals(1472, InpaintNet.padded(1440));
        // 16:9 at 256 and 4:3 at 384
        assertEquals(new DepthSize(448, 256),
                InpaintNet.paddedSize(DepthInput.forPicture(256, 16f / 9f).width, 256));
        assertEquals(new DepthSize(512, 384),
                InpaintNet.paddedSize(DepthInput.forPicture(384, 4f / 3f).width, 384));
        assertEquals(new DepthSize(512, 320), InpaintNet.paddedSize(512, 288));
    }

    @Test
    public void theRateStepsWalkTheLadderFromAnyRate() {
        assertEquals(6, InpaintNet.rateStep(5, true), 0f);
        assertEquals(4, InpaintNet.rateStep(5, false), 0f);
        // A typed rate between the steps goes to the next one either way
        assertEquals(8, InpaintNet.rateStep(7, true), 0f);
        assertEquals(6, InpaintNet.rateStep(7, false), 0f);
        assertEquals(0.5f, InpaintNet.rateStep(1, false), 0f);
        assertEquals(0.25f, InpaintNet.rateStep(0.5f, false), 0f);
        assertEquals(0.25f, InpaintNet.rateStep(0.25f, false), 0f);
        assertEquals(1f, InpaintNet.rateStep(0.75f, true), 0f);
        assertEquals(120, InpaintNet.rateStep(90, true), 0f);
        assertEquals(240, InpaintNet.rateStep(180, true), 0f);
        assertEquals(240, InpaintNet.rateStep(240, true), 0f);
        // From with the depth, the steps start around 5
        assertEquals(6, InpaintNet.rateStep(0, true), 0f);
        assertEquals(4, InpaintNet.rateStep(0, false), 0f);
    }

    @Test
    public void theRowsCellsMoveSideAndRate() {
        assertEquals(NET_CELLS, InpaintNet.cellWords("Depth").length);
        assertEquals("Depth", InpaintNet.cellWords("Depth")[NET_CELL_RATE_DEPTH]);
        assertArrayEquals(new float[] { 224, 5 }, InpaintNet.applyCell(NET_CELL_SIDE_DOWN, 256, 5), 0f);
        assertArrayEquals(new float[] { 288, 5 }, InpaintNet.applyCell(NET_CELL_SIDE_UP, 256, 5), 0f);
        assertArrayEquals(new float[] { 256, 0 }, InpaintNet.applyCell(NET_CELL_RATE_DEPTH, 256, 5), 0f);
        assertArrayEquals(new float[] { 256, 4 }, InpaintNet.applyCell(NET_CELL_RATE_DOWN, 256, 5), 0f);
        assertArrayEquals(new float[] { 256, 6 }, InpaintNet.applyCell(NET_CELL_RATE_UP, 256, 5), 0f);
        assertArrayEquals(new float[] { 256, 5 }, InpaintNet.applyCell(99, 256, 5), 0f);
        assertEquals(NET_CELL_RATE_DEPTH, InpaintNet.cellInForce(0));
        assertEquals(-1, InpaintNet.cellInForce(12));
    }

    @Test
    public void aPairIsTheLeftEyeThenTheRightAtTheRate() {
        InpaintNet.Schedule s = new InpaintNet.Schedule(4);
        assertTrue(s.due(0, 0));
        assertEquals(0, s.start(0, 0));
        // One job at a time
        assertFalse(s.due(1, 0));
        s.finished(true);
        // The right eye straight after the left
        assertTrue(s.due(S / 100, 0));
        assertEquals(1, s.start(S / 100, 0));
        s.finished(true);
        // The next pair a quarter second after this one started
        assertFalse(s.due(S / 5, 0));
        assertEquals(S / 4 - S / 5, s.waitNs(S / 5, 0));
        assertTrue(s.due(S / 4, 0));
        assertEquals(0, s.start(S / 4, 0));
    }

    @Test
    public void aDroppedJobIsAskedForAgainForTheSameEye() {
        InpaintNet.Schedule s = new InpaintNet.Schedule(10);
        assertEquals(0, s.start(0, 0));
        s.finished(true);
        assertEquals(1, s.start(1, 0));
        // Stale when taken: no fill, the same eye again at once
        s.finished(false);
        assertTrue(s.due(2, 0));
        assertEquals(1, s.start(2, 0));
        s.finished(true);
        // A change of size or a pause starts again from the left eye
        s.start(3, 0);
        s.reset();
        assertTrue(s.due(4, 0));
        assertEquals(0, s.start(4, 0));
    }

    @Test
    public void withTheDepthAPairWaitsForANewMap() {
        InpaintNet.Schedule s = new InpaintNet.Schedule(InpaintNet.RATE_DEPTH);
        assertTrue(s.due(0, 3));
        assertEquals(0, s.start(0, 3));
        s.finished(true);
        assertTrue(s.due(1, 3));
        s.start(1, 3);
        s.finished(true);
        // However long it takes, no pair until the next map
        assertFalse(s.due(10 * S, 3));
        assertTrue(s.due(10 * S, 4));
        // A rate set live takes over
        s.setRate(2);
        assertEquals(2, s.rate(), 0f);
        assertTrue(s.due(10 * S, 3));
    }

    @Test
    public void aQuarterRateIsAPairEveryFourSeconds() {
        InpaintNet.Schedule s = new InpaintNet.Schedule(0.25f);
        assertEquals(0, s.start(0, 0));
        s.finished(true);
        assertEquals(1, s.start(1, 0));
        s.finished(true);
        assertFalse(s.due(3 * S, 0));
        assertEquals(S, s.waitNs(3 * S, 0));
        assertTrue(s.due(4 * S, 0));
        // And its fill stays shown until the next is up: a period and a half
        assertEquals(6 * S, InpaintNet.fillStaleNs(0.25f, 0, 0));
    }

    @Test
    public void staleJobsAndFillsFollowTheRate() {
        assertFalse(InpaintNet.staleJob(InpaintNet.JOB_STALE_NS));
        assertTrue(InpaintNet.staleJob(InpaintNet.JOB_STALE_NS + 1));
        // Four periods of the rate, kept between 0.4 and 4 s
        assertEquals(S, InpaintNet.fillStaleNs(4, 0, 0));
        assertEquals(InpaintNet.FILL_STALE_MIN_NS, InpaintNet.fillStaleNs(60, 0, 0));
        assertEquals(InpaintNet.FILL_STALE_MAX_NS, InpaintNet.fillStaleNs(1, 0, 0));
        // A network slower than its rate: twice a run is the pair's period
        assertEquals(4 * 2 * 300_000_000L, InpaintNet.fillStaleNs(30, 300_000_000L, 0));
        // With the depth: the depth's period, or a guess of 20 maps a second
        assertEquals(4 * 2 * 100_000_000L, InpaintNet.fillStaleNs(0, 100_000_000L, S / 20));
        assertEquals(InpaintNet.FILL_STALE_MIN_NS, InpaintNet.fillStaleNs(0, 0, 0));
    }

    @Test
    public void theGridRunsAreTheExportsWindowGrids() {
        int[][] runs = InpaintNet.gridRuns(704, 320);
        assertEquals(8, runs.length);
        assertArrayEquals(new int[] { 4, 1, 5, 11, 49152 }, runs[0]);
        assertArrayEquals(new int[] { 16, 1, 5, 11, 49152 }, runs[1]);
        assertArrayEquals(new int[] { 4, 1, 6, 12, 49152 }, runs[2]);
        assertArrayEquals(new int[] { 16, 1, 6, 12, 24576 }, runs[7]);
        assertArrayEquals(new int[] { 4, 1, 4, 7, 49152 }, InpaintNet.gridRuns(448, 256)[0]);
    }

    /** The shipped export: its input and output and every grid found and rewritten. */
    @Test
    public void theShippedExportResizes() throws IOException {
        File asset = new File("src/main/assets/" + InpaintNet.ASSET);
        if (!asset.isFile()) {
            asset = new File("app/src/main/assets/" + InpaintNet.ASSET);
        }
        assertTrue(asset.isFile());
        byte[] bytes = Files.readAllBytes(asset.toPath());
        ByteBuffer model = ByteBuffer.allocate(bytes.length).order(ByteOrder.LITTLE_ENDIAN);
        model.put(bytes).clear();
        // Input and output
        assertEquals(2, ModelShape.setInputSize(model, InpaintNet.BASE_H, InpaintNet.BASE_W,
                256, 448, InpaintNet.CHANNELS));
        int[][] from = InpaintNet.gridRuns(InpaintNet.BASE_W, InpaintNet.BASE_H);
        int[][] to = InpaintNet.gridRuns(448, 256);
        int total = 0;
        for (int i = 0; i < from.length; i++) {
            // Each grid in the reshapes' shape tensors, options and outputs
            int found = ModelShape.rewriteRuns(model, from[i], to[i]);
            assertTrue("run " + i, found >= 1);
            total += found;
        }
        // As convert_light_inpaint.py counts them
        assertEquals(16, total);
        // And nothing of the written size is left
        assertEquals(0, ModelShape.setInputSize(model, InpaintNet.BASE_H, InpaintNet.BASE_W,
                256, 448, InpaintNet.CHANNELS));
    }

    @Test
    public void theOverlaySaysSizeTimeRateRuntimeAndShare() {
        assertEquals("Inpaint net: 448x256 61.0 ms, 7.5/s of with the depth, gpu, shown 93%",
                InpaintNet.overlayLine(new DepthSize(448, 256), 61f, 7.5f, 0, "gpu", 93));
        assertEquals("Inpaint net: waiting", InpaintNet.overlayLine(null, 0, 0, 5, null, -1));
    }

    @Test
    public void theGuardWarnsButNeverRefuses() {
        java.util.Set<Integer> broken = new java.util.TreeSet<>();
        assertNull(InpaintNetGuard.warning(512, broken, 0));
        assertEquals("inpaint net 640 is above 384, the largest that has run here",
                InpaintNetGuard.warning(640, broken, 384));
        broken.add(512);
        assertEquals("inpaint net 512 ended the app before",
                InpaintNetGuard.warning(512, broken, 384));
        assertEquals("inpaint net 576 is above 512, which ended the app before",
                InpaintNetGuard.warning(576, broken, 384));
        assertNull(InpaintNetGuard.warning(256, broken, 384));
    }
}
