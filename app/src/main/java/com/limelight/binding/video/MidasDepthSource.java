package com.limelight.binding.video;

import android.content.Context;
import android.content.res.AssetFileDescriptor;
import android.os.SystemClock;

import com.limelight.LimeLog;
import com.limelight.preferences.PreferenceConfiguration;

import org.tensorflow.lite.Interpreter;
import org.tensorflow.lite.gpu.CompatibilityList;
import org.tensorflow.lite.gpu.GpuDelegate;
import org.tensorflow.lite.gpu.GpuDelegateFactory;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.MappedByteBuffer;
import java.nio.channels.FileChannel;
import java.util.ArrayList;
import java.util.List;

/**
 * A relative depth model on LiteRT: ZipDepth, or MiDaS v2.1 small on an XR2
 * Gen 2 headset. Which asset, at which size and on which runtime depends on
 * the headset, see Spec and Route. All the assets are our own conversions
 * (tools/convert_zipdepth.py, tools/quantize_depth.py, tools/convert_midas.py).
 * Both models normalize their input inside the graph, so the input is plain
 * RGB in 0..1, and both give relative inverse depth, larger is nearer.
 *
 * Must be created and used on the thread holding the GL context, since the
 * GPU delegate binds to it.
 */
public class MidasDepthSource implements DepthSource {

    /** How one headset generation runs a model. */
    public static final class Route {
        public final String asset;
        // The size the model runs at, which the session's map takes: the size
        // the asset was exported at, or for a resizable one whatever it is
        // asked to run at
        public final DepthSize size;
        public final boolean gpu;
        // What a CPU interpreter gets on this route
        public final int threads;
        // Whether the asset keeps no size in its operators and runs at any
        // input of multiples of 32, see ModelShape
        public final boolean resizable;

        Route(String asset, DepthSize size, boolean gpu, int threads) {
            this(asset, size, gpu, threads, false);
        }

        Route(String asset, DepthSize size, boolean gpu, int threads, boolean resizable) {
            this.asset = asset;
            this.size = size;
            this.gpu = gpu;
            this.threads = threads;
            this.resizable = resizable;
        }

        /** The same model at another size; only a resizable one can be. */
        public Route at(DepthSize other) {
            return resizable ? new Route(asset, other, gpu, threads, true) : this;
        }

        /** The asset and the runtime, as the log words them. */
        public String label() {
            return asset+" on "+(gpu ? "gpu" : "cpu ("+threadCount(threads)+")");
        }
    }

    /**
     * One model: the list_vr_depth_source value that picks it, the 3D pair it
     * starts on, and the route each headset generation takes. How far the eyes
     * can be pulled apart before it strains depends on the map the model
     * makes, so the separation and convergence nobody has chosen belong to the
     * model. The two generations do not run the same export, so the size
     * belongs to the route.
     */
    public static final class Spec {
        public final String key;
        public final String name;
        // In the preferences' units: tenths of a percent of frame width, and
        // percent
        public final int defaultSeparation;
        public final int defaultConvergence;
        private final Route gen2Route;
        private final Route gen1Route;

        Spec(String key, String name, int defaultSeparation, int defaultConvergence,
             Route gen2Route, Route gen1Route) {
            this.key = key;
            this.name = name;
            this.defaultSeparation = defaultSeparation;
            this.defaultConvergence = defaultConvergence;
            this.gen2Route = gen2Route;
            this.gen1Route = gen1Route;
        }

        public Route route(boolean gen1) {
            return gen1 ? gen1Route : gen2Route;
        }
    }

    // What a CPU route runs on. LiteRT's default XNNPACK path stays on one
    // thread whatever it is asked for, so the route brings its own XNNPACK
    // delegate, which honours the count. An app on a Quest 2 only gets three
    // big cores, which a stream's own threads need too: two threads took a
    // map from 54.6 to 31.2 ms there, and a third only to 27.2 ms for more
    // than twice the wake delay on everything else.
    private static final int CPU_THREADS = 2;
    // What the default path is asked for when that delegate cannot be had,
    // which is what it runs anyway
    private static final int DEFAULT_PATH_THREADS = 1;
    // What a GPU delegate that will not load falls back to
    private static final int FALLBACK_CPU_THREADS = 2;

    // A step past MiDaS's pair. Its map holds up further apart: in a blind
    // comparison on this model 6 read clearly deeper than 5 for a little more
    // strain, and 7 and 8 strained more again for no more depth.
    public static final int ZIPDEPTH_SEPARATION = 6;

    // One export resized to the picture's shape at any short side, see
    // DepthInput; the session starts it at 16:9 on Auto's first step and the
    // first capture moves it to the picture it really has
    public static final String RESIZABLE_ASSET = "zipdepth_resizable_fp16.tflite";
    // The size convert_zipdepth_resizable.py writes the export at, which
    // ModelShape rewrites
    static final int RESIZABLE_BASE_H = 384;
    static final int RESIZABLE_BASE_W = 384;

