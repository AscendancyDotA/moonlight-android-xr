package com.limelight.capture;

import org.junit.Test;

import java.util.List;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

/** The service's name for Android, and the adb commands that turn it on. */
public class CaptureInputSetupTest {

    private static final String DEBUG = "com.gilleece.moonlightxr.debug";

    @Test
    public void theComponentIsTheAppIdAndTheFullClass() {
        assertEquals("com.gilleece.moonlightxr.debug/com.limelight.capture.CaptureInputService",
                CaptureInputSetup.component(DEBUG));
    }

    @Test
    public void theAdbCommandsAreTheThreeOneTimeSteps() {
        List<String> c = CaptureInputSetup.adbCommands(DEBUG);
        assertEquals(3, c.size());
        assertEquals("adb shell appops set com.gilleece.moonlightxr.debug"
                + " ACCESS_RESTRICTED_SETTINGS allow", c.get(0));
        assertEquals("adb shell settings put secure enabled_accessibility_services"
                + " com.gilleece.moonlightxr.debug/com.limelight.capture.CaptureInputService",
                c.get(1));
        assertEquals("adb shell settings put secure accessibility_enabled 1", c.get(2));
        assertTrue(CaptureInputSetup.dialogText(DEBUG, false, false)
                .contains(c.get(1)));
    }

    @Test
    public void theServiceIsFoundAmongOthers() {
        String full = CaptureInputSetup.component(DEBUG);
        assertTrue(CaptureInputSetup.enabledIn(full, DEBUG));
        assertTrue(CaptureInputSetup.enabledIn("a.b/.C:" + full, DEBUG));
        assertFalse(CaptureInputSetup.enabledIn(null, DEBUG));
        assertFalse(CaptureInputSetup.enabledIn("", DEBUG));
        // The release build's id is another app
        assertFalse(CaptureInputSetup.enabledIn(
                CaptureInputSetup.component("com.gilleece.moonlightxr"), DEBUG));
    }

    @Test
    public void theStatusSaysBoth() {
        assertEquals("Accessibility service: off, restricted settings blocked",
                CaptureInputSetup.status(false, false));
        assertEquals("Accessibility service: ON", CaptureInputSetup.status(true, null));
    }
}
