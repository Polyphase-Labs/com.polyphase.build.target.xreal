package com.polyphase.xreal;

import android.annotation.TargetApi;
import android.app.Activity;
import android.app.ActivityManager;
import android.app.ActivityOptions;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.Display;

/**
 * LAUNCHER activity installed by the Polyphase XREAL build target.
 *
 * It has no UI. On start it looks for a display other than the phone's own
 * screen (XREAL glasses show up as a plain USB-C DisplayPort display) and, if
 * "Open on glasses display" was enabled in the build profile, starts the
 * engine's game activity on that display. If there is no such display, the
 * phone does not allow activities on it, or the start is refused, the game is
 * started normally on the phone screen, where the system mirrors it to the
 * glasses. Then this activity finishes.
 *
 * Settings come from application meta-data written by the build script:
 *   com.polyphase.xreal.GAME_ACTIVITY    fully-qualified game activity class
 *   com.polyphase.xreal.OPEN_ON_GLASSES  true | false
 *
 * The game activity is named through meta-data instead of a compile-time
 * reference, so this file does not depend on the package the engine template
 * puts PolyphaseActivity in.
 *
 * Java 8, no dependencies beyond the platform, minSdk 24. APIs newer than 24
 * are only reached behind SDK_INT checks.
 */
public final class XrealLauncherActivity extends Activity {

    private static final String TAG = XrealApplication.TAG;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        try {
            launchGame();
        } catch (RuntimeException e) {
            Log.e(TAG, "Could not start the game activity", e);
        } finally {
            // Theme.NoDisplay requires finish() before onResume() returns.
            finish();
        }
    }

    private void launchGame() {
        Bundle meta = XrealApplication.readMetaData(this);

        String gameActivity = meta.getString(XrealApplication.META_GAME_ACTIVITY);
        if (gameActivity == null || gameActivity.isEmpty()) {
            Log.e(TAG, "Manifest meta-data " + XrealApplication.META_GAME_ACTIVITY
                    + " is missing; nothing to start.");
            return;
        }

        Intent intent = new Intent(Intent.ACTION_MAIN);
        intent.setClassName(this, gameActivity);
        // NEW_TASK is what lets the game live on a different display than the
        // task this launcher was started in. FLAG_ACTIVITY_MULTIPLE_TASK is
        // deliberately NOT set: the game activity is singleTask with its own
        // task affinity, so a second launch brings the running game forward
        // instead of creating a second NativeActivity in the same process
        // (the native engine keeps global state and cannot run twice).
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);

        Intent source = getIntent();
        if (source != null && source.getExtras() != null) {
            intent.putExtras(source.getExtras());
        }

        boolean openOnGlasses =
                XrealApplication.readBoolean(meta, XrealApplication.META_OPEN_ON_GLASSES, true);

        // setLaunchDisplayId() exists from API 26.
        if (openOnGlasses && Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            Display target = findExternalDisplay();
            if (target == null) {
                Log.i(TAG, "No external display found; starting on the phone screen.");
            } else if (startOnDisplay(intent, target)) {
                return;
            }
        }

        try {
            startActivity(intent);
        } catch (ActivityNotFoundException e) {
            Log.e(TAG, "Game activity not found: " + gameActivity, e);
        }
    }

    /**
     * Picks the display to open on: the system's preferred presentation
     * display if there is one, else any other usable non-default display.
     * Returns null when only the phone's own screen is available.
     */
    private Display findExternalDisplay() {
        DisplayManager dm = (DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
        if (dm == null) {
            return null;
        }

        // Sorted by the system in order of preference.
        Display found = firstUsable(dm.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION));
        if (found == null) {
            found = firstUsable(dm.getDisplays());
        }
        return found;
    }

    private static Display firstUsable(Display[] displays) {
        if (displays == null) {
            return null;
        }
        for (Display d : displays) {
            if (d == null || d.getDisplayId() == Display.DEFAULT_DISPLAY) {
                continue;
            }
            if (!d.isValid() || d.getState() == Display.STATE_OFF) {
                continue;
            }
            // Private displays belong to another app (e.g. its virtual
            // display); activities from this app cannot be started there.
            if ((d.getFlags() & Display.FLAG_PRIVATE) != 0) {
                continue;
            }
            return d;
        }
        return null;
    }

    /**
     * Tries to start the game on the given display. Returns true if the
     * start call was accepted, false if the caller should fall back to a
     * plain start on the phone screen.
     */
    @TargetApi(Build.VERSION_CODES.O)
    private boolean startOnDisplay(Intent intent, Display display) {
        int displayId = display.getDisplayId();

        if (!isStartAllowedOnDisplay(intent, displayId)) {
            Log.i(TAG, "This phone does not allow activities on display " + displayId
                    + " (" + display.getName() + "); starting on the phone screen. "
                    + "The system will mirror it to the glasses.");
            return false;
        }

        try {
            ActivityOptions options = ActivityOptions.makeBasic();
            options.setLaunchDisplayId(displayId);
            startActivity(intent, options.toBundle());
            Log.i(TAG, "Requested start on display " + displayId + " (" + display.getName() + ").");
            return true;
        } catch (SecurityException e) {
            Log.w(TAG, "Not permitted to start on display " + displayId + ": " + e.getMessage());
        } catch (ActivityNotFoundException e) {
            Log.w(TAG, "Game activity not found for display start: " + e.getMessage());
        } catch (IllegalArgumentException | IllegalStateException
                | UnsupportedOperationException e) {
            Log.w(TAG, "Start on display " + displayId + " is not supported here: " + e);
        }
        return false;
    }

    @TargetApi(Build.VERSION_CODES.O)
    private boolean isStartAllowedOnDisplay(Intent intent, int displayId) {
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                return Api29.isStartAllowed(this, displayId, intent);
            }
            // API 26-28 has no per-display query; the feature flag is the
            // only signal that secondary displays can host activities.
            return getPackageManager().hasSystemFeature(
                    PackageManager.FEATURE_ACTIVITIES_ON_SECONDARY_DISPLAYS);
        } catch (RuntimeException e) {
            Log.w(TAG, "Could not query display " + displayId + ": " + e);
            return false;
        }
    }

    /** Holds the API 29 call so older runtimes never resolve it. */
    @TargetApi(Build.VERSION_CODES.Q)
    private static final class Api29 {
        private Api29() {
        }

        static boolean isStartAllowed(Context context, int displayId, Intent intent) {
            ActivityManager am =
                    (ActivityManager) context.getSystemService(Context.ACTIVITY_SERVICE);
            return am != null && am.isActivityStartAllowedOnDisplay(context, displayId, intent);
        }
    }
}
