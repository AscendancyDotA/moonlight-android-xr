package com.limelight.binding.video;

import com.limelight.LimeLog;

import org.tensorflow.lite.Interpreter;
import org.tensorflow.lite.gpu.GpuDelegate;
import org.tensorflow.lite.gpu.GpuDelegateFactory;

import java.io.File;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;

/**
 * One size of a resizable LiteRT export, for ShapedModelPool: its own copy
 * of the asset with the size written in (the interpreter reads its graph for
 * as long as it lives), on the GPU delegate with its kernels serialized to
 * disk per size, so even a size's first build after an app start reads them
 * back instead of compiling, else on XNNPACK where the delegate will not take
 * the size. A GPU run that fails moves the size to the CPU on the spot.
 *
 * Built, run and closed only on the pool's thread for its size.
 */
final class LiteRtShapedModel implements ShapedModelPool.Model {

    /** Writes a size into a fresh copy of the asset: 1 done, 0 not found (resize after), -1 failed. */
    interface Shaper {
        int shape(ByteBuffer copy, DepthSize size);
    }

    /** Whether the built interpreter's tensors are what a size needs. */
    interface Fits {
        boolean fits(int[] input, int[] output, DepthSize size);
    }

    /** What to build: the export, its kernel folder and how to size and check it. */
    static final class Spec {
        final String what;
        final String asset;
        final ByteBuffer graph;
        final File kernelDir;
        final int kernelFiles;
        final int cpuThreads;
        final Shaper shaper;
        final Fits fits;
        final int channelsIn;
        final int channelsOut;

        Spec(String what, String asset, ByteBuffer graph, File kernelDir, int kernelFiles,
             int cpuThreads, Shaper shaper, Fits fits, int channelsIn, int channelsOut) {
            this.what = what;
            this.asset = asset;
            this.graph = graph;
            this.kernelDir = kernelDir;
            this.kernelFiles = kernelFiles;
            this.cpuThreads = cpuThreads;
            this.shaper = shaper;
            this.fits = fits;
            this.channelsIn = channelsIn;
            this.channelsOut = channelsOut;
        }
    }

    /**
     * Round 11: the GPU delegate in full fp32 rather than fp16 (the 2d
     * setting checkbox_vr_depth_fp32), for an A/B of the fp16 hypothesis on
     * the headset: on the desktop fp16 storage moved the map by 0.02..0.17 %
     * of its range, deterministically. Read at each build.
     */
    static volatile boolean gpuFp32 = false;

    private final Spec spec;
    private final DepthSize size;
    private ByteBuffer sized;
    private Interpreter interpreter;
    private GpuDelegate gpuDelegate;
    private XnnpackDelegate cpuDelegate;
    private boolean gpu;
    private boolean gpuRefused;
    // Round 12: which output is the map and which the picture summary (-1
    // for a model without one), found by shape after each build
    private int mapOutput;
    private int summaryOutput = -1;
    private ByteBuffer summaryBuffer;
    private final Map<Integer, Object> outputs = new HashMap<>();
    // What the GPU build did with the kernel cache, for the log and overlay
    private String kernels = "";

    private LiteRtShapedModel(Spec spec, DepthSize size) {
        this.spec = spec;
        this.size = size;
    }

    /** The size built and warmed up, or null with the reason logged. Own thread. */
    static LiteRtShapedModel build(Spec spec, DepthSize size) {
        LiteRtShapedModel m = new LiteRtShapedModel(spec, size);
        if (!m.load()) {
            m.close();
            return null;
        }
        return m;
    }

