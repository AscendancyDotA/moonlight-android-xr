package com.limelight.capture;

import android.app.Activity;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.PixelFormat;
import android.hardware.display.DisplayManager;
import android.hardware.display.VirtualDisplay;
import android.media.Image;
import android.media.ImageReader;
import android.media.projection.MediaProjection;
import android.media.projection.MediaProjectionManager;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.view.Display;
import android.view.Surface;

import com.limelight.FileLog;
import com.limelight.LimeLog;
import com.limelight.R;

import java.util.concurrent.atomic.AtomicLong;

/**
 * Holds the screen capture for a Quest capture session. Android 14 only hands
 * out a MediaProjection to a foreground service of the mediaProjection type,
 * and lets each one make a single virtual display, so the display is made
 * here once, first onto a small reader that counts frames until the VR
 * session's own surface is ready, and then moved onto that surface with
 * setSurface. Same process as the activity, so it is reached through
 * current() rather than a binder.
 */
public class CaptureService extends Service {

    public static final String EXTRA_RESULT_CODE = "resultCode";
    public static final String EXTRA_RESULT_DATA = "resultData";
    public static final String EXTRA_WIDTH = "width";
    public static final String EXTRA_HEIGHT = "height";

    private static final String CHANNEL_ID = "capture";
    private static final int NOTIFICATION_ID = 0x3d;

    /** Told when the capture ends on its own: stopped from the system, or failed. */
    public interface Listener {
        void onCaptureStopped(String why);
    }

    private static volatile CaptureService current;
    private static volatile String lastFailure;

    private HandlerThread thread;
    private Handler handler;
    private MediaProjection projection;
    private VirtualDisplay display;
    private ImageReader probe;
    private final AtomicLong probeFrames = new AtomicLong();
    private long startedMs;
    private int width, height;
    private volatile int contentW, contentH;
    private volatile Boolean contentVisible;
    private volatile Listener listener;
    private volatile boolean stopped;

    /** The running capture, or null before it is up and after it ends. */
    public static CaptureService current() {
        return current;
    }

    /** Why the last start failed, or null. */
    public static String lastFailure() {
        return lastFailure;
    }

