package com.limelight.binding.video;

import org.junit.Test;

import java.util.Arrays;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;

/** The depth models and the route each headset generation takes. */
public class DepthModelSpecTest {

    @Test
    public void eachValuePicksItsModel() {
        assertSame(MidasDepthSource.ZIPDEPTH, MidasDepthSource.specFor("zipdepth"));
        assertSame(MidasDepthSource.MIDAS, MidasDepthSource.specFor("model"));
    }

    // Round 12 test 2: the anime fine-tunes are ZipDepth's graph with other
    // weights, so they resize like it and keep its pair; a Gen 1 headset is
    // not offered them and would run ZipDepth's int8 copy
    @Test
    public void theAnimeModelsAreResizableZipDepthExports() {
        assertSame(MidasDepthSource.ANIME, MidasDepthSource.specFor("zipdepth_anime"));
        assertSame(MidasDepthSource.ANIME_FRONT, MidasDepthSource.specFor("zipdepth_anime_front"));
        for (MidasDepthSource.Spec spec : new MidasDepthSource.Spec[] {
                MidasDepthSource.ANIME, MidasDepthSource.ANIME_FRONT }) {
            MidasDepthSource.Route route = spec.route(false);
            assertTrue(MidasDepthSource.hasDetailSteps(route));
            assertEquals(MidasDepthSource.ZIPDEPTH.route(false).size, route.size);
            MidasDepthSource.Route moved = route.at(new DepthSize(640, 384));
            assertEquals(route.asset, moved.asset);
            assertEquals(new DepthSize(640, 384), moved.size);
            assertEquals(MidasDepthSource.ZIPDEPTH.defaultSeparation, spec.defaultSeparation);
            assertEquals(MidasDepthSource.ZIPDEPTH.route(true).asset, spec.route(true).asset);
            assertTrue(com.limelight.preferences.PreferenceConfiguration.isDepthModel(spec.key));
        }
        assertEquals("zipdepth_anime_fp16.tflite", MidasDepthSource.ANIME.route(false).asset);
        assertEquals("zipdepth_anime_front_fp16.tflite", MidasDepthSource.ANIME_FRONT.route(false).asset);
    }

    // The test patterns run at the default model's size
    @Test
    public void anythingElseIsZipDepth() {
        assertSame(MidasDepthSource.ZIPDEPTH, MidasDepthSource.specFor("off"));
        assertSame(MidasDepthSource.ZIPDEPTH, MidasDepthSource.specFor("blob"));
        assertSame(MidasDepthSource.ZIPDEPTH, MidasDepthSource.specFor(""));
        assertSame(MidasDepthSource.ZIPDEPTH, MidasDepthSource.specFor(null));
    }

    // Tenths of a percent and percent, as the preferences hold them
    @Test
    public void eachModelCarriesItsOwnPair() {
        assertEquals(6, MidasDepthSource.ZIPDEPTH.defaultSeparation);
        assertEquals(50, MidasDepthSource.ZIPDEPTH.defaultConvergence);
        assertEquals(5, MidasDepthSource.MIDAS.defaultSeparation);
        assertEquals(50, MidasDepthSource.MIDAS.defaultConvergence);
    }

    // Both on the panel's tracks, so the reset and the ticks can show them
    @Test
    public void bothPairsSitOnTheTracks() {
        for (MidasDepthSource.Spec spec : new MidasDepthSource.Spec[] {
                MidasDepthSource.ZIPDEPTH, MidasDepthSource.MIDAS }) {
            assertTrue(spec.defaultSeparation >= 0
                    && spec.defaultSeparation <= XrShared.COG_SEP_STEPS);
            assertTrue(spec.defaultConvergence >= 0 && spec.defaultConvergence <= 100);
        }
    }

