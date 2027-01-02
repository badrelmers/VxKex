@echo off
SETLOCAL
CD /D %~dp0

rem ▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆
rem summary:
rem you can build the sln with vs2010 or sdk71, you can install one of them or both
rem if you install vs2010 use vcvarsall.bat to set the env vars
rem if you install sdk71 use SetEnv.cmd to set the env vars
rem if you install vs2010+sdk71 use vcvarsall.bat to set the env vars
rem to build use msbuild to build from command line for vs2010 or sdk71, or use vs2010 gui

rem IMPORTANT: always build x64 BEFORE Win32, in every method. Why:
rem   - KexSetup_*.exe (the installer) is created only by the Win32 build.
rem   - Its packing step (makesfx.bat) puts in the 32-bit binaries AND whatever 64-bit binaries
rem     are in x64\Release or x64\Debug at that moment.
rem   - If Win32 is built first, those x64 files are missing on a clean tree, or are left over
rem     from the previous run. makesfx.bat does not check the copies, so the build does NOT fail,
rem     you just get a wrong installer.
rem   - The Win32 Debug build also bumps the version in vautogen.h after packing, so x64 binaries
rem     built after it get a different version number.

rem ▆▆▆▆ vars ▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆
set "sln_file=VxKex.sln"

rem do not name this variable PlatformToolset, SetEnv.cmd sets that name and would overwrite it
set "BUILD_TOOLSET=v90"
set "BUILD_TOOLSET=v100"
set "BUILD_TOOLSET=Windows7.1SDK"

rem msbuild verbosity for the console and the log files. Supported values:
rem   q or quiet          errors and warnings only
rem   m or minimal        the above plus important messages
rem   n or normal         adds targets and the tool command lines (cl, rc, link)
rem   d or detailed       very big, this is msbuild's default for log files
rem   diag or diagnostic  huge, adds all properties and items
rem devenv ignores this, set it in the IDE: Tools > Options > Projects and Solutions > Build and Run
set "BUILD_VERBOSITY=detailed"
set "BUILD_VERBOSITY=normal"
set "BUILD_VERBOSITY=minimal"

rem only one of this is needed
set "VS2010_PATH=%SystemDrive%\Program Files (x86)\Microsoft Visual Studio 10.0\VC\vcvarsall.bat"
set "SDK71_PATH=%SystemDrive%\Program Files\Microsoft SDKs\Windows\v7.1\Bin\SetEnv.cmd"

rem OS switch for SetEnv.cmd (SDK 7.1 method only): /vista /xp /2003 /2008 /win7
rem Leave it empty to let SetEnv.cmd detect the running OS.
rem It only sets APPVER and the window title. MSBuild does not read them, so the binaries do not change.
set "SDK71_OS=/xp"

rem logs and setup exes go here, old logs are removed on every run
set "LOG_DIR=%~dp0build_output"
if not exist "%LOG_DIR%" md "%LOG_DIR%"
del /q "%LOG_DIR%\*.log" 2>nul
rem delete old setup exes left in the root, so they are always packed again
del /q KexSetup_Release.exe KexSetup_Debug.exe 2>nul

rem ▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆
rem vautogen.exe opens "00-Common Headers\vautogen.h" with FILE_ALL_ACCESS,
rem not just ordinary write access. NTFS Modify permission does not include
rem every right requested by FILE_ALL_ACCESS, so vautogen can fail to open
rem the header even though it is readable and the directory is writable.
rem This can happen after copying the repository because the destination
rem folder may have different NTFS permissions from the original folder.
rem Grant this build user Full Control on the directory. OI/CI makes the
rem permission inherit to files/subdirectories, including vautogen.h if Git
rem replaces or recreates it.

rem i get compile errors when i copy paste the folder:
    rem EXEC : error : vautogen failed with errorlevel 1 [F:\_bin\_src\VxKex\VxKex222\KexSetup\KexSetup.vcxproj]
    rem   1 = could not OPEN ..\..\00-Common Headers\vautogen.h
    rem       most likely: read-only attribute, or the file is locked
    rem       by an editor / antivirus at this moment
    rem   2 = could not WRITE the header file
    rem   vautogen.ini was already incremented, but vautogen.h was NOT regenerated.
    rem
    rem D:\Program Files (x86)\MSBuild\Microsoft.Cpp\v4.0\Microsoft.CppCommon.targets(183,5): error MSB3073: The command ""F:\_bin\_src\VxKex\VxKex222\\01-Development Utilities\7zSfx\makesfx.bat" /Debug\r [F:\_bin\_src\VxKex\VxKex222\KexSetup\KexSetup.vcxproj]
    rem D:\Program Files (x86)\MSBuild\Microsoft.Cpp\v4.0\Microsoft.CppCommon.targets(183,5): error MSB3073: :VCEnd" exited with code 1. [F:\_bin\_src\VxKex\VxKex222\KexSetup\KexSetup.vcxproj]

