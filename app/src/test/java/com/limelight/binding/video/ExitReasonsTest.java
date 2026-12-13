package com.limelight.binding.video;

import org.junit.Test;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

/** How the last run's end is worded in the log at the next start. */
public class ExitReasonsTest {

    @Test
    public void reasonsHaveNames() {
        assertEquals("native crash", ExitReasons.reasonName(5));
        assertEquals("crash", ExitReasons.reasonName(4));
        assertEquals("user requested", ExitReasons.reasonName(10));
        assertEquals("reason 99", ExitReasons.reasonName(99));
        assertTrue(ExitReasons.abnormal(5));
        assertTrue(ExitReasons.abnormal(6));
        assertFalse(ExitReasons.abnormal(10));
        assertFalse(ExitReasons.abnormal(1));
    }

    @Test
    public void aNativeCrashSaysItsSignalAndWhatTheModelWasDoing() {
        String line = ExitReasons.line(0L, 5, 11, "crash in libtensorflowlite_gpu_jni.so",
                512000, 1024000, "depth model first maps at 800x448 (short 448)");
        assertTrue(line.contains(": native crash, signal 11, "));
        assertTrue(line.contains("\"crash in libtensorflowlite_gpu_jni.so\""));
        assertTrue(line.contains("pss 500 MB rss 1000 MB"));
        assertTrue(line.endsWith("was doing: depth model first maps at 800x448 (short 448)"));
        String quiet = ExitReasons.line(0L, 10, 0, null, 0, 0, null);
        assertTrue(quiet.endsWith(": user requested, status 0"));
    }
}
