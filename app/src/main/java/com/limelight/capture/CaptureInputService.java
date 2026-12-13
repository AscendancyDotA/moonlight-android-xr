package com.limelight.capture;

import android.accessibilityservice.AccessibilityService;
import android.annotation.TargetApi;
import android.accessibilityservice.GestureDescription;
import android.content.ComponentName;
import android.content.Context;
import android.graphics.Path;
import android.graphics.Rect;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.text.TextUtils;
import android.util.DisplayMetrics;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityWindowInfo;

import com.limelight.FileLog;
import com.limelight.LimeLog;

import java.util.ArrayList;
import java.util.List;

/**
 * Input passthrough for a Quest capture: our screen's pointer, clicks, drags
 * and scrolls go to the captured app as touch gestures through
 * dispatchGesture, and the keyboard's text into its focused field through
 * ACTION_SET_TEXT, with Enter as ACTION_IME_ENTER. The user turns the
 * service on once in Android's accessibility settings; until then, or with
 * the setting off, a capture's input goes nowhere as before.
 *
 * Whether Horizon OS hands dispatched gestures to a panel app at all is not
 * known, so every gesture's outcome, completed or cancelled, is counted and
 * logged, the first few one by one.
 *
 * Everything runs on the main thread: the calls from the capture session are
 * posted here, and a gesture is only dispatched once the one before it has
 * finished, since a new dispatch cancels one still running.
 */
@TargetApi(Build.VERSION_CODES.O)
public class CaptureInputService extends AccessibilityService {

    private static volatile CaptureInputService current;

    // The first gestures and keys are logged one by one, then counted
    private static final int LOG_EACH = 12;
    private static final long TAP_MS = 40;
    private static final long LONG_PRESS_MS = 600;
    private static final long DRAG_STEP_MS = 40;
    private static final long SWIPE_MS = 120;
    // How often the windows are looked through for the captured one
    private static final long WINDOWS_EVERY_MS = 1000;

    private final Handler main = new Handler(Looper.getMainLooper());

    // The capture's frame and content, from the session
    private int vdW, vdH, contentW, contentH;
    // The captured window's origin on its display and the display, found
    // among the windows
    private int originX, originY, displayId;
    private long windowsMs;
    private String windowSaid;
    private int displayW = 1, displayH = 1;

    // The pointer on the display, or null off the content
    private float[] point;
    private boolean down;
    private long downMs;
    private float[] downAt;
    private boolean dragging;
    // The stroke a drag continues, and whether a dispatch is in flight
    private GestureDescription.StrokeDescription stroke;
    private float[] strokeEnd;
    private boolean busy;
    private Runnable pendingEnd;

    private int gestures, completed, cancelled, refused, keys, keysFailed;

    @Override
    protected void onServiceConnected() {
        super.onServiceConnected();
        current = this;
        DisplayMetrics dm = new DisplayMetrics();
        WindowManager wm = (WindowManager)getSystemService(WINDOW_SERVICE);
        if (wm != null) {
            wm.getDefaultDisplay().getRealMetrics(dm);
            displayW = Math.max(1, dm.widthPixels);
            displayH = Math.max(1, dm.heightPixels);
        }
        FileLog.event("capture input: accessibility service connected, display " + displayW + "x"
                + displayH + ", gestures " + (Build.VERSION.SDK_INT >= 24 ? "available" : "not on"
                + " this Android"));
    }

    @Override
    public void onAccessibilityEvent(AccessibilityEvent event) {
        // Nothing to watch: the windows are asked for when a point needs one
    }

    @Override
    public void onInterrupt() {
    }

    @Override
    public void onDestroy() {
        if (current == this) {
            current = null;
        }
        FileLog.event("capture input: accessibility service gone, " + summary());
        super.onDestroy();
    }

    /** The running service, or null when it is not turned on. */
    public static CaptureInputService current() {
        return current;
    }

    /** Whether the user has turned the service on in Android's settings. */
    public static boolean isEnabled(Context context) {
        String enabled = Settings.Secure.getString(context.getContentResolver(),
                Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES);
        if (TextUtils.isEmpty(enabled)) {
            return false;
        }
        ComponentName me = new ComponentName(context, CaptureInputService.class);
        for (String s : enabled.split(":")) {
            ComponentName c = ComponentName.unflattenFromString(s);
            if (me.equals(c)) {
                return true;
            }
        }
        return false;
    }

    private String summary() {
        return gestures + " gestures (" + completed + " completed, " + cancelled + " cancelled, "
                + refused + " refused), " + keys + " keys (" + keysFailed + " not taken)";
    }

    /** The capture's virtual display size and the captured content's, from the session. */
    public void configure(final int vdW, final int vdH, final int contentW, final int contentH) {
        main.post(new Runnable() {
            @Override
            public void run() {
                CaptureInputService.this.vdW = vdW;
                CaptureInputService.this.vdH = vdH;
                CaptureInputService.this.contentW = contentW;
                CaptureInputService.this.contentH = contentH;
            }
        });
    }

