import com.limelight.binding.input.VrKeyLayout;
import com.limelight.binding.video.XrKeyboardArt;
import com.limelight.binding.video.XrShared;

import java.awt.BasicStroke;
import java.awt.Color;
import java.awt.Font;
import java.awt.FontMetrics;
import java.awt.Graphics2D;
import java.awt.RenderingHints;
import java.awt.geom.Path2D;
import java.awt.geom.RoundRectangle2D;
import java.awt.image.BufferedImage;
import java.io.File;

import javax.imageio.ImageIO;

/**
 * Draws the in world keyboard's sheets to PNG files on a desktop, through the
 * same XrKeyboardArt code the headset uses, with Java2D standing in for the
 * Android canvas. Fonts differ a little from the headset's.
 *
 *     tools/kbpreview/preview.sh out-dir
 */
public final class KeyboardPreview {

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

    static void sheet(File out, int layout, boolean numpad, int mods, int locks) throws Exception {
        int w = XrKeyboardArt.cropWidth(numpad);
        BufferedImage image = new BufferedImage(w, XrShared.KB_TEX_H, BufferedImage.TYPE_INT_ARGB);
        Graphics2D g = image.createGraphics();
        // A dark backdrop, the way the panel is seen over a scene
        g.setColor(new Color(0x30, 0x34, 0x3c));
        g.fillRect(0, 0, w, XrShared.KB_TEX_H);
        XrKeyboardArt.draw(new AwtPainter(g), VrKeyLayout.of(layout), numpad, mods, locks);
        g.dispose();
        ImageIO.write(image, "png", out);
        System.out.println(out + " " + w + "x" + XrShared.KB_TEX_H);
    }

    public static void main(String[] args) throws Exception {
        File dir = new File(args.length > 0 ? args[0] : ".");
        dir.mkdirs();
        sheet(new File(dir, "keyboard.png"), VrKeyLayout.DE, true, 0, 0);
        sheet(new File(dir, "keyboard-de.png"), VrKeyLayout.DE, false, 0, 0);
        sheet(new File(dir, "keyboard-us-numpad.png"), VrKeyLayout.US, true, 0, 0);
        sheet(new File(dir, "keyboard-de-shift-locked-altgr.png"), VrKeyLayout.DE, true,
                XrShared.KB_MOD_SHIFT | XrShared.KB_MOD_ALTGR, XrShared.KB_MOD_SHIFT);
    }
}
