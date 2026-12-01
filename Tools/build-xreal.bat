@echo off
REM build-xreal.bat
REM
REM Windows wrapper for build-xreal.sh. Locates a POSIX shell (Git Bash is the
REM usual one; MSYS2 / Cygwin also work) and forwards every arg unchanged.
REM Gradle itself runs natively on Windows. The bash layer only does the
REM staging / overlay / sed part, which is the same logic on every host.

setlocal enabledelayedexpansion

REM ----- locate bash --------------------------------------------------------

set "BASH_EXE="
set "USE_WSL="

REM 1. Git for Windows default locations. Preferred over PATH because
REM    bin\bash.exe puts its own coreutils first, and because the first
REM    bash.exe on PATH is often the WSL launcher in System32.
if exist "%ProgramFiles%\Git\bin\bash.exe" (
    set "BASH_EXE=%ProgramFiles%\Git\bin\bash.exe"
    goto :found
)
if exist "%ProgramFiles(x86)%\Git\bin\bash.exe" (
    set "BASH_EXE=%ProgramFiles(x86)%\Git\bin\bash.exe"
    goto :found
)
if exist "%LocalAppData%\Programs\Git\bin\bash.exe" (
    set "BASH_EXE=%LocalAppData%\Programs\Git\bin\bash.exe"
    goto :found
)

REM 2. PATH (MSYS2 / Cygwin / a Git install somewhere else). Skip the WSL
REM    launchers: they run inside the Linux distro and cannot take Windows
REM    paths.
for /f "delims=" %%I in ('where bash 2^>NUL') do (
    set "CANDIDATE=%%I"
    set "SKIP="
    if /i not "!CANDIDATE:\Windows\System32\=!"=="!CANDIDATE!" set "SKIP=1"
    if /i not "!CANDIDATE:\WindowsApps\=!"=="!CANDIDATE!" set "SKIP=1"
    if not defined SKIP (
        set "BASH_EXE=!CANDIDATE!"
        goto :found
    )
)

REM 3. WSL fallback (default distro). Last resort: the Android SDK and JDK
REM    must then live inside WSL, and paths in the args file are Windows
REM    paths, so this usually fails. Install Git for Windows instead.
where wsl >NUL 2>&1
if not errorlevel 1 (
    set "BASH_EXE=wsl"
    set "USE_WSL=1"
    goto :found
)

echo [xreal] ERROR: bash not found. Install Git for Windows: https://git-scm.com/download/win 1>&2
exit /b 10

:found

REM ----- locate the .sh script ---------------------------------------------

set "SCRIPT_DIR=%~dp0"
set "SH_SCRIPT=%SCRIPT_DIR%build-xreal.sh"

if not exist "%SH_SCRIPT%" (
    echo [xreal] ERROR: missing %SH_SCRIPT% 1>&2
    exit /b 11
)

REM ----- dispatch -----------------------------------------------------------

if defined USE_WSL (
    echo [xreal] WARNING: no Git Bash / MSYS2 bash found, falling back to WSL. 1>&2
    "%BASH_EXE%" bash "%SH_SCRIPT%" %*
) else (
    "%BASH_EXE%" "%SH_SCRIPT%" %*
)

exit /b %ERRORLEVEL%