    private boolean load() {
        try {
            sized = ByteBuffer.allocateDirect(spec.graph.capacity()).order(ByteOrder.nativeOrder());
            ByteBuffer src = spec.graph.duplicate();
            src.clear();
            sized.put(src);
            sized.clear();
        } catch (OutOfMemoryError e) {
            LimeLog.severe(spec.what + " " + size + ": no memory for a sized copy");
            return false;
        }
        int shaped = spec.shaper.shape(sized, size);
        if (shaped < 0) {
            return false;
        }
        if (!buildGpu() && !buildCpu()) {
            return false;
        }
        if (shaped == 0 && !resizeAfter()) {
            return false;
        }
        if (!fits()) {
            LimeLog.severe(spec.what + " " + size + ": tensors "
                    + MidasDepthSource.shapeToString(interpreter.getInputTensor(0).shape()) + " -> "
                    + MidasDepthSource.shapeToString(interpreter.getOutputTensor(0).shape()));
            return false;
        }
        // One warmup run on its own scratch, so the first real run is a
        // normal one; the delegate finishes some of its set up there
        ByteBuffer in, out;
        try {
            in = ByteBuffer.allocateDirect(size.pixels() * spec.channelsIn * 4)
                    .order(ByteOrder.nativeOrder());
            out = ByteBuffer.allocateDirect(size.pixels() * spec.channelsOut * 4)
                    .order(ByteOrder.nativeOrder());
        } catch (OutOfMemoryError e) {
            LimeLog.severe(spec.what + " " + size + ": no memory for the warmup");
            return false;
        }
        return run(in, out);
    }

    private boolean resizeAfter() {
        try {
            int[] shape = interpreter.getInputTensor(0).shape();
            interpreter.resizeInput(0, new int[] { 1, size.height, size.width, shape[3] });
            interpreter.allocateTensors();
            return true;
        } catch (RuntimeException e) {
            LimeLog.severe(spec.what + " would not resize to " + size + ": " + e.getMessage());
            return false;
        }
    }

    private boolean fits() {
        findOutputs();
        return spec.fits.fits(interpreter.getInputTensor(0).shape(),
                interpreter.getOutputTensor(mapOutput).shape(), size);
    }

    // The map is the output with one value per pixel; a second output of
    // XrShared.RANGE_EMBED values is the picture summary (round 12's export)
    private void findOutputs() {
        mapOutput = 0;
        summaryOutput = -1;
        int count = interpreter.getOutputTensorCount();
        for (int i = 0; i < count; i++) {
            int n = interpreter.getOutputTensor(i).numElements();
            if (n == XrShared.RANGE_EMBED && count > 1) {
                summaryOutput = i;
            }
            else {
                mapOutput = i;
            }
        }
        if (summaryOutput >= 0 && summaryBuffer == null) {
            summaryBuffer = ByteBuffer.allocateDirect(XrShared.RANGE_EMBED * 4)
                    .order(ByteOrder.nativeOrder());
            LimeLog.info(spec.what + " " + size + ": picture summary is output " + summaryOutput
                    + ", the map output " + mapOutput);
        }
    }

    private boolean buildGpu() {
        Set<String> before = kernelFiles();
        try {
            GpuDelegateFactory.Options options = new GpuDelegateFactory.Options();
            // fp16 math, which is what the exports carry, unless fp32 is asked
            // for (round 11)
            boolean fp32 = gpuFp32;
            options.setPrecisionLossAllowed(!fp32);
            options.setInferencePreference(
                    GpuDelegateFactory.Options.INFERENCE_PREFERENCE_SUSTAINED_SPEED);
            if (before != null) {
                options.setSerializationParams(spec.kernelDir.getAbsolutePath(),
                        kernelToken(spec.asset + (fp32 ? "-fp32" : ""), size,
                                spec.graph.capacity()));
            }
            gpuDelegate = new GpuDelegate(options);
            Interpreter.Options io = new Interpreter.Options();
            io.addDelegate(gpuDelegate);
            interpreter = new Interpreter(sized, io);
            gpu = true;
        } catch (Throwable e) {
            LimeLog.warning(spec.what + " would not build on the gpu at " + size + ": "
                    + e.getMessage());
            release();
            gpuRefused = true;
            return false;
        }
        Set<String> after = kernelFiles();
        if (before == null || after == null) {
            kernels = "no kernel cache";
        }
        else {
            after.removeAll(before);
            kernels = after.isEmpty() ? "kernels from disk" : "kernels compiled and saved";
        }
        return true;
    }