    @Test
    public void zipDepthIsTheResizableExportOnTheGen2Gpu() {
        MidasDepthSource.Route route = MidasDepthSource.ZIPDEPTH.route(false);
        assertEquals("zipdepth_resizable_fp16.tflite", route.asset);
        // Auto's first step at 16:9 until the picture's shape is known
        assertEquals(new DepthSize(512, 288), route.size);
        assertTrue(route.gpu);
        assertTrue(route.resizable);
        assertTrue(MidasDepthSource.hasDetailSteps(route));
        assertEquals("zipdepth_resizable_fp16.tflite on gpu", route.label());
        MidasDepthSource.Route moved = route.at(new DepthSize(512, 384));
        assertEquals(new DepthSize(512, 384), moved.size);
        assertEquals(route.asset, moved.asset);
        assertTrue(moved.resizable);
        assertEquals(new DepthSize(800, 448),
                MidasDepthSource.detailRoute(new DepthSize(800, 448)).size);
        // The fixed size routes stay as they are
        MidasDepthSource.Route gen1 = MidasDepthSource.ZIPDEPTH.route(true);
        assertTrue(gen1 == gen1.at(new DepthSize(512, 384)));
        assertTrue(!MidasDepthSource.hasDetailSteps(gen1));
        assertTrue(!MidasDepthSource.hasDetailSteps(MidasDepthSource.MIDAS.route(false)));
    }

    @Test
    public void zipDepthIs256Int8OnTheGen1Cpu() {
        MidasDepthSource.Route route = MidasDepthSource.ZIPDEPTH.route(true);
        assertEquals("zipdepth_256_int8dr.tflite", route.asset);
        assertEquals(DepthSize.square(256), route.size);
        assertFalse(route.gpu);
        assertEquals(2, route.threads);
        assertEquals("zipdepth_256_int8dr.tflite on cpu (2 threads)", route.label());
    }

    // The default path runs one thread whatever it is asked for, so two
    // takes the route's own delegate. Never three: a Quest 2 app has three
    // big cores and the stream needs some of them.
    @Test
    public void onlyTheGen1CpuRouteTakesItsOwnDelegate() {
        assertTrue(MidasDepthSource.usesCpuDelegate(MidasDepthSource.ZIPDEPTH.route(true)));
        assertFalse(MidasDepthSource.usesCpuDelegate(MidasDepthSource.ZIPDEPTH.route(false)));
        assertFalse(MidasDepthSource.usesCpuDelegate(MidasDepthSource.MIDAS.route(false)));
        assertFalse(MidasDepthSource.usesCpuDelegate(MidasDepthSource.MIDAS.route(true)));
    }

    // A one thread CPU route would stay on the default path
    @Test
    public void oneThreadStaysOnTheDefaultPath() {
        MidasDepthSource.Route route = new MidasDepthSource.Route("model.tflite",
                DepthSize.square(256), false, 1);
        assertFalse(MidasDepthSource.usesCpuDelegate(route));
    }

    // A Gen 1 route that loses its delegate says the one thread it runs on;
    // a GPU that will not load still falls back as it always did
    @Test
    public void eachRouteFallsBackToItsOwnThreadCount() {
        assertEquals(1, MidasDepthSource.fallbackThreads(MidasDepthSource.ZIPDEPTH.route(true)));
        assertEquals(2, MidasDepthSource.fallbackThreads(MidasDepthSource.ZIPDEPTH.route(false)));
        assertEquals(2, MidasDepthSource.fallbackThreads(MidasDepthSource.MIDAS.route(false)));
    }

    @Test
    public void theThreadCountReadsRight() {
        assertEquals("1 thread", MidasDepthSource.threadCount(1));
        assertEquals("2 threads", MidasDepthSource.threadCount(2));
    }

    @Test
    public void midasIs256OnTheGpu() {
        MidasDepthSource.Route route = MidasDepthSource.MIDAS.route(false);
        assertEquals("midas_v21_small_256_fp16.tflite", route.asset);
        assertEquals(DepthSize.square(256), route.size);
        assertTrue(route.gpu);
    }

