package com.limelight.binding.video;

import org.junit.Test;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

/** ZipDepth's detail steps: their sizes, assets, stored values and the routes they make. */
public class DepthDetailTest {

    @Test
    public void stepsAreMultiplesOf32NearSixteenByNine() {
        for (int d = DepthDetail.LOW; d <= DepthDetail.ULTRA; d++) {
            DepthSize s = DepthDetail.size(d);
            assertEquals(0, s.width % 32);
            assertEquals(0, s.height % 32);
            assertEquals(16.0f / 9.0f, s.width / (float)s.height, 0.1f);
            if (d > DepthDetail.LOW) {
                assertTrue(s.pixels() > DepthDetail.size(d - 1).pixels());
            }
        }
        assertEquals(new DepthSize(512, 288), DepthDetail.size(DepthDetail.MEDIUM));
        assertEquals(new DepthSize(768, 448), DepthDetail.largest());
        // The largest fits the native staging's limits
        assertTrue(DepthDetail.largest().width <= XrShared.DEPTH_TEX_W_MAX);
        assertTrue(DepthDetail.largest().height <= XrShared.DEPTH_TEX_H_MAX);
    }

    @Test
    public void autoReadsAsWhereItStarts() {
        assertEquals(DepthDetail.size(DepthDetail.MEDIUM), DepthDetail.size(DepthDetail.AUTO));
        assertFalse(DepthDetail.isStep(DepthDetail.AUTO));
        assertTrue(DepthDetail.isStep(DepthDetail.ULTRA));
    }

    @Test
    public void assetsAreTheShippedExports() {
        assertEquals("zipdepth_512x288_fp16.tflite", DepthDetail.asset(DepthDetail.MEDIUM));
        assertEquals("zipdepth_384x224_fp16.tflite", DepthDetail.asset(DepthDetail.LOW));
        assertEquals("zipdepth_768x448_fp16.tflite", DepthDetail.asset(DepthDetail.ULTRA));
        // Medium is the export every Gen 2 session ran before
        assertEquals(MidasDepthSource.ZIPDEPTH.route(false).asset,
                DepthDetail.asset(DepthDetail.MEDIUM));
    }

    @Test
    public void stepForASize() {
        for (int d = DepthDetail.LOW; d <= DepthDetail.ULTRA; d++) {
            assertEquals(d, DepthDetail.stepFor(DepthDetail.size(d)));
        }
        assertEquals(-1, DepthDetail.stepFor(DepthSize.square(256)));
    }

    @Test
    public void valuesRoundTripAndAnythingElseIsAuto() {
        for (int d = 0; d < XrShared.DEPTH_DETAIL_COUNT; d++) {
            assertEquals(d, DepthDetail.parse(DepthDetail.value(d)));
        }
        assertEquals(DepthDetail.AUTO, DepthDetail.parse(null));
        assertEquals(DepthDetail.AUTO, DepthDetail.parse("insane"));
    }

    @Test
    public void onlyZipDepthOnGen2HasSteps() {
        assertTrue(MidasDepthSource.hasDetailSteps(MidasDepthSource.ZIPDEPTH.route(false)));
        assertFalse(MidasDepthSource.hasDetailSteps(MidasDepthSource.ZIPDEPTH.route(true)));
        assertFalse(MidasDepthSource.hasDetailSteps(MidasDepthSource.MIDAS.route(false)));
        for (int d = DepthDetail.LOW; d <= DepthDetail.ULTRA; d++) {
            MidasDepthSource.Route r = MidasDepthSource.detailRoute(d);
            assertTrue(r.gpu);
            assertEquals(DepthDetail.size(d), r.size);
            assertTrue(MidasDepthSource.hasDetailSteps(r));
        }
    }

    @Test
    public void aSmallerMapRunsOnTheFrontOfTheStaging() {
        DepthSize big = DepthDetail.largest();
        DepthSize small = DepthDetail.size(DepthDetail.LOW);
        assertTrue(MidasDepthSource.stagingFits(big.pixels() * 12, big.pixels() * 4, small));
        assertFalse(MidasDepthSource.stagingFits(small.pixels() * 12, small.pixels() * 4, big));
        java.nio.ByteBuffer staging = java.nio.ByteBuffer.allocateDirect(big.pixels() * 4);
        java.nio.ByteBuffer front = MidasDepthSource.front(staging, small.pixels() * 4);
        assertEquals(small.pixels() * 4, front.capacity());
        assertTrue(front.isDirect());
    }

    @Test
    public void theOverlaySaysWhatRunsAndWhy() {
        assertEquals("Depth detail: 640x352 High (auto)",
                DepthDetail.overlayLine(DepthDetail.AUTO, DepthDetail.HIGH));
        assertEquals("Depth detail: 384x224 Low",
                DepthDetail.overlayLine(DepthDetail.LOW, DepthDetail.LOW));
    }
}
