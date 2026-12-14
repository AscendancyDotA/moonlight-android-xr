package com.limelight.binding.video;

import org.junit.Test;

import static org.junit.Assert.assertEquals;

/** Free depth rates from a map every 4 s to 240 a second. */
public class DepthRatesTest {

    @Test
    public void anyRateInRangeIsKept() {
        assertEquals(0.25f, DepthRates.clamp(0.25f, 20), 0f);
        assertEquals(0.25f, DepthRates.clamp(0.1f, 20), 0f);
        assertEquals(2.5f, DepthRates.clamp(2.5f, 20), 0f);
        assertEquals(240f, DepthRates.clamp(240, 20), 0f);
        assertEquals(240f, DepthRates.clamp(1000, 20), 0f);
        assertEquals(20f, DepthRates.clamp(Float.NaN, 20), 0f);
    }

    @Test
    public void typedRatesTakeAPointOrAComma() {
        assertEquals(0.25f, DepthRates.parse("0.25", 20), 0f);
        assertEquals(0.5f, DepthRates.parse(" 0,5 ", 20), 0f);
        assertEquals(144f, DepthRates.parse("144", 20), 0f);
        assertEquals(20f, DepthRates.parse("", 20), 0f);
        assertEquals(20f, DepthRates.parse("fast", 20), 0f);
        assertEquals(240f, DepthRates.parse("1e9", 20), 0f);
    }

    @Test
    public void ratesAreWrittenShort() {
        assertEquals("20", DepthRates.format(20));
        assertEquals("0.25", DepthRates.format(0.25f));
        assertEquals("2.5", DepthRates.format(2.5f));
        assertEquals("240", DepthRates.format(240));
    }

    @Test
    public void theStepsWalkTheLadder() {
        assertEquals(0.25f, DepthRates.step(0.5f, false), 0f);
        assertEquals(0.25f, DepthRates.step(0.25f, false), 0f);
        assertEquals(0.5f, DepthRates.step(0.25f, true), 0f);
        assertEquals(25f, DepthRates.step(22, true), 0f);
        assertEquals(20f, DepthRates.step(22, false), 0f);
        assertEquals(240f, DepthRates.step(200, true), 0f);
        assertEquals(240f, DepthRates.step(240, true), 0f);
    }

    @Test
    public void pastTheDisplayIsTheDisplay() {
        assertEquals(90f, DepthRates.reachable(240, 90), 0f);
        assertEquals(0.25f, DepthRates.reachable(0.25f, 90), 0f);
        assertEquals(240f, DepthRates.reachable(240, 0), 0f);
        assertEquals("Depth 0.2/s (target 0.25)", DepthRates.overlayLine(0.24f, 0.25f));
    }

    @Test
    public void aFixedRateSaysWhatThePipelineReaches() {
        assertEquals("Depth 14.8/s (auto, target 15)",
                DepthRates.overlayLine(14.8f, 15, true, 90));
        // Held: the setting, nothing more
        assertEquals("Depth 29.0/s (fixed 30)", DepthRates.overlayLine(29f, 30, false, 90));
        // Out of reach: the setting stays, the shortfall is said
        assertEquals("Depth 12.0/s (fixed 30, pipeline reaches 40%)",
                DepthRates.overlayLine(12f, 30, false, 90));
        // Past the display: one a frame, judged against the display
        assertEquals("Depth 88.0/s (fixed 120, one a frame at 90 Hz)",
                DepthRates.overlayLine(88f, 120, false, 90));
        assertEquals("Depth 45.0/s (fixed 120, one a frame at 90 Hz, pipeline reaches 50%)",
                DepthRates.overlayLine(45f, 120, false, 90));
        // Nothing measured yet is not a shortfall
        assertEquals("Depth 0.0/s (fixed 30)", DepthRates.overlayLine(0f, 30, false, 0));
    }

    @Test
    public void autoStartsFromAnySetting() {
        assertEquals(10, new DepthRateGovernor(0.25f).rate());
        assertEquals(30, new DepthRateGovernor(240f).rate());
        assertEquals(20, new DepthRateGovernor(22.5f).rate());
    }
}