rem claude ai found the reason:
    rem The likely cause is NTFS permissions, not a read-only flag or a lock. I disassembled `vautogen.exe`, and it opens the header like this:
    rem ```c
    rem CreateFileW(L"..\\..\\00-Common Headers\\vautogen.h",
    rem             FILE_ALL_ACCESS,   // 0x1F01FF
    rem             FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    rem // INVALID_HANDLE_VALUE -> ExitProcess(1)
    rem ```
    rem
    rem `FILE_ALL_ACCESS` needs **Full control**, although the tool only has to write. A data drive like `F:` usually gives `Authenticated Users` only **Modify**. Full control goes to `Administrators`, which doesn't count in your non-elevated process under UAC. `vautogen.ini` still gets updated because that only needs write access.
    rem
    rem Check it from the repo root:
    rem ```bat
    rem attrib "00-Common Headers\vautogen.h"
    rem icacls "00-Common Headers\vautogen.h"
    rem ```
    rem If your account only gets `(M)` through `Authenticated Users` or `Users`, that's it. Grant yourself Full control on that one folder, so it also survives git replacing the file:
    rem ```bat
    rem icacls "00-Common Headers" /grant "%USERNAME%:(OI)(CI)F"
    rem ```
    rem If you'd rather fix it in the repo for any clone, I can patch the access mask in `vautogen.exe` to `GENERIC_WRITE`, a 4-byte change.
    
rem TODO: fix vautogen.exe directly

rem every time i copy paste the folder and i compile i get this permition, my username is not granted:
rem > icacls "00-Common Headers\vautogen.h"
rem 00-Common Headers\vautogen.h BUILTIN\Administrators:(I)(F)
rem                              NT AUTHORITY\SYSTEM:(I)(F)
rem                              NT AUTHORITY\Authenticated Users:(I)(M)
rem                              BUILTIN\Users:(I)(RX)
rem                              
rem > icacls "00-Common Headers" /grant "%USERNAME%:(OI)(CI)F"
rem now after adding my username it compiles fine
rem > icacls "00-Common Headers\vautogen.h"
rem 00-Common Headers\vautogen.h badr-PC\badr:(I)(F)
rem                              BUILTIN\Administrators:(I)(F)
rem                              NT AUTHORITY\SYSTEM:(I)(F)
rem                              NT AUTHORITY\Authenticated Users:(I)(M)
rem                              BUILTIN\Users:(I)(RX)
                             
                             
icacls "00-Common Headers" /grant "%USERNAME%:(OI)(CI)F" >nul
if errorlevel 1 (
    echo.
    echo ERROR: Could not grant Full Control on "00-Common Headers".
    echo Run this build script from an elevated Command Prompt to allow the ACL change.
    echo The build has been stopped because vautogen may otherwise fail.
    pause
    exit /b 1
)

rem ▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆
rem manual: manually choose the method

rem call :for_VS2010_vcvarsall_met1_msbuild
rem call :for_VS2010_vcvarsall_met2_devenv
rem call :for_sdk71_SetEnv
rem pause
rem exit /b

rem ▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆
rem auto: automatically choose the method

:: we may have visual studio 2010 installed + sdk 7.1 , or only visual studio 2010 , or only sdk 7.1
:: case1: visual studio 2010 installed + sdk 7.1? use for_VS2010_vcvarsall_met1_msbuild
:: case2: only visual studio 2010? use for_VS2010_vcvarsall_met1_msbuild
:: case3: only sdk 7.1? use for_sdk71_SetEnv
:: --- Registry Paths from SetEnv.cmd ---
SET "WinSDKKey=HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Microsoft SDKs\Windows\v7.1"
SET "VSKey=HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\VisualStudio\SxS\VS7"
SET "VSKey64=HKEY_LOCAL_MACHINE\SOFTWARE\Wow6432Node\Microsoft\VisualStudio\SxS\VS7"

:: --- Reset Flags ---
SET SDK_INSTALLED=0
SET VS_INSTALLED=0

:: 1. Check for SDK 7.1 
REG QUERY "%WinSDKKey%" /v InstallationFolder >nul 2>&1
IF %ERRORLEVEL% EQU 0 SET SDK_INSTALLED=1

:: 2. Check for VS 2010 (x86 or x64 paths) 
REG QUERY "%VSKey%" /v 10.0 >nul 2>&1
IF %ERRORLEVEL% EQU 0 SET VS_INSTALLED=1
REG QUERY "%VSKey64%" /v 10.0 >nul 2>&1
IF %ERRORLEVEL% EQU 0 SET VS_INSTALLED=1

