@echo off
rem ============================================================
rem  TypeLite user-scope uninstaller (T-030d) - NO admin required
rem  Gracefully stops the engine host (persists user dict),
rem  unregisters the TSF service, removes autostart + files.
rem  User dictionary in %APPDATA%\TypeLite is KEPT.
rem ============================================================
setlocal
set "DEST=%LOCALAPPDATA%\Programs\TypeLite"

if not exist "%DEST%\typelite-tsf.dll" (
    echo TypeLite is not installed ^(nothing at %DEST%^).
    pause
    exit /b 0
)

echo Tip: switch to another input method (Win+Space) and close
echo apps that used TypeLite, otherwise locked files may remain.
echo.

rem --- Graceful stop: engine persists user dict on SHUTDOWN ---
if exist "%DEST%\tsf-probe.exe" (
    "%DEST%\tsf-probe.exe" --shutdown
) else (
    taskkill /IM typelite-server.exe >nul 2>nul
)

rem --- Unregister TSF service (HKCU) ---
rem    Prefer the visible tool (HRESULTs + cleanup assertion);
rem    fall back to regsvr32 for directories installed by an
rem    older build whose tool only knew the no-arg test mode.
if exist "%DEST%\tl-tsf-register-check.exe" (
    "%DEST%\tl-tsf-register-check.exe" --uninstall
    if errorlevel 1 regsvr32 /u /s "%DEST%\typelite-tsf.dll"
) else (
    regsvr32 /u /s "%DEST%\typelite-tsf.dll"
)

rem --- Remove logon autostart ---
reg delete "HKCU\Software\Microsoft\Windows\CurrentVersion\Run" /v TypeLite /f >nul 2>nul

rem --- Remove files ---
rmdir /s /q "%DEST%"

if exist "%DEST%" (
    echo.
    echo Some files were locked by running apps.
    echo Reboot, run this uninstaller again to clean up.
) else (
    echo.
    echo TypeLite uninstalled.
)
echo User dictionary kept in: %%APPDATA%%\TypeLite
echo.
pause
exit /b 0
