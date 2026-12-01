// MSVC SDL deprecation suppression — every CRT call is bounds-checked.
#define _CRT_SECURE_NO_WARNINGS

/**
 * @file ComPolyphaseBuildTargetXreal.cpp
 * @brief XREAL glasses build-target addon for Polyphase Engine.
 *
 * Adds an "XREAL Glasses" entry to the editor's Build Profile dropdown that
 * produces an Android phone APK meant to be shown on XREAL One-series / 1S
 * AR glasses. The glasses are a plain USB-C DisplayPort display, so this
 * builds on the engine's existing Android NativeActivity / Vulkan runtime:
 * no new platform enum, no second renderer. The deltas vs. the built-in
 * Android target are:
 *
 *   - Stages the Android project outside the engine tree (under
 *     %LOCALAPPDATA%\PolyXreal\<project>\ on Windows, else
 *     <projectDir>/Intermediate/BuildTargets/Xreal/) instead of mutating
 *     <engineDir>/Standalone/Android in place.
 *   - Replaces the manifest with Overlay/AndroidManifest.xreal.xml: a
 *     resizeable landscape phone app whose game activity survives display
 *     plug/unplug and Bluetooth controller connects without a restart.
 *   - Adds a small Java overlay (Overlay/java): XrealLauncherActivity starts
 *     the game on the glasses display when the phone allows it, and
 *     XrealApplication applies FLAG_KEEP_SCREEN_ON to the game window.
 *   - Patches build.gradle's applicationId / namespace / versionCode /
 *     versionName / minSdk / targetSdk / compileSdk / abiFilters from
 *     per-profile options.
 *   - Regenerates Generated/AddonInject.cmake in PreCook so engine-target
 *     native addons (e.g. the com.polyphase.xr.xreal head-tracking addon)
 *     are compiled into libstandalone.so.
 *
 * Toolchain expectations:
 *   - Android SDK at $ANDROID_SDK_ROOT (or $ANDROID_HOME, or set per-profile).
 *     Must contain platform-tools/adb.
 *   - JDK 17 (Gradle 8.0 / Android Gradle Plugin 8.0.2 baseline).
 *   - The engine's Standalone/Android/gradlew exists; the addon does not
 *     vendor its own copy.
 *   - bash (Git for Windows on Windows) for Tools/build-xreal.sh.
 *
 * Not done here:
 *   - Stereo / side-by-side (3840x1080) rendering. The engine's Vulkan path
 *     renders one view.
 *   - Head tracking. That is the com.polyphase.xr.xreal runtime addon.
 *   - Release keystore signing; .aab install flow.
 */

#include "Plugins/PolyphasePluginAPI.h"
#include "Plugins/PolyphaseEngineAPI.h"

#if EDITOR
#include "Plugins/EditorUIHooks.h"
#include "Plugins/PolyphaseBuildTargetAPI.h"
#include "imgui.h"
#endif

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

static PolyphaseEngineAPI* sEngineAPI = nullptr;

#if EDITOR
namespace
{
    // ----- Helpers ----------------------------------------------------------

    std::string GetEnvOrEmpty(const char* name)
    {
        const char* v = std::getenv(name);
        return v ? std::string(v) : std::string();
    }

    bool FileExists(const std::string& path)
    {
        if (path.empty()) return false;
        FILE* f = std::fopen(path.c_str(), "rb");
        if (f) { std::fclose(f); return true; }
        return false;
    }

    // ----- Per-profile option keys -----------------------------------------

    constexpr const char* kAndroidSdkRootKey  = "xreal.androidSdkRoot";   // optional override; else ANDROID_SDK_ROOT / ANDROID_HOME
    constexpr const char* kAndroidNdkRootKey  = "xreal.androidNdkRoot";   // optional override; else Gradle's NDK resolution
    constexpr const char* kGradleTaskKey      = "xreal.gradleTask";       // assembleRelease | assembleDebug | bundleRelease
    constexpr const char* kApplicationIdKey   = "xreal.applicationId";    // e.g. "com.example.game"
    constexpr const char* kVersionCodeKey     = "xreal.versionCode";      // integer as string
    constexpr const char* kVersionNameKey     = "xreal.versionName";      // e.g. "1.0.0"
    constexpr const char* kAppLabelKey        = "xreal.appLabel";         // shown in launcher
    constexpr const char* kMinSdkKey          = "xreal.minSdk";           // engine template ships 24
    constexpr const char* kTargetSdkKey       = "xreal.targetSdk";
    constexpr const char* kCompileSdkKey      = "xreal.compileSdk";
    constexpr const char* kSigningModeKey     = "xreal.signingMode";      // debug | release (release = follow-up)
    constexpr const char* kDeviceSerialKey    = "xreal.deviceSerial";     // optional adb -s serial
    constexpr const char* kAbiFiltersKey      = "xreal.abiFilters";       // comma-separated NDK ABIs
    constexpr const char* kOpenOnGlassesKey   = "xreal.openOnGlasses";    // "1" | "0"
    constexpr const char* kKeepScreenOnKey    = "xreal.keepScreenOn";     // "1" | "0"

    constexpr const char* kGradleTaskDefault     = "assembleRelease";
    constexpr const char* kApplicationIdDefault  = "com.example.polyphasegame";
    constexpr const char* kVersionCodeDefault    = "1";
    constexpr const char* kVersionNameDefault    = "1.0.0";
    constexpr const char* kAppLabelDefault       = "Polyphase Game";
    constexpr const char* kMinSdkDefault         = "24";   // matches engine Standalone baseline
    constexpr const char* kTargetSdkDefault      = "33";
    constexpr const char* kCompileSdkDefault     = "33";
    constexpr const char* kSigningModeDefault    = "debug";
    // Phones that can drive XREAL glasses over USB-C DisplayPort are 64-bit
    // ARM, so one ABI keeps the APK small.
    constexpr const char* kAbiFiltersDefault     = "arm64-v8a";
    constexpr bool        kOpenOnGlassesDefault  = true;
    constexpr bool        kKeepScreenOnDefault   = true;

    std::string ReadOption(const PolyphaseBuildContext* ctx, const char* key, const char* fallback)
    {
        if (ctx == nullptr || ctx->GetProfileSetting == nullptr) return fallback ? fallback : "";
        char buf[512] = {0};
        if (ctx->GetProfileSetting(key, buf, sizeof(buf)) == 0 || buf[0] == '\0')
        {
            return fallback ? fallback : "";
        }
        return std::string(buf);
    }

