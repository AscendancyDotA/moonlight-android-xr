package com.limelight.binding.video;

import static com.limelight.binding.video.XrShared.*;

import java.util.ArrayList;
import java.util.List;

/**
 * Round 9: the Diorama tab's pages and the help sheet drawn through the
 * keyboard's Painter, so the headset (Canvas) and the desktop preview
 * (tools/round9/PanelPreview.java, Java2D) draw exactly the same art. The
 * page: the page switch with its five cells, each value's label and track
 * (or the Presets page's rows of cells), and the A/B and reset buttons. The
 * strip over it: each value and its thumb, and a veil over every row whose
 * value waits on another (tuneLive), label and all. The help sheet: a title
 * and the text wrapped to the sheet.
 */
final class XrPageArt {

    static final int PANEL = 0xF0141416;
    static final int CELL = 0x28FFFFFF;
    static final int CELL_EDGE = 0x50FFFFFF;
    static final int TRACK = 0x66FFFFFF;
    static final int WHITE = 0xFFFFFFFF;
    static final int DIM = 0x70FFFFFF;
    // Over a greyed row: the panel's own colour, most of the way
    static final int VEIL = 0xC8141416;

    private XrPageArt() {
    }

    static float rowY(int row) {
        return (COG_DIO_ROW_V0 + row * COG_DIO_ROW_STEP) * COG_TEX_H;
    }

    /** The static art of a page under the tab bar, which the caller drew. */
    static void drawPage(XrKeyboardArt.Painter p, int page, boolean live) {
        float cellHalf = COG_DIO_CELL_HALF * COG_TEX_H;
        float x0 = 0.06f * COG_TEX_W;
        p.text("Page", x0, rowY(0), 19.0f, WHITE, -1, false);
        cells(p, Tune.PAGE_CELLS, rowY(0), cellHalf, true, 16.0f);
        if (page == TUNE_PAGE_PRESETS) {
            String[] slots = new String[TUNE_SLOTS];
            for (int i = 0; i < TUNE_SLOTS; i++) {
                slots[i] = Integer.toString(i + 1);
            }
            p.text("Built in", x0, rowY(COG_PRESET_ROW_BUILTIN), 19.0f, WHITE, -1, false);
            cells(p, TunePresets.NAMES, rowY(COG_PRESET_ROW_BUILTIN), cellHalf, true, 16.0f);
            p.text("Load slot", x0, rowY(COG_PRESET_ROW_LOAD), 19.0f, WHITE, -1, false);
            cells(p, slots, rowY(COG_PRESET_ROW_LOAD), cellHalf, true, 18.0f);
            p.text("Save to slot", x0, rowY(COG_PRESET_ROW_SAVE), 19.0f, WHITE, -1, false);
            cells(p, slots, rowY(COG_PRESET_ROW_SAVE), cellHalf, true, 18.0f);
            float y = rowY(COG_PRESET_ROWS + 1);
            p.text("Built in: every page from its defaults (round 11's best), then the set's own.",
                    COG_TEX_W * 0.5f, y, 15.0f, DIM, 0, false);
            p.text("Slots keep every value as it stands; the view stays the 3D tab's.",
                    COG_TEX_W * 0.5f, y + 22.0f, 15.0f, DIM, 0, false);
            p.text("Hover any row for its help.", COG_TEX_W * 0.5f, y + 44.0f, 15.0f, DIM, 0,
                    false);
            button(p, COG_PAGE_RESET_L, COG_PAGE_RESET_R, "Reset all pages");
            return;
        }
        int rows = Tune.pageRows(page);
        for (int row = 0; row < rows; row++) {
            int id = Tune.idAt(page, row);
            float y = rowY(row + 1);
            p.text(Tune.LABELS[id], x0, y, 19.0f, live ? WHITE : 0x30FFFFFF, -1, false);
            p.roundRect(COG_RUN_L * COG_TEX_W, y - 2.5f, COG_RUN_R * COG_TEX_W, y + 2.5f, 2.5f,
                    live ? TRACK : 0x30FFFFFF, 0, 0.0f);
            chevrons(p, y, live, cellHalf);
            float t = (Tune.def(id) - Tune.min(id)) / (float)(Tune.max(id) - Tune.min(id));
            float markX = (COG_RUN_L + t * (COG_RUN_R - COG_RUN_L)) * COG_TEX_W;
            p.roundRect(markX - 2.0f, y - cellHalf, markX + 2.0f, y + cellHalf, 0.0f, 0xCCFFFFFF,
                    0, 0.0f);
        }
        p.text(live ? Tune.PAGES[page] + " \u2013 ticks mark the defaults, hover for help"
                        : "Needs the depth model (3D settings)",
                COG_TEX_W * 0.5f, (COG_RESET_T - 0.022f) * COG_TEX_H, 15.0f, DIM, 0, false);
        button(p, COG_AB_L, COG_AB_R, Tune.AB);
        button(p, COG_PAGE_RESET_L, COG_PAGE_RESET_R, "Reset this page");
    }

