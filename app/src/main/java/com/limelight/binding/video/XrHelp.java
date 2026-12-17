package com.limelight.binding.video;

import static com.limelight.binding.video.XrShared.*;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.PorterDuff;

import com.limelight.R;

import java.lang.reflect.Field;
import java.nio.ByteBuffer;

/**
 * Round 9's hover help: which help a row of the settings panel has (IN_HELP:
 * face * HELP_FACE_STRIDE + row, HELP_ROW_BUTTON and one past it for the
 * buttons under the rows), and the sheet it is drawn on. The texts are
 * string resources in res/values/xr_help.xml with a German translation in
 * values-de; every other language reads the English. Each is a title line,
 * then what the value does, its usual values and what it works with.
 */
final class XrHelp {

    /** A title and a text. */
    static final class Text {
        final String title;
        final String body;

        Text(String title, String body) {
            this.title = title;
            this.body = body;
        }
    }

    // The faces past the tabs (xr_layout.h): the Room tab in the Screen
    // tab's place, then the Diorama tab's pages after its first
    static final int FACE_ROOM = COG_TAB_COUNT;

    // The Diorama tab's values' help keys, by TUNE_ id
    private static final String[] TUNE_KEYS = {
        "view", "grid", "relief", "plane", "cut", "curve", "backdrop", "box", "box_width",
        "sharpen", "resolution", "flatten", "temporal", "range", "still", "freeze", "median",
        "bilateral", "edge_aa", "dilation", "holes", "merge", "range_mode", "fg_scale",
        "range_window", "fixed_gain", "fixed_tau", "relief_cap", "metric_scale", "cap_m", "knee",
        "real_cm", "flat", "steady", "steady_speed", "deadband", "motion_pass", "cut_hold",
        "mesh_ramp", "screen_ramp", "range_lock", "projection", "persp", "fov", "persp_size",
        "depth_ratio", "anchor", "input_hold", "grid_filter", "distance", "true_scale",
        "dist_follow", "ui_place", "pointer_dist", "gauge", "pulse_test"
    };

    private XrHelp() {
    }

    /** The Diorama tab's page a face is, -1 for another tab. */
    static int dioPage(int face) {
        if (face == COG_TAB_DIORAMA) {
            return 0;
        }
        return face > FACE_ROOM && face <= FACE_ROOM + TUNE_PAGE_PRESETS ? face - FACE_ROOM : -1;
    }

    /** The resource name of a help id's text, null where there is none. */
    static String key(int id) {
        if (id < 0) {
            return null;
        }
        int face = id / HELP_FACE_STRIDE;
        int row = id % HELP_FACE_STRIDE;
        int page = dioPage(face);
        if (row >= HELP_ROW_BUTTON) {
            boolean right = row > HELP_ROW_BUTTON;
            if (page == TUNE_PAGE_PRESETS) {
                return "xr_help_reset_all";
            }
            if (page >= 0) {
                return right ? "xr_help_page_reset" : "xr_help_ab";
            }
            switch (face) {
                case COG_TAB_SCREEN: return "xr_help_reset_screen";
                case COG_TAB_DISPLAY: return "xr_help_reset_display";
                case COG_TAB_3D: return "xr_help_reset_3d";
                case COG_TAB_PICTURE: return "xr_help_reset_picture";
                case FACE_ROOM: return "xr_help_reset_room";
                default: return null;
            }
        }
        if (page >= 0) {
            if (row == COG_DIO_ROW_PAGE) {
                return "xr_help_dio_page";
            }
            if (page == TUNE_PAGE_PRESETS) {
                return row == COG_PRESET_ROW_BUILTIN ? "xr_help_preset_builtin"
                        : row == COG_PRESET_ROW_LOAD ? "xr_help_preset_load"
                        : row == COG_PRESET_ROW_SAVE ? "xr_help_preset_save" : null;
            }
            int tune = Tune.idAt(page, row - 1);
            return tune >= 0 && tune < TUNE_KEYS.length ? "xr_help_tune_" + TUNE_KEYS[tune] : null;
        }
        switch (face) {
            case COG_TAB_SCREEN: return "xr_help_screen_" + row;
            case COG_TAB_DISPLAY: return "xr_help_display_" + row;
            case COG_TAB_3D: return "xr_help_3d_" + row;
            case COG_TAB_PICTURE: return "xr_help_picture_" + row;
            case FACE_ROOM: return "xr_help_room_" + row;
            default: return null;
        }
    }

    /**
     * The help's string resource id, 0 where there is none. Looked up by name
     * through the resources first: R8 strips the R.string fields no code
     * names (the debug build is minified too), so in round 9's first test the
     * field lookup below found none of them and no help ever showed. The
     * field lookup stays for the desktop unit tests, which have no context.
     */
    static int resId(Context context, String key) {
        if (key == null) {
            return 0;
        }
        if (context != null) {
            int id = context.getResources().getIdentifier(key, "string",
                    context.getPackageName());
            if (id != 0) {
                return id;
            }
        }
        return resId(key);
    }

    static int resId(String key) {
        if (key == null) {
            return 0;
        }
        try {
            Field f = R.string.class.getField(key);
            return f.getInt(null);
        }
        catch (ReflectiveOperationException e) {
            return 0;
        }
    }

    /** A title line, then the text. */
    static Text split(String raw) {
        int nl = raw.indexOf('\n');
        return nl < 0 ? new Text(raw.trim(), "")
                : new Text(raw.substring(0, nl).trim(), raw.substring(nl + 1).trim());
    }

    static Text forId(Context context, int id, int[] tune) {
        int res = resId(context, key(id));
        if (res == 0) {
            return null;
        }
        return split(context.getString(res));
    }

    /** The sheet, drawn into one bitmap and buffer reused for every row. */
    static final class Sheet {
        private final Bitmap bitmap = Bitmap.createBitmap(HELP_TEX_W, HELP_TEX_H,
                Bitmap.Config.ARGB_8888);
        private final Canvas canvas = new Canvas(bitmap);
        private final ByteBuffer pixels = ByteBuffer.allocateDirect(HELP_TEX_W * HELP_TEX_H * 4);

        ByteBuffer draw(Text text) {
            canvas.drawColor(0, PorterDuff.Mode.CLEAR);
            XrPageArt.drawHelp(new XrPanels.CanvasPainter(canvas), text.title, text.body);
            pixels.rewind();
            bitmap.copyPixelsToBuffer(pixels);
            pixels.rewind();
            return pixels;
        }
    }
}
