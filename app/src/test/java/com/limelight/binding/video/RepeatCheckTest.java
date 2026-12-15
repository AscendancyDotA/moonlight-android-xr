package com.limelight.binding.video;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class RepeatCheckTest {

    @Test
    public void theSameMapIsBitForBitTheSame() {
        float[] a = new float[100];
        for (int i = 0; i < a.length; i++) {
            a[i] = i * 0.01f;
        }
        RepeatCheck.Result r = RepeatCheck.compare(a, a.clone());
        assertTrue(r.identical());
        assertEquals(0.0f, r.maxShare, 0.0f);
        assertEquals("bit for bit the same map", r.toString());
    }

    @Test
    public void aDifferenceIsASharedOfTheRange() {
        float[] a = new float[101];
        for (int i = 0; i < a.length; i++) {
            a[i] = i;
        }
        float[] b = a.clone();
        b[50] += 1.0f;
        RepeatCheck.Result r = RepeatCheck.compare(a, b);
        assertFalse(r.identical());
        assertEquals(1, r.differing);
        // The 2..98 % span of 0..100 is 96
        assertEquals(1.0f / 96.0f, r.maxShare, 1e-6f);
        assertEquals(1.0f / 101.0f / 96.0f, r.meanShare, 1e-7f);
    }
}
