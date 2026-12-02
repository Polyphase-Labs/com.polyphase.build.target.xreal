package com.polyphase.xreal;

import android.app.Presentation;
import android.content.Context;
import android.hardware.display.DisplayManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Display;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.Window;
import android.view.WindowManager;

/**
 * The game activity used by the XREAL build target. It is the engine's own
 * activity with one addition: when an external display is attached, the game
 * is drawn on that display and the phone screen is left free.
 *
 * Most phones only mirror their screen to an external display. Mirroring
 * letterboxes the phone's wide picture inside the glasses' 16:9 one, and it
 * keeps the phone screen busy showing the game. Android does let any app put a
 * Presentation on an external display, mirroring or not, so that is what this
 * does: it opens a Presentation holding a SurfaceView and hands that surface
 * to the native engine in place of the activity's own.
 *
 * The engine never knows the difference. It is told its window went away and
 * a new one arrived, which is what happens when an app is sent to the
 * background and brought back. Unplugging the glasses, or switching them
 * between 2D and 3D (which makes the display vanish for a few seconds), hands
 * the phone's surface back the same way.
 *
 * ENGINE_ACTIVITY below is filled in by Tools/build-xreal.sh with the engine
 * activity's real class name.
 */
public class XrealGameActivity extends @@ENGINE_ACTIVITY@@
        implements DisplayManager.DisplayListener {

    private static final String TAG = XrealApplication.TAG;

    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private boolean mUseGlasses = true;
    private boolean mStarted = false;

    // The activity's own surface, as last reported by the system.
    private SurfaceHolder mPhoneHolder;
    private boolean mPhoneSized = false;
    private int mPhoneFormat;
    private int mPhoneWidth;
    private int mPhoneHeight;

    // The surface on the glasses, while a Presentation is up.
    private GlassesPresentation mPresentation;
    private SurfaceHolder mGlassesHolder;

    // Whichever of the two the native engine has been given, or null.
    private SurfaceHolder mNativeHolder;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        mUseGlasses = XrealApplication.readBoolean(
                XrealApplication.readMetaData(this), XrealApplication.META_OPEN_ON_GLASSES, true);
        super.onCreate(savedInstanceState);

        DisplayManager dm = (DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
        if (dm != null) {
            dm.registerDisplayListener(this, mHandler);
        }
    }

    @Override
    protected void onStart() {
        super.onStart();
        mStarted = true;
        showOnGlasses();
    }

    @Override
    protected void onStop() {
        mStarted = false;
        hideFromGlasses();
        super.onStop();
    }

    @Override
    protected void onDestroy() {
        DisplayManager dm = (DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
        if (dm != null) {
            dm.unregisterDisplayListener(this);
        }
        hideFromGlasses();
        super.onDestroy();
    }

    // ---- The activity's own surface -------------------------------------
    //
    // NativeActivity receives these for its window and passes them straight to
    // the engine. Here they are only passed on while the engine is drawing on
    // the phone.

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        mPhoneHolder = holder;
        mPhoneSized = false;
        if (mGlassesHolder == null) {
            super.surfaceCreated(holder);
            mNativeHolder = holder;
        }
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        mPhoneSized = true;
        mPhoneFormat = format;
        mPhoneWidth = width;
        mPhoneHeight = height;
        if (mNativeHolder == holder) {
            super.surfaceChanged(holder, format, width, height);
        }
    }

    @Override
    public void surfaceRedrawNeeded(SurfaceHolder holder) {
        if (mNativeHolder == holder) {
            super.surfaceRedrawNeeded(holder);
        }
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        if (mNativeHolder == holder) {
            super.surfaceDestroyed(holder);
            mNativeHolder = null;
        }
        mPhoneHolder = null;
        mPhoneSized = false;
    }

    // ---- The glasses' surface --------------------------------------------

    private void glassesSurfaceReady(SurfaceHolder holder, int format, int width, int height) {
        mGlassesHolder = holder;
        if (mNativeHolder != holder) {
            if (mNativeHolder != null) {
                super.surfaceDestroyed(mNativeHolder);
            }
            super.surfaceCreated(holder);
            mNativeHolder = holder;
            Log.i(TAG, "Drawing on the external display, " + width + "x" + height);
        }
        super.surfaceChanged(holder, format, width, height);
    }

    private void glassesSurfaceGone(SurfaceHolder holder) {
        if (mGlassesHolder != holder) {
            return;
        }
        mGlassesHolder = null;
        if (mNativeHolder == holder) {
            super.surfaceDestroyed(holder);
            mNativeHolder = null;
        }
        // Back to the phone screen, if it still has a surface to give.
        if (mPhoneHolder != null && mPhoneHolder.getSurface() != null
                && mPhoneHolder.getSurface().isValid()) {
            super.surfaceCreated(mPhoneHolder);
            mNativeHolder = mPhoneHolder;
            if (mPhoneSized) {
                super.surfaceChanged(mPhoneHolder, mPhoneFormat, mPhoneWidth, mPhoneHeight);
            }
            Log.i(TAG, "Drawing on the phone screen again");
        }
    }

    // ---- Showing and hiding the Presentation ------------------------------

    private void showOnGlasses() {
        if (!mUseGlasses || !mStarted || mPresentation != null) {
            return;
        }
        // Already on an external display (the launcher managed to start the
        // game there), so there is nothing to move.
        Display own = getWindowManager().getDefaultDisplay();
        if (own != null && own.getDisplayId() != Display.DEFAULT_DISPLAY) {
            return;
        }

        Display target = findExternalDisplay();
        if (target == null) {
            return;
        }

        GlassesPresentation presentation = new GlassesPresentation(this, target);
        try {
            presentation.show();
            mPresentation = presentation;
        } catch (WindowManager.InvalidDisplayException e) {
            // The display went away between finding it and using it.
            Log.w(TAG, "External display was not usable: " + e.getMessage());
        } catch (RuntimeException e) {
            Log.w(TAG, "Could not draw on the external display: " + e);
        }
    }

    private void hideFromGlasses() {
        GlassesPresentation presentation = mPresentation;
        mPresentation = null;
        if (presentation != null) {
            try {
                presentation.dismiss();
            } catch (RuntimeException e) {
                Log.w(TAG, "Closing the external display window failed: " + e);
            }
        }
    }

    private Display findExternalDisplay() {
        DisplayManager dm = (DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
        if (dm == null) {
            return null;
        }
        for (Display d : dm.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)) {
            if (d != null && d.getDisplayId() != Display.DEFAULT_DISPLAY && d.isValid()) {
                return d;
            }
        }
        return null;
    }

    @Override
    public void onDisplayAdded(int displayId) {
        showOnGlasses();
    }

    @Override
    public void onDisplayRemoved(int displayId) {
        GlassesPresentation presentation = mPresentation;
        if (presentation != null && presentation.getDisplay().getDisplayId() == displayId) {
            hideFromGlasses();
        }
    }

    @Override
    public void onDisplayChanged(int displayId) {
        // Android closes a Presentation by itself when its display changes
        // size. Notice that and put a new one up.
        GlassesPresentation presentation = mPresentation;
        if (presentation != null && !presentation.isShowing()) {
            mPresentation = null;
        }
        showOnGlasses();
    }

    /** A window on the external display holding nothing but the surface the engine draws on. */
    private final class GlassesPresentation extends Presentation implements SurfaceHolder.Callback {

        GlassesPresentation(Context outerContext, Display display) {
            super(outerContext, display);
        }

        @Override
        protected void onCreate(Bundle savedInstanceState) {
            super.onCreate(savedInstanceState);
            Window window = getWindow();
            if (window != null) {
                // Keys, the gamepad and touches all stay with the activity on
                // the phone, where the engine reads them.
                window.addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                        | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            }
            SurfaceView view = new SurfaceView(getContext());
            view.getHolder().addCallback(this);
            setContentView(view);
        }

        @Override
        public void surfaceCreated(SurfaceHolder holder) {
            // Wait for surfaceChanged, which carries the size.
        }

        @Override
        public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
            glassesSurfaceReady(holder, format, width, height);
        }

        @Override
        public void surfaceDestroyed(SurfaceHolder holder) {
            glassesSurfaceGone(holder);
        }

        @Override
        protected void onStop() {
            super.onStop();
            // Covers the system closing the window by itself.
            if (mPresentation == this) {
                mPresentation = null;
            }
        }
    }
}