    public static void start(Context context, int resultCode, Intent data, int width, int height) {
        lastFailure = null;
        Intent i = new Intent(context, CaptureService.class)
                .putExtra(EXTRA_RESULT_CODE, resultCode)
                .putExtra(EXTRA_RESULT_DATA, data)
                .putExtra(EXTRA_WIDTH, width)
                .putExtra(EXTRA_HEIGHT, height);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            context.startForegroundService(i);
        }
        else {
            context.startService(i);
        }
    }

    public static void stop(Context context) {
        context.stopService(new Intent(context, CaptureService.class));
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        // Foreground before anything else: Android 14 refuses the projection
        // to a service that is not yet one of the mediaProjection type
        goForeground();
        if (intent == null || projection != null) {
            return START_NOT_STICKY;
        }
        int resultCode = intent.getIntExtra(EXTRA_RESULT_CODE, Activity.RESULT_CANCELED);
        Intent data = intent.getParcelableExtra(EXTRA_RESULT_DATA);
        width = intent.getIntExtra(EXTRA_WIDTH, CaptureSource.DEFAULT_WIDTH);
        height = intent.getIntExtra(EXTRA_HEIGHT, CaptureSource.DEFAULT_HEIGHT);
        try {
            begin(resultCode, data);
        } catch (RuntimeException e) {
            fail("capture start failed: " + e);
        }
        return START_NOT_STICKY;
    }

    private void goForeground() {
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        Notification.Builder b;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            nm.createNotificationChannel(new NotificationChannel(CHANNEL_ID,
                    getString(R.string.capture_channel), NotificationManager.IMPORTANCE_LOW));
            b = new Notification.Builder(this, CHANNEL_ID);
        }
        else {
            b = new Notification.Builder(this);
        }
        Notification n = b.setSmallIcon(R.mipmap.ic_launcher)
                .setContentTitle(getString(R.string.capture_notification))
                .setOngoing(true)
                .build();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            startForeground(NOTIFICATION_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION);
        }
        else {
            startForeground(NOTIFICATION_ID, n);
        }
    }

    private void begin(int resultCode, Intent data) {
        thread = new HandlerThread("Capture");
        thread.start();
        handler = new Handler(thread.getLooper());

        MediaProjectionManager mpm =
                (MediaProjectionManager) getSystemService(Context.MEDIA_PROJECTION_SERVICE);
        projection = data != null ? mpm.getMediaProjection(resultCode, data) : null;
        if (projection == null) {
            fail("no projection for the consent given (result " + resultCode + ")");
            return;
        }
        // Android 14 wants the callback in before the display is made
        projection.registerCallback(new MediaProjection.Callback() {
            @Override
            public void onStop() {
                FileLog.event("capture: projection stopped by the system");
                ended("the capture was stopped");
            }

            @Override
            public void onCapturedContentResize(int w, int h) {
                contentW = w;
                contentH = h;
                FileLog.event("capture: captured content is " + w + "x" + h);
            }

            @Override
            public void onCapturedContentVisibilityChanged(boolean isVisible) {
                contentVisible = isVisible;
                FileLog.event("capture: captured content visible=" + isVisible);
            }
        }, handler);

        DisplayMetrics dm = new DisplayMetrics();
        DisplayManager dmgr = (DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
        Display main = dmgr.getDisplay(Display.DEFAULT_DISPLAY);
        main.getRealMetrics(dm);
        FileLog.event("capture: default display " + dm.widthPixels + "x" + dm.heightPixels
                + " @" + dm.densityDpi + "dpi " + main.getRefreshRate() + " Hz, virtual display "
                + width + "x" + height + ", sdk " + Build.VERSION.SDK_INT);

        probe = ImageReader.newInstance(width, height, PixelFormat.RGBA_8888, 2);
        probe.setOnImageAvailableListener(new ImageReader.OnImageAvailableListener() {
            @Override
            public void onImageAvailable(ImageReader reader) {
                Image image = reader.acquireLatestImage();
                if (image != null) {
                    image.close();
                    probeFrames.incrementAndGet();
                }
            }
        }, handler);

        display = projection.createVirtualDisplay("MoonlightXR capture", width, height,
                dm.densityDpi, DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR,
                probe.getSurface(), null, handler);
        if (display == null) {
            fail("the projection made no virtual display");
            return;
        }
        startedMs = System.currentTimeMillis();
        current = this;
        LimeLog.info("Capture: virtual display up at " + width + "x" + height);
    }

    public int getWidth() {
        return width;
    }

    public int getHeight() {
        return height;
    }

    public int getContentWidth() {
        return contentW;
    }

    public int getContentHeight() {
        return contentH;
    }

    /** The captured app's visibility as Android 14 reports it, null before it has. */
    public Boolean getContentVisible() {
        return contentVisible;
    }

    public void setListener(Listener listener) {
        this.listener = listener;
        if (stopped && listener != null) {
            listener.onCaptureStopped("the capture had already ended");
        }
    }

    /**
     * Moves the capture onto the VR session's surface, with a line in the log
     * about what came in before it: frames counted on the reader since the
     * display was made, which says whether capture works at all with no
     * immersive session in front.
     */
    public void attach(Surface surface) {
        long ms = System.currentTimeMillis() - startedMs;
        long frames = probeFrames.get();
        FileLog.event(String.format(java.util.Locale.US,
                "capture: before VR %d frames in %d ms (%.1f/s), moving onto the VR surface",
                frames, ms, ms > 0 ? frames * 1000.0f / ms : 0.0f));
        VirtualDisplay vd = display;
        if (vd != null) {
            vd.setSurface(surface);
        }
    }

    /** Takes the capture off the VR surface, before that surface is released. */
    public void detach() {
        VirtualDisplay vd = display;
        if (vd != null) {
            vd.setSurface(null);
        }
    }

    private void fail(String why) {
        lastFailure = why;
        LimeLog.severe("Capture: " + why);
        FileLog.event("capture failed: " + why);
        ended(why);
    }

    private void ended(final String why) {
        if (stopped) {
            return;
        }
        stopped = true;
        current = null;
        Listener l = listener;
        if (l != null) {
            l.onCaptureStopped(why);
        }
        new Handler(Looper.getMainLooper()).post(new Runnable() {
            @Override
            public void run() {
                stopSelf();
            }
        });
    }

    @Override
    public void onDestroy() {
        stopped = true;
        current = null;
        if (display != null) {
            display.release();
            display = null;
        }
        if (projection != null) {
            try {
                projection.stop();
            } catch (RuntimeException ignored) {
            }
            projection = null;
        }
        if (probe != null) {
            probe.close();
            probe = null;
        }
        if (thread != null) {
            thread.quitSafely();
        }
        FileLog.event("capture: service ended");
        super.onDestroy();
    }
}
