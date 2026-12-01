# Build options

These are under **Target Options** in a profile that uses the XREAL Glasses
target. They are saved with the profile.

## App

| Option | Default | What it controls |
|---|---|---|
| Application ID | `com.example.polyphasegame` | The Android package id. Two apps with the same id replace each other on the phone, so pick your own. |
| App Label | `Polyphase Game` | The name under the app icon. |
| Version Name | `1.0.0` | The version people see. |
| Version Code | `1` | A whole number that has to go up with every release you ship. |

## Glasses

| Option | Default | What it controls |
|---|---|---|
| Open on glasses display | on | Start the game on the glasses' display when the phone allows it. When it does not, the game opens on the phone and is mirrored. |
| Keep screen on | on | Stop the phone dimming or sleeping while the game is in front. The glasses go dark when the phone sleeps, so leave this on unless you have a reason. |

## Build

| Option | Default | What it controls |
|---|---|---|
| Gradle Task | `assembleRelease` | `assembleRelease` and `assembleDebug` make an APK. `bundleRelease` makes an `.aab` for a store. |
| Signing Mode | `debug` | Builds are signed with the debug key. Release signing is not wired in yet. |
| Min SDK | `24` | The oldest Android version the app installs on. |
| Target SDK | `33` | The Android version the app says it was made for. |
| Compile SDK | `33` | The SDK version it is built against. Has to be 29 or higher. |
| ABI Filters | `arm64-v8a` | Which processor types to build for, comma-separated. Phones that drive these glasses are all 64-bit ARM. |

## Tools

| Option | Default | What it controls |
|---|---|---|
| Android SDK Root | empty | Use this SDK and ignore `ANDROID_SDK_ROOT` / `ANDROID_HOME`. |
| Android NDK Root | empty | Use this NDK. Normally Gradle finds one in the SDK. |
| Device Serial (adb -s) | empty | Which phone Run on Device installs to, when more than one is connected. `adb devices` lists the serials. |

## Force Rebuild

**Force Rebuild** is in the Packaging window itself, next to Build, and applies
to every target. With this one it throws away the staged Android project and
starts clean. Use it after changing engine versions, or when a build fails in a
way that makes no sense.

## Run on Device

Ticking **Run on Device** installs the APK over `adb` after a successful build
and starts it. The phone has to be plugged into the computer for that, which
means the glasses are not plugged into the phone. It is still a quick way to
check that the app starts.
