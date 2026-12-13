package com.limelight.preferences;

import android.content.SharedPreferences;

import com.limelight.binding.video.DepthDetail;
import com.limelight.binding.video.XrCrop;

import org.junit.Test;

import java.util.HashMap;
import java.util.Map;
import java.util.Set;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

/** The tuning settings: the boundary in passthrough, ZipDepth's detail and the picture's crop. */
public class TuningPrefsTest {

    @Test
    public void keysAndStartingPoints() {
        assertEquals("checkbox_vr_hide_boundary", PreferenceConfiguration.VR_HIDE_BOUNDARY_PREF_STRING);
        assertTrue(PreferenceConfiguration.DEFAULT_VR_HIDE_BOUNDARY);
        assertEquals("list_vr_depth_detail", PreferenceConfiguration.VR_DEPTH_DETAIL_PREF_STRING);
        assertEquals(DepthDetail.AUTO,
                DepthDetail.parse(PreferenceConfiguration.DEFAULT_VR_DEPTH_DETAIL));
        assertEquals("list_vr_crop", PreferenceConfiguration.VR_CROP_PREF_STRING);
        assertEquals(XrCrop.OFF, XrCrop.parse(PreferenceConfiguration.DEFAULT_VR_CROP));
    }

    @Test
    public void theCustomCropReadsInPercentHeldInRange() {
        FakePrefs prefs = new FakePrefs();
        assertArrayEquals(new int[] { 0, 0, 0, 0 }, PreferenceConfiguration.readCropCustom(prefs));
        prefs.putInt(PreferenceConfiguration.VR_CROP_EDGE_PREF_STRINGS[0], 12);
        prefs.putInt(PreferenceConfiguration.VR_CROP_EDGE_PREF_STRINGS[1], -3);
        prefs.putInt(PreferenceConfiguration.VR_CROP_EDGE_PREF_STRINGS[2], 90);
        prefs.putInt(PreferenceConfiguration.VR_CROP_EDGE_PREF_STRINGS[3], 7);
        assertArrayEquals(new int[] { 12, 0, XrCrop.CUSTOM_MAX_PERCENT, 7 },
                PreferenceConfiguration.readCropCustom(prefs));
        assertEquals("seekbar_vr_crop_bottom", PreferenceConfiguration.VR_CROP_EDGE_PREF_STRINGS[3]);
    }

    private static final class FakePrefs implements SharedPreferences, SharedPreferences.Editor {
        final Map<String, Object> values = new HashMap<>();

        @Override public Map<String, ?> getAll() { return values; }
        @Override public String getString(String key, String def) {
            return values.containsKey(key) ? (String)values.get(key) : def;
        }
        @Override public Set<String> getStringSet(String key, Set<String> def) { return def; }
        @Override public int getInt(String key, int def) {
            return values.containsKey(key) ? (Integer)values.get(key) : def;
        }
        @Override public long getLong(String key, long def) { return def; }
        @Override public float getFloat(String key, float def) { return def; }
        @Override public boolean getBoolean(String key, boolean def) {
            return values.containsKey(key) ? (Boolean)values.get(key) : def;
        }
        @Override public boolean contains(String key) { return values.containsKey(key); }
        @Override public Editor edit() { return this; }
        @Override public void registerOnSharedPreferenceChangeListener(
                OnSharedPreferenceChangeListener listener) { }
        @Override public void unregisterOnSharedPreferenceChangeListener(
                OnSharedPreferenceChangeListener listener) { }

        @Override public Editor putString(String key, String value) {
            values.put(key, value);
            return this;
        }
        @Override public Editor putStringSet(String key, Set<String> value) { return this; }
        @Override public Editor putInt(String key, int value) {
            values.put(key, value);
            return this;
        }
        @Override public Editor putLong(String key, long value) { return this; }
        @Override public Editor putFloat(String key, float value) { return this; }
        @Override public Editor putBoolean(String key, boolean value) {
            values.put(key, value);
            return this;
        }
        @Override public Editor remove(String key) {
            values.remove(key);
            return this;
        }
        @Override public Editor clear() {
            values.clear();
            return this;
        }
        @Override public boolean commit() { return true; }
        @Override public void apply() { }
    }
}
