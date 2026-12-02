# How it works

The engine already knows how to build for Android. This addon reuses all of
that and changes a few files on the way through.

## The two halves

**The editor plugin** (`Source/ComPolyphaseBuildTargetXreal.cpp`) registers the
target, draws the options, checks the tools are installed, and works out the
command to run. It does no building itself.

**The build script** (`Tools/build-xreal.sh`, with a `.bat` wrapper for Windows)
does the work. The plugin writes the profile's options to a small file and runs
the script with it.

Keeping the work in a script means you can run it by hand:

```
bash Tools/build-xreal.sh --help
bash Tools/build-xreal.sh --args-file <file> --dry-run
```

`--dry-run` does everything except start Gradle, which is useful for looking at
what it produced.

## What a build does

1. **Cook.** The engine cooks the project's assets as it would for any Android
   build.
2. **List the addons.** The plugin writes `Generated/AddonInject.cmake`, the
   list of native addons to compile into the app. This is how the tracking addon
   gets in.
3. **Stage.** The script copies the engine's Android project
   (`Standalone/Android`) to a working folder. On Windows that is
   `%LOCALAPPDATA%\PolyXreal\<Project>\Android`, because the project's own path
   is often too long for the Android tools.
4. **Fix paths.** The copied CMake file pointed at the engine with relative
   paths. They are rewritten to absolute ones.
5. **Copy assets** into the app's `assets` folder.
6. **Apply the overlay.** See below.
7. **Patch Gradle** with the application id, versions, SDK levels and ABIs.
8. **Run Gradle.**
9. **Copy the result** to `<Project>/Build/Xreal/`.

## The overlay

Everything in `Overlay/` is laid over the staged project.

| File | What it does |
|---|---|
| `AndroidManifest.xreal.xml` | Replaces the manifest. Makes the launcher the entry point, lets the game activity survive display and controller changes, and declares the permissions. |
| `java/com/polyphase/xreal/XrealLauncherActivity.java` | The app's entry point. Looks for an external display, starts the game there if Android allows, and otherwise starts it normally. Then it finishes. It has no screen of its own. |
| `java/com/polyphase/xreal/XrealGameActivity.java` | The game activity. It is the engine's own activity plus one thing: when an external display is attached it opens a window there and gives that window's surface to the engine. |
| `java/com/polyphase/xreal/XrealApplication.java` | Sets two things on the game's window as it is created: keep the screen on, and draw into the camera cutout. |
| `res/values/strings.xml` | The app label. |

The manifest and strings contain placeholders written as a name between pairs
of at-signs. The script fills them in:

| Placeholder | Filled with |
|---|---|
| `APPLICATION_ID` | The profile's Application ID |
| `GAME_ACTIVITY` | `com.polyphase.xreal.XrealGameActivity` |
| `ENGINE_ACTIVITY` | The full class name of the engine's activity, read from the staged source. Written into `XrealGameActivity.java` as its base class. |
| `OPEN_ON_GLASSES` | `true` or `false` from the profile |
| `KEEP_SCREEN_ON` | `true` or `false` from the profile |
| `APP_LABEL` | The profile's App Label |

The build stops if any placeholder is left unfilled.

## Why a launcher activity

The engine's game activity is a `NativeActivity`. Which display an activity
opens on is decided by whoever starts it, so something has to run first and
make that choice. The launcher is that something. On phones with a desktop
mode it can start the game on the glasses outright. On the rest it starts the
game on the phone and `XrealGameActivity` moves the drawing across.

None of this edits the engine's own Java file. `XrealGameActivity` extends it,
which keeps the addon working across engine updates.

The game activity is declared `singleTask`, so tapping the icon while the game
is running brings it forward. The engine keeps global state and cannot run
twice in one process.

## Drawing on the glasses

The engine draws into whatever window Android gives its `NativeActivity`.
`XrealGameActivity` sits between the two. It sees every "your window was
created / resized / destroyed" call before the engine does and decides which
ones to pass on.

While the game is on the phone it passes them straight through. When an
external display appears it opens an Android `Presentation` on it, which is a
window any app may put on a second display, and then tells the engine its
window was destroyed and a new one created. The new one is the Presentation's.
The engine rebuilds its Vulkan surface for it, the same as it does when an app
comes back from the background.

Going back is the same in reverse.

Key presses and gamepad input stay with the activity on the phone, which is
where the engine reads them. The Presentation's window is marked as not taking
focus or touches.

## Changing things

- A new manifest entry or permission goes in `AndroidManifest.xreal.xml`.
- A new option needs four edits: a default and a draw call in the plugin, a line
  in the args file it writes, and handling in the script.
- Java that should run in the app goes under `Overlay/java/`. It is compiled
  with the rest of the Android project. Keep it to the platform classes. The
  staged project has no extra libraries.

## Files

```
package.json                              manifest and target metadata
Source/ComPolyphaseBuildTargetXreal.cpp   the editor plugin
Tools/build-xreal.sh                      the build script
Tools/build-xreal.bat                     finds bash on Windows and runs it
Overlay/                                  files laid over the Android project
Documentation/
```