    // A Gen 1 GPU will not take the resizable graph, so those headsets run an
    // int8 dynamic range copy on the CPU instead
    private static final Route GEN1_ROUTE =
            new Route("zipdepth_256_int8dr.tflite", DepthSize.square(256), false, CPU_THREADS);

    public static final Spec ZIPDEPTH = resizable(PreferenceConfiguration.VR_DEPTH_SOURCE_ZIPDEPTH,
            "ZipDepth", RESIZABLE_ASSET);

    // Round 12 test 2: ZipDepth fine-tuned toward Depth Anything V2 Large on
    // anime episodes (tools/round12/finetune_zip.py), the same graph and size
    // handling with other weights. The two differ in what they were taught on
    // burned in subtitles: left out of the loss, or flat in front of the
    // scene. A Gen 1 headset is not offered them and runs ZipDepth.
    public static final String ANIME_ASSET = "zipdepth_anime_fp16.tflite";
    public static final String ANIME_FRONT_ASSET = "zipdepth_anime_front_fp16.tflite";
    public static final Spec ANIME = resizable(PreferenceConfiguration.VR_DEPTH_SOURCE_ANIME,
            "ZipDepth Anime", ANIME_ASSET);
    public static final Spec ANIME_FRONT = resizable(PreferenceConfiguration.VR_DEPTH_SOURCE_ANIME_FRONT,
            "ZipDepth Anime (subtitles in front)", ANIME_FRONT_ASSET);

    private static Spec resizable(String key, String name, String asset) {
        return new Spec(key, name, ZIPDEPTH_SEPARATION, PreferenceConfiguration.DEFAULT_VR_CONVERGENCE,
                new Route(asset, DepthInput.forPicture(DepthDetail.side(DepthDetail.AUTO_START),
                        DepthInput.WIDE), true, CPU_THREADS, true),
                GEN1_ROUTE);
    }

    // The same on both generations, though a Gen 1 headset is never offered it.
    // The pair every session started on before there was a second model.
    public static final Spec MIDAS = new Spec(PreferenceConfiguration.VR_DEPTH_SOURCE_MIDAS,
            "MiDaS", PreferenceConfiguration.DEFAULT_VR_SEPARATION,
            PreferenceConfiguration.DEFAULT_VR_CONVERGENCE,
            new Route("midas_v21_small_256_fp16.tflite", DepthSize.square(256), true, CPU_THREADS),
            new Route("midas_v21_small_256_fp16.tflite", DepthSize.square(256), true, CPU_THREADS));

    // Every model, in the order the settings list them
    private static final Spec[] SPECS = { ZIPDEPTH, ANIME, ANIME_FRONT, MIDAS };

    // Where the GPU delegate keeps its compiled kernels, under the app's
    // cache. Compiling them takes seconds at the first stream start; read back
    // from here it is a fraction of that, and a cache the system clears only
    // costs the compile once more.
    private static final String KERNEL_CACHE_DIR = "depth-kernels";
    // A resizable route caches kernels per size, so the folder would grow
    // with every short side ever tried; the oldest go past this many
    static final int KERNEL_CACHE_FILES = 48;
    // How long a session's first size may take to build before the session
    // gives up on the model; later sizes build in the background
    private static final long FIRST_BUILD_MS = 120_000;

    private static final int WARMUP_RUNS = 3;
    private static final int BENCHMARK_RUNS = 10;
    // CPU is slow enough that a long reference run is a waste of startup time
    private static final int CPU_BENCHMARK_RUNS = 3;

    // Times a CPU interpreter alongside the GPU one at startup. The point is
    // to prove the delegate is really running on the GPU rather than having
    // silently fallen back, which a bare timing number cannot show. Costs
    // about a second at stream start, so it stays off now that the comparison
    // has been made (183 to 265 ms CPU against 13.5 ms GPU).
    private static final boolean BENCHMARK_CPU = false;