    private boolean buildCpu() {
        gpu = false;
        kernels = "";
        try {
            Interpreter.Options io = new Interpreter.Options();
            io.setNumThreads(spec.cpuThreads);
            cpuDelegate = XnnpackDelegate.create(spec.cpuThreads);
            if (cpuDelegate != null) {
                io.setUseXNNPACK(false);
                io.addDelegate(cpuDelegate);
            }
            else {
                io.setUseXNNPACK(true);
            }
            interpreter = new Interpreter(sized, io);
            return true;
        } catch (Throwable e) {
            LimeLog.severe(spec.what + " would not build on the cpu either at " + size + ": "
                    + e.getMessage());
            release();
            return false;
        }
    }

    @Override
    public boolean run(ByteBuffer in, ByteBuffer out) {
        if (interpreter == null) {
            return false;
        }
        if (runOnce(in, out)) {
            return true;
        }
        if (!gpu) {
            return false;
        }
        // A size the GPU built but will not run goes on the CPU instead of
        // being refused, and the overlay says so
        LimeLog.warning(spec.what + " failed a gpu run at " + size + ", moving it to the cpu");
        release();
        gpuRefused = true;
        if (!buildCpu()) {
            return false;
        }
        if (!fits() && !resizeAfter()) {
            return false;
        }
        return runOnce(in, out);
    }

    private boolean runOnce(ByteBuffer in, ByteBuffer out) {
        try {
            in.rewind();
            out.rewind();
            if (summaryOutput < 0) {
                interpreter.run(in, out);
                return true;
            }
            summaryBuffer.rewind();
            outputs.clear();
            outputs.put(mapOutput, out);
            outputs.put(summaryOutput, summaryBuffer);
            interpreter.runForMultipleInputsOutputs(new Object[] { in }, outputs);
            return true;
        } catch (RuntimeException e) {
            LimeLog.severe(spec.what + " run failed at " + size + ": " + e.getMessage());
            return false;
        }
    }

    @Override
    public boolean summary(float[] dst) {
        if (summaryOutput < 0 || summaryBuffer == null || dst.length < XrShared.RANGE_EMBED) {
            return false;
        }
        summaryBuffer.rewind();
        summaryBuffer.asFloatBuffer().get(dst, 0, XrShared.RANGE_EMBED);
        return true;
    }

    @Override
    public String runtimeLabel() {
        if (gpu) {
            String g = gpuFp32 ? "gpu fp32" : "gpu";
            return kernels.isEmpty() ? g : g + ", " + kernels;
        }
        return "cpu (" + MidasDepthSource.threadCount(spec.cpuThreads) + ")"
                + (gpuRefused ? ", gpu refused this size" : "");
    }

    private void release() {
        if (interpreter != null) {
            interpreter.close();
            interpreter = null;
        }
        if (gpuDelegate != null) {
            gpuDelegate.close();
            gpuDelegate = null;
        }
        if (cpuDelegate != null) {
            cpuDelegate.close();
            cpuDelegate = null;
        }
    }

    @Override
    public void close() {
        release();
        sized = null;
    }

    /** The kernel cache's token for a size: asset, size and asset bytes, so nothing stale is read. */
    static String kernelToken(String asset, DepthSize size, int bytes) {
        return MidasDepthSource.kernelToken(asset + "-" + size, bytes);
    }

    // The folder's file names, pruned to its newest kernelFiles first; null
    // when there is no folder, which only costs the compile
    private Set<String> kernelFiles() {
        File dir = spec.kernelDir;
        if (dir == null || (!dir.isDirectory() && !dir.mkdirs())) {
            return null;
        }
        File[] files = dir.listFiles();
        if (files == null) {
            return null;
        }
        if (files.length > spec.kernelFiles) {
            Arrays.sort(files, (a, b) -> Long.compare(b.lastModified(), a.lastModified()));
            for (int i = spec.kernelFiles; i < files.length; i++) {
                if (!files[i].delete()) {
                    LimeLog.warning(spec.what + " kernel cache: could not remove "
                            + files[i].getName());
                }
            }
            files = dir.listFiles();
            if (files == null) {
                return null;
            }
        }
        Set<String> names = new HashSet<>();
        for (File f : files) {
            names.add(f.getName() + ":" + f.length());
        }
        return names;
    }
}
