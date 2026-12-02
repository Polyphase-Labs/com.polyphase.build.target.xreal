#!/usr/bin/env bash
# build-xreal.sh
#
# Stages the engine's Standalone/Android project outside the engine tree,
# applies the XREAL manifest / Java / resource overlay, patches build.gradle
# from per-profile settings, runs Gradle, and copies the resulting APK into
# the project's Build/Xreal/ folder.
#
# Invoked by ComPolyphaseBuildTargetXreal::Xreal_GetCompileCommand.
#
# Two invocation styles:
#   build-xreal.sh --args-file <path>     KEY=VALUE per line (what the editor uses)
#   build-xreal.sh --key value ...        (manual / CI runs)
#
# Args (args-file key in brackets):
#   --project-dir        [PROJECT_DIR]          Absolute path to the project. Required.
#   --engine-dir         [ENGINE_DIR]           Absolute path to the engine root. Required.
#   --addon-dir          [ADDON_DIR]            Absolute path to this addon package. Required.
#   --package-output-dir [PACKAGE_OUTPUT_DIR]   Cooked-asset dir the engine filled. Required.
#   --project-name       [PROJECT_NAME]         Used for the APK file name.
#   --gradle-task        [GRADLE_TASK]          assembleRelease | assembleDebug | bundleRelease
#   --application-id     [APPLICATION_ID]       Android package id (com.example.game)
#   --app-label          [APP_LABEL]            Launcher label
#   --version-code       [VERSION_CODE]         Integer
#   --version-name       [VERSION_NAME]         Human version string
#   --min-sdk            [MIN_SDK]              Integer (engine template ships 24)
#   --target-sdk         [TARGET_SDK]           Integer
#   --compile-sdk        [COMPILE_SDK]          Integer
#   --signing-mode       [SIGNING_MODE]         debug | release (release not wired yet)
#   --android-sdk-root   [ANDROID_SDK_ROOT_OVR] SDK root override (empty = env var)
#   --android-ndk-root   [ANDROID_NDK_ROOT_OVR] NDK root override (empty = Gradle resolves)
#   --abi-filters        [ABI_FILTERS]          Comma-separated NDK ABIs
#   --open-on-glasses    [OPEN_ON_GLASSES]      0 | 1  launch the game on the glasses display
#   --keep-screen-on     [KEEP_SCREEN_ON]       0 | 1  FLAG_KEEP_SCREEN_ON on the game window
#   --force-rebuild      [FORCE_REBUILD]        0 | 1
#   --dry-run            [DRY_RUN=1]            Stage + overlay + patch, then stop before Gradle.
#   --help                                      Print this header and exit.
#
# Exit codes: 0 = success, non-zero on failure. Stderr is preserved.

set -euo pipefail

# On Windows the script may be started from a bash that inherited the plain
# Windows PATH (MSYS2 found via PATH, not a login shell). Put the POSIX tools
# first so `find`, `tar` and `sort` are not the System32 programs of the same
# name.
case "$(uname -s 2>/dev/null || echo unknown)" in
    MINGW*|MSYS*|CYGWIN*) [[ -d /usr/bin ]] && PATH="/usr/bin:$PATH" ;;
esac

usage() {
    # Print the comment header above (everything up to the first blank line).
    awk 'NR > 1 { if ($0 !~ /^#/) exit; sub(/^# ?/, ""); print }' "$0"
}

# ----- arg parse ------------------------------------------------------------
#
# Defaults below match the C++ ReadOption() defaults. If a key is missing from
# the args file or arg list, the script falls back to these.

PROJECT_DIR=""; ENGINE_DIR=""; ADDON_DIR=""; PACKAGE_OUTPUT_DIR=""
PROJECT_NAME="Polyphase"; GRADLE_TASK="assembleRelease"
APPLICATION_ID="com.example.polyphasegame"; APP_LABEL="Polyphase Game"
VERSION_CODE="1"; VERSION_NAME="1.0.0"
MIN_SDK="24"; TARGET_SDK="33"; COMPILE_SDK="33"
SIGNING_MODE="debug"; ANDROID_SDK_ROOT_OVR=""; ANDROID_NDK_ROOT_OVR=""
ABI_FILTERS="arm64-v8a"
OPEN_ON_GLASSES="1"; KEEP_SCREEN_ON="1"
FORCE_REBUILD="0"; DRY_RUN="0"

