package com.limelight.binding.video;

import java.awt.BasicStroke;
import java.awt.Font;
import java.awt.FontMetrics;
import java.awt.Graphics2D;
import java.awt.RenderingHints;
import java.awt.geom.Path2D;
import java.awt.geom.RoundRectangle2D;
import java.awt.image.BufferedImage;
import java.awt.Color;
import java.awt.Graphics2D;
import java.awt.image.BufferedImage;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

import javax.imageio.ImageIO;

/**
 * Round 9: the Diorama tab's new pages and the hover help, drawn with the
 * desktop JDK through the app's own XrPageArt (the headset draws the same
 * calls on a Canvas). A page is the panel's art with the value strip over it,
 * as the compositor stacks the two layers; the tab bar is only sketched.
 *
 *     tools/round9/preview.sh [out-dir]
 * The live masks (a bit a row) come as args 3..6 from live.c.
 */
public final class PanelPreview {

    static final class AwtPainter implements XrKeyboardArt.Painter {
        final Graphics2D g;

        AwtPainter(Graphics2D g) {
            this.g = g;
            g.setRenderingHint(RenderingHints.KEY_ANTIALIASING, RenderingHints.VALUE_ANTIALIAS_ON);
            g.setRenderingHint(RenderingHints.KEY_TEXT_ANTIALIASING,
                    RenderingHints.VALUE_TEXT_ANTIALIAS_ON);
            g.setRenderingHint(RenderingHints.KEY_FRACTIONALMETRICS,
                    RenderingHints.VALUE_FRACTIONALMETRICS_ON);
        }

        static Color color(int argb) {
            return new Color(argb, true);
        }

        @Override
        public void roundRect(float l, float t, float r, float b, float radius, int fill,
                              int stroke, float strokeWidth) {
            RoundRectangle2D.Float box =
                    new RoundRectangle2D.Float(l, t, r - l, b - t, radius * 2, radius * 2);
            g.setColor(color(fill));
            g.fill(box);
            if (strokeWidth > 0) {
                g.setColor(color(stroke));
                g.setStroke(new BasicStroke(strokeWidth));
                g.draw(box);
            }
        }

        @Override
        public void polygon(float[] xy, float radius, int fill, int stroke, float strokeWidth) {
            Path2D.Float path = new Path2D.Float();
            path.moveTo(xy[0], xy[1]);
            for (int i = 2; i < xy.length; i += 2) {
                path.lineTo(xy[i], xy[i + 1]);
            }
            path.closePath();
            g.setColor(color(fill));
            g.fill(path);
            if (strokeWidth > 0) {
                g.setColor(color(stroke));
                g.setStroke(new BasicStroke(strokeWidth, BasicStroke.CAP_ROUND,
                        BasicStroke.JOIN_ROUND));
                g.draw(path);
            }
        }

        Font font(float size, boolean bold) {
            return new Font("Segoe UI", bold ? Font.BOLD : Font.PLAIN, 1).deriveFont(size);
        }

        @Override
        public void text(String s, float x, float cy, float size, int color, int align,
                         boolean bold) {
            g.setFont(font(size, bold));
            FontMetrics m = g.getFontMetrics();
            float w = m.stringWidth(s);
            float left = align < 0 ? x : align > 0 ? x - w : x - w / 2;
            g.setColor(color(color));
            g.drawString(s, left, cy + (m.getAscent() - m.getDescent()) / 2.0f);
        }

        @Override
        public float textWidth(String s, float size, boolean bold) {
            g.setFont(font(size, bold));
            return g.getFontMetrics().stringWidth(s);
        }
    }


