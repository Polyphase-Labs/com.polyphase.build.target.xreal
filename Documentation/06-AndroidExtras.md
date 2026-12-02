# Android pieces from other packages

Some addons need more than native code on Android: a Java library, a Gradle
setting, a file in the APK that Polyphase does not cook. This target picks those
up from every package in the project.

## In a package

Give the package an `Android/` folder:

```
Packages/<id>/Android/
    java/                   Java sources, copied into the app as they are
    gradle-dependencies     lines added inside build.gradle's dependencies { }
    gradle-android          lines added inside build.gradle's android { }
```

All three are optional. The MediaPipe addon uses all of them:

`gradle-dependencies`
```
implementation 'com.google.mediapipe:tasks-vision:1.2.3'
```

`gradle-android`
```
androidResources {
    noCompress 'task', 'tflite'
}
```

Keep Java classes in a package of your own (`com.polyphase.mediapipe`, say), not
in the app's package. The app's package follows the Application ID, which
changes from project to project.

Native code reaches the Java classes through JNI. From a thread made in native
code, `FindClass` only sees Android's own classes, so load yours through the
activity's class loader. `Source/MediaPipeBridge.cpp` in the MediaPipe addon
shows how.

## In the project

Anything in the project's `AndroidAssets/` folder is copied into the APK's
assets as it is, keeping its folders. Use it for files the engine does not
cook, such as machine learning models. Read them with Android's AssetManager,
or from Java with `context.getAssets()`.

```
<project>/AndroidAssets/mediapipe/hand_landmarker.task
    -> assets/mediapipe/hand_landmarker.task in the APK
```

## Taking a package out

The Java copied from packages last time is listed in the staged build folder
and removed at the start of the next build, so a package you remove takes its
Java with it.
