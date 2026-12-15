package com.limelight.binding.video;

import org.junit.Test;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

/** The keyboard's stored placement: round trips, and junk reads as nothing. */
public class KbPlacePrefsTest {

    @Test
    public void theSlotsAreWhereTheNativeSideWritesThem() {
        assertEquals(19, XrShared.KB_PLACE_VALUES);
        assertEquals(XrShared.IN_KB_PLACE_DIRTY + 1, XrShared.IN_KB_PLACE);
        assertEquals(XrShared.IN_KB_PLACE + XrShared.KB_PLACE_VALUES, XrShared.IN_PANEL_PLACE_DIRTY);
        // Round 9: the settings panel's and the stats' placement, then the help
        assertEquals(XrShared.IN_PANEL_PLACE_DIRTY + 1, XrShared.IN_PANEL_PLACE);
        assertEquals(XrShared.IN_PANEL_PLACE + 2 * XrShared.KB_PLACE_VALUES, XrShared.IN_HELP);
        assertEquals(XrShared.IN_HELP + 1, XrShared.IN_SLOTS);
    }

    @Test
    public void roundTrips() {
        float[] v = new float[XrShared.KB_PLACE_VALUES];
        v[0] = 1;
        v[1] = 1;
        v[2] = 0.1f;
        v[3] = -0.75f;
        v[8] = 1;
        v[9] = 1.4f;
        v[10] = 1;
        v[17] = 1;
        v[18] = 0.9f;
        float[] back = KbPlacePrefs.parse(KbPlacePrefs.format(v));
        assertArrayEquals(v, back, 1e-5f);
        assertTrue(KbPlacePrefs.isFree(back));
        v[0] = 0;
        assertFalse(KbPlacePrefs.isFree(v));
    }

    @Test
    public void junkIsNothing() {
        assertNull(KbPlacePrefs.parse(null));
        assertNull(KbPlacePrefs.parse("1,2,3"));
        assertNull(KbPlacePrefs.parse("a,b,c,d,e,f,g,h,i,j,k,l,m,n,o,p,q,r,s"));
        assertNull(KbPlacePrefs.parse("NaN,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0"));
    }
}
