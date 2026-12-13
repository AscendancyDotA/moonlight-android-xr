package com.limelight.binding.video;

import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/**
 * How the app's last runs ended, from ApplicationExitInfo, worded for the
 * log at the next start: a native crash in the GPU delegate leaves nothing
 * in the app's own log but the depth size written just before it, and the
 * system's record of the exit is what says it was a crash, with its signal.
 * Words only here; ExitReasonLog reads them on the device.
 */
public final class ExitReasons {

    /** What the depth model was about to do, kept until it had done it. */
    public static final String LAST_WORDS_PREF = "vr_last_words";
    /** The newest exit already logged, its timestamp in ms. */
    public static final String SEEN_PREF = "exit_reason_seen_ms";

    // ApplicationExitInfo.REASON_ values, API 30
    private static final String[] NAMES = {
        "unknown", "exit self", "signaled", "low memory", "crash", "native crash", "anr",
        "initialization failure", "permission change", "excessive resource usage",
        "user requested", "user stopped", "dependency died", "other", "freezer",
        "package state change", "package updated"
    };
    static final int REASON_SIGNALED = 2;
    static final int REASON_CRASH = 4;
    static final int REASON_CRASH_NATIVE = 5;
    static final int REASON_ANR = 6;
    static final int REASON_LOW_MEMORY = 3;

    private ExitReasons() {
    }

    public static String reasonName(int reason) {
        return reason >= 0 && reason < NAMES.length ? NAMES[reason] : "reason " + reason;
    }

    /** Whether an exit is one the app did not choose, the kind worth a warning. */
    public static boolean abnormal(int reason) {
        return reason == REASON_CRASH || reason == REASON_CRASH_NATIVE || reason == REASON_ANR
                || reason == REASON_SIGNALED || reason == REASON_LOW_MEMORY;
    }

    /**
     * One exit as a log line: when, why, the status (the signal for a native
     * crash), the system's description, memory, and what the app was doing.
     */
    public static String line(long timestampMs, int reason, int status, String description,
                              long pssKb, long rssKb, String lastWords) {
        String when = new SimpleDateFormat("MM-dd HH:mm:ss", Locale.US).format(new Date(timestampMs));
        StringBuilder sb = new StringBuilder("previous exit at ").append(when).append(": ")
                .append(reasonName(reason));
        if (reason == REASON_CRASH_NATIVE || reason == REASON_SIGNALED) {
            sb.append(", signal ").append(status);
        }
        else {
            sb.append(", status ").append(status);
        }
        if (description != null && !description.isEmpty()) {
            sb.append(", \"").append(description).append('"');
        }
        if (pssKb > 0 || rssKb > 0) {
            sb.append(", pss ").append(pssKb / 1024).append(" MB rss ").append(rssKb / 1024)
                    .append(" MB");
        }
        if (lastWords != null && !lastWords.isEmpty()) {
            sb.append(", was doing: ").append(lastWords);
        }
        return sb.toString();
    }
}