rem call the correct method based on the installed version
IF %VS_INSTALLED% EQU 1 (
  call :for_VS2010_vcvarsall_met1_msbuild
) ELSE IF %SDK_INSTALLED% EQU 1 (
  call :for_sdk71_SetEnv
) ELSE (
  echo.
  echo.
  echo you have to install VS 2010 or SDK 7.1
  echo.
  pause
  exit /b
)

echo.
echo.
echo Build finished
echo.
pause
exit /b


rem ▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆
rem ___VS2010 vs SDK71______________________________________
rem The Windows SDK provides headers and libraries for creating Windows applications that use native code. These are the same as those that come with Visual Studio 2010, except that the Windows SDK provides newer versions of some tools.
rem From https://learn.microsoft.com/en-us/previous-versions/visualstudio/windows-sdk/ff660764(v=vs.100)?redirectedfrom=MSDN

rem chatgpt: SetEnv.cmd from Windows SDK 7.1 is mainly for building with the SDK environment. It can work for some builds, but you may get path conflicts when Visual Studio is installed too.

rem so if you have vs2010 and SDK71 installed then call "D:\Program Files (x86)\Microsoft Visual Studio 10.0\VC\vcvarsall.bat" to set the env vars, if you need to use sdk71 from vs2010:
rem   - on vs2010 gui > select your project>Configuration properties>General>Platform Toolset.
rem     This value defaults to v100 which is the VS 2010 compiler toolset and the Windows SDK 7.0A. With the Windows SDK 7.1, you get a new option Windows7.1SDK which uses the VS 2010 compiler toolset that ships in the Windows SDK along with the updated headers and libraries.
rem   - from cli, with msbuild you can set /p:PlatformToolset="Windows7.1SDK" or maybe WindowsSDK7.1 , or v90/v100

rem if you have installed only SDK 7.1 then call "D:\Program Files\Microsoft SDKs\Windows\v7.1\Bin\SetEnv.cmd" to set the env vars, it is specifically designed to register the Windows7.1SDK toolset with MSBuild, but the setenv script have this sentence:
    rem - Platform(x86/x64/ia64) and PlatformToolSet(v90/v100/WindowsSDK7.1) set in project or solution will override the environment
    rem - To use the Visual Studio 2010 tools/headers/libraries, "set PlatformToolset=100"


rem _________________________________________
REM you may think that this script is wrong, because it calls vcvarsall instead of setenv when vs2010 and sdk7.1 are installed, because vcvarsall use sdk v7.0A paths, see environent variables of this commands
REM call "D:\Program Files (x86)\Microsoft Visual Studio 10.0\VC\vcvarsall.bat" x64
REM set
REM you will see that PATH, INCLUDE, LIB, LIBPATH ...etc use v7.0A paths
REM in another terminal run:
REM call "D:\Program Files\Microsoft SDKs\Windows\v7.1\Bin\SetEnv.cmd" /x64
REM set
REM you will see that PATH, INCLUDE, LIB, LIBPATH ...etc use v7.1 paths

REM i use vcvarsall to fix a problem where rc.exe is absent from sdk7.1 folders because of a bug which happens when i follow this steps to install vs2010 and sdk7.1 on windows 7 (which is the recommended order by microsoft docs)
	REM 1. UNiNSTALL all Microsoft Visual C++ 2010 Redistributable if present
	REM 2. Visual Studio 2010
	REM 3. Windows SDK 7.1 
	REM 4. Visual Studio 2010 SP1
	REM 5. Visual C++ 2010 SP1 Compiler Update for the Windows SDK 7.1 - VC-Compiler-KB2519277.exe

REM so when building something which uses rc.exe i get this error for x32 builds:
rem (ManifestResourceCompile target) ->  TRACKER : error TRK0005: Failed to locate: "rc.exe". The system cannot find the file specified. [F:\_bin\_src\KuShellExt\src\KuShellExtension.vcxproj]
rem this happens because rc was not installed in "D:\Program Files\Microsoft SDKs\Windows\v7.1\Bin" only 64 version is installed "D:\Program Files\Microsoft SDKs\Windows\v7.1\Bin\x64\RC.Exe", this bug happens only when installing vs2010 and SDK7, when i install only sdk7 it is installed correctly.
rem this bug does not happen with my portable sdk7.1 because i installed sdk in a clean win7 which did not contain VS2010