    // The route running now. ZipDepth on a Gen 2 headset moves between the
    // exports of its detail steps mid session, see switchTo.
    private Route route;
    private Context context;
    // The interpreter reads the model for as long as it lives
    private MappedByteBuffer model;
    // A resizable route's copy of the asset with the input size set, which
    // the interpreter reads from instead
    private ByteBuffer sized;
    private String modelAsset;
    private int sizedH;
    private int sizedW;
    // Whether the GPU delegate would not take the size running now, so it
    // runs on the CPU, and what moving to it took
    private boolean gpuRefused;
    private long switchMs = -1;
    private Interpreter interpreter;
    private GpuDelegate gpuDelegate;
    private XnnpackDelegate cpuDelegate;
    // The staging for every pair the renderer handed over, and the pair the
    // next run reads and writes. Warmup and the benchmark use the first.
    private ByteBuffer[] inputs;
    private ByteBuffer[] outputs;
    private ByteBuffer input;
    private ByteBuffer output;
    // Round 12: the renderer's picture summary buffer per pair (a flag, then
    // XrShared.RANGE_EMBED floats), written after each run: flag 1 with the
    // depth model's summary, 0 where the model gives none
    private ByteBuffer[] summaries;
    private final float[] summary = new float[XrShared.RANGE_EMBED];
    private int currentPair;
    private boolean gpuAccelerated;
    private boolean kernelCache;
    private int cpuThreads;
    private long loadMs;
    private long lastInferenceNs;
    // The sizes of a resizable GPU route, each built once on its own thread
    // and kept (ShapedModelPool); null for a route with one size
    private volatile ShapedModelPool pool;
    private int poolCapacity = ShapedModelPool.CAPACITY_DEFAULT;
    private ShapedModelPool.Listener buildListener;

    public MidasDepthSource(Route route) {
        this.route = route;
    }

    /** The route that runs ZipDepth on a Gen 2 headset at an input size. */
    public static Route detailRoute(DepthSize size) {
        return detailRoute(RESIZABLE_ASSET, size);
    }

    /** The same for a resizable export with other weights, see ANIME. */
    public static Route detailRoute(String asset, DepthSize size) {
        return new Route(asset, size, true, CPU_THREADS, true);
    }

    /** The running route at another input size: same export, same delegate. */
    public Route routeAt(DepthSize size) {
        return route.at(size);
    }

    /**
     * Whether a session on this route can change its input size: the
     * resizable ZipDepth on the GPU, the export a Gen 2 headset runs. MiDaS
     * and the Gen 1 int8 copy have one size each.
     */
    public static boolean hasDetailSteps(Route route) {
        return route.gpu && route.resizable;
    }

    /** Whether the GPU delegate refused the size running now, which then runs on the CPU. */
    public boolean gpuRefused() {
        return gpuRefused;
    }

    /** What the last move to another size took, model build and warmup, or -1 for none. */
    public long getSwitchMs() {
        return switchMs;
    }

    /** The size the model runs at now. */
    public DepthSize size() {
        return route.size;
    }

    /** The renderer's picture summary buffers, one per pair; set before initialize (round 12). */
    public void setSummaryBuffers(ByteBuffer[] buffers) {
        summaries = buffers;
    }

    /** How many sizes the pool keeps built; set before initialize. */
    public void setCacheCapacity(int sizes) {
        poolCapacity = ShapedModelPool.clampCapacity(sizes);
    }

    /** Told on the build thread before each size is built; set before initialize. */
    public void setBuildListener(ShapedModelPool.Listener listener) {
        buildListener = listener;
    }

    /** Round 13: run round each size's thread (its low priority GL context). */
    public void setThreadHook(ShapedModelPool.ThreadHook hook) {
        threadHook = hook;
    }

    private ShapedModelPool.ThreadHook threadHook;

    /** Whether this source keeps its sizes in a pool, built in the background. */
    public boolean pooled() {
        return pool != null;
    }

    /**
     * A size wanted next, from any thread, never waiting: READY when it can
     * run now, else it builds in the background (BUILDING or QUEUED) or would
     * not load (FAILED). Without a pool every size is READY, as before.
     */
    public int requestShape(DepthSize size) {
        ShapedModelPool p = pool;
        if (p == null) {
            return ShapedModelPool.READY;
        }
        p.request(size);
        return p.state(size);
    }

    /** Whether a size can run at once. */
    public boolean shapeReady(DepthSize size) {
        ShapedModelPool p = pool;
        return p == null || p.ready(size);
    }

    /** The overlay's cache line, or null without a pool. */
    public String cacheLine() {
        ShapedModelPool p = pool;
        return p != null ? p.overlayLine() : null;
    }

    /** The model a list_vr_depth_source value names, ZipDepth for anything that names none. */
    public static Spec specFor(String value) {
        for (Spec spec : SPECS) {
            if (spec.key.equals(value)) {
                return spec;
            }
        }
        return ZIPDEPTH;
    }

    /** The models a headset offers, in the order the settings list them. */
    public static List<Spec> offeredSpecs(boolean gen1) {
        List<Spec> offered = new ArrayList<>();
        for (Spec spec : SPECS) {
            if (PreferenceConfiguration.isDepthSourceOffered(spec.key, gen1)) {
                offered.add(spec);
            }
        }
        return offered;
    }

    /**
     * The size a session's depth map runs at: the input size of the export
     * this headset loads for that value. The renderer allocates its staging
     * at this before the depth thread starts.
     */
    public static DepthSize sessionSize(String value, boolean gen1) {
        return specFor(value).route(gen1).size;
    }