    // Booleans are stored in the profile as "1" / "0". Anything unset or
    // unrecognised yields the fallback.
    bool ReadBoolOption(const PolyphaseBuildContext* ctx, const char* key, bool fallback)
    {
        const std::string v = ReadOption(ctx, key, "");
        if (v == "1" || v == "true")  return true;
        if (v == "0" || v == "false") return false;
        return fallback;
    }

    // Resolve the SDK root: profile option first, then ANDROID_SDK_ROOT,
    // then ANDROID_HOME. Empty string if none of those produce a value.
    std::string ResolveSdkRoot(const PolyphaseBuildContext* ctx)
    {
        std::string sdk = ReadOption(ctx, kAndroidSdkRootKey, "");
        if (!sdk.empty()) return sdk;
        sdk = GetEnvOrEmpty("ANDROID_SDK_ROOT");
        if (!sdk.empty()) return sdk;
        return GetEnvOrEmpty("ANDROID_HOME");
    }

    // Locate the addon's root on disk (the directory containing package.json).
    // Convention: the addon lives at <projectDir>/Packages/com.polyphase.build.target.xreal/.
    // The build context carries no addon path, so this is by convention.
    std::string ResolveAddonDir(const PolyphaseBuildContext* ctx)
    {
        if (ctx == nullptr || ctx->projectDir == nullptr) return std::string();
        return std::string(ctx->projectDir) +
               "/Packages/com.polyphase.build.target.xreal";
    }

    // ─── Addon CMake inject ─────────────────────────────────────────────────
    //
    // The engine's addon-target dispatch in ActionManager.cpp writes
    // Generated/AddonInject.mk + Generated/AddonPlugins.cpp for every addon
    // build target. That suits Makefile-driven console toolchains. This target
    // is CMake-Gradle under the hood: the Standalone Android CMakeLists
    // (Standalone/Android/app/src/main/cpp/CMakeLists.txt) include()s
    // <engineDir>/Standalone/Generated/AddonInject.cmake, which the engine only
    // writes from its built-in Platform::Android packaging path
    // (InjectNativeAddonsIntoCmake(..., "Android")). An addon target never
    // takes that path, so the file would be missing or stale and the link
    // would fail with `undefined symbol PolyphasePlugin_GetDesc_<addon>`
    // referenced from the freshly-written AddonPlugins.cpp.
    //
    // Fix: at PreCook time enumerate the project's Packages/ and emit a
    // matching AddonInject.cmake into <projectDir>/Generated/ and
    // <engineDir>/Standalone/Generated/ (the one the Android CMake reads).
    // The output format mirrors InjectNativeAddonsIntoCmake, including the
    // case-sensitive "Android" nativePerPlatform key.
    //
    // Known gap: the engine's registrar lists every engine-target addon it
    // knows, including ones that live only in the editor's installed-addon
    // cache. This scan only sees <projectDir>/Packages/. An engine-target
    // addon that is installed but not present under Packages/ would be in
    // AddonPlugins.cpp but not here, and the link would fail.

    // Launcher activity shipped in Overlay/java. Its package is fixed and does
    // not follow the applicationId.
    constexpr const char* kLauncherActivityClass = "com.polyphase.xreal.XrealLauncherActivity";

    // nativePerPlatform key for this target's runtime. Case-sensitive.
    constexpr const char* kNativePlatformKey = "Android";

    struct AddonInfo
    {
        std::string mId;
        std::string mSourceDir;     // "Source" by default
        std::string mAddonRoot;     // absolute, no trailing slash
        std::vector<std::string> mExtraDefines;
        std::vector<std::string> mExtraIncludeDirs;
        std::vector<std::string> mExtraLibDirs;
        std::vector<std::string> mExtraLibs;
    };

    void NormalizeSlashes(std::string& s)
    {
        for (char& c : s) if (c == '\\') c = '/';
        while (!s.empty() && s.back() == '/') s.pop_back();
    }

    bool SlurpFile(const std::string& path, std::string& out)
    {
        std::ifstream f(path, std::ios::binary);
        if (!f.is_open()) return false;
        std::stringstream ss; ss << f.rdbuf();
        out = ss.str();
        return true;
    }

    // Minimal JSON helpers — package.json is well-formed and producer-controlled
    // (editor scaffolder + hand edits), so we avoid pulling in a full parser.

    void SkipWhitespace(const std::string& j, size_t& i)
    {
        while (i < j.size() && (j[i] == ' ' || j[i] == '\t' || j[i] == '\n' || j[i] == '\r')) ++i;
    }

    bool ReadJsonString(const std::string& j, size_t& i, std::string& out)
    {
        SkipWhitespace(j, i);
        if (i >= j.size() || j[i] != '"') return false;
        ++i;
        out.clear();
        while (i < j.size() && j[i] != '"')
        {
            if (j[i] == '\\' && i + 1 < j.size())
            {
                char esc = j[i + 1];
                if      (esc == 'n')  out.push_back('\n');
                else if (esc == 't')  out.push_back('\t');
                else if (esc == 'r')  out.push_back('\r');
                else if (esc == '"')  out.push_back('"');
                else if (esc == '\\') out.push_back('\\');
                else if (esc == '/')  out.push_back('/');
                else                  out.push_back(esc);
                i += 2;
            }
            else { out.push_back(j[i]); ++i; }
        }
        if (i < j.size() && j[i] == '"') { ++i; return true; }
        return false;
    }

    // Find the value (start position) of an object key by scanning braces.
    // Returns the index of the char immediately after the colon — caller
    // SkipWhitespace's then reads. Returns std::string::npos when not found
    // or when the key lies in a deeper nested object.
    size_t FindObjectKey(const std::string& j, size_t objStart, const char* key)
    {
        if (objStart >= j.size() || j[objStart] != '{') return std::string::npos;
        size_t i = objStart + 1;
        int depth = 0;
        const std::string keyStr = key;
        while (i < j.size())
        {
            SkipWhitespace(j, i);
            if (i >= j.size()) break;
            if (j[i] == '}' && depth == 0) return std::string::npos;
            if (j[i] == '"')
            {
                std::string k;
                size_t before = i;
                if (!ReadJsonString(j, i, k)) { i = before + 1; continue; }
                SkipWhitespace(j, i);
                if (i >= j.size() || j[i] != ':') continue;
                ++i;
                if (depth == 0 && k == keyStr) return i;

                // Skip over the value at this nesting level. The simple
                // string-aware brace-tracker below is enough for our schema.
                SkipWhitespace(j, i);
                int localBrace = 0, localBracket = 0;
                bool inStr = false;
                while (i < j.size())
                {
                    char c = j[i];
                    if (inStr)
                    {
                        if (c == '\\' && i + 1 < j.size()) { i += 2; continue; }
                        if (c == '"') inStr = false;
                    }
                    else
                    {
                        if (c == '"') inStr = true;
                        else if (c == '{') ++localBrace;
                        else if (c == '}') { if (localBrace == 0) break; --localBrace; }
                        else if (c == '[') ++localBracket;
                        else if (c == ']') { if (localBracket == 0) break; --localBracket; }
                        else if (c == ',' && localBrace == 0 && localBracket == 0) { ++i; break; }
                    }
                    ++i;
                }
            }
            else { ++i; }
        }
        return std::string::npos;
    }

