package com.limelight.binding.video;

import org.junit.Test;

import static org.junit.Assert.assertEquals;

/**
 * Auto depth rate on made up windows: climbing while the model has room,
 * stepping down when the native governor cuts or the model runs long,
 * leaving the detail to move first, and backing off a step up that fails.
 */
public class DepthRateGovernorTest {

    // n windows two seconds apart from t[0] on, the last move returned
    private static int run(DepthRateGovernor g, long[] t, int n, int maps, float ms, int target,
                           boolean canDrop, boolean canRise) {
        int move = DepthRateGovernor.HOLD;
        for (int i = 0; i < n; i++) {
            t[0] += 2000;
            int m = g.window(t[0], maps, ms, target < 0 ? g.rate() : target, canDrop, canRise);
            if (m != DepthRateGovernor.HOLD) {
                move = m;
            }
        }
        return move;
    }

    @Test
    public void theRangeIsTheRowsCells() {
        assertEquals(10, DepthRateGovernor.MIN);
        assertEquals(30, DepthRateGovernor.MAX);
        assertEquals(20, DepthRateGovernor.clamp(22));
        assertEquals(10, DepthRateGovernor.clamp(3));
        assertEquals(30, DepthRateGovernor.clamp(45));
    }

    @Test
    public void climbsToTheHighestRateTheModelHolds() {
        // 20 ms a map: 25 a second leaves 40 ms, 0.75 of which is 30; 30 a
        // second leaves 33 ms, 0.75 of which is 25, so 30 is reached; nothing
        // past it
        DepthRateGovernor g = new DepthRateGovernor(20);
        long[] t = { 0 };
        run(g, t, 200, 40, 20.0f, -1, false, false);
        assertEquals(30, g.rate());
    }

    @Test
    public void stopsWhereTheNextRateWouldNotFit() {
        // 28 ms a map: 25 a second wants it under 30 and gets it, 30 a
        // second would want it under 25, so it holds at 25
        DepthRateGovernor g = new DepthRateGovernor(20);
        long[] t = { 0 };
        run(g, t, 200, 40, 28.0f, -1, false, false);
        assertEquals(25, g.rate());
    }

    @Test
    public void aCutFromTheNativeGovernorStepsDown() {
        DepthRateGovernor g = new DepthRateGovernor(25);
        long[] t = { 0 };
        assertEquals(DepthRateGovernor.DOWN, run(g, t, 4, 40, 15.0f, 18, false, false));
        assertEquals(20, g.rate());
    }

    @Test
    public void aSlowModelStepsDown() {
        // 50 ms is past 0.9 of the period at 25 a second and at 20, not at 15
        DepthRateGovernor g = new DepthRateGovernor(25);
        long[] t = { 0 };
        run(g, t, 20, 40, 50.0f, -1, false, false);
        assertEquals(15, g.rate());
    }

    @Test
    public void theDetailMovesFirst() {
        DepthRateGovernor g = new DepthRateGovernor(20);
        long[] t = { 0 };
        // Too slow, but the detail can still drop: the rate stays
        assertEquals(DepthRateGovernor.HOLD, run(g, t, 20, 40, 60.0f, -1, true, false));
        assertEquals(20, g.rate());
        // Room to spare, but the detail can still rise: the rate stays
        assertEquals(DepthRateGovernor.HOLD, run(g, t, 200, 40, 5.0f, -1, false, true));
        assertEquals(20, g.rate());
    }

    @Test
    public void neverUnderTheBottomStep() {
        DepthRateGovernor g = new DepthRateGovernor(10);
        long[] t = { 0 };
        assertEquals(DepthRateGovernor.HOLD, run(g, t, 20, 40, 200.0f, -1, false, false));
        assertEquals(10, g.rate());
    }

    @Test
    public void aStepUpGivenBackDoublesTheWait() {
        DepthRateGovernor g = new DepthRateGovernor(20);
        long[] t = { 0 };
        assertEquals(DepthRateGovernor.UP, run(g, t, 10, 40, 20.0f, -1, false, false));
        assertEquals(25, g.rate());
        // The frame budget cannot take it: cut, and down again soon after
        assertEquals(DepthRateGovernor.DOWN, run(g, t, 5, 40, 20.0f, 20, false, false));
        assertEquals(2 * DepthRateGovernor.UP_WAIT_MS, g.upWaitMs());
    }

    @Test
    public void noMapsSaysNothing() {
        DepthRateGovernor g = new DepthRateGovernor(20);
        long[] t = { 0 };
        assertEquals(DepthRateGovernor.HOLD, run(g, t, 100, 0, 0.0f, -1, false, false));
        assertEquals(20, g.rate());
    }
}