    @Override
    public boolean initialize(Context context, ByteBuffer[] inputBuffers,
                              ByteBuffer[] outputBuffers) {
        long start = SystemClock.elapsedRealtime();
        this.context = context;
        int pairs = Math.min(inputBuffers.length, outputBuffers.length);
        if (pairs == 0) {
            LimeLog.severe("No depth staging handed over");
            return false;
        }
        inputs = new ByteBuffer[pairs];
        outputs = new ByteBuffer[pairs];
        for (int i = 0; i < pairs; i++) {
            inputs[i] = inputBuffers[i].order(ByteOrder.nativeOrder());
            outputs[i] = outputBuffers[i].order(ByteOrder.nativeOrder());
            if (!stagingFits(inputs[i].capacity(), outputs[i].capacity(), route.size)) {
                LimeLog.severe("Depth staging is "+inputs[i].capacity()+" and "
                        +outputs[i].capacity()+" bytes, not a "+route.size+" map's");
                return false;
            }
        }
        if (hasDetailSteps(route)) {
            return startPool(start);
        }
        return load(start, 0, true);
    }

    // A resizable GPU route: the session's first size built on its own
    // thread and waited for, every later one built there in the background
    private boolean startPool(long start) {
        try {
            model = loadModel(context, route.asset);
            modelAsset = route.asset;
        } catch (IOException e) {
            LimeLog.severe("Depth model asset unreadable: "+route.asset+": "+e.getMessage());
            return false;
        }
        final LiteRtShapedModel.Spec spec = new LiteRtShapedModel.Spec("Depth model",
                route.asset, model, new File(context.getCacheDir(), KERNEL_CACHE_DIR),
                KERNEL_CACHE_FILES, FALLBACK_CPU_THREADS,
                new LiteRtShapedModel.Shaper() {
                    @Override
                    public int shape(ByteBuffer copy, DepthSize size) {
                        int found = ModelShape.setInputSize(copy, RESIZABLE_BASE_H,
                                RESIZABLE_BASE_W, size.height, size.width);
                        if (found == 0) {
                            LimeLog.warning("Depth model: no "+RESIZABLE_BASE_W+"x"
                                    +RESIZABLE_BASE_H+" input in "+route.asset
                                    +", resizing it after the build instead");
                        }
                        return found > 0 ? 1 : 0;
                    }
                },
                new LiteRtShapedModel.Fits() {
                    @Override
                    public boolean fits(int[] input, int[] output, DepthSize size) {
                        return inputFits(input, size) && outputFits(output, size);
                    }
                }, 3, 1);
        pool = new ShapedModelPool("Depth model", poolCapacity,
                new ShapedModelPool.Builder() {
                    @Override
                    public ShapedModelPool.Model build(DepthSize size) {
                        return LiteRtShapedModel.build(spec, size);
                    }
                }, buildListener);
        pool.setThreadHook(threadHook);
        pool.request(route.size);
        boolean ok = pool.await(route.size, FIRST_BUILD_MS);
        loadMs = SystemClock.elapsedRealtime() - start;
        String label = pool.runtimeLabel(route.size);
        gpuAccelerated = label != null && label.startsWith("gpu");
        LimeLog.info("Depth model "+(ok ? "loaded" : "would not load")+" in "+loadMs+" ms, "
                +route.asset+" at "+route.size+" on "+label+", sizes kept up to "
                +pool.capacity()+", built in the background");
        return ok;
    }

    // The route's asset into a new interpreter, its shapes checked and warmed
    // up. Nothing is held when it fails.
    // The warmup runs on warmPair, which has to be one nothing else is using.
    // A switch mid session warms up once and skips the benchmark, since the
    // maps wait on it.
    private boolean load(long start, int warmPair, boolean full) {
        // The staging's front, at this route's size, for the warmup
        usePair(warmPair);
        try {
            if (model == null || !route.asset.equals(modelAsset)) {
                model = loadModel(context, route.asset);
                modelAsset = route.asset;
                sized = null;
            }
        } catch (IOException e) {
            LimeLog.severe("Depth model asset unreadable: "+route.asset+": "+e.getMessage());
            return false;
        }
        if (route.resizable && !sizeModel()) {
            return false;
        }
        if (!buildInterpreter(context)) {
            return false;
        }
        if (route.resizable && !inputFits(interpreter.getInputTensor(0).shape(), route.size)) {
            try {
                interpreter.resizeInput(0, new int[] { 1, route.size.height, route.size.width, 3 });
                interpreter.allocateTensors();
            } catch (Exception e) {
                LimeLog.severe("Depth model would not resize to "+route.size+": "+e.getMessage());
                release();
                return false;
            }
        }
        loadMs = SystemClock.elapsedRealtime() - start;

        int[] inputShape = interpreter.getInputTensor(0).shape();
        int[] outputShape = interpreter.getOutputTensor(0).shape();
        LimeLog.info("Depth model loaded in "+loadMs+" ms, "+route.asset+" on "+runtimeLabel()
                +", kernel cache "+(kernelCache ? "on" : "off")+", input "
                +shapeToString(inputShape)+" output "+shapeToString(outputShape));

        if (!inputFits(inputShape, route.size) || !outputFits(outputShape, route.size)) {
            LimeLog.severe("Depth model shape mismatch: input "+shapeToString(inputShape)
                    +" and output "+shapeToString(outputShape)+" for a "+route.size+" map");
            release();
            return false;
        }

        for (int i = 0; i < (full ? WARMUP_RUNS : 1); i++) {
            if (!estimate()) {
                release();
                return false;
            }
        }
        if (!full) {
            return true;
        }
        LimeLog.info("Depth model warmup done, "+runtimeLabel()+" inference "
                +String.format("%.1f", benchmark(interpreter, BENCHMARK_RUNS))
                +" ms avg over "+BENCHMARK_RUNS+" runs");

        if (gpuAccelerated && BENCHMARK_CPU) {
            benchmarkCpuForComparison();
        }
        return true;
    }

