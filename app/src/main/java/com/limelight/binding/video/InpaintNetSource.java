package com.limelight.binding.video;

import android.content.Context;
import android.content.res.AssetFileDescriptor;

import com.limelight.LimeLog;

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
 * Every size is built, kept and run on a thread of its own (ShapedModelPool),
 * in the background while the fill stands in, so a crop that changes the
 * eye's shape never stalls the network's thread; the network's thread only
 * packs, hands over and uploads.
 */
public final class InpaintNetSource {

    private static final String KERNEL_CACHE_DIR = "inpaint-kernels";
    private static final int KERNEL_CACHE_FILES = 24;
    // The depth model runs on the CPU's other cores when it is there too
    private static final int CPU_THREADS = 2;

    private final Context context;
    private final int capacity;
    private final ShapedModelPool.Listener listener;
    private ShapedModelPool pool;
    private DepthSize size;
    private ByteBuffer input;
    private ByteBuffer output;
    private long lastRunNs;

    public InpaintNetSource(Context context, int capacity, ShapedModelPool.Listener listener) {
        this.context = context;
        this.capacity = capacity;
        this.listener = listener;
    }

    /** The padded size the last run was at, or null for none yet. */
    public DepthSize size() {
        return size;
    }

    public ByteBuffer input() {
        return input;
    }

    public ByteBuffer output() {
        return output;
    }

    public float lastRunMs() {
        return lastRunNs / 1e6f;
    }

    /** gpu, or cpu with a note where the GPU would not take this size. */
    public String runtimeLabel() {
        ShapedModelPool p = pool;
        String label = p != null && size != null ? p.runtimeLabel(size) : null;
        return label != null ? label : "not loaded";
    }

    /** Whether any size is built or building. */
    public boolean active() {
        return pool != null;
    }

    /** Where a padded size stands, ShapedModelPool's states. */
    public int state(DepthSize padded) {
        ShapedModelPool p = pool;
        return p != null ? p.state(padded) : ShapedModelPool.ABSENT;
    }

    /** The overlay's cache line, or null before the first size. */
    public String cacheLine() {
        ShapedModelPool p = pool;
        return p != null ? p.overlayLine() : null;
    }

    /**
     * A padded size wanted next, never waiting: READY when it runs now, else
     * it is built in the background (BUILDING or QUEUED) while the fill
     * stands in, or would not load at all (FAILED).
     */
    public int request(DepthSize padded) {
        if (pool == null && !startPool()) {
            return ShapedModelPool.FAILED;
        }
        pool.request(padded);
        return pool.state(padded);
    }

    /**
     * A padded size built (or found kept) and staged, waiting for it: the
     * self test's way in. False when it will not load in timeoutMs.
     */
    public boolean ensure(DepthSize padded, long timeoutMs) {
        if (request(padded) == ShapedModelPool.FAILED) {
            return false;
        }
        if (!pool.await(padded, timeoutMs)) {
            return false;
        }
        stage(padded);
        size = padded;
        return true;
    }

    /** What building a size took, ms, or -1. */
    public long buildMs(DepthSize padded) {
        ShapedModelPool p = pool;
        return p != null ? p.buildMs(padded) : -1;
    }

    /** The staging for a padded size, grown when a larger one comes. */
    public void stage(DepthSize padded) {
        int bytes = padded.pixels() * InpaintNet.CHANNELS * 4;
        if (input == null || input.capacity() < bytes) {
            input = ByteBuffer.allocateDirect(bytes).order(ByteOrder.nativeOrder());
            output = ByteBuffer.allocateDirect(bytes).order(ByteOrder.nativeOrder());
        }
    }

    private boolean startPool() {
        final MappedByteBuffer asset;
        try {
            asset = map(context, InpaintNet.ASSET);
        } catch (IOException e) {
            LimeLog.severe("Inpaint network asset unreadable: " + e.getMessage());
            return false;
        }
        final LiteRtShapedModel.Spec spec = new LiteRtShapedModel.Spec("Inpaint net",
                InpaintNet.ASSET, asset, new File(context.getCacheDir(), KERNEL_CACHE_DIR),
                KERNEL_CACHE_FILES, CPU_THREADS,
                new LiteRtShapedModel.Shaper() {
                    @Override
                    public int shape(ByteBuffer copy, DepthSize padded) {
                        return shapeCopy(copy, padded) ? 1 : -1;
                    }
                },
                new LiteRtShapedModel.Fits() {
                    @Override
                    public boolean fits(int[] in, int[] out, DepthSize padded) {
                        return in.length == 4 && in[1] == padded.height && in[2] == padded.width
                                && in[3] == InpaintNet.CHANNELS && out.length == 4
                                && out[1] == padded.height && out[2] == padded.width
                                && out[3] == InpaintNet.CHANNELS;
                    }
                }, InpaintNet.CHANNELS, InpaintNet.CHANNELS);
        pool = new ShapedModelPool("Inpaint net", capacity, new ShapedModelPool.Builder() {
            @Override
            public ShapedModelPool.Model build(DepthSize padded) {
                return LiteRtShapedModel.build(spec, padded);
            }
        }, listener);
        return true;
    }

    // The export's input shape and window grids rewritten from its written
    // size to a padded one, in a fresh copy
    static boolean shapeCopy(ByteBuffer copy, DepthSize padded) {
        int found = ModelShape.setInputSize(copy, InpaintNet.BASE_H, InpaintNet.BASE_W,
                padded.height, padded.width, InpaintNet.CHANNELS);
        int[][] from = InpaintNet.gridRuns(InpaintNet.BASE_W, InpaintNet.BASE_H);
        int[][] to = InpaintNet.gridRuns(padded.width, padded.height);
        int grids = 0;
        if (padded.width == InpaintNet.BASE_W && padded.height == InpaintNet.BASE_H) {
            return true;
        }
        for (int i = 0; i < from.length; i++) {
            grids += ModelShape.rewriteRuns(copy, from[i], to[i]);
        }
        if (found == 0 || grids == 0) {
            LimeLog.severe("Inpaint network: the export is not the one this was made for ("
                    + found + " inputs, " + grids + " grids at " + InpaintNet.BASE_W + "x"
                    + InpaintNet.BASE_H + ")");
            return false;
        }
        return true;
    }

    /**
     * Runs the network at a ready padded size on the front of input into the
     * front of output, on that size's own thread; a failed GPU run moves the
     * size to the CPU there. False when it is not ready or the run failed.
     */
    public boolean run(DepthSize padded) {
        ShapedModelPool p = pool;
        if (p == null) {
            return false;
        }
        int bytes = padded.pixels() * InpaintNet.CHANNELS * 4;
        ByteBuffer in = MidasDepthSource.front(input, bytes);
        ByteBuffer out = MidasDepthSource.front(output, bytes);
        if (!p.run(padded, in, out)) {
            return false;
        }
        size = padded;
        lastRunNs = p.lastRunNs();
        return true;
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

    /** Frees every size's interpreter and thread; the next request starts again. */
    public void release() {
        ShapedModelPool p = pool;
        pool = null;
        size = null;
        if (p != null) {
            p.close();
        }
    }
}
