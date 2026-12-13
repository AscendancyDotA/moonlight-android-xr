package com.limelight.capture;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Turning on the accessibility service a Quest capture sends its input
 * through. On Horizon OS the service's switch is greyed out: Android 13 and
 * up block accessibility for sideloaded apps ("restricted settings") until
 * "Allow restricted settings" is set in the app's info page, and the plain
 * accessibility intent opens the Quest's own settings app, which has neither.
 * So the app tries Android's own pages by explicit intents first, and says
 * the three adb commands (SideQuest's ADB shell box takes them) that do the
 * same without any page.
 *
 * Plain strings, so the unit tests reach all of it; the intents themselves
 * are made in PcView.
 */
public final class CaptureInputSetup {

    /** The service class, outside the app id's package (the namespace is com.limelight). */
    public static final String SERVICE_CLASS = "com.limelight.capture.CaptureInputService";
    /** Android's own settings app, which Horizon OS still carries under its own shell. */
    public static final String ANDROID_SETTINGS = "com.android.settings";
    public static final String ANDROID_ACCESSIBILITY_ACTIVITY =
            "com.android.settings.Settings$AccessibilitySettingsActivity";
    /** The app op behind "Allow restricted settings" (Android 13+). */
    public static final String RESTRICTED_OP = "android:access_restricted_settings";

    /** What the button tried, in this order, the first that opens wins. */
    public static final int TRY_ANDROID_ACTION = 0;
    public static final int TRY_ANDROID_COMPONENT = 1;
    public static final int TRY_APP_INFO = 2;
    public static final int TRY_ANY_ACTION = 3;
    static final String[] TRY_NAMES = {
            "accessibility settings action in " + ANDROID_SETTINGS,
            ANDROID_SETTINGS + "/.Settings$AccessibilitySettingsActivity",
            "app info (Allow restricted settings)",
            "accessibility settings action, any app"
    };

    private CaptureInputSetup() {
    }

    /** The service as Settings.Secure.ENABLED_ACCESSIBILITY_SERVICES names it, app id first. */
    public static String component(String packageName) {
        return packageName + "/" + SERVICE_CLASS;
    }

    /**
     * Whether an ENABLED_ACCESSIBILITY_SERVICES value has the service on: its
     * full name, or the short ".class" form Android writes for a class inside
     * the app id's package.
     */
    public static boolean enabledIn(String enabledServices, String packageName) {
        if (enabledServices == null || enabledServices.isEmpty()) {
            return false;
        }
        String full = component(packageName);
        for (String s : enabledServices.split(":")) {
            String t = s.trim();
            if (t.equalsIgnoreCase(full)) {
                return true;
            }
            if (t.startsWith(packageName + "/.")
                    && (packageName + t.substring(packageName.length() + 1))
                            .equalsIgnoreCase(SERVICE_CLASS)) {
                return true;
            }
        }
        return false;
    }

    /**
     * The one time adb commands that turn the service on without any
     * settings page. The second replaces whatever accessibility services were
     * on before, which on a headset is normally none.
     */
    public static List<String> adbCommands(String packageName) {
        List<String> out = new ArrayList<>();
        out.add("adb shell appops set " + packageName + " ACCESS_RESTRICTED_SETTINGS allow");
        out.add("adb shell settings put secure enabled_accessibility_services "
                + component(packageName));
        out.add("adb shell settings put secure accessibility_enabled 1");
        return out;
    }

    /** The adb commands as one block, one a line. */
    public static String adbBlock(String packageName) {
        StringBuilder sb = new StringBuilder();
        for (String c : adbCommands(packageName)) {
            sb.append(c).append('\n');
        }
        return sb.toString();
    }

    public static String tryName(int which) {
        return which >= 0 && which < TRY_NAMES.length ? TRY_NAMES[which] : "nothing";
    }

    /**
     * The status line: the service on or off, and where Android says it,
     * whether restricted settings are allowed for the app (null for unknown).
     */
    public static String status(boolean enabled, Boolean restrictedAllowed) {
        StringBuilder sb = new StringBuilder("Accessibility service: ")
                .append(enabled ? "ON" : "off");
        if (restrictedAllowed != null) {
            sb.append(", restricted settings ")
                    .append(restrictedAllowed ? "allowed" : "blocked");
        }
        return sb.toString();
    }

    /** The whole text the dialog shows: status, the ways to turn it on, the adb block. */
    public static String dialogText(String packageName, boolean enabled,
                                    Boolean restrictedAllowed) {
        return String.format(Locale.US, "%s%n%n"
                        + "To click and type in the captured app, turn on \"Moonlight XR input to "
                        + "captured apps\" once.%n%n"
                        + "In the headset: \"Accessibility page\" opens Android's own page; if the "
                        + "switch is greyed out, open \"App info\", tap the \u22ee menu, \"Allow "
                        + "restricted settings\", then the accessibility page again.%n%n"
                        + "Or once from a PC (SideQuest's ADB shell box takes them without "
                        + "\"adb shell\"):%n%s",
                status(enabled, restrictedAllowed), adbBlock(packageName));
    }
}
