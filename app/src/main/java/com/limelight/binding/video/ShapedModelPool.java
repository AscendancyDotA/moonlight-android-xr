package com.limelight.binding.video;

import com.limelight.LimeLog;

import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * Built models of one resizable export, one per input size, kept so that a
 * size the session has run lately is there again at once: a crop that flips
 * back and forth, or a detail step down and back up, swaps interpreters
 * instead of building one again, which on a headset took seconds of stale
 * depth each time.
 *
 * Each size lives on a thread of its own, which builds it, warms it up and
 * then runs it whenever asked: the GPU delegate binds to the thread that
 * built it, so a model built in the background has to run there too. The
 * caller's thread hands its buffers over and waits for the run, a thread
 * switch or two per run. A size not built yet is built in the background
 * while the caller keeps running the sizes it has; only one build at a time,
 * the newest wish queued behind it. Past the capacity the least recently
 * used size that is not in use goes, its thread closing its model.
 *
 * Every compile is logged with its time, and every switch to a size as a
 * cache hit or miss, which the overlay counts.
 */
public final class ShapedModelPool {

    /** A model at one size. Built, run and closed on its own thread only. */
    public interface Model {
        /** Runs in into out, false when the run failed. */
        boolean run(ByteBuffer in, ByteBuffer out);

        /**
         * Round 12: the last run's picture summary into dst (the depth
         * model's second output), false for a model without one.
         */
        default boolean summary(float[] dst) {
            return false;
        }

        /** gpu, cpu with its threads, and what the build found, for the overlay and log. */
        String runtimeLabel();

        void close();
    }

    /** Builds and warms up the model at a size on the calling (the size's own) thread. */
    public interface Builder {
        /** The model, or null when it will not load at this size. */
        Model build(DepthSize size);
    }

    /** Told on the build thread right before a size is built, for the crash breadcrumbs. */
    public interface Listener {
        void beforeBuild(DepthSize size);
    }

    /**
     * Round 13: run first and last on each size's own thread, round its build,
     * runs and close: the depth model's sets up a low priority GL context
     * there that the GPU delegate then runs in. The token goes back to end.
     */
    public interface ThreadHook {
        Object start();

        void end(Object token);
    }

    private volatile ThreadHook threadHook;

    /** Round 13: the hook for threads started from now on. */
    public void setThreadHook(ThreadHook hook) {
        threadHook = hook;
    }

    public static final int ABSENT = 0;
    public static final int QUEUED = 1;
    public static final int BUILDING = 2;
    public static final int READY = 3;
    public static final int FAILED = 4;

    public static final int CAPACITY_DEFAULT = 10;
    public static final int CAPACITY_MIN = 1;
    public static final int CAPACITY_MAX = 32;

    private final String name;
    private final int capacity;
    private final Builder builder;
    private final Listener listener;

    // Access order: the eldest is the least recently used
    private final LinkedHashMap<DepthSize, Worker> workers = new LinkedHashMap<>(16, 0.75f, true);
    private DepthSize queued;
    private Worker building;
    private DepthSize lastAsked;
    private DepthSize lastRun;
    private boolean closed;

    private int hits;
    private int misses;
    private int builds;
    private int failures;
    private long lastBuildMs = -1;
    private String lastBuildLabel;
    private volatile long lastRunNs;
    private volatile boolean lastSummaryOk;

    public ShapedModelPool(String name, int capacity, Builder builder, Listener listener) {
        this.name = name;
        this.capacity = clampCapacity(capacity);
        this.builder = builder;
        this.listener = listener;
    }

    public static int clampCapacity(int n) {
        return Math.max(CAPACITY_MIN, Math.min(CAPACITY_MAX, n));
    }

    public int capacity() {
        return capacity;
    }

    /** Where a size stands. */
    public synchronized int state(DepthSize size) {
        Worker w = peek(size);
        if (w != null) {
            return w.state;
        }
        return size.equals(queued) ? QUEUED : ABSENT;
    }

    /** Whether a size is built and can run now, without counting it as used. */
    public synchronized boolean ready(DepthSize size) {
        Worker w = peek(size);
        return w != null && w.state == READY;
    }

    // A worker without touching the access order
    private Worker peek(DepthSize size) {
        for (Map.Entry<DepthSize, Worker> e : workers.entrySet()) {
            if (e.getKey().equals(size)) {
                return e.getValue();
            }
        }
        return null;
    }

