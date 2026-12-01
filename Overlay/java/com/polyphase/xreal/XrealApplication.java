package com.polyphase.xreal;

import android.app.Activity;
import android.app.Application;
import android.app.NativeActivity;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.Window;
import android.view.WindowManager;

/**
 * Application class installed by the Polyphase XREAL build target.
 *
 * Its one job is "Keep screen on": it adds FLAG_KEEP_SCREEN_ON to the window
 * of the engine's game activity (a NativeActivity) as that activity is
 * created. Doing it from here means the engine's PolyphaseActivity source is
 * left untouched, and the flag is applied no matter how the activity was
 * started (launcher, recents, or a restore after the process was killed).
 *
 * The package is fixed (com.polyphase.xreal) and does not follow the
 * applicationId, and nothing here references the R class or an engine class,
 * so changing Application ID in the build profile never touches this file.
 *
 * Java 8, no dependencies beyond the platform, minSdk 24.
 */
public final class XrealApplication extends Application
        implements Application.ActivityLifecycleCallbacks {

    static final String TAG = "PolyphaseXreal";

    /** Fully-qualified class name of the engine's game activity. */
    static final String META_GAME_ACTIVITY = "com.polyphase.xreal.GAME_ACTIVITY";
    /** "true" / "false": start the game on the glasses display when possible. */
    static final String META_OPEN_ON_GLASSES = "com.polyphase.xreal.OPEN_ON_GLASSES";
    /** "true" / "false": hold FLAG_KEEP_SCREEN_ON on the game window. */
    static final String META_KEEP_SCREEN_ON = "com.polyphase.xreal.KEEP_SCREEN_ON";

    private boolean mKeepScreenOn = true;

    @Override
    public void onCreate() {
        super.onCreate();
        mKeepScreenOn = readBoolean(readMetaData(this), META_KEEP_SCREEN_ON, true);
        registerActivityLifecycleCallbacks(this);
    }

    /** Application-level meta-data from the manifest; never null. */
    static Bundle readMetaData(Context context) {
        try {
            ApplicationInfo info = context.getPackageManager().getApplicationInfo(
                    context.getPackageName(), PackageManager.GET_META_DATA);
            if (info != null && info.metaData != null) {
                return info.metaData;
            }
        } catch (PackageManager.NameNotFoundException e) {
            Log.w(TAG, "Could not read application meta-data: " + e.getMessage());
        } catch (RuntimeException e) {
            Log.w(TAG, "Could not read application meta-data: " + e);
        }
        return new Bundle();
    }

    /**
     * Reads a boolean meta-data value. aapt stores "true"/"false" as a
     * boolean, but accept a string or integer too in case the manifest was
     * edited by hand.
     */
    static boolean readBoolean(Bundle meta, String key, boolean fallback) {
        if (meta == null || !meta.containsKey(key)) {
            return fallback;
        }
        Object value = meta.get(key);
        if (value instanceof Boolean) {
            return ((Boolean) value).booleanValue();
        }
        if (value instanceof Integer) {
            return ((Integer) value).intValue() != 0;
        }
        if (value instanceof String) {
            String s = ((String) value).trim();
            if (s.equalsIgnoreCase("true") || s.equals("1")) {
                return true;
            }
            if (s.equalsIgnoreCase("false") || s.equals("0")) {
                return false;
            }
        }
        return fallback;
    }

    /**
     * Lets the game draw under the camera cutout, so its picture is centred on the screen.
     * By default Android keeps a landscape window clear of the cutout, which leaves a black
     * strip down one side only; mirrored to the glasses in 3D mode, that shifts where the
     * picture is split between the eyes and they stop lining up.
     */
    private void applyFullScreen(Activity activity) {
        if (!(activity instanceof NativeActivity) || Build.VERSION.SDK_INT < Build.VERSION_CODES.P) {
            return;
        }
        Window window = activity.getWindow();
        if (window == null) {
            return;
        }
        WindowManager.LayoutParams params = window.getAttributes();
        int mode = Build.VERSION.SDK_INT >= Build.VERSION_CODES.R
                ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
                : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        if (params.layoutInDisplayCutoutMode != mode) {
            params.layoutInDisplayCutoutMode = mode;
            window.setAttributes(params);
        }
    }

    private void applyKeepScreenOn(Activity activity) {
        if (!mKeepScreenOn || !(activity instanceof NativeActivity)) {
            return;
        }
        Window window = activity.getWindow();
        if (window != null) {
            window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        }
    }

    @Override
    public void onActivityCreated(Activity activity, Bundle savedInstanceState) {
        applyFullScreen(activity);
        applyKeepScreenOn(activity);
    }

    @Override
    public void onActivityResumed(Activity activity) {
        // Idempotent. Covers a window that was recreated without onCreate.
        applyKeepScreenOn(activity);
    }

    @Override
    public void onActivityStarted(Activity activity) {
    }

    @Override
    public void onActivityPaused(Activity activity) {
    }

    @Override
    public void onActivityStopped(Activity activity) {
    }

    @Override
    public void onActivitySaveInstanceState(Activity activity, Bundle outState) {
    }

    @Override
    public void onActivityDestroyed(Activity activity) {
    }
}