    void ReadStringArray(const std::string& j, size_t valStart, std::vector<std::string>& out)
    {
        size_t i = valStart;
        SkipWhitespace(j, i);
        if (i >= j.size() || j[i] != '[') return;
        ++i;
        while (i < j.size())
        {
            SkipWhitespace(j, i);
            if (i >= j.size() || j[i] == ']') return;
            std::string s;
            if (ReadJsonString(j, i, s)) out.push_back(std::move(s));
            else ++i;
            SkipWhitespace(j, i);
            if (i < j.size() && j[i] == ',') ++i;
        }
    }

    bool ReadStringField(const std::string& j, size_t objStart, const char* key, std::string& out)
    {
        size_t vs = FindObjectKey(j, objStart, key);
        if (vs == std::string::npos) return false;
        return ReadJsonString(j, vs, out);
    }

    size_t FindObjectStart(const std::string& j, size_t valStart)
    {
        size_t i = valStart;
        SkipWhitespace(j, i);
        if (i < j.size() && j[i] == '{') return i;
        return std::string::npos;
    }

    bool ParseAddonPackageJson(const std::string& jsonText,
                               const std::string& addonRoot,
                               AddonInfo& out)
    {
        size_t root = jsonText.find('{');
        if (root == std::string::npos) return false;

        if (!ReadStringField(jsonText, root, "name", out.mId) || out.mId.empty())
            return false;

        // Mirrors NativeModuleMetadata::ResolveExtras("Android"): the common
        // native.extra* arrays first, then nativePerPlatform.Android.extra*
        // appended.
        auto readExtras = [&](size_t obj) {
            auto readArr = [&](const char* k, std::vector<std::string>& dst) {
                size_t vs = FindObjectKey(jsonText, obj, k);
                if (vs != std::string::npos) ReadStringArray(jsonText, vs, dst);
            };
            readArr("extraDefines",     out.mExtraDefines);
            readArr("extraIncludeDirs", out.mExtraIncludeDirs);
            readArr("extraLibDirs",     out.mExtraLibDirs);
            readArr("extraLibs",        out.mExtraLibs);
        };

        out.mSourceDir = "Source";
        size_t nativeKey = FindObjectKey(jsonText, root, "native");
        if (nativeKey == std::string::npos)
        {
            // Non-native (Lua/asset-only) addons: nothing to compile.
            return false;
        }

        size_t nativeObj = FindObjectStart(jsonText, nativeKey);
        if (nativeObj == std::string::npos) return false;

        std::string target;
        if (ReadStringField(jsonText, nativeObj, "target", target) && target == "editor")
        {
            // Editor-only addons (this one included) don't ship in the APK.
            return false;
        }

        std::string sd;
        if (ReadStringField(jsonText, nativeObj, "sourceDir", sd) && !sd.empty())
            out.mSourceDir = sd;

        out.mAddonRoot = addonRoot;
        NormalizeSlashes(out.mAddonRoot);

        readExtras(nativeObj);

        // nativePerPlatform.Android.{extraDefines, extraIncludeDirs, extraLibDirs, extraLibs}.
        // The key is case-sensitive and must be exactly "Android": that is what
        // GetPlatformString(Platform::Android) returns and what the built-in
        // Android path passes to InjectNativeAddonsIntoCmake.
        size_t nppKey = FindObjectKey(jsonText, root, "nativePerPlatform");
        if (nppKey == std::string::npos) return true;
        size_t nppObj = FindObjectStart(jsonText, nppKey);
        if (nppObj == std::string::npos) return true;
        size_t androidKey = FindObjectKey(jsonText, nppObj, kNativePlatformKey);
        if (androidKey == std::string::npos) return true;
        size_t androidObj = FindObjectStart(jsonText, androidKey);
        if (androidObj == std::string::npos) return true;

        readExtras(androidObj);
        return true;
    }

    void GatherAddonSubdirs(const std::string& srcRoot, std::vector<std::string>& dirs)
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (!fs::is_directory(srcRoot, ec)) return;

        // Source/ itself if it has .cpp/.c, and any subdir (recursive) that does.
        auto hasCompileUnit = [](const fs::path& d) {
            std::error_code dec;
            for (auto const& e : fs::directory_iterator(d, dec))
            {
                if (!e.is_regular_file()) continue;
                const auto& p = e.path();
                if (p.extension() == ".cpp" || p.extension() == ".c") return true;
            }
            return false;
        };