    // 16:9 with both sides multiples of 32, at the pixels of a 384 square
    @Test
    public void theGen2MapIs16by9() {
        DepthSize size = MidasDepthSource.ZIPDEPTH.route(false).size;
        assertEquals(0, size.width % 32);
        assertEquals(0, size.height % 32);
        assertEquals(16.0f / 9.0f, size.width / (float)size.height, 1e-6f);
        assertEquals(384 * 384, size.pixels());
    }

    @Test
    public void theSessionSizeFollowsModelAndHeadset() {
        assertEquals(new DepthSize(512, 288), MidasDepthSource.sessionSize("zipdepth", false));
        assertEquals(DepthSize.square(256), MidasDepthSource.sessionSize("zipdepth", true));
        assertEquals(DepthSize.square(256), MidasDepthSource.sessionSize("model", false));
        assertEquals(new DepthSize(512, 288), MidasDepthSource.sessionSize("flat", false));
    }

    @Test
    public void aGen1HeadsetOnlyOffersZipDepth() {
        assertEquals(Arrays.asList(MidasDepthSource.ZIPDEPTH),
                MidasDepthSource.offeredSpecs(true));
        assertEquals(Arrays.asList(MidasDepthSource.ZIPDEPTH, MidasDepthSource.ANIME,
                MidasDepthSource.ANIME_FRONT, MidasDepthSource.MIDAS), MidasDepthSource.offeredSpecs(false));
    }

    // A changed asset never reads back the kernels compiled for the one before
    @Test
    public void theKernelTokenIsTheNameAndTheSize() {
        assertEquals("zipdepth_512x288_fp16.tflite-4096",
                MidasDepthSource.kernelToken("zipdepth_512x288_fp16.tflite", 4096));
        assertEquals("model.tflite-10", MidasDepthSource.kernelToken("/some/dir/model.tflite", 10));
    }

    @Test
    public void theInputHasToBeOneRgbImageAtTheMapSize() {
        DepthSize size = new DepthSize(512, 288);
        assertTrue(MidasDepthSource.inputFits(new int[] { 1, 288, 512, 3 }, size));
        // Transposed, or channels first, or square
        assertFalse(MidasDepthSource.inputFits(new int[] { 1, 512, 288, 3 }, size));
        assertFalse(MidasDepthSource.inputFits(new int[] { 1, 3, 288, 512 }, size));
        assertFalse(MidasDepthSource.inputFits(new int[] { 1, 256, 256, 3 }, size));
        assertFalse(MidasDepthSource.inputFits(new int[] { 288, 512, 3 }, size));
        assertFalse(MidasDepthSource.inputFits(null, size));
    }

    @Test
    public void theOutputHasToBeOneValuePerPixel() {
        DepthSize size = new DepthSize(512, 288);
        assertTrue(MidasDepthSource.outputFits(new int[] { 1, 288, 512 }, size));
        assertTrue(MidasDepthSource.outputFits(new int[] { 1, 288, 512, 1 }, size));
        assertTrue(MidasDepthSource.outputFits(new int[] { 1, 1, 288, 512 }, size));
        assertFalse(MidasDepthSource.outputFits(new int[] { 1, 512, 288 }, size));
        assertFalse(MidasDepthSource.outputFits(new int[] { 1, 144, 256 }, size));
        assertFalse(MidasDepthSource.outputFits(new int[] { 1, 288, 512, 2 }, size));
        assertFalse(MidasDepthSource.outputFits(new int[] { 147456 }, size));
        assertFalse(MidasDepthSource.outputFits(null, size));
    }

    @Test
    public void theStagingHasToBeTheMapSize() {
        DepthSize size = new DepthSize(512, 288);
        assertTrue(MidasDepthSource.stagingFits(512 * 288 * 12, 512 * 288 * 4, size));
        assertFalse(MidasDepthSource.stagingFits(256 * 256 * 12, 256 * 256 * 4, size));
        assertFalse(MidasDepthSource.stagingFits(512 * 288 * 12, 256 * 256 * 4, size));
    }
}