    static void button(XrKeyboardArt.Painter p, float l, float r, String word) {
        float t = COG_RESET_T * COG_TEX_H;
        float b = COG_RESET_B * COG_TEX_H;
        p.roundRect(l * COG_TEX_W, t, r * COG_TEX_W, b, 14.0f, 0x00000000, 0xEEFFFFFF, 4.0f);
        p.text(word, (l + r) * 0.5f * COG_TEX_W, (t + b) * 0.5f, 19.0f, WHITE, 0, false);
    }

    static void cells(XrKeyboardArt.Painter p, String[] names, float y, float cellHalf, boolean live,
                      float size) {
        float l = COG_TRACK_L * COG_TEX_W;
        float r = COG_TRACK_R * COG_TEX_W;
        float span = (r - l) / names.length;
        for (int i = 0; i < names.length; i++) {
            float bl = l + i * span + 3.0f;
            float br = l + (i + 1) * span - 3.0f;
            p.roundRect(bl, y - cellHalf, br, y + cellHalf, 10.0f, live ? CELL : 0x10FFFFFF,
                    live ? CELL_EDGE : 0x20FFFFFF, 2.0f);
            p.text(names[i], (bl + br) * 0.5f, y, size, live ? WHITE : 0x30FFFFFF, 0, false);
        }
    }

    static void chevrons(XrKeyboardArt.Painter p, float y, boolean live, float cellHalf) {
        float width = COG_CHEVRON_W * COG_TEX_W;
        float[] lefts = { COG_TRACK_L * COG_TEX_W, COG_TRACK_R * COG_TEX_W - width };
        for (int side = 0; side < 2; side++) {
            float l = lefts[side];
            p.roundRect(l, y - cellHalf, l + width, y + cellHalf, 8.0f, live ? CELL : 0x10FFFFFF,
                    live ? CELL_EDGE : 0x20FFFFFF, 2.0f);
            float dir = side == 0 ? -1.0f : 1.0f;
            float cx = l + width * 0.5f;
            float reach = width * 0.16f;
            float rise = cellHalf * 0.42f;
            p.polygon(new float[] { cx - dir * reach, y - rise, cx + dir * reach, y,
                                    cx - dir * reach, y + rise, cx - dir * reach * 0.4f, y },
                      1.0f, live ? 0xEBFFFFFF : 0x30FFFFFF, 0, 0.0f);
        }
    }

    /**
     * The strip over a page, COG_TUNE_TEX_W wide from the panel's left edge
     * and COG_TUNE_TEX_H down from COG_READOUT_T: values in IN_READOUT order
     * (READOUT_TUNE plus the page, the live rows' bits, then a value a row).
     */
    static void drawStrip(XrKeyboardArt.Painter p, int[] values) {
        int page = values[0] - READOUT_TUNE;
        if (page == TUNE_PAGE_PRESETS) {
            // Round 11: which built in set is in force, from Java's
            // TunePresets.active in the first row's place
            drawActivePreset(p, values.length > 2 ? values[2] : -1);
            return;
        }
        int live = values.length > 1 ? values[1] : -1;
        int rows = Tune.pageRows(page);
        float top = COG_READOUT_T * COG_TEX_H;
        float valueRight = (COG_READOUT_L * COG_TEX_W) + COG_READOUT_TEX_W - 8.0f;
        float r = COG_DIO_ROW_HALF * 0.85f * COG_TEX_H;
        for (int i = 0; i < rows && i + 2 < values.length; i++) {
            int id = Tune.idAt(page, i);
            int units = values[i + 2];
            float y = rowY(i + 1) - top;
            boolean on = live < 0 || (live & (1 << (i + 1))) != 0;
            if (!on) {
                // Greyed, label and track, with the value still said dimly
                float half = COG_DIO_ROW_HALF * COG_TEX_H;
                p.roundRect(0.03f * COG_TEX_W, y - half, 0.97f * COG_TEX_W, y + half, 6.0f, VEIL,
                        0, 0.0f);
                p.text(Tune.format(id, units), valueRight, y, 17.0f, 0x50FFFFFF, 1, false);
                continue;
            }
            p.text(Tune.format(id, units), valueRight, y, 18.0f, 0xC0FFFFFF, 1, false);
            float t = (Tune.clamp(id, units) - Tune.min(id)) / (float)(Tune.max(id) - Tune.min(id));
            float x = (COG_RUN_L + t * (COG_RUN_R - COG_RUN_L)) * COG_TEX_W;
            p.roundRect(x - r, y - r, x + r, y + r, r, 0xF2FFFFFF, 0x60000000, 2.0f);
        }
    }

