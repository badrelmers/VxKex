@echo off
SETLOCAL
CD /D "%~dp0"

rem i used this script to understand why chrome x32 v110 crashed under vxkex, it worked very well


REM check admin
REM fltmc >nul 2>&1 || ( color 4F & echo. & echo RUNME AS ADMIN & echo. & pause & exit )


rem ============================================================
rem Chrome + child-process Native API tracing with NtTrace
rem ============================================================
@rem NtTrace64.exe" -category ? cmd /c exit
@rem Valid categories:
@rem Atom
@rem Debug
@rem Device
@rem Environment
@rem File
@rem IoRing
@rem Job
@rem LPC
@rem Memory
@rem Object
@rem Other
@rem Process
@rem Registry
@rem Security
@rem Synchronization
@rem Time
@rem Transaction
@rem WNF
@rem WOW64
rem -------------------- CONFIGURATION -------------------------

rem Use NtTrace64.exe or NtTrace86.exe as appropriate.
rem Make sure the executable is in PATH or the current directory.
set "NTTRACE=NtTrace64.exe"

rem Available modes:
rem   FULL       = All Native API calls, no stacks (recommended first)
rem   PROCESS    = Process, memory, debug, security and job calls + stacks
rem   FILE_REG   = File, registry and environment calls
rem   FULL_STACK = Everything + stacks (very large/slow)

set "TRACE_MODE=FULL"
set "TRACE_MODE=PROCESS"

set "PROFILE=D:\zbala\dellllll_159_sandboxed_32"

rem set "APP=E:\archivosdeprogramas\GoogleChromePortable\_last\_chrome\_last\chrome_for_tests.exe"
set "APP=E:\archivosdeprogramas\GoogleChromePortable\_last\chrome_110_x32_vxkex\_\chrome_110_x32_vxkex.exe"
rem set "APP=E:\archivosdeprogramas\GoogleChromePortable\_last\chrome_159_x32_vxkex\_\chrome_159_x32_vxkex.exe"
rem set "APP=F:\_bin\_binz\+browsers\chrome\_chromium\chromium_162.0.8243.0_x32\chrome-win\chrome.exe"

rem Chrome arguments
set "APP_ARGS=--start-maximized --new-window --user-data-dir="%PROFILE%" --restore-last-session --no-default-browser-check --allow-file-access-from-files"

rem -------------------- DIRECTORIES ---------------------------

set "BASEDIR=%~dp0"
set "LOGDIR=%BASEDIR%NtTrace_log"

if not exist "%LOGDIR%" md "%LOGDIR%"
if not exist "%PROFILE%" md "%PROFILE%"

rem -------------------- VALIDATION -----------------------------

if not exist "%APP%" (
    echo ERROR: Chrome executable not found:
    echo "%APP%"
    pause
    exit /b 1
)

where "%NTTRACE%" >nul 2>&1
if errorlevel 1 (
    echo ERROR: NtTrace executable not found:
    echo "%NTTRACE%"
    echo.
    echo Set NTTRACE to its full path or add its directory to PATH.
    pause
    exit /b 1
)

rem -------------------- TIMESTAMP ------------------------------

set "NOW="

for /f "tokens=2 delims==" %%I in ('wmic os get LocalDateTime /value 2^>nul ^| find "="') do set "NOW=%%I"

if defined NOW (
    set "STAMP=%NOW:~0,8%_%NOW:~8,6%"
) else (
    set "STAMP=%RANDOM%_%RANDOM%"
)

set "OUT=%LOGDIR%\NtTrace_Chrome_%TRACE_MODE%_%STAMP%.log"

rem -------------------- DISPLAY --------------------------------

echo.
echo ============================================================
echo Chrome NtTrace diagnostic
echo ============================================================
echo Mode       : %TRACE_MODE%
echo Executable : %APP%
echo Profile    : %PROFILE%
echo Log        : %OUT%
echo.
echo IMPORTANT:
echo Close other Chrome instances using this test profile.
echo Do not use the same profile simultaneously.
echo.
echo Starting Chrome under NtTrace...
echo ============================================================
echo.

rem -------------------- EXECUTE --------------------------------

if /I "%TRACE_MODE%"=="FULL" goto RUN_FULL
if /I "%TRACE_MODE%"=="PROCESS" goto RUN_PROCESS
if /I "%TRACE_MODE%"=="FILE_REG" goto RUN_FILE_REG
if /I "%TRACE_MODE%"=="FULL_STACK" goto RUN_FULL_STACK

echo ERROR: Invalid TRACE_MODE: %TRACE_MODE%
pause
exit /b 1

:RUN_FULL

rem Trace all Native API categories and all child processes.
rem PID/TID/timestamps make it possible to correlate events.

rem "%NTTRACE%" -pid -tid -time -delta -totals -out "%OUT%" "%APP%" %APP_ARGS%
"%NTTRACE%" -pid -tid -time -delta -out "%OUT%" "%APP%" %APP_ARGS%
goto FINISHED

:RUN_PROCESS

rem Focus on process lifecycle, memory, debug and sandbox-related APIs.
rem Stack traces help identify who called these functions.

rem "%NTTRACE%" -filter Process,Memory,Debug,Security,Job,WOW64 -pid -tid -time -delta -totals -stack -out "%OUT%" "%APP%" %APP_ARGS%
"%NTTRACE%" -filter Process,Memory,Debug,Security,Job,WOW64 -pid -tid -time -delta -stack -out "%OUT%" "%APP%" %APP_ARGS%
goto FINISHED

:RUN_FILE_REG

rem Useful for file-system, configuration and environment problems.

rem "%NTTRACE%" -filter File,Registry,Environment -pid -tid -time -delta -totals -stack -out "%OUT%" "%APP%" %APP_ARGS%
"%NTTRACE%" -filter File,Registry,Environment -pid -tid -time -delta -stack -out "%OUT%" "%APP%" %APP_ARGS%
goto FINISHED

:RUN_FULL_STACK

rem Extremely verbose: stack traces for all traced Native API calls.
rem Use only when a smaller trace is insufficient.

rem "%NTTRACE%" -pid -tid -time -delta -totals -stack -out "%OUT%" "%APP%" %APP_ARGS%
"%NTTRACE%" -pid -tid -time -delta -stack -out "%OUT%" "%APP%" %APP_ARGS%
goto FINISHED

:FINISHED

set "TRACE_RC=%ERRORLEVEL%"

echo.
echo ============================================================
echo NtTrace finished.
echo Exit code : %TRACE_RC%
echo Log file  : %OUT%
echo ============================================================
echo.



if not "%DoNotPause%"=="yes" pause
