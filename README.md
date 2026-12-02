# Polyphase Build Target - XREAL Glasses

This addon adds an **XREAL Glasses** target to the Polyphase Packaging window.

XREAL One-series glasses (One, One Pro, 1S) are a USB-C display, so the game
itself runs on an Android phone with the engine's normal Android runtime. This
target changes how the app is packaged so that it behaves well with the glasses
plugged in. You configure a profile, press **Build**, and get an APK.

Tested with an XREAL 1S on a Pixel 10 Pro XL.

## What it changes compared to the Android target

- The game is drawn straight onto the glasses' display, at the glasses' own
  resolution, and the phone screen is left free. This works on phones that only
  mirror, which is most of them.
- Plugging the glasses in or pairing a controller no longer restarts the game.
- The screen stays awake while the game is in front.
- The game draws across the whole screen, including beside the camera cutout,
  so a mirrored picture is centred. Stereo 3D needs that.
- The permissions the head tracking addon needs are in the manifest.
- Other packages can bring their own Android pieces (Java, Gradle lines) and the
  project can ship files straight into the APK. See
  [Documentation/06-AndroidExtras.md](Documentation/06-AndroidExtras.md).

For head tracking and stereo 3D, install `com.polyphase.xr.xreal` as well. This
target compiles it into the app.

## Requirements

| Component | Notes |
|---|---|
| Android SDK | Set `ANDROID_SDK_ROOT` or `ANDROID_HOME`. Needs Platform 33, Build Tools, Platform-Tools. |
| Android NDK | 25.x, installed from Android Studio's SDK Manager. |
| CMake 3.22.1 | Also from the SDK Manager. |
| JDK 17 | Through `JAVA_HOME` or `PATH`. The engine's Android project uses Gradle 8.0, which does not run on JDK 20 or newer. |
| Git for Windows | On Windows only. The build script runs in Git Bash. |
| `adb` | Only for Run on Device. Comes with Platform-Tools. |

Installing Android Studio is the easy way to get all of the Android parts.

## Install

Copy this folder into `<Project>/Packages/` and reload native addons. Keep the
folder name as it is. The addon looks for its build script by that name.

## Build

1. **File > Build Profiles**
2. Add a profile and pick **Android > XREAL Glasses**.
3. Set **Application ID** and **App Label** under Target Options.
4. Press **Build**.

The APK lands in `<Project>/Build/Xreal/<Project>-xreal.apk`. The first build
compiles the engine for Android and takes a few minutes. Later ones are quick.

Make sure the project has a default scene. A new project has none and the app
will open on an empty screen.

## Documentation

| File | What is in it |
|---|---|
| [01-GettingStarted.md](Documentation/01-GettingStarted.md) | From a fresh machine to the app running in the glasses |
| [02-BuildOptions.md](Documentation/02-BuildOptions.md) | Every option in the profile |
| [03-OnThePhone.md](Documentation/03-OnThePhone.md) | Mirroring, opening on the glasses, controllers |
| [04-Troubleshooting.md](Documentation/04-Troubleshooting.md) | Build failures and things that go wrong on the phone |
| [05-HowItWorks.md](Documentation/05-HowItWorks.md) | What the build does, step by step, and the files involved |
| [06-AndroidExtras.md](Documentation/06-AndroidExtras.md) | Java, Gradle lines and raw files from other packages and the project |

## Limits

- Builds are signed with the debug key. That is fine for sideloading and not
  for a store.
- Command-line builds do not load addon build targets. Build from the editor.
- `bundleRelease` makes an `.aab`, which Run on Device cannot install.
- Addons are picked up from `<Project>/Packages/` only.