    static BufferedImage panel(int page, int[] tune, int liveMask, String title) {
        int w = XrShared.COG_TEX_W;
        int h = XrShared.COG_TEX_H;
        BufferedImage image = new BufferedImage(w, h, BufferedImage.TYPE_INT_ARGB);
        Graphics2D g = image.createGraphics();
        AwtPainter p = new AwtPainter(g);
        p.roundRect(0, 0, w, h, 28.0f, 0xF0141416, 0, 0.0f);
        // The tab bar, sketched
        String[] tabs = { "Screen", "Display", "3D", "Diorama", "Picture", "About" };
        float tl = 0.04f * w;
        float tw = (0.92f * w) / tabs.length;
        for (int i = 0; i < tabs.length; i++) {
            boolean on = i == 3;
            p.roundRect(tl + i * tw + 3, 0.035f * h, tl + (i + 1) * tw - 3, 0.105f * h, 12.0f,
                    on ? 0xFFFFFFFF : 0x28FFFFFF, 0, 0.0f);
            p.text(tabs[i], tl + (i + 0.5f) * tw, 0.07f * h, 18.0f, on ? 0xFF141416 : 0xFFFFFFFF,
                    0, false);
        }
        p.text(title, w * 0.5f, 0.135f * h, 15.0f, 0x90FFFFFF, 0, false);
        XrPageArt.drawPage(p, page, true);
        // The strip: values in IN_READOUT order, the live bits from tuneLive
        if (page == XrShared.TUNE_PAGE_PRESETS) {
            // Round 11: the ring and the Active line, as XrRenderer hands them
            int[] values = new int[2 + XrShared.TUNE_PAGE_ROWS];
            java.util.Arrays.fill(values, -1);
            values[0] = XrShared.READOUT_TUNE + page;
            values[2] = TunePresets.active(tune);
            BufferedImage strip = new BufferedImage(XrShared.COG_TUNE_TEX_W,
                    XrShared.COG_TUNE_TEX_H, BufferedImage.TYPE_INT_ARGB);
            Graphics2D sg = strip.createGraphics();
            XrPageArt.drawStrip(new AwtPainter(sg), values);
            sg.dispose();
            g.drawImage(strip, (int)(XrShared.COG_TUNE_L * w), (int)(XrShared.COG_READOUT_T * h),
                    null);
        }
        else {
            int rows = Tune.pageRows(page);
            int[] values = new int[2 + XrShared.TUNE_PAGE_ROWS];
            values[0] = XrShared.READOUT_TUNE + page;
            int live = 0;
            for (int r = 0; r < rows; r++) {
                int id = Tune.idAt(page, r);
                values[2 + r] = tune[id];
                // Which rows are live comes from the C tuneLive (tools/round9/live.c),
                // the same function the headset asks
                if ((liveMask & (1 << r)) != 0) {
                    live |= 1 << (r + 1);
                }
            }
            values[1] = live;
            BufferedImage strip = new BufferedImage(XrShared.COG_TUNE_TEX_W,
                    XrShared.COG_TUNE_TEX_H, BufferedImage.TYPE_INT_ARGB);
            Graphics2D sg = strip.createGraphics();
            XrPageArt.drawStrip(new AwtPainter(sg), values);
            sg.dispose();
            g.drawImage(strip, (int)(XrShared.COG_TUNE_L * w), (int)(XrShared.COG_READOUT_T * h),
                    null);
        }
        g.dispose();
        return image;
    }

    static String helpText(String dir, String key) throws Exception {
        String xml = new String(Files.readAllBytes(new File(dir, "xr_help.xml").toPath()),
                StandardCharsets.UTF_8);
        Matcher m = Pattern.compile("<string name=\"" + key + "\">([^<]*)</string>").matcher(xml);
        if (!m.find()) {
            throw new IllegalArgumentException(key);
        }
        return m.group(1).replace("\\'", "'").replace("\\\"", "\"").replace("&amp;", "&");
    }

    static BufferedImage help(String raw) {
        String[] parts = raw.split("\\\\n", 2);
        BufferedImage image = new BufferedImage(XrShared.HELP_TEX_W, XrShared.HELP_TEX_H,
                BufferedImage.TYPE_INT_ARGB);
        Graphics2D g = image.createGraphics();
        g.setColor(new Color(0x30, 0x34, 0x3c));
        g.fillRect(0, 0, image.getWidth(), image.getHeight());
        XrPageArt.drawHelp(new AwtPainter(g), parts[0],
                parts.length > 1 ? parts[1].replace("\\n", "\n") : "");
        g.dispose();
        return image;
    }

