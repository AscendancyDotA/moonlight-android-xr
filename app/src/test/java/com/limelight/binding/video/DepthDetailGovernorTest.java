package com.limelight.binding.video;

import org.junit.Test;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

/**
 * Auto detail: steps down when the model cannot keep up or the native
 * governor has cut the rate, steps up only after headroom has held for the
 * up wait, ignores the windows around a step, and backs the wait off when a
 * step up is given back.
 */
public class DepthDetailGovernorTest {

    // 20 maps a second asked for: a 50 ms period, 45 ms short, 35 ms headroom
    private static final int CAP = 20;

    // Windows two seconds apart from t, all with the same numbers, until the
    // governor moves or the count runs out. Returns the move and leaves the
    // clock in time[0].
    private static int run(DepthDetailGovernor g, long[] time, int windows, int maps,
                           float inferenceMs, int target) {
        for (int i = 0; i < windows; i++) {
            time[0] += 2000;
            int move = g.window(time[0], maps, inferenceMs, CAP, target);
            if (move != DepthDetailGovernor.HOLD) {
                return move;
            }
        }
        return DepthDetailGovernor.HOLD;
    }

    @Test
    public void startsWhereAskedAndAutoStartsOnMedium() {
        assertEquals(DepthDetail.HIGH, new DepthDetailGovernor(DepthDetail.HIGH).detail());
        assertEquals(DepthDetail.MEDIUM, new DepthDetailGovernor(DepthDetail.AUTO).detail());
        assertEquals(DepthDetail.MEDIUM, new DepthDetailGovernor(99).detail());
    }

