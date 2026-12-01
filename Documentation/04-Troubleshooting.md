# Troubleshooting

## The target is not in the list

The addon did not load. Check the editor's log for a line about
`com.polyphase.build.target.xreal`. The usual causes:

- The folder was renamed. It has to be
  `<Project>/Packages/com.polyphase.build.target.xreal`.
- Native addons were not reloaded after copying it in.
- The addon failed to compile. The log shows the compiler output.

## Build fails straight away

| Message | Cause |
|---|---|
| Android SDK not found | Set `ANDROID_SDK_ROOT`, or fill in Android SDK Root in the profile. Restart the editor after changing environment variables. |
| JDK not found, or a Gradle error mentioning a class file version | Gradle 8.0 needs JDK 17. Point `JAVA_HOME` at one. JDK 20 and newer do not work. |
| bash not found | Install Git for Windows. |
| Build script not found | The addon folder was renamed or is not under `<Project>/Packages/`. |

## Build fails in the middle

- **`Could not receive a message from the daemon`**: Gradle ran out of memory or
  was killed. Close Android Studio and other heavy programs and build again.
- **An NDK or CMake error on the first build**: check NDK 25.x and CMake 3.22.1
  are installed in the SDK Manager.
- **`undefined reference to PolyphasePlugin_GetDesc_...`**: the list of addons
  compiled into the app is stale. Run **Tools > Addons > Regenerate Native Addon
  Dependencies** and build again.
- **Something that makes no sense after an engine update**: tick **Force
  Rebuild** once.

The staged Android project lives in `%LOCALAPPDATA%\PolyXreal\<Project>\` on
Windows. It is safe to delete.

## The app opens to a black screen and stays there

Two different causes.

**No default scene.** A new project has no default scene. Set one in the
project settings and rebuild.

**An old engine.** Engine builds from before the Android logging lock fix
freeze during startup. The log stops right after `Loading script: EngineStartup`
and the app sits on Android's splash screen. Update the engine.

To tell them apart:

```
adb logcat -s Polyphase:V
```

With a missing scene the log carries on and warns that no default scene was
found.

## The app closes when I plug in the glasses

It should not. If it does, the manifest overlay was not applied. Check the
build log for `applied XREAL manifest overlay`.

## Nothing shows in the glasses

- Does the phone's home screen show in the glasses? If not, the phone is not
  sending video. Try the cable the other way round, and check the phone model
  supports video over USB-C.
- If the home screen shows and the game does not, the game may have opened on
  the phone while the glasses are showing something else. Turn **Open on
  glasses display** off and rebuild to force mirroring.

## Tracking says "Glasses not found"

That belongs to the tracking addon. See its
`Documentation/05-Troubleshooting.md`.

## I need the log but the glasses are using the port

Set up wireless debugging before you plug the glasses in (Developer options >
Wireless debugging, then `adb pair` and `adb connect`). Or reproduce the
problem, plug the phone back into the computer, and read the log afterwards.
Android keeps the last several minutes.