# Read KEY=VALUE pairs from a file into the script's vars. Skips blank lines
# and `#` comment lines. Values are everything after the first `=` (so values
# containing `=` are preserved). No quote stripping; values are literal.
load_args_file() {
    local file="$1"
    if [[ ! -f "$file" ]]; then
        echo "build-xreal.sh: args-file not found: $file" >&2
        exit 2
    fi
    local line key val
    while IFS= read -r line || [[ -n "$line" ]]; do
        # Strip a trailing carriage return (the C++ side writes the file in
        # binary mode, but a hand-edited file may have CRLF endings).
        line="${line%$'\r'}"
        [[ -z "$line" || "$line" == \#* ]] && continue
        key="${line%%=*}"
        val="${line#*=}"
        case "$key" in
            PROJECT_DIR)          PROJECT_DIR="$val" ;;
            ENGINE_DIR)           ENGINE_DIR="$val" ;;
            ADDON_DIR)            ADDON_DIR="$val" ;;
            PACKAGE_OUTPUT_DIR)   PACKAGE_OUTPUT_DIR="$val" ;;
            PROJECT_NAME)         PROJECT_NAME="$val" ;;
            GRADLE_TASK)          GRADLE_TASK="$val" ;;
            APPLICATION_ID)       APPLICATION_ID="$val" ;;
            APP_LABEL)            APP_LABEL="$val" ;;
            VERSION_CODE)         VERSION_CODE="$val" ;;
            VERSION_NAME)         VERSION_NAME="$val" ;;
            MIN_SDK)              MIN_SDK="$val" ;;
            TARGET_SDK)           TARGET_SDK="$val" ;;
            COMPILE_SDK)          COMPILE_SDK="$val" ;;
            SIGNING_MODE)         SIGNING_MODE="$val" ;;
            ANDROID_SDK_ROOT_OVR) ANDROID_SDK_ROOT_OVR="$val" ;;
            ANDROID_NDK_ROOT_OVR) ANDROID_NDK_ROOT_OVR="$val" ;;
            ABI_FILTERS)          ABI_FILTERS="$val" ;;
            OPEN_ON_GLASSES)      OPEN_ON_GLASSES="$val" ;;
            KEEP_SCREEN_ON)       KEEP_SCREEN_ON="$val" ;;
            FORCE_REBUILD)        FORCE_REBUILD="$val" ;;
            DRY_RUN)              DRY_RUN="$val" ;;
            *) echo "build-xreal.sh: unknown args-file key: $key" >&2 ;;
        esac
    done < "$file"
}

need_value() {
    if [[ $# -lt 2 ]]; then
        echo "build-xreal.sh: $1 needs a value" >&2
        exit 2
    fi
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        -h|--help)            usage; exit 0 ;;
        --dry-run)            DRY_RUN="1"; shift ;;
        --args-file)          need_value "$@"; load_args_file "$2"; shift 2 ;;
        --project-dir)        need_value "$@"; PROJECT_DIR="$2"; shift 2 ;;
        --engine-dir)         need_value "$@"; ENGINE_DIR="$2"; shift 2 ;;
        --addon-dir)          need_value "$@"; ADDON_DIR="$2"; shift 2 ;;
        --package-output-dir) need_value "$@"; PACKAGE_OUTPUT_DIR="$2"; shift 2 ;;
        --project-name)       need_value "$@"; PROJECT_NAME="$2"; shift 2 ;;
        --gradle-task)        need_value "$@"; GRADLE_TASK="$2"; shift 2 ;;
        --application-id)     need_value "$@"; APPLICATION_ID="$2"; shift 2 ;;
        --app-label)          need_value "$@"; APP_LABEL="$2"; shift 2 ;;
        --version-code)       need_value "$@"; VERSION_CODE="$2"; shift 2 ;;
        --version-name)       need_value "$@"; VERSION_NAME="$2"; shift 2 ;;
        --min-sdk)            need_value "$@"; MIN_SDK="$2"; shift 2 ;;
        --target-sdk)         need_value "$@"; TARGET_SDK="$2"; shift 2 ;;
        --compile-sdk)        need_value "$@"; COMPILE_SDK="$2"; shift 2 ;;
        --signing-mode)       need_value "$@"; SIGNING_MODE="$2"; shift 2 ;;
        --android-sdk-root)   need_value "$@"; ANDROID_SDK_ROOT_OVR="$2"; shift 2 ;;
        --android-ndk-root)   need_value "$@"; ANDROID_NDK_ROOT_OVR="$2"; shift 2 ;;
        --abi-filters)        need_value "$@"; ABI_FILTERS="$2"; shift 2 ;;
        --open-on-glasses)    need_value "$@"; OPEN_ON_GLASSES="$2"; shift 2 ;;
        --keep-screen-on)     need_value "$@"; KEEP_SCREEN_ON="$2"; shift 2 ;;
        --force-rebuild)      need_value "$@"; FORCE_REBUILD="$2"; shift 2 ;;
        *) echo "build-xreal.sh: unknown arg: $1 (try --help)" >&2; exit 2 ;;
    esac
