package com.limelight.binding.video;

import android.content.Context;
import android.content.res.AssetFileDescriptor;
import android.os.SystemClock;

import com.limelight.LimeLog;

import org.tensorflow.lite.Interpreter;
import org.tensorflow.lite.gpu.GpuDelegate;
import org.tensorflow.lite.gpu.GpuDelegateFactory;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.MappedByteBuffer;
import java.nio.channels.FileChannel;

/**
 * iw3's light masked inpainting network on LiteRT, one export resized to any
 * input that is a multiple of 64 (tools/convert_light_inpaint.py): the input
 * shape and the window grids its reshapes name are rewritten in a copy of the
 * asset before the interpreter is made, so the GPU delegate compiles straight
 * for that size (see ModelShape and InpaintNet.gridRuns). A size the GPU
 * delegate will not build or run goes on the CPU, XNNPACK on its own
 * threads, and says so; nothing is refused.
 *
 * Made and used only on the network's thread, which holds its own context in
 * the renderer's share group, since the GPU delegate binds to the thread's.
 */
public final class InpaintNetSource {

    private static final String KERNEL_CACHE_DIR = "inpaint-kernels";
    private static final int KERNEL_CACHE_FILES = 12;
    // The depth model runs on the CPU's other cores when it is there too
    private static final int CPU_THREADS = 2;

    private final Context context;
    private MappedByteBuffer asset;
    private ByteBuffer sized;
    private int sizedW;
    private int sizedH;
    private DepthSize size;
    private Interpreter interpreter;
    private GpuDelegate gpuDelegate;
    private XnnpackDelegate cpuDelegate;
    private boolean gpu;
    private boolean gpuRefused;
    private ByteBuffer input;
    private ByteBuffer output;
    private long lastRunNs;
    private long loadMs;

    public InpaintNetSource(Context context) {
        this.context = context;
    }

    /** The padded size the interpreter runs at now, or null for none. */
    public DepthSize size() {
        return interpreter != null ? size : null;
    }

    public ByteBuffer input() {
        return input;
    }

    public ByteBuffer output() {
        return output;
    }

    public long loadMs() {
        return loadMs;
    }

    public float lastRunMs() {
        return lastRunNs / 1e6f;
    }

    public boolean isGpu() {
        return interpreter != null && gpu;
    }

    /** gpu, or cpu with a note where the GPU would not take this size. */
    public String runtimeLabel() {
        if (interpreter == null) {
            return "not loaded";
        }
        return gpu ? "gpu" : "cpu (" + CPU_THREADS + " threads)"
                + (gpuRefused ? ", gpu refused this size" : "");
    }

    /**
     * The interpreter at a padded size, built if it is not that size yet.
     * False, with nothing held, when the model will not load at all.
     */
    public boolean ensure(DepthSize padded) {
        if (interpreter != null && padded.equals(size)) {
            return true;
        }
        long start = SystemClock.elapsedRealtime();
        release();
        size = padded;
        try {
            if (asset == null) {
                asset = map(context, InpaintNet.ASSET);
            }
        } catch (IOException e) {
            LimeLog.severe("Inpaint network asset unreadable: " + e.getMessage());
            return false;
        }
        if (!sizeModel(padded)) {
            return false;
        }
        int bytes = padded.pixels() * InpaintNet.CHANNELS * 4;
        if (input == null || input.capacity() < bytes) {
            input = ByteBuffer.allocateDirect(bytes).order(ByteOrder.nativeOrder());
            output = ByteBuffer.allocateDirect(bytes).order(ByteOrder.nativeOrder());
        }
        gpuRefused = false;
        if (!buildGpu() && !buildCpu()) {
            return false;
        }
        if (!shapeFits()) {
            LimeLog.severe("Inpaint network is " + shape() + " after the resize to " + padded);
            release();
            return false;
        }
        loadMs = SystemClock.elapsedRealtime() - start;
        LimeLog.info("Inpaint network at " + padded + " on " + runtimeLabel() + " in " + loadMs
                + " ms");
        return true;
    }

    /**
     * Runs the network on the front of input into the front of output, both
     * at the size running now. A failed GPU run moves the size to the CPU
     * and runs again there; false when that fails too.
     */
    public boolean run() {
        if (interpreter == null) {
            return false;
        }
        if (runOnce()) {
            return true;
        }
        if (!gpu) {
            return false;
        }
        LimeLog.warning("Inpaint network failed a gpu run at " + size + ", moving it to the cpu");
        releaseInterpreter();
        gpuRefused = true;
        return buildCpu() && runOnce();
    }

    private boolean runOnce() {
        int bytes = size.pixels() * InpaintNet.CHANNELS * 4;
        ByteBuffer in = MidasDepthSource.front(input, bytes);
        ByteBuffer out = MidasDepthSource.front(output, bytes);
        long start = System.nanoTime();
        try {
            interpreter.run(in, out);
        } catch (Exception e) {
            LimeLog.severe("Inpaint network run failed: " + e.getMessage());
            return false;
        }
        lastRunNs = System.nanoTime() - start;
        return true;
    }

