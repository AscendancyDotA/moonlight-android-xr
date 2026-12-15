package com.limelight.capture;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import java.util.List;

import org.junit.Test;

public class DebugCommandsTest {

    @Test
    public void theBlocksTheOwnerCopies() {
        String pkg = "com.gilleece.moonlightxr.debug";
        List<DebugCommands.Block> blocks = DebugCommands.blocks(pkg);
        assertEquals(4, blocks.size());
        // The accessibility block is round 5's three commands, unchanged
        assertEquals(CaptureInputSetup.adbCommands(pkg), blocks.get(0).commands);
        // Meta's documented pin properties, Quest 3's top levels
        assertEquals("adb shell setprop debug.oculus.cpuLevel 6", blocks.get(1).commands.get(0));
        assertEquals("adb shell setprop debug.oculus.gpuLevel 6", blocks.get(1).commands.get(1));
        assertTrue(blocks.get(1).title.contains("reboot"));
        assertEquals("adb shell setprop debug.oculus.cpuLevel \"\"", blocks.get(2).commands.get(0));
        String all = DebugCommands.all(pkg);
        for (DebugCommands.Block b : blocks) {
            assertTrue(all.contains("# " + b.title));
            for (String c : b.commands) {
                assertTrue(all.contains(c));
            }
        }
        assertTrue(DebugCommands.text(blocks.get(0)).startsWith("# "));
    }
}