done

missing_arg() {
    echo "build-xreal.sh: $1 is required (try --help)" >&2
    exit 2
}
[[ -z "$PROJECT_DIR"        ]] && missing_arg "PROJECT_DIR (--project-dir)"
[[ -z "$ENGINE_DIR"         ]] && missing_arg "ENGINE_DIR (--engine-dir)"
[[ -z "$ADDON_DIR"          ]] && missing_arg "ADDON_DIR (--addon-dir)"
[[ -z "$PACKAGE_OUTPUT_DIR" ]] && missing_arg "PACKAGE_OUTPUT_DIR (--package-output-dir)"

# ----- validate values that end up inside sed expressions / gradle ----------

# 1 / true / on / yes (any case) -> "true"; everything else -> "false".
to_bool() {
    case "$(printf '%s' "$1" | tr '[:upper:]' '[:lower:]')" in
        1|true|on|yes) echo "true" ;;
        *)             echo "false" ;;
    esac
}
OPEN_ON_GLASSES_BOOL="$(to_bool "$OPEN_ON_GLASSES")"
KEEP_SCREEN_ON_BOOL="$(to_bool "$KEEP_SCREEN_ON")"

if [[ ! "$APPLICATION_ID" =~ ^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$ ]]; then
    echo "[xreal] ERROR: Application ID '$APPLICATION_ID' is not a valid Android package id." >&2
    echo "[xreal]        Use at least two dot-separated segments of letters, digits and '_'," >&2
    echo "[xreal]        each starting with a letter (e.g. com.example.game)." >&2
    exit 9
fi
for _pair in "Version Code:$VERSION_CODE" "Min SDK:$MIN_SDK" "Target SDK:$TARGET_SDK" "Compile SDK:$COMPILE_SDK"; do
    if [[ ! "${_pair#*:}" =~ ^[0-9]+$ ]]; then
        echo "[xreal] ERROR: ${_pair%%:*} must be a whole number (got '${_pair#*:}')." >&2
        exit 9
    fi
done
if [[ "$VERSION_NAME" == *'"'* || "$VERSION_NAME" == *'|'* || "$VERSION_NAME" == *'\'* ]]; then
    echo "[xreal] ERROR: Version Name must not contain quotes, '|' or backslashes." >&2
    exit 9
fi
case "$GRADLE_TASK" in
    assembleRelease|assembleDebug|bundleRelease) ;;
    *) echo "[xreal] ERROR: unknown gradleTask: $GRADLE_TASK" >&2; exit 6 ;;
esac

echo "[xreal] project=$PROJECT_NAME task=$GRADLE_TASK appId=$APPLICATION_ID v=$VERSION_NAME ($VERSION_CODE)"
echo "[xreal] openOnGlasses=$OPEN_ON_GLASSES_BOOL keepScreenOn=$KEEP_SCREEN_ON_BOOL"

# ----- normalize path separators -------------------------------------------
#
# The engine passes paths with native separators (backslashes on Windows) and
# sometimes a trailing slash. Normalize every path arg to forward-slash,
# no-trailing-slash form so concatenation never yields mixed separators.
normalize_path() {
    local p="$1"
    p="${p//\\//}"
    while [[ "${p}" == *"/" && "${#p}" -gt 1 ]]; do
        p="${p%/}"
    done
    echo "$p"
}
PROJECT_DIR="$(normalize_path "$PROJECT_DIR")"
ENGINE_DIR="$(normalize_path "$ENGINE_DIR")"
ADDON_DIR="$(normalize_path "$ADDON_DIR")"
PACKAGE_OUTPUT_DIR="$(normalize_path "$PACKAGE_OUTPUT_DIR")"
[[ -n "$ANDROID_SDK_ROOT_OVR"  ]] && ANDROID_SDK_ROOT_OVR="$(normalize_path "$ANDROID_SDK_ROOT_OVR")"
[[ -n "$ANDROID_NDK_ROOT_OVR"  ]] && ANDROID_NDK_ROOT_OVR="$(normalize_path "$ANDROID_NDK_ROOT_OVR")"

# ----- SDK resolution ------------------------------------------------------

if [[ -n "$ANDROID_SDK_ROOT_OVR" ]]; then
    export ANDROID_SDK_ROOT="$ANDROID_SDK_ROOT_OVR"
elif [[ -z "${ANDROID_SDK_ROOT:-}" && -n "${ANDROID_HOME:-}" ]]; then
    export ANDROID_SDK_ROOT="$ANDROID_HOME"