    /** The pointer on the capture's frame, u and v in 0..1. */
    public void pointer(final float u, final float v) {
        main.post(new Runnable() {
            @Override
            public void run() {
                point = toDisplay(u, v);
                if (down && point != null) {
                    moved();
                }
            }
        });
    }

    /** A mouse button: the left one touches, the right one long presses. */
    public void button(final int button, final boolean isDown) {
        main.post(new Runnable() {
            @Override
            public void run() {
                if (button == 0) {
                    if (isDown) {
                        pressed();
                    }
                    else {
                        released();
                    }
                }
                else if (button == 1 && isDown && point != null) {
                    // The right button: a long press, which opens what a
                    // context menu would
                    tap(point, LONG_PRESS_MS, "long press");
                }
            }
        });
    }

    /** Wheel clicks, as a swipe from the pointer. */
    public void scroll(final int clicks) {
        main.post(new Runnable() {
            @Override
            public void run() {
                if (point == null || down || busy) {
                    return;
                }
                float[] s = CaptureInputMap.swipeFor(clicks, point[0], point[1], displayH);
                Path path = new Path();
                path.moveTo(s[0], s[1]);
                path.lineTo(s[2], s[3]);
                dispatch(new GestureDescription.StrokeDescription(path, 0, SWIPE_MS),
                        "scroll " + clicks);
            }
        });
    }

    /**
     * A character from the keyboard, 8 for Backspace and 13 for Enter, into
     * the field that has the input focus.
     */
    public void key(final char c) {
        main.post(new Runnable() {
            @Override
            public void run() {
                typeChar(c);
            }
        });
    }

    // ---- Pointer ----

    private float[] toDisplay(float u, float v) {
        float[] content = CaptureInputMap.frameToContent(u, v, vdW, vdH, contentW, contentH);
        if (content == null) {
            return null;
        }
        findWindow();
        return CaptureInputMap.toDisplay(content, originX, originY);
    }

    // The captured window among the ones this service sees: the one of the
    // content's size. With none of that size the whole display is captured,
    // which starts at the origin.
    private void findWindow() {
        long now = System.currentTimeMillis();
        if (now - windowsMs < WINDOWS_EVERY_MS) {
            return;
        }
        windowsMs = now;
        List<AccessibilityWindowInfo> windows;
        try {
            windows = getWindows();
        } catch (RuntimeException e) {
            windows = null;
        }
        List<int[]> bounds = new ArrayList<>();
        List<AccessibilityWindowInfo> apps = new ArrayList<>();
        if (windows != null) {
            Rect r = new Rect();
            for (AccessibilityWindowInfo w : windows) {
                if (w.getType() != AccessibilityWindowInfo.TYPE_APPLICATION) {
                    continue;
                }
                w.getBoundsInScreen(r);
                bounds.add(new int[] { r.left, r.top, r.right, r.bottom });
                apps.add(w);
            }
        }
        int pick = CaptureInputMap.pickWindow(bounds.toArray(new int[0][]), contentW, contentH);
        originX = pick >= 0 ? bounds.get(pick)[0] : 0;
        originY = pick >= 0 ? bounds.get(pick)[1] : 0;
        displayId = pick >= 0 && Build.VERSION.SDK_INT >= 30 ? apps.get(pick).getDisplayId() : 0;
        String said = (pick >= 0 ? "window " + bounds.get(pick)[0] + "," + bounds.get(pick)[1]
                + " " + contentW + "x" + contentH + " on display " + displayId
                : "no window of " + contentW + "x" + contentH + ", the display's origin")
                + " among " + bounds.size() + " app windows";
        if (!said.equals(windowSaid)) {
            windowSaid = said;
            FileLog.event("capture input: " + said);
        }
    }

    private void pressed() {
        if (point == null) {
            return;
        }
        down = true;
        downMs = System.currentTimeMillis();
        downAt = point.clone();
        dragging = false;
        stroke = null;
    }

    private void moved() {
        if (!dragging) {
            if (!CaptureInputMap.isDrag(point[0] - downAt[0], point[1] - downAt[1], displayW)) {
                return;
            }
            dragging = true;
        }
        if (busy || Build.VERSION.SDK_INT < 26) {
            return;
        }
        float[] from = stroke == null ? downAt : strokeEnd;
        float[] to = point.clone();
        Path path = new Path();
        path.moveTo(from[0], from[1]);
        path.lineTo(to[0], to[1]);
        stroke = stroke == null
                ? new GestureDescription.StrokeDescription(path, 0, DRAG_STEP_MS, true)
                : stroke.continueStroke(path, 0, DRAG_STEP_MS, true);
        strokeEnd = to;
        dispatch(stroke, "drag");
    }