    /**
     * Moves the model to another export, on the thread that runs it, since
     * the GPU delegate binds to that thread's context. The interpreter in use
     * goes first, so two never hold GPU memory at once; the maps already up
     * stay on screen while the new one is built, which from the kernel cache
     * is a fraction of a second and the first time a few seconds. When the
     * new one will not load the old route is built again and false comes
     * back.
     */
    public boolean switchTo(Route next, int pair) {
        ShapedModelPool p = pool;
        if (p != null && next.asset.equals(route.asset)) {
            // A size the pool has is a swap; one it has not is built on its
            // own thread and waited for here (the self test; the renderer
            // only switches to sizes that are ready)
            long start = SystemClock.elapsedRealtime();
            if (!p.ready(next.size)) {
                p.request(next.size);
                if (!p.await(next.size, FIRST_BUILD_MS)) {
                    LimeLog.warning("Depth model would not move to "+next.label()+", staying at "
                            +route.size);
                    return false;
                }
            }
            DepthSize was = route.size;
            route = next;
            switchMs = SystemClock.elapsedRealtime() - start;
            String label = p.runtimeLabel(next.size);
            gpuAccelerated = label != null && label.startsWith("gpu");
            LimeLog.info("Depth model moved from "+was+" to "+next.size+" in "+switchMs
                    +" ms (built in "+p.buildMs(next.size)+" ms) on "+label);
            return true;
        }
        if (next.asset.equals(route.asset) && next.size.equals(route.size) && interpreter != null) {
            return true;
        }
        Route previous = route;
        long start = SystemClock.elapsedRealtime();
        release();
        route = next;
        if (load(start, pair, false)) {
            switchMs = SystemClock.elapsedRealtime() - start;
            LimeLog.info("Depth model moved from "+previous.size+" to "+next.size+" in "
                    +switchMs+" ms (build "+loadMs+" ms) on "+runtimeLabel());
            return true;
        }
        LimeLog.warning("Depth model would not move to "+next.label()+", back to "
                +previous.label());
        release();
        route = previous;
        load(SystemClock.elapsedRealtime(), pair, false);
        return false;
    }

    /**
     * Builds the interpreter on the route's runtime, dropping to the CPU if
     * the GPU delegate will not take the model, and to the default path if
     * the CPU route's own delegate will not.
     */
    private boolean buildInterpreter(Context context) {
        if (usesCpuDelegate(route) && buildOnCpuDelegate()) {
            return true;
        }

        Interpreter.Options options = new Interpreter.Options();
        if (route.gpu) {
            useGpu(context, options);
        }
        else {
            useCpu(options, DEFAULT_PATH_THREADS);
        }

        gpuRefused = false;
        ByteBuffer graph = sized != null ? sized : model;
        try {
            interpreter = new Interpreter(graph, options);
        } catch (Exception e) {
            LimeLog.warning("Depth model failed to load on "+runtimeLabel()+" at "+route.size+": "
                    +e.getMessage());
            boolean wasGpu = gpuAccelerated;
            releaseDelegate();
            try {
                Interpreter.Options cpuOptions = new Interpreter.Options();
                useCpu(cpuOptions, fallbackThreads(route));
                interpreter = new Interpreter(graph, cpuOptions);
                // Said on the overlay rather than refused: the size runs, slower
                gpuRefused = wasGpu;
            } catch (Exception e2) {
                LimeLog.severe("Depth model failed to load: "+e2.getMessage());
                return false;
            }
        }
        return true;
    }