fi
if [[ -z "${ANDROID_SDK_ROOT:-}" ]]; then
    if [[ "$DRY_RUN" == "1" ]]; then
        echo "[xreal] dry-run: ANDROID_SDK_ROOT not set (a real build would stop here)"
    else
        echo "[xreal] ERROR: ANDROID_SDK_ROOT (or ANDROID_HOME) not set." >&2
        exit 3
    fi
fi
if [[ -n "$ANDROID_NDK_ROOT_OVR" ]]; then
    export ANDROID_NDK_ROOT="$ANDROID_NDK_ROOT_OVR"
fi

# ----- staging dir ---------------------------------------------------------
#
# Windows MAX_PATH (260 chars) bites hard here. CMake encodes every source
# file's ABSOLUTE PATH into the .o path under
# `.cxx/<cfg>/<hash>/<abi>/CMakeFiles/<lib>.dir/<encoded-abs-source-path>.o`.
# Staging inside the project's Intermediate/ tree pushes those past MAX_PATH
# and ninja's mkdir() fails. On Windows we stage under
# %LOCALAPPDATA%\PolyXreal\<projName>\Android instead; on POSIX hosts we stay
# in-project where the user expects to find intermediate artifacts.
SRC_TEMPLATE="$ENGINE_DIR/Standalone/Android"

if [[ -n "${LOCALAPPDATA:-}" ]]; then
    STAGING_ROOT="$(normalize_path "$LOCALAPPDATA")/PolyXreal/$PROJECT_NAME"
    echo "[xreal] Windows host: staging under \$LOCALAPPDATA to avoid MAX_PATH (260 char) limits"
else
    STAGING_ROOT="$PROJECT_DIR/Intermediate/BuildTargets/Xreal"
fi
STAGING="$STAGING_ROOT/Android"
echo "[xreal] staging root: $STAGING_ROOT"

if [[ ! -d "$SRC_TEMPLATE" ]]; then
    echo "[xreal] ERROR: engine template missing: $SRC_TEMPLATE" >&2
    exit 4
fi

if [[ "$FORCE_REBUILD" == "1" && -d "$STAGING" ]]; then
    echo "[xreal] force-rebuild: removing $STAGING"
    rm -rf "$STAGING"
fi

mkdir -p "$STAGING_ROOT"

# Copy the template without its build caches. The engine's own Android target
# builds in place, so Standalone/Android usually carries app/.cxx, app/build
# and .gradle (well over a gigabyte, and full of absolute paths that are
# wrong for the staged copy). Cooked assets are staged separately below.
copy_template() {
    mkdir -p "$STAGING"
    if command -v tar >/dev/null 2>&1; then
        tar -C "$SRC_TEMPLATE" \
            --exclude='./app/.cxx' --exclude='./app/build' --exclude='./build' \
            --exclude='./.gradle' --exclude='./.idea' --exclude='./app/src/main/assets' \
            -cf - . | tar -C "$STAGING" -xf -
    else
        cp -a "$SRC_TEMPLATE/." "$STAGING/"
        rm -rf "$STAGING/app/.cxx" "$STAGING/app/build" "$STAGING/build" \
               "$STAGING/.gradle" "$STAGING/.idea" "$STAGING/app/src/main/assets"
    fi
}

if [[ ! -d "$STAGING" ]]; then
    echo "[xreal] staging $SRC_TEMPLATE -> $STAGING"
    copy_template
else
    # Reuse the staged tree (keeps Gradle / ninja incremental), but refresh the
    # small source-of-truth files so an engine update to PolyphaseActivity.java,
    # the CMakeLists or build.gradle is not silently ignored. cp -a preserves
    # mtimes, so unchanged files do not trigger recompiles.
    echo "[xreal] reusing staging; refreshing template sources"
    for _rel in app/src/main/java app/src/main/cpp app/src/main/res; do
        if [[ -d "$SRC_TEMPLATE/$_rel" ]]; then
            mkdir -p "$STAGING/$_rel"
            cp -a "$SRC_TEMPLATE/$_rel/." "$STAGING/$_rel/"
        fi
    done
    for _rel in app/build.gradle app/proguard-rules.pro build.gradle settings.gradle gradle.properties; do
        [[ -f "$SRC_TEMPLATE/$_rel" ]] && cp -a "$SRC_TEMPLATE/$_rel" "$STAGING/$_rel"
    done
fi

# The executable bit on gradlew does not always survive a copy on Windows.
chmod +x "$STAGING/gradlew" 2>/dev/null || true

