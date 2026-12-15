package com.limelight.binding.video;

import java.io.BufferedReader;
import java.io.FileReader;
import java.io.IOException;
import java.util.Locale;

/**
 * Round 9: the clocks the app is actually given, read where Android lets an
 * app read them: the fastest CPU core's current frequency and the GPU's
 * (kgsl, the file Meta's own docs point at). Either can be closed to apps by
 * SELinux; then the stats say so once rather than guess. Meta's level tables
 * for the Quest 3 map them back to levels (CPU 0..6 and 8, GPU 0..6).
 */
final class ClockReader {

    static final String GPU_FREQ = "/sys/class/kgsl/kgsl-3d0/devfreq/cur_freq";
    static final String CPU_FREQ = "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq";

    // Quest 3 / 3S, from developers.meta.com/horizon/documentation/native/android/os-cpu-gpu-levels
    static final int[] Q3_CPU_LEVEL = { 0, 1, 2, 3, 4, 5, 6, 8 };
    static final float[] Q3_CPU_GHZ = { 0.69f, 1.09f, 1.38f, 1.65f, 1.92f, 2.05f, 2.21f, 2.36f };
    static final int[] Q3_GPU_MHZ = { 285, 350, 456, 492, 545, 599, 640 };

    private ClockReader() {
    }

    static long readLong(String path) {
        try (BufferedReader r = new BufferedReader(new FileReader(path))) {
            String line = r.readLine();
            return line == null ? -1 : Long.parseLong(line.trim());
        }
        catch (IOException | NumberFormatException | SecurityException e) {
            return -1;
        }
    }

    /** The nearest Quest 3 CPU level to a clock in GHz. */
    static int cpuLevel(float ghz) {
        int best = 0;
        for (int i = 1; i < Q3_CPU_GHZ.length; i++) {
            if (Math.abs(Q3_CPU_GHZ[i] - ghz) < Math.abs(Q3_CPU_GHZ[best] - ghz)) {
                best = i;
            }
        }
        return Q3_CPU_LEVEL[best];
    }

    /** The nearest Quest 3 GPU level to a clock in MHz. */
    static int gpuLevel(float mhz) {
        int best = 0;
        for (int i = 1; i < Q3_GPU_MHZ.length; i++) {
            if (Math.abs(Q3_GPU_MHZ[i] - mhz) < Math.abs(Q3_GPU_MHZ[best] - mhz)) {
                best = i;
            }
        }
        return best;
    }

    /** The stats line, or why there is none. */
    static String line(boolean quest3) {
        long gpuHz = readLong(GPU_FREQ);
        long cpuKhz = -1;
        for (int c = 0; c < 8; c++) {
            cpuKhz = Math.max(cpuKhz, readLong(String.format(Locale.ROOT, CPU_FREQ, c)));
        }
        StringBuilder sb = new StringBuilder("Clocks: ");
        if (cpuKhz > 0) {
            float ghz = cpuKhz / 1e6f;
            sb.append(String.format(Locale.US, "CPU %.2f GHz", ghz));
            if (quest3) {
                sb.append(" (~level ").append(cpuLevel(ghz)).append(')');
            }
        }
        else {
            sb.append("CPU not readable");
        }
        sb.append(", ");
        if (gpuHz > 0) {
            float mhz = gpuHz / 1e6f;
            sb.append(String.format(Locale.US, "GPU %.0f MHz", mhz));
            if (quest3) {
                sb.append(" (~level ").append(gpuLevel(mhz)).append(')');
            }
        }
        else {
            sb.append("GPU not readable");
        }
        return sb.toString();
    }
}
