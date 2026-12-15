package com.limelight.binding.video;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;

import org.junit.Test;

public class EyeResTest {

    @Test
    public void panelsByModel() {
        assertArrayEquals(new int[] { 2064, 2208 }, EyeRes.panelFor("Quest 3"));
        assertArrayEquals(new int[] { 1832, 1920 }, EyeRes.panelFor("Quest 3S"));
        assertArrayEquals(new int[] { 1832, 1920 }, EyeRes.panelFor("Quest 2"));
        assertArrayEquals(new int[] { 1800, 1920 }, EyeRes.panelFor("Quest Pro"));
        assertArrayEquals(new int[] { 0, 0 }, EyeRes.panelFor("Pixel 8"));
        assertArrayEquals(new int[] { 0, 0 }, EyeRes.panelFor(null));
    }

    @Test
    public void panelOneToOneIsTheQuest3Default() {
        assertEquals(XrShared.EYE_RES_PANEL, EyeRes.parse(null, "Quest 3").mode);
        assertEquals(XrShared.EYE_RES_PANEL, EyeRes.parse("default", "Quest 3").mode);
        assertEquals(XrShared.EYE_RES_RECOMMENDED, EyeRes.parse("default", "Quest 3S").mode);
        assertEquals(XrShared.EYE_RES_RECOMMENDED, EyeRes.parse(null, "Quest 2").mode);
    }

    @Test
    public void everyWayOfSayingItParses() {
        assertEquals(XrShared.EYE_RES_RECOMMENDED, EyeRes.parse("recommended", "Quest 3").mode);
        assertEquals(XrShared.EYE_RES_PANEL, EyeRes.parse("panel", "Quest 2").mode);
        assertEquals(XrShared.EYE_RES_MAX, EyeRes.parse("max", "Quest 3").mode);
        EyeRes.Choice c = EyeRes.parse("120%", "Quest 3");
        assertEquals(XrShared.EYE_RES_PERCENT, c.mode);
        assertEquals(120, c.value);
        c = EyeRes.parse("1.4x", "Quest 3");
        assertEquals(XrShared.EYE_RES_PERCENT, c.mode);
        assertEquals(140, c.value);
        c = EyeRes.parse(" 2400 ", "Quest 3");
        assertEquals(XrShared.EYE_RES_WIDTH, c.mode);
        assertEquals(2400, c.value);
        // A huge width is passed on, the native side holds it to the maximum
        assertEquals(9000, EyeRes.parse("9000", "Quest 3").value);
        assertEquals(XrShared.EYE_RES_PANEL, EyeRes.parse("rubbish", "Quest 3").mode);
        assertEquals(XrShared.EYE_RES_PANEL, EyeRes.parse("-5", "Quest 3").mode);
    }
}
