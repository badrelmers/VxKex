Fix for: "Zed failed to open a window: initializing Direct Manipulation"
(Caused by: Class not registered 0x80040154 - Windows 7 + VxKex)

WHAT HAPPENED
------------
Zed's UI framework (GPUI) creates a "Direct Manipulation" COM object for
every window it opens - it is used for precision-touchpad pan/zoom gestures.
The class (CLSID {54E211B6-3650-4F75-8334-FA359598E1C5}, normally provided by
C:\Windows\System32\directmanipulation.dll) does not exist on Windows 7, so
CoCreateInstance returns 0x80040154 and Zed treats this as fatal.

There is no Zed/GPUI option to disable it: GPUI_DISABLE_DIRECT_COMPOSITION
( which you are already using ) only disables the separate DirectComposition
code path. Direct Composition and Direct Manipulation are two different APIs.
So the fix is to register a tiny inert stub COM server for that one class.

WHAT THE STUB DOES
------------------
dmanip-stub.dll answers CoCreateInstance for the DirectManipulationManager
class and hands out IDirectManipulationManager / UpdateManager / Viewport
objects whose every method returns S_OK and does nothing; GetStatus reports
"READY". No gesture events are ever delivered - they do not exist on
Windows 7 anyway. Mouse-wheel scrolling does not go through Direct
Manipulation and still works normally. The DLL has zero DLL imports, so
nothing on the system can prevent it from loading.

INSTALL
-------
1. Copy dmanip-stub.dll into your Zed folder, so you have:
       E:\_TODO\+TODO\Zed\dmanip-stub.dll
   (The .reg files point there. If you place the DLL somewhere else, edit
    the path inside the .reg file first - keep double backslashes.)

2. Double-click  dmanip-stub-HKCU.reg  -> registers for the current user,
   no administrator needed. If Zed still shows the same error after this,
   use dmanip-stub-HKLM.reg instead (needs an admin command prompt:
       reg import dmanip-stub-HKLM.reg
   ).

3. Start Zed exactly as before:
       set GPUI_DISABLE_DIRECT_COMPOSITION=1
       "E:\_TODO\+TODO\Zed\Zed.exe"
   Keep GPUI_DISABLE_DIRECT_COMPOSITION=1 - DirectComposition is still
   unavailable on Windows 7 and that variable disables it separately.

HOW TO CHECK IT WORKED
----------------------
In the VxKex debug log of the main Zed.exe process you should now see
this line (i.e. "Created" instead of "Failure"):
   Ext_CoCreateInstance] Created COM object
   ({54E211B6-3650-4F75-8334-FA359598E1C5}, {FBF5D3B4-70C7-4163-9322-5A6F660D6FBC})
   // HRESULT error code: 0x00000000

UNINSTALL
---------
Double-click dmanip-stub-uninstall.reg, then delete dmanip-stub.dll.

NOTES
-----
- Only use this on Windows 7 / VxKex. On Windows 8/10/11 the stub would
  shadow the real Direct Manipulation and silently disable touchpad
  gestures (the real class lives in HKLM\Software\Classes; a per-user
  stub registered in HKCU takes precedence over it).
- The second zed.exe in your logs is Zed's crash-handler child process
  (command line contains --crash-handler). That is normal and not the
  problem.
- Source code is included (dmanipstub.c). If a future Zed update calls
  additional Direct Manipulation methods that need real behavior, the
  stub may need a small update.