    /**
     * Round 11: on the Presets page's strip, a ring round the built in set
     * in force and the Active line under the rows; nothing for a negative
     * value (not known yet).
     */
    static void drawActivePreset(XrKeyboardArt.Painter p, int active) {
        if (active < 0) {
            return;
        }
        float top = COG_READOUT_T * COG_TEX_H;
        float cellHalf = COG_DIO_CELL_HALF * COG_TEX_H;
        if (active < TUNE_BUILTINS) {
            float l = COG_TRACK_L * COG_TEX_W;
            float span = (COG_TRACK_R * COG_TEX_W - l) / TUNE_BUILTINS;
            float y = rowY(COG_PRESET_ROW_BUILTIN) - top;
            p.roundRect(l + active * span + 1.0f, y - cellHalf - 2.0f, l + (active + 1) * span - 1.0f,
                    y + cellHalf + 2.0f, 11.0f, 0x00000000, 0xFF7FD4FF, 3.0f);
        }
        p.text(TunePresets.activeLine(active), COG_TEX_W * 0.5f,
                rowY(COG_PRESET_ROWS) - top, 17.0f, active < TUNE_BUILTINS ? 0xFF7FD4FF : 0xC0FFFFFF, 0,
                false);
    }

    /** The help sheet, HELP_TEX_W by HELP_TEX_H. */
    static void drawHelp(XrKeyboardArt.Painter p, String title, String body) {
        p.roundRect(1.0f, 1.0f, HELP_TEX_W - 1.0f, HELP_TEX_H - 1.0f, 26.0f, 0xF2181A20,
                0x60FFFFFF, 2.0f);
        float x = 26.0f;
        float maxW = HELP_TEX_W - 2.0f * x;
        p.text(title, x, 38.0f, 26.0f, WHITE, -1, true);
        p.roundRect(x, 58.0f, HELP_TEX_W - x, 60.0f, 0.0f, 0x40FFFFFF, 0, 0.0f);
        float size = 20.0f;
        List<String> lines = wrap(p, body, maxW, size);
        // Smaller type rather than a cut when the text runs long
        while (lines.size() * size * 1.3f > HELP_TEX_H - 84.0f && size > 14.0f) {
            size -= 1.0f;
            lines = wrap(p, body, maxW, size);
        }
        float y = 84.0f + size * 0.5f;
        for (String line : lines) {
            if (y > HELP_TEX_H - 12.0f) {
                break;
            }
            p.text(line, x, y, size, 0xE6FFFFFF, -1, false);
            y += size * 1.3f;
        }
    }

    /** Words onto lines no wider than maxW; a newline in the text starts a new one. */
    static List<String> wrap(XrKeyboardArt.Painter p, String body, float maxW, float size) {
        List<String> out = new ArrayList<>();
        for (String para : body.split("\n")) {
            StringBuilder line = new StringBuilder();
            for (String word : para.trim().split(" +")) {
                if (word.isEmpty()) {
                    continue;
                }
                String next = line.length() == 0 ? word : line + " " + word;
                if (line.length() > 0 && p.textWidth(next, size, false) > maxW) {
                    out.add(line.toString());
                    line = new StringBuilder(word);
                }
                else {
                    line = new StringBuilder(next);
                }
            }
            out.add(line.toString());
        }
        return out;
    }
}
