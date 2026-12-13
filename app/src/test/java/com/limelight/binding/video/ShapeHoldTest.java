package com.limelight.binding.video;

import org.junit.Test;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertSame;

/** Crop jitter makes no new shapes: snapped by 5 % of the aspect and held 1.5 s. */
public class ShapeHoldTest {

    @Test
    public void aFewPercentOfAspectKeepTheShapeRunning() {
        DepthSize running = DepthInput.forPicture(384, 16f / 9f);
        assertSame(running, DepthInput.next(running, 384, 1.80f));
        assertSame(running, DepthInput.next(running, 384, 1.70f));
        // 2.39:1 is a real change
        assertEquals(new DepthSize(928, 384), DepthInput.next(running, 384, 2.39f));
        assertEquals(new DepthSize(512, 384), DepthInput.next(running, 384, 4f / 3f));
    }

    @Test
    public void aNewShapeWaitsUntilItHasStayed() {
        ShapeHold hold = new ShapeHold();
        DepthSize a = new DepthSize(672, 384);
        DepthSize b = new DepthSize(928, 384);
        assertSame(a, hold.next(a, b, 0));
        assertSame(a, hold.next(a, b, ShapeHold.HOLD_MS - 1));
        assertSame(b, hold.next(a, b, ShapeHold.HOLD_MS));
        // Flicker back to a restarts the wait
        ShapeHold flicker = new ShapeHold();
        assertSame(a, flicker.next(a, b, 0));
        assertSame(a, flicker.next(a, a, 1000));
        assertSame(a, flicker.next(a, b, 1200));
        assertSame(a, flicker.next(a, b, 1200 + ShapeHold.HOLD_MS - 1));
        assertSame(b, flicker.next(a, b, 1200 + ShapeHold.HOLD_MS));
    }

    @Test
    public void anotherShortSideGoesAtOnce() {
        ShapeHold hold = new ShapeHold();
        DepthSize a = new DepthSize(672, 384);
        DepthSize c = new DepthSize(512, 288);
        assertSame(c, hold.next(a, c, 0));
        assertSame(a, hold.next(null, a, 0));
    }
}
