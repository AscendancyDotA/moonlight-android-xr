package com.limelight.capture;

import org.junit.Test;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

/** The capture source's rules: what it has no host for, its size, its crop and its frame meter. */
public class CaptureSourceTest {

    @Test
    public void onlyTheStreamHasAHostToTalkTo() {
        assertTrue(CaptureSource.hasHost(CaptureSource.Kind.STREAM));
        assertTrue(CaptureSource.sendsInput(CaptureSource.Kind.STREAM));
        assertTrue(CaptureSource.playsAudio(CaptureSource.Kind.STREAM));
        assertTrue(CaptureSource.endsConnection(CaptureSource.Kind.STREAM));
        assertFalse(CaptureSource.hasHost(CaptureSource.Kind.CAPTURE));
        assertFalse(CaptureSource.sendsInput(CaptureSource.Kind.CAPTURE));
        assertFalse(CaptureSource.playsAudio(CaptureSource.Kind.CAPTURE));
        assertFalse(CaptureSource.endsConnection(CaptureSource.Kind.CAPTURE));
    }

    @Test
    public void singleAppFromAndroid14() {
        assertFalse(CaptureSource.offersSingleApp(32));
        assertFalse(CaptureSource.offersSingleApp(33));
        assertTrue(CaptureSource.offersSingleApp(34));
        assertTrue(CaptureSource.offersSingleApp(36));
    }

    @Test
    public void sizeKeepsAStreamResolutionAsItIs() {
        assertArrayEquals(new int[] { 1920, 1080 }, CaptureSource.captureSize(1920, 1080));
        assertArrayEquals(new int[] { 2560, 1440 }, CaptureSource.captureSize(2560, 1440));
        assertArrayEquals(new int[] { 1280, 720 }, CaptureSource.captureSize(1280, 720));
    }

    @Test
    public void sizeIsLandscapeCappedAndEven() {
        assertArrayEquals(new int[] { 1920, 1080 }, CaptureSource.captureSize(1080, 1920));
        assertArrayEquals(new int[] { 2560, 1440 }, CaptureSource.captureSize(3840, 2160));
        int[] odd = CaptureSource.captureSize(1366, 767);
        assertEquals(0, odd[0] % 2);
        assertEquals(0, odd[1] % 2);
        int[] wide = CaptureSource.captureSize(5120, 1440);
        assertEquals(2560, wide[0]);
        assertEquals(720, wide[1]);
    }

    @Test
    public void unusableSizeFallsBackTo1080p() {
        assertArrayEquals(new int[] { 1920, 1080 }, CaptureSource.captureSize(0, 0));
        assertArrayEquals(new int[] { 1920, 1080 }, CaptureSource.captureSize(100, 50));
    }

    @Test
    public void noCropStartsOnAutoAnyOtherIsKept() {
        int off = 0, auto = 1;
        assertEquals(auto, CaptureSource.startCrop(off, off, auto));
        assertEquals(auto, CaptureSource.startCrop(auto, off, auto));
        assertEquals(3, CaptureSource.startCrop(3, off, auto));
    }

    @Test
    public void meterWaitsThenMovesThenStalls() {
        CaptureSource.FrameMeter m = new CaptureSource.FrameMeter();
        assertFalse(m.sample(0, 0));
        assertEquals(CaptureSource.Flow.WAITING, m.flow());
        assertFalse(m.sample(0, 1000));
        assertEquals(CaptureSource.Flow.WAITING, m.flow());

        assertTrue(m.sample(72, 2000));
        assertEquals(CaptureSource.Flow.MOVING, m.flow());
        assertEquals(72.0f, m.fps(), 0.01f);
        assertFalse(m.sample(144, 3000));

        // One quiet second is not a stall yet, two are
        assertFalse(m.sample(144, 4000));
        assertEquals(CaptureSource.Flow.MOVING, m.flow());
        assertTrue(m.sample(144, 5000));
        assertEquals(CaptureSource.Flow.STALLED, m.flow());
        assertEquals(2000, m.stalledMs(5000));
        assertEquals(0.0f, m.fps(), 0.01f);

        assertTrue(m.sample(174, 6000));
        assertEquals(CaptureSource.Flow.MOVING, m.flow());
        assertEquals(30.0f, m.fps(), 0.01f);
        assertEquals(0, m.stalledMs(6000));
    }

    @Test
    public void meterStartingWithFramesIsMoving() {
        CaptureSource.FrameMeter m = new CaptureSource.FrameMeter();
        assertTrue(m.sample(10, 0));
        assertEquals(CaptureSource.Flow.MOVING, m.flow());
    }

    @Test
    public void overlaySaysSizeRateAndVisibility() {
        CaptureSource.FrameMeter m = new CaptureSource.FrameMeter();
        m.sample(0, 0);
        m.sample(60, 1000);
        String s = CaptureSource.overlayLines(1920, 1080, m, 1000, 1280, 720, Boolean.FALSE);
        assertEquals("Source: Quest capture 1920x1080 (app 1280x720)\n"
                + "Capture: 60.0 frames/s\n"
                + "Captured app visible: no", s);

        CaptureSource.FrameMeter w = new CaptureSource.FrameMeter();
        w.sample(0, 0);
        assertEquals("Source: Quest capture 1920x1080\nCapture: waiting for the first frame",
                CaptureSource.overlayLines(1920, 1080, w, 0, 0, 0, null));

        m.sample(60, 2000);
        m.sample(60, 3000);
        assertEquals("Capture: STALLED, no frame for 2.0 s", CaptureSource.flowLine(m, 3000));
    }
}