# ----- patch cpp/CMakeLists.txt --------------------------------------------
#
# The engine's CMakeLists at app/src/main/cpp/CMakeLists.txt uses 6-level
# relative paths (../../../../../../External/Lua/*.c, etc.) that resolve to
# the engine root ONLY when the Android tree sits directly under
# <engineDir>/Standalone/. Rewrite them to absolute engine paths. Two forms
# exist; the longer `${CMAKE_CURRENT_SOURCE_DIR}/../..` form (used in EXISTS()
# guards) must be replaced first so it is not half-rewritten.
CPP_CMAKE="$STAGING/app/src/main/cpp/CMakeLists.txt"
if [[ -f "$CPP_CMAKE" ]]; then
    sed -i.bak \
        -e "s|\\\${CMAKE_CURRENT_SOURCE_DIR}/\.\./\.\./\.\./\.\./\.\./\.\./|${ENGINE_DIR}/|g" \
        -e "s|\.\./\.\./\.\./\.\./\.\./\.\./|${ENGINE_DIR}/|g" \
        "$CPP_CMAKE"
    rm -f "$CPP_CMAKE.bak"
    echo "[xreal] patched cpp/CMakeLists.txt relative paths -> $ENGINE_DIR/"
else
    echo "[xreal] ERROR: staged CMakeLists missing: $CPP_CMAKE" >&2
    exit 4
fi

# ----- stage Standalone/Generated/ files -----------------------------------
#
# The patched CMakeLists reads <engineDir>/Standalone/Generated/
# {EmbeddedScripts.cpp, AddonInject.cmake, AddonPlugins.cpp}. The engine
# writes these to <projectDir>/Generated/ during cook + addon regen (and this
# addon's PreCook writes AddonInject.cmake). The built-in Android target
# copies them across before Gradle; an addon target has to do it itself, or
# the link fails (gNumEmbeddedScripts / gEmbeddedScripts) and engine-target
# native addons drop out of the APK.
GEN_SRC_DIR="$PROJECT_DIR/Generated"
GEN_DST_DIR="$ENGINE_DIR/Standalone/Generated"

stage_generated() {
    local name="$1"
    local src="$GEN_SRC_DIR/$name"
    local dst="$GEN_DST_DIR/$name"
    if [[ "$DRY_RUN" == "1" ]]; then
        if [[ -f "$src" ]]; then
            echo "[xreal] dry-run: would stage Generated/$name"
        else
            echo "[xreal] dry-run: Generated/$name not present in project"
        fi
        return 0
    fi
    if [[ -f "$src" ]]; then
        cp -f "$src" "$dst"
        echo "[xreal] staged Generated/$name"
    elif [[ -f "$dst" ]]; then
        echo "[xreal] Generated/$name: project copy missing; using existing $dst"
    else
        echo "[xreal] Generated/$name: not present in project OR engine. Build may fail or link incomplete." >&2
    fi
}

[[ "$DRY_RUN" == "1" ]] || mkdir -p "$GEN_DST_DIR"
stage_generated "EmbeddedScripts.cpp"
stage_generated "EmbeddedScripts.h"
stage_generated "AddonInject.cmake"
stage_generated "AddonPlugins.cpp"

# ----- copy cooked assets -------------------------------------------------
#
# The engine cooks into PACKAGE_OUTPUT_DIR before calling the compile command.
# Mirror the built-in Android path: copy the package contents into
# app/src/main/assets, then duplicate Config.ini + <project>.octp into a
# <projectName>/ subdirectory so the runtime's "<projectName>/<file>" lookups
# resolve against AAssetManager.
ASSETS_DIR="$STAGING/app/src/main/assets"
mkdir -p "$ASSETS_DIR"

# Wipe stale assets so removed files don't survive into the new APK.
find "$ASSETS_DIR" -mindepth 1 -delete 2>/dev/null || true

if [[ -d "$PACKAGE_OUTPUT_DIR" ]]; then
    echo "[xreal] staging cooked assets from $PACKAGE_OUTPUT_DIR"
    cp -a "$PACKAGE_OUTPUT_DIR/." "$ASSETS_DIR/"

    SUB="$ASSETS_DIR/$PROJECT_NAME"
    mkdir -p "$SUB"
    for f in "Config.ini" "$PROJECT_NAME.octp"; do
        if [[ -f "$ASSETS_DIR/$f" ]]; then
            cp -f "$ASSETS_DIR/$f" "$SUB/$f"
        fi
    done
else
    echo "[xreal] WARNING: cooked-asset dir not found: $PACKAGE_OUTPUT_DIR" >&2
fi

# ----- overlay: java, manifest, strings, gradle ----------------------------

