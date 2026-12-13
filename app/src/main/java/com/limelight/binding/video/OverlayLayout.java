package com.limelight.binding.video;

import java.util.ArrayList;
import java.util.List;

/**
 * Lays the stats out for the overlay layer so that every line is seen: a line
 * wider than the texture is wrapped at a comma or a space and carried on
 * indented under itself, and when the lines will not fit the texture's height
 * at the normal text size the size steps down until they do. The panel then
 * takes the width of its longest line and the height of its lines, so it
 * grows with what it has to say and shrinks again, never cutting one off.
 *
 * The overlay's typeface is monospace, so a line's width is its length times
 * one glyph's advance, which the caller measures once (advance over text
 * size) and hands in. Plain arithmetic, so the unit tests reach all of it.
 */
public final class OverlayLayout {

    /** What a wrapped line carries on with. */
    static final String CONTINUATION = "  ";
    /** Padding around the text, pixels. */
    static final int PAD = 8;
    /** Line height over text size. */
    static final float LINE_SPACING = 28.0f / 22.0f;
    /** The text size the panel is drawn at while everything fits. */
    public static final float TEXT_SIZE = 22.0f;
    /** The smallest it steps down to before giving up on the height. */
    static final float TEXT_SIZE_MIN = 12.0f;
    static final float TEXT_SIZE_STEP = 1.0f;
    /** The fewest columns a wrapped line is broken at, however small the texture. */
    static final int MIN_COLUMNS = 16;

    /** The lines as they are drawn, their text size and the pixels they take. */
    public static final class Result {
        public final List<String> lines;
        public final float textSize;
        public final float lineHeight;
        public final int width;
        public final int height;
        /** False only when even the smallest size runs past the texture's height. */
        public final boolean fits;

        Result(List<String> lines, float textSize, float lineHeight, int width, int height,
               boolean fits) {
            this.lines = lines;
            this.textSize = textSize;
            this.lineHeight = lineHeight;
            this.width = width;
            this.height = height;
            this.fits = fits;
        }

        /** The baseline of line i from the top of the panel. */
        public float baseline(int i) {
            return PAD + lineHeight * (i + 1) - (lineHeight - textSize) * 0.5f;
        }
    }

    private OverlayLayout() {
    }

    /**
     * One line broken into pieces of at most columns characters, at the last
     * ", " or " " that leaves the piece at least half full, else hard at the
     * column; each piece after the first starts with CONTINUATION.
     */
    static List<String> wrap(String line, int columns) {
        List<String> out = new ArrayList<>();
        int cols = Math.max(MIN_COLUMNS, columns);
        String rest = line;
        boolean first = true;
        while (true) {
            String lead = first ? "" : CONTINUATION;
            int room = cols - lead.length();
            if (rest.length() <= room) {
                out.add(lead + rest);
                return out;
            }
            int cut = -1;
            for (int i = room; i > room / 2; i--) {
                if (rest.charAt(i) == ' ' || (i > 0 && rest.charAt(i - 1) == ',')) {
                    cut = i;
                    break;
                }
            }
            if (cut <= 0) {
                cut = room;
            }
            out.add(lead + rest.substring(0, cut).replaceAll("\\s+$", ""));
            rest = rest.substring(cut).replaceAll("^\\s+", "");
            first = false;
            if (rest.isEmpty()) {
                return out;
            }
        }
    }

    /**
     * The stats text laid out into a texture of maxWidth x maxHeight pixels,
     * with advance the glyph advance over the text size. Empty lines are
     * kept, they part the decoder's block from the renderer's.
     */
    public static Result layout(String text, float advance, int maxWidth, int maxHeight) {
        String[] raw = text.split("\n", -1);
        // A trailing newline is not a line
        int count = raw.length;
        while (count > 0 && raw[count - 1].isEmpty()) {
            count--;
        }
        Result last = null;
        for (float size = TEXT_SIZE; size >= TEXT_SIZE_MIN - 1e-3f; size -= TEXT_SIZE_STEP) {
            float glyph = advance * size;
            int columns = (int)((maxWidth - 2 * PAD) / glyph);
            List<String> lines = new ArrayList<>();
            for (int i = 0; i < count; i++) {
                lines.addAll(wrap(raw[i], columns));
            }
            int longest = 0;
            for (String l : lines) {
                longest = Math.max(longest, l.length());
            }
            float lineHeight = size * LINE_SPACING;
            int width = Math.min(maxWidth, (int)Math.ceil(longest * glyph) + 2 * PAD);
            int height = (int)Math.ceil(lines.size() * lineHeight) + 2 * PAD;
            boolean fits = height <= maxHeight;
            last = new Result(lines, size, lineHeight, Math.max(2 * PAD + 1, width),
                    Math.min(maxHeight, height), fits);
            if (fits) {
                return last;
            }
        }
        return last;
    }
}