        if (hasCompileUnit(srcRoot)) dirs.push_back(srcRoot);
        for (auto const& e : fs::recursive_directory_iterator(srcRoot, ec))
        {
            if (!e.is_directory()) continue;
            if (hasCompileUnit(e.path()))
            {
                std::string s = e.path().string();
                NormalizeSlashes(s);
                dirs.push_back(s);
            }
        }
    }

    bool EnumerateAddons(const std::string& packagesDir, std::vector<AddonInfo>& out)
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (!fs::is_directory(packagesDir, ec)) return false;

        for (auto const& e : fs::directory_iterator(packagesDir, ec))
        {
            if (!e.is_directory()) continue;
            std::string addonRoot = e.path().string();
            NormalizeSlashes(addonRoot);
            const std::string pkgJsonPath = addonRoot + "/package.json";
            std::string json;
            if (!SlurpFile(pkgJsonPath, json)) continue;
            AddonInfo info{};
            if (ParseAddonPackageJson(json, addonRoot, info))
            {
                out.push_back(std::move(info));
            }
        }
        return !out.empty();
    }

    std::string BuildAddonInjectCmake(const std::vector<AddonInfo>& addons,
                                      const std::string& registrarPath)
    {
        std::stringstream s;
        s << "# AUTO-GENERATED by com.polyphase.build.target.xreal PreCook.\n"
          << "# Mirrors ActionManager::InjectNativeAddonsIntoCmake. Read by\n"
          << "# <engineDir>/Standalone/Android/app/src/main/cpp/CMakeLists.txt.\n"
          << "# Regenerated on every build via Xreal_PreCook so add/remove of\n"
          << "# Packages/<id>/ takes effect on the next Build click.\n\n";

        s << "set(POLYPHASE_ADDON_SOURCE_DIRS";
        for (const AddonInfo& a : addons)
        {
            std::vector<std::string> dirs;
            const std::string srcRoot = a.mAddonRoot + "/" + a.mSourceDir;
            GatherAddonSubdirs(srcRoot, dirs);
            if (!dirs.empty()) s << "\n    # addon: " << a.mId;
            for (const std::string& d : dirs) s << "\n    \"" << d << "\"";
        }
        s << "\n)\n\n";

        s << "set(POLYPHASE_ADDON_INCLUDE_DIRS";
        for (const AddonInfo& a : addons)
        {
            s << "\n    \"" << a.mAddonRoot << "/" << a.mSourceDir << "\"";
            for (const std::string& inc : a.mExtraIncludeDirs)
            {
                std::string p = a.mAddonRoot + "/" + inc;
                NormalizeSlashes(p);
                s << "\n    \"" << p << "\"";
            }
        }
        s << "\n)\n\n";

        s << "set(POLYPHASE_ADDON_DEFINES";
        for (const AddonInfo& a : addons)
            for (const std::string& d : a.mExtraDefines)
                s << "\n    " << d;
        s << "\n)\n\n";

        s << "set(POLYPHASE_ADDON_LIB_DIRS";
        for (const AddonInfo& a : addons)
            for (const std::string& d : a.mExtraLibDirs)
            {
                std::string p = a.mAddonRoot + "/" + d;
                NormalizeSlashes(p);
                s << "\n    \"" << p << "\"";
            }
        s << "\n)\n\n";

        s << "set(POLYPHASE_ADDON_LIBS";
        for (const AddonInfo& a : addons)
            for (const std::string& l : a.mExtraLibs) s << "\n    " << l;
        s << "\n)\n\n";

        s << "set(POLYPHASE_ADDON_REGISTRAR \"" << registrarPath << "\")\n";
        return s.str();
    }

    int32_t Xreal_PreCook(const PolyphaseBuildContext* ctx)
    {
        if (ctx == nullptr || ctx->projectDir == nullptr)
        {
            if (ctx && ctx->Log) ctx->Log(POLYPHASE_BT_LOG_WARNING,
                "Xreal PreCook: missing ctx or projectDir; skipping AddonInject.cmake.");
            return 1;
        }

        std::string projectDir = ctx->projectDir;
        std::string engineDir  = ctx->engineDir ? ctx->engineDir : std::string();
        NormalizeSlashes(projectDir);
        NormalizeSlashes(engineDir);

        std::vector<AddonInfo> addons;
        EnumerateAddons(projectDir + "/Packages", addons);

        const std::string registrarPath = engineDir.empty()
            ? std::string("AddonPlugins.cpp")  // best-effort relative fallback
            : (engineDir + "/Standalone/Generated/AddonPlugins.cpp");

        const std::string cmake = BuildAddonInjectCmake(addons, registrarPath);

        auto writeFile = [&](const std::string& path) -> bool {
            namespace fs = std::filesystem;
            std::error_code ec;
            fs::create_directories(fs::path(path).parent_path(), ec);
            std::ofstream f(path, std::ios::trunc | std::ios::binary);
            if (!f.is_open()) return false;
            f << cmake;
            return true;
        };

        bool ok = true;
        const std::string projCmake = projectDir + "/Generated/AddonInject.cmake";
        if (!writeFile(projCmake))
        {
            if (ctx->Log)
            {
                char msg[768];
                std::snprintf(msg, sizeof(msg), "Xreal PreCook: failed to write %s",
                              projCmake.c_str());
                ctx->Log(POLYPHASE_BT_LOG_ERROR, msg);
            }
            ok = false;
        }

        if (!engineDir.empty())
        {
            const std::string mirrorCmake = engineDir + "/Standalone/Generated/AddonInject.cmake";
            if (!writeFile(mirrorCmake))
            {
                if (ctx->Log)
                {
                    char msg[768];
                    std::snprintf(msg, sizeof(msg), "Xreal PreCook: failed to mirror %s",
                                  mirrorCmake.c_str());
                    ctx->Log(POLYPHASE_BT_LOG_ERROR, msg);
                }
                ok = false;
            }
        }

        if (ok && ctx->Log)
        {
            char msg[512];
            std::snprintf(msg, sizeof(msg),
                "Xreal PreCook: emitted AddonInject.cmake for %zu addon(s).",
                addons.size());
            ctx->Log(POLYPHASE_BT_LOG_DEBUG, msg);
        }
        return ok ? 1 : 0;
    }

    // ----- Build-target callbacks ------------------------------------------

    // The real toolchain probe. Returns non-zero when usable; otherwise fills
    // `reason` with a user-readable explanation.
    int32_t ProbeToolchain(std::string& reason)
    {
        // Validate doesn't get a PolyphaseBuildContext, so this is env-only.
        // If the user set the profile's 'Android SDK Root' but not the env
        // var, the build itself (which does get a ctx) still picks up the
        // override. This catches the "no SDK anywhere" case.
        std::string sdk = GetEnvOrEmpty("ANDROID_SDK_ROOT");
        if (sdk.empty()) sdk = GetEnvOrEmpty("ANDROID_HOME");

        if (sdk.empty())
        {
            reason =
                "Android SDK not found. Set ANDROID_SDK_ROOT (or ANDROID_HOME) to your "
                "SDK install (Android Studio installs one). "
                "Download: https://developer.android.com/studio";
            return 0;
        }

#if defined(_WIN32)
        const char* exeSuffix = ".exe";
#else
        const char* exeSuffix = "";
#endif
        if (!FileExists(sdk + "/platform-tools/adb" + exeSuffix))
        {
            reason = "Android SDK root='" + sdk + "' but platform-tools/adb is missing. "
                     "Install 'Android SDK Platform-Tools' in the SDK Manager.";
            return 0;
        }

        // Gradle needs a JDK, found via JAVA_HOME or PATH. A JAVA_HOME that
        // holds bin/java is accepted without spawning anything. Otherwise run
        // `java -version` (rc 0 = a launcher exists). No version check here:
        // Gradle prints its own message on a mismatch.
        const std::string javaHome = GetEnvOrEmpty("JAVA_HOME");
        if (!javaHome.empty() && FileExists(javaHome + "/bin/java" + exeSuffix))
        {
            return 1;
        }

#if defined(_WIN32)
        const int javaRc = std::system("java -version >NUL 2>&1");
#else
        const int javaRc = std::system("java -version >/dev/null 2>&1");
#endif
        if (javaRc != 0)
        {
            reason =
                "JDK not found (JAVA_HOME has no bin/java and 'java -version' failed). "
                "Install JDK 17 and set JAVA_HOME or add its bin/ to PATH.";
            return 0;
        }

        return 1;
    }

    int32_t Xreal_Validate(char* outReason, size_t cap)
    {
        // The Packaging UI calls Validate while it draws, so the probe (file
        // checks and possibly a `java -version` process) must not run every
        // frame. Cache a pass for a minute and a failure for a few seconds,
        // so fixing the environment is picked up without restarting.
        using Clock = std::chrono::steady_clock;
        static bool              sHasResult = false;
        static int32_t           sResult    = 0;
        static std::string       sReason;
        static Clock::time_point sWhen;

        const Clock::time_point now = Clock::now();
        const auto maxAge = sResult ? std::chrono::seconds(60) : std::chrono::seconds(5);
        if (!sHasResult || (now - sWhen) > maxAge)
        {
            sReason.clear();
            sResult    = ProbeToolchain(sReason);
            sWhen      = now;
            sHasResult = true;
        }

        if (sResult == 0 && outReason != nullptr && cap > 0)
        {
            std::snprintf(outReason, cap, "%s", sReason.c_str());
        }
        return sResult;
    }

    // Build the command line that runs the addon's build script. Path
    // strategy mirrors PSP's Psp_GetCompileCommand: derive the addon root
    // from ctx->projectDir under the conventional Packages/<id>/ layout, then
    // shell out to the script with --key value args. On Windows we invoke
    // the .bat variant directly; on POSIX we run the .sh under bash.
    int32_t Xreal_GetCompileCommand(const PolyphaseBuildContext* ctx, char* outCmd, size_t cap)
    {
        if (ctx == nullptr || ctx->projectDir == nullptr) return 0;

        const std::string addonDir = ResolveAddonDir(ctx);
        const std::string sdkRoot  = ResolveSdkRoot(ctx);
        const std::string ndkRoot  = ReadOption(ctx, kAndroidNdkRootKey, "");
        const std::string gradleTask    = ReadOption(ctx, kGradleTaskKey,     kGradleTaskDefault);
        const std::string applicationId = ReadOption(ctx, kApplicationIdKey,  kApplicationIdDefault);
        const std::string appLabel      = ReadOption(ctx, kAppLabelKey,       kAppLabelDefault);
        const std::string versionCode   = ReadOption(ctx, kVersionCodeKey,    kVersionCodeDefault);
        const std::string versionName   = ReadOption(ctx, kVersionNameKey,    kVersionNameDefault);
        const std::string minSdk        = ReadOption(ctx, kMinSdkKey,         kMinSdkDefault);
        const std::string targetSdk     = ReadOption(ctx, kTargetSdkKey,      kTargetSdkDefault);
        const std::string compileSdk    = ReadOption(ctx, kCompileSdkKey,     kCompileSdkDefault);
        const std::string signingMode   = ReadOption(ctx, kSigningModeKey,    kSigningModeDefault);
        const std::string abiFilters    = ReadOption(ctx, kAbiFiltersKey,     kAbiFiltersDefault);
        const bool openOnGlasses        = ReadBoolOption(ctx, kOpenOnGlassesKey, kOpenOnGlassesDefault);
        const bool keepScreenOn         = ReadBoolOption(ctx, kKeepScreenOnKey,  kKeepScreenOnDefault);

#if defined(_WIN32)
        const std::string script = addonDir + "/Tools/build-xreal.bat";
#else
        const std::string script = addonDir + "/Tools/build-xreal.sh";
#endif
        if (!FileExists(script))
        {
            if (ctx->Log != nullptr)
            {
                char msg[1024];
                std::snprintf(msg, sizeof(msg),
                    "Xreal: build script not found at %s. The addon must be installed at "
                    "<Project>/Packages/com.polyphase.build.target.xreal/.", script.c_str());
                ctx->Log(POLYPHASE_BT_LOG_ERROR, msg);
            }
            return 0;
        }

        // Args-file dispatch.
        //
        // We learned the hard way that piping a long quoted arg list through
        // popen() → cmd /c → .bat → bash → script on Windows hits two
        // independent quote-mangling layers:
        //   1. cmd /c strips first + last `"` when the line has >2 quotes
        //      (documented behavior, workaroundable with an outer "" wrap).
        //   2. Git Bash (Cygwin/MSYS2 argv parser) doesn't use MS CRT rules
        //      — it has its own quote handling that splits `"Polyphase Game"`
        //      and merges adjacent `""` empty values into preceding strings.
        //
        // Sidestep both by writing args to a file. The compile command then
        // contains only short token-safe paths (no spaces inside any single
        // arg), making the cmd / Git Bash quote rules a no-op:
        //
        //   <bash> "<script>" --args-file "<argsfile>"
        //
        // The argsfile has KEY=VALUE pairs, one per line. Values are
        // preserved literally — spaces, backslashes, anything except
        // embedded newlines (none of our values have newlines).
        const std::string argsDir  = std::string(ctx->projectDir) + "/Intermediate/BuildTargets/Xreal";
        const std::string argsFile = argsDir + "/buildargs.txt";

        // Create the directory. A failure here shows up as the std::ofstream
        // open failing just below.
        {
            std::error_code ec;
            std::filesystem::create_directories(std::filesystem::path(argsDir), ec);
        }

        {
            // Binary mode so `\n` stays `\n` on Windows. Text mode would
            // translate to `\r\n`, and the bash reader would leave the
            // `\r` glued to every value — that trailing CR then ends up
            // inside sed-substituted strings (e.g. `namespace 'appid\r'`)
            // and Gradle's parser chokes on the mismatched quote.
            std::ofstream af(argsFile, std::ios::trunc | std::ios::binary);
            if (!af.is_open())
            {
                if (sEngineAPI) sEngineAPI->LogError(
                    "Xreal: could not open buildargs.txt for write.");
                return 0;
            }
            auto emit = [&](const char* key, const std::string& val) {
                if (val.empty()) return;
                af << key << "=" << val << "\n";
            };
            emit("PROJECT_DIR",        std::string(ctx->projectDir));
            emit("ENGINE_DIR",         ctx->engineDir         ? std::string(ctx->engineDir)         : std::string());
            emit("ADDON_DIR",          addonDir);
            emit("PACKAGE_OUTPUT_DIR", ctx->packageOutputDir  ? std::string(ctx->packageOutputDir)  : std::string());
            emit("PROJECT_NAME",       ctx->projectName       ? std::string(ctx->projectName)       : std::string("Polyphase"));
            emit("GRADLE_TASK",        gradleTask);
            emit("APPLICATION_ID",     applicationId);
            emit("APP_LABEL",          appLabel);
            emit("VERSION_CODE",       versionCode);
            emit("VERSION_NAME",       versionName);
            emit("MIN_SDK",            minSdk);
            emit("TARGET_SDK",         targetSdk);
            emit("COMPILE_SDK",        compileSdk);
            emit("SIGNING_MODE",       signingMode);
            emit("ANDROID_SDK_ROOT_OVR", sdkRoot);
            emit("ANDROID_NDK_ROOT_OVR", ndkRoot);
            emit("ABI_FILTERS",        abiFilters);
            af << "OPEN_ON_GLASSES=" << (openOnGlasses ? "1" : "0") << "\n";
            af << "KEEP_SCREEN_ON="  << (keepScreenOn  ? "1" : "0") << "\n";
            af << "FORCE_REBUILD="   << (ctx->forceRebuild ? "1" : "0") << "\n";
        }

        // Build the launcher command: just the script and the args file,
        // each quoted.
#if defined(_WIN32)
        // Outer wrap protects against cmd /c behavior 2 stripping first +
        // last `"`. With only 4 quotes total (script + argsfile pairs),
        // behavior 2 still strips the outer pair safely.
        std::snprintf(outCmd, cap,
            "\"\"%s\" --args-file \"%s\"\"",
            script.c_str(), argsFile.c_str());
#else
        std::snprintf(outCmd, cap,
            "bash \"%s\" --args-file \"%s\"",
            script.c_str(), argsFile.c_str());
#endif
        return 1;
    }

    int32_t Xreal_GetCompiledBinaryPath(const PolyphaseBuildContext* ctx, char* outPath, size_t cap)
    {
        if (ctx == nullptr || ctx->projectDir == nullptr || ctx->projectName == nullptr) return 0;

        // .aab when gradleTask = bundleRelease; .apk otherwise. The
        // descriptor's binaryExtension is just a hint to the engine UI —
        // GetCompiledBinaryPath is the source of truth for what the engine
        // copies into packageOutputDir, so we switch the extension here.
        const std::string gradleTask = ReadOption(ctx, kGradleTaskKey, kGradleTaskDefault);
        const char* ext = (gradleTask == "bundleRelease") ? ".aab" : ".apk";

        std::snprintf(outPath, cap, "%s/Build/Xreal/%s-xreal%s",
                      ctx->projectDir, ctx->projectName, ext);
        return 1;
    }

    int32_t Xreal_PostPackage(const PolyphaseBuildContext* ctx)
    {
        if (ctx == nullptr || ctx->packageOutputDir == nullptr) return 0;

        const std::string applicationId = ReadOption(ctx, kApplicationIdKey, kApplicationIdDefault);
        const std::string appLabel      = ReadOption(ctx, kAppLabelKey,      kAppLabelDefault);
        const std::string versionCode   = ReadOption(ctx, kVersionCodeKey,   kVersionCodeDefault);
        const std::string versionName   = ReadOption(ctx, kVersionNameKey,   kVersionNameDefault);
        const std::string gradleTask    = ReadOption(ctx, kGradleTaskKey,    kGradleTaskDefault);
        const bool openOnGlasses        = ReadBoolOption(ctx, kOpenOnGlassesKey, kOpenOnGlassesDefault);
        const bool keepScreenOn         = ReadBoolOption(ctx, kKeepScreenOnKey,  kKeepScreenOnDefault);
        const char* ext = (gradleTask == "bundleRelease") ? ".aab" : ".apk";

        std::string packageDir = ctx->packageOutputDir;
        NormalizeSlashes(packageDir);
        const std::string readmePath = packageDir + "/XREAL_README.txt";
        std::ofstream o(readmePath, std::ios::trunc);
        if (!o.is_open())
        {
            if (ctx->Log != nullptr)
            {
                char msg[512];
                std::snprintf(msg, sizeof(msg),
                    "Xreal: could not write %s. The APK is still valid; "
                    "this README is informational only.", readmePath.c_str());
                ctx->Log(POLYPHASE_BT_LOG_WARNING, msg);
            }
            return 1;
        }

        o << "Polyphase XREAL Glasses package\n"
          << "===============================\n\n"
          << "Target id            : polyphase.xreal\n"
          << "Gradle task          : " << gradleTask    << "\n"
          << "Application id       : " << applicationId << "\n"
          << "Version              : " << versionName   << " (code " << versionCode << ")\n"
          << "App label            : " << appLabel      << "\n"
          << "Open on glasses      : " << (openOnGlasses ? "yes" : "no") << "\n"
          << "Keep screen on       : " << (keepScreenOn  ? "yes" : "no") << "\n\n"
          << "Install on the phone:\n"
          << "  adb install -r \"" << packageDir
              << "/" << (ctx->projectName ? ctx->projectName : "Polyphase")
              << "-xreal" << ext << "\"\n"
          << "  adb shell am start -n " << applicationId << "/" << kLauncherActivityClass << "\n\n"
          << "Plug the glasses into the phone's USB-C port, then start the app.\n"
          << "If the phone lets apps open on an external display (for example Android 16\n"
          << "desktop mode on a Pixel 8 or newer) and 'Open on glasses' is on, the game\n"
          << "opens on the glasses. Otherwise it opens on the phone and is mirrored.\n\n"
          << "Launcher log (which display was picked, and why):\n"
          << "  adb logcat -s PolyphaseXreal\n"
          << "Engine log:\n"
          << "  adb logcat | grep -i Polyphase\n";
        o.close();

        if (ctx->Log != nullptr)
        {
            char msg[512];
            std::snprintf(msg, sizeof(msg),
                "Xreal: wrote %s", readmePath.c_str());
            ctx->Log(POLYPHASE_BT_LOG_DEBUG, msg);
        }
        return 1;
    }

    int32_t Xreal_RunOnDevice(const PolyphaseBuildContext* ctx, char* outCmd, size_t cap)
    {
        if (ctx == nullptr || ctx->projectDir == nullptr || ctx->projectName == nullptr) return 0;

        const std::string applicationId = ReadOption(ctx, kApplicationIdKey, kApplicationIdDefault);
        const std::string deviceSerial  = ReadOption(ctx, kDeviceSerialKey,  "");
        const std::string gradleTask    = ReadOption(ctx, kGradleTaskKey,    kGradleTaskDefault);

        // Bundle output isn't directly installable via adb install; tell the
        // user rather than fail opaquely.
        if (gradleTask == "bundleRelease")
        {
            std::snprintf(outCmd, cap,
                "echo \"Run on Device requires an APK (assembleRelease / assembleDebug). "
                "Bundle (.aab) builds need bundletool to extract a device-specific APK first.\" && exit 1");
            return 1;
        }

        char apkPath[1024];
        std::snprintf(apkPath, sizeof(apkPath),
            "%s/Build/Xreal/%s-xreal.apk",
            ctx->projectDir, ctx->projectName);

        const std::string serialArg = deviceSerial.empty()
            ? std::string()
            : (std::string(" -s ") + deviceSerial);

        // Start through the launcher activity so "Open on glasses display"
        // is honoured, exactly as a tap on the app icon would.
        std::snprintf(outCmd, cap,
            "adb%s install -r \"%s\" && adb%s shell am start -n %s/%s",
            serialArg.c_str(), apkPath,
            serialArg.c_str(), applicationId.c_str(), kLauncherActivityClass);
        return 1;
    }

    void Xreal_DrawProfileOptions(const PolyphaseBuildContext* ctx)
    {
        if (ctx == nullptr || ctx->SetProfileSetting == nullptr) return;

        auto textField = [&](const char* label, const char* key, const char* fallback,
                             size_t bufSize, const char* tooltip)
        {
            std::string current = ReadOption(ctx, key, fallback);
            // Stack-allocate per call so ImGui never sees a shared buffer.
            char buf[1024] = {0};
            const size_t cap = bufSize < sizeof(buf) ? bufSize : sizeof(buf);
            std::strncpy(buf, current.c_str(), cap - 1);
            if (ImGui::InputText(label, buf, cap))
            {
                ctx->SetProfileSetting(key, buf);
            }
            if (tooltip != nullptr && ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", tooltip);
        };

        auto checkBox = [&](const char* label, const char* key, bool fallback,
                            const char* tooltip)
        {
            bool value = ReadBoolOption(ctx, key, fallback);
            if (ImGui::Checkbox(label, &value))
            {
                ctx->SetProfileSetting(key, value ? "1" : "0");
            }
            if (tooltip != nullptr && ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", tooltip);
        };

        // ----- Identity --------------------------------------------------
        textField("Application ID", kApplicationIdKey, kApplicationIdDefault, 256,
                  "Android package id (e.g. com.example.game). Written to both "
                  "applicationId and namespace in build.gradle. Letters, digits and "
                  "'_' in at least two dot-separated segments.");
        textField("App Label", kAppLabelKey, kAppLabelDefault, 128,
                  "Name shown under the app icon on the phone. "
                  "Written to res/values/strings.xml as app_name.");
        textField("Version Name", kVersionNameKey, kVersionNameDefault, 32,
                  "Human-readable version string (e.g. 1.0.0). Written to build.gradle.");
        textField("Version Code", kVersionCodeKey, kVersionCodeDefault, 16,
                  "Whole number that must go up with every release. Written to build.gradle.");

        // ----- Glasses behaviour ------------------------------------------
        ImGui::Separator();
        checkBox("Open on glasses display", kOpenOnGlassesKey, kOpenOnGlassesDefault,
                 "On: when the app starts and an external display is connected, the game\n"
                 "is started on that display instead of the phone screen. This needs a\n"
                 "phone that lets apps open on an external display (for example Android 16\n"
                 "desktop mode on a Pixel 8 or newer). On other phones the game opens on\n"
                 "the phone and the system mirrors it to the glasses, same as Off.\n"
                 "Off: always start on the phone screen (mirrored).");
        checkBox("Keep screen on", kKeepScreenOnKey, kKeepScreenOnDefault,
                 "Holds FLAG_KEEP_SCREEN_ON on the game window so the display does not\n"
                 "dim or sleep while you play with a controller and never touch the phone.");

        // ----- Gradle task / signing --------------------------------------
        ImGui::Separator();
        {
            static const char* kTasks[] = { "assembleRelease", "assembleDebug", "bundleRelease" };
            std::string current = ReadOption(ctx, kGradleTaskKey, kGradleTaskDefault);
            int idx = 0;
            for (int i = 0; i < IM_ARRAYSIZE(kTasks); ++i)
            {
                if (current == kTasks[i]) { idx = i; break; }
            }
            if (ImGui::Combo("Gradle Task", &idx, kTasks, IM_ARRAYSIZE(kTasks)))
            {
                ctx->SetProfileSetting(kGradleTaskKey, kTasks[idx]);
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("assembleRelease (APK, default) | assembleDebug (APK, debuggable) | "
                                  "bundleRelease (AAB). bundleRelease disables Run on Device.");
        }
        {
            static const char* kModes[] = { "debug", "release" };
            std::string current = ReadOption(ctx, kSigningModeKey, kSigningModeDefault);
            int idx = 0;
            for (int i = 0; i < IM_ARRAYSIZE(kModes); ++i)
            {
                if (current == kModes[i]) { idx = i; break; }
            }
            if (ImGui::Combo("Signing Mode", &idx, kModes, IM_ARRAYSIZE(kModes)))
            {
                ctx->SetProfileSetting(kSigningModeKey, kModes[idx]);
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Every build is signed with the engine template's debug key, "
                                  "which is fine for sideloading. 'release' is a placeholder: "
                                  "release keystore signing is not wired yet.");
        }

        // ----- SDK levels ------------------------------------------------
        textField("Min SDK", kMinSdkKey, kMinSdkDefault, 8,
                  "Minimum Android API level. The engine template and the XREAL "
                  "launcher overlay are written for 24.");
        textField("Target SDK", kTargetSdkKey, kTargetSdkDefault, 8,
                  "Target API level. The engine template ships 33.");
        textField("Compile SDK", kCompileSdkKey, kCompileSdkDefault, 8,
                  "API level the app is compiled against. Must be 29 or higher for the "
                  "XREAL launcher overlay; the engine template ships 33.");

        // ----- ABI filters ------------------------------------------------
        textField("ABI Filters", kAbiFiltersKey, kAbiFiltersDefault, 128,
                  "Comma-separated NDK ABIs to package. Default 'arm64-v8a' covers every "
                  "phone that can drive the glasses over USB-C. Each extra ABI compiles "
                  "the whole engine again.\n"
                  "Check a phone with: adb shell getprop ro.product.cpu.abilist");

        // ----- Device / SDK overrides ------------------------------------
        ImGui::Separator();
        textField("Android SDK Root", kAndroidSdkRootKey, "", 512,
                  "Override for ANDROID_SDK_ROOT / ANDROID_HOME. Leave empty to use env vars.");
        textField("Android NDK Root", kAndroidNdkRootKey, "", 512,
                  "Optional NDK root override. Leave empty to let Gradle resolve it from the SDK.");
        textField("Device Serial (adb -s)", kDeviceSerialKey, "", 64,
                  "Optional adb serial for Run on Device (from `adb devices`). "
                  "Empty = whatever single device adb finds.");

        ImGui::Spacing();
        ImGui::TextDisabled("Builds the engine's Standalone/Android Gradle template from a staged copy;");
        ImGui::TextDisabled("the template itself is not modified. Needs the Android SDK + NDK, JDK 17");
        ImGui::TextDisabled("and bash (Git for Windows). Output: <project>/Build/Xreal/.");
    }

    // Canonical descriptor. Strings are deep-copied by the registry; this
    // static instance just needs to outlive the RegisterBuildTarget call.
    static PolyphaseBuildTargetDesc gXrealTarget{};
}
#endif // EDITOR

// ----- Plugin lifecycle -----------------------------------------------------

static int OnLoad(PolyphaseEngineAPI* api)
{
    sEngineAPI = api;
    if (api) api->LogDebug("com.polyphase.build.target.xreal loaded.");
    return 0;
}

static void OnUnload()
{
    if (sEngineAPI) sEngineAPI->LogDebug("com.polyphase.build.target.xreal unloaded.");
    sEngineAPI = nullptr;
}

static void RegisterTypes(void* /*nodeFactory*/) {}
static void RegisterScriptFuncs(lua_State* L) { (void)L; }

#if EDITOR
static void RegisterEditorUI(EditorUIHooks* hooks, uint64_t hookId)
{
    if (hooks == nullptr) return;

    if (hooks->RegisterBuildTarget == nullptr)
    {
        if (sEngineAPI)
        {
            sEngineAPI->LogWarning("com.polyphase.build.target.xreal: this engine "
                                   "build predates the build-target API (need plugin "
                                   "apiVersion >= 4). Target not registered.");
        }
        return;
    }

    gXrealTarget = {};
    gXrealTarget.apiVersion            = POLYPHASE_BUILD_TARGET_API_VERSION;
    gXrealTarget.targetId              = "polyphase.xreal";
    gXrealTarget.displayName           = "XREAL Glasses";
    gXrealTarget.iconText              = "";
    gXrealTarget.category              = "Android";
    // Platform::Android — same enum value the built-in Android target uses
    // (BuiltInBuildTargets.cpp registers it via Platform::Android). Cooking
    // and asset paths follow the existing Android path.
    gXrealTarget.basePlatform          = 2; /* Platform::Android (Windows=0, Linux=1, Android=2) */
    gXrealTarget.binaryExtension       = ".apk";
    gXrealTarget.requiresDocker        = 0;
    gXrealTarget.supportsRunOnDevice   = 1;
    // No emulator flow: the point of the target is a phone with glasses
    // plugged in, and the default ABI (arm64-v8a) does not run on an x86 AVD.
    gXrealTarget.supportsEmulator      = 0;
    gXrealTarget.Validate              = &Xreal_Validate;
    gXrealTarget.PreCook               = &Xreal_PreCook;
    gXrealTarget.CookAsset             = nullptr; // the stock Android cook is what the runtime reads
    gXrealTarget.GetCompileCommand     = &Xreal_GetCompileCommand;
    gXrealTarget.GetCompiledBinaryPath = &Xreal_GetCompiledBinaryPath;
    gXrealTarget.PostPackage           = &Xreal_PostPackage;
    gXrealTarget.RunOnDevice           = &Xreal_RunOnDevice;
    gXrealTarget.RunInEmulator         = nullptr;
    gXrealTarget.DrawProfileOptions    = &Xreal_DrawProfileOptions;
    gXrealTarget.SerializeProfileOptions   = nullptr;
    gXrealTarget.DeserializeProfileOptions = nullptr;
    // No platform extension dir: the target reuses the existing Android
    // runtime (PLATFORM_ANDROID=1, API_VULKAN=1) verbatim. The build script
    // applies every XREAL delta at the manifest / Java / gradle layer.
    gXrealTarget.platformExtensionDir = nullptr;

    hooks->RegisterBuildTarget(hookId, &gXrealTarget);
}
#endif

extern "C" POLYPHASE_PLUGIN_API int PolyphasePlugin_GetDesc(PolyphasePluginDesc* desc)
{
    if (desc == nullptr) return 1;
    desc->apiVersion          = POLYPHASE_PLUGIN_API_VERSION;
    desc->pluginName          = "com.polyphase.build.target.xreal";
    desc->pluginVersion       = "0.1.0";
    desc->OnLoad              = OnLoad;
    desc->OnUnload            = OnUnload;
    desc->Tick                = nullptr;
    desc->TickEditor          = nullptr;
    desc->RegisterTypes       = RegisterTypes;
    desc->RegisterScriptFuncs = RegisterScriptFuncs;
#if EDITOR
    desc->RegisterEditorUI    = RegisterEditorUI;
#else
    desc->RegisterEditorUI    = nullptr;
#endif
    desc->OnEditorPreInit     = nullptr;
    desc->OnEditorReady       = nullptr;
    return 0;
}