OVERLAY_DIR="$ADDON_DIR/Overlay"
MANIFEST_SRC="$OVERLAY_DIR/AndroidManifest.xreal.xml"
MANIFEST_DST="$STAGING/app/src/main/AndroidManifest.xml"
STRINGS_SRC="$OVERLAY_DIR/res/values/strings.xml"
STRINGS_DST="$STAGING/app/src/main/res/values/strings.xml"
JAVA_SRC="$OVERLAY_DIR/java"
JAVA_ROOT="$STAGING/app/src/main/java"
BUILD_GRADLE="$STAGING/app/build.gradle"

# Substitute an @@TOKEN@@ with a literal value. `|` is the sed delimiter, so
# escape backslash, `|` and `&` in the value.
substitute() {
    local file="$1"; local token="$2"; local value="$3"
    local v_escaped="${value//\\/\\\\}"
    v_escaped="${v_escaped//|/\\|}"
    v_escaped="${v_escaped//&/\\&}"
    sed -i.bak "s|$token|$v_escaped|g" "$file" && rm -f "$file.bak"
}

# Java overlay. These classes live in a fixed package (com.polyphase.xreal)
# that does not follow applicationId / namespace, the same way the engine's
# PolyphaseActivity keeps a fixed fully-qualified name, and they reference no
# R class, so changing Application ID never touches Java. The one tie to the
# engine is XrealGameActivity's base class, filled in below.
if [[ ! -d "$JAVA_SRC" ]]; then
    echo "[xreal] ERROR: java overlay missing: $JAVA_SRC" >&2
    exit 5
fi
rm -rf "$JAVA_ROOT/com/polyphase/xreal"
mkdir -p "$JAVA_ROOT"
cp -a "$JAVA_SRC/." "$JAVA_ROOT/"
echo "[xreal] applied java overlay (com.polyphase.xreal)"