    public static void main(String[] args) throws Exception {
        File out = new File(args[0]);
        File res = new File(args[1]);
        out.mkdirs();
        int[] t = Tune.defaults();
        int m0 = Integer.parseInt(args[2]);
        int m1 = Integer.parseInt(args[3]);
        int m2 = Integer.parseInt(args[4]);
        ImageIO.write(panel(3, t, m0, "Steady page, defaults, Diorama view"), "png",
                new File(out, "page_steady.png"));
        int[] off = t.clone();
        off[XrShared.TUNE_STEADY] = 0;
        ImageIO.write(panel(3, off, m1, "Steady page, filter off, Screen view: rows that wait greyed"),
                "png", new File(out, "page_steady_greyed.png"));
        int[] fixed = t.clone();
        fixed[XrShared.TUNE_RANGE_MODE] = XrShared.RANGE_MODE_FIXED;
        ImageIO.write(panel(2, fixed, m2, "Range page, Fixed scale: the other modes' rows greyed"),
                "png", new File(out, "page_range_fixed.png"));
        ImageIO.write(panel(XrShared.TUNE_PAGE_PRESETS, t, 0, "Presets page"), "png",
                new File(out, "page_presets.png"));
        // Round 11: Bestes in force, and a moved value (custom)
        ImageIO.write(panel(XrShared.TUNE_PAGE_PRESETS,
                TunePresets.builtin(XrShared.TUNE_BUILTIN_BEST, null), 0, "Presets page, Bestes in force"),
                "png", new File(out, "page_presets_best.png"));
        int[] custom = TunePresets.builtin(XrShared.TUNE_BUILTIN_DIO_LARGE, null);
        custom[XrShared.TUNE_STEADY] = 80;
        ImageIO.write(panel(XrShared.TUNE_PAGE_PRESETS, custom, 0, "Presets page, a value moved"),
                "png", new File(out, "page_presets_custom.png"));
        ImageIO.write(help(helpText(new File(res, "values-de").getPath(), "xr_help_preset_builtin")),
                "png", new File(out, "help_preset_builtin_de.png"));
        ImageIO.write(help(helpText(new File(res, "values").getPath(), "xr_help_preset_builtin")),
                "png", new File(out, "help_preset_builtin_en.png"));
        if (args.length > 6) {
            // Round 10: the World page
            ImageIO.write(panel(4, t, Integer.parseInt(args[5]), "World page, defaults, Diorama view"),
                    "png", new File(out, "page_world.png"));
            int[] rel = t.clone();
            rel[XrShared.TUNE_RANGE_MODE] = XrShared.RANGE_MODE_NORMALIZED;
            rel[XrShared.TUNE_PROJECTION] = XrShared.DIORAMA_PROJ_RELIEF;
            ImageIO.write(panel(4, rel, Integer.parseInt(args[6]),
                    "World page, Relief + Normalized: perspective rows and anchor greyed"), "png",
                    new File(out, "page_world_greyed.png"));
            ImageIO.write(help(helpText(new File(res, "values-de").getPath(), "xr_help_tune_anchor")),
                    "png", new File(out, "help_anchor_de.png"));
            ImageIO.write(help(helpText(new File(res, "values-de").getPath(), "xr_help_tune_persp_size")),
                    "png", new File(out, "help_persp_size_de.png"));
            ImageIO.write(help(helpText(new File(res, "values").getPath(), "xr_help_tune_projection")),
                    "png", new File(out, "help_projection_en.png"));
        }
        ImageIO.write(help(helpText(new File(res, "values-de").getPath(), "xr_help_tune_steady")),
                "png", new File(out, "help_steady_de.png"));
        ImageIO.write(help(helpText(new File(res, "values").getPath(), "xr_help_tune_cut_hold")),
                "png", new File(out, "help_cut_hold_en.png"));
        System.out.println("written to " + out);
    }
}
