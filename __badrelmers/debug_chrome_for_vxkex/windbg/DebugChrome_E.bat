@echo off
SETLOCAL
CD /D "%~dp0"

set "curr_dir=%~dp0"


rem i used "F:\_bin2\+visual_studio\_SDK_10\+SDK 10.0.10586.212 NEVER DELETE IT" its debugger worked very well when debugging why chrome x32 was crashing when run under vxkex , vxkex own debug log could not catch why
rem just run this script and you will get the dump files and session log which helps ai to find a fix
rem this is needed because chrome have its own debuger crashpad blabla but it does not catch child proc, precisly chrome gpu proc,so chromium recommends to use single process flag --single-proces which is useless because with --single-process chrome x32 launched correctly and only tabs crashes not chrome itself, so i needed to find why chrome crashes without using --single-process
rem chromium says: https://www.chromium.org/developers/how-tos/debugging-on-windows/
rem Multi-process issues
    rem Chromium can be challenging to debug because of its multi-process architecture. When you select Run in the debugger, only the main browser process will be debugged. The code that actually renders web pages (the Renderer) and the plugins will be in separate processes that's not (yet!) being debugged. The ProcessExplorer tool has a process tree view where you can see how these processes are related. You can also get the process IDs associated with each tab from the Chrome Task Manager (right-click on an empty area of the window title bar to open).
    rem One way to debug issues is to run Chromium in single-process mode. This will allow you to see the entire state of the program without extra work (although it will still have many threads). To use single-process mode, add the command-line flag --single-process
    rem This approach isn't perfect because some problems won't manifest themselves in this mode and some features don't work and worker threads are still spawned into new processes.

rem this script was created to debug chrome 110 x32 , i did not use vxkex log when debugging, but it s not a problem to enable it, i used vxkex release version because chrome does not run inside vxkex debug version because of the aserts inside vxkex

rem =====================================================================
REM check admin
rem last time i debugged i used admin because i read somewhere  that debugger need admin to debug some sandbox stuf, but i don t know if it really needed, anyway i will keep asking for admin because it worked correctly last time
fltmc >nul 2>&1 || ( color 4F & echo. & echo RUNME AS ADMIN & echo. & pause & exit )

rem =====================================================================


set "ROOT=E:\ChromeDebug"

set "CDB=D:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe"
set "APP=E:\archivosdeprogramas\GoogleChromePortable\_last\chrome_110_x32_vxkex\_\chrome_110_x32_vxkex.exe"
set "APP=E:\archivosdeprogramas\GoogleChromePortable\_last\chrome_159_x32_vxkex\_\chrome_159_x32_vxkex.exe"
call vxkex_patch "%APP%"

set "PROFILE=%ROOT%\Profile"
set "DUMPS=%ROOT%\Dumps"
set "LOGS=%ROOT%\Logs"

set "CMD_FILE=%curr_dir%\capture.dbg"
set "SESSION_LOG=%LOGS%\cdb-session.txt"

rem ------------------------------------------------------------
rem Check files
rem ------------------------------------------------------------

if not exist E:\NUL exit /b 1
if not exist "%CDB%" exit /b 2
if not exist "%APP%" exit /b 3
if not exist "%CMD_FILE%" exit /b 4

rem ------------------------------------------------------------
rem Create directories
rem ------------------------------------------------------------

if not exist "%PROFILE%" md "%PROFILE%"
if not exist "%DUMPS%" md "%DUMPS%"
if not exist "%LOGS%" md "%LOGS%"

rem ------------------------------------------------------------
rem Launch CDB, with automatic crash capture
rem ------------------------------------------------------------

"%CDB%" -o -g -hd ^
    -logo "%SESSION_LOG%" ^
    -cf "%CMD_FILE%" ^
    "%APP%" ^
    --user-data-dir="%PROFILE%" ^
    --no-first-run ^
    --no-default-browser-check ^
    --enable-logging ^
    --v=1


echo.
echo.
echo =====================================
echo.
echo send to ai %DUMPS% and %LOGS% folders
echo.
echo =====================================
echo.
echo.

endlocal
rem exit /b 0
pause