    /**
     * The size wanted next. True when it is built and can run now (a cache
     * hit the first time it is asked for after another size); false while
     * it builds in the background (a miss), is queued behind another build,
     * or would not load. Never waits.
     */
    public synchronized boolean request(DepthSize size) {
        if (closed || size == null) {
            return false;
        }
        boolean switching = !size.equals(lastAsked);
        lastAsked = size;
        Worker w = workers.get(size);
        if (w != null) {
            if (switching) {
                if (w.state == READY) {
                    hits++;
                    LimeLog.info(name + " " + size + ": cache hit, " + counts());
                }
                else if (w.state == BUILDING) {
                    misses++;
                }
            }
            return w.state == READY;
        }
        if (switching) {
            misses++;
            LimeLog.info(name + " " + size + ": cache miss, building in the background"
                    + (building != null ? " after " + building.size : "") + ", " + counts());
        }
        if (building == null) {
            startBuild(size);
        }
        else {
            queued = size;
        }
        return false;
    }

    /** Waits until a size asked for is ready or failed, up to timeoutMs. True when ready. */
    public synchronized boolean await(DepthSize size, long timeoutMs) {
        long end = System.nanoTime() + timeoutMs * 1_000_000L;
        while (!closed) {
            int s = state(size);
            if (s == READY) {
                return true;
            }
            if (s == FAILED || s == ABSENT) {
                return false;
            }
            long left = (end - System.nanoTime()) / 1_000_000L;
            if (left <= 0) {
                return false;
            }
            try {
                wait(left);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                return false;
            }
        }
        return false;
    }

    /**
     * Runs a ready size on its own thread and waits for it. False when the
     * size is not ready (evicted, failed, never asked for) or the run failed.
     */
    public boolean run(DepthSize size, ByteBuffer in, ByteBuffer out) {
        return run(size, in, out, null);
    }

    /**
     * As run, and the model's picture summary of the run into summary when
     * not null (lastSummaryOk says whether it wrote one).
     */
    public boolean run(DepthSize size, ByteBuffer in, ByteBuffer out, float[] summary) {
        Worker w;
        synchronized (this) {
            w = workers.get(size);
            if (w == null || w.state != READY || closed) {
                return false;
            }
            lastRun = size;
        }
        return w.runJob(in, out, summary);
    }

    /** Whether the last run with a summary array wrote the model's summary into it. */
    public boolean lastSummaryOk() {
        return lastSummaryOk;
    }

    /** The last run's time, ns. */
    public long lastRunNs() {
        return lastRunNs;
    }

    /** A ready size's runtime, or null. */
    public synchronized String runtimeLabel(DepthSize size) {
        Worker w = peek(size);
        return w != null && w.state == READY ? w.label : null;
    }

    /** What building a size took, ms, or -1 if it was not built. */
    public synchronized long buildMs(DepthSize size) {
        Worker w = peek(size);
        return w != null ? w.buildMs : -1;
    }

    public synchronized int hits() {
        return hits;
    }

    public synchronized int misses() {
        return misses;
    }

    public synchronized int builds() {
        return builds;
    }

    /** Sizes built and kept now. */
    public synchronized int kept() {
        int n = 0;
        for (Worker w : workers.values()) {
            if (w.state == READY) {
                n++;
            }
        }
        return n;
    }

    /** Whether a build runs or waits now. */
    public synchronized boolean busy() {
        return building != null || queued != null;
    }

    /** The overlay's line for this pool. */
    public synchronized String overlayLine() {
        StringBuilder sb = new StringBuilder(name).append(" cache: ").append(counts());
        if (lastBuildMs >= 0) {
            sb.append(", last compile ").append(lastBuildMs).append(" ms");
            if (lastBuildLabel != null) {
                sb.append(" (").append(lastBuildLabel).append(')');
            }
        }
        if (building != null) {
            sb.append(", compiling ").append(building.size);
        }
        return sb.toString();
    }

    private String counts() {
        int kept = 0;
        for (Worker w : workers.values()) {
            if (w.state == READY) {
                kept++;
            }
        }
        return String.format(Locale.US, "%d/%d kept, %d hits, %d misses", kept, capacity, hits,
                misses);
    }

    // Under the lock
    private void startBuild(DepthSize size) {
        Worker w = new Worker(size);
        workers.put(size, w);
        building = w;
        queued = null;
        w.start();
    }

    // A build ended, under the lock: the next queued one starts, and past
    // the capacity the least recently used size not in use goes
    private void built(Worker w, boolean ok, long ms, String label) {
        builds++;
        if (building == w) {
            building = null;
        }
        w.buildMs = ms;
        w.label = label;
        if (ok) {
            w.state = READY;
            lastBuildMs = ms;
            lastBuildLabel = label;
            LimeLog.info(String.format(Locale.US, "%s %s: compiled in %d ms on %s, %s", name,
                    w.size, ms, label, counts()));
        }
        else {
            w.state = FAILED;
            failures++;
            LimeLog.warning(name + " " + w.size + ": would not build (" + ms + " ms), " + counts());
        }
        if (closed) {
            w.stopWorker();
        }
        else {
            evict(w.size);
            if (queued != null) {
                DepthSize next = queued;
                queued = null;
                Worker have = workers.get(next);
                if (have == null) {
                    startBuild(next);
                }
            }
        }
        notifyAll();
    }