    /**
     * A resizable route's model with its input set to the route's size, in a
     * copy of the asset made once and set again for each size. When the
     * written size is not found in it the export is not the one this was
     * made for, and the interpreter is resized after it is built instead.
     */
    private boolean sizeModel() {
        try {
            if (sized == null) {
                sized = ByteBuffer.allocateDirect(model.capacity()).order(ByteOrder.nativeOrder());
                ByteBuffer src = model.duplicate();
                src.clear();
                sized.put(src);
                sized.clear();
                sizedH = RESIZABLE_BASE_H;
                sizedW = RESIZABLE_BASE_W;
            }
            int found = ModelShape.setInputSize(sized, sizedH, sizedW, route.size.height,
                    route.size.width);
            if (found == 0) {
                LimeLog.warning("Depth model: no "+sizedW+"x"+sizedH+" input in "+route.asset
                        +", resizing it after the build instead");
                return true;
            }
            sizedH = route.size.height;
            sizedW = route.size.width;
            return true;
        } catch (OutOfMemoryError e) {
            LimeLog.severe("Depth model: no memory for a sized copy: "+e.getMessage());
            sized = null;
            return false;
        }
    }

    /** Whether a route runs on an XNNPACK delegate of its own rather than the default path. */
    static boolean usesCpuDelegate(Route route) {
        return !route.gpu && route.threads > 1;
    }

    /** What the default path is asked for once the route's first choice has failed to load. */
    static int fallbackThreads(Route route) {
        return route.gpu ? FALLBACK_CPU_THREADS : DEFAULT_PATH_THREADS;
    }

    /**
     * Builds the interpreter on the route's own XNNPACK delegate. False, with
     * the reason logged and nothing held, when the delegate cannot be made or
     * the model will not load on it, and the default path is next.
     */
    private boolean buildOnCpuDelegate() {
        cpuDelegate = XnnpackDelegate.create(route.threads);
        if (cpuDelegate == null) {
            LimeLog.warning("No XNNPACK delegate on "+threadCount(route.threads)
                    +", depth model on cpu ("+threadCount(DEFAULT_PATH_THREADS)+")");
            return false;
        }
        Interpreter.Options options = new Interpreter.Options();
        // For the few ops the delegate leaves behind
        options.setNumThreads(route.threads);
        // In place of the default delegate, not beside it
        options.setUseXNNPACK(false);
        options.addDelegate(cpuDelegate);
        try {
            interpreter = new Interpreter(model, options);
        } catch (Exception e) {
            LimeLog.warning("Depth model failed to load on an XNNPACK delegate on "
                    +threadCount(route.threads)+", trying cpu ("
                    +threadCount(DEFAULT_PATH_THREADS)+"): "+e.getMessage());
            releaseDelegate();
            return false;
        }
        gpuAccelerated = false;
        kernelCache = false;
        cpuThreads = route.threads;
        return true;
    }

    private void useGpu(Context context, Interpreter.Options options) {
        // The compatibility list is a shipped allowlist of known device and
        // driver strings, not a capability check, and headsets are not on it.
        // Log what it thinks but ignore it: the only real test is creating
        // the delegate and seeing whether the model loads.
        CompatibilityList compatibility = new CompatibilityList();
        LimeLog.info("Depth model: GPU allowlist says "
                +compatibility.isDelegateSupportedOnThisDevice()+", trying the delegate anyway");

        try {
            GpuDelegateFactory.Options gpuOptions = new GpuDelegateFactory.Options();
            // fp16 math, which is what the model already carries
            gpuOptions.setPrecisionLossAllowed(true);
            gpuOptions.setInferencePreference(
                    GpuDelegateFactory.Options.INFERENCE_PREFERENCE_SUSTAINED_SPEED);
            String cacheDir = kernelCacheDir(context);
            if (cacheDir != null) {
                gpuOptions.setSerializationParams(cacheDir,
                        kernelToken(route.resizable ? route.asset+"-"+route.size : route.asset,
                                model.capacity()));
                kernelCache = true;
            }
            gpuDelegate = new GpuDelegate(gpuOptions);
            options.addDelegate(gpuDelegate);
            gpuAccelerated = true;
        } catch (Exception e) {
            LimeLog.warning("GPU delegate creation failed, using CPU: "+e.getMessage());
            useCpu(options, FALLBACK_CPU_THREADS);
        }
    }

    private void useCpu(Interpreter.Options options, int threads) {
        gpuAccelerated = false;
        kernelCache = false;
        cpuThreads = threads;
        options.setNumThreads(threads);
        // Already the default for a float model, asked for so it stays that
        // way. XNNPACK is also what has kernels for int8 dynamic range weights.
        options.setUseXNNPACK(true);
    }

    /**
     * What the delegate checks its kernel cache against: the asset's name and
     * its size in bytes, so a changed asset never reads back the kernels of
     * the one before it.
     */
    static String kernelToken(String asset, int bytes) {
        return asset.substring(asset.lastIndexOf('/') + 1)+"-"+bytes;
    }

