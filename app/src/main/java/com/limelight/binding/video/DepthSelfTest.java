package com.limelight.binding.video;

import android.content.Context;

import com.limelight.BuildConfig;
import com.limelight.FileLog;
import com.limelight.preferences.PreferenceConfiguration;

import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.FloatBuffer;
import java.util.Locale;

/**
 * Times the depth models on a headset without a stream. Debug builds only,
 * and only when debug.moonlight.depth_selftest is 1 as the app starts: each
 * model this headset offers is loaded on its own route and run on a fixed
 * synthetic image, and one line per model goes to logcat and the file log.
 */
public final class DepthSelfTest {
    private static final String PROP = "debug.moonlight.depth_selftest";
    private static final int WARMUP_RUNS = 5;
    private static final int TIMED_RUNS = 30;

    private DepthSelfTest() {
    }

    public static void startIfAsked(Context context) {
        if (!BuildConfig.DEBUG) {
            return;
        }
        final Context app = context.getApplicationContext();
        // Off the main thread from the start, since even reading the property
        // means running getprop
        Thread thread = new Thread() {
            @Override
            public void run() {
                if (!"1".equals(readProp(PROP))) {
                    return;
                }
                boolean gen1 = PreferenceConfiguration.isXr2Gen1Headset();
                for (MidasDepthSource.Spec spec : MidasDepthSource.offeredSpecs(gen1)) {
                    runOne(app, spec, spec.route(gen1));
                }
                if (!gen1) {
                    runResizes(app);
                    runInpaintNet(app);
                }
            }
        };
        thread.setName("Depth self test");
        thread.start();
    }

    private static void runOne(Context context, MidasDepthSource.Spec spec,
                               MidasDepthSource.Route route) {
        DepthSize size = route.size;
        ByteBuffer input = ByteBuffer.allocateDirect(size.pixels() * 3 * 4)
                .order(ByteOrder.nativeOrder());
        ByteBuffer output = ByteBuffer.allocateDirect(size.pixels() * 4)
                .order(ByteOrder.nativeOrder());
        fillScene(input.asFloatBuffer(), size);

        MidasDepthSource source = new MidasDepthSource(route);
        try {
            if (!source.initialize(context, new ByteBuffer[] { input },
                    new ByteBuffer[] { output })) {
                FileLog.event("depth selftest: "+spec.key+" "+size+" failed to load");
                return;
            }
            for (int i = 0; i < WARMUP_RUNS; i++) {
                source.estimate(0);
            }
            float min = Float.MAX_VALUE, max = 0.0f, total = 0.0f;
            for (int i = 0; i < TIMED_RUNS; i++) {
                if (!source.estimate(0)) {
                    FileLog.event("depth selftest: "+spec.key+" "+size+" inference failed");
                    return;
                }
                float ms = source.getLastInferenceMs();
                min = Math.min(min, ms);
                max = Math.max(max, ms);
                total += ms;
            }
            // The map's spread, so a model that loads but puts out nothing
            // useful shows up here too. A run leaves the buffer's position
            // at its end, and a duplicate does not keep the byte order.
            ByteBuffer map = output.duplicate().order(ByteOrder.nativeOrder());
            map.rewind();
            FloatBuffer depth = map.asFloatBuffer();
            float lo = Float.MAX_VALUE, hi = -Float.MAX_VALUE;
            for (int i = 0; i < depth.capacity(); i++) {
                lo = Math.min(lo, depth.get(i));
                hi = Math.max(hi, depth.get(i));
            }
            FileLog.event(String.format(Locale.US, "depth selftest: %s %s %s, load %d ms, "
                            +"inference avg %.1f ms min %.1f max %.1f, output %.3g to %.3g",
                    spec.key, size, source.runtimeLabel(), source.getLoadMs(),
                    total / TIMED_RUNS, min, max, lo, hi));
        } finally {
            source.release();
        }
    }

    // The resizable ZipDepth moved through input sizes on one source, the way
    // a session moves it: what each move takes, kernel compile or cache read
    // and one warmup run included, and what a map then takes
    // iw3's inpainting network at padded sizes of both shapes and a tiny one,
    // each built on the GPU (or the CPU, said) and run on a synthetic eye with
    // a band of holes
    static final DepthSize[] NET_SIZES = {
        new DepthSize(448, 256), new DepthSize(384, 256), new DepthSize(704, 384),
        new DepthSize(512, 384), new DepthSize(896, 512), new DepthSize(64, 64),
    };

