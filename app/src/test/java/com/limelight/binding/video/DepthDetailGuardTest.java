package com.limelight.binding.video;

import org.junit.Test;

import java.util.Arrays;
import java.util.Set;
import java.util.TreeSet;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

/**
 * The detail guard: a short side the app died on is remembered, Auto keeps
 * under it, and a side chosen by hand is never refused, only warned about.
 */
public class DepthDetailGuardTest {

    private static Set<Integer> set(Integer... sides) {
        return new TreeSet<>(Arrays.asList(sides));
    }

    @Test
    public void theListRoundTripsAndIgnoresJunk() {
        Set<Integer> broken = set(448, 512);
        assertEquals(broken, DepthDetailGuard.parse(DepthDetailGuard.format(broken)));
        assertTrue(DepthDetailGuard.parse(null).isEmpty());
        assertTrue(DepthDetailGuard.parse("").isEmpty());
        // Round 2's steps, out of range and words are not sides
        assertEquals(set(448), DepthDetailGuard.parse("0,4,x, 448,9999"));
    }

    @Test
    public void aTrialLeftOverIsBroken() {
        assertEquals(set(448), DepthDetailGuard.afterStart(set(), 448));
        assertEquals(set(448, 512), DepthDetailGuard.afterStart(set(448), 512));
        assertEquals(set(448), DepthDetailGuard.afterStart(set(448), -1));
    }

    @Test
    public void aChoiceByHandIsNeverRefused() {
        assertEquals(512, DepthDetailGuard.startSide(512, set(512)));
        assertEquals(448, DepthDetailGuard.startSide(448, set(384)));
        assertEquals(1440, DepthDetailGuard.startSide(1440, set(448)));
        assertEquals(416, DepthDetailGuard.startSide(400, set()));
    }

    @Test
    public void autoKeepsUnderEveryBrokenSide() {
        assertEquals(DepthDetail.NATIVE, DepthDetailGuard.highestAllowed(set()));
        assertEquals(DepthDetail.NATIVE, DepthDetailGuard.highestAllowed(set(448)));
        assertEquals(DepthDetail.HIGH, DepthDetailGuard.highestAllowed(set(384)));
        assertEquals(DepthDetail.MEDIUM, DepthDetailGuard.highestAllowed(set(320, 512)));
        // Nothing left under: Low, since Auto has to run something
        assertEquals(DepthDetail.LOW, DepthDetailGuard.highestAllowed(set(224)));
        assertEquals(DepthDetail.LOW, DepthDetailGuard.highestAllowed(set(32)));
        assertEquals(288, DepthDetailGuard.startSide(DepthDetail.AUTO, set()));
        assertEquals(288, DepthDetailGuard.startSide(DepthDetail.AUTO, set(448)));
        assertEquals(224, DepthDetailGuard.startSide(DepthDetail.AUTO, set(256)));
    }

    @Test
    public void warningsSayWhatIsKnown() {
        assertEquals("448 ended the app before", DepthDetailGuard.warning(448, set(448), 384));
        assertEquals("512 is above 448, which ended the app before",
                DepthDetailGuard.warning(512, set(448), 384));
        assertEquals("416 is above 384, the largest that has run here",
                DepthDetailGuard.warning(416, set(), 384));
        assertEquals("448 is experimental", DepthDetailGuard.warning(448, set(), 0));
        assertNull(DepthDetailGuard.warning(384, set(448), 384));
        assertNull(DepthDetailGuard.warning(288, set(), 0));
        assertNull(DepthDetailGuard.warning(512, set(), 512));
        assertEquals(448, DepthDetailGuard.proven(384, 448));
        assertEquals(448, DepthDetailGuard.proven(448, 288));
    }
}