    // Null if the folder cannot be made, which only costs the compile again
    private static String kernelCacheDir(Context context) {
        File dir = new File(context.getCacheDir(), KERNEL_CACHE_DIR);
        if (!dir.isDirectory() && !dir.mkdirs()) {
            LimeLog.warning("No depth kernel cache at "+dir);
            return null;
        }
        pruneKernelCache(dir);
        return dir.getAbsolutePath();
    }

    // The oldest kernel files past KERNEL_CACHE_FILES, each only a compile
    // again should its size come back
    private static void pruneKernelCache(File dir) {
        File[] files = dir.listFiles();
        if (files == null || files.length <= KERNEL_CACHE_FILES) {
            return;
        }
        java.util.Arrays.sort(files, (a, b) -> Long.compare(b.lastModified(), a.lastModified()));
        for (int i = KERNEL_CACHE_FILES; i < files.length; i++) {
            if (!files[i].delete()) {
                LimeLog.warning("Depth kernel cache: could not remove "+files[i].getName());
            }
        }
    }

    /** Whether a model input is one RGB image of this size, rows then columns. */
    static boolean inputFits(int[] shape, DepthSize size) {
        return shape != null && shape.length == 4 && shape[0] == 1 && shape[1] == size.height
                && shape[2] == size.width && shape[3] == 3;
    }

    /**
     * Whether a model output is one value per pixel of this size, rows then
     * columns. Axes of 1 are ignored, so 1xHxW, 1xHxWx1 and 1x1xHxW all fit;
     * each lays the values out the same way.
     */
    static boolean outputFits(int[] shape, DepthSize size) {
        if (shape == null) {
            return false;
        }
        int[] kept = new int[2];
        int count = 0;
        for (int dim : shape) {
            if (dim == 1) {
                continue;
            }
            if (count == 2) {
                return false;
            }
            kept[count++] = dim;
        }
        return count == 2 && kept[0] == size.height && kept[1] == size.width;
    }

    /**
     * Whether the staging the renderer handed over holds a map of this size.
     * It is allocated for the largest map the session can make, so a smaller
     * one runs on the front of it.
     */
    static boolean stagingFits(int inputBytes, int outputBytes, DepthSize size) {
        return inputBytes >= size.pixels() * 3 * 4 && outputBytes >= size.pixels() * 4;
    }

    // The front of a staging buffer, exactly the size of a map: the
    // interpreter checks a buffer's capacity against its tensor's bytes
    static ByteBuffer front(ByteBuffer buffer, int bytes) {
        ByteBuffer view = buffer.duplicate();
        view.clear();
        view.limit(bytes);
        return view.slice().order(ByteOrder.nativeOrder());
    }

    private void benchmarkCpuForComparison() {
        Interpreter cpu = null;
        try {
            Interpreter.Options options = new Interpreter.Options();
            options.setNumThreads(FALLBACK_CPU_THREADS);
            cpu = new Interpreter(model, options);
            for (int i = 0; i < WARMUP_RUNS; i++) {
                input.rewind();
                output.rewind();
                cpu.run(input, output);
            }
            LimeLog.info("Depth model CPU reference: "
                    +String.format("%.1f", benchmark(cpu, CPU_BENCHMARK_RUNS))
                    +" ms avg over "+CPU_BENCHMARK_RUNS+" runs");
        } catch (Exception e) {
            LimeLog.warning("CPU reference benchmark failed: "+e.getMessage());
        } finally {
            if (cpu != null) {
                cpu.close();
            }
        }
    }

    private float benchmark(Interpreter target, int runs) {
        long total = 0;
        for (int i = 0; i < runs; i++) {
            long start = System.nanoTime();
            input.rewind();
            output.rewind();
            target.run(input, output);
            total += System.nanoTime() - start;
        }
        return total / (float)runs / 1000000.0f;
    }