REM to fix this bug we can copy RC.Exe and RcDll.Dll from "D:\Program Files (x86)\Microsoft SDKs\Windows\v7.0A\Bin" to "D:\Program Files\Microsoft SDKs\Windows\v7.1\Bin" but this fixes part of the problem only, the 7.1 folder usually have 120 files when we install only sdk7.1 without vs2010,but when this bug happens the folder will have only 36 files, so a better method instead of copying all the missing files we can simply use vcvarsall.bat, which will add v7.0A\Bin to path so rc.exe will work correctly

REM but using v7.0A paths is bad because compile will use v7.0A paths when user want v7.1 sdk, no? no,it s fine, claude AI said:
    REM I compared your two environment dumps and checked how MSBuild's Windows7.1SDK toolset decides which SDK paths to use, since that determines whether your script is really wrong.

    REM Your script isn't wrong for these builds, and you don't need to change it. The `v7.0A` headers and libs in your `vcvarsall` dump never reach the compiler or linker.

    REM I checked the `Windows7.1SDK` toolset files in the SDK package that the GitHub action installs in https://github.com/i486/VxKex/actions :

    REM - **SDK location:** MSBuild reads it from the v7.1 registry key and ignores `vcvarsall`'s `WindowsSdkDir`, unless you pass `/p:UseEnv=true`.
    REM - **`INCLUDE` and `LIB`:** it replaces both with v7.1 and VC paths before running the tools.
    REM - **`PATH`:** it puts the v7.1 folders first but keeps your old `PATH` at the end. A tool missing from v7.1 is therefore taken from v7.0A.

    REM So your workaround supplies the tools missing from `v7.1\Bin`, such as `rc.exe`. Win32 builds look for it in `v7.1\Bin`, don't find it, and fall back to `v7.0A\Bin`. x64 builds use the copy in `v7.1\Bin\x64` only with 64-bit msbuild, not with devenv, which is 32-bit.

    REM **To fix the SDK itself**, run this from an elevated prompt. A complete SDK 7.1 has both files in `v7.1\Bin`.

    REM ```bat
    REM copy /-y "D:\Program Files (x86)\Microsoft SDKs\Windows\v7.0A\Bin\RC.Exe" "D:\Program Files\Microsoft SDKs\Windows\v7.1\Bin\"
    REM copy /-y "D:\Program Files (x86)\Microsoft SDKs\Windows\v7.0A\Bin\RcDll.Dll" "D:\Program Files\Microsoft SDKs\Windows\v7.1\Bin\"
    REM ```

    REM **To check it on your PC**, build, then run these from the repo root:

    REM ```bat
    REM for /r %f in (*.read.1.tlog) do @type "%f" | findstr /i /c:"v7.0A"
    REM findstr /i "rc.exe" build_output\*.log
    REM ```

    REM The `.tlog` files list what the build tools read, so you should see no `v7.0A\Include` or `v7.0A\Lib` paths. The second command shows which `rc.exe` ran, which should be the v7.1 one after the copy.

    REM The `v7.0A` variables would matter if you ran `cl`, `link` or `nmake` yourself in that prompt. Use `SetEnv.cmd` for that.

    REM Your install order is fine. Microsoft documents that VS2010 SP1 can remove the x64 compilers that came with SDK 7.1, and your last step, the compiler update, puts them back.

REM ai is correct, logs show that even when i used vcvarsall, v7.1 is used because i set /p:PlatformToolset=Windows7.1SDK


rem _________________________________________
rem Up to Visual Studio version 2015 (?), the installer set the environment variable %VSxxxCOMNTOOLS% with which it was possible to set the environment variables. The xxx refers to the Visual Studio version (without dots), for example 100, thus the variable being %VS100COMNTOOLS%. The value of the variable points to the Commont7\Tools directory under the respective installation root.

rem VS100COMNTOOLS=D:\Program Files (x86)\Microsoft Visual Studio 10.0\Common7\Tools\
rem VS110COMNTOOLS=D:\Program Files (x86)\Microsoft Visual Studio 11.0\Common7\Tools\
rem VS140COMNTOOLS=D:\Program Files (x86)\Microsoft Visual Studio 14.0\Common7\Tools\

rem %VS100COMNTOOLS% is added by vs2010 but i do not use it yet


rem _________________________________________
rem devenv come with VS2010 not SDK7.1

rem in the offline Visual Studio 2010 documentation i found: "For build-related tasks, it is now recommended that you use MSBuild instead of devenv. For more information, see MSBuild Command Line Reference. " so MSBuild is recommended from a long time ago
rem From <https://stackoverflow.com/questions/498106/how-do-i-compile-a-visual-studio-project-from-the-command-line> 
rem anyway it works fine too and its log is exactly similar to the log i get in the visual studio gui




rem ▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆
:for_VS2010_vcvarsall_met1_msbuild

