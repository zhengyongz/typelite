@echo off
rem ============================================================
rem  TypeLite diagnostics collector (T-030e A4)
rem  One click -> collects everything needed for troubleshooting
rem  into a single file on your Desktop: typelite-diag.txt
rem  Safe: read-only collection, changes nothing.
rem ============================================================
setlocal
set "OUT=%USERPROFILE%\Desktop\typelite-diag.txt"
set "TLDIR=%APPDATA%\TypeLite"
set "DEST=%LOCALAPPDATA%\Programs\TypeLite"

echo == TypeLite diagnostics %DATE% %TIME% == > "%OUT%"

echo. >> "%OUT%"
echo ===== [1/5] Windows Application event log (recent errors, incl. crash Event 1000) ===== >> "%OUT%"
powershell -NoProfile -Command "try { Get-WinEvent -LogName Application -MaxEvents 500 | Where-Object { $_.Level -le 3 } | Select-Object -First 25 | ForEach-Object { $_.TimeCreated.ToString('yyyy-MM-dd HH:mm:ss'); $_.ProviderName; $_.Message; '----' } } catch { $_.Exception.Message }" >> "%OUT%" 2>nul

echo. >> "%OUT%"
echo ===== [2/5] TSF registration status ===== >> "%OUT%"
if exist "%DEST%\tl-tsf-register-check.exe" (
    "%DEST%\tl-tsf-register-check.exe" --status >> "%OUT%" 2>&1
) else (
    echo tl-tsf-register-check.exe not found in %DEST% >> "%OUT%"
)

echo. >> "%OUT%"
echo ===== [3/5] TypeLite logs and crash dumps ===== >> "%OUT%"
if exist "%TLDIR%" (
    echo Directory listing: >> "%OUT%"
    dir /s /b "%TLDIR%" >> "%OUT%" 2>nul
    echo. >> "%OUT%"
    for %%F in ("%TLDIR%\server.log" "%TLDIR%\log\*.log" "%TLDIR%\crash\tsf-crash.txt") do (
        if exist "%%F" (
            echo ----- %%F ----- >> "%OUT%"
            type "%%F" >> "%OUT%" 2>nul
            echo. >> "%OUT%"
        )
    )
) else (
    echo %TLDIR% does not exist >> "%OUT%"
)
echo Note: crash .dmp files are kept (do not fit in txt). >> "%OUT%"
echo If the problem involves a crash, also send the newest >> "%OUT%"
echo tsf-*.dmp from %%APPDATA%%\TypeLite\crash\ if any. >> "%OUT%"

echo. >> "%OUT%"
echo ===== [4/5] WER crash reports (if any) ===== >> "%OUT%"
powershell -NoProfile -Command "try { Get-ChildItem \"$env:LOCALAPPDATA\Microsoft\Windows\WER\ReportArchive\" -Directory -ErrorAction Stop | Where-Object { $_.Name -match 'typelite' } | Select-Object -First 5 | ForEach-Object { $_.Name; Get-Content (Join-Path $_.FullName 'Report.wer') -ErrorAction SilentlyContinue | Select-String -Pattern 'EventTime|Sig|AppName|FaultingModule' | Out-String } } catch { 'none found' }" >> "%OUT%" 2>nul

echo. >> "%OUT%"
echo ===== [5/5] Running processes ===== >> "%OUT%"
tasklist /FI "IMAGENAME eq typelite-server.exe" >> "%OUT%" 2>nul
tasklist /FI "IMAGENAME eq ctfmon.exe" >> "%OUT%" 2>nul

echo.
echo Done. Output file:
echo   %OUT%
echo Send this file back for troubleshooting.
echo (If a crash happened, also zip and send
echo  %APPDATA%\TypeLite\crash\ if it exists.)
echo.
pause
