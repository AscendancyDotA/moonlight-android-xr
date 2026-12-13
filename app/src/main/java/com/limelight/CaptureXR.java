package com.limelight;

import android.app.Activity;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Surface;
import android.view.WindowManager;
import android.widget.Toast;

import com.limelight.binding.video.XrCrop;
import com.limelight.binding.video.XrRenderer;
import com.limelight.binding.video.XrStartFailure;
import com.limelight.capture.CaptureInputService;
import com.limelight.capture.CaptureService;
import com.limelight.capture.CaptureSource;
import com.limelight.preferences.PreferenceConfiguration;

/**
 * A VR session whose picture is the headset's own screen, or the one app
 * picked in the consent dialog, rather than a host's stream. The capture's
 * virtual display draws into the same SurfaceTexture a decoder would, so
 * depth, warp, crop and the panels all work unchanged. There is no host
 * behind it: with the setting on and its accessibility service turned on,
 * the pointer, clicks, drags, scrolling and the keyboard's text go to the
 * captured app through CaptureInputService; otherwise they go nowhere. The
 * pad never does. There is no sound of its own since the captured app plays
 * its own, and leaving ends only the capture.
 *
 * Whether Horizon OS goes on drawing the captured app while this immersive
 * session is in front is not known, so every second the frames that came in
 * are counted onto the stats overlay and into the log.
 */