rem use vcvarsall if you installed visual studio 2010, or VS2010+sdk7.1

rem /nr:false is short for /nodeReuse:false. With /m, MSBuild starts extra MSBuild.exe worker processes,
rem which by default stay around after the build, for about 15 minutes (the time depends on the version),
rem so the next build starts faster. Meanwhile they can keep handles open on files and folders.
rem The switch makes them exit when the build ends.

call :read_names

call "%VS2010_PATH%" x64

echo _____________for_VS2010_vcvarsall_met1_msbuild Release x64
msbuild "%sln_file%" /t:Rebuild /p:Configuration=Release /p:Platform="x64" /p:PlatformToolset=%BUILD_TOOLSET% /m /nr:false /v:%BUILD_VERBOSITY% /fl "/flp:LogFile=%LOG_DIR%\Release_x64.log;Append;Verbosity=%BUILD_VERBOSITY%" || ( echo x64 Release BUILD ERROR & call :summary & pause & exit )
echo _____________for_VS2010_vcvarsall_met1_msbuild Debug x64
msbuild "%sln_file%" /t:Rebuild /p:Configuration=Debug /p:Platform="x64" /p:PlatformToolset=%BUILD_TOOLSET% /m /nr:false /v:%BUILD_VERBOSITY% /fl "/flp:LogFile=%LOG_DIR%\Debug_x64.log;Append;Verbosity=%BUILD_VERBOSITY%" || ( echo x64 Debug BUILD ERROR & call :summary & pause & exit )


call "%VS2010_PATH%" x86

echo _____________for_VS2010_vcvarsall_met1_msbuild Release x32
msbuild "%sln_file%" /t:Rebuild /p:Configuration=Release /p:Platform="Win32" /p:PlatformToolset=%BUILD_TOOLSET% /m /nr:false /v:%BUILD_VERBOSITY% /fl "/flp:LogFile=%LOG_DIR%\Release_Win32.log;Append;Verbosity=%BUILD_VERBOSITY%" || ( echo x32 Release BUILD ERROR & call :summary & pause & exit )
echo _____________for_VS2010_vcvarsall_met1_msbuild Debug x32
msbuild "%sln_file%" /t:Rebuild /p:Configuration=Debug /p:Platform="Win32" /p:PlatformToolset=%BUILD_TOOLSET% /m /nr:false /v:%BUILD_VERBOSITY% /fl "/flp:LogFile=%LOG_DIR%\Debug_Win32.log;Append;Verbosity=%BUILD_VERBOSITY%" || ( echo x32 Debug BUILD ERROR & call :summary & pause & exit )

call :collect_setup
exit /b



rem ▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆
:for_VS2010_vcvarsall_met2_devenv

rem devenv come with VS2010 not SDK7.1

rem in the offline Visual Studio 2010 documentation i found: "For build-related tasks, it is now recommended that you use MSBuild instead of devenv. For more information, see MSBuild Command Line Reference. " so MSBuild is recommended from a long time ago
rem From <https://stackoverflow.com/questions/498106/how-do-i-compile-a-visual-studio-project-from-the-command-line> 
rem anyway it works fine too and its log is exactly similar to the log i get in the visual studio gui

rem ______
rem The first argument for devenv is usually a solution file or project file. You can also use any other file as the first argument if you want to have the file open automatically in an editor. When you enter a project file, the IDE looks for an .sln file with the same base name as the project file in the parent directory for the project file. If no such .sln file exists, then the IDE looks for a single .sln file that references the project. If no such single .sln file exists, then the IDE creates an unsaved solution with a default .sln file name that has the same base name as the project file.

rem /Build          Builds the solution or project with the specified solution
                rem configuration. For example "Debug". If multiple platforms
                rem are possible, the configuration name must be enclosed in quotes
                rem and contain platform name. For example: "Debug|Win32".
rem /Clean          Deletes build outputs.
rem /Project        Specifies the project to build, clean, or deploy.
                rem Must be used with /Build, /Rebuild, /Clean, or /Deploy.
rem /ProjectConfig  Overrides the project configuration specified in the solution
                rem configuration. For example "Debug". If multiple platforms are
                rem possible, the configuration name must be enclosed in quotes
                rem and contain platform name. For example: "Debug|Win32".
                rem Must be used with /Project.
rem /Rebuild        Cleans and then builds the solution or project with the
                rem specified configuration.

rem Note that if you are doing command-line builds with DEVENV, vcvars32 settings will have no affect on your builds, unless you also specify the /useenv option. 


rem /project projectnameorfile /projectconfig name

call :read_names