# Find the engine's game activity and read its real package from the staged
# source, instead of hard-coding com.you.appname. If the engine ever moves or
# renames the package, the manifest follows.
GAME_ACTIVITY_FILE=""
while IFS= read -r _f; do
    case "$_f" in
        */com/polyphase/xreal/*) ;;
        *) GAME_ACTIVITY_FILE="$_f"; break ;;
    esac
done < <(find "$JAVA_ROOT" -type f -name 'PolyphaseActivity.java' 2>/dev/null)

if [[ -z "$GAME_ACTIVITY_FILE" ]]; then
    echo "[xreal] ERROR: PolyphaseActivity.java not found under $JAVA_ROOT" >&2
    exit 5
fi
GAME_ACTIVITY_PKG="$(sed -n 's/^[[:space:]]*package[[:space:]][[:space:]]*\([A-Za-z0-9_.]*\)[[:space:]]*;.*$/\1/p' "$GAME_ACTIVITY_FILE" | head -n 1)"
GAME_ACTIVITY_PKG="${GAME_ACTIVITY_PKG%$'\r'}"
if [[ -z "$GAME_ACTIVITY_PKG" ]]; then
    echo "[xreal] ERROR: could not read the package of $GAME_ACTIVITY_FILE" >&2
    exit 5
fi
ENGINE_ACTIVITY="$GAME_ACTIVITY_PKG.PolyphaseActivity"
echo "[xreal] engine activity: $ENGINE_ACTIVITY"

# XrealGameActivity extends the engine's activity, so its source needs the
# real class name written in before it will compile.
GAME_ACTIVITY_JAVA="$JAVA_ROOT/com/polyphase/xreal/XrealGameActivity.java"
if [[ ! -f "$GAME_ACTIVITY_JAVA" ]]; then
    echo "[xreal] ERROR: XrealGameActivity.java missing from the java overlay" >&2
    exit 5
fi
substitute "$GAME_ACTIVITY_JAVA" "@@ENGINE_ACTIVITY@@" "$ENGINE_ACTIVITY"
GAME_ACTIVITY="com.polyphase.xreal.XrealGameActivity"
echo "[xreal] game activity: $GAME_ACTIVITY"

# Manifest overlay: full replacement of the template manifest.
if [[ ! -f "$MANIFEST_SRC" ]]; then
    echo "[xreal] ERROR: manifest overlay missing: $MANIFEST_SRC" >&2
    exit 5
fi
cp -f "$MANIFEST_SRC" "$MANIFEST_DST"
substitute "$MANIFEST_DST" "@@APPLICATION_ID@@"  "$APPLICATION_ID"
substitute "$MANIFEST_DST" "@@GAME_ACTIVITY@@"   "$GAME_ACTIVITY"
substitute "$MANIFEST_DST" "@@OPEN_ON_GLASSES@@" "$OPEN_ON_GLASSES_BOOL"
substitute "$MANIFEST_DST" "@@KEEP_SCREEN_ON@@"  "$KEEP_SCREEN_ON_BOOL"
if grep -q '@@[A-Z_]*@@' "$MANIFEST_DST"; then
    echo "[xreal] ERROR: unsubstituted token left in $MANIFEST_DST:" >&2
    grep -n '@@[A-Z_]*@@' "$MANIFEST_DST" >&2 || true
    exit 5
fi
echo "[xreal] applied XREAL manifest overlay"

# strings.xml overlay (app_name). The label is escaped for XML and for
# Android string-resource syntax before it goes through substitute().
if [[ -f "$STRINGS_SRC" ]]; then
    # sed, not ${var//x/y}: bash 5.2 treats `&` in a pattern-substitution
    # replacement as "the matched text", older bash does not.
    # Order: Android escapes (backslash, quotes, leading @ or ?) first, then
    # the XML entities, which contain none of those characters.
    LABEL_XML="$(printf '%s' "$APP_LABEL" | sed \
        -e 's/\\/\\\\/g' \
        -e "s/'/\\\\'/g" \
        -e 's/"/\\"/g' \
        -e 's/^\([@?]\)/\\\1/' \
        -e 's/&/\&amp;/g' \
        -e 's/</\&lt;/g' \
        -e 's/>/\&gt;/g')"
    mkdir -p "$(dirname "$STRINGS_DST")"
    cp -f "$STRINGS_SRC" "$STRINGS_DST"
    substitute "$STRINGS_DST" "@@APP_LABEL@@" "$LABEL_XML"
fi

# Convert "arm64-v8a,armeabi-v7a" (comma list) into Gradle syntax
# ("arm64-v8a", "armeabi-v7a"). Whitespace around entries is stripped.
ABI_GRADLE=""
IFS=',' read -ra _abi_arr <<< "$ABI_FILTERS"
for _abi in "${_abi_arr[@]}"; do
    _abi="${_abi// /}"
    [[ -z "$_abi" ]] && continue
    if [[ ! "$_abi" =~ ^[A-Za-z0-9_-]+$ ]]; then
        echo "[xreal] ERROR: bad ABI filter entry: '$_abi'" >&2
        exit 9
    fi
    if [[ -z "$ABI_GRADLE" ]]; then
        ABI_GRADLE="\"$_abi\""
    else
        ABI_GRADLE="$ABI_GRADLE, \"$_abi\""
    fi
done
if [[ -z "$ABI_GRADLE" ]]; then
    echo "[xreal] ERROR: ABI Filters is empty." >&2
    exit 9
fi

# build.gradle patches: applicationId, namespace, version*, *Sdk, abiFilters.
# The template uses single-quoted strings for namespace, double-quoted for
# applicationId / versionName, and bare numerics for the rest. All values were
# validated above, so none of them can break out of the sed expression.
if [[ -f "$BUILD_GRADLE" ]]; then
    sed -i.bak \
        -e "s|namespace '[^']*'|namespace '$APPLICATION_ID'|g" \
        -e "s|applicationId \"[^\"]*\"|applicationId \"$APPLICATION_ID\"|g" \
        -e "s|versionCode [0-9][0-9]*|versionCode $VERSION_CODE|g" \
        -e "s|versionName \"[^\"]*\"|versionName \"$VERSION_NAME\"|g" \
        -e "s|minSdk [0-9][0-9]*|minSdk $MIN_SDK|g" \
        -e "s|targetSdk [0-9][0-9]*|targetSdk $TARGET_SDK|g" \
        -e "s|compileSdk [0-9][0-9]*|compileSdk $COMPILE_SDK|g" \
        -e "s|abiFilters .*|abiFilters $ABI_GRADLE|g" \
        "$BUILD_GRADLE"
    rm -f "$BUILD_GRADLE.bak"
    echo "[xreal] patched build.gradle (appId=$APPLICATION_ID, version=$VERSION_NAME/$VERSION_CODE, sdk=$MIN_SDK/$TARGET_SDK/$COMPILE_SDK, abi=$ABI_FILTERS)"
else
    echo "[xreal] ERROR: staged build.gradle missing: $BUILD_GRADLE" >&2
    exit 4
fi

# ----- Android pieces from other packages ----------------------------------
#
# Any package in the project can bring its own Android pieces in
# Packages/<id>/Android/:
#   java/                  Java sources, copied into the app
#   gradle-dependencies    lines added inside build.gradle's dependencies { }
#   gradle-android         lines added inside build.gradle's android { }
# The project's own AndroidAssets/ folder is copied into the APK's assets, for
# files the engine does not cook, such as machine learning models.
#
# The staged java folder is not wiped between builds, so the files copied last
# time are listed in a stamp and removed first. A package that is taken out of
# the project then takes its Java with it.

EXTRA_STAMP="$STAGING/.package-java-files"
if [[ -f "$EXTRA_STAMP" ]]; then
    while IFS= read -r _rel; do
        [[ -n "$_rel" ]] && rm -f "$JAVA_ROOT/$_rel"
    done < "$EXTRA_STAMP"
    rm -f "$EXTRA_STAMP"
fi

# Adds the lines of a file inside the first top-level "<block> {" of build.gradle.
add_to_gradle_block() {
    local block="$1"; local file="$2"
    awk -v block="$block" -v extra="$file" '
        !done && $0 ~ "^" block "[[:space:]]*\\{" {
            print
            while ((getline line < extra) > 0) { sub(/\r$/, "", line); print "    " line }
            close(extra)
            done = 1
            next
        }
        { print }
    ' "$BUILD_GRADLE" > "$BUILD_GRADLE.tmp" && mv "$BUILD_GRADLE.tmp" "$BUILD_GRADLE"
}

for _pkg in "$PROJECT_DIR"/Packages/*/; do
    _android="${_pkg}Android"
    [[ -d "$_android" ]] || continue
    _id="$(basename "$_pkg")"
    if [[ -d "$_android/java" ]]; then
        cp -a "$_android/java/." "$JAVA_ROOT/"
        (cd "$_android/java" && find . -type f -name '*.java' | sed 's|^\./||') >> "$EXTRA_STAMP"
        echo "[xreal] added Java from $_id"
    fi
    if [[ -f "$_android/gradle-dependencies" ]]; then
        add_to_gradle_block "dependencies" "$_android/gradle-dependencies"
        echo "[xreal] added Gradle dependencies from $_id"
    fi
    if [[ -f "$_android/gradle-android" ]]; then
        add_to_gradle_block "android" "$_android/gradle-android"
        echo "[xreal] added Gradle android settings from $_id"
    fi