public class CaptureXR extends Activity implements XrRenderer.InputListener,
        XrRenderer.SessionListener, CaptureService.Listener {

    public static final String EXTRA_WIDTH = "captureWidth";
    public static final String EXTRA_HEIGHT = "captureHeight";

    // How long the capture service is waited for once the session is up
    private static final long SERVICE_WAIT_MS = 5000;
    private static final long TICK_MS = 1000;
    // Every tick is logged for the first stretch, which is where the answer
    // is, then only every LOG_EVERY_MS and on any change
    private static final long LOG_ALL_MS = 30000;
    private static final long LOG_EVERY_MS = 10000;

    private final Handler main = new Handler(Looper.getMainLooper());
    private volatile XrRenderer renderer;
    private CaptureService attachedTo;
    private int width, height;
    private long sessionStartMs;
    private long lastLogMs;
    private boolean focusLogged;
    private final CaptureSource.FrameMeter meter = new CaptureSource.FrameMeter();
    private volatile boolean leaving;
    // Input to the captured app, as the setting has it
    private boolean inputWanted;
    private boolean inputSaid;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        width = getIntent().getIntExtra(EXTRA_WIDTH, CaptureSource.DEFAULT_WIDTH);
        height = getIntent().getIntExtra(EXTRA_HEIGHT, CaptureSource.DEFAULT_HEIGHT);

        final PreferenceConfiguration prefs = PreferenceConfiguration.readPreferences(this);
        prefs.vrCropMode = CaptureSource.startCrop(prefs.vrCropMode, XrCrop.OFF, XrCrop.AUTO);
        // This is a test of the capture, so its numbers are up from the start;
        // the stats toggle on the panel still turns them off
        prefs.enablePerfOverlay = true;
        inputWanted = prefs.vrCaptureInput;
        FileLog.event("capture session: " + width + "x" + height + " fps=" + prefs.fps
                + " depthMode=" + prefs.vrDepthMode + " crop=" + XrCrop.name(prefs.vrCropMode)
                + " passthrough=" + prefs.vrPassthrough + " input="
                + (!inputWanted ? "off in the settings"
                        : CaptureInputService.isEnabled(this) ? "to the app (accessibility service on)"
                        : "none (accessibility service not turned on)")
                + " audio=none (no host)");

        // The start waits on the runtime for up to seconds, so not on this thread
        new Thread(new Runnable() {
            @Override
            public void run() {
                XrRenderer r = new XrRenderer();
                r.setInputListener(CaptureXR.this);
                r.setSessionListener(CaptureXR.this);
                if (!r.start(CaptureXR.this, width, height, prefs)) {
                    XrStartFailure f = r.getStartFailure();
                    leave("VR session unavailable"
                            + (f != null ? ": " + f.block(null) : ""), true);
                    CaptureService.stop(CaptureXR.this);
                    return;
                }
                if (leaving) {
                    r.prepareForStop();
                    r.cleanup();
                    return;
                }
                renderer = r;
                main.post(new Runnable() {
                    @Override
                    public void run() {
                        sessionStartMs = System.currentTimeMillis();
                        attach();
                    }
                });
            }
        }, "Capture - XR start").start();
    }

    // Puts the capture onto the session's surface once both are there
    private void attach() {
        if (leaving || attachedTo != null) {
            return;
        }
        XrRenderer r = renderer;
        CaptureService service = CaptureService.current();
        Surface surface = r != null ? r.getInputSurface() : null;
        if (service == null || surface == null) {
            String failure = CaptureService.lastFailure();
            if (failure != null) {
                onCaptureStopped(failure);
                return;
            }
            if (System.currentTimeMillis() - sessionStartMs > SERVICE_WAIT_MS) {
                onCaptureStopped("the capture did not start");
                return;
            }
            main.postDelayed(new Runnable() {
                @Override
                public void run() {
                    attach();
                }
            }, 100);
            return;
        }
        attachedTo = service;
        service.setListener(this);
        service.attach(surface);
        lastLogMs = 0;
        main.postDelayed(tick, TICK_MS);
    }

    private final Runnable tick = new Runnable() {
        @Override
        public void run() {
            XrRenderer r = renderer;
            CaptureService service = attachedTo;
            if (leaving || r == null || service == null) {
                return;
            }
            long now = System.currentTimeMillis();
            boolean changed = meter.sample(r.getFramesArrived(), now);
            String lines = CaptureSource.overlayLines(width, height, meter, now,
                    service.getContentWidth(), service.getContentHeight(),
                    service.getContentVisible());
            r.setOverlayText(lines);
            CaptureInputService input = inputService();
            if (input != null) {
                input.configure(width, height, service.getContentWidth(),
                        service.getContentHeight());
            }
            if (inputWanted && !inputSaid) {
                inputSaid = true;
                FileLog.event("capture input: " + (input != null ? "service running, input goes to"
                        + " the captured app" : "service not running, input goes nowhere"));
            }

            boolean focused = r.hasBeenFocused();
            if (focused && !focusLogged) {
                focusLogged = true;
                changed = true;
            }
            long since = now - sessionStartMs;
            if (changed || since < LOG_ALL_MS || now - lastLogMs >= LOG_EVERY_MS) {
                lastLogMs = now;
                FileLog.event("capture @" + (since / 1000) + "s vrFocused=" + focused + " "
                        + lines.replace('\n', ';'));
            }
            main.postDelayed(this, TICK_MS);
        }
    };

    @Override
    protected void onStop() {
        super.onStop();
        // Before the first focus this is the headset holding the launch, a
        // boundary prompt for one, as in Game; after it the user has left
        XrRenderer r = renderer;
        if (r != null && r.hasBeenFocused() && !isFinishing()) {
            FileLog.event("capture session: activity stopped, ending");
            finish();
        }
    }

    @Override
    protected void onDestroy() {
        leaving = true;
        main.removeCallbacksAndMessages(null);
        CaptureService service = attachedTo;
        if (service != null) {
            service.setListener(null);
            // Off the surface before it goes
            service.detach();
        }
        CaptureService.stop(this);
        XrRenderer r = renderer;
        renderer = null;
        if (r != null) {
            r.prepareForStop();
            r.cleanup();
        }
        FileLog.event("capture session ended");
        super.onDestroy();
    }

    private void leave(final String why, final boolean toast) {
        main.post(new Runnable() {
            @Override
            public void run() {
                if (isFinishing()) {
                    return;
                }
                FileLog.event("capture session: " + why);
                if (toast) {
                    Toast.makeText(CaptureXR.this, getString(R.string.capture_ended, why),
                            Toast.LENGTH_LONG).show();
                }
                finish();
            }
        });
    }

    // The capture ended under the session
    @Override
    public void onCaptureStopped(String why) {
        XrRenderer r = renderer;
        if (r != null) {
            r.showNotice(getString(R.string.capture_ended, why), null);
        }
        leave(why, true);
    }

    @Override
    public void onVrUnavailable(XrStartFailure failure) {
        leave("VR session unavailable: " + failure.block(null), true);
    }

    @Override
    public void onVrSessionEnded(String reason) {
        leave("VR session ended by the runtime (" + reason + ")", false);
    }

    @Override
    public void onVrExit() {
        leave("exit confirmed", false);
    }

    // Where the pointer and the keys go: the accessibility service when the
    // setting wants it and the user has turned it on, else nowhere. The
    // captured app takes the controllers itself once it is in front again.
    private CaptureInputService inputService() {
        return inputWanted ? CaptureInputService.current() : null;
    }

    @Override
    public void onVrPointerMove(float u, float v) {
        CaptureInputService input = inputService();
        if (input != null) {
            input.pointer(u, v);
        }
    }

    @Override
    public void onVrMouseMove(int dx, int dy) {
    }

    @Override
    public void onVrButton(int button, boolean down) {
        CaptureInputService input = inputService();
        if (input != null) {
            input.button(button, down);
        }
    }

    @Override
    public void onVrScroll(int clicks) {
        CaptureInputService input = inputService();
        if (input != null) {
            input.scroll(clicks);
        }
    }

    @Override
    public void onVrGamepadPlugged(boolean plugged) {
    }

    @Override
    public void onVrGamepadState(int buttons, int leftTrigger, int rightTrigger,
                                 int leftX, int leftY, int rightX, int rightY) {
    }

    @Override
    public void onVrKey(int code, int modifiers) {
        CaptureInputService input = inputService();
        XrRenderer r = renderer;
        if (input == null || r == null) {
            return;
        }
        char c = r.charForKey(code, modifiers);
        // Tab has nowhere to go in a field
        if (c != 0 && c != 9) {
            input.key(c);
        }
    }

    @Override
    public void onVrModifiers(int modifiers) {
    }
}
