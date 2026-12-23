@echo off
rem ============================================================
rem  TypeLite user-scope installer (T-030d) - NO admin required
rem  Installs to %LOCALAPPDATA%\Programs\TypeLite, registers
rem  the TSF service under HKCU, sets up logon auto-start.
rem
rem  Registration runs through tl-tsf-register-check.exe
rem  --install (prints HRESULTs + asserts registry keys),
rem  NOT regsvr32: /s swallows all errors and its COM
rem  apartment is not guaranteed ready - a silent failure
rem  here means "TypeLite" never shows in Win+Space
rem  (real-machine lesson, 2026-12-16).
rem ============================================================
setlocal
set "DEST=%LOCALAPPDATA%\Programs\TypeLite"
set "SRC=%~dp0"

echo Installing TypeLite to:
echo   %DEST%
echo.

if not exist "%DEST%" mkdir "%DEST%"

xcopy "%SRC%typelite-tsf.dll"          "%DEST%\" /Y /I /Q >nul || goto :fail
xcopy "%SRC%typelite-server.exe"       "%DEST%\" /Y /I /Q >nul || goto :fail
xcopy "%SRC%tl-tsf-register-check.exe" "%DEST%\" /Y /I /Q >nul || goto :fail
if exist "%SRC%tsf-probe.exe" xcopy "%SRC%tsf-probe.exe" "%DEST%\" /Y /I /Q >nul
xcopy "%SRC%dict\" "%DEST%dict\" /E /I /Y /Q >nul || goto :fail

rem --- Register the TSF text service (writes HKCU only) ---
"%DEST%\tl-tsf-register-check.exe" --install
if errorlevel 1 goto :fail

rem --- Engine host auto-start at logon ---
reg add "HKCU\Software\Microsoft\Windows\CurrentVersion\Run" /v TypeLite /t REG_SZ /d "\"%DEST%\typelite-server.exe\"" /f >nul || goto :fail

rem --- Start engine host now (dict pre-load, ~0.5s) ---
start "" /D "%DEST%" typelite-server.exe

echo.
echo Done. Next steps:
echo   1. If "TypeLite" does not show in the input list yet,
echo      sign out and back in once (or reboot).
echo   2. Win+Space to switch to TypeLite.
echo   3. Try:  wqvb [Space]  (ni hao by Wubi)
echo           nihao [Space]  (ni hao by Pinyin)
echo           zni            (reverse lookup, Wubi codes shown)
echo.
echo If "TypeLite" still does not appear in Win+Space, run:
echo   "%DEST%\tl-tsf-register-check.exe" --status
echo and send the full output back for troubleshooting.
echo.
echo User data (learned words) is kept in: %%APPDATA%%\TypeLite
echo.
pause
exit /b 0

:fail
echo.
echo INSTALL FAILED - see messages above.
echo Run this for a diagnostic report and send it back:
echo   "%DEST%\tl-tsf-register-check.exe" --status
pause
exit /b 1