rem devenv of vs2010 is 32-bit, so use the 32-bit hosted x64 compilers (x86_amd64) here, not x64.
rem With "x64", PATH lists v7.0A\bin\x64 before v7.0A\bin. rc.exe is missing from v7.1\Bin when vs2010 and sdk7.1 are both installed,
rem so devenv picks the 64-bit v7.0A rc.exe, which its 32-bit file tracker fails to launch gaving this error:
rem 28>TRACKER : error TRK0002: Failed to execute command: ""D:\Program Files (x86)\Microsoft SDKs\Windows\v7.0A\bin\x64\rc.exe" /D _UNICODE /D UNICODE /l0x0409 "/I F:\_bin\_src\VxKex\VxKex\\00-Common Headers" /nologo /fox64\Release\KexShlEx.res KexShlEx.rc". The handle is invalid.
rem msbuild does not have this problem with "x64": it runs as 64-bit and finds rc.exe in v7.1\Bin\x64.
rem The output is still x64, devenv takes the platform from /Rebuild "Release|x64".
rem so don t use:
rem call "%VS2010_PATH%" x64
rem use this:
call "%VS2010_PATH%" x86_amd64

echo _____________for_VS2010_vcvarsall_met2_devenv Release x64
devenv "%sln_file%" /Rebuild "Release|x64" /Out "%LOG_DIR%\Release_x64.log" || ( echo x64 Release BUILD ERROR & call :summary & pause & exit )
echo _____________for_VS2010_vcvarsall_met2_devenv Debug x64
devenv "%sln_file%" /Rebuild "Debug|x64" /Out "%LOG_DIR%\Debug_x64.log" || ( echo x64 Debug BUILD ERROR & call :summary & pause & exit )


call "%VS2010_PATH%" x86

echo _____________for_VS2010_vcvarsall_met2_devenv Release x32
devenv "%sln_file%" /Rebuild "Release|Win32" /Out "%LOG_DIR%\Release_Win32.log" || ( echo x32 Release BUILD ERROR & call :summary & pause & exit )
echo _____________for_VS2010_vcvarsall_met2_devenv Debug x32
devenv "%sln_file%" /Rebuild "Debug|Win32" /Out "%LOG_DIR%\Debug_Win32.log" || ( echo x32 Debug BUILD ERROR & call :summary & pause & exit )

call :collect_setup
exit /b



rem ▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆
:for_sdk71_SetEnv

rem use SetEnv if you installed only sdk7.1 and you did not install visual studio 2010
rem sdk71 have also a script called vcvarsall.bat which can call vcvars32.bat and vcvars64.bat...etc but only vcvars32 exist in the sdk, so we must use SetEnv

:: File : SetEnv.cmd
::
:: Abstract: This batch file sets the appropriate environment variables for the Windows SDK
::           build environment with respect to OS and platform type.
::
:: Usage : Setenv [/Debug | /Release][/x86 | /x64 | /ia64 ][/vista | /xp | /2003 | /2008 | /win7][-h | /?]
::
::                /Debug   - Create a Debug configuration build environment
::                /Release - Create a Release configuration build environment
::                /x86     - Create 32-bit x86 applications
::                /x64     - Create 64-bit x64 applications
::                /ia64    - Create 64-bit ia64 applications
::                /vista   - Windows Vista applications
::                /xp      - Create Windows XP SP2 applications
::                /2003    - Create Windows Server 2003 applications
::                /2008    - Create Windows Server 2008 or Vista SP1 applications
::                /win7    - Create Windows 7 applications
rem SetEnv configures the build environment to create Windows 7 applications by default on win 7 OS if you do not specify the operating system. and xp in xp...etc
:: Note:
:: * Platform(x86/x64/ia64) and PlatformToolSet(v90/v100/WindowsSDK7.1) set in project or solution will override the environment
:: * To upgrade VC6 or later projects to VC2010 format use the VCUpgrade.exe tool.

rem ___________
rem /Debug /Release
rem You don't need SetEnv.cmd /Release or /Debug at all when using MSBuild with /p:Configuration=Debug and /p:Configuration=Release , they are passed directly to MSBuild, which handles everything internally — compiler flags (/Od vs /O2), preprocessor defines (_DEBUG vs NDEBUG), output directories, etc. It reads all of that from the .vcxproj file.
rem The Configuration=Debug/Release that SetEnv.cmd sets is only meaningful for NMAKE-based builds that check that environment variable manually in their makefiles.

rem • Configuration Fallback: It defaults the build configuration to Debug if you don't specify /Release. 


rem ___________
rem /vista /xp /2003 /2008 /win7
rem do i need to use /win7 and /xp ...etc if i m using msbuild?
rem TARGET_PLATFORM only sets two things:
	rem 1. APPVER — e.g. 5.01 for XP, 6.1 for Win7
	rem 2. TITLE — just the console window title (cosmetic)