    @Test
    public void aSlowModelStepsDownAfterTwoWindows() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.HIGH);
        long[] t = { 0 };
        assertEquals(DepthDetailGovernor.HOLD, g.window(t[0] += 2000, 30, 48.0f, CAP, CAP));
        assertEquals(DepthDetailGovernor.DOWN, g.window(t[0] += 2000, 30, 48.0f, CAP, CAP));
        assertEquals(DepthDetail.MEDIUM, g.detail());
        assertFalse(g.lastDownForRate());
    }

    @Test
    public void oneSlowWindowAloneMovesNothing() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.HIGH);
        long t = 0;
        assertEquals(DepthDetailGovernor.HOLD, g.window(t += 2000, 30, 48.0f, CAP, CAP));
        assertEquals(DepthDetailGovernor.HOLD, g.window(t += 2000, 30, 30.0f, CAP, CAP));
        assertEquals(DepthDetailGovernor.HOLD, g.window(t += 2000, 30, 48.0f, CAP, CAP));
        assertEquals(DepthDetail.HIGH, g.detail());
    }

    @Test
    public void aRateCutIsPaidForInDetail() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.MEDIUM);
        long[] t = { 0 };
        // The model is quick, but the frame budget slipped and the native
        // governor halved the rate
        assertEquals(DepthDetailGovernor.DOWN, run(g, t, 5, 20, 15.0f, CAP / 2));
        assertEquals(DepthDetail.LOW, g.detail());
        assertTrue(g.lastDownForRate());
    }

    @Test
    public void atLowTheRateCutIsLeftStanding() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.LOW);
        long[] t = { 0 };
        assertEquals(DepthDetailGovernor.HOLD, run(g, t, 20, 20, 49.0f, CAP / 2));
        assertEquals(DepthDetail.LOW, g.detail());
    }

    @Test
    public void headroomHasToHoldForTheWholeWait() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.MEDIUM);
        long[] t = { 0 };
        // Medium at 13.5 ms: High would be 13.5 * 1.53 = 20.6 ms, inside 35
        int windows = (int)(DepthDetailGovernor.UP_WAIT_MS / 2000);
        assertEquals(DepthDetailGovernor.HOLD, run(g, t, windows, 20, 13.5f, CAP));
        assertEquals(DepthDetailGovernor.UP, run(g, t, 1, 20, 13.5f, CAP));
        assertEquals(DepthDetail.HIGH, g.detail());
    }

    @Test
    public void noHeadroomNoStepUp() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.HIGH);
        long[] t = { 0 };
        // High at 32 ms: Native would be 32 * 1.15 = 36.6 ms, over 35
        assertEquals(DepthDetailGovernor.HOLD, run(g, t, 200, 20, 32.0f, CAP));
        assertEquals(DepthDetail.HIGH, g.detail());
    }

    @Test
    public void aBreakInTheHeadroomStartsTheWaitAgain() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.MEDIUM);
        long[] t = { 0 };
        int windows = (int)(DepthDetailGovernor.UP_WAIT_MS / 2000);
        run(g, t, windows - 1, 20, 13.5f, CAP);
        // One window without headroom (but not short)
        assertEquals(DepthDetailGovernor.HOLD, g.window(t[0] += 2000, 20, 30.0f, CAP, CAP));
        assertEquals(DepthDetailGovernor.HOLD, run(g, t, windows, 20, 13.5f, CAP));
        assertEquals(DepthDetailGovernor.UP, run(g, t, 1, 20, 13.5f, CAP));
    }

    @Test
    public void windowsJustAfterAStepAreThrownAway() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.HIGH);
        long[] t = { 0 };
        assertEquals(DepthDetailGovernor.DOWN, run(g, t, 5, 20, 48.0f, CAP));
        // The switch's own stall, inside the settle time, counts for nothing
        assertEquals(DepthDetailGovernor.HOLD, g.window(t[0] + 1000, 1, 300.0f, CAP, CAP / 2));
        assertEquals(DepthDetailGovernor.HOLD, g.window(t[0] + 3000, 1, 300.0f, CAP, CAP / 2));
        assertEquals(DepthDetail.MEDIUM, g.detail());
    }

    @Test
    public void noMapsNoVerdict() {
        // A desktop standing still sends no frames, so the model makes no
        // maps however quick it is: that is no reason to step either way
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.MEDIUM);
        long[] t = { 0 };
        assertEquals(DepthDetailGovernor.HOLD, run(g, t, 100, 0, 0.0f, CAP));
        assertEquals(DepthDetail.MEDIUM, g.detail());
    }

    @Test
    public void aStepUpGivenBackDoublesTheWait() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.MEDIUM);
        long[] t = { 0 };
        assertEquals(DepthDetailGovernor.UP, run(g, t, 100, 20, 13.5f, CAP));
        assertEquals(DepthDetail.HIGH, g.detail());
        // High turns out too slow within the fail time
        assertEquals(DepthDetailGovernor.DOWN, run(g, t, 10, 20, 48.0f, CAP));
        assertEquals(2 * DepthDetailGovernor.UP_WAIT_MS, g.upWaitMs());
        // Again: doubled again
        assertEquals(DepthDetailGovernor.UP, run(g, t, 100, 20, 13.5f, CAP));
        assertEquals(DepthDetailGovernor.DOWN, run(g, t, 10, 20, 48.0f, CAP));
        assertEquals(4 * DepthDetailGovernor.UP_WAIT_MS, g.upWaitMs());
        // Never past the most
        for (int i = 0; i < 10; i++) {
            run(g, t, 1000, 20, 13.5f, CAP);
            run(g, t, 10, 20, 48.0f, CAP);
        }
        assertEquals(DepthDetailGovernor.UP_WAIT_MAX_MS, g.upWaitMs());
    }

    @Test
    public void aStepUpThatHoldsPutsTheWaitBack() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.MEDIUM);
        long[] t = { 0 };
        run(g, t, 100, 20, 13.5f, CAP);
        run(g, t, 10, 20, 48.0f, CAP);
        assertEquals(2 * DepthDetailGovernor.UP_WAIT_MS, g.upWaitMs());
        assertEquals(DepthDetailGovernor.UP, run(g, t, 1000, 20, 13.5f, CAP));
        // High holds well past the fail time, comfortably inside its period
        // without room for Native
        run(g, t, 30, 20, 32.0f, CAP);
        assertEquals(DepthDetailGovernor.UP_WAIT_MS, g.upWaitMs());
    }

    @Test
    public void neverPastNativeOrUnderLow() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.NATIVE);
        long[] t = { 0 };
        assertEquals(DepthDetailGovernor.HOLD, run(g, t, 200, 20, 5.0f, CAP));
        assertEquals(DepthDetail.NATIVE, g.detail());
        for (int i = 0; i < 10; i++) {
            run(g, t, 10, 20, 49.0f, CAP);
        }
        assertEquals(DepthDetail.LOW, g.detail());
    }

    @Test
    public void saysWhetherItCanStillMove() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.LOW);
        assertEquals(false, g.canStepDown());
        long[] t = { 0 };
        // Headroom for Medium: the wait towards it is running
        run(g, t, 2, 20, 5.0f, CAP);
        assertEquals(true, g.climbing());
        DepthDetailGovernor top = new DepthDetailGovernor(DepthDetail.NATIVE);
        run(top, t, 2, 20, 5.0f, CAP);
        assertEquals(false, top.climbing());
        assertEquals(true, top.canStepDown());
    }

    @Test
    public void aCapKeepsAutoUnderABrokenStep() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.NATIVE);
        g.capAt(DepthDetail.MEDIUM, 0);
        assertEquals(DepthDetail.MEDIUM, g.detail());
        long[] t = { 0 };
        assertEquals(DepthDetailGovernor.HOLD, run(g, t, 500, 20, 5.0f, CAP));
        assertEquals(DepthDetail.MEDIUM, g.detail());
    }

    @Test
    public void aStepThatWillNotLoadIsOutOfReach() {
        DepthDetailGovernor g = new DepthDetailGovernor(DepthDetail.NATIVE);
        g.dropStep(DepthDetail.NATIVE, 0);
        assertEquals(DepthDetail.HIGH, g.detail());
        long[] t = { 0 };
        assertEquals(DepthDetailGovernor.HOLD, run(g, t, 500, 20, 5.0f, CAP));
        assertEquals(DepthDetail.HIGH, g.detail());
    }
}
