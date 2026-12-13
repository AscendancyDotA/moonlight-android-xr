package com.limelight.binding.video;

import java.util.Locale;

/**
 * The keyboard's placement as the native side hands it out when it changes
 * (IN_KB_PLACE, KB_PLACE_VALUES floats: on the picture or free, the tethered
 * offset and scale, the free pose and width), kept in one preference as
 * comma separated numbers and handed back at the next session's start.
 */
public final class KbPlacePrefs {

    public static final String PREF = "vr_kb_place";

    private KbPlacePrefs() {
    }

    public static String format(float[] values) {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < XrShared.KB_PLACE_VALUES && i < values.length; i++) {
            if (i > 0) {
                sb.append(',');
            }
            sb.append(String.format(Locale.US, "%.5f", values[i]));
        }
        return sb.toString();
    }

    /** The stored values back, or null for nothing stored or anything not ours. */
    public static float[] parse(String stored) {
        if (stored == null) {
            return null;
        }
        String[] parts = stored.split(",");
        if (parts.length != XrShared.KB_PLACE_VALUES) {
            return null;
        }
        float[] out = new float[parts.length];
        try {
            for (int i = 0; i < parts.length; i++) {
                out[i] = Float.parseFloat(parts[i]);
                if (Float.isNaN(out[i]) || Float.isInfinite(out[i])) {
                    return null;
                }
            }
        } catch (NumberFormatException e) {
            return null;
        }
        return out;
    }

    /** Whether the stored placement is the free one, for the log. */
    public static boolean isFree(float[] values) {
        return values != null && values.length > 0 && values[0] > 0.5f;
    }
}