    private static void runInpaintNet(Context context) {
        InpaintNetSource source = new InpaintNetSource(context,
                ShapedModelPool.CAPACITY_DEFAULT, null);
        try {
            for (int k = 0; k <= NET_SIZES.length; k++) {
                // The first size again at the end: kept, so a cache hit
                DepthSize size = NET_SIZES[k % NET_SIZES.length];
                long asked = android.os.SystemClock.elapsedRealtime();
                if (!source.ensure(size, 120_000)) {
                    FileLog.event("inpaint net selftest: would not load at " + size);
                    continue;
                }
                long readyMs = android.os.SystemClock.elapsedRealtime() - asked;
                FloatBuffer in = source.input().duplicate().order(ByteOrder.nativeOrder())
                        .asFloatBuffer();
                for (int y = 0; y < size.height; y++) {
                    for (int x = 0; x < size.width; x++) {
                        int i = (y * size.width + x) * 4;
                        in.put(i, (x % 32) / 32.0f);
                        in.put(i + 1, (y % 16) / 16.0f);
                        in.put(i + 2, 0.5f);
                        in.put(i + 3, Math.abs(x - size.width / 2) < 6 ? 1.0f : 0.0f);
                    }
                }
                float total = 0.0f;
                int runs = 0;
                for (int r = 0; r < 6; r++) {
                    if (!source.run(size)) {
                        break;
                    }
                    if (r > 0) {
                        total += source.lastRunMs();
                        runs++;
                    }
                }
                FloatBuffer out = source.output().duplicate().order(ByteOrder.nativeOrder())
                        .asFloatBuffer();
                int mid = ((size.height / 2) * size.width + size.width / 2) * 4;
                FileLog.event(String.format(Locale.US,
                        "inpaint net selftest: %s on %s, ready in %d ms (built in %d ms), run avg"
                                + " %.1f ms over %d, hole centre %.3f %.3f %.3f mask %.2f", size,
                        source.runtimeLabel(), readyMs, source.buildMs(size), runs > 0 ? total / runs : -1.0f,
                        runs, out.get(mid), out.get(mid + 1), out.get(mid + 2), out.get(mid + 3)));
            }
        } finally {
            source.release();
        }
    }

    static final DepthSize[] RESIZES = {
        new DepthSize(512, 288), new DepthSize(672, 384), new DepthSize(512, 384),
        new DepthSize(384, 384), new DepthSize(896, 384), new DepthSize(800, 448),
        new DepthSize(896, 512), new DepthSize(672, 384),
    };

    private static void runResizes(Context context) {
        DepthSize largest = RESIZES[0];
        for (DepthSize s : RESIZES) {
            if (s.pixels() > largest.pixels()) {
                largest = s;
            }
        }
        ByteBuffer input = ByteBuffer.allocateDirect(largest.pixels() * 3 * 4)
                .order(ByteOrder.nativeOrder());
        ByteBuffer output = ByteBuffer.allocateDirect(largest.pixels() * 4)
                .order(ByteOrder.nativeOrder());
        MidasDepthSource source = new MidasDepthSource(MidasDepthSource.detailRoute(RESIZES[0]));
        try {
            fillScene(input.asFloatBuffer(), RESIZES[0]);
            if (!source.initialize(context, new ByteBuffer[] { input },
                    new ByteBuffer[] { output })) {
                FileLog.event("depth selftest: resizable failed to load at " + RESIZES[0]);
                return;
            }
            FileLog.event(String.format(Locale.US, "depth selftest: resizable at %s %s, load %d ms",
                    RESIZES[0], source.runtimeLabel(), source.getLoadMs()));
            for (int i = 1; i < RESIZES.length; i++) {
                DepthSize size = RESIZES[i];
                fillScene(input.asFloatBuffer(), size);
                if (!source.switchTo(MidasDepthSource.detailRoute(size), 0)) {
                    FileLog.event("depth selftest: resizable would not move to " + size);
                    continue;
                }
                float total = 0.0f;
                for (int r = 0; r < TIMED_RUNS / 3; r++) {
                    if (!source.estimate(0)) {
                        FileLog.event("depth selftest: resizable inference failed at " + size);
                        break;
                    }
                    total += source.getLastInferenceMs();
                }
                FileLog.event(String.format(Locale.US,
                        "depth selftest: resizable moved to %s in %d ms on %s, inference avg %.1f ms",
                        size, source.getSwitchMs(), source.runtimeLabel(),
                        total / (TIMED_RUNS / 3)));
            }
        } finally {
            source.release();
        }
    }

    // Sky over ground with a near object in the middle, the same every run
    private static void fillScene(FloatBuffer rgb, DepthSize size) {
        for (int y = 0; y < size.height; y++) {
            float fy = y / (float)(size.height - 1);
            for (int x = 0; x < size.width; x++) {
                float fx = x / (float)(size.width - 1);
                float dx = (fx - 0.5f) * size.width / size.height;
                float dy = fy - 0.6f;
                boolean object = dx * dx + dy * dy < 0.04f;
                rgb.put(object ? 0.8f : 0.3f + 0.4f * fy);
                rgb.put(object ? 0.2f : 0.5f + 0.2f * fx);
                rgb.put(object ? 0.1f : 0.9f - 0.6f * fy);
            }
        }
    }

    private static String readProp(String name) {
        Process process = null;
        try {
            process = new ProcessBuilder("/system/bin/getprop", name).start();
            BufferedReader reader = new BufferedReader(
                    new InputStreamReader(process.getInputStream()));
            String line = reader.readLine();
            return line != null ? line.trim() : "";
        } catch (Exception e) {
            return "";
        } finally {
            if (process != null) {
                process.destroy();
            }
        }
    }
}
