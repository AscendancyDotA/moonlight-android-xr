package com.limelight;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.os.Bundle;
import android.view.Surface;
import android.view.WindowManager;

import com.limelight.binding.video.XrRenderer;
import com.limelight.preferences.PreferenceConfiguration;

/**
 * A test chart in place of a stream: the same renderer and the same SurfaceTexture a decoder draws into, no host, no codec.
 * am start -n com.gilleece.moonlightxr.debug/com.limelight.ChartXR --ei w 2560 --ei h 1440
 * Four red squares mark a known rectangle, so a screenshot of the headset can be laid back onto the chart (tools/round18/sharp.py).
 */
public class ChartXR extends Activity {
    private volatile XrRenderer renderer;
    private volatile boolean leaving;
    private PreferenceConfiguration prefs;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        final int w = getIntent().getIntExtra("w", 2560), h = getIntent().getIntExtra("h", 1440);
        prefs = PreferenceConfiguration.readPreferences(this);
        new Thread(() -> {
            XrRenderer r = new XrRenderer();
            if (!r.start(this, w, h, prefs)) {
                FileLog.event("chart: no session");
                runOnUiThread(this::finish);
                return;
            }
            renderer = r;
            Bitmap chart = chart(w, h);
            Surface s = r.getInputSurface();
            while (!leaving && s != null && s.isValid()) {
                Canvas c = s.lockHardwareCanvas();
                c.drawBitmap(chart, 0, 0, null);
                s.unlockCanvasAndPost(c);
                try {
                    Thread.sleep(33);
                } catch (InterruptedException e) {
                    return;
                }
            }
        }, "Chart").start();
    }

    /** am start again with --ez lock true or false: the head lock switched while it runs, as the panel's row does. */
    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (intent.hasExtra("lock")) {
            prefs.vrHeadLocked = intent.getBooleanExtra("lock", false);
        }
    }

    static Bitmap chart(int w, int h) {
        Bitmap b = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(b);
        c.drawColor(Color.rgb(128, 128, 128));
        Paint p = new Paint();
        int cx = w / 2, cy = h / 2;
        p.setColor(Color.RED);
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sy = -1; sy <= 1; sy += 2) {
                int x = cx + sx * 400, y = cy + sy * 300;
                c.drawRect(x - 12, y - 12, x + 12, y + 12, p);
            }
        }
        // Lines 1, 2, 3, 4 stream pixels wide: standing above, lying below
        for (int i = 0; i < 4; i++) {
            int n = i + 1, x0 = cx - 370 + i * 190, side = 168;
            for (int k = 0; k < side; k++) {
                p.setColor((k / n) % 2 == 0 ? Color.WHITE : Color.BLACK);
                c.drawRect(x0 + k, cy - 280, x0 + k + 1, cy - 120, p);
                c.drawRect(x0, cy - 100 + k, x0 + side, cy - 99 + k, p);
            }
        }
        // Text as a desktop has it, black on white
        p.setColor(Color.WHITE);
        c.drawRect(cx - 370, cy + 85, cx + 370, cy + 285, p);
        p.setColor(Color.BLACK);
        p.setAntiAlias(true);
        p.setTypeface(Typeface.SANS_SERIF);
        int y = cy + 85;
        for (int size : new int[] { 12, 14, 16, 20, 26 }) {
            p.setTextSize(size);
            y += size + 12;
            c.drawText(size + " px  Franz jagt im Taxi quer durch Bayern 0123456789 illl1 rnm", cx - 360, y, p);
        }
        return b;
    }

    @Override
    protected void onStop() {
        super.onStop();
        XrRenderer r = renderer;
        if (r != null && r.hasBeenFocused() && !isFinishing()) {
            finish();
        }
    }

    @Override
    protected void onDestroy() {
        leaving = true;
        XrRenderer r = renderer;
        renderer = null;
        if (r != null) {
            r.prepareForStop();
            r.cleanup();
        }
        super.onDestroy();
    }
}