    private void released() {
        if (!down) {
            return;
        }
        down = false;
        float[] at = point != null ? point : downAt;
        if (!dragging) {
            long held = System.currentTimeMillis() - downMs;
            tap(downAt, held >= LONG_PRESS_MS ? Math.min(held, 3000) : TAP_MS,
                    held >= LONG_PRESS_MS ? "long press" : "tap");
            return;
        }
        if (stroke == null || Build.VERSION.SDK_INT < 26) {
            // Too old to continue a stroke, or it never started: one swipe
            Path path = new Path();
            path.moveTo(downAt[0], downAt[1]);
            path.lineTo(at[0], at[1]);
            dispatch(new GestureDescription.StrokeDescription(path, 0, 200), "swipe");
            return;
        }
        final float[] end = at.clone();
        Runnable finish = new Runnable() {
            @Override
            public void run() {
                Path path = new Path();
                path.moveTo(strokeEnd[0], strokeEnd[1]);
                path.lineTo(end[0], end[1]);
                GestureDescription.StrokeDescription last =
                        stroke.continueStroke(path, 0, DRAG_STEP_MS, false);
                stroke = null;
                dispatch(last, "drag end");
            }
        };
        if (busy) {
            pendingEnd = finish;
        }
        else {
            finish.run();
        }
    }

    private void tap(float[] at, long ms, String what) {
        if (busy) {
            return;
        }
        Path path = new Path();
        path.moveTo(at[0], at[1]);
        dispatch(new GestureDescription.StrokeDescription(path, 0, ms), what + " at "
                + (int)at[0] + "," + (int)at[1]);
    }

    private void dispatch(GestureDescription.StrokeDescription s, final String what) {
        if (Build.VERSION.SDK_INT < 24) {
            return;
        }
        GestureDescription.Builder b = new GestureDescription.Builder().addStroke(s);
        if (Build.VERSION.SDK_INT >= 30 && displayId != 0) {
            b.setDisplayId(displayId);
        }
        final int n = ++gestures;
        busy = true;
        boolean sent;
        try {
            sent = dispatchGesture(b.build(), new GestureResultCallback() {
                @Override
                public void onCompleted(GestureDescription d) {
                    completed++;
                    finished(n, what, "completed");
                }

                @Override
                public void onCancelled(GestureDescription d) {
                    cancelled++;
                    finished(n, what, "cancelled");
                }
            }, main);
        } catch (RuntimeException e) {
            LimeLog.warning("capture input: dispatch failed: " + e);
            sent = false;
        }
        if (!sent) {
            refused++;
            busy = false;
            if (refused <= LOG_EACH) {
                FileLog.event("capture input: gesture " + n + " (" + what + ") refused by the system");
            }
        }
    }

    private void finished(int n, String what, String how) {
        busy = false;
        if (n <= LOG_EACH || n % 100 == 0) {
            FileLog.event("capture input: gesture " + n + " (" + what + ") " + how + "; "
                    + summary());
        }
        Runnable end = pendingEnd;
        pendingEnd = null;
        if (end != null) {
            end.run();
        }
    }

    // ---- Keys ----

    private void typeChar(char c) {
        keys++;
        AccessibilityNodeInfo node = null;
        try {
            node = findFocus(AccessibilityNodeInfo.FOCUS_INPUT);
        } catch (RuntimeException e) {
            node = null;
        }
        String how;
        if (node == null) {
            how = "no field has the input focus";
        }
        else if (c == 13) {
            how = enter(node);
        }
        else if (!node.isEditable()) {
            how = "the focused view is not editable";
        }
        else {
            how = setText(node, c);
        }
        boolean ok = how == null;
        if (!ok) {
            keysFailed++;
        }
        if (keys <= LOG_EACH || !ok && keysFailed <= LOG_EACH) {
            // What was typed stays out of the log, only what kind of key
            String kind = c == 8 ? "backspace" : c == 13 ? "enter" : "a character";
            FileLog.event("capture input: " + kind + (ok ? " taken" : " not taken: " + how)
                    + "; " + summary());
        }
    }

    private String enter(AccessibilityNodeInfo node) {
        if (Build.VERSION.SDK_INT >= 30) {
            if (node.performAction(
                    AccessibilityNodeInfo.AccessibilityAction.ACTION_IME_ENTER.getId())) {
                return null;
            }
            return "the field would not take the IME enter action";
        }
        return "Enter needs Android 11";
    }

    private String setText(AccessibilityNodeInfo node, char c) {
        CharSequence text = node.getText();
        if (Build.VERSION.SDK_INT >= 26 && node.isShowingHintText()) {
            // The hint stands in for an empty field
            text = "";
        }
        CaptureInputMap.Edit edit = CaptureInputMap.type(text, node.getTextSelectionStart(),
                node.getTextSelectionEnd(), c);
        Bundle args = new Bundle();
        args.putCharSequence(AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE,
                edit.text);
        if (!node.performAction(AccessibilityNodeInfo.ACTION_SET_TEXT, args)) {
            return "the field would not take the text";
        }
        Bundle sel = new Bundle();
        sel.putInt(AccessibilityNodeInfo.ACTION_ARGUMENT_SELECTION_START_INT, edit.cursor);
        sel.putInt(AccessibilityNodeInfo.ACTION_ARGUMENT_SELECTION_END_INT, edit.cursor);
        node.performAction(AccessibilityNodeInfo.ACTION_SET_SELECTION, sel);
        return null;
    }
}
