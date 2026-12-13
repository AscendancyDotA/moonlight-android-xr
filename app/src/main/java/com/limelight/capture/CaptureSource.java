package com.limelight.capture;

import java.util.Locale;

/**
 * Where the picture of a VR session comes from: a host's stream, or the
 * headset's own screen captured through MediaProjection. The rules that
 * differ between the two live here, away from Android, so they can be
 * tested on a desktop: what a capture has no host for, the size its virtual
 * display is made at, the crop it starts on, and how its frame rate is read.
 */
public final class CaptureSource {

    public enum Kind {
        // Moonlight's own stream from a PC
        STREAM,
        // Another app or the whole screen of the headset itself
        CAPTURE
    }

    /** The long side of the capture's virtual display, at most. */
    public static final int MAX_LONG_SIDE = 2560;
    /** The size used where the settings do not give a usable one. */
    public static final int DEFAULT_WIDTH = 1920;
    public static final int DEFAULT_HEIGHT = 1080;
    /** The smallest side worth capturing at. */
    public static final int MIN_SIDE = 240;
    /** Android 14, where the consent dialog can offer a single app. */
    public static final int SINGLE_APP_SDK = 34;

    private CaptureSource() {
    }

    /** Whether there is a PC on the other end at all. */
    public static boolean hasHost(Kind kind) {
        return kind == Kind.STREAM;
    }

    /**
     * Whether the pointer, the keyboard and the pad go anywhere. A capture
     * has nothing to send them to: the captured app takes its input from the
     * headset's own controllers once it is in front.
     */
    public static boolean sendsInput(Kind kind) {
        return hasHost(kind);
    }

    /**
     * Whether the session plays sound of its own. A captured app goes on
     * playing its own sound on the headset, so a capture plays none.
     */
    public static boolean playsAudio(Kind kind) {
        return hasHost(kind);
    }

    /** Whether leaving the session has a host app to quit or a connection to end. */
    public static boolean endsConnection(Kind kind) {
        return hasHost(kind);
    }

    /** Whether the consent dialog can be asked to offer a single app as well as the screen. */
    public static boolean offersSingleApp(int sdk) {
        return sdk >= SINGLE_APP_SDK;
    }

    /**
     * The virtual display's size, from the stream resolution in the settings:
     * landscape, the long side at most MAX_LONG_SIDE with the shape kept, both
     * sides even, as encoders and some compositors want. Android fits the
     * mirrored screen into it with bars where the shapes differ, which the
     * Auto crop takes off again.
     */
    public static int[] captureSize(int prefWidth, int prefHeight) {
        int w = Math.max(prefWidth, prefHeight);
        int h = Math.min(prefWidth, prefHeight);
        if (h < MIN_SIDE) {
            return new int[] { DEFAULT_WIDTH, DEFAULT_HEIGHT };
        }
        if (w > MAX_LONG_SIDE) {
            h = Math.round(h * (MAX_LONG_SIDE / (float)w));
            w = MAX_LONG_SIDE;
        }
        return new int[] { w & ~1, Math.max(MIN_SIDE, h) & ~1 };
    }

    /**
     * The crop a capture session starts on. Captured panels come letterboxed
     * into the virtual display, so with no crop chosen it starts on the bar
     * detector; any other choice is kept. Modes are XrCrop's.
     */
    public static int startCrop(int chosen, int off, int auto) {
        return chosen == off ? auto : chosen;
    }

    /** What the frames coming in are doing. */
    public enum Flow {
        // Not one frame yet
        WAITING,
        MOVING,
        // None for STALL_MS, after some had come
        STALLED
    }

    /**
     * Reads frames a second and stalls off a running total of frames
     * arrived, sampled about once a second.
     */
    public static final class FrameMeter {
        public static final long STALL_MS = 1500;

        private long lastTotal = -1;
        private long lastSampleMs;
        private long lastMoveMs;
        private float fps;
        private Flow flow = Flow.WAITING;
        private long firstFrameMs = -1;

        /** Takes a sample. Returns whether the flow changed with it. */
        public boolean sample(long total, long nowMs) {
            Flow before = flow;
            if (lastTotal < 0) {
                lastTotal = total;
                lastSampleMs = nowMs;
                lastMoveMs = nowMs;
                if (total > 0) {
                    flow = Flow.MOVING;
                    firstFrameMs = nowMs;
                }
                return flow != before;
            }
            long frames = total - lastTotal;
            long span = nowMs - lastSampleMs;
            fps = span > 0 ? frames * 1000.0f / span : fps;
            if (frames > 0) {
                lastMoveMs = nowMs;
                if (firstFrameMs < 0) {
                    firstFrameMs = nowMs;
                }
                flow = Flow.MOVING;
            }
            else if (flow == Flow.MOVING && nowMs - lastMoveMs >= STALL_MS) {
                flow = Flow.STALLED;
            }
            lastTotal = total;
            lastSampleMs = nowMs;
            return flow != before;
        }

        public float fps() {
            return fps;
        }

        public Flow flow() {
            return flow;
        }

        /** How long since a frame last came, 0 while they are coming. */
        public long stalledMs(long nowMs) {
            return flow == Flow.STALLED ? nowMs - lastMoveMs : 0;
        }
    }

    /**
     * The stats overlay's capture lines. contentW and contentH are the
     * captured app's own size where Android 14 says it, else 0; visible is
     * its visibility as Android 14 reports it, null where it does not.
     */
    public static String overlayLines(int width, int height, FrameMeter meter, long nowMs,
                                      int contentW, int contentH, Boolean visible) {
        StringBuilder sb = new StringBuilder();
        sb.append("Source: Quest capture ").append(width).append('x').append(height);
        if (contentW > 0 && contentH > 0) {
            sb.append(" (app ").append(contentW).append('x').append(contentH).append(')');
        }
        sb.append('\n').append(flowLine(meter, nowMs));
        if (visible != null) {
            sb.append('\n').append("Captured app visible: ").append(visible ? "yes" : "no");
        }
        return sb.toString();
    }

    /** One line for the overlay and the log: frames a second and whether they come. */
    public static String flowLine(FrameMeter meter, long nowMs) {
        switch (meter.flow()) {
            case WAITING:
                return "Capture: waiting for the first frame";
            case STALLED:
                return String.format(Locale.US, "Capture: STALLED, no frame for %.1f s",
                        meter.stalledMs(nowMs) / 1000.0f);
            default:
                return String.format(Locale.US, "Capture: %.1f frames/s", meter.fps());
        }
    }
}