    private boolean sizeModel(DepthSize padded) {
        try {
            if (sized == null) {
                sized = ByteBuffer.allocateDirect(asset.capacity()).order(ByteOrder.nativeOrder());
                ByteBuffer src = asset.duplicate();
                src.clear();
                sized.put(src);
                sized.clear();
                sizedW = InpaintNet.BASE_W;
                sizedH = InpaintNet.BASE_H;
            }
        } catch (OutOfMemoryError e) {
            LimeLog.severe("Inpaint network: no memory for a sized copy");
            sized = null;
            return false;
        }
        int found = ModelShape.setInputSize(sized, sizedH, sizedW, padded.height, padded.width,
                InpaintNet.CHANNELS);
        int[][] from = InpaintNet.gridRuns(sizedW, sizedH);
        int[][] to = InpaintNet.gridRuns(padded.width, padded.height);
        int grids = 0;
        for (int i = 0; i < from.length; i++) {
            grids += ModelShape.rewriteRuns(sized, from[i], to[i]);
        }
        if (found == 0 || grids == 0) {
            LimeLog.severe("Inpaint network: the export is not the one this was made for ("
                    + found + " inputs, " + grids + " grids at " + sizedW + "x" + sizedH + ")");
            // The copy no longer says what it was written at
            sized = null;
            return false;
        }
        sizedW = padded.width;
        sizedH = padded.height;
        return true;
    }

    private boolean buildGpu() {
        try {
            GpuDelegateFactory.Options options = new GpuDelegateFactory.Options();
            options.setPrecisionLossAllowed(true);
            options.setInferencePreference(
                    GpuDelegateFactory.Options.INFERENCE_PREFERENCE_SUSTAINED_SPEED);
            String cacheDir = kernelCacheDir();
            if (cacheDir != null) {
                options.setSerializationParams(cacheDir, MidasDepthSource.kernelToken(
                        InpaintNet.ASSET + "-" + size, asset.capacity()));
            }
            gpuDelegate = new GpuDelegate(options);
            Interpreter.Options io = new Interpreter.Options();
            io.addDelegate(gpuDelegate);
            interpreter = new Interpreter(sized, io);
            gpu = true;
            return true;
        } catch (Throwable e) {
            LimeLog.warning("Inpaint network would not build on the gpu at " + size + ": "
                    + e.getMessage());
            releaseInterpreter();
            gpuRefused = true;
            return false;
        }
    }

    private boolean buildCpu() {
        gpu = false;
        try {
            Interpreter.Options io = new Interpreter.Options();
            io.setNumThreads(CPU_THREADS);
            cpuDelegate = XnnpackDelegate.create(CPU_THREADS);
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
            LimeLog.severe("Inpaint network would not build on the cpu either at " + size + ": "
                    + e.getMessage());
            releaseInterpreter();
            return false;
        }
    }

    private boolean shapeFits() {
        int[] in = interpreter.getInputTensor(0).shape();
        int[] out = interpreter.getOutputTensor(0).shape();
        return in.length == 4 && in[1] == size.height && in[2] == size.width
                && in[3] == InpaintNet.CHANNELS && out.length == 4 && out[1] == size.height
                && out[2] == size.width && out[3] == InpaintNet.CHANNELS;
    }

    private String shape() {
        return MidasDepthSource.shapeToString(interpreter.getInputTensor(0).shape()) + " -> "
                + MidasDepthSource.shapeToString(interpreter.getOutputTensor(0).shape());
    }

    private String kernelCacheDir() {
        File dir = new File(context.getCacheDir(), KERNEL_CACHE_DIR);
        if (!dir.isDirectory() && !dir.mkdirs()) {
            return null;
        }
        File[] files = dir.listFiles();
        if (files != null && files.length > KERNEL_CACHE_FILES) {
            java.util.Arrays.sort(files, (a, b) -> Long.compare(b.lastModified(), a.lastModified()));
            for (int i = KERNEL_CACHE_FILES; i < files.length; i++) {
                if (!files[i].delete()) {
                    LimeLog.warning("Inpaint kernel cache: could not remove " + files[i].getName());
                }
            }
        }
        return dir.getAbsolutePath();
    }

    private static MappedByteBuffer map(Context context, String name) throws IOException {
        AssetFileDescriptor fd = context.getAssets().openFd(name);
        try (FileInputStream stream = new FileInputStream(fd.getFileDescriptor())) {
            return stream.getChannel().map(FileChannel.MapMode.READ_ONLY, fd.getStartOffset(),
                    fd.getDeclaredLength());
        } finally {
            fd.close();
        }
    }

    private void releaseInterpreter() {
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

    /** Frees the interpreter and its delegate; the buffers stay for the next size. */
    public void release() {
        releaseInterpreter();
    }
}
