package com.limelight.capture;

import java.util.ArrayList;
import java.util.List;

/**
 * Round 9: the 2d settings' Debug page, the adb commands the owner runs from
 * the PC, each block with what it is for so the dialog and the clipboard say
 * the same. The CPU and GPU level pins are Meta's documented development
 * properties (developers.meta.com/horizon/documentation/native/android/
 * os-cpu-gpu-levels, "Pin CPU and GPU levels during development"); they
 * override the app's level range and the passthrough cap and reset when the
 * headset restarts. Quest 3 / 3S levels: CPU 0..6 (8 with the CPU boost
 * hint), GPU 0..6.
 */
public final class DebugCommands {

    /** A titled group of commands. */
    public static final class Block {
        public final String title;
        public final List<String> commands;

        Block(String title, List<String> commands) {
            this.title = title;
            this.commands = commands;
        }
    }

    public static final int CPU_LEVEL_MAX_Q3 = 6;
    public static final int GPU_LEVEL_MAX_Q3 = 6;

    private DebugCommands() {
    }

    public static List<String> pinLevels(int cpu, int gpu) {
        List<String> out = new ArrayList<>();
        out.add("adb shell setprop debug.oculus.cpuLevel " + cpu);
        out.add("adb shell setprop debug.oculus.gpuLevel " + gpu);
        return out;
    }

    public static List<String> clearLevels() {
        List<String> out = new ArrayList<>();
        out.add("adb shell setprop debug.oculus.cpuLevel \"\"");
        out.add("adb shell setprop debug.oculus.gpuLevel \"\"");
        return out;
    }

    public static List<String> readClocks() {
        List<String> out = new ArrayList<>();
        out.add("adb shell getprop debug.oculus.cpuLevel");
        out.add("adb shell getprop debug.oculus.gpuLevel");
        out.add("adb shell cat /sys/class/kgsl/kgsl-3d0/devfreq/cur_freq");
        return out;
    }

    /** Round 13: the runtime's own per second line (FPS, Stale, Tear). */
    public static List<String> framePacing() {
        List<String> out = new ArrayList<>();
        out.add("adb logcat -s VrApi");
        return out;
    }

    public static List<Block> blocks(String packageName) {
        List<Block> out = new ArrayList<>();
        out.add(new Block("Accessibility service (capture input), once",
                CaptureInputSetup.adbCommands(packageName)));
        out.add(new Block("CPU/GPU level pin, Quest 3 max " + CPU_LEVEL_MAX_Q3 + "/"
                + GPU_LEVEL_MAX_Q3 + " (resets at reboot)",
                pinLevels(CPU_LEVEL_MAX_Q3, GPU_LEVEL_MAX_Q3)));
        out.add(new Block("Back to the app's own levels", clearLevels()));
        out.add(new Block("Check what is set and the GPU clock (Hz)", readClocks()));
        out.add(new Block("Frame pacing once a second (Stale = refreshes shown with an old "
                + "frame, the diorama's pulse)", framePacing()));
        return out;
    }

    /** One block as text, its title as a shell comment. */
    public static String text(Block b) {
        StringBuilder sb = new StringBuilder("# ").append(b.title).append('\n');
        for (String c : b.commands) {
            sb.append(c).append('\n');
        }
        return sb.toString();
    }

    /** Every block, for Copy all. */
    public static String all(String packageName) {
        StringBuilder sb = new StringBuilder();
        for (Block b : blocks(packageName)) {
            sb.append(text(b)).append('\n');
        }
        return sb.toString().trim() + '\n';
    }
}