done

if [[ -d "$PROJECT_DIR/AndroidAssets" ]]; then
    cp -a "$PROJECT_DIR/AndroidAssets/." "$ASSETS_DIR/"
    echo "[xreal] copied AndroidAssets into the APK"
fi

if [[ "$SIGNING_MODE" != "debug" ]]; then
    echo "[xreal] NOTE: signing mode '$SIGNING_MODE' is not wired yet; the template's debug signingConfig is used." >&2
fi

# ----- gradle build --------------------------------------------------------

GRADLE_TASKS="$GRADLE_TASK"
if [[ "$FORCE_REBUILD" == "1" ]]; then
    GRADLE_TASKS="clean $GRADLE_TASK"
fi

OUT_DIR="$PROJECT_DIR/Build/Xreal"

case "$GRADLE_TASK" in
    assembleRelease)
        SRC_APK="$STAGING/app/build/outputs/apk/release/Polyphase.apk"
        SRC_APK_ALT="$STAGING/app/build/outputs/apk/release/app-release.apk"
        DST="$OUT_DIR/$PROJECT_NAME-xreal.apk"
        ;;
    assembleDebug)
        SRC_APK="$STAGING/app/build/outputs/apk/debug/Polyphase.apk"
        SRC_APK_ALT="$STAGING/app/build/outputs/apk/debug/app-debug.apk"
        DST="$OUT_DIR/$PROJECT_NAME-xreal.apk"
        ;;
    bundleRelease)
        SRC_APK="$STAGING/app/build/outputs/bundle/release/app-release.aab"
        SRC_APK_ALT="$STAGING/app/build/outputs/bundle/release/standalone-release.aab"
        DST="$OUT_DIR/$PROJECT_NAME-xreal.aab"
        ;;
esac

if [[ "$DRY_RUN" == "1" ]]; then
    echo "[xreal] dry-run: staged project is at $STAGING"
    echo "[xreal] dry-run: would run ./gradlew $GRADLE_TASKS and copy the result to $DST"
    echo "[xreal] DRY RUN OK"
    exit 0
fi

cd "$STAGING"
echo "[xreal] running: ./gradlew $GRADLE_TASKS"
# shellcheck disable=SC2086  # GRADLE_TASKS is intentionally word-split
./gradlew $GRADLE_TASKS

# ----- locate + publish output --------------------------------------------

[[ ! -f "$SRC_APK" && -f "$SRC_APK_ALT" ]] && SRC_APK="$SRC_APK_ALT"
if [[ ! -f "$SRC_APK" ]]; then
    echo "[xreal] ERROR: build output not found: $SRC_APK" >&2
    echo "[xreal] check $STAGING/app/build/outputs/ for the actual filename." >&2
    exit 7
fi

mkdir -p "$OUT_DIR"
cp -f "$SRC_APK" "$DST"
echo "[xreal] BUILD OK: $DST"
