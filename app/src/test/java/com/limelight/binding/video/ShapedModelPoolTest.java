package com.limelight.binding.video;

import org.junit.Test;

import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertTrue;

/**
 * The kept sizes: built in the background while the caller goes on, run on
 * the thread that built them, a size asked for again found at once, the
 * least recently used dropped past the capacity, and how long a compile
 * takes against a hit, with a fake model that takes as long to build as a
 * GPU compile is set to.
 */
public class ShapedModelPoolTest {

    private static final DepthSize A = new DepthSize(672, 384);
    private static final DepthSize B = new DepthSize(928, 384);
    private static final DepthSize C = new DepthSize(512, 384);

    // A model whose build takes buildMs and whose run writes the size's width
    private static final class Fake implements ShapedModelPool.Model {
        final DepthSize size;
        final Thread builtOn = Thread.currentThread();
        final List<Thread> ranOn;
        final AtomicInteger closed;

        Fake(DepthSize size, List<Thread> ranOn, AtomicInteger closed) {
            this.size = size;
            this.ranOn = ranOn;
            this.closed = closed;
        }

        @Override
        public boolean run(ByteBuffer in, ByteBuffer out) {
            ranOn.add(Thread.currentThread());
            out.putInt(0, size.width);
            return true;
        }

        @Override
        public String runtimeLabel() {
            return "fake";
        }

        @Override
        public void close() {
            closed.incrementAndGet();
        }
    }

    private final List<Thread> ranOn = Collections.synchronizedList(new ArrayList<Thread>());
    private final List<Thread> builtOn = Collections.synchronizedList(new ArrayList<Thread>());
    private final AtomicInteger closed = new AtomicInteger();
    private final AtomicInteger built = new AtomicInteger();

    private ShapedModelPool pool(int capacity, final long buildMs, final DepthSize failing) {
        return new ShapedModelPool("Test", capacity, new ShapedModelPool.Builder() {
            @Override
            public ShapedModelPool.Model build(DepthSize size) {
                builtOn.add(Thread.currentThread());
                built.incrementAndGet();
                try {
                    Thread.sleep(buildMs);
                } catch (InterruptedException e) {
                    Thread.currentThread().interrupt();
                }
                return size.equals(failing) ? null : new Fake(size, ranOn, closed);
            }
        }, null);
    }

    private static int runWidth(ShapedModelPool p, DepthSize s) {
        ByteBuffer out = ByteBuffer.allocate(4);
        return p.run(s, ByteBuffer.allocate(4), out) ? out.getInt(0) : -1;
    }

    @Test
    public void aNewSizeBuildsInTheBackgroundWhileTheOldRuns() {
        ShapedModelPool p = pool(10, 300, null);
        try {
            assertFalse(p.request(A));
            assertTrue(p.await(A, 5000));
            assertEquals(672, runWidth(p, A));
            // B asked for: the call returns at once, B builds, A still runs
            long t = System.nanoTime();
            assertFalse(p.request(B));
            assertTrue((System.nanoTime() - t) / 1e6 < 100);
            assertEquals(ShapedModelPool.BUILDING, p.state(B));
            assertEquals(672, runWidth(p, A));
            assertEquals(-1, runWidth(p, B));
            assertTrue(p.await(B, 5000));
            assertEquals(928, runWidth(p, B));
            // Each size runs on the thread that built it, not the caller's
            assertEquals(2, builtOn.size());
            assertNotEquals(builtOn.get(0), builtOn.get(1));
            for (Thread th : ranOn) {
                assertNotEquals(Thread.currentThread(), th);
                assertTrue(builtOn.contains(th));
            }
        } finally {
            p.close();
        }
        assertEquals(2, closed.get());
    }

    @Test
    public void aSizeAskedForAgainIsAHitAndNotBuiltAgain() {
        ShapedModelPool p = pool(10, 200, null);
        try {
            p.request(A);
            assertTrue(p.await(A, 5000));
            p.request(B);
            assertTrue(p.await(B, 5000));
            assertEquals(2, p.misses());
            assertEquals(0, p.hits());
            // A crop flip back: ready at once, no build
            long t = System.nanoTime();
            assertTrue(p.request(A));
            double hitMs = (System.nanoTime() - t) / 1e6;
            assertTrue("hit took " + hitMs + " ms", hitMs < 50);
            assertEquals(1, p.hits());
            assertEquals(2, built.get());
            // Asking again for the size in use counts nothing
            assertTrue(p.request(A));
            assertEquals(1, p.hits());
            assertTrue(p.overlayLine().contains("2/10 kept, 1 hits, 2 misses"));
        } finally {
            p.close();
        }
    }