    // Under the lock
    private void evict(DepthSize justBuilt) {
        while (kept() > capacity) {
            Worker victim = null;
            for (Worker w : workers.values()) {
                if (w.state == READY && !w.size.equals(justBuilt) && !w.size.equals(lastAsked)
                        && !w.size.equals(lastRun)) {
                    victim = w;
                    break;
                }
            }
            if (victim == null) {
                return;
            }
            workers.remove(victim.size);
            victim.stopWorker();
            LimeLog.info(name + " " + victim.size + ": dropped, least recently used, " + counts());
        }
    }

    /** Ends every size's thread, each closing its model; waits for them. Any thread. */
    public void close() {
        List<Worker> all;
        synchronized (this) {
            closed = true;
            all = new ArrayList<>(workers.values());
            workers.clear();
            queued = null;
            notifyAll();
        }
        for (Worker w : all) {
            w.stopWorker();
        }
        for (Worker w : all) {
            boolean interrupted = false;
            while (w.isAlive()) {
                try {
                    w.join();
                } catch (InterruptedException e) {
                    interrupted = true;
                }
            }
            if (interrupted) {
                Thread.currentThread().interrupt();
            }
        }
    }

    private final class Worker extends Thread {
        final DepthSize size;
        volatile int state = BUILDING;
        long buildMs = -1;
        volatile String label;

        private Model model;
        private ByteBuffer jobIn;
        private ByteBuffer jobOut;
        private float[] jobSummary;
        private boolean jobPending;
        private boolean jobOk;
        private boolean exit;

        Worker(DepthSize size) {
            this.size = size;
            setName("Video - " + name + " " + size);
        }

        @Override
        public void run() {
            ThreadHook hook = threadHook;
            Object token = null;
            if (hook != null) {
                try {
                    token = hook.start();
                } catch (RuntimeException e) {
                    LimeLog.warning(name + " " + size + ": thread hook threw " + e);
                    hook = null;
                }
            }
            try {
                runSize();
            } finally {
                if (hook != null) {
                    hook.end(token);
                }
            }
        }

        private void runSize() {
            long start = System.nanoTime();
            Model m = null;
            try {
                if (listener != null) {
                    listener.beforeBuild(size);
                }
                m = builder.build(size);
            } catch (RuntimeException | OutOfMemoryError e) {
                LimeLog.severe(name + " " + size + ": build threw " + e);
            }
            long ms = (System.nanoTime() - start) / 1_000_000L;
            synchronized (this) {
                model = m;
            }
            synchronized (ShapedModelPool.this) {
                built(this, m != null, ms, m != null ? m.runtimeLabel() : null);
            }
            if (m == null) {
                return;
            }
            try {
                serve();
            } finally {
                m.close();
            }
        }

        private void serve() {
            while (true) {
                ByteBuffer in, out;
                float[] summary;
                synchronized (this) {
                    while (!jobPending && !exit) {
                        try {
                            wait();
                        } catch (InterruptedException e) {
                            exit = true;
                        }
                    }
                    if (exit && !jobPending) {
                        return;
                    }
                    in = jobIn;
                    out = jobOut;
                    summary = jobSummary;
                }
                long t = System.nanoTime();
                boolean ok;
                try {
                    ok = model.run(in, out);
                    lastSummaryOk = ok && summary != null && model.summary(summary);
                } catch (RuntimeException e) {
                    LimeLog.severe(name + " " + size + ": run threw " + e);
                    ok = false;
                }
                lastRunNs = System.nanoTime() - t;
                synchronized (this) {
                    jobOk = ok;
                    jobPending = false;
                    label = model.runtimeLabel();
                    notifyAll();
                }
            }
        }

        boolean runJob(ByteBuffer in, ByteBuffer out, float[] summary) {
            synchronized (this) {
                if (exit) {
                    return false;
                }
                jobIn = in;
                jobOut = out;
                jobSummary = summary;
                jobPending = true;
                notifyAll();
                boolean interrupted = false;
                while (jobPending) {
                    try {
                        wait();
                    } catch (InterruptedException e) {
                        interrupted = true;
                    }
                }
                if (interrupted) {
                    Thread.currentThread().interrupt();
                }
                jobIn = null;
                jobOut = null;
                jobSummary = null;
                return jobOk;
            }
        }

        synchronized void stopWorker() {
            exit = true;
            notifyAll();
        }
    }
}
