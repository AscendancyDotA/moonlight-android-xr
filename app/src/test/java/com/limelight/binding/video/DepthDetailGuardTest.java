package com.limelight.binding.video;

import org.junit.Test;

import java.util.Arrays;
import java.util.Collections;
import java.util.Set;
import java.util.TreeSet;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

/** The detail guard: a step the app died on is kept out, and the rest still run. */
public class DepthDetailGuardTest {

    private static Set<Integer> set(Integer... steps) {
        return new TreeSet<>(Arrays.asList(steps));
    }

    @Test
    public void theListRoundTripsAndIgnoresJunk() {
        Set<Integer> broken = set(DepthDetail.HIGH, DepthDetail.NATIVE);
        assertEquals(broken, DepthDetailGuard.parse(DepthDetailGuard.format(broken)));
        assertTrue(DepthDetailGuard.parse(null).isEmpty());
        assertTrue(DepthDetailGuard.parse("").isEmpty());
        // Auto, out of range and words are not steps
        assertEquals(set(DepthDetail.NATIVE), DepthDetailGuard.parse("0,9,x, 4"));
    }

    @Test
    public void aStepLeftOnTrialIsBrokenNextTime() {
        Set<Integer> none = Collections.emptySet();
        assertEquals(set(DepthDetail.NATIVE), DepthDetailGuard.afterStart(none, DepthDetail.NATIVE));
        // No mark, nothing added
        assertEquals(none, DepthDetailGuard.afterStart(none, -1));
    }

    @Test
    public void aBrokenChoiceRunsTheStepUnderIt() {
        Set<Integer> broken = set(DepthDetail.NATIVE);
        assertEquals(DepthDetail.HIGH, DepthDetailGuard.startStep(DepthDetail.NATIVE, broken));
        assertEquals(DepthDetail.HIGH, DepthDetailGuard.startStep(DepthDetail.HIGH, broken));
        // Auto starts on Medium
        assertEquals(DepthDetail.MEDIUM, DepthDetailGuard.startStep(DepthDetail.AUTO, broken));
        // Nothing under it left, so over it
        assertEquals(DepthDetail.MEDIUM,
                DepthDetailGuard.startStep(DepthDetail.LOW, set(DepthDetail.LOW)));
    }

    @Test
    public void autoClimbsNoHigherThanTheFirstBrokenStep() {
        assertEquals(DepthDetail.NATIVE, DepthDetailGuard.highestAllowed(set()));
        assertEquals(DepthDetail.HIGH, DepthDetailGuard.highestAllowed(set(DepthDetail.NATIVE)));
        assertEquals(-1, DepthDetailGuard.highestAllowed(set(1, 2, 3, 4)));
    }
}