    @Test
    public void oneBuildAtATimeTheNewestWishQueued() {
        ShapedModelPool p = pool(10, 200, null);
        try {
            p.request(A);
            p.request(B);
            p.request(C);
            assertEquals(ShapedModelPool.BUILDING, p.state(A));
            // B was overtaken by C before its turn
            assertEquals(ShapedModelPool.ABSENT, p.state(B));
            assertEquals(ShapedModelPool.QUEUED, p.state(C));
            assertTrue(p.await(C, 5000));
            assertTrue(p.ready(A));
            assertEquals(2, built.get());
        } finally {
            p.close();
        }
    }

    @Test
    public void pastTheCapacityTheLeastRecentlyUsedGoes() {
        ShapedModelPool p = pool(2, 10, null);
        try {
            for (DepthSize s : new DepthSize[] { A, B }) {
                p.request(s);
                assertTrue(p.await(s, 5000));
                runWidth(p, s);
            }
            // A used again, so B is the eldest when C comes
            p.request(A);
            runWidth(p, A);
            p.request(C);
            assertTrue(p.await(C, 5000));
            assertEquals(2, p.kept());
            assertTrue(p.ready(A));
            assertFalse(p.ready(B));
            assertTrue(p.ready(C));
        } finally {
            p.close();
        }
        assertEquals(3, closed.get());
    }

    @Test
    public void aSizeThatWillNotBuildIsSaidAndNotTriedAgain() {
        ShapedModelPool p = pool(10, 10, B);
        try {
            p.request(A);
            assertTrue(p.await(A, 5000));
            p.request(B);
            assertFalse(p.await(B, 5000));
            assertEquals(ShapedModelPool.FAILED, p.state(B));
            assertFalse(p.request(B));
            assertEquals(2, built.get());
            assertEquals(672, runWidth(p, A));
        } finally {
            p.close();
        }
    }

    @Test
    public void closingWaitsForABuildAndClosesEveryModel() throws InterruptedException {
        final ShapedModelPool p = pool(10, 300, null);
        p.request(A);
        assertTrue(p.await(A, 5000));
        p.request(B);
        final CountDownLatch done = new CountDownLatch(1);
        new Thread(new Runnable() {
            @Override
            public void run() {
                p.close();
                done.countDown();
            }
        }).start();
        assertTrue(done.await(5, TimeUnit.SECONDS));
        assertEquals(2, closed.get());
        assertFalse(p.request(C));
    }

    /**
     * The swap a cache hit gives against a build: with a build standing in
     * for a 1.5 s compile, a hit is a lookup. The number goes to the test
     * output for the record.
     */
    @Test
    public void aHitIsALookupWhereAMissIsACompile() {
        ShapedModelPool p = pool(10, 1500, null);
        try {
            long t = System.nanoTime();
            p.request(A);
            assertTrue(p.await(A, 10000));
            double missMs = (System.nanoTime() - t) / 1e6;
            p.request(B);
            assertTrue(p.await(B, 10000));
            long h = System.nanoTime();
            assertTrue(p.request(A));
            double hitMs = (System.nanoTime() - h) / 1e6;
            System.out.printf("pool: miss %.1f ms, hit %.3f ms%n", missMs, hitMs);
            assertTrue(missMs >= 1500 && hitMs < 5);
        } finally {
            p.close();
        }
    }

    // Round 13: the thread hook runs first and last on each size's own thread,
    // round the build, the runs and the close, its token handed back
    @Test
    public void theThreadHookWrapsEachSizesThread() throws InterruptedException {
        final List<Thread> started = Collections.synchronizedList(new ArrayList<Thread>());
        final List<Object> ended = Collections.synchronizedList(new ArrayList<Object>());
        final CountDownLatch done = new CountDownLatch(1);
        ShapedModelPool p = pool(10, 50, null);
        p.setThreadHook(new ShapedModelPool.ThreadHook() {
            @Override
            public Object start() {
                started.add(Thread.currentThread());
                assertTrue(builtOn.isEmpty());
                return "token-" + started.size();
            }

            @Override
            public void end(Object token) {
                // After the model was closed, on the same thread
                assertEquals(1, closed.get());
                assertEquals(started.get(0), Thread.currentThread());
                ended.add(token);
                done.countDown();
            }
        });
        p.request(A);
        assertTrue(p.await(A, 5000));
        assertEquals(672, runWidth(p, A));
        assertEquals(1, started.size());
        assertEquals(started.get(0), builtOn.get(0));
        assertEquals(started.get(0), ranOn.get(0));
        p.close();
        assertTrue(done.await(5, TimeUnit.SECONDS));
        assertEquals(Collections.singletonList((Object)"token-1"), ended);
    }
}