rem APPVER is consumed by the Windows SDK headers — specifically sdkddkver.h and winsdkver.h — to define macros like WINVER, _WIN32_WINNT, and _WIN32_WINDOWS but only if you haven't already defined them yourself.

rem If you use MSBuild with a .vcxproj, the project file has its own <TargetVersion> / <WinTargetVer> properties that feed WINVER and _WIN32_WINNT directly through the compiler command line (/D_WIN32_WINNT=0x0601 etc.). In that case APPVER from setenv is irrelevant and ignored — MSBuild doesn't read it.
rem If you use NMAKE (or any other make tool that just inherits the environment), then APPVER is the only mechanism setting those macros, so /xp, /win7 etc. matter a lot.

rem What happens if you never set TARGET_PLATFORM?
rem The script auto-detects it from the running OS version (the FOR /F ... Cmd /c Ver block). So on a Win7 machine it becomes WIN7, on XP it becomes XP. This means:
	rem • Your binary's minimum OS requirement will silently match whatever machine you're building on, not what you intend to target
	rem • If you build on Win7 and never set it, _WIN32_WINNT=0x0601 — the binary will not run on XP even if your code has no Win7-specific calls
	rem • You won't get a warning about this

rem Scenario	Do you need /xp, /win7 etc.?
rem -MSBuild + .vcxproj                        No — set <TargetVersion> in the project instead
rem -NMAKE or raw cl.exe without /D flags      Yes — this is the only thing setting WINVER/_WIN32_WINNT
rem -You define _WIN32_WINNT yourself in       No — your explicit definition wins
 rem code or via /D on the compiler

rem For MSBuild the right place to control minimum OS target is the project property Configuration Properties → General → Platform Toolset and _WIN32_WINNT under C/C++ → Preprocessor definitions — not setenv at all.

rem MSBuild vs. NMAKE
	rem • For NMAKE: These switches are critical. NMAKE relies almost entirely on the environment variables (INCLUDE, LIB, PATH, APPVER) that this script exports. If you don't set /xp, NMAKE won't know to pass the correct version flags to the compiler and linker. 

	rem • For MSBuild: The script itself notes that Project or Solution settings will override the environment. If your .vcxproj file explicitly defines the PlatformToolset (e.g., v100) or target versions, it will ignore whatever you typed in the command line. However, if your project is configured to "Inherit from parent/project defaults," it may still look at these environment variables. 


rem ___________
rem the doc says:
rem To set specific targets in the build environment:
  rem · Launch the Windows SDK build environment - From the Start menu, click on  All Programs > Microsoft Windows SDK v7.1 > Windows SDK 7.1 Command Prompt
  rem · Set the build environment -  At the prompt, type:
rem setenv  [/Debug | /Release][/x86 | /x64 | /ia64 ][/vista | /xp | /2003 | /win7][-h | /?]

rem i have to call setenv From the Start menu as the doc said otherwise the environment variables will not be complete because the the Start menu call this:
rem D:\Windows\System32\cmd.exe /E:ON /V:ON /T:0E /K "D:\Program Files\Microsoft SDKs\Windows\v7.1\Bin\SetEnv.cmd"
rem /V:ON means delayed expantion, SetEnv.cmd use ! in some variables so those vars will not be set without delayed expantion
rem so i have to call always setenv from startmenu then run my build from it or if you want to use call then call SETLOCAL EnableDelayedExpansion before you call setenv, or use cmd /V:ON /C "setenv...." 
rem this is not needed with my portable sdk7.1 because i removed the necesity to use delayed expantion in setenv.cmd


rem ___________
rem debug build gave error
rem (ManifestResourceCompile target) ->  TRACKER : error TRK0005: Failed to locate: "rc.exe". The system cannot find the file specified. [F:\_bin\_src\KuShellExt\src\KuShellExtension.vcxproj]
rem rc was not installed in D:\Program Files\Microsoft SDKs\Windows\v7.1\Bin only 64 version is installed "D:\Program Files\Microsoft SDKs\Windows\v7.1\Bin\x64\RC.Exe", this seems another bug when installing vs2010 and SDK7, when i install only sdk7 it is installed correctly. it is not installed maybe because vs2010 already install an older one here "D:\Program Files (x86)\Microsoft SDKs\Windows\v7.0A\Bin\RC.Exe"
rem this bug does not happen with my portable sdk7.1 because i installed sdk in a clean win7 which did not contain VS2010

call :read_names

SETLOCAL EnableDelayedExpansion
rem /nr:false is short for /nodeReuse:false. With /m, MSBuild starts extra MSBuild.exe worker processes,
rem which by default stay around after the build, for about 15 minutes (the time depends on the version),
rem so the next build starts faster. Meanwhile they can keep handles open on files and folders.
rem The switch makes them exit when the build ends.