    static String shapeToString(int[] shape) {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < shape.length; i++) {
            sb.append(i == 0 ? "" : "x").append(shape[i]);
        }
        return sb.toString();
    }

    private static MappedByteBuffer loadModel(Context context, String asset) throws IOException {
        AssetFileDescriptor fd = context.getAssets().openFd(asset);
        try {
            FileInputStream stream = new FileInputStream(fd.getFileDescriptor());
            try {
                return stream.getChannel().map(FileChannel.MapMode.READ_ONLY,
                        fd.getStartOffset(), fd.getDeclaredLength());
            } finally {
                stream.close();
            }
        } finally {
            fd.close();
        }
    }

    private void usePair(int pair) {
        input = front(inputs[pair], route.size.pixels() * 3 * 4);
        output = front(outputs[pair], route.size.pixels() * 4);
    }

    /**
     * Runs the model on a pair. The renderer never writes either of a pair's
     * buffers while the model has it, so nothing here has to guard them.
     */
    @Override
    public boolean estimate(int pair) {
        if (inputs == null || pair < 0 || pair >= inputs.length) {
            return false;
        }
        usePair(pair);
        currentPair = pair;
        return estimate();
    }

    // The pair's summary flag and values after a run
    private void writeSummary(boolean ok) {
        ByteBuffer[] s = summaries;
        if (s == null || currentPair < 0 || currentPair >= s.length || s[currentPair] == null) {
            return;
        }
        ByteBuffer b = s[currentPair].order(ByteOrder.nativeOrder());
        if (ok) {
            for (int i = 0; i < XrShared.RANGE_EMBED; i++) {
                b.putFloat((i + 1) * 4, summary[i]);
            }
        }
        b.putFloat(0, ok ? 1.0f : 0.0f);
    }

    private boolean estimate() {
        ShapedModelPool p = pool;
        if (p != null) {
            boolean ok = p.run(route.size, input, output, summary);
            writeSummary(ok && p.lastSummaryOk());
            if (ok) {
                lastInferenceNs = p.lastRunNs();
                String label = p.runtimeLabel(route.size);
                gpuAccelerated = label != null && label.startsWith("gpu");
                if (repeatChecked.add(route.size.toString())) {
                    repeatCheck(p, label);
                }
            }
            return ok;
        }
        if (interpreter == null) {
            return false;
        }
        long start = System.nanoTime();
        try {
            input.rewind();
            output.rewind();
            interpreter.run(input, output);
        } catch (Exception e) {
            LimeLog.severe("Depth inference failed: "+e.getMessage());
            writeSummary(false);
            return false;
        }
        // One size routes (MiDaS, the Gen 1 copy) give no picture summary
        writeSummary(false);
        lastInferenceNs = System.nanoTime() - start;
        return true;
    }

    // Round 11: the sizes whose repeat check has run this session
    private final java.util.HashSet<String> repeatChecked = new java.util.HashSet<>();

    /**
     * Round 11: is the model's output the same for the same input? The input
     * just run goes through once more and the two maps are compared, once per
     * size and session, into the log (the desktop's XNNPACK gives bit for bit
     * the same map; this says what the headset's GPU delegate does).
     */
    private void repeatCheck(ShapedModelPool p, String label) {
        int n = route.size.pixels();
        float[] first = new float[n];
        output.rewind();
        output.asFloatBuffer().get(first);
        if (!p.run(route.size, input, output)) {
            return;
        }
        float[] second = new float[n];
        output.rewind();
        output.asFloatBuffer().get(second);
        RepeatCheck.Result r = RepeatCheck.compare(first, second);
        LimeLog.info("Depth model repeat check at "+route.size+" ("+label+"): "+r);
    }

    @Override
    public float getLastInferenceMs() {
        return lastInferenceNs / 1000000.0f;
    }

    @Override
    public boolean isGpuAccelerated() {
        return gpuAccelerated;
    }

    /** gpu, or cpu with its thread count, whichever the model really runs on. */
    public String runtimeLabel() {
        ShapedModelPool p = pool;
        if (p != null) {
            String label = p.runtimeLabel(route.size);
            return label != null ? label : "building";
        }
        return gpuAccelerated ? "gpu" : "cpu ("+threadCount(cpuThreads)+")"
                +(gpuRefused ? ", gpu refused this size" : "");
    }

    static String threadCount(int threads) {
        return threads+(threads == 1 ? " thread" : " threads");
    }

    /** How long the model took to map and build, kernel compile or cache read included. */
    public long getLoadMs() {
        return loadMs;
    }

    /**
     * The size running now moved off the GPU after a run there failed: the
     * interpreter is built again on the CPU for it, and says so. False when
     * that will not build either.
     */
    public boolean fallBackToCpu(int pair) {
        // A pooled size moves itself to the cpu on its own thread
        if (pool != null || !gpuAccelerated) {
            return false;
        }
        long start = SystemClock.elapsedRealtime();
        release();
        Interpreter.Options options = new Interpreter.Options();
        useCpu(options, fallbackThreads(route));
        try {
            interpreter = new Interpreter(sized != null ? sized : model, options);
        } catch (Exception e) {
            LimeLog.severe("Depth model failed to load on the cpu either: "+e.getMessage());
            return false;
        }
        gpuRefused = true;
        usePair(pair);
        LimeLog.warning("Depth model at "+route.size+" moved to "+runtimeLabel()+" in "
                +(SystemClock.elapsedRealtime() - start)+" ms after a failed gpu run");
        return true;
    }

    private void releaseDelegate() {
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
    public void release() {
        ShapedModelPool p = pool;
        if (p != null) {
            pool = null;
            p.close();
        }
        if (interpreter != null) {
            interpreter.close();
            interpreter = null;
        }
        releaseDelegate();
    }
}
