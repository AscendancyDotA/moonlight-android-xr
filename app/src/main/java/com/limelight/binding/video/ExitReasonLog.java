package com.limelight.binding.video;

import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import android.preference.PreferenceManager;

import com.limelight.FileLog;
import com.limelight.LimeLog;

import java.util.List;

/**
 * At the app's start, puts how its last runs ended into the log, from the
 * system's ApplicationExitInfo (Android 11 and up): each exit newer than the
 * last one logged, and for one the app did not choose what the depth model
 * was about to do, kept in the preferences before a new size's first maps.
 * So the next start after a crash on a large depth size says so in
 * moonlight.log, signal and size, even when the process died in native code
 * with nothing thrown.
 */
public final class ExitReasonLog {

    private static final int MOST = 5;

    private ExitReasonLog() {
    }

    public static void logPrevious(Context context) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
            return;
        }
        try {
            ActivityManager am = (ActivityManager)context.getSystemService(Context.ACTIVITY_SERVICE);
            if (am == null) {
                return;
            }
            List<ApplicationExitInfo> exits =
                    am.getHistoricalProcessExitReasons(context.getPackageName(), 0, MOST);
            SharedPreferences sp = PreferenceManager.getDefaultSharedPreferences(context);
            long seen = sp.getLong(ExitReasons.SEEN_PREF, 0);
            String words = sp.getString(ExitReasons.LAST_WORDS_PREF, null);
            long newest = seen;
            // Oldest first, so the log reads in order
            for (int i = exits.size() - 1; i >= 0; i--) {
                ApplicationExitInfo e = exits.get(i);
                if (e.getTimestamp() <= seen) {
                    continue;
                }
                newest = Math.max(newest, e.getTimestamp());
                boolean abnormal = ExitReasons.abnormal(e.getReason());
                // The words belong to the run that ended last
                String line = ExitReasons.line(e.getTimestamp(), e.getReason(), e.getStatus(),
                        e.getDescription(), e.getPss(), e.getRss(),
                        abnormal && i == 0 ? words : null);
                if (abnormal) {
                    LimeLog.warning(line);
                }
                FileLog.event(line);
            }
            SharedPreferences.Editor editor = sp.edit().putLong(ExitReasons.SEEN_PREF, newest);
            if (words != null) {
                // Said once, with the exit it belongs to
                editor.remove(ExitReasons.LAST_WORDS_PREF);
            }
            editor.apply();
        } catch (RuntimeException e) {
            LimeLog.warning("Exit reasons unreadable: " + e.getMessage());
        }
    }
}