call "%SDK71_PATH%" /x64 %SDK71_OS%

echo _____________for_sdk71_SetEnv Release x64
msbuild "%sln_file%" /t:Rebuild /p:Configuration=Release /p:Platform="x64" /p:PlatformToolset=%BUILD_TOOLSET% /m /nr:false /v:%BUILD_VERBOSITY% /fl "/flp:LogFile=%LOG_DIR%\Release_x64.log;Append;Verbosity=%BUILD_VERBOSITY%" || ( echo x64 Release BUILD ERROR & call :summary & pause & exit )
echo _____________for_sdk71_SetEnv Debug x64
msbuild "%sln_file%" /t:Rebuild /p:Configuration=Debug /p:Platform="x64" /p:PlatformToolset=%BUILD_TOOLSET% /m /nr:false /v:%BUILD_VERBOSITY% /fl "/flp:LogFile=%LOG_DIR%\Debug_x64.log;Append;Verbosity=%BUILD_VERBOSITY%" || ( echo x64 Debug BUILD ERROR & call :summary & pause & exit )


call "%SDK71_PATH%" /x86 %SDK71_OS%

echo _____________for_sdk71_SetEnv Release x32
msbuild "%sln_file%" /t:Rebuild /p:Configuration=Release /p:Platform="Win32" /p:PlatformToolset=%BUILD_TOOLSET% /m /nr:false /v:%BUILD_VERBOSITY% /fl "/flp:LogFile=%LOG_DIR%\Release_Win32.log;Append;Verbosity=%BUILD_VERBOSITY%" || ( echo x32 Release BUILD ERROR & call :summary & pause & exit )
echo _____________for_sdk71_SetEnv Debug x32
msbuild "%sln_file%" /t:Rebuild /p:Configuration=Debug /p:Platform="Win32" /p:PlatformToolset=%BUILD_TOOLSET% /m /nr:false /v:%BUILD_VERBOSITY% /fl "/flp:LogFile=%LOG_DIR%\Debug_Win32.log;Append;Verbosity=%BUILD_VERBOSITY%" || ( echo x32 Debug BUILD ERROR & call :summary & pause & exit )


endlocal
call :collect_setup
exit /b



rem ▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆
rem writes summary*.log (errors and warnings), only if the build logs have any
:summary
pushd "%LOG_DIR%"
echo.
echo.
findstr /n /i /c:": error" /c:": fatal error" *_*.log >summary_of_errors.log 2>nul
findstr /n /i /c:": warning" *_*.log >>summary_of_warning.log 2>nul
for %%F in (summary_of_errors.log) do if %%~zF==0 del summary_of_errors.log
for %%F in (summary_of_warning.log) do if %%~zF==0 del summary_of_warning.log

if exist summary_of_warning.log (
    echo === Warnings =================================
    echo.
    echo Warnings found, see "%LOG_DIR%\summary_of_warning.log"
    echo.
    type "%LOG_DIR%\summary_of_warning.log"
    echo.
    echo ==============================================
)
echo.
if exist summary_of_errors.log (
    echo === Errors ===================================
    echo.
    echo Errors found, see "%LOG_DIR%\summary_of_errors.log"
    echo.
    type "%LOG_DIR%\summary_of_errors.log"
    echo.
    echo ==============================================
)

echo.
echo.
popd
exit /b


rem read before building: the Debug build bumps vautogen.h after packing
:read_names
set "KEXVER=unknown"
rem for /f "tokens=3" %%v in ('type "00-Common Headers\vautogen.h" ^| findstr KEX_VERSION_STR') do set "KEXVER=%%~v"

for /f "usebackq tokens=1,2 delims==" %%a in ("01-Development Utilities\vautogen\vautogen.ini") do set "%%a=%%b"
set "KEXVER=%MajorVersion%.%MinorVersion%.%PatchLevel%.%BuildNumber%"

set "SUFFIX=local"
for /f %%i in ('git rev-parse --short HEAD 2^>nul') do set "SUFFIX=%%i"
exit /b


:collect_setup
call :summary
move /y KexSetup_Release.exe "%LOG_DIR%\KexSetup_Release_%KEXVER%_%SUFFIX%.exe" >nul || ( echo KexSetup_Release BUILD ERROR & call :summary & pause & exit )
move /y KexSetup_Debug.exe "%LOG_DIR%\KexSetup_Debug_%KEXVER%_%SUFFIX%.exe" >nul || ( echo KexSetup_Debug BUILD ERROR & call :summary & pause & exit )
exit /b


