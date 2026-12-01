# Getting started

## 1. Install the Android tools

Install Android Studio, then open **More Actions > SDK Manager** and install:

- SDK Platforms: Android 13 (API 33)
- SDK Tools: Android SDK Build-Tools, NDK (Side by side) 25.x, CMake 3.22.1,
  Android SDK Platform-Tools

Set two environment variables and restart the editor so it sees them:

- `ANDROID_SDK_ROOT` to the SDK folder, for example
  `C:\Users\you\AppData\Local\Android\Sdk`
- `JAVA_HOME` to a JDK 17. Android Studio ships one in its `jbr` folder.

On Windows you also need Git for Windows. The build script is a bash script and
the addon runs it in Git Bash.

## 2. Install the addon

Copy `com.polyphase.build.target.xreal` into `<Project>/Packages/`. If you want
head tracking, copy `com.polyphase.xr.xreal` next to it.

In the editor: **Tools > Addons > Reload Native Addons**, then **Continue**.

## 3. Make a profile

1. **File > Build Profiles**
2. **Add Profile**, and choose **Android > XREAL Glasses** as the target.
3. Under Target Options set:
   - **Application ID**, for example `com.yourstudio.yourgame`. Keep it the
     same between builds or the phone treats each one as a different app.
   - **App Label**, the name under the icon.

The other options have sensible defaults. They are described in
[02-BuildOptions.md](02-BuildOptions.md).

If the profile shows a warning about the SDK or Java, the addon could not find
one of them. It tells you which.

## 4. Build

Press **Build**. Watch the log panel.

The first build compiles the whole engine for Android, which takes a few
minutes. After that only what changed is rebuilt, and a build is usually under a
minute.

When it finishes you will see a line like:

```
[xreal] BUILD OK: <Project>/Build/Xreal/<Project>-xreal.apk
```

## 5. Put it on the phone

Turn on USB debugging on the phone (Settings > About phone, tap Build number
seven times, then Settings > System > Developer options > USB debugging).

Plug the phone into the computer and either tick **Run on Device** in the
profile before building, or install by hand:

```
adb install -r "<Project>/Build/Xreal/<Project>-xreal.apk"
```

## 6. Plug in the glasses

Unplug the phone from the computer and plug the glasses into it. Wait until the
phone's screen appears in the glasses, then open the app.

That is the whole loop. What happens next on the phone is covered in
[03-OnThePhone.md](03-OnThePhone.md).
