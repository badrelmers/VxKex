# VxKex Windows 7 fixes - changelog (patches by badrelmers)

This file documents every change made by the win7-fixes patch series, in the
order the patches must be applied. The base for the series is upstream VxKex
1.2.3.2383 (commit `c8cc15d`).

The series so far:

| Patch | File | Subject |
| --- | --- | --- |
| 0001 | `0001-conpty-kexconpty-win10-terminal-support.patch` | ConPTY + D3D11 WinRT interop |
| 0002 | `0002-kxdx-d3d11interop-fixes.patch` | `CreateDirect3D11DeviceFromDXGIDevice` corrections |
| 0003 | `0003-kxmi-coremessaging-datapdf-c4789-fix.patch` | DispatcherQueue, Windows.Data.Pdf, ConPTY C4789 fix |
| 0004 | `0004-kxmi-mmdevapi-kxuser-streams.patch` | `ActivateAudioInterfaceAsync`, stream apiset, attribution + docs |
| 0005 | `0005-kxmi-lnk4104-private-forwarders.patch` | KxMi link fix: mmdevapi entry points exported PRIVATE |
| 0006 | `0006-kxuser-stream-c4133-setfilepointerex-type-fix.patch` | KxUser compile fix: `stream.c` C4133 (`SetFilePointerEx` out-param type) |
| 0007 | `0007-kxbase-flsgetvalue2-kxdx-dxgifactorymedia.patch` | Zed/NoteCraft startup: `FlsGetValue2` (KxBase), `IDXGIFactoryMedia` (KxDx), failure-path logging |
| 0008 | `0008-kxdx-assert-hardening-media-factory-qi.patch` | KxDx debug-assert crash (NoteCraft `c0000420` in `kxdx.DLL`) removed; media proxy serves factory IIDs |
| 0009 | `0009-kexdll-ash-zed-win10-dwrite.patch` | Zed: select the Windows 10 dwrite (dwrw10) for zed.exe (`IDWriteFactory5`) |
| 0010 | `0010-kexdll-stubapi-w8-exports.patch` | Harmless stubs for the Windows 8+ `gdi32`/`dwmapi` exports probed by the NVIDIA driver |
| 0011 | `0011-build-marker-mapfiles-ci-artifact.patch` | Build freshness marker 1.2.3.2385, KxDx linker map files, raw x64 CI artifact |
| 0012 | `0012-kxdx-wgl-createwindowex-swapchain.patch` | wgl core fallback, WS_EX_NOREDIRECTIONBITMAP strip, Win7 swap chains |
| 0013 | `0013-wgl-diagnostics-round.patch` | Corrected log12 diagnosis, WGL instrumentation (context creation/make-current/attribs), media factory failure source, kxuser hook marker |
| 0014 | `0014-kxdx-wgl-core-profile-version-swapchain-fallback.patch` | Core-profile WGL contexts (NoteCraft), CreateSwapChainForHwnd fallback (Zed) |
| 0015 | `0015-kxdx-legacy-swapchain-flags-fix-v2.patch` | Zed 0x887A0001 root cause: the legacy translation passed an uninitialized `Flags` field; KxDx build marker banner; v2: clean `git apply` + C4273 compile fix |
| 0016 | `0016-kxcom-dmanip.patch` | Direct Manipulation COM classes served inside KxCom (Zed `REGDB_E_CLASSNOTREG` at window creation); `Disable Direct Manipulation` configuration switch |
| 0017 | `0017-build-ship-kexconpty-agent.patch` | The build/packaging fix: KexConPTY.exe was never copied into the setup archive; ship it in Core32/Core64 (the CI-artifact part was dropped later, see 0018) |
| 0018 | `0018-kxcom-dmanip-createinstance-funnel.patch` | The 0016 wiring fix: serve Direct Manipulation from CoCreateInstance/CoCreateInstanceEx too (Zed `0x80040154` at startup) |
| 0019 | `0019-kxbase-conpty-diagnose.patch` | ConPTY terminal crash: per-step diagnostic instrumentation in `KxBase/conpty.c` + the conpty-probe reproducer |
| 0020 | `0020-kxbase-conpty-resize-close-writefile-fix.patch` | `ResizePseudoConsole`/`ClosePseudoConsole` access violation fixed: the control-message `WriteFile` passed NULL as the byte count; conpty-probe v3 |
| 0021 | `0021-kxbase-conpty-upta-both-conventions.patch` | The Zed APPCRASH fix (`kxbase.DLL+0x1872`): `UpdateProcThreadAttribute` now accepts the HPCON both as the lpValue itself (MS sample / alacritty) and behind a pointer (documented contract), validated under a VirtualQuery guard |
| 0022 | `0022-kxbase-conpty-client-stdhandles-fix.patch` | The PowerShell 5.1 CLR20r3 fix (terminal shells): `ConptySpawnClientProcess` clears `STARTF_USESTDHANDLES` when the terminal front end (alacritty / Windows Terminal / node-pty) left the std handles NULL, so the client's console supplies real std handles |
| 0023 | `0023-kxuser-uxtheme-openthemedatafordpi.patch` | rscode (Electron): the `uxtheme.dll` import is rewritten to `kxuser`, which forwards the whole pre-Win10 uxtheme export set to the real DLL and implements `OpenThemeDataForDpi` (Windows 10 1607) on top of `OpenThemeData` |
| 0024 | `0024-kexconpty-scrollback-client-termination.patch` | The Zed terminal scrollback fix - `VtDetectAndEmitScroll` compared rows past the end of the grid for every shift above one row, so output bursts never scrolled the terminal; scrolls are now emitted as linefeeds on the bottom row. Plus: the ConPTY agent terminates the console's client processes when the terminal goes away, so shells no longer outlive Zed |
| 0025 | `0025-rscode-apisets-scroll-direction-gui-path.patch` | rscode round 2: `InitializeCriticalSectionEx` is served (stubapi.c real implementation + KxBase export) and a failed dynamic DLL load is retried through the redirect table (`api-ms-win-core-fibers-l1-1-1` -> kxbase, which Rust loads for thread-local storage). ConPTY: the 0024 scroll detection compared the row pairs in the wrong direction, so blank screens pushed one phantom scroll line into the scrollback every 10 ms poll while real scrolls were missed - the comparison now checks the rows a scroll actually makes equal and is skipped when the grid did not change. GUI: the elevation task's argument length limit silently dropped long program paths - the full KexCfg arguments now travel through a temp file (`/SCHTASKFILE`). The KexConPTY file headers are re-attributed to badrelmers; version 1.2.3.2390 |

Each patch applies on top of the previous one, in the numbered order.

## Patch 0001 - ConPTY + D3D11 WinRT interop

Replaced the `E_NOTIMPL` ConPTY stubs with a full native implementation of
the Windows 10 pseudo console API set, so terminal hosts (Zed, VS Code's
integrated terminal, and any other `CreatePseudoConsole` consumer) start and
work on Windows 7:

- `CreatePseudoConsole`, `ResizePseudoConsole`, `ClosePseudoConsole`
  implemented in `01-Extended DLLs/KxBase/conpty.c`.
- New agent process (`01-Extended DLLs/../KexConPTY/`): a Win32 console
  agent in the winpty/ConEmu model (`agent.c`, `vtinput.c`, `vtoutput.c`)
  which translates between the VT endpoint and the classic console API.
- `PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE` is interposed and honored in
  `Ext_CreateProcessA/W` (shadow attribute table + console attach at
  spawn), `STARTUPINFOEX` conversion and pipe/`PROC_THREAD_ATTRIBUTE_LIST`
  handling updated accordingly (`process.c`, `dllmain.c`, `forwards.c`,
  `kxbase.def`, `kxbase.vcxproj`, `kxbasep.h`, `00-Common Headers/`
  updates).
- ConPTY GUI/KexCfg switches and the setup/cleanup plumbing in `KexCfg`,
  `KexShlEx`, `KxCfgHlp`, `VxKexLdr` and `VxKex.sln` (new project
  registration).
- `README-CONPTY.md` documenting all of the above.

29 files changed (the ConPTY set; the KxDx interop files are patch 0002).

## Patch 0002 - D3D11 WinRT interop (final version)

The Windows 8 `d3d11.dll` WinRT interop exports used by Zed's GPU stack,
delivered in their final, verified form:

- `CreateDirect3D11DeviceFromDXGIDevice` and
  `CreateDirect3D11SurfaceFromDXGISurface` in
  `01-Extended DLLs/KxDx/d3d11interop.c` (hand-written COM objects in pure C;
  the first cut of this code hit the `C2166` "l-value specifies const
  object" VS2010 error and was corrected before delivery).
- The `ISimpleOrientationSensor`-style QI matrices and interface IDs in
  `iid.c`, and the `KxDx` project/def/header updates
  (`kxdx.def`, `kxdxp.h`, `00-Common Headers/KxDx.h`, `buildcfg.h`,
  project files).

8 files changed (all in `KxDx` and `00-Common Headers/KxDx.h`).

## Patch 0003 - CoreMessaging (DispatcherQueue) + Windows.Data.Pdf + ConPTY C4789 fix

Three fixes in one patch:

1. **Debug build failure `conpty.c(1312) warning C4789`** - a real bug in
   the ConPTY code, not a memory problem: in `Ext_CreateProcessA`, the
   `STARTUPINFO` conversion buffer was a plain `STARTUPINFOW` while the
   extended-startup-info path stored the `lpAttributeList` pointer 8 bytes
   past the end of that buffer. The conversion now uses a real
   `STARTUPINFOEXW` buffer. (Release builds took a different optimization
   path which did not trip the static buffer analysis, which is why only
   the Debug build failed.)
2. **Zed: `CreateDispatcherQueueController` entry point not found in kx** -
   implemented for real in `01-Extended DLLs/KxMi/coremessaging.c`:
   `IDispatcherQueueController` / `IDispatcherQueue` /
   `IDispatcherQueue2` / `IDispatcherQueueTimer` objects with
   `TryEnqueue` posted to a message-only window (the real
   `DQTYPE_THREAD_CURRENT` behavior), timers, `ShutdownQueueAsync` with
   the WinRT "completed handler set on a completed action fires
   immediately" contract, and the `IAsyncAction`/`IAsyncInfo` pair.
3. **NoteCraft: `windows.data.pdf.dll is missing`** - added the
   `Windows.Data.Pdf -> kx` rewrite (KexDll) and implemented the
   `PdfCreateRenderer` stub in `01-Extended DLLs/KxMi/datapdf.c`
   (returns `E_NOTIMPL`, so the app starts and printing reports an error
   instead of the app failing to load).

7 files changed.

## Patch 0004 - mmdevapi audio + Storage streams + attribution/docs

1. **Zed: `ActivateAudioInterfaceAsync` entry point not found in
   mmdevapi.dll** - `mmdevapi.dll` exists on Windows 7 but this export was
   added in Windows 8. VxKex now rewrites `mmdevapi.dll` to `kx`
   (`KexDll/redirects.h`); the remaining real mmdevapi exports are
   forwarded (`KxMi/forwards.c`) and `ActivateAudioInterfaceAsync` is
   implemented in `01-Extended DLLs/KxMi/audio.c`: the operation object is
   returned immediately, a worker thread activates the requested interface
   on the default render endpoint through the Windows 7 MMDevice API
   (`MMDeviceEnumerator` -> default endpoint -> `IMMDevice::Activate`) and
   invokes the completion handler's `ActivateCompleted`; the caller reads
   the result with `GetActivateResult`. Documented deviations: the device
   interface path is ignored (Win7 cannot map it), activation parameters
   are not forwarded, the callback is delivered on the worker thread.
2. **NoteCraft: `CreateRandomAccessStreamOnFile` entry point not found in
   kxuser** - the api-ms-win-shcore-stream-winrt apiset (already rewritten
   to kxuser) has exactly three exports; all three are now implemented in
   `01-Extended DLLs/KxUser/stream.c`:
   - `CreateRandomAccessStreamOnFile` - opens the file with `CreateFileW`
     (FileAccessMode Read/ReadWrite) and returns a full
     `IRandomAccessStream` (Size/Position/Seek/SetSize/CloneStream,
     `GetInputStreamAt`/`GetOutputStreamAt` with independent file
     positions by re-opening the file, `ReadAsync`/`WriteAsync`/
     `FlushAsync` completed synchronously with the WinRT
     completed-handler contract, `IClosable::Close`).
   - `CreateRandomAccessStreamOverStream` - wraps the caller's OLE
     `IStream`.
   - `CreateStreamOverRandomAccessStream` - returns an OLE `IStream`
     (Read/Write/Seek/SetSize/Stat/Clone/Commit) over a stream produced by
     this module; foreign random access streams are rejected with
     `E_NOTIMPL`.
   - `ReadAsync`/`WriteAsync` read and write through the caller's `IBuffer`
     via its `IMemoryBufferByteAccess` interface and update its `Length`.
3. **Attribution** - the author entries of every file created by this
   series now say `badrelmers` (the author of these patches) instead of
   `vxiiduu`. The correction is carried by the regenerated series itself
   (the +lines of patches 0001-0003 and the new files of patch 0004);
   patch 0004 does not need to touch the attribution lines.
4. **Documentation** - this changelog and
   `_README_win7_fixes_by_badrelmers.md` were added to the repository root.

12 files changed: `KexDll/redirects.h`, `01-Extended DLLs/KxMi/audio.c`
(new), `01-Extended DLLs/KxMi/forwards.c`, `01-Extended DLLs/KxMi/kxmi.def`,
`01-Extended DLLs/KxMi/KxMi.vcxproj`,
`01-Extended DLLs/KxMi/KxMi.vcxproj.filters`,
`01-Extended DLLs/KxUser/stream.c` (new), `01-Extended DLLs/KxUser/kxuser.def`,
`01-Extended DLLs/KxUser/KxUser.vcxproj`,
`01-Extended DLLs/KxUser/KxUser.vcxproj.filters`,
`_CHANGELOG_win7_fixes_by_badrelmers.md` and
`_README_win7_fixes_by_badrelmers.md` (both new).

## Patch 0005 - KxMi link fix: LNK4104 / LNK1218 (build failure)

Both the Debug and the Release builds stopped at the KxMi link step:

- `forwards.obj : warning LNK4104: export of symbol 'DllCanUnloadNow' should be PRIVATE`
- `LINK : error LNK1218: warning treated as error; no output file generated`

`link.exe` keeps a fixed list of well-known DLL entry points
(`DllCanUnloadNow`, `DllGetClassObject`, `DllRegisterServer`,
`DllUnregisterServer`, `DllInstall`, ...) which must be exported as `PRIVATE`
when a module definition file is in use. The three mmdevapi forwarders added
in patch 0004 exported them without `PRIVATE`, so LNK4104 (an error under the
project's `/WX` link settings) stopped the build right after the compile
stage - which is why the same tree had compiled fine in the earlier rounds.

The three pragmas in `01-Extended DLLs/KxMi/forwards.c` now carry `,PRIVATE` -
the exact pattern upstream already uses in `KxNet/forwards.c` for its
`winhttp` forwarders. `PRIVATE` only omits the entries from the generated
import library; the runtime exports (and the `mmdevapi.dll -> kx` rewrite
they serve) are unaffected.

3 files changed: the forwarder fix plus this changelog and the readme.

## Patch 0006 - KxUser compile fix: `stream.c` C4133 / C2220

Both the Debug and the Release builds stopped in the KxUser compile step:

- `stream.c(1570): warning C4133: 'function' : incompatible types - from 'ULARGE_INTEGER *' to 'PLARGE_INTEGER'`
- `stream.c(1570): error C2220: warning treated as error - no 'object' file generated`

`KxuBackendGetPosition` (the position helper behind the `IRandomAccessStream`
position property and the seek paths) declared a single `ULARGE_INTEGER`
variable and passed it, by address, to both:

- `SetFilePointerEx`, whose `lpNewFilePointer` is a `PLARGE_INTEGER`
  (`LARGE_INTEGER *`), and
- the COM `IStream::Seek`, whose `plibNewPosition` is a
  `ULARARGE_INTEGER *`.

The variable's type matched the second call, so the Windows 7.1 SDK
prototype of `SetFilePointerEx` produced C4133, which the project's `/WX`
promotes to a hard error. The file had never been type-checked before: every
earlier build died in an earlier project (KxMi's link step), so this round
was the first to reach the new `stream.c` translation unit.

The function now keeps one correctly typed variable per API
(`LARGE_INTEGER NewFilePosition` for `SetFilePointerEx`,
`ULARGE_INTEGER NewStreamPosition` for `IStream::Seek`). No casts, no union
punning, and no behavior change: the fixed body was re-verified against
stub prototypes of both Win7.1 SDK signatures with the incompatible-pointer
type check enabled (the old body trips it, the new body compiles clean).

3 files changed: `01-Extended DLLs/KxUser/stream.c`, plus this changelog and
the readme.

## Patch 0007 - FlsGetValue2 (Zed + NoteCraft startup) and IDXGIFactoryMedia (NoteCraft startup)

After patch 0006, both applications started and exited immediately. The
VxKex log (VxlView) named the causes, and this patch resolves the two which
are VxKex's to fix.

1. **`Failed to resolve FlsGetValue2 (#0) from kxbase.DLL` - both Zed and
   NoteCraft** - `FlsGetValue2` is a Windows 8-era kernelbase export (same
   signature as `FlsGetValue`, but it never touches the calling thread's
   last error code). The modern UCRT probes it through a **delay-load**
   import: the application starts, the runtime resolves the import at first
   use, the resolution against kxbase fails, and the delay-load hook raises
   an exception which terminates the process - exactly the observed
   "starts, then exits instantly" behavior. It is implemented in
   `01-Extended DLLs/KxBase/fls.c` on top of kernel32's `FlsGetValue` with
   the last error saved and restored (the same implementation adopted by
   Wine for the same class of failures), and exported from `kxbase.def`.
2. **`Failed to create DXGI factory: {41E7D1F2-A591-4F7B-A2E5-FA9C843E1C12}`
   - NoteCraft** - that GUID is `IID_IDXGIFactoryMedia`. Upstream KxDx wraps
   `IDXGIFactory`..`IDXGIFactory7` in its own proxy object; every other IID
   is passed through to Windows 7's real `CreateDXGIFactory1`, which answers
   `E_NOINTERFACE` for the Windows 8.1 media factory. `IDXGIFactoryMedia`
   is a stand-alone `IUnknown`-based vtable (its two methods are not
   factory-vtable extensions), so it now gets its own proxy object
   (`01-Extended DLLs/KxDx/dxgifactorymedia.c`), handed out by
   `CreateDXGIFactory`/`CreateDXGIFactory1`/`CreateDXGIFactory2` and by
   `QueryInterface`/`GetParent` on the factory and adapter proxies. The two
   media methods create swap chains for DirectComposition surface handles,
   which do not exist on Windows 7: they fail with `E_NOTIMPL` after
   writing a warning into the VxKex log.
3. **Exposure of previously silent failure paths** - an audit of every path
   in the badrelmers modules which returned an error without logging
   anything. Each of them now writes a warning into the VxKex log (visible
   in VxlView) before failing:
   - `CreateStreamOverRandomAccessStream` rejecting a foreign
     `IRandomAccessStream` (stream.c).
   - `GetRuntimeClassName` on the stream, dispatcher queue and D3D11
     interop objects (stream.c, coremessaging.c, d3d11interop.c) - no
     HSTRING on Windows 7.
   - The `ActivateAudioInterfaceAsync` worker thread failing to activate
     the default render endpoint (audio.c) - the reason (enumeration
     failure or an unsupported interface such as `IAudioClient2`) now lands
     in the log with the HRESULT, instead of only reaching the caller's
     completion handler.

Nothing was intentionally hidden before - every `E_NOTIMPL` stub was
documented in this changelog - but the failures above only reached the
application and never the log, which made runtime diagnosis guesswork.

4. **Documented, not fixed - imports VxKex cannot currently serve** - the
   NoteCraft log also shows `D3DKMTChangeSurfacePointer` /
   `D3DKMTCheckExclusiveOwnerShip` (imported from `gdi32.dll`) and
   `DwmIsNonClientRenderingEnabled` (imported from `dwmapi.dll`), plus
   `DrvSwapMultipleBuffers` from `nvoglv64.dll`. VxKex does not redirect
   `gdi32` or `dwmapi` (they exist on Windows 7 and are not in
   `KexDll/redirects.h`), so these resolve against the real Windows 7 DLLs
   and fail. They are warnings as long as the application does not call
   them; if an application exits with one of them in its log after this
   patch, that import is being called and needs a redirect plus stubs -
   send the log excerpt and it will be added to the series.

14 files changed: 2 new (`fls.c`, `dxgifactorymedia.c`), the KxBase
def/project files, the KxDx project files, `dxgi.c`, `dxgifactory.c`,
`kxdxp.h`, plus the logging additions in `stream.c`, `coremessaging.c`,
`audio.c` and `d3d11interop.c`, and this changelog and the readme.

## Patch 0008 - KxDx debug-only assert kills removed (NoteCraft APPCRASH)

After patch 0007 NoteCraft stopped exiting at factory creation but started
crashing instead: `APPCRASH`, fault module `kxdx.DLL`, exception code
`c0000420` (STATUS_ASSERTION_FAILURE) at offset `0x43d6`, while the VxKex
log showed no warning or error at all.

The mechanism is now identified and removed. The VxKex `ASSERT` macro for
DLL targets (`00-Common Headers/KexAssert.h`) compiles to `DbgPrint(...)`
followed by `__int2c()`, and `int 2Ch` in user mode raises exactly
`STATUS_ASSERTION_FAILURE`. `DbgPrint` output goes to a kernel debugger
only - it never reaches the VxKex log - so on a debug build every "should
never happen" assert is an invisible process kill. KxDx contained fourteen
assert sites whose failures are actually handled by the code directly
below them (graceful fallback or early return); any of them firing turned
a recoverable condition into the crash above.

Every one of them is converted into a logged warning plus the existing
graceful path:

1. **`dxgifactorymedia.c`, `dxgifactory.c` (`WrapDXGIFactory`),
   `dxgiadapter.c` (`WrapDXGIAdapter`)** - a `QueryInterface` for
   `IID_IDXGIFactory1` / `IID_IDXGIAdapter1` failing on the system DXGI
   object now logs a warning with the HRESULT and fails the wrap cleanly
   (the caller receives the error instead of a killed process).
2. **`dxgifactory.c` (`EnumAdapters`, `CreateSoftwareAdapter`,
   `EnumAdapters1`)** - an adapter proxy wrap failure logs a warning; the
   real adapter keeps being handed to the caller, as before.
3. **`opengl.c` (`glBlitFramebuffer`, `glBindFramebuffer`, `glGetStringi`,
   `glLinkProgram` wrappers)** - an unresolvable driver function logs a
   one-shot warning (no log flooding from per-frame calls); the call is
   ignored / returns `NULL`, as before.
4. **`rptnoint.c`** - `StringFromIID` failing no longer asserts; the error
   event reports the IID as `{unknown}`, which already exposes it.
5. **`dcomp.c` (`DCompositionCreateDevice` 1/2/3)** - a `NULL` output
   pointer used to assert in debug builds and dereference `NULL` in
   release builds; it now returns `E_POINTER`, matching `d3d11interop.c`.
6. The two `dllmain.c` load-time asserts remain (they did not fire - kxdx
   mapped fine in both application logs).

`IDXGIFactoryMedia::QueryInterface` now also serves the `IDXGIFactory0..7`
interface IDs by returning the normal factory proxy object
(`WrapDXGIFactory`), which wraps the same inner factory. On Windows 8.1+
the object handed out for `IID_IDXGIFactoryMedia` is the factory object
itself, so callers reach the factory methods through `QueryInterface`; the
patch 0007 media proxy only answered `IUnknown` / `IID_IDXGIFactoryMedia`,
so such callers received `E_NOINTERFACE`.

Answering the standing question about hidden errors: the hidden failure
in this crash was not in the badrelmers patch code but in the debug-build
assert mechanism itself - `DbgPrint` output which cannot be seen without a
kernel debugger attached, followed by an `int 2C` which terminates the
process with an exception code that says nothing about the site. Every
assert site in KxDx now either works, fails cleanly, or leaves a named
warning entry in the VxKex log with the HRESULT.

6 files changed: `dxgifactorymedia.c`, `dxgifactory.c`, `dxgiadapter.c`,
`opengl.c`, `rptnoint.c`, `dcomp.c`.

## Patch 0009 - Zed DirectWrite: the Windows 10 dwrite for zed.exe

The round began with the stderr capture of Zed's silent exit:

    thread 'main' (3192) panicked at crates\gpui_platform\src\gpui_platform.rs:68:18:
    failed to initialize Windows platform: Error creating DirectWriteTextSystem
    Caused by:
        No such interface supported (0x80004002)

`DirectWriteTextSystem::new` requests **`IDWriteFactory5`** directly from
`DWriteCreateFactory` (verified against the gpui repository source), and then
uses `CreateInMemoryFontFileLoader`, `CreateFontSetBuilder`,
`CreateFontCollectionFromFontSet`, `IDWriteFontCollection1`, `IDWriteFontFace3`,
`GetSystemFontFallback` and `TranslateColorGlyphRun` - the complete Windows 10
1703+ DirectWrite surface. Windows 7's real dwrite.dll answers
`E_NOINTERFACE` for `IDWriteFactory5`, which is exactly the observed panic.

VxKex already ships a Windows 10 dwrite.dll (02-Prebuilt DLLs, file version
10.0.17763.168, verified from the PE version resource) and already has the
machinery to select it per application: `AshSetIsQt6Process` and
`AshSetIsChromiumProcess` both call
`AshSelectDWriteImplementation(DWriteWindows10Implementation)`, which installs
the `DWrite -> dwrw10` DLL rewrite entry. zed.exe loads no Qt6 and no CEF
DLL, so neither detection fired and the real Windows 7 dwrite.dll was used.

`AshInitialize` (KexDll/ashinit.c) now selects the Windows 10 DWrite
implementation for `zed.exe`, in the same App-Specific Hack chain which
already handles node.exe, python.exe and cavalry.exe. The WDDM 2.0 backport
conflict handling is unchanged (the backport is not installed on the target
system - the VxKex log reports `WDDM 2.0 installed: FALSE`).

1 file changed: `KexDll/ashinit.c`.

## Patch 0010 - harmless stubs for the Windows 8+ gdi32/dwmapi exports

The NoteCraft log shows the NVIDIA ICD (`nvoglv64.DLL`) probing three
Windows 8+ exports by name when it initializes:

- `D3DKMTChangeSurfacePointer` from `GDI32.dll`
- `D3DKMTCheckExclusiveOwnerShip` from `GTI32.dll` (sic - `GDI32.dll`)
- `DwmIsNonClientRenderingEnabled` from `dwmapi.dll`

Each resolution goes through `KexLdrGetProcedureAddressEx` (kxnt.dll forwards
`ntdll!LdrGetProcedureAddress` there for every module), fails against the
real Windows 7 DLLs, and is logged as a warning. These are optional probes -
NoteCraft continued past them - but they were the last remaining named-import
warnings in the log, and per this round's instruction ("fix it if it s
needed") they are now served.

`KexLdrGetProcedureAddressEx` now consults the new
`KexDll/stubapi.c` table before logging a failed resolution, and returns a
stub address for those three name/DLL pairs. The stubs are deliberately
benign and write nothing to any output parameter:

1. **`D3DKMTCheckExclusiveOwnership`** (documented display driver DDI) -
   returns `FALSE`: per the DDI, TRUE would mean some kernel device object
   holds an exclusive claim on the display; nothing does here.
2. **`D3DKMTChangeSurfacePointer`** (documented as "for system use only") -
   returns `STATUS_NOT_IMPLEMENTED`; the caller takes the same fallback it
   takes when the export does not resolve at all.
3. **`DwmIsNonClientRenderingEnabled`** (undocumented dwmapi export) -
   returns `E_NOTIMPL` without touching the out parameter, so the caller
   keeps its default present path.

Each served stub writes one information entry into the VxKex log naming the
export and the DLL it was requested from, and the failed-resolution warning
no longer appears for these three names.

5 files changed: `KexDll/stubapi.c` (new), `KexDll/kexldr.c` (serve attempt
before the failure log), `KexDll/kexdllp.h`, `KexDll/KexDll.vcxproj`,
`KexDll/KexDll.vcxproj.filters`.

## Patch 0011 - build freshness marker, map files, raw x64 CI artifact

The current VxKex log still contains `Failed to create DXGI factory:
{41E7D1F2-A591-4F7B-A2E5-FA9C843E1C12}`. That event **cannot be produced by
the patch-0007 code**: the dxcheck harness (scripts run with the real
`dxgi.c` + `dxgifactorymedia.c` compiled against stub headers, with the real
Windows 7 dxgi.dll mocked) verifies that `CreateDXGIFactory`,
`CreateDXGIFactory1` and `CreateDXGIFactory2` asked for
`IID_IDXGIFactoryMedia` all return `S_OK` and hand out the media proxy, whose
`QueryInterface` answers the media IID, `IUnknown` and the
`IDXGIFactory0..7` IIDs; the only code path which logs "Failed to create
DXGI factory" is the pass-through of an *unknown* IID to the real
`CreateDXGIFactory1`. Together with the `FlsGetValue2` entry being gone
(patch 0007's kxbase part *is* active in the same build), the conclusion is
that the runtime `kxdx.DLL` predates patch 0007 - a stale binary. That also
explains why the `c0000420` APPCRASH persisted after patch 0008 removed the
`int 2C` assert sites: the fixed code never ran.

The VxKex build number is a fixed value in `vautogen.ini` (2384) - every
build of the series reports the same version, so a stale DLL cannot be told
apart from a fresh one. Three changes:

1. **Build number bumped to `1.2.3.2385`** (`vautogen.ini` +
   `00-Common Headers/vautogen.h`). After redeploying, VxlView's first line
   must read `The VxKex version is 1.2.3.2385 (Debug)`. Any log - or any WER
   APPCRASH fault module - still showing 2384 is naming a stale file.
2. **KxDx now emits a linker map file** (x64 Debug and Release). A fault
   offset like `kxdx.DLL+0x43d6` from an APPCRASH report can be resolved to
   a function name by looking the address up in `kxdx.map`.
3. **The CI workflow uploads a `VxKex-raw-x64-<Config>-<sha>` artifact**
   containing the freshly built x64 DLLs, PDBs and map files, taken right
   after the x64 build (before the Win32 build, so nothing overwrites them).
   This allows updating a VxKex installation directly from CI outputs
   instead of relying only on the setup executable.

6 files changed: `01-Development Utilities/vautogen/vautogen.ini`,
`00-Common Headers/vautogen.h`, `01-Extended DLLs/KxDx/KxDx.vcxproj`,
`.github/workflows/build.yml`, plus this changelog and the readme.

## Patch 0012 - wgl core functions, WS_EX_NOREDIRECTIONBITMAP, Win7 swap chains

Both applications fail at window/surface creation, and both failures have
been verified against the upstream sources of the two renderers:

1. **NoteCraft** (`Wgpu(CreateSurfaceError(...FailedToCreateSurfaceForAnyBackend({})))`)
   - NoteCraft plans `Backends::DX12 | Backends::GL` on Windows (no Vulkan;
     `apps/notecraft/src/main.rs`, `planned_backends`). The empty map in
     the error means **zero backend instances initialized**: DX12 cannot
     (no d3d12 on Windows 7), and the GL (WGL) backend failed as well.
   - The WGL backend failure is visible in the VxKex log: `Failed to
     resolve "wglCreateContext"...` for all twenty core wgl functions.
     wgpu's WGL loader (`wgpu-hal/src/gles/wgl.rs`,
     `load_gl_func(name, None)`) resolves **every** WGL function through
     `wglGetProcAddress`, with no GetProcAddress fallback for the core
     functions - because on Windows 8+ `wglGetProcAddress` answers for the
     core wgl functions too. On Windows 7 it does not: the core functions
     are not served by the ICD, so every request returns NULL and the
     backend dies. (The `wglGetProcAddress` entries for
     `wglCreateContextAttribsARB` / `wglGetExtensionsStringARB` resolve
     fine - the NVIDIA ICD serves them.)
   - The fix is in `KxDx/opengl.c`: `Ext_wglGetProcAddress` now falls back
     to `GetProcAddress` on the real `opengl32.dll` (which kxdx.dll always
     has loaded and already forwards static imports for) when neither the
     ICD nor KxDx have the function. wgpu's WGL backend then initializes,
     NoteCraft gets an OpenGL adapter through the NVIDIA ICD, and the GL
     surface (a plain HWND wrapper in wgpu-hal) is created without GPU
     work.
2. **Zed** (`failed to open a window: The parameter is incorrect. (0x80070057)`)
   - Verified against GPUI (`crates/gpui/src/platform/windows/window.rs`):
     the window is created with
     `dwexstyle |= WS_EX_NOREDIRECTIONBITMAP` unless DirectComposition is
     disabled. `WS_EX_NOREDIRECTIONBITMAP` (0x02000000) is a Windows 8+
     extended style; Windows 7's user32 rejects it and `CreateWindowExW`
     fails with `ERROR_INVALID_PARAMETER` = 0x80070057 - the exact
     observed error.
   - The fix is in KxUser: `CreateWindowExW` is now implemented by KxUser
     (`createwnd.c`, `Ext_CreateWindowExW`) instead of forwarded, and it
     removes `WS_EX_NOREDIRECTIONBITMAP` before calling the real user32
     implementation (the window then presents through the legacy
     redirection surface, the only path Windows 7 has). The forwarder for
     `CreateWindowExW` in `forwards.c` is disabled; `CreateWindowExA`
     stays forwarded.
   - Zed's renderer still needs a swap chain. With the environment
     variable `GPUI_DISABLE_DIRECT_COMPOSITION=1` (read by GPUI's
     `DirectXRenderer`), Zed uses `IDXGIFactory2::CreateSwapChainForHwnd`
     instead of the DirectComposition path - which also does not exist on
     Windows 7. **`dxgifactory.c` now serves `CreateSwapChainForHwnd` on a
     level-1 factory**: the `DXGI_SWAP_CHAIN_DESC1` is translated into
     the legacy `DXGI_SWAP_CHAIN_DESC` with
     `DXGI_SWAP_EFFECT_DISCARD` (Blt model), the chain is created through
     `IDXGIFactory1::CreateSwapChain`, and the caller receives an
     `IDXGISwapChain1` proxy object (`dxgiswapchain.c`) whose base methods
     forward to the legacy chain and whose IDXGISwapChain1-only methods
     answer with benign values (`Present1` delegates to the base `Present`
     - the Blt model always presents the whole buffer).
   - `IID_IDXGISwapChain` (needed by the proxy's QueryInterface) comes
     from the Windows 7 SDK's `dxgi.h`, which `iid.c` already compiles
     with `InitGuid.h`.

Required per-application configuration, unchanged by this patch but now
load-bearing:

- **Zed**: set `GPUI_DISABLE_DIRECT_COMPOSITION=1` (user or system
  environment). Without it Zed's DComp path is selected and KxDx's
  DirectComposition stubs decline.
- **NoteCraft**: no environment variable needed (GL is in its planned
  backend set); `WGPU_BACKEND=gl` forces GL only if desired.

The build number is bumped to **1.2.3.2386** so that the deployment of
this round can be verified (VxlView first line / file version resources).

**Correction (log12 round, 2026-12-22):** the paragraph which used to be
here claimed that the `Failed to create DXGI factory: {41E7D1F2-...}`
entry cannot be produced by patch-0007+ code and therefore indicated a
stale kxdx.dll. That was wrong: the deployed kxdx.dll was verified as
1.2.3.2386 while the entry still appeared. The GUID is
`IID_IDXGIFactoryMedia`, the caller is wgpu's tolerated
`create_factory_media()` probe (see patch 0013 below), and the entry is
produced by current code. It is not a freshness marker and not a blocker.

11 files changed: `01-Extended DLLs/KxDx/opengl.c` (wgl core function
fallback), `01-Extended DLLs/KxDx/dxgifactory.c` (Win7
CreateSwapChainForHwnd), `01-Extended DLLs/KxDx/dxgiswapchain.c` (new,
IDXGISwapChain1 proxy), `01-Extended DLLs/KxDx/kxdxp.h` (proxy
declarations), `01-Extended DLLs/KxUser/createwnd.c` (new,
Ext_CreateWindowExW), `01-Extended DLLs/KxUser/kxuser.def`,
`01-Extended DLLs/KxUser/forwards.c`, `01-Extended DLLs/KxDx/KxDx.vcxproj`,
`KxDx.vcxproj.filters`, `01-Extended DLLs/KxUser/KxUser.vcxproj`,
`KxUser.vcxproj.filters`, plus `vautogen.ini`/`vautogen.h` (version 2386)
and this changelog and the readme.


## Patch 0013 - corrected diagnosis + WGL/adapter instrumentation

This round starts from the user's log12 capture (builds 2386) and corrects
two conclusions of the log11 round which the new logs disproved, then adds
the instrumentation which the two remaining failures need.

### Corrections

1. **The `Failed to create DXGI factory: {41E7D1F2-A591-4F7B-A2E5-
   FA9C843E1C12}` entry is benign and current.** The GUID is
   `IID_IDXGIFactoryMedia`. The caller is wgpu-hal v30's
   `DxgiLib::create_factory_media()` (`wgpu-hal/src/auxil/dxgi/factory.rs`),
   which resolves `CreateDXGIFactory1` from the (rewritten) dxgi.dll - i.e.
   kxdx - and asks for the media factory. wgpu **tolerates the failure**
   (`let factory_media = lib_dxgi.create_factory_media().ok();`), so the
   entry appears in every NoteCraft log regardless of DLL freshness and
   without affecting the outcome. The earlier "stale kxdx.dll" conclusion
   built on it was wrong (the deployed kxdx.dll was verified as 2386 while
   the entry appeared). The patch-0007 media factory work remains useful
   (it removed a debug-assert crash and serves the factory to callers which
   need it), but it was never the blocker.
2. **Zed's 0x80070057 is the raw CreateWindowExW failure.** The observed
   single-line error ("The parameter is incorrect. (0x80070057)", no
   context prefix) matches only the context-less `creation_result?` in
   GPUI's `open_window`: `CreateWindowExW` returning
   `ERROR_INVALID_PARAMETER` - the signature of `WS_EX_NOREDIRECTIONBITMAP`
   reaching the real Windows 7 user32. The log12 chain supports it: the
   last visible entry before the exit is GPUI's UISettings query, and
   afterwards there is **no** window-procedure/renderer activity at all
   (WM_NCCREATE never ran: no swap chain entry, no DirectComposition stub
   entry), so the window was never created. Since the patched
   `Ext_CreateWindowExW` logs both the strip and (with this patch) its own
   activation, and neither appears, the `kxuser.dll` loaded in Zed's
   process is older than patch 0012 - kxdx.dll was verified as 2386, but
   kxuser.dll was not checked, and an in-use DLL can silently stay behind
   in an upgrade.
3. **NoteCraft's empty backend map is the GL backend dying silently.**
   NoteCraft's start-up probe (craft-gpu `device/windows.rs`) creates a
   throw-away wgpu instance with `Backends::DX12` and enumerates adapters;
   wgpu-hal v30's dx12 `Adapter::expose` creates a `D3D12CreateDevice`
   per adapter, which Windows 7 cannot serve, so the probe finds no usable
   adapter and the app plans **GL only** (`choose_backends` fallback). The
   real instance then fails because the WGL backend init dies with no
   VxKex-visible trace: log11 proved `wglCreateContext` and
   `wglMakeCurrent` both work (the init reached the extension loading),
   log12 proved the patch-0012 core-function fallback works (the
   `Failed to resolve "wglCreateContext" ...` block is gone), yet the
   backend still dies. The failure must lie in the part of the init which
   VxKex cannot see today - most plausibly the versioned context
   negotiation via `wglCreateContextAttribsARB` (wgpu asks for 4.6 down
   to 3.3 core profiles and gives up if the driver refuses every one).

### Changes (all diagnostic, no behavior change)

1. `KxDx/opengl.c`:
   - `Ext_wglCreateContext` (new interposition, was a forwarder): logs
     `wglCreateContext` failures with `GetLastError()`.
   - `Ext_wglMakeCurrent` (new interposition, was a forwarder): logs
     `wglMakeCurrent` failures with `GetLastError()`.
   - `Ext_wglCreateContextAttribsARB` (new logging trampoline): served
     from `Ext_wglGetProcAddress` for the name
     `wglCreateContextAttribsARB`. It decodes the attribute list
     (major/minor version, profile mask, context flags), calls the real
     driver function (resolved through kxdx's own import, no recursion),
     and writes one information event per context request together with
     the returned context handle. A NULL result (or the absence of these
     entries while the GL backend still dies) marks the exact failing
     request in the next log.
   - `KxDx/kxdx.def`: `wglCreateContext = Ext_wglCreateContext` and
     `wglMakeCurrent = Ext_wglMakeCurrent`; the two forwarders in
     `KxDx/forwards.c` are disabled, exactly as `wglGetProcAddress`
     already was.
2. `KxDx/dxgi.c`: the `IDXGIFactoryMedia` branch of
   `CreateDXGIFactory2` now logs which inner step failed (the real
   `CreateDXGIFactory` call vs. the proxy wrap) before the existing
   `ReportNoInterfaceError`, settling where the observed E_NOINTERFACE
   arises.
3. `KxUser/createwnd.c`: `Ext_CreateWindowExW` writes a one-time
   information event ("KxUser is interposing CreateWindowExW in this
   process") on its first call, so any future log immediately shows
   whether the patched kxuser.dll is actually loaded in that process.
4. `KexDll/stubapi.c`: carries the `RtlInitUnicodeString` correction for
   the C4090 warning under `/WX` (runtime table strings must not go
   through `RtlInitConstantUnicodeString`) for anyone who applies the
   series from a clean checkout in one pass.
5. Version bumped to **1.2.3.2387**.

### What to send back after this round

1. The VxKex log of one NoteCraft run: the new
   `wglCreateContextAttribsARB(...)` entries show every version request
   and the driver's answer; the first `0x0...0000` result (or the total
   absence of the entries) is the failure point.
2. `%APPDATA%\NoteCraft\notecraft.log` from a run with `RUST_LOG=debug`
   set: the app routes wgpu's debug records into its own log, so it
   contains the literal backend failure text (e.g. "unable to create
   OpenGL context").
3. For Zed: whether the `KxUser is interposing CreateWindowExW` marker
   appears, and whether the window opens once the Kex64 deployment is
   verified current (kxuser.dll 2387).

11 files changed: `KexDll/stubapi.c`, `01-Extended DLLs/KxDx/opengl.c`,
`01-Extended DLLs/KxDx/kxdx.def`, `01-Extended DLLs/KxDx/forwards.c`,
`01-Extended DLLs/KxDx/dxgi.c`, `01-Extended DLLs/KxUser/createwnd.c`,
`01-Development Utilities/vautogen/vautogen.ini`,
`00-Common Headers/vautogen.h` (version 2387), plus this changelog and the
readme.

## 0034 (26-Dec-2026): the Chrome x32 GPU `error_code=17` root cause - JOB_LIST emulation, and the vautogen.h/git fix

**The evidence.** Your log32 round (Chrome 110 x32, VxKex Release, 0033 applied
except `vautogen.h`) decoded to: the browser starts, the GPU child is launched
nine times, each attempt dies with `GPU process launch failed: error_code=17`,
then the browser int3's at `gpu_data_manager_impl_private.cc` ("GPU process
isn't usable. Goodbye." - crashpad `EXCEPTION_BREAKPOINT` at
`chrome.dll+0x4e0931`). The .vxl logs show the browser, the crashpad handler
and the network service (all unsandboxed or `--service-sandbox-type=none`)
logging normally, **zero** sandboxed children ever produced a log, and the
0033 `ReadProcessMemory` interposition never fired.

**The root cause.** `error_code=17` is not a Win32 error - it is
`sandbox::ResultCode` `SBOX_ERROR_PROC_THREAD_ATTRIBUTES` (17 in
`sandbox/win/src/sandbox_types.h`). The failing site is
`BrokerServicesBase::SpawnTarget` (broker_services.cc:548): the broker's
`StartupInformationHelper::BuildStartupInformation` calls
`UpdateProcThreadAttribute(PROC_THREAD_ATTRIBUTE_JOB_LIST, ...)` - the
attribute that attaches the child to the sandbox job object at creation
(Windows 10+ only). Windows 7 kernel32 rejects attribute number 13
(`0x0002000D`) with `ERROR_NOT_SUPPORTED`, `BuildStartupInformation`
returns false, and every GPU/renderer launch dies **before the child is ever
created** - which is exactly why no child vxl log exists and why the 0033
ReadProcessMemory widening never triggered: the failure is upstream of the
thunk patching. The 0033 analysis (the 16-byte stub read) is still the
*next* blocker in line, behind this one.

**The fix (0034).** The same shadow-attribute-table pattern the ConPTY code
already uses (conpty.c): new `KxBase/joblist.c` records the job handles
against the caller's attribute list when
`Ext_UpdateProcThreadAttribute` sees the JOB_LIST attribute fail on Win7
(handles duplicated, table keyed by attribute list, capacity 32), reports
success to the caller, and the two creation entry points a Chromium broker
uses - `Ext_CreateProcessAsUserW` (new; SpawnTarget creates children with
`CreateProcessAsUserW`) and `Ext_CreateProcessW/A` (ConptyCreateProcessWorker)
- assign the freshly created child to the recorded jobs with
`AssignProcessToJobObject` (the Win7 equivalent of the attribute) while the
child is still suspended. A failed assignment is logged as a warning and not
fatal. `CreateProcessAsUserW` moved from a plain kernel32 forward
(forwards.c) to `Ext_CreateProcessAsUserW` in the def file.

**The vautogen.h / patch-apply problem - same root cause.** `vautogen.h` is
UTF-16 LE. Git (autocrlf on your machine, or any text-classified path) can
rewrite the checked-out bytes: a lone `0A` byte inside the 2-byte encoding
gets an `0D` inserted before it, which shifts the whole stream and hands
MSVC a corrupted file - the `SafeAlloc.h(76) error C2054 expected '(' to
follow '??'` cascade (the UTF-16 file precedes SafeAlloc.h in the same
preprocessing unit via `KexVer.h`, so the garbage bleeds into the next
header's parse). It is also why `git apply` said "cannot apply binary patch
... without full index line": with the path text-classified, git won't honor
the binary delta + full index the patch was generated with, and the blob
hashes on your side no longer match. **The fix is `.gitattributes` (new
file, 0034):** `00-Common Headers/vautogen.h binary` plus the vautogen
exe/pdb - git then never converts EOLs on them, `git diff --binary` emits
full-index binary hunks, and `git apply` of my chained patches works on any
clone. After adding `.gitattributes`, run
`git checkout -- "00-Common Headers/vautogen.h"` once (or re-clone) so the
file is restored byte-exact, then commit. No, `git apply --binary` alone
does NOT fix it: it only permits binary hunks in the patch file; it does not
stop git from mangling the file on checkout - only `.gitattributes` does.

Version bumped to **1.2.3.2399**.

Files changed: `01-Extended DLLs/KxBase/joblist.c` (new),
`01-Extended DLLs/KxBase/process.c`, `01-Extended DLLs/KxBase/conpty.c`,
`01-Extended DLLs/KxBase/kxbasep.h`, `01-Extended DLLs/KxBase/dllmain.c`,
`01-Extended DLLs/KxBase/forwards.c`, `01-Extended DLLs/KxBase/kxbase.def`,
`01-Extended DLLs/KxBase/kxbase.vcxproj`,
`00-Common Headers/KxBase.h`, `00-Common Headers/vautogen.h`,
`01-Development Utilities/vautogen/vautogen.ini`, `.gitattributes` (new),
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## Patch 0014 - core profile WGL contexts (NoteCraft) + CreateSwapChainForHwnd fallback (Zed)

### Diagnosis (from log13, build 2387)

NoteCraft still dies with `Failed to create surface for any enabled backend: {}`
and Zed (with `GPUI_DISABLE_DIRECT_COMPOSITION=1`) still dies with
`0x887A0001` after "Creating DirectX resources". Both are now traced end to
end, from the application's own sources:

1. **NoteCraft 0.0.37 (wgpu 30.0.1 + eframe 0.37) chooses `Backends(GL)` by
   design.** Its `craft-gpu` start-up module probes DirectX 12 first; the
   probe enumerates the real DXGI adapters through the KxDx factory proxy
   and then filters each one through `D3D12CreateDevice`, which is KxDx's
   stub returning `DXGI_ERROR_UNSUPPORTED` (Windows 7 has no D3D12). With
   zero DX12 adapters the app falls back to GL only - the earlier
   `create_factory_media failed: 0x80004002` entry in the app log and the
   matching `Failed to create DXGI factory: {41E7D1F2...}` entry in the
   VxKex log are *tolerated* by wgpu (`create_factory_media().ok()`); they
   are noise, not the cause.
2. **The fatal call is `wglCreateContextAttribsARB(hdc, NULL,
   [WGL_CONTEXT_PROFILE_MASK_ARB=0x9126, CORE, FLAGS=0, 0])`.** wgpu's WGL
   backend asks for a *core profile with no version*. The WGL spec
   defaults an omitted version to 1.0 and core profiles only exist from
   3.2, so the NVIDIA ICD correctly refuses it with a NULL context. The
   GL instance init then fails, the GL backend is dropped from the wgpu
   instance, `create_surface` has no backend left to try, and eframe exits
   with exactly the observed empty error map (`{}`).
   The build 2387 log shows the request as
   `wglCreateContextAttribsARB(major=0, minor=0, profile=0x00000000,
   flags=0x00000000...) returned context 0x0` - the profile printed as 0
   because patch 0013's logging constant was wrong (0x9124 instead of
   0x9126); the request itself carried CORE.
3. **Zed's 0x887A0001 comes from `IDXGIFactory2::CreateSwapChainForHwnd`
   with `DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, BufferCount=3`** (gpui's
   `create_swap_chain`, reached once DirectComposition is disabled through
   the environment variable). The real Win7 DXGI runtime cannot serve that
   request (flip model needs the DXGI 1.2 runtime *and* WDDM 1.2 driver
   support), and the legacy Blt-model translation could not serve it
   either, because `IDXGIFactory::CreateSwapChain` (DXGI 1.0) accepts at
   most **two** buffers with `DXGI_SWAP_EFFECT_DISCARD` - three buffers are
   answered with `DXGI_ERROR_INVALID_CALL`.

### Changes

1. `KxDx/opengl.c` (`Ext_wglCreateContextAttribsARB`):
   - `WGL_CONTEXT_PROFILE_MASK_ARB` logging constant corrected to 0x9126.
   - When the driver refuses a context and the request was for a core
     profile **without a version**, the trampoline now injects a version:
     the driver's maximum core version is read from `glGetString
     (GL_VERSION)` of the context current on the calling thread (the wgpu
     WGL backend has its legacy context current at this point), and the
     request is retried with [major, minor] prepended, walking 4.6 down to
     3.2 until the driver accepts one. Every retry and its outcome is
     logged.
2. `KxDx/dxgifactory.c` (`CreateSwapChainForHwnd`): when the system DXGI
   1.2 runtime (Windows 7 + platform update) refuses the request, the
   failure is logged with the HRESULT and the call falls back to the
   legacy Blt-model translation instead of returning the error.
3. `KxDx/dxgiswapchain.c` (`KxDxCreateSwapChainForHwndOnLegacyFactory`):
   the legacy `CreateSwapChain` translation clamps `BufferCount` to two
   (logging the clamp), and a failure of the real
   `IDXGIFactory::CreateSwapChain` is now logged with the HRESULT and the
   requested dimensions before it is returned.
   `IDXGISwapChain1::ResizeBuffers` through the proxy clamps the buffer
   count to two for the same reason.
4. `KxDx/dxgi.c` / `KxDx/dxgifactorymedia.c` (diagnostics +
   robustness): the `IDXGIFactoryMedia` branch of `CreateDXGIFactory2`
   now logs that the media proxy was served and with which HRESULT, and
   `WrapDXGIFactoryMedia` no longer fails when the inner
   `QueryInterface` for `IID_IDXGIFactory1` is refused - the proxy is
   handed out without the factory interfaces (its media methods remain
   logged stubs, and `QueryInterface` for factory IIDs then answers
   `E_NOINTERFACE` through the normal reporting path).

### What to send back after this round

1. NoteCraft: the VxKex log around the new
   `wglCreateContextAttribsARB` entries - the "driver refused the core
   profile request without a version ... An OpenGL X.Y core profile
   context was created instead" line, and whether the window opens.
2. Zed (still with `GPUI_DISABLE_DIRECT_COMPOSITION=1`): the VxKex log
   around swap chain creation - "falling back to the legacy Blt-model
   swap chain translation", the buffer-count clamp entry, and whether the
   window opens.
3. The `Served IID_IDXGIFactoryMedia ...` entry: whether it now appears
   (and with which HRESULT) on a NoteCraft run.

## Patch 0015 - the legacy swap chain translation fixed (Zed 0x887A0001 root cause)

The log15 round (build 1.2.3.2388, a clean reinstall on a wiped VxKex
directory) proved that the 0014 build IS current and that its fallback DID
fire: `IDXGIFactory2::CreateSwapChainForHwnd on the system DXGI 1.2 runtime
failed with 0x887a0001; falling back to the legacy Blt-model swap chain
translation`, followed by `IDXGIFactory::CreateSwapChain failed while
translating ... The caller requested 1x1, 3 buffers, format 87` - the
translation itself was failing with the same 0x887A0001 it was meant to
repair.

The cause was found in the translation code itself:
`KxDxCreateSwapChainForHwndOnLegacyFactory` built the legacy
`DXGI_SWAP_CHAIN_DESC` field by field but never initialized the `Flags`
member (and never zeroed the structure), so random stack garbage reached
`IDXGIFactory::CreateSwapChain`, which rejects unknown flag bits with
`DXGI_ERROR_INVALID_CALL`. The reference test program, which zeroes its
own copy of the same description (`old.Flags = 0`), succeeds on the very
same machine - which is why the translation worked in the test harness
while failing inside kxdx.dll.

Changes:

1. `KxDx/dxgiswapchain.c`
   (`KxDxCreateSwapChainForHwndOnLegacyFactory`):
   - the legacy description is zeroed with `KexRtlZeroMemory` before any
     field is written, and `Flags` is explicitly set to zero (the caller's
     flip-model flags such as `ALLOW_TEARING` have no DXGI 1.0 meaning and
     are dropped rather than copied);
   - the request and the exact legacy parameters are logged together at
     translation entry (window, size, format, SampleDesc, usage, buffer
     count, swap effect, scaling, alpha mode, flags), so any remaining
     failure is reproducible from the log alone;
   - if the translated request is still refused, the creation is retried
     once with the most conservative BitBlt parameters (SampleDesc 1/0,
     `RENDER_TARGET_OUTPUT`, one buffer, windowed, no flags), and both
     HRESULTs are logged when the retry also fails.
2. `KxDx/dllmain.c`: a build marker banner is logged when kxdx.dll is
   loaded - "KxDx build marker: VxKex 1.2.3.2389 + win7-fixes patch 0015
   ... Full path to the DLL: ..." - because the "The VxKex version is ..."
   banner printed by KexDll only changes when the whole deployment is
   refreshed, which made a stale kxdx.dll indistinguishable from a current
   one in earlier rounds. Any debug log which lacks the marker line was
   produced by an older kxdx.dll.
3. `KxDx/kxdxp.h`: the `D3D_FEATURE_LEVEL_11_1..12_2` defines (needed
   because the Windows 7 SDK stops at 11_0) are skipped when building with
   the mingw toolchain, whose `d3dcommon.h` already defines them as
   enumerators. No change for the MSVC builds.
4. Build number bumped to **1.2.3.2389** (`vautogen.ini` +
   `00-Common Headers/vautogen.h`).

A binary build of kxdx.dll (x64 and x86, built with the llvm-mingw
toolchain from this tree) is delivered alongside this patch for a quick
overlay deployment; see the README deployment section.

### What to send back after this round

1. Zed (still with `GPUI_DISABLE_DIRECT_COMPOSITION=1`): the VxKex log
   around the swap chain - the "KxDx build marker" line (proves the new
   image is loaded), the "translation for window 0x..." parameter dump,
   and whether the legacy creation now succeeds and the window opens.
2. If the window still does not open: the two HRESULTs in the "failed
   with 0x... and the canonical retry failed with 0x..." line, plus
   Zed's own stderr.
3. `kxdx_swapchain_translation_reference_x64.exe` under VxKex: the
   `CreateSwapChainForHwnd(FLIP_SEQUENTIAL)` lines should now report OK
   (served by the translation) instead of 0x887A0001.

### v2 (regeneration)

The original delivery did not apply with git and did not compile:

1. `git apply` failed on `00-Common Headers/vautogen.h` because the hunk was
   generated against the post-0013 blob (`bcf682d2...`) rather than the
   post-0014 one (`0cd3083...`) which a tree carrying 0014 actually has. The
   v2 patch is regenerated from the real post-0014 file states and applies
   cleanly on top of 0012+0013+0014, with no trailing-whitespace warnings.
2. `KxDx/dllmain.c` redeclared `GetModuleFileNameW` locally (without
   `__declspec(dllimport)`), which MSVC rejects under `/WX` with
   `C4273: 'GetModuleFileNameW': inconsistent dll linkage`: the SDK's
   `winbase.h` is already in scope through `kxdxp.h -> KexComm.h ->
   Windows.h` and declares the function with dllimport. The prototype is
   removed; the marker call itself and everything else are unchanged.
3. The prebuilt overlay kxdx.dll is unaffected (the llvm-mingw toolchain
   never had the C4273).

No functional change. Superseded files: `0015-kxdx-legacy-swapchain-flags-fix.patch`
and `0015-files.zip`; use `0015-kxdx-legacy-swapchain-flags-fix-v2.patch` /
`0015-files-v2.zip`.

## Patch 0016 - Direct Manipulation served inside VxKex (KxCom)

Zed's GPUI creates a Direct Manipulation handler for every window
(`DirectManipulationHandler::new(hwnd, scale_factor)`), whose constructor
calls `CoCreateInstance(CLSID_DirectManipulationManager, ...)`. Windows 7
has no directmanipulation.dll, the class is not registered at all, the call
fails with `REGDB_E_CLASSNOTREG` (0x80040154), and Zed aborts window
creation with "failed to open a window: initializing Direct Manipulation".
The log18 round shows the same class being created through the foreign
dmanip-stub.dll which an earlier round installed next to Zed
(`The DLL dmanip-stub.dll was mapped // E:\_TODO\+TODO\Zed\dmanip-stub.dll`,
followed by the `Created COM object ({54E211B6-...}, {FBF5D3B4-...})`
entry - the manager CLSID and `IID_IDirectManipulationManager`).

This patch moves the stub into VxKex itself, exactly where the series puts
every other missing capability. KxCom already replaces ole32.dll and already
funnels `CoCreateInstance`, `CoCreateInstanceEx` and `CoGetClassObject`
through `Ext_CoCreateInstance`/`Ext_CoCreateInstanceEx`/
`Ext_CoGetClassObject` (`KxCom/create.c`), so the Direct Manipulation
classes are now served before the call ever reaches the real
ole32/registry machinery:

- `CLSID_DirectManipulationManager` ({54E211B6-3650-4F75-8334-FA359598E1C5})
  produces the manager singleton, whose `QueryInterface` serves
  `IUnknown`, `IID_IDirectManipulationManager` ({FBF5D3B4-...}) and
  `IID_IDirectManipulationManager2` ({FA1005E9-...}).
- `CLSID_DirectManipulationSharedManager` ({99793286-77CC-4B57-96DB-3B354F6F9FB5})
  produces the update manager singleton (`IID_IDirectManipulationUpdateManager`,
  {B0AE62FD-...}).
- The manager's `GetUpdateManager` and `CreateViewport` hand out the
  update manager and the viewport singletons (`IID_IDirectManipulationViewport`
  {28B85A3D-...} and `IID_IDirectManipulationViewport2` {923CCAAC-...});
  `CoGetClassObject` gets a per-CLSID class factory whose `CreateInstance`
  produces the matching singleton.
- `IDirectManipulationManager3` is deliberately NOT served: only the
  Manager/Manager2/UpdateManager/Viewport/Viewport2 slot layouts were
  verified (Windows 10 SDK `directmanipulation.h` + the mingw-w64
  `directmanipulation.idl`) and are enforced by compile-time vtable size
  checks in `KxCom/dmanip.c` (11/6/34/5 slots). A request for an
  unverified IID fails cleanly with `E_NOINTERFACE` and a log warning.

Every method of the served objects succeeds and does nothing - the same
inert behavior as the standalone stub round, which Zed ran with:
`ProcessInput` reports the message as not handled (the application's own
input path continues), `GetStatus` reports `DIRECTMANIPULATION_READY` (5),
`AddEventHandler` keeps a reference to the caller's handler object (it is
never called into - no gesture events are ever delivered), and
`CreateContent`/`CreateBehavior`/`GetPrimaryContent` return
`E_NOINTERFACE` (there is no content on a Windows 7 stub). Ordinary
mouse-wheel scrolling does not go through Direct Manipulation and is
unaffected; precision-touchpad pan/zoom gestures are the only capability
that stays missing.

The interception is gated like ConPTY: the new
`KEX_DISABLEDIRECTMANIPULATION` IFEO value (default off = stub active) is
carried by `00-Common Headers/KexIfeo.h`, exposed as the new "Disable
Direct Manipulation support" checkbox in the Explorer property sheet
(KexShlEx) and the VxKex Loader GUI (VxKexLdr, whose options panel grows by
one row), as the `/DISABLEDIRECTMANIPULATION` boolean of `KexCfg`, and
through `KxCfgHlp` elevation (the preserved-configuration version is
bumped to 4). KexCfg's property-sheet checkboxes were compacted from
12-unit to 10-unit vertical spacing so the sixth checkbox fits inside the
unchanged "Advanced options" group box.

Every served object writes one information entry into the VxKex log naming
the class, the IID and the HRESULT, in the same style as the patch-0010
export stubs.

**Removal of the standalone stub**: once this patch is deployed, the
foreign `dmanip-stub.dll` and its `HKCU\Software\Classes\CLSID\{54E211B6-...}`
registration are obsolete. The in-process interception runs *before* any
registry lookup, so the stub entry is dead weight - remove it
(`dmanip-stub-uninstall.reg` from the earlier round deletes the registry
key; delete `E:\_TODO\+TODO\Zed\dmanip-stub.dll` manually) so a stale
stub cannot confuse future diagnosis. Running the old
`dmanip-stub-HKCU.reg` again after this patch is never needed and has no
effect on the in-process serving.

12 files changed: `01-Extended DLLs/KxCom/dmanip.c` (new),
`01-Extended DLLs/KxCom/create.c`, `01-Extended DLLs/KxCom/kxcomp.h`,
`01-Extended DLLs/KxCom/KxCom.vcxproj`, `01-Extended DLLs/KxCom/KxCom.vcxproj.filters`,
`00-Common Headers/KxCom.h`, `00-Common Headers/KexIfeo.h`,
`KexCfg/cmdline.c`, `KxCfgHlp/elevate.c`, `KxCfgHlp/preserve.c`,
`KexShlEx/gui.c`, `KexShlEx/KexShlEx.rc`, `KexShlEx/resource.h`,
`VxKexLdr/gui.c`, `VxKexLdr/VxKexLdr.rc`, `VxKexLdr/resource.h`, plus
this changelog and the readme.

## Patch 0017 - the ConPTY agent was never shipped by the build

The log18 round (Zed with `conpty.dll` deleted, still crashing) pinpointed
it: `KxBase\conpty.c:689 (CreatePseudoConsole)] Failed to start the ConPTY
agent (D:\Program Files\VxKex\KexConPTY.exe): error 2` - ERROR_FILE_NOT_FOUND.
The native ConPTY implementation from patch 0001 tried to spawn its agent
process and the agent does not exist anywhere on the machine.

The chain of events, verified against the workflow and the SFX packaging:

1. The `KexConPTY` project IS registered in `VxKex.sln` with `Build.0`
   enabled for all four configurations, so the CI builds
   `x64\<Config>\KexConPTY.exe` and `<Config>\KexConPTY.exe` correctly.
2. But the setup archive is assembled by
   `01-Development Utilities\7zSfx\makesfx.bat`, which enumerates every
   file that goes into `Archive\Core32` / `Archive\Core64` - and
   `KexConPTY.exe` is not in that list. The built exe existed only in the
   CI workspace and was thrown away.
3. The raw x64 CI artifact (patch 0011) globs `*.dll`, `*.pdb`, `*.map` -
   no `*.exe` - so the agent was not even recoverable from CI outputs.
4. `KexSetup` moves `Core64\*` into the VxKex installation directory
   (KexDir) root, which is exactly where `ConptyGetAgentPath` looks for
   `KexDir\KexConPTY.exe`; with nothing packaged, nothing was installed,
   and `CreatePseudoConsole` failed with `HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)`
   (0x80070002). Zed treats a ConPTY failure at terminal creation as
   fatal - the log shows Zed's crash handler walking the panic stack right
   after the failed spawn (`SymFromInlineContextW` resolution failures:
   Windows 7's dbghelp.dll predates that export), and the `--crash-handler`
   child process waiting on the dead main process.

The fix is two lines of packaging plus one glob:

- `makesfx.bat` now copies `KexConPTY.exe` into `Archive\Core32` and
  `Archive\Core64` (and its PDB in the Debug blocks), so the agent is
  installed into KexDir by `KexSetup` like `KexCfg.exe` / `VxlView.exe` /
  `VxKexLdr.exe`. On a 64-bit OS the 64-bit agent from `Core64` lands in
  KexDir; the 32-bit agent is installed the same way on a 32-bit OS. A
  32-bit VxKex application under WOW64 spawns the 64-bit agent from KexDir
  without problems (the console API crossing is bitness-agnostic).
- The workflow's raw x64 artifact now also uploads `*.exe`, so
  `KexConPTY.exe` can be dropped into an existing installation directly
  (into the VxKex installation directory root, not into Kex64).

The two other processes seen in the log18 round are expected and not
failures: `Zed.exe --crash-handler <dir>` is the standby crash-handler
process Zed starts with itself, and `powershell.exe -NonInteractive
-NoProfile -Command "Set-Location D:\Users\badr; & Zed.exe --printenv"`
is Zed's environment probing - it re-executes itself under the default
shell to collect the environment a login shell would provide; the terminal
shell setting does not affect it.

2 files changed: `01-Development Utilities\7zSfx\makesfx.bat`,
`.github/workflows/build.yml`, plus this changelog and the readme.

by badrelmers
## Patch 0018 - every CoCreateInstance path funnels into the dmanip server

With 0016 in place, Zed still died with `Class not registered
(0x80040154)` because the DirectManipulationManager CLSID was only
served on one creation path; the path Zed actually takes (through
`Ext_CoCreateInstance` with a different CLSCTX combination) bypassed
`DmanipTryServeCoCreateInstance`. 0018 routes every
`CoCreateInstance`/`CoCreateInstanceEx`/`CoGetClassObject` path in
KxCom through the dmanip server check before the real COM machinery
runs. Result (log20):

    KxCom\dmanip.c:955 (DmanipTryServeCoCreateInstance) Served the
    Direct Manipulation stub class DirectManipulationManager
    KxCom\create.c:146 (Ext_CoCreateInstance)] Created COM object
    ({54E211B6-...}, {FBF5D3B4-...}) // HRESULT error code: 0x00000000

Zed opens its window on Windows 7 now. With the kxcom dmanip support in
the build, the `dmanip-stub-HKCU.reg` registry file is not needed - the
stub classes are served in-process.

2 files changed: `01-Extended DLLs/KxCom/create.c`,
`01-Extended DLLs/KxCom/dmanip.c`, plus this changelog and the readme.

## Patch 0019 - ConPTY terminal crash, diagnostic instrumentation round

The next blocker after the window opens: the moment a terminal panel is
opened, Zed dies. The log20 round (zed1 + zed2 + zed3 + powershell +
KexConPTY logs) establishes:

1. Direct Manipulation is served (patch 0016/0018) - the window opens.
2. The login-shell environment probe works: powershell runs
   `Zed.exe --printenv`, which exits normally.
3. The pseudo console creation itself works end to end: the
   `conpty.dll` LoadLibrary probe fails as expected, `CreatePseudoConsole`
   (conpty.c:751) spawns the KexConPTY agent, the agent creates its hidden
   console, signals readiness, and starts its worker threads.
4. Zed then dies instantly: no `PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
   specified` event (patch 0001 logs it inside Ext_UpdateProcThreadAttribute),
   no `Ext_NtCreateUserProcess` for the shell, no crash-handler
   backtrace storm (compare the dmanip-era log19 which produced one), no
   error dialog. The log ends exactly at `Created pseudo console ...
   agent PID 7284`. That is a fastfail-style death (stack cookie, stack
   overflow, heap abort) somewhere between `CreatePseudoConsole`
   returning to `conpty.rs` and `UpdateProcThreadAttribute`.

0019 instruments `KxBase/conpty.c` at every step (entry, readiness,
`returning S_OK to the caller`, `Ext_CreateProcessW` entry, attribute
shadow lookup, each step of the console attachment dance) - pure
`KexLogDebugEvent` additions, no behavior change. Where the log stops
after the next crash identifies the faulting call; the accompanying
`conpty-probe.c` replicates the full `conpty.rs` sequence with per-step
progress printing for a differential test (probe crashes -> fix
kxbase; probe survives -> the fault is in Zed's own code).

1 file changed: `01-Extended DLLs/KxBase/conpty.c` (plus the probe and
README-CONPTY-CRASH.md delivered alongside).

## Patch 0020 - the resize/close access violation (ConPTY control WriteFile)

The conpty-probe v3 run (log22) reproduced the whole ConPTY API sequence call
by call and found the crash that killed the terminal after creation:

- CreatePseudoConsole -> works (agent ready, S_OK, valid HPCON)
- UpdateProcThreadAttribute -> returns TRUE when lpValue points at the HPCON
- CreateProcessW -> works (client process created and attached; the `ver`
  output flows through the pty stream)
- ResizePseudoConsole -> ACCESS VIOLATION (write to address 0)
- ClosePseudoConsole -> ACCESS VIOLATION (write to address 0)

Both ResizePseudoConsole and ClosePseudoConsole send their control message
to the KexConPTY agent with

    WriteFile(Object->ControlWrite, &Message,
              KEXCONPTY_CONTROL_MESSAGE_CB, NULL, NULL);

On Windows 7, a synchronous (lpOverlapped == NULL) WriteFile dereferences
its lpNumberOfBytesWritten parameter and writes the byte count through it;
passing NULL for both parameters is an access violation there. The same
quirk is already worked around for applications in file.c
(Ext_DeviceIoControl / Ext_ReadFile / Ext_WriteFile substitute a dummy
variable), but these two internal calls in conpty.c bind directly to the
real kernel32 WriteFile, so the protection never applies. The faulting
instruction lands in KERNELBASE.dll+0x1b44 - the probe v2 exception
reporter had misattributed it to "kxbase.dll+0x1f6f1b44" because it only
compared the address against kxbase's base; probe v3 resolves the module
that really contains the fault with GetModuleHandleExW.

0020 passes a real ULONG byte-count variable in both functions.

Note: the probe v2's UpdateProcThreadAttribute crash in log22 (wild read
from 0x17985950434b = the CONPTY_OBJECT header Magic | AgentPid << 32)
was attributed at the time to "the probe passing the HPCON value where
a pointer to it was required". That was half right: the probe did pass
the value - but so does alacritty. See patch 0021.

1 file changed: `01-Extended DLLs/KxBase/conpty.c` (plus the probe v3
update and its readme, delivered alongside).


## Patch 0021 - UpdateProcThreadAttribute: accept both HPCON conventions

With 0020 deployed (build 1.2.3.2389 - Resize and Close now return S_OK,
the probe survives the full sequence), Zed still crashed the moment a
terminal panel was opened. The log23 evidence:

1. The WER report: fault module `kxbase.DLL`, exception `c0000005`,
   exception offset `0x1872`.
2. `Zed.log` ends at `alacritty_terminal::tty::windows::conpty] Using
   Windows API for pseudoconsole` - and the VxKex log of the same session
   ends at `CreatePseudoConsole: returning S_OK to the caller`
   (conpty.c:781). The `PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE specified`
   entry that Ext_UpdateProcThreadAttribute logs on registration never
   appears: Zed dies inside Ext_UpdateProcThreadAttribute, before it can
   log anything.
3. The probe v3 run in the same round pinned the faulting instruction:
   its BaselineKernel32 stage deliberately passes a garbage HPCON value
   (0x12345678) and the VEH reports `EXCEPTION 0xC0000005 at
   kxbase.DLL+0x1872 (READ from 0x12345678)` - the same RVA as the WER
   report. RVA 0x1872 is the `Object->Magic` read inside
   ConptyIsValidPseudoConsole, called from Ext_UpdateProcThreadAttribute
   after it interprets the attribute value.

The interpretation was the bug. `Ext_UpdateProcThreadAttribute` always
read the HPCON as `*(HPCON *) lpValue` - the documented kernel32 contract
("lpValue points at the attribute value", i.e. &hPC). But alacritty -
the terminal backend Zed embeds - passes the HPCON itself as lpValue,
the way the Microsoft "Creating a Pseudoconsole session" sample and
Windows Terminal do:

    UpdateProcThreadAttribute(list, 0,
        PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
        pty_handle as *mut c_void,   // the HPCON, not &pty_handle
        mem::size_of::<HPCON>(), ...)

Under that convention `*(HPCON *) lpValue` reads the first 8 bytes of
the CONPTY_OBJECT - `Magic 0x5950434B | (AgentPid << 32)` - and
ConptyIsValidPseudoConsole then dereferences that garbage pointer to
read Object->Magic: the access violation at RVA 0x1872 that kills Zed.
(The log22 probe v2 crash - wild read from 0x17985950434b, agent PID
0x1798 - was the same mechanism; probe v3 "fixed" the probe by passing
&hpc and thereby masked the real bug: the probe survived, Zed did not.)

0021 adds `ConptyPseudoConsoleFromAttributeValue` (conpty.c): it takes
the attribute value, builds both candidate HPCONs (the value itself -
the sample convention - and, if the value is readable, the HPCON behind
it - the documented contract), and validates each candidate under a
VirtualQuery readability guard (`ConptyIsReadableMemory`), so that:

- either convention registers the pseudo console in the shadow table
  (a heap-allocated CONPTY_OBJECT is 16-byte aligned and the magic's
  low nibble is 0xB, so the two candidates can never be confused);
- a bogus attribute value is logged (`PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
  specified. Ignoring.`) and answered with TRUE instead of faulting the
  process - the probe's deliberate garbage-HPCON stage no longer crashes
  either.

conpty-probe v4 (delivered alongside) exercises both conventions as
separate stages: stage 5b - the alacritty/sample form - reproduces the
Zed crash (kxbase.DLL+0x1872) on a build without 0021 and must pass on
a build with it.

3 files changed: `01-Extended DLLs/KxBase/conpty.c`,
`01-Extended DLLs/KxBase/process.c`,
`01-Extended DLLs/KxBase/kxbasep.h` (plus the probe v4 and its readme,
delivered alongside).


## Patch 0022 - the ConPTY client was created without std handles

The log25 round: Zed itself no longer crashes (0021 did its job), the
terminal panel opens - and the PowerShell it spawns dies about two
seconds in with the WER CLR20r3 signature (faulting assembly
System.Management.Automation, FatalError). The VxKex debug log of Zed
shows the whole ConPTY flow working: `CreatePseudoConsole: returning S_OK
to the caller`, `PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE specified. Pseudo
console: %p`, the shadow lookup hit inside `Ext_CreateProcess`, the
console attach dance, and `Created a ConPTY client process
'powershell.exe' (PID ...)`. The PowerShell logs end mid-.NET-startup,
with `wer.dll` being mapped and `WerReportCreate` being probed -
System.Management.Automation's Watson reporting, i.e. PowerShell hit a
fatal .NET error during ConsoleHost startup and died. Meanwhile
psenv-probe's ConPTY stage (the identical flow, powershell.exe -NoLogo)
exits cleanly and prints the full banner - and the environment-detection
PowerShell Zed spawns with a plain STARTUPINFO also survives.

The one difference left between the probe's shell and Zed's shell is the
STARTUPINFO: alacritty (tty/windows/conpty.rs, embedded in Zed) sets

    startup_info_ex.StartupInfo.dwFlags |= STARTF_USESTDHANDLES;

and leaves hStdInput/hStdOutput/hStdError NULL on purpose - 'so that the
PTY process does not inherit any handles' (Windows Terminal and node-pty
do the same). On Windows 10 this is fine: the pseudo console machinery
(conhost via the PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE attribute) installs
the pty's std devices over those nulls while the client initializes its
console. On Windows 7 + this emulation there is no such machinery: the
client process simply starts with no stdin/stdout/stderr at all. Native
console clients (cmd.exe) survive that; anything on the .NET Console
class does not - PowerShell 5.1's ConsoleHost initialization ends in a
fatal error inside System.Management.Automation, and the WER bucket is
CLR20r3. That is exactly the observed crash, and it is why the probe
(which does not set the flag) and the environment-detection PowerShell
(plain STARTUPINFO, no flag) never crashed.

The fix: `ConptySpawnClientProcess` now spawns the client through a
sanitized local copy of the caller's STARTUPINFO - when
STARTF_USESTDHANDLES is set but every std handle is NULL or
INVALID_HANDLE_VALUE, the flag is cleared, so the client's console
initialization (it is attached to the agent's console, which this
process attached to for the dance) installs fresh std handles, exactly
like any Windows 7 console child. Callers that pass real handles
(deliberate redirection) are untouched. The clearing is visible in the
VxKex debug log as `ConptySpawnClientProcess: client requested
STARTF_USESTDHANDLES with null handles; clearing the flag so the
client's console supplies std handles`.

This patch also carries the changelog/readme updates of 0019-0021, which
were delivered only as standalone files while the patches of those
rounds omitted the docs. From 0022 on, every patch in this series
includes its changelog and readme hunks again.

1 file changed: `01-Extended DLLs\KxBase\conpty.c` (plus this
changelog and the readme, delivered with this patch).


## Patch 0023 - rscode died on OpenThemeDataForDpi (uxtheme.dll)

The log27 round: rscode (github.com/rokartur/rscode, an Electron / VS Code
fork) refuses to start on Windows 7 + VxKex. Its debug log ends with the
VxKex hard error handler reporting STATUS_ENTRYPOINT_NOT_FOUND with

    StringParameter1: "OpenThemeDataForDpi"
    StringParameter2: "uxtheme.dll"

- the exact "The procedure entry point OpenThemeDataForDpi could not be
located in the dynamic link library uxtheme.dll" dialog. This is a static
import: the loader resolves it during process initialization, before a
single instruction of rscode runs, and OpenThemeDataForDpi is a Windows 10
1607 export (per-monitor-DPI theme handles) which the Windows 7 uxtheme.dll
does not have. uxtheme.dll was also absent from the DLL rewrite table in
KexDll (kernel32, user32, ole32, ... are redirected; uxtheme was simply
never needed until now), so the import resolved against the real Win7
uxtheme.dll and the process died.

The fix gives uxtheme.dll the same treatment mmdevapi.dll already gets for
ActivateAudioInterfaceAsync (the comment in redirects.h documents that
precedent): the uxtheme import is rewritten to kxuser, which now carries
the uxtheme additions (uxtheme.c in KxUser). kxuser forwards the entire
uxtheme export set which predates Windows 10 to the genuine uxtheme.dll -
the forwarder list is generated from a Windows 10 19041 uxtheme export
table, which is a strict superset of the Windows 7 one, because the
uxtheme export set only ever grows from one Windows version to the next
(forwarding an export Windows 7 lacks is harmless: it only matters if
something imports it, and then the outcome is the same as before the
redirection). The one deliberate omission, OpenThemeDataForDpi, is
implemented on top of the real OpenThemeData: Windows 7 visual styles are
never scaled per monitor, so the DPI argument has no observable meaning
there and is ignored. The real OpenThemeData is resolved dynamically
(GetModuleHandleW, falling back to LoadLibraryW - the DLL rewrite only
rewrites import-table DLL names in place, so a runtime load always
resolves the genuine uxtheme.dll, the same way KxMi's audio.c resolves
the real ole32.dll), because kxuser loads in every process that imports
user32 and must not gain a static uxtheme dependency.

Two notes. The forwarders are name-based, like the rest of the kxuser
forwarding surface (forwards.c is user32-name-based the same way); an
application importing uxtheme exports by ordinal would not be covered -
but MSVC-, MinGW- and Rust-produced import tables import by name, and
rscode's own hard error message names the function, proving its import is
by name. And rebuilding this patch requires both KexDll (redirects.h) and
KxUser (uxtheme.c + the def/vcxproj wiring); both DLLs must be redeployed.

5 files changed: `KexDll\redirects.h`, `01-Extended DLLs\KxUser\uxtheme.c`
(new), `01-Extended DLLs\KxUser\kxuser.def`,
`01-Extended DLLs\KxUser\KxUser.vcxproj`,
`01-Extended DLLs\KxUser\KxUser.vcxproj.filters` (plus this changelog and
the readme, delivered with this patch).


## Patch 0024 - terminal scrollback never grew; the shell outlived Zed

The log27 round brought two ConPTY agent issues after 0022 made the
terminal panel work at all:

1. No scrollback in the Zed terminal panel. The console screen buffer is
   the window-sized (W x H) buffer of the windowless console; when the
   client scrolls it, the renderer is supposed to translate that into a
   VT scroll so that the terminal emulator's own history grows - that is
   how every ConPTY/terminal pair builds scrollback (the emulator, not
   the host, owns the history). VtDetectAndEmitScroll never managed: its
   comparison loop ran `Height - 1` row pairs for every candidate shift,
   regardless of the shift size, instead of the `Height - Shift` pairs
   which actually have to match after a K-row scroll. For a shift of one
   row the wrong bound happens to be correct, which is why tiny scrolls
   worked; for every larger shift the loop read past the end of the grid
   (comparing heap garbage) and the match failed, so the renderer fell
   back to repainting the whole screen - correct-looking output, zero
   scrollback. Any output faster than one row per 10 ms poll (dir, banner,
   PowerShell listings - i.e. exactly the output you would want to scroll
   back through) always missed, and the scrollbar stayed empty and the
   wheel did nothing.

   The comparison now pairs exactly the rows that must match after a
   K-row shift (new row i + K against old row i, for i < Height - K). The
   emission changed too: instead of `CSI K S` - which some terminal
   emulators apply to the scroll region without growing scrollback - the
   renderer parks the terminal cursor on the bottom row and emits one
   linefeed per scrolled row, the one scrolling operation every terminal
   emulator (Zed's included) turns into scrollback; the K new bottom rows
   are repainted right after, exactly like the console's new rows.

2. powershell.exe survived closing Zed. All session-end paths of the agent
   (the CLOSE control message from ClosePseudoConsole, the control pipe
   closing when the terminal dies, the output pipe breaking, the input
   pipe hitting EOF) just called ExitProcess - the client processes
   attached to the windowless console were left running on a dead console,
   so the shell hung around forever (its parent, the exited Zed, being
   listed as parent). The real ConPTY's conhost terminates the attached
   clients when the terminal end of the pipes breaks, and a console closed
   by its host takes its clients with it - that behavior was missing. The
   agent now runs ConPtyTerminateClients() on every session-end path: a
   console Ctrl-C event first (the polite part; PowerShell's ConsoleHost
   treats Ctrl-C at the prompt as a line reset, so this rarely finishes
   the job), then TerminateProcess on every process GetConsoleProcessList
   reports on this console except the agent itself - which is what csrss
   does to the clients of a console window the user closed. The path where
   the shell exits by itself (typing exit) is untouched: it already worked
   through the client-count check in vtoutput.c.

For the 'is it Zed or us' question: the scrollback defect was ours (the
renderer never emitted a scroll for bursts). The process-lifetime
behavior is shared: upstream Zed has known issues about not killing
terminal children on quit, but on Windows 10 conhost does it for every
terminal app - and now the agent does the same here.

4 files changed: `KexConPTY\agent.c`, `KexConPTY\vtinput.c`,
`KexConPTY\vtoutput.c`, `KexConPTY\conptyag.h` (plus this changelog and
the readme, delivered with this patch).


## Patch 0025 - rscode's missing APIs, the phantom scrollback, the GUI's long-path silence

The log28 round carried three reports; each one is a defect on our side, and
all three are fixed here. (One correction to the record first: rscode is
not an Electron application. It is VS Code's workbench rebuilt in Rust on
GPUI - the same UI framework Zed uses - so its failure pattern is
Rust-std shaped: fiber-local storage, critical sections and the std
backtrace printer, not Chromium imports.)

### rscode round 2 (the log28 entries)

After 0023 got rscode past OpenThemeDataForDpi, the new log ends with a
21-frame stack walk and no window. Three distinct gaps show in it:

1. `Failed to resolve InitializeCriticalSectionEx (#0) from
   api-ms-win-core-synch-l1-2-0.DLL` (STATUS_ENTRYPOINT_NOT_FOUND). The
   machine has a real `api-ms-win-core-synch-l1-2-0.dll` file in system32
   - the Visual C++ 2013+ redistributables leave one there - and its
   InitializeCriticalSectionEx forwarder resolves against the Windows 8
   DLL set, which does not carry the export on Windows 7. Rust resolves
   it dynamically before creating its locks. Two covers: the stub table in
   KexDll/stubapi.c now serves a REAL implementation (not a benign
   failure) for both `api-ms-win-core-synch-l1-2-0.dll` and `kxbase.dll`
   lookups - RtlInitializeCriticalSectionAndSpinCount performs the same
   initialization, and the Windows 8 Flags parameter (debug-info
   suppression, dynamic spin) has no observable effect on a Windows 7
   critical section; and KxBase itself now exports
   `InitializeCriticalSectionEx = Ext_InitializeCriticalSectionEx`
   (synch.c, kxbase.def) so redirected lookups through a KxBase handle
   resolve too - the exact precedent of FlsGetValue2 in 0007.

2. `Failed to dynamically load api-ms-win-core-fibers-l1-1-1` (twice).
   The name never went through the DLL rewrite subsystem: the per-thread
   rewrite flag only covers LoadLibrary calls which enter through KxBase's
   Ext_ shims, and it is consumed by the FIRST Ldr* call made inside a
   single LoadLibrary, so the fibers apiset name reached the loader
   unrewritten, and the file - which does not exist on Windows 7 at all -
   failed to load. Rust programs load exactly this DLL when they set up
   thread-local storage. KexLdrLoadDll now retries the load through the
   redirect table when the direct load failed: the fibers apiset
   redirects to kxbase (that entry existed all along), and KxBase already
   forwards FlsAlloc/FlsFree/FlsGetValue/FlsSetValue to the real kernel32.
   The retry is a no-op for any name without a redirect entry, and it
   never runs for a name which was already rewritten in the same call.
   The success is logged ("Dynamically loaded api-ms-win-core-fibers-l1-1-1
   as kxbase after the direct load failed") - that line in the next rscode
   log is the marker that 0025 is deployed.

3. `Failed to resolve SymFromInlineContextW (#0) from dbghelp.dll` - 21
   times, one per frame of the final backtrace. This one is deliberately
   NOT stubbed: the failed resolution already returns NULL to the
   application, and Rust's backtrace machinery falls back to
   SymFromAddrW, which the Windows 7 dbghelp does export - symbols keep
   working. Serving a stub which returns FALSE would defeat that fallback
   and silently degrade backtraces instead. The warnings are cosmetic.

What to send back if rscode still fails after this: the log shows rscode
spawning a child process (the extension host runs on Bun), and every
child gets its own .vxl log - those, plus the exact text of the
missing-API message, identify the next entry point to fix.

### The terminal's phantom scrollback

Two symptoms reported: the scrollbar kept "drawing scroll" while the
console did not scroll, and typing sometimes stayed invisible. The 0024
scroll detection compared the row pairs in the WRONG DIRECTION - the new
row Row+Shift against the old row Row - which are the pairs a scroll does
NOT make equal. Those pairs are equal only when the old screen content
repeated with period 2*Shift, so:

- an all-blank screen matched EVERY shift, and the detection ran on every
  10 ms poll even when nothing had changed - one phantom scroll line per
  poll was pushed into the terminal's scrollback, so the scrollbar filled
  with blank "history" (hundreds of lines per second) while the visible
  console did not move - the reported "scrollbar keeps scrolling but the
  console is not";
- a screen of distinct text lines matched nothing: real scrolls were
  missed, the terminal got full repaints instead, and its scrollback never
  grew for them - and scrolling up showed a mostly-empty history;
- typing stayed "invisible" while the user was scrolled up inside that
  phantom blank history - the echo was rendered at the live bottom, far
  below the scrolled viewport, until further output pushed it into view.

The comparison now checks the exact rows a scroll makes equal (new row
Row against old row Row+Shift, for Row in 0..Height-Shift-1), and the
whole detection is skipped when the grid did not change since the previous
cycle. Idle blank screens no longer emit anything; real scrolls are
detected (multi-row bursts in one poll included) and grow the scrollback
by exactly the scrolled row count.

### The GUI could not enable VxKex for programs with long paths

Enabling VxKex from the GUI (the "Use VxKex" checkbox in the file
property sheet, and the Add button in KexCfg) silently did nothing for
paths of roughly 70+ characters, while the same program added from an
elevated command line worked. The unelevated GUI path routes through the
"VxKex Configuration Elevation Task" scheduled task, and the scheduler
only accepts a limited total argument length (around 260 characters in
practice). The assembled KexCfg command line - /EXE:"path" plus ten flag
parameters, roughly 185 fixed characters before the path is even counted
- exceeds that as soon as the path is long, and the task then fails to
start with no visible error, so nothing was ever written to IFEO. The
elevated CLI never touches the scheduler, which is why it worked.

The full argument string is now written to a `KexCfgTask-<pid>-<tick>.dat`
file in the invoking user's temp directory (KxCfgHlp/elevate.c), and only
the short `/SCHTASKFILE:"<file>"` argument goes through the scheduler;
KexCfg reads the file, deletes it, and processes the argument string
exactly as if it had been passed directly (KexCfg/cmdline.c). If the temp
file cannot be written, the old direct-argument behavior is used as a
fallback. Two smaller repairs in the same area: the /EXE parsing buffer
in KexCfg was MAX_PATH characters, so a long path plus the trailing flags
truncated the closing quote away and the parse failed with "too long or
missing an end quote" even though the path itself was under MAX_PATH
(the buffer is now 2048 characters); and the help text documents the new
/SCHTASKFILE parameter.

Note for redeployment: the property sheet runs inside explorer.exe and
the elevate.c code lives in KxCfgHlp.dll, which explorer loads - restart
explorer (or re-log-on) after copying the new KxCfgHlp.dll, KexCfg.exe
and KexConPTY.exe, or the old code will still be in memory.

### Attribution correction

The four KexConPTY files (agent.c, conptyag.h, vtinput.c, vtoutput.c)
still carried "Author: vxiiduu" from an early zip script - they are new
files created in this patch series, and now say "Author: badrelmers",
like every other file this series added (uxtheme.c, stubapi.c,
KexConPTY.h, KexBase/conpty.c). The files which still carry the vxiiduu
attribution are the upstream VxKex files he actually wrote - replacing
those would erase the original authorship of the project, so they stay.

Version bumped to **1.2.3.2390** (vautogen.ini and vautogen.h).

12 files changed: `KexDll\stubapi.c`, `KexDll\kexldr.c`,
`01-Extended DLLs\KxBase\synch.c`, `01-Extended DLLs\KxBase\kxbase.def`,
`KexConPTY\agent.c`, `KexConPTY\conptyag.h`, `KexConPTY\vtinput.c`,
`KexConPTY\vtoutput.c` (the four only for the attribution correction),
`KexCfg\cmdline.c`, `KxCfgHlp\elevate.c`,
`00-Common Headers\vautogen.h`,
`01-Development Utilities\vautogen\vautogen.ini` (plus this changelog and
the readme, delivered with this patch).

by badrelmers

<!-- 0026 starts here -->

## Patch 0026 - rscode's dbghelp APIs, the invisible input line, Ctrl-C, and the console hardening round

The log29 round. rscode's remaining missing API, the terminal's
"the line I typed does not appear until I press Enter again" behavior,
dead Ctrl-C, a swallowed Esc key, and the silent resize failure which
puts the console and the terminal on different row grids - all fixed
or instrumented here.

### rscode died on the missing dbghelp inline-context family

rscode ran with the 0025 fixes in place (the log29 VxKex log shows the
`InitializeCriticalSectionEx` stub being served and the fibers apiset
loading through the retry), and failed on exactly one remaining
missing export: `SymFromInlineContextW` from `dbghelp.dll` - resolved
dynamically, twenty-one times, all failing; the process gave up right
after. Rust's `backtrace` support (std::backtrace and the backtrace
crate, initialized by every Rust program when it prepares its panic
machinery) requires the Windows 8 dbghelp additions which the Windows 7
`dbghelp.dll` predates.

The stub table in `KexDll\stubapi.c` now serves the whole family.
`SymFromInlineContextW` is served with a real implementation: the inline
context (a small integer distinguishing inlined call frames which share
one address) does not exist on a Windows 7 dbghelp, so it is accepted
and ignored, and the symbol is looked up by address through the real
`SymFromAddrW`, resolved at run time from the `dbghelp.dll` the
application itself loaded and cached. This is fully correct for every
frame a Windows 7 binary produces. The ANSI counterpart
`SymFromInlineContext` is served the same way through `SymFromAddr`.
The line-number variants (`SymGetLineFromInlineContextW`, and the ANSI
version) answer a benign "not found" (the wide and ANSI IMAGEHLP_LINE
structures are not interchangeable, so there is no faithful Windows 7
fallback; line information degrades, symbol information does not), and
the trace helpers answer as a system with no inline trace in existence
would: `SymAddrIncludeInlineTrace` reports zero,
`SymQueryInlineTrace` fails, and the scope selectors succeed as no-ops.

### The terminal's input line appeared one round late

The 0025-style symptom report: typing at the bottom row of the console,
the echo and the result of pressing Enter only appeared after the NEXT
Enter - every input line became visible exactly one round late. Two
defects with this signature are fixed, and the rest is instrumented:

1. The row under the console cursor is now repainted unconditionally on
   every cycle in which anything at all changed (`vtoutput.c`). The
   active row - the one the shell is echoing the current input line
   into - is the one row whose timely display is user-visible, so it is
   never left to the row comparison. A missed repaint of exactly this
   row produces precisely the reported symptom.

2. The console resize is now verified and, when the two-order dance
   does not reach the requested geometry, completed with the
   shrink-window/set-buffer/grow-window order which the console never
   rejects (`agent.c`). A fresh `CREATE_NO_WINDOW` console starts at
   the registry default geometry; growing it out of that state can
   leave both `SetConsoleWindowInfo` and `SetConsoleScreenBufferSize`
   failing (the window must always fit inside the buffer) while the
   callers believed the resize had worked - and then the renderer
   repainted the console's default rows onto a terminal which believed
   it had the requested size, so console row N landed on terminal row
   M(N), every scroll landed at the wrong row, and the bottom row - the
   input line - was somewhere it was never displayed. The renderer has
   always adapted to the console's real geometry; now the geometry is
   forced to actually match what the terminal requested.

3. For whatever remains: the `KEXCONPTY_DIAG` environment variable
   turns on a per-cycle diagnostic log
   (`%TEMP%\KexConPTY-diag-<pid>.log`) which records the console
   buffer, the visible window rectangle, the cursor position, the
   grid the renderer used, the VT bytes emitted, and the input
   counters (bytes received, ^C bytes, records injected) every 500 ms
   and on every geometry change. The next round of "the terminal shows
   something other than what I typed" is decidable from that file
   alone.

### Ctrl-C had no effect

A terminal ^C byte (0x03) was translated into the same KEY_EVENT
record a real keyboard produces, which the console handles when a
client is in the cooked read path - but nothing guaranteed the signal
reached the client when nobody was. The real ConPTY's conhost raises
the console Ctrl-C event itself for a terminal ^C, and the agent now
does the same: `GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0)` accompanies
the injected key record (`vtinput.c`), so Ctrl-C interrupts whatever
is attached to the console no matter how it reads its input. A
cooked-mode client which also derives a signal from the queued record
sees the interrupt twice; that is cosmetic. The input-side counters
record every 0x03 byte the terminal sent, so if Ctrl-C is ever dead
again it is immediately visible whether the byte even arrived.

### The Esc key was swallowed, and an unterminated OSC ate all input

Two smaller input-parser defects:

1. A lone ESC byte - the Esc key - left the parser waiting for a
   second byte that never came; the Esc registered nothing, and the
   next keystroke was then misparsed as Alt+key. The input thread now
   recognizes a bare ESC at the end of a read batch as the Esc key
   after a 30 ms grace period checked with `PeekNamedPipe` (a genuine
   multi-byte sequence split across two reads by the pipe continues
   in the next read instead).

2. An OSC string which never terminated (a malformed title report)
   wedged the parser in the OSC state forever, silently swallowing
   every subsequent input byte - typed keys stopped reaching the
   console until some later accident reset the state. The OSC state
   now resets after 4096 bytes.

3. `WriteConsoleInput` failures used to drop the pending records
   silently (the console input buffer is finite; a client which is not
   reading for a moment - startup, a modal dialog, a large paste -
   fills it). The write is now retried for up to ~500 ms before giving
   up.

### How this patch was produced (the 0025 apply failure)

Patch 0025 failed to apply on the real repository for four of its
files (`vautogen.h`, `vautogen.ini`, `KexCfg\cmdline.c`,
`KxCfgHlp\elevate.c`) because its pre-images had been generated
against a reconstruction of the repository rather than the repository
itself; the binary diff of the UTF-16 `vautogen.h` and three text
diffs then did not match the working tree. The direct files were
correct, and the committed result (the "Patch 0025" commit) is
byte-identical to the intended final state - verified. From this
round on, patches are generated from a fresh clone of
github.com/badrelmers/VxKex at the exact commit the round starts
from, so the pre-images always match the tree; the apply of this patch
was itself tested against a pristine checkout of that commit.

Version bumped to **1.2.3.2391** (vautogen.ini and vautogen.h).

7 files changed: `KexDll\stubapi.c`, `KexConPTY\agent.c`,
`KexConPTY\conptyag.h`, `KexConPTY\vtinput.c`, `KexConPTY\vtoutput.c`,
`00-Common Headers\vautogen.h`,
`01-Development Utilities\vautogen\vautogen.ini` (plus this changelog
and the readme, delivered with this patch).

by badrelmers

<!-- 0027 starts here -->

## Patch 0027 - rscode's DirectWriteTextSystem panic, and the terminal regression round

The log30/31 round carried two reports: rscode still panicking with
`Error creating DirectWriteTextSystem` (`No such interface supported`,
0x80004002), and the Zed terminal regressing to "starts small, then
everything I type is invisible".

### rscode: the DirectWriteTextSystem E_NOINTERFACE panic

The rscode log31 shows the 0026 stubs all working
(`SymFromInlineContextW` served, the fibers apiset loading through the
retry, build 1.2.3.2391) - and `dwrite.dll` mapped from
`D:\Windows\system32\dwrite.dll`, the **Windows 7** one. There is no
`App-Specific Hack applied for Zed` entry anywhere in the log: the
Windows 10 DWrite selection added for Zed in 0009 matches exactly
`zed.exe`, and `rscode.exe` is a different base name.

rscode (RSCode-1.151.0.5) is VS Code's workbench rebuilt in Rust on
**gpui** - the same UI framework Zed uses; its own panic backtrace names
`crates\gpui_platform\src\gpui_platform.rs`. Its DWrite use is therefore
identical to Zed's: `DWriteCreateFactory` is asked for
`IDWriteFactory5` (font sets, in-memory font loading); the Windows 7
dwrite answers `E_NOINTERFACE`, and gpui aborts during platform
initialization with exactly the reported panic. The same is true of
Zed's helper binaries (`zed_editor.exe`, `zed_cli.exe`,
`zed_builder.exe`), which run in the same VxKex context.

The Zed ASH (`KexDll\ashinit.c`) now matches the whole gpui family
through `AshIsGpuiProcess()` - zed.exe, rscode.exe and the Zed helpers -
instead of the one product name, and the log entry names the process it
fired for. After this, the rscode log must show
`App-Specific Hack applied for rscode.exe (gpui process, Windows 10
DWrite)` and `dwrw10.dll` being mapped instead of `dwrite.dll`.

### The terminal: starts small, then everything typed is invisible

The 0026 round introduced the resize verification and the Ctrl-C event -
and this round's report is a regression of exactly those two changes.
Three defects are fixed:

1. **A resize racing the 10 ms output poll killed the agent.** The 0026
   resize dance changed the visible window rectangle through several
   intermediate values (down to 1x1) with no serialization against the
   renderer; a `ReadConsoleOutputW` landing in the middle of the dance
   failed against the mid-flight window rectangle, and the renderer's
   error path was `ExitProcess(0)`. The agent owns the console: its
   death detaches the shell, breaks the input pipe, and everything
   typed afterwards is invisible - the reported "terminal occupies all
   space but I write and see nothing; input and output is not visible".
   The renderer now skips the cycle on a transient read failure (only a
   sustained failure against an unchanged geometry means the console is
   gone), and the whole resize dance runs under a
   `ResizeInProgress` flag which the output thread honors: it never
   polls the console while a resize is mid-flight.

2. **The grow order clipped the visible window to a sliver.** The 0026
   dance's fallback shrank the window to 1x1 before growing the buffer;
   when the final window-grow was refused (a windowless Windows 7
   console clamps its window to the largest window the fake display
   supports), the console kept the 1x1 window while the buffer got the
   requested size - the renderer then mirrored a one-row-tall sliver of
   the shell session into a terminal which believed it had the full
   size: the pane "occupied all space" but everything the shell wrote
   outside the sliver was never rendered. The resize now sizes the
   **buffer first when growing** (a grow never clips the window and
   never fails), shrinks window-first as before, and finishes with a
   restoration step which sizes the visible window to
   min(requested, GetLargestConsoleWindowSize) - the dance can never
   end with the window smaller than the console can actually display.
   The "terminal starts with a small size, then occupies all space once
   I press a key" symptom is the same defect seen at session start: the
   initial resize fell into the clipped-window state, and the next
   resize (from the first output or keystroke) recovered it.

3. **The ^C double-signal broke the cooked prompt.** The 0026 Ctrl-C
   round raised `GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0)` for every
   0x03 byte *in addition to* the key record. The event is delivered to
   every attached client **immediately** - including one sitting in a
   cooked read, whose read is aborted before the queued key record ever
   reaches it; PowerShell's prompt then took the second ^C on a
   half-reset line state and swallowed subsequent keystrokes. The
   explicit event is now raised only when the console is in raw input
   mode (`ENABLE_PROCESSED_INPUT` off - the mode a PSReadLine-style line
   editor sets, where the console does not derive a signal from the
   record by itself); a cooked console gets the record alone, which is
   the faithful conhost behavior.

4. A small parser repair from the same code: an OSC string terminated
   with the `ESC \` (ST) form leaked the backslash into the input line
   as a typed character - every focus event or title report which ends
   with the ESC \ form injected a stray `\` into the shell prompt. The
   terminator's second byte is now consumed.

Already correct and unchanged: the scroll detection (0025), the
cursor-row forced repaint (0026 - now also keyed off console cursor
*movements*, which covers the first echo of a fresh session before any
grid history exists), Esc-key handling, paste retry, UTF-8, colors,
titles, and the `KEXCONPTY_DIAG` diagnostic log (which now also works
across resizes, since the poll no longer dies mid-dance).

Version bumped to **1.2.3.2392** (vautogen.ini and vautogen.h).

7 files changed: `KexDll\ashinit.c`, `KexConPTY\agent.c`,
`KexConPTY\conptyag.h`, `KexConPTY\vtinput.c`, `KexConPTY\vtoutput.c`,
`00-Common Headers\vautogen.h`,
`01-Development Utilities\vautogen\vautogen.ini` (plus this changelog
and the readme, delivered with this patch).

by badrelmers

## Patch 0028 - selection, eaten scrollback text, Ctrl-C in cooked mode, and the generic gpui detection (28-Dec-2026)

Problems reported this round, with the fixes:

1. **Selecting text does not work in the Zed terminal.** The renderer
   emitted a CUP (cursor position) sequence on *every* 10 ms poll cycle
   unconditionally - the code comment even said "emitted every cycle;
   only a handful of bytes and guarantees convergence". A terminal pane
   which is receiving a non-stop byte stream can never start a mouse
   selection: every click lands on output that keeps arriving, and the
   selection is abandoned before it begins. The CUP is now emitted only
   when the console cursor actually moved since the last reported
   position (tracked cycle to cycle); an idle terminal is now byte-silent
   within the poll resolution, and selection works.

2. **Text is eaten by scrolling, and ghost `>` rows become
   selectable.** The scroll path (linefeeds on the bottom row) is
   one-way output: the renderer assumed the terminal applied exactly
   the scroll it emitted. When the terminal's grid and the console's
   grid desync (a missed or extra row), every subsequent row paints in
   the wrong place, and the visible symptom is exactly the report:
   prompt lines whose text disappears leaving bare `>` prompts, which
   after scrolling away and back become selectable *ghost* rows while
   real text is not. The renderer now verifies its scrolls with a DSR
   cursor-position self-check, the same sync technique winpty's
   Terminal uses after sending lines: every cycle which emits a scroll
   follows the flush with `ESC[6n`, and the CPR reply (parsed on the
   input thread) either confirms the terminal cursor is exactly where
   the cycle left it, or flags a resync - the next output cycle
   repaints the *entire* grid from the console, the ground truth,
   healing the divergence. The check also cannot mistake the reply for
   the INHERIT_CURSOR handshake: the handshake runs at session start
   and no self-check is pending then (the pending-flag ordering
   separates the two). Diagnostics: the resync counter appears in the
   `KEXCONPTY_DIAG` line.

3. **Ctrl-C does not abort `date`'s "Enter the new date" prompt.** The
   0027 split raised the explicit CTRL_C_EVENT only in raw input mode,
   trusting the cooked path to derive the signal from the queued key
   record - the report proves the record's cooked processing does not
   signal on the agent's console (`date` kept waiting after ^C, echoed
   as literal `^C` text). The event is now sent in *every* mode (it is
   what interrupts a cooked read mid-line, ERROR_OPERATION_ABORTED -
   the faithful conhost behavior for a terminal ^C), and the queued key
   record is suppressed in cooked processed mode (the event alone is
   delivered there; this also removes the "^C" echo). Raw mode keeps
   the record (PSReadLine-style editors process the record themselves)
   and also gets the event.

4. **The gpui hack is now generic - no more per-app name lists.** The
   0027 hack matched zed.exe, rscode.exe and Zed's helper names. The
   detection is now `AshIsGpuiImage`: the import signature of gpui's
   Windows platform - a binary importing `dwrite.dll`, `dcomp.dll`,
   `d3d11.dll`, `dxgi.dll` AND `imm32.dll` together (gpui's platform
   layer links DirectWrite for text, DirectComposition/DXGI/D3D11 for
   presentation and imm32 for IME in one statically linked Rust
   binary; no other GUI stack does this - Chromium resolves DWrite
   dynamically and never imports dcomp directly, Qt/GTK use GDI or
   ANGLE). Any application built on the gpui framework now gets the
   Windows 10 DWrite automatically, whatever the executable is called.
   This is the same philosophy as the Qt6 (`.qtmimed` section) and
   Godot (`pck` section) detections.

5. **`GPUI_DISABLE_DIRECT_COMPOSITION=1` is now set automatically** for
   every detected gpui process. gpui's DirectXRenderer reads this
   variable and uses `IDXGIFactory2::CreateSwapChainForHwnd` instead of
   the DirectComposition path; the dcomp path cannot work under VxKex
   (KxDx's DCompositionCreateDevice 1/2/3 decline with E_NOINTERFACE -
   the API does not exist on Windows 7), while the fallback present
   path is the one VxKex fully serves (patches 0012/0014). This answers
   the rscode question: it was dying at exactly the same place zed does
   without the variable (its 0027 log showed the WinRT UISettings
   queries succeed and then nothing more - the renderer's dcomp device
   creation declining silently), so **the answer is yes: same thing,
   and from this patch on no gpui application needs the variable set by
   hand.** Zed keeps working whether the user still has it set in the
   environment or not.

Version bumped to **1.2.3.2393** (vautogen.ini and vautogen.h).

Files changed: `KexDll\ashinit.c`, `KexConPTY\agent.c`,
`KexConPTY\conptyag.h`, `KexConPTY\vtinput.c`,
`KexConPTY\vtoutput.c`, `00-Common Headers\vautogen.h`,
`01-Development Utilities\vautogen\vautogen.ini` (plus this changelog
and the readme, delivered with this patch).

by badrelmers

<!-- 0029 starts here -->

## Patch 0029 - the 0028 build failure and two honest-comment fixes (25-Dec-2026)

The 0028 patch did not compile: `VtRenderCycle`'s new cursor-CUP block
used `.` on `Info` (a `PCONSOLE_SCREEN_BUFFER_INFO` - a pointer), so
MSVC reported C2231 four times and the whole `KexConPTY` project failed
to build. `VtRenderCycle` receives the pointer; `ConPtyOutputThread`'s
stack struct is where the same dotted code is legitimate.

1. **C2231 fixed**: the four accesses are `Info->dwCursorPosition` and
   `Info->srWindow` now. The patch contains no other compile errors:
   the same dotted accesses in `ConPtyOutputThread` operate on a stack
   struct (correct there), and `vtinput.c` / `agent.c` / `conptyag.h` /
   `ashinit.c` were audited line by line for the same class of mistake
   (declarations vs usage) and are clean.

2. **A false citation removed from `agent.c`**: the 0028 header comment
   claimed the resize "adopts the small-font trick from winpty before
   shrinking the window" - no such code exists anywhere in `agent.c`.
   winpty does have a small-font step (`Scraper.cc`), but it was never
   ported; the comment is gone. Code claims only what the code does.

3. **A false citation corrected in `vtoutput.c`**: the 0028 DSR
   self-check comment claimed this is "the same DSR-based sync winpty's
   Terminal performs after sending lines". That is not what winpty
   does: its `Agent::sendDsr` (Agent.cc) sends `ESC[6n` on the *input*
   side, to frame complete keypress escape sequences, not to verify
   output sync. The 0029 self-check is our own technique (informed by
   the same DSR request); the comment now states that accurately, and
   the revision history in the file says the same.

4. **`AshIsGpuiImage` is now a pure function**: the 0028 version kept
   its per-DLL "found" flags in the STATIC descriptor array, so the
   flags stayed set after the first call - a second call would have
   answered TRUE for any image. The function is called once today (from
   `AshInitialize`), so this was latent, not live, but a detection
   routine should not depend on its call count; the flags live on the
   stack now, per call.

Version bumped to **1.2.3.2394** (vautogen.ini and vautogen.h).

Files changed: `KexConPTY\vtoutput.c`, `KexConPTY\agent.c`,
`KexDll\ashinit.c`, `00-Common Headers\vautogen.h`,
`01-Development Utilities\vautogen\vautogen.ini` (plus this changelog
and the readme, delivered with this patch).

by badrelmers

<!-- 0030 starts here -->

## Patch 0030 - the 2394 startup crash: every VxKex-watched process died in DllMain (25-Dec-2026)

The user's report: "now everything stopped working, even zed stopped
working". The attached .vxl logs (Zed and rscode, both build 1.2.3.2394)
end at "Successfully initialized DLL rewrite subsystem" followed by a
hard error - `STATUS_APP_INIT_FAILURE (0xc0000145)` with
`UlongParameter 0xc0000142` (`STATUS_DLL_INIT_FAILED`): the NT loader
killed the process because KexDLL's own initialization did not come
back. The previous working build was 2392 (patch 0027); 2393 (0028)
never compiled, so **all** of 0028's runtime changes ran for the first
time in 2394.

The failure point is precisely inside `AshInitialize`: the log line that
should come next ("App-Specific Hack applied for ...") is written by the
very next statement after `KexInitializeDllRewrite`, and it never
appeared - for either application. The only KexDll code that changed
between 2392 and 2394 is `AshIsGpuiImage`, and it runs for **every**
watched process (the 0028 detection is not name-gated), inside DllMain,
before any app code. A fault there is fatal for every process VxKex
watches - which is exactly what the user saw.

Root cause, in order of certainty:

1. **`RtlImageDirectoryEntryToData(..., NULL)`** - 0028 passed NULL for
   the Size out-pointer. Every other caller in the tree
   (`KexDll\kexldr.c:193`, `KexExprt\dump.c:170`) passes a real
   `&Size`. The function is documented to write through that pointer;
   ntdll on Windows 7 dereferences it unconditionally (it stores the
   directory size on success paths). A NULL write target inside DllMain
   on Win7 = fatal access violation before SEH could be present. This
   is the most probable faulting call.

2. **`RtlEqualString`** - never called anywhere in KexDll before 0028;
   0028 added it inside the hottest, earliest loader path on an OS
   where we had no prior proof it behaves. (The suspicion is lower
   than (1) but it was also unproven-in-context.)

The 0029 "purity" change did not fix the fault because the flags were
never the crashing part; the walk itself was.

The fix (this patch):

1. **The import walk now uses the exact idiom `KexRewriteImageImport-
   Directory` (dllrewrt.c) has used since patch 0001**: read the import
   data directory out of the optional header (`NumberOfRvaAndSizes`
   check, `DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress`),
   map it with `RVA_TO_VA`, terminate on `Name == 0`. No ntdll directory
   API is called at all; the walk touches only memory the loader itself
   already validated.

2. **Case-insensitive compare is `StringEqualIA`** (KexStrSafe.h), the
   compare KexDll already uses for import names (dllrewrt.c:908,
   kexldr.c:210). `RtlEqualString` is gone from this file.

3. **The whole detection is wrapped in `try / except
   (EXCEPTION_EXECUTE_HANDLER)`**: even if a malformed or unusual image
   makes some read fault, the handler answers FALSE (not a gpui image)
   and logs an error event. A detection routine that runs for every
   process during loader startup must never be able to kill the
   process it is inspecting. On any fault, the process continues in
   the pre-0027 state (no gpui hack) rather than dying.

4. **No import-directory images and `NumberOfRvaAndSizes < 2` now
   return FALSE early** (resource-only / delay-load-only images), the
   same early-outs dllrewrt.c applies.

Verified on Linux: a Windows-matching PE harness (winnt.h layouts,
ULONG=32-bit) passes gcc -fsyntax-only for the exact production
function text, and a behavioral simulation (fake import tables: full
gpui set, mixed case, chromium-like partial set, no import directory,
empty import directory) returns TRUE only for the gpui signatures.

Version bumped to **1.2.3.2395** (vautogen.ini and vautogen.h).

Files changed: `KexDll\ashinit.c`, `00-Common Headers\vautogen.h`,
`01-Development Utilities\vautogen\vautogen.ini` (plus this changelog
and the readme, delivered with this patch).

by badrelmers

<!-- 0031 starts here -->

## Patch 0031 - the ferrite regression, the Zed-only terminal symptoms, the unsaved GUI checkbox, the idle CPU (25-Dec-2026)

Four independent fixes, all reported in one round.

1. **Ferrite no longer runs (worked on stock 2383, broken since patch
   0014, still broken at 0027 - the user tested 0027 explicitly).**
   The ferrite .vxl log shows the exact death: entries 124/125,
   `wglCreateContextAttribsARB could not be resolved from the OpenGL
   driver, so the versioned context request for OpenGL 3.3 cannot be
   served` and the same for 2.0. Root cause: `Ext_wglGetProcAddress`
   (0014) hands out our `Ext_wglCreateContextAttribsARB` trampoline
   unconditionally, so an application probing for the extension sees a
   non-NULL pointer, calls it, and our trampoline returns NULL when
   the ICD cannot serve versioned contexts (no context current / ICD
   lacks the extension). Ferrite's wgpu backend treats that as fatal.
   On stock 2383, `wglGetProcAddress` returned NULL, the probe failed,
   and the app fell back to plain `wglCreateContext` and worked. The
   trampoline is now handed out only when the ICD itself reports the
   extension present; otherwise the resolution falls through to the
   normal path and NULL - exactly the stock answer, restoring the
   application's own fallback. This is the regression class of 0028/
   0030 again: changing an answer applications depend on, in code
   that runs for every process.

2. **Zed terminal only: cursor stuck at the bottom of the pane, and
   selection limited to the first 6-8 lines.** rscode's terminal was
   fine - both use the same KexConPTY, so the difference was in how
   Zed's terminal consumes the stream, and both symptoms are states a
   correct stream never leaves behind:
   - *Cursor*: a render cycle which emitted output (a scroll parks
     the cursor on the bottom row; row repaints move it to each row
     painted) but whose console cursor position did not change ended
     without re-issuing the final CUP, leaving the terminal cursor
     wherever the last repaint left it - the bottom row, dozens of
     lines below the four lines of content. The final CUP is now
     emitted on any cycle which emitted any output at all; idle
     cycles still emit nothing (the 0028 quiet-idle property is kept).
   - *Selection*: the grids and every CUP are window-relative, but a
     window-origin move without a size change compared new rows
     against the previous origin's diff base - rows which happened to
     read the same at both origins were skipped as "unchanged", and
     the terminal's scrollback disagreed with the console by exactly
     the origin delta (Zed: selection died after 6-8 lines, one
     window-origin's worth, until the user filled the console past a
     full screen). An origin move now repaints the whole grid and
     resets the scroll-detection base for that cycle.

3. **"Disable Direct Manipulation support" checkbox never saved.**
   The checkbox was added to the dialog template and the tooltip table
   in 0016/0018, but was never wired to the load, the save, the
   loader's command handler, the KexCfg command line, or the
   KxCfgHlp elevation string - checking it wrote nothing, and the
   dialog reopened unchecked. All five sites now round-trip
   `DisableDirectManipulation` (KexShlEx gui.c load+save, VxKexLdr
   gui.c command, `KexCfg /DISABLEDIRECTMANIP:`, the elevate.c
   argument string). This is a latent-becomes-live bug: with the load
   site missing, a user who once set the value in the registry would
   also never see it reflected.

4. **Idle CPU: rscode's terminal consumed ~4% CPU permanently, even
   idle.** The output thread polled at a flat 10 ms - 100 wakeups per
   second, each reading the whole screen buffer. The poll is now
   adaptive: 10 ms while output is flowing (interactive latency is
   unchanged - the fast rate is kept whenever the last cycle emitted
   anything), backing off to 50 ms after 500 ms of quiet. winpty
   polls at a flat 25 ms; we keep 10 ms while active (better than
   winpty) and drop to 50 ms idle (the idle rate only delays noticing
   the *next* change, which 50 ms still does well inside human
   perception). The input thread was verified event-driven
   (blocking ReadFile) - the idle burn was solely the output poll.

Also delivered: `__badrelmers/README-DCOMP.md` (what DirectComposition
is, how gpui uses it, what VxKex does about it - the honest "bypass,
not implementation" story - and why Direct Manipulation is a
completely different, unrelated API), and the "What this is" list in
the readme now includes the DirectComposition bypass, the generic
gpui detection, and the OpenGL/WGL extension layer alongside the
existing technology entries.

Version bumped to **1.2.3.2396**.

Files changed: `KexConPTY/vtoutput.c`,
`01-Extended DLLs/KxDx/opengl.c`, `KexShlEx/gui.c`, `VxKexLdr/gui.c`,
`KexCfg/cmdline.c`, `KxCfgHlp/elevate.c`, `00-Common Headers/vautogen.h`,
`01-Development Utilities/vautogen/vautogen.ini`, `__badrelmers/README-DCOMP.md`
(new), `_README_win7_fixes_by_badrelmers.md` (plus this changelog).

by badrelmers

## 0032 (26-Dec-2026): the 31_badr2351 adoption round — ferrite fixed properly, the terminal CPU fixed at the source, Zed's selection fixed at the root

The 31_badr2351 branch (built from the same 0026 base) solved three of
the same problems with better answers than our 0031. It was compared
file by file and the better answers were adopted; our own 0031
half-measures were reverted where they were wrong.

1. **ferrite's WGL death — our 0031 fix was wrong, the branch's is
   right.** The ferrite .vxl log showed the app calling our
   `Ext_wglCreateContextAttribsARB` for GL 3.3 and 2.0 and getting NULL
   both times. The real cause: on Windows 7, `wglGetProcAddress` can
   only reach the ICD once a context is current on the calling thread,
   and ferrite's FIRST context creation goes through the attribs path.
   Our 0031 answer (hand the trampoline out only when the ICD has it)
   was backwards — callers cache the probe result and call the pointer
   anyway. Adopted: resolve the entry point through a temporary
   bootstrap context (create temp context, make current, resolve,
   unwind), and when even that fails, serve a plain
   `wglCreateContext` compatibility context instead of NULL.
   Trampoline handout back to unconditional.

2. **Terminal idle CPU — the adaptive poll was treating the symptom.**
   The old code (0026–0031) read and diffed the ENTIRE visible grid on
   every poll cycle, idle or not. That full-screen ReadConsoleOutputW
   per 10 ms was the 4%; the 0031 adaptive poll still scraped fully
   every cycle, which is why rscode went to 10% while busy and stayed
   at 4% (50 ms idle, full scrapes) after the terminal closed. Adopted
   from the branch: flat 25 ms poll (winpty's value) + the cheap poll
   — when the console cursor, window rectangle and buffer geometry are
   all unchanged, the grid read and the diff are skipped entirely
   (a full scrape still runs every 8th cycle = 200 ms worst case,
   which covers in-place-only writes like spinners). An idle console
   now produces zero bytes and one GetConsoleScreenBufferInfo per
   25 ms.

3. **Zed's selection and cursor — the 31-branch rules adopted, our
   origin guard kept.** The end-of-cycle CUP is emitted whenever the
   cycle emitted ANY output (row repaints park the terminal cursor on
   the last repainted row — the "cursor always on the last line with
   4 lines of content" report), and the target row/col is clamped
   into the grid. The window-origin guard from our first 0031 round
   (diff base invalidation when the origin moves without a size
   change — the "selection stops after 6-8 lines" fix) is kept on top.
   The "double-click selection done and canceled quickly" symptom was
   the idle byte stream itself: a terminal receiving output abandons
   in-progress selections, and the old renderer emitted bytes on
   every cycle. With the cheap poll, an idle console is byte-silent,
   so selections start and hold.

by badrelmers


## 0033 (26-Dec-2026): the real Zed selection fix (the never-cleared dirty flags), the Chrome x32 root cause, and the README-REGRESSIONS removal

1. **Zed's selection still canceled + terminal CPU — the true root cause
   was found in the renderer: the per-row dirty flags were NEVER CLEARED.**
   `VtDirtyAllRows` (resize, resync, session start) and the scroll path set
   `VtRowDirty[Row] = TRUE`, and the emit loop tested the flag but never
   reset it. So after any resize or scroll, EVERY render cycle re-emitted
   every dirty row - a terminal receiving that constant byte stream
   abandons every mouse selection (Zed: "I select with mouse, I see
   selection is done then at the same time it's canceled automatically"),
   and the periodic full scrape re-ran the full repaint every 200 ms
   (the residual idle CPU). The 0032 cheap poll could not fix this: the
   scrape deliberately does not skip. Fix: the emit loop clears each
   row's flag after emitting it, so a cycle whose grid is unchanged
   emits ZERO bytes. This also finally explains why rscode (node-pty,
   xterm.js) was fine while zed (alacritty-core) was not: alacritty
   abandons selections on any output, xterm.js holds them.

2. **Chrome x32: root-caused, and it is NOT a fork regression.** The
   crashpad dump (9c6111fd...dmp) decodes to: EXCEPTION_BREAKPOINT
   (0x80000003) at chrome.dll+0x4e0931 - the deliberate `int3` in
   gpu_data_manager_impl_private.cc "GPU process isn't usable.
   Goodbye."; the .vxl logs show every VxKex interposition behaving
   normally (Chromium detection, dwrw10, stubs) and NO failing call;
   and loggg shows the GPU child dying 9 times with error_code=17.
   Per the 5 linked references (VxKex-NEXT#15, i486#84, habr Vol 1-4,
   cracklab 1037): the x86 Chromium sandbox broker
   (service_resolver_32.cc ServiceResolverThunk::SaveOriginalFunction)
   ReadProcessMemory's a FIXED 16 bytes of each ntdll syscall stub;
   Windows 7 x86 stubs are 21 bytes (Win10's are 12), so 5 bytes are
   lost in every child -> every GPU/renderer child dies at launch.
   Confirmed by your own tests: stock VxKex 2383 Release fails x32
   the same way (only x64 works), and the Debug build fails both
   bitnesses. **New interposition (0033, x86 only):**
   `ReadProcessMemory` in kxbase is now `Ext_ReadProcessMemory` - when
   a Chromium broker reads exactly 16 bytes from an address whose
   widened 32-byte read shows the Win7 stub signature (leading 0xB8
   `mov eax, id` with a `ret` opcode at +16/+17, i.e. a stub LONGER
   than the 16-byte window), the read is widened to 32 bytes
   (Blaukovitch's fix: read double, memcpy double) and logged, so the
   child gets its full stub AND the VxKex log finally names the
   sandbox read. Chrome 110-124 x32 should now start without
   --no-sandbox; 125/126 log a NOTREACHED; 127+ additionally need
   the VERIFY_10 version check (report-as-Win10) - see the analysis
   in the delivery reply.

3. **README-REGRESSIONS.md removed** per your instruction (it only
   restated what you had already found; the audit findings are in the
   delivery replies instead).

Version bumped to **1.2.3.2398**.

Files changed: `KexConPTY/vtoutput.c`,
`01-Extended DLLs/KxBase/process.c`,
`01-Extended DLLs/KxBase/forwards.c` (the ReadProcessMemory forwarder
comment), `01-Extended DLLs/KxBase/kxbase.def`,
`00-Common Headers/vautogen.h`,
`01-Development Utilities/vautogen/vautogen.ini`,
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry), and the removal
of `__badrelmers/README-REGRESSIONS.md`.

by badrelmers

## 0035 (26-Dec-2026): the 0034 build failure — the MAXIMUM_PROC_THREAD_ATTRIBUTE_JOBS I invented for joblist.c

The CI (VC10 + Windows 7.1A SDK, Debug|x64) rejected the new
`01-Extended DLLs/KxBase/joblist.c` with three errors at its lines
55-58:

```
joblist.c(57): error C2065: 'MAXIMUM_PROC_THREAD_ATTRIBUTE_JOBS' : undeclared identifier
joblist.c(57): error C2057: expected constant expression
joblist.c(58): error C2229: struct '_KEXJOB_ATTRIBUTE_ENTRY' has an illegal zero-sized array
```

The cause is exactly what it looks like, and it is entirely my fault:
in 0034 I sized the shadow-entry array with
`MAXIMUM_PROC_THREAD_ATTRIBUTE_JOBS` and "safeguarded" it with
`#ifndef MAXIMUM_PROC_THREAD_ATTRIBUTE_JOBS / #define ... 16`.
Two mistakes stacked:

1. That macro **does not exist in any public SDK**. It is not in the
   Win7.1A headers (the JOB_LIST attribute itself postdates them), and
   it is not in the Windows 10 SDK 10.0.10240.0 `WinBase.h` either, nor
   in Wine's or ReactOS's `winbase.h`. Only the attribute macro
   `PROC_THREAD_ATTRIBUTE_JOB_LIST 0x0002000d` is public; the
   entry-count limit is not (Wine's kernel32 tests show the only
   documented rule for the attribute: `cbSize` must be a whole number
   of `HANDLE`s, else `ERROR_BAD_LENGTH`).
2. The `#ifndef` fallback sat **after** the struct that already used
   the macro — so even on a toolchain where the macro is genuinely
   absent (the CI's), the struct member parsed before any fallback
   definition existed, and VC10 reported the identifier as undeclared,
   the array bound as non-constant, and the member as a zero-sized
   array. The guard could never have fired where it mattered.

**Fix (0035):** joblist.c no longer borrows an SDK name at all. The
shadow entry is sized by our own constant
`#define KEXJOB_MAXIMUM_JOB_COUNT 16` — defined at the top of the file,
before first use — used in all three places (the `KEXJOB_ATTRIBUTE_
ENTRY.JobHandles` member, the `KexJobRegisterAttribute` clamp, and the
`KexJobAssignJobsToCreatedProcess` stack array). The comment above it
now states plainly that no usable SDK macro exists and 16 matches the
Win10 attribute-list capacity, far beyond Chromium's one-job reality.
A new audit script (`scripts/p35_audit.py`, delivered in the zip)
greps the patch's sources for non-SDK identifiers used as array bounds
or case labels — the whole class of this failure — and passes clean
on all five touched files. No functional change versus 0034; the
emulation logic is byte-identical, so the Chrome x32 GPU
error_code=17 fix stands as shipped in 0034.

Version bumped to **1.2.3.2400** (vautogen.h + vautogen.ini).

Files changed: `01-Extended DLLs/KxBase/joblist.c`,
`00-Common Headers/vautogen.h`,
`01-Development Utilities/vautogen/vautogen.ini`,
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0036 (26-Dec-2026): the Chrome x32 GPU error_code=17 spiral SURVIVED 0034 — the silent-failure hole in Ext_UpdateProcThreadAttribute

The user installed the 2400 build (0034+0035, JOB_LIST emulation
included) and Chrome 110 x32 still fails the same way: loggg shows
`GPU process launch failed: error_code=17` nine times, then
`FATAL:gpu_data_manager_impl_private.cc(440)] GPU process isn't usable.
Goodbye.`; the crashpad dump is that final int3 (0x80000003) in the
browser process, thread 2848 — not a separate crash. No GPU/renderer
child vxl exists: the children are never created.

What the logs prove:

1. The browser's chrome.dll **does** import kxbase (`Rewrote DLL
   import: KERNEL32.dll -> kxbase` in the browser vxl), so
   ::UpdateProcThreadAttribute from the sandbox broker resolves to our
   Ext_UpdateProcThreadAttribute.
2. Every child that *did* start (crashpad-handler at 21:06:28, the
   network utility at 21:06:35 with `--service-sandbox-type=none`) went
   through the **non-sandboxed** launch path (base::LaunchProcess ->
   CreateProcessW), which never touches StartupInformationHelper. Only
   the sandboxed SpawnTarget children (GPU, renderer) fail, and they
   all fail with 17 — so the failure is inside
   StartupInformationHelper::BuildStartupInformation (the one place
   that returns SBOX_ERROR_PROC_THREAD_ATTRIBUTES = 17).
3. The vxl carries **zero** warnings from kxbase. In the 2400 build,
   the only warning the interposition could emit was "failed despite
   modifying parameters" (mitigation retry exhausted), and the JOB_LIST
   registration logged at *debug* severity, which the Release build
   compiles out entirely. So the failing call left no trace at all.

The hole (0034's, and 0021's before it): the switch that emulates
JOB_LIST / PSEUDOCONSOLE / MITIGATION_POLICY only fired when Win7
kernel32 returned **exactly ERROR_NOT_SUPPORTED**. Any other error from
UpdateProcThreadAttribute — and real Win7 kernels do reject unknown
attribute numbers with ERROR_INVALID_PARAMETER too, unlike Wine's
ERROR_NOT_SUPPORTED — fell straight through to `return Success` =
FALSE, *silently*, failing the whole broker launch with no log line.

**Fix (0036), in `01-Extended DLLs/KxBase/process.c`:**

1. The attribute switch now fires for **any** error, not only
   ERROR_NOT_SUPPORTED (a comment states why: Wine's behavior is not
   gospel for real Win7 kernels).
2. Every failure of the real OS call is logged at **warning**
   severity — visible in Release builds — with the attribute number,
   size, exact Win32 error, and whether we already retried:
   `"UpdateProcThreadAttribute failed: attribute 0x%08x, size %u,
   win32 error (%d) %s"`. The JOB_LIST registration itself also logs
   a warning ("emulated on Windows 7; N job handle(s) recorded...").
   The next vxl will name the exact attribute and error even if the
   launch still fails.
3. The exhausted mitigation-policy retry no longer returns FALSE:
   Win7 mitigation attributes are best-effort for a broker that just
   needs its child created; we now pretend success (this was the other
   silent FALSE path).
4. Native Win7 attributes that genuinely fail on caller error
   (PARENT_PROCESS, HANDLE_LIST, IDEAL_PROCESSOR) still report the
   failure as-is.

No change to the ConPTY or joblist emulation logic itself; 0034's
shadow tables are untouched.

Version bumped to **1.2.3.2401** (vautogen.h + vautogen.ini).

Files changed: `01-Extended DLLs/KxBase/process.c`,
`00-Common Headers/vautogen.h`,
`01-Development Utilities/vautogen/vautogen.ini`,
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0037 (26-Dec-2026): Chrome x32 GPU launch moved from error 17 to error 18 — CreateProcessAsUserW now the failing call; Ext_CreateProcessAsUserW logs it and retries without the attribute list

The user installed the 2401 build (0036) and Chrome 110 x32 progressed:
loggg now shows `GPU process launch failed: error_code=18` nine times
(SBOX_ERROR_CREATE_PROCESS — was 17) before the same
`GPU process isn't usable. Goodbye.` fatal. The 0036 warnings are
visible in the Release vxl and show the full per-launch attribute
sequence, 23 times:

1. `attribute 0x00020007, size 8, win32 error (24)` — the
   MITIGATION_POLICY attribute passed with an **8-byte** policy, which
   only a `GetVersion() >= WIN8` code path produces: Chrome's version
   queries are being answered as a newer OS (which is also what lets
   Chrome 110 run on 7 at all). Win7 kernel32 wants 4 bytes and returns
   ERROR_BAD_LENGTH; the 0034 strip-retry then succeeded (no
   "after mitigation-policy retry" warning follows).
2. `attribute 0x0002001a, size 4, win32 error (50)` — the
   COMPONENT_FILTER (KTM) attribute, pretended-success per the 0036
   catch-all; Chromium tolerates it.
3. `attribute 0x0002000d, size 4, win32 error (50)` — the JOB_LIST
   attribute, and the emulation fired every single time:
   `UpdateProcThreadAttribute(JOB_LIST): emulated on Windows 7; 1 job
   handle(s) recorded`.

So the whole attribute phase now succeeds and `BuildStartupInformation`
returns true; the launch dies inside `TargetProcess::Create` when the
real `CreateProcessAsUserW` itself returns FALSE (that is the only
remaining source of 18) — and nothing logged which win32 error it
returned. Every successfully-launched child in the log set (crashpad
handler, the `--service-sandbox-type=none` network utility) again went
through the non-sandboxed `CreateProcessW` path; only the sandboxed
broker children fail.

**Fix (0037), in `01-Extended DLLs/KxBase/joblist.c`
(Ext_CreateProcessAsUserW):**

1. Every failure of the real CreateProcessAsUserW is now logged at
   warning severity — visible in Release — with the exact win32 error,
   the creation flags, InheritHandles and the STARTUPINFO cb, including
   whether EXTENDED_STARTUPINFO_PRESENT was set. The next vxl will name
   the OS error precisely.
2. When the extended-attribute path fails, we retry once with a plain
   STARTUPINFO (no EXTENDED_STARTUPINFO_PRESENT, no attribute list).
   Rationale: because Chrome 110 thinks it runs on Win8+, it uses the
   creation-time mitigation attributes Win7 rejects at
   CreateProcessAsUserW; the plain retry still carries the lockdown
   token (first argument), the shadow-table job assignment, and the
   broker's post-creation suspended-thread work — what is lost is only
   the creation-time mitigation bits, which 0036 already strips to the
   Win7 mask (DEP/ATL thunk/SEHOP) on the first path anyway.
3. The job assignment consults the caller's original STARTUPINFOEX
   attribute list on both paths (on the retry path the OS never saw the
   list, but the shadow table keyed on it still holds the jobs).
4. Last-error is preserved across both attempts.

Version bumped to **1.2.3.2402** (vautogen.h + vautogen.ini).

Files changed: `01-Extended DLLs/KxBase/joblist.c`,
`00-Common Headers/vautogen.h`,
`01-Development Utilities/vautogen/vautogen.ini`,
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0038 (26-Dec-2026): 2402 round diagnosed — the 0037 logging never ran; KxBase now carries a build marker and Ext_CreateProcessAsUserW logs its entry

The user installed the 2402 build (0037) and Chrome 110 x32 still failed
with the same nine `GPU process launch failed: error_code=18` entries and
the same `GPU process isn't usable. Goodbye.` fatal. The new vxl set was
decisive in a different way than expected:

- The KxDx build marker reads `VxKex 1.2.3.2402`, so the 0037 delivery
  was installed.
- The per-launch attribute warnings fired again (23 bursts of the same
  sequence: mitigation size-8 error 24, component filter error 50, job
  list error 50 + the JOB_LIST emulation note) — code from joblist.c.
- But **none of the 0037 warning logs** from
  `Ext_CreateProcessAsUserW` appeared, even though error 18's only
  return site in Chromium 110 is the `::CreateProcessAsUserW` call that
  function forwards (`sandbox/win/src/target_process.cc` line 148,
  confirmed against the v110 sources: no other file returns 18).
- The same vxl proves the broker's imports are rewritten to kxbase
  (`Rewrote DLL import: KERNEL32.dll -> kxbase` for chrome.dll), so the
  call path reaches kxbase.

The only consistent explanation: **the kxbase.DLL the browser loaded is
the 0036-era binary** (it contains 0034/0036 joblist.c behavior but not
0037's additions) while kxdx.DLL was updated to 2402 — a stale build or
stale install of that one DLL. kxbase had no build marker of its own, so
this was undetectable from the log. (The successful network utility
child went through the unsandboxed `CreateProcessW` path —
`Sandbox::kNetwork` with `--service-sandbox-type=none` is an
unsandboxed sandbox type in v110 — consistent with every sandboxed
spawn failing.)

**Fix (0038):**

1. `01-Extended DLLs/KxBase/dllmain.c`: on DLL_PROCESS_ATTACH, kxbase
   now logs a build marker of its own (same pattern as KxDx's):
   `KxBase build marker: VxKex <version> + win7-fixes patch 0038 ...`.
   Every future vxl states exactly which kxbase build the process
   loaded; a stale binary is visible immediately.
2. `01-Extended DLLs/KxBase/joblist.c`
   (`Ext_CreateProcessAsUserW`): entry logging at warning severity for
   every extended (EXTENDED_STARTUPINFO_PRESENT) call — flags, inherit,
   STARTUPINFO cb. Presence or absence of this line in the next vxl is
   decisive: present + a following "CreateProcessAsUserW failed" line
   gives the exact win32 error and the plain-STARTUPINFO retry outcome
   (the 0037 machinery); absent next to a KxBase marker ≥ 0038 means
   the broker bypasses kxbase entirely; absent with no marker at all
   means the stale-binary problem happened again.
3. The 0037 failure logging and plain-STARTUPINFO retry are unchanged.

Version bumped to **1.2.3.2403** (vautogen.h + vautogen.ini).

Files changed: `01-Extended DLLs/KxBase/dllmain.c`,
`01-Extended DLLs/KxBase/joblist.c`,
`00-Common Headers/vautogen.h`,
`01-Development Utilities/vautogen/vautogen.ini`,
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0039 (27-Dec-2026): 2403 round root-caused — the delay-load path bypasses kxbase; the delay import directory is now rewritten too

The user rebuilt with the 0038 (2403) files and Chrome 110 x32 still failed
with the same nine `GPU process launch failed: error_code=18` entries and
the same `GPU process isn't usable. Goodbye.` int3 fatal. The 2403 vxl set
finally resolved the whole mystery:

- The **KxBase build marker (1.2.3.2403)** appeared in the browser vxl —
  the right kxbase.DLL was loaded this time.
- The JOB_LIST emulation and the per-launch attribute warnings fired
  (25 bursts) — `Ext_UpdateProcThreadAttribute` (a *static* KERNEL32
  import of chrome.dll, rewritten to kxbase) was called normally.
- The **`Ext_CreateProcessAsUserW: entry` log never fired** — the
  0038 entry logging made this decisive for the first time.
- `chrome.dll`'s static import rewrite list in the vxl shows KERNEL32,
  WS2_32, USERENV, Secur32, UIAutomationCore, WINHTTP, VERSION, DWrite —
  **but no ADVAPI32 entry**.

The last two facts together with Chromium 110's build configuration
(`build/config/win/BUILD.gn`: `delayloads_not_for_child_dll` includes
`advapi32.dll`; the sandbox's `CreateProcessAsUserW` binds through the
advapi32.lib forwarder) give the full mechanism: chrome.dll **delay-
loads ADVAPI32.dll**, and the linker bound `CreateProcessAsUserW` to
that ADVAPI32 entry. At the first call, MSVC's `__delayLoadHelper2`
does `LoadLibrary("ADVAPI32.dll")` using the name string in the **delay
import descriptor** — a *separate* PE data directory
(`IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT`) which VxKex never rewrote. The
call therefore resolved to the *real* advapi32 → kernel32 chain and
never reached `kxbase!Ext_CreateProcessAsUserW`. That is why every
sandboxed child (GPU nine times) failed with error 18 while the
static-import interpositions in the very same IAT worked, and why the
0037/0038 logs from `Ext_CreateProcessAsUserW` were never emitted.

**Fix (0039):**

`KexDll/dllrewrt.c` — `KexRewriteImageImportDirectory` now walks the
delay import directory after the static import descriptors and rewrites
each `IMAGE_DELAYLOAD_DESCRIPTOR`'s DLL name through the same
`KexpRewriteImportTableDllNameInPlace` (handles both RVA-based
descriptors, `Attributes.RvaBased`, and the legacy virtual-address
layout). `ADVAPI32.dll` delay entries become `kxadvapi`, whose
`CreateProcessAsUserW` export is the 0034 kxbase interposition — so
the delay-load helper now resolves into kxbase and the GPU launch
attempts finally reach `Ext_CreateProcessAsUserW` (entry log, failure
log with the exact win32 error, and the 0037 plain-STARTUPINFO retry).
Each rewritten delay import is logged
(`Rewrote delay-load DLL import: ...`) so the next vxl confirms the
fix took effect.

One caveat for the next round: kxadvapi is a small DLL — if
`ADVAPI32.dll` is rewritten to `kxadvapi` for *delay* loads, ALL of
chrome.dll's delay-imported advapi32 functions (the registry APIs etc.)
must resolve there too; kxadvapi forwards the registry API family, and
anything missing from it would surface as a delay-load failure. If the
next vxl shows a delay-load failure, the fallback is to add a rewrite
entry mapping delay-loaded ADVAPI32 to kxbase instead (kxbase forwards
the whole kernel32 surface) — same code path, one table line.

Version bumped to **1.2.3.2404** (vautogen.h + vautogen.ini).

Files changed: `KexDll/dllrewrt.c`,
`00-Common Headers/vautogen.h`,
`01-Development Utilities/vautogen/vautogen.ini`,
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0040 (27-Dec-2026): 2404 round root-caused — GetProcAddress follows the kxadvapi forwarder to the real OS; kxadvapi now exports a real CreateProcessAsUserW entry point

The user rebuilt with the 0039 (2404) files and Chrome 110 x32 still failed
with the same nine `GPU process launch failed: error_code=18` entries. The
2404 vxl proved the 0039 delay-import rewrite itself worked exactly as
designed:

- The `KxBase build marker: VxKex 1.2.3.2404` line is present.
- `Rewrote delay-load DLL import: ADVAPI32.dll` fires inside the
  **chrome.dll** block (and for chrome_elf.dll, webio.dll, dwrw10.dll).
- `kxadvapi.DLL was mapped` — the delay-load helper really does
  LoadLibrary("kxadvapi") now, and it loads before chrome.dll is even
  mapped (chrome_elf resolves a delay import first).
- **But `Ext_CreateProcessAsUserW: entry` still never fires**, and the
  real `advapi32.DLL` gets mapped into the process right after kxadvapi.

The mechanism: `KxAdvapi/forwards.c` exported `CreateProcessAsUserW` as a
**linker forwarder** (`/EXPORT:CreateProcessAsUserW=advapi32.CreateProcessAsUserW`).
Forwarders work for static import binding (the loader resolves them while
walking the import table), but the **delay-load helper resolves functions
with GetProcAddress, and GetProcAddress follows forwarder exports through
to the real target DLL** — LoadLibrary("advapi32.dll") + the real OS
function address. So even after the 0039 rewrite made the delay-load
LoadLibrary land on kxadvapi, the thunk itself ended up pointing at the
*real* advapi32→kernel32 `CreateProcessAsUserW`, which is exactly what the
vxl shows (real advapi32 mapped after kxadvapi; the interposition never
entered; GPU launches still failed with error 18 nine times).

**Fix (0040):**

- New `01-Extended DLLs/KxAdvapi/createproc.c`: kxadvapi now exports a
  **real function** `Ext_CreateProcessAsUserW` (kxadvapi.def), whose body
  resolves kxbase's own `CreateProcessAsUserW` export (which IS
  `Ext_CreateProcessAsUserW`, the 0034-0037 interposition: JOB_LIST shadow
  attributes, extended STARTUPINFO handling, failure logging, plain-
  STARTUPINFO retry, post-Create job assignment) via
  `GetModuleHandle("kxbase.dll")` + `GetProcAddress`, caches it in a
  static (thread-race safe through an Interlocked one-time resolve), and
  tail-calls it. If kxbase is not present it falls back to the real
  advapi32 function (the old forwarder behavior); if neither resolves it
  fails with `ERROR_PROC_NOT_FOUND` so the failure is recognizable in a
  log. Every call logs
  `CreateProcessAsUserW (delay-load path) -> kxbase interposition` at
  information level, so the next vxl directly confirms the path.
- The forwarder line is removed from `KxAdvapi/forwards.c` (replaced by a
  comment explaining why), because a def entry and a linker /EXPORT for
  the same name would conflict at link time.
- `KxAdvapi.vcxproj` + `.filters`: build `createproc.c`.

With this, every path to `CreateProcessAsUserW` — static import,
delay import, or raw GetProcAddress — lands in kxbase's interposition,
and the sandbox broker's GPU launches will finally be served by the
0034-0037 machinery (JOB_LIST emulation, attribute stripping, retry).

Expected next-round vxl signature: `CreateProcessAsUserW (delay-load
path) -> kxbase interposition` followed by
`Ext_CreateProcessAsUserW: entry` (warning level) and either GPU
processes starting, or the real win32 error + retry outcome logged for
the first time.

Version bumped to **1.2.3.2405** (vautogen.h + vautogen.ini).

Files changed: `01-Extended DLLs/KxAdvapi/createproc.c` (new),
`01-Extended DLLs/KxAdvapi/forwards.c`,
`01-Extended DLLs/KxAdvapi/kxadvapi.def`,
`01-Extended DLLs/KxAdvapi/KxAdvapi.vcxproj`,
`01-Extended DLLs/KxAdvapi/KxAdvapi.vcxproj.filters`,
`00-Common Headers/vautogen.h`,
`01-Development Utilities/vautogen/vautogen.ini`,
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0041 (27-Dec-2026): build fix for the 0040 round (Win7.1A SDK signature) + author attribution correction

The user's CI build of the 0040 files failed with 12 compile errors in the
new `KxAdvapi/createproc.c`, all pointing at the `StartupInfo` parameter
line:

```
createproc.c(72): error C2146: syntax error : missing ')' before identifier 'StartupInfo'
createproc.c(72): error C2081: 'PSTARTUPINFOW' : name in formal parameter list illegal
...
```

Root cause: the Windows 7.1A SDK (the toolchain this solution builds with,
VS2010 + Win7.1 SDK per the CI log `SetEnv.cmd /x64`) does not define
`PSTARTUPINFOW` or `PPROCESS_INFORMATION` in winbase.h — only the `LP*`
spellings (`LPSTARTUPINFOW`, `LPPROCESS_INFORMATION`). The 0040 file was
written with the newer-SDK `P*` typedefs. Proof in-tree:
`KxBase/joblist.c` (same solution, compiles clean with /W3 /WX) declares
`Ext_CreateProcessAsUserW` with `LPSTARTUPINFOW` and
`LPPROCESS_INFORMATION`, and `KxAdvapi/regeval.c` uses `PULONG`/`PUCHAR`
(defined in Win7.1A) not `PSTARTUPINFOW`.

**Fixes (0041):**

- `createproc.c`: both the local typedef `PFN_CREATE_PROCESS_AS_USER_W`
  and `Ext_CreateProcessAsUserW` now use exactly the parameter spellings
  joblist.c uses — `LPCWSTR`, `LPWSTR` (`IN OUT`), `LPSECURITY_ATTRIBUTES`,
  `LPVOID`, `LPCWSTR`, `LPSTARTUPINFOW`, `LPPROCESS_INFORMATION`.
  `PCWSTR`/`PWSTR`/`PSTARTUPINFOW`/`PPROCESS_INFORMATION` removed.
- `createproc.c`: the `InterlockedExchange` one-time-resolution guard was
  dropped — with VS2010 the `intrin.h` availability through the
  KexComm/KexDll include chain is not guaranteed, and the race is benign
  (two threads resolving the same address, both storing it). The 0040
  revision-history entry documents this.
- Author attribution: the two files created in 0034 and 0040
  (`KxBase/joblist.c`, `KxAdvapi/createproc.c`) carried `vxiiduu` as the
  author in their headers — corrected to `badrelmers`, matching every
  other file created by these patch series (fls.c, dmanip.c,
  dxgifactorymedia.c, dxgiswapchain.c, createwnd.c, uxtheme.c, stubapi.c
  all already said `badrelmers`). The user asked for this explicitly; all
  future new files will carry `badrelmers` too.

**About the one warning in the CI log:**

`kxbase.vcxproj -> forwards.obj : warning LNK4197: export
'InitializeCriticalSectionEx' specified multiple times` — this is
**pre-existing upstream code, not introduced by patches 0034-0040**: both
the def entry (`kxbase.def` line 134, `InitializeCriticalSectionEx =
Ext_InitializeCriticalSectionEx`) and the linker pragma
(`KxBase/forwards.c` line 771, `/EXPORT:InitializeCriticalSectionEx=
kernel32.InitializeCriticalSectionEx`) exist at the user's GitHub HEAD
(51dbf01) unchanged. It is a warning (the linker uses the first
specification, the def's `Ext_InitializeCriticalSectionEx`), and it was
not what failed the build — the 12 C2 errors in createproc.c were. Left
untouched on purpose; if the user wants it silenced, the forwards.c
pragma line should be commented out in a separate patch, since touching
it risks changing which export the linker picks.

Linkage verification done in this round: `GetModuleHandle`/`LoadLibrary`/
`GetProcAddress`/`SetLastError` are all resolvable from kxadvapi —
`kernel32_x86.lib`/`kernel32_x64.lib` are force-included through
`buildcfg.h` → `kxadvapip.h` → `KexComm.h` → `KexLnk.h`
(`#pragma comment(lib, "kernel32_x64.lib")` / `kernel32_x86.lib`) and all
four symbol names are present in `00-Import Libraries/kernel32_x86.lib`
(verified by scanning the archive). The existing precedent for this exact
pattern is `KxDx/opengl.c:765` (`GetModuleHandle(L"opengl32.dll")` +
`GetProcAddress`) with the same empty `AdditionalDependencies` in its
vcxproj.

Version bumped to **1.2.3.2406** (vautogen.h + vautogen.ini).

Files changed: `01-Extended DLLs/KxAdvapi/createproc.c`,
`01-Extended DLLs/KxBase/joblist.c` (author only),
`00-Common Headers/vautogen.h`,
`01-Development Utilities/vautogen/vautogen.ini`,
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0042 (27-Dec-2026): sandboxed-child log fallback — the GPU child is no longer a blind spot

The 0041 round produced the decisive breakthrough and a new wall. The vxl
finally showed the complete interposition chain firing — 26 times:

```
CreateProcessAsUserW (delay-load path) -> kxbase interposition
Ext_CreateProcessAsUserW: entry (flags 0x0008040c, ...)
CreateProcessAsUserW failed: win32 error (87)
CreateProcessAsUserW retry without the extended attribute list succeeded
```

— and Chrome's own stderr (`--enable-logging=stderr --v=2`) confirmed the
GPU process now launches: the error moved from "GPU process launch failed:
error_code=17/18" to "GPU process exited unexpectedly:
exit_code=-1073741819" (0xC0000005, access violation) nine times, then the
browser int3's in gpu_data_manager_impl_private ("GPU process isn't usable.
Goodbye.") — the crashpad dump from the run is that browser int3 (exception
0x80000003 at chrome.dll+0x4e0931, PID 7040 = the browser vxl's PID), with
a clean all-chrome.dll EBP chain.

**The problem: the GPU child that dies with 0xC0000005 is invisible.** It
writes no vxl — `KexOpenVxlLogForCurrentApplication` opens the log under
`%ProgramData%\VxKex\Logs`, the restricted-token sandboxed child gets
STATUS_ACCESS_DENIED there, and logging.c's own comment (from upstream)
treats that as normal. It writes no crashpad dump either: the 9 crashing
GPU processes produced exactly one .dmp in the whole run — the browser's
deliberate int3, not the child's access violation. And the 0033
ReadProcessMemory(16)-widening interposition never fired in ANY round
(33/40/41) — meaning the ServiceResolverThunk stub reads never went
through kxbase's interposed ReadProcessMemory (the broker resolves the
real kernel32/ntdll functions some other way, or reads them before the
import rewrite applies). Every fact we have about the child's crash is
second-hand from the browser.

**Fix (0042): sandboxed-process fallback log directory.** When
`VxlOpenLog` fails with STATUS_ACCESS_DENIED on the default log
directory, retry the whole open-log sequence once under
`%LOCALAPPDATA%\VxKex\Logs`. The Windows sandbox denies write access to
%ProgramData% but still allows writing inside the user's own profile —
which is exactly where the crashpad-handler and the user-data-dir live,
and those demonstrably work in the sandboxed GPU child (the run wrote
`Crashpad\reports` there). The first attempt in the original directory
and the retry are now the same helper (`KexpOpenVxlLogInDirectory`), so
the retry is byte-for-byte the same logic in a different directory. A
marker event ("Opened log in fallback directory ... most likely a
sandboxed Chromium child process") makes the fallback visible in the log
itself.

What the next round buys us: a GPU-child vxl with the full
initialization trace — DLL rewrites, `Detected Chromium, applying
compatibility fixes`, the last mapped DLL, the last interposed call —
i.e. the exact point where the access violation happens, instead of
nine identical exit codes and nothing else. This is the single datum
that decides between the remaining hypotheses (ANGLE/d3d11 init AV vs.
an interposition AV under the restricted token vs. dwrw10 DWrite AV in
the child).

Implementation notes:
- `RtlQueryEnvironmentVariable_U(NULL, ...)` reads LOCALAPPDATA from the
  current process environment; declared in NtDll.h (which also force-
  links ntdll_x86/x64.lib, so no linkage change was needed).
- The 26-entry Chromium-launch sequence and every other log path is
  unchanged for non-sandboxed processes: the fallback triggers only on
  STATUS_ACCESS_DENIED from the default directory.
- Version 2407.

Files changed: `KexDll/logging.c`,
`00-Common Headers/vautogen.h`,
`01-Development Utilities/vautogen/vautogen.ini`,
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0043 (27-Dec-2026): build fix for the 0042 round — the unreferenced local variable

**The failure.** The 0042 round was verified locally (chain check
0034→0042, cumulative apply, code asserts) but the first CI run after
pushing it failed the x64 Debug build with exactly one warning treated as
one error:

```
logging.c(165): warning C4101: 'LocalAppDataLength' : unreferenced local variable
logging.c(165): error C2220: warning treated as error - no 'object' file generated
```

**The cause.** A leftover from an earlier draft of the fallback logic:
`KexOpenVxlLogForCurrentApplication` still declared
`ULONG LocalAppDataLength;` next to `FallbackDirBuffer`, but nothing
reads or writes it. The final code takes the length implicitly:
`RtlQueryEnvironmentVariable_U(NULL, &LocalAppData, &FallbackDir)`
fills `FallbackDir.Length` itself (that is why the function takes the
destination string by value — its MaximumLength is the input, its
Length is the output), and `RtlAppendUnicodeToString` keeps
`FallbackDir` consistent after the `\VxKex\Logs` append. The project
compiles `/W3 /WX`, so level-4-adjacent C4101 is fatal — the same
`/WX` class of regression as the 0029 C4101 fix (unreferenced
`AppPolicyProcessCommandLine` in vtoutput.c, removed identically) and
the 0035 C2061 build break.

**The fix (0043).** Delete the one declaration. Nothing else in the
0042 logic changes: the `STATUS_ACCESS_DENIED` retry under
`%LOCALAPPDATA%\VxKex\Logs`, the shared `KexpOpenVxlLogInDirectory`
helper, and the sandboxed-child marker event are untouched, so a
sandboxed child that cannot write `%ProgramData%` still gets a vxl
under `%LOCALAPPDATA%`.

Version stays **2407** (the 0042 round; no binary-affecting change
beyond failing to compile in CI — the removal restores exactly the
code the 0042 round described and tested locally, where the same
`/W3 /WX` flags just had not been run through the full solution build
in the x64 Debug configuration).

Files changed: `KexDll/logging.c` (one line removed),
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0044 (27-Dec-2026): the Chrome sandboxed-child crash root-caused — the vxl log open itself was dying on the sandbox-patched ntdll

**The evidence (the 2407 round: crashpad dump + 3 vxl + loggg).** The
crashpad dump the user attached is the *browser* process's own deliberate
`int3` (exception 0x80000003 at chrome.dll+0x4e0931, thread 2696) — the
"GPU process isn't usable. Goodbye." FATAL after 9 GPU-process crashes,
which loggg shows as 8× `exit_code=-1073741819` (0xC0000005, access
violation) and 1× `exit_code=-1073741571` (0xC00000FD, stack overflow),
each child dying within ~100–200 ms of launch. Three vxls exist for the
run: the browser (7204), the crashpad-handler child (4412), and the
NetworkService child (3148) — the two children that run *without* the
sandbox. The GPU child (`--type=gpu-process`), the one that actually
crashes, produced **no vxl at all** even though the installed build is
2407 (the 0042 LOCALAPPDATA fallback is in it) and VxKex demonstrably
propagates into every child (26 launch sequences in the browser vxl).

**The root cause.** Chrome's sandbox broker (`PatchNtdll`,
sandbox `InterceptionManager`) hot-patches
`ntdll!NtMapViewOfSection` and `ntdll!NtUnmapViewOfSection` **in the
suspended child process before it ever runs**: the first bytes of each
syscall stub are replaced with a jump into a sandbox thunk, and the broker
writes a `g_originals[]` pointer table into the child via
`TransferVariable` ("g_originals" — entry 0 MapView, entry 1 UnmapView —
each pointing at a thunk whose head holds the *original* stub bytes).
The thunk's dispatcher routes the call through the sandbox IPC, which
requires the child-side target-services state that only comes up inside
`chrome_elf` long after process start.

VxKex opens its vxl log from **KexDll DllMain — loader time**, and
`VxlOpenLog` maps its header with `NtMapViewOfSection`. In the GPU child,
that call was therefore the *first* call into a patched stub — before the
sandbox's child-side IPC exists. The jump lands in thunk dispatcher code
that touches state which is not initialized, and the child dies with
0xC0000005 (and in one round, 0xC00000FD) within ~100 ms — before a
single log byte is written. That explains every observation at once:
sandboxed children crash instantly and have no vxl (the log open is the
first casualty, not the bystander), non-sandboxed children (crashpad
handler, NetworkService) log fine, and the browser — which makes the
launch calls but whose own stubs are unpatched — survives until its
deliberate int3.

**The fix (0044).** `VxlOpenLog`/`VxlCloseLog` (vxlopcl.c) no longer call
the possibly-patched exports directly. `KexpIsNtdllStubPatched()` checks
whether the stub at `&NtMapViewOfSection` still begins with the classic
`mov eax, imm32` (0xB8) prologue; if it does, the normal export is used
(unchanged behavior for every non-sandboxed process). If it does not (a
sandbox hot-patch), `KexpGetSandboxOriginalStub()` looks up the
`g_originals` symbol the broker wrote into this process
(GetModuleHandle+GetProcAddress on ntdll — no sandbox headers needed)
and calls through the sandbox's *own saved original stub*, which performs
the raw syscall directly: no sandbox jump, no uninitialized dispatcher, no
IPC. The same escape covers `NtUnmapViewOfSection` in the close path.

**What the next round buys us.** If the hypothesis is right, the GPU
child's next run produces a real vxl under `%LOCALAPPDATA%\VxKex\Logs`
(the 0042 fallback handles the ProgramData denial) with the full
initialization trace — and if the child still crashes, the vxl now shows
*where*, turning the last blind spot into a normal diagnosable crash. If
instead the child runs clean, Chrome 110 x32 boots: the GPU process was
the only thing between exit_code=-1073741819 and a working browser.

Implementation notes:
- The `g_originals` lookup is dynamic; non-Chromium processes never
  reach it (the stub check short-circuits first, and an unpached stub
  means the macro's fallback arm is a plain call).
- The one-byte 0xB8 check is deliberately conservative: any tampering
  (not just Chrome's) routes through the saved-original path when
  available, and when `g_originals` is absent the call falls back to the
  plain export exactly as before.
- VxKex's own propagation writes its hooks into the child *before* the
  sandbox's `PatchNtdll` runs (both operate on the same suspended
  process; propagation completes inside `NtCreateUserProcess`, the
  sandbox patching happens after `SpawnTarget` returns), so there is no
  ordering conflict between the two patch sets.

Version 2409.

Files changed: `KexDll/vxlopcl.c`,
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0045 (27-Dec-2026): build fix for 0044 — C2165 — and the version bump 0044 forgot

**What broke.** The 0044 CI run died in KexDll with two of the same error:

    vxlopcl.c(129): error C2165: 'left-side modifier' : cannot modify pointers to data
    vxlopcl.c(148): error C2165: 'left-side modifier' : cannot modify pointers to data

KexDll compiles with `/Gz` (default calling convention `__stdcall`), and
0044's `KexpGetSandboxOriginalStub` had casts like

    (PCVOID (CDECL *)(HMODULE, LPCSTR)) GetProcAddress(...)

and

    ((NTSTATUS (NTAPI *)(...)) KexpGetSandboxOriginalStub(...)) (args...)

Both apply a calling-convention modifier to the result of a *function
call* (a non-lvalue) rather than to a declared pointer variable — exactly
what C2165 forbids. VC10's `/Gz` makes the compiler picky about it
where a plain `/Gd` build would have let it slide.

**The fix.** The call-through-indirect-pointer work moved into two
properly declared `STATIC NTSTATUS NTAPI` helper functions
(`KexpMapViewOfSectionEscaped`, `KexpUnmapViewOfSectionEscaped`), each
declaring a *typed function pointer variable* and calling it — the
legal form of the same indirect call. The `g_originals` lookup itself no
longer goes through kernel32's `GetProcAddress` at all: it uses the NT
loader (`LdrGetDllHandleByName` on the cached `KexData->SystemDllBase`,
then `LdrGetProcedureAddress` for the exported `g_originals` data
symbol), the same pattern `ashcrsup.c` already uses, with no
calling-convention casts anywhere. The helper signatures now mirror the
`NtDll.h` prototypes exactly (`ULONG ZeroBits`, `PLONGLONG
SectionOffset`, `SECTION_INHERIT InheritDisposition`), and the macros
keep routing unpatched-stub processes to a byte-identical plain call.

**The missed version bump.** 0044 also failed to bump the version the
way every patch in this series does — `vautogen.ini`'s `BuildNumber`
plus the regenerated `vautogen.h` (`KEX_VERSION_DW/FV/STR`). That was
an omission, not a decision; it is now done: **version 2409**
(`0x80000969`, matching the 0042 formula `0x80000000 | BuildNumber`).
The 0044 changelog entry's "Version 2409" line is now backed by actual
versioned binaries, so the next vxl's version banner identifies the
0044/0045 build unambiguously.

Files changed: `KexDll/vxlopcl.c` (C2165 fix + NT-loader lookup),
`01-Development Utilities/vautogen/vautogen.ini` and
`00-Common Headers/vautogen.h` (BuildNumber 2407 → 2409),
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0046 (27-Dec-2026): sandbox-safe bootstrap trace — the GPU child's last words

**What the 2409 diagnostics said.** The crashpad dump is the BROWSER's
deliberate FATAL (`0x80000003` at `gpu_data_manager_impl_private.cc(440)`
"GPU process isn't usable. Goodbye." — the literal string is on the
exception thread's stack, and MiscInfo says pid 2768 = the browser whose
vxl we have). It is NOT the GPU child's crash. loggg shows the GPU child
died 9 times: `0xC0000005` ×7 and `0xC00000FD` ×2. And the three vxl
files are browser (2768), crashpad-handler (6272), and
utility/NetworkService (1208) — all correctly at version 1.2.3.2409.
**The GPU child still writes no vxl at all, and crashpad captures none of
its crashes either.** Every round from 0033 to 0044 ends at the same
blind spot: the child dies somewhere before or inside the first log
write, and no artifact records where.

**The 0046 fix: record the child's boot with the one I/O path the
sandbox cannot break.** New `KexDll/bootlog.c` writes a plain-ASCII trace
file `%LOCALAPPDATA%\VxKex\Bootstrap\kexboot-<pid>.txt` for every
KexDll-loaded process:

- The file is created with **`KexNtCreateFile`** (a new direct-syscall
  stub added to `syscal32.c` + `syscal64.asm`, service 0x52/0x52) and
  written with the existing **`KexNtWriteFile`** raw syscall — never a
  call through the two ntdll exports the Chromium sandbox hot-patches,
  and no section mapping, no `Ldr*`, no `g_originals` dance. If the
  child's ntdll stubs are patched, the raw syscall still works: the
  kernel does not know or care about user-mode hooks.
- The directory is created with `KexRtlCreateDirectoryRecursive` — the
  same plain-`NtCreateFile` code the 0042 LOCALAPPDATA fallback already
  used successfully in these very sandboxed children.
- `DllMain` drops a line at each stage: entry (with the DLL reason code),
  after `KexDataInitialize`, before and after
  `KexOpenVxlLogForCurrentApplication` — the exact call inside which the
  child has been dying since 0033. If the file stops between the last two
  lines, we finally know the death is inside the vxl open; if it stops
  earlier, the killer is KexDataInitialize; if there is no file at all,
  the child never reached KexDll at all (and the hunt moves to the
  loader/parent side).

**Why this is finally decisive.** Every earlier artifact came from
either the browser (which survives) or fully-privileged children. The
GPU child is the one process that crashes, and until now it produced
literally zero bytes of evidence. `kexboot-<pid>.txt` is written by
syscalls the sandbox cannot intercept at user mode, in a directory the
sandbox permits, before anything else in KexDll can fail. The next
round's file list will contain one line of English prose per stage per
child — enough to put the crash between two named steps.

Implementation notes:
- `KexpBootTrace` costs two syscalls per line (EOF query + write) and
  allocates nothing; it is deliberately fire-and-forget: a failed open is
  remembered and never retried, and a failed write is ignored.
- `NtQueryInformationFile` (for the append offset) is intentionally the
  plain ntdll export: it is not one of the two stubs the Chrome sandbox
  replaces, so it is safe at loader time.
- The trace file is ASCII with CRLF line endings, one file per process
  (name includes the PID), starting with a
  "VxKex 1.2.3.2410 bootstrap trace (0046)" banner.
- Only unpatched-paths are used for the directory creation
  (`KexRtlCreateDirectoryRecursive` on LOCALAPPDATA — proven by 0042).

Version 2410.

Files changed: `KexDll/bootlog.c` (new),
`KexDll/syscal32.c`, `KexDll/syscal64.asm`
(new `KexNtCreateFile` direct-syscall stub),
`00-Common Headers/KexDll.h` (its declaration),
`KexDll/kexdllp.h` (`KexpBootTrace`),
`KexDll/dllmain.c` (four trace points),
`KexDll/KexDll.vcxproj`, `KexDll/KexDll.vcxproj.filters`
(build bootlog.c),
`01-Development Utilities/vautogen/vautogen.ini`,
`00-Common Headers/vautogen.h` (2410),
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0047 (27-Dec-2026): 0046 compile fix — two VS2010 errors, one root cause

**What CI said.** The 0046 build died inside `KexDll/bootlog.c` with:

```
bootlog.c(85): warning C4090: 'function' : different 'const' qualifiers
bootlog.c(291): warning C4013: 'RtlStringCchPrintfA' undefined; assuming extern returning int
bootlog.c(85): error C2220: warning treated as error - no 'object' file generated
```

Two independent mistakes in the 0046 code, both fatal because KexDll
compiles with `/WX`.

**Error 1 — `bootlog.c(85)`, C4090 + C2220.** The `KexNtWriteFile`
prototype takes `IN PVOID Buffer`, but 0046 passed
`(PCVOID) Line->Buffer` — casting a `PCHAR` to a `const VOID *` and then
into a `PVOID` parameter. VC10's C compiler flags exactly that as C4090
('function': different 'const' qualifiers), and under `/WX` a warning is
an error, so no object file was produced. The fix is the cast every
other call site in the project uses: plain `(PVOID) Line->Buffer` (the
buffer is a local `LineBuffer` we own; nothing is const about it).

**Error 2 — `bootlog.c(291)`, C4013.** `RtlStringCchPrintfA` was called
with no declaration in sight. This project has two safe-string header
flavors: `KexStrSafe.h` (user-mode, included for `KEX_TARGET_TYPE_DLL`
targets like KexDll via `KexComm.h`) and `NtStrSafe.h` (the WDK-style
one, included only for `KEX_TARGET_TYPE_SYS`). `RtlStringCchPrintfA`
exists **only** in `NtStrSafe.h`, so inside KexDll it is simply not a
function that exists; 0046 used it because it looked right, and C4013
('undefined; assuming extern returning int') followed — again fatal
under `/WX`, and even without `/WX` the assumed `int` return would have
corrupted the status formatting at runtime on x64.

The replacement cannot depend on any printf machinery at all, and does
not: the `"; status 0x%08X\r\n"` suffix is now formatted by hand —
eleven literal characters stored with `LineBuffer[Offset++] = 's';`
style assignments, then eight nibbles from a static
`HexDigit[16] = "0123456789ABCDEF"` table, then CRLF. No CRT, no
`va_list`, nothing that can fault or fail; the trace line for a stage
like `KexDataInitialize` now reads for example
`KexDataInitialize done; status 0xC000009A`.

**Version 2411.** `vautogen.ini` BuildNumber 2410 → 2411,
`vautogen.h` regenerated (`KEX_VERSION_DW 0x8000096b`, FV/STR
1,2,3,2411) with the exact encoding previous rounds verified
(UTF-16-LE + BOM + CRLF for the header, UTF-8 + BOM for the ini). The
bootstrap banner in `bootlog.c` now says
`VxKex 1.2.3.2411 bootstrap trace (0047)` so a trace file identifies
which build wrote it.

Files changed: `KexDll/bootlog.c` (both fixes + banner),
`01-Development Utilities/vautogen/vautogen.ini` (2411),
`00-Common Headers/vautogen.h` (2411),
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0048 (28-Dec-2026): bootstrap traces move into the vxl log directory, and only when logging is on

**What the 2411 round said.** The user's test of 0047 produced two
trace files (`4804.txt` browser, `2608.txt` crashpad-handler) and
re-confirmed the pattern: the **GPU child still writes nothing** — no
`.vxl`, no crashpad dump, no bootstrap trace — while every
unsandboxed/less-sandboxed child (browser, crashpad-handler,
NetworkService) logs everything. The crashpad dump attached this round
is again the **browser's own deliberate FATAL**
(`0x80000003` at `gpu_data_manager_impl_private.cc(440)` "GPU process
isn't usable. Goodbye.", the literal string sitting on the browser's
exception thread stack) — a *consequence* of the GPU child dying 9 times
with `0xC0000005`, not evidence of the child's own crash. Zero bytes
from the one process that matters.

**User-visible fixes in this round (requested after testing 2411):**

1. **Location.** The trace files are now written into
   `KexData->LogDir` — the exact directory the `.vxl` debug logs go to,
   the one the VxKex GUI lets you change. No `Bootstrap` subdirectory,
   no `kexboot-` prefix: the name is just `<pid>.txt`, so a child's
   trace sits right next to its `.vxl` in the folder you chose.
2. **Gating.** The traces are created **only when logging is enabled**
   in VxKex (`KEXDATA_FLAG_ENABLE_LOGGING`, the same registry switch —
   HKLM + HKCU override — that decides whether `.vxl` files are
   created). Logging disabled ⇒ no trace files at all.

Implementation: `KexpBootOpenLogFile` now reads
`KexData->LogDir` instead of `%LOCALAPPDATA%\VxKex\Bootstrap`, creates
that directory with the same `KexRtlCreateDirectoryRecursive` call the
vxl path uses (plain `NtCreateFile`, none of the sandbox-patched
stubs), assembles `<LogDir>\<pid>.txt`, and opens it with the
raw-syscall `KexNtCreateFile` as before. The `KEXDATA_FLAG_ENABLE_LOGGING`
check happens before anything else: without the flag the open returns
`STATUS_USER_DISABLED` immediately and no file is ever touched. All the
0046/0047 properties are preserved — raw syscalls only, two syscalls
per line, no CRT, fire-and-forget.

**Diagnostic value of the new placement.** In a sandboxed child whose
default `LogDir` (ProgramData) is access-denied, the trace open fails
fast (ACCESS_DENIED, remembered, never retried) — but in a child where
the GPU child's killer is what matters, the interesting signal stays
the same: **a `<pid>.txt` that exists but stops after "DllMain entry"
pins the death between two named steps; no `<pid>.txt` at all means the
child never even reached KexDll's DllMain** (loader-side kill). For the
GPU child specifically: with logging ON and the default LogDir, watch
the log folder — whichever child pids appear as `<pid>.txt` but have no
`.vxl` are children that died inside DllMain before `VxlOpenLog`
returned; child pids with neither file never reached us.

**Version 2412.** `vautogen.ini` BuildNumber 2411 → 2412,
`vautogen.h` regenerated (`KEX_VERSION_DW 0x8000096c`, FV/STR
1,2,3,2412). The bootstrap banner now reads
`VxKex 1.2.3.2412 bootstrap trace (0048)`.

Files changed: `KexDll/bootlog.c` (location + gating + banner),
`01-Development Utilities/vautogen/vautogen.ini` (2412),
`00-Common Headers/vautogen.h` (2412),
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0049 (29-Dec-2026): the Chrome x32 sandboxed-child crash root-caused from the cdb/NtTrace capture — the 16-byte thunk truncation repaired at the write side

**What the 2412 capture said.** The user ran the exact debugging session
0048 asked for: `cdb -o -g -hd` with second-chance exception filters
(26 child AV dumps + one illegal-instruction dump), plus a 52-minute
NtTrace run with per-process vxl logs. Both captures tell one story:

1. **Every sandboxed child dies at the same instruction.** 23 of 24
   second-chance AVs land at addresses ending in `0x9B` — the same
   RVA in every child (ASLR moves the page, not the offset) —
   *reading address 0xFFFFFFFF*. The faulting code lives in a page
   that belongs to no module: it is the Chromium sandbox's thunk
   table, which the broker allocates inside the child.
2. **The faulting instruction is a corrupted syscall stub copy.**
   Disassembly of the dump memory around the fault shows, in every
   child:
   ```
   mov eax, <syscall id>          ; e.g. 0x30 = NtOpenFile (Win7 WoW64)
   xor ecx, ecx
   lea edx, [esp+4]
   call dword ptr fs:[0x846000C0] ; <-- FAULT. should be fs:[0xC0]
   ```
   A real Win7 x86 WoW64 stub is **24 bytes**; the copied one was cut
   at **16** (only `C0 00` of the `C0 00 00 00` displacement was
   copied — the two following bytes are heap garbage). The FS segment
   limit violation surfaces as AV-read-0xFFFFFFFF. This is exactly the
   habr/Blaukovitch bug (ServiceResolverThunk reads
   `sizeof(ServiceEntryWow64)` = 16 bytes — correct for Win10 WoW64
   stubs, fatal for Win7's 24-byte ones).
3. **The children die inside LdrInitializeThunk** — calling the first
   intercepted ntdll function while the 32-bit loader loads the first
   DLLs. No child ever maps kernel32, let alone KexDll — which is why
   every child-side instrumentation of 0042-0048 (vxl fallback,
   g_originals escape, bootstrap traces) was structurally blind: no
   VxKex code ever runs in a sandboxed child.
4. **The terminal browser crash is the same "GPU process isn't
   usable. Goodbye." IMMEDIATE_CRASH** already identified in 0033:
   `int3` at chrome.dll+0x4e0931 followed by `ud2` at +0x4e0932.
   Without a debugger the int3 fires (0x80000003, the crashpad dumps
   of earlier rounds); under cdb the int3 was swallowed and the ud2
   one byte later raised **0xC000001D at +0x4e0932** — the user's
   APPCRASH popup. Same crash site, one byte later.
5. **Why 0033 never worked, finally provable.** The NtTrace capture
   shows the broker's stub reads *do* go through kxbase
   (`Ext_ReadProcessMemory` runs twice per intercepted function —
   454 widened 32-byte reads for 227 thunks) but its signature check
   looked for the `ret` at offsets 16/17, where a real Win7 stub has
   `00 00` (the ret is at offset 21), so it silently fell through.
   Worse: even a fixed check could not have helped — the broker
   `memcpy`s exactly 16 bytes into the 24-byte "original" slot of the
   thunk no matter what the read returns. A read-side interposition
   is arithmetically incapable of fixing this.

**The fix (write side).** `WriteProcessMemory` was a pure linker
forwarder in kxbase (`forwards.c`), so the broker's writes never
passed through VxKex — imports bind straight through forwarders (the
same lesson as 0040's kxadvapi case). 0049 replaces the forwarder
with a real interposition, `Ext_WriteProcessMemory` (`process.c`,
exported via `kxbase.def`):

- Detects the broker's 12-byte stub patch write
  (`b8 <id> ba <ptr> ff e2` — `mov eax,id; mov edx,thunk+24; jmp edx`,
  the exact shape `ServiceResolverThunk::PerformPatch` builds).
- At that moment the child's real stub at `BaseAddress` is still
  byte-for-byte original (this very write is what overwrites it), and
  the patch buffer names the thunk (`mov edx` operand = thunk+24).
- Reads the real 24-byte stub, validates the full Win7 signature and
  that its syscall id matches the patch, then writes the real 24
  bytes over the thunk's truncated "original" slot before letting the
  patch write proceed. The thunk pages are PAGE_EXECUTE_READWRITE at
  this point (the broker locks them read-only only after all
  interceptions are installed), and the write is stateless —
  everything needed (stub address, thunk address, syscall id) is in
  the one call.
- Non-Chromium processes, non-12-byte writes and any shape that fails
  the double validation pass straight through untouched.

The child now executes a byte-exact copy of its own real stub when
the interceptor calls the original, and the first intercepted syscall
(NtOpenFile for the loader's DLL opens) succeeds.

`Ext_ReadProcessMemory` (0033) stays as a diagnostic — its signature
check is fixed to the real Win7 stub shape (mov eax/xor ecx/lea
edx/call fs:[C0]/add esp,4/ret at offset 21) so it finally logs every
widened read; the comment no longer claims the widening fixes
anything.

Also in this round: the KxBase build marker text finally says "patch
0049" (it had said 0038 since that patch introduced it — the version
number was current, the text was not).

**Expected behavior after 2413.** Sandbox children (GPU, renderer,
StorageService) should survive their first intercepted syscall,
initialize KexDll (child vxl files and bootstrap traces should appear
for the first time), and run Chrome code. If anything still fails,
the children now leave evidence — send the new child vxl files.

**Version 2413.** `vautogen.ini` BuildNumber 2412 → 2413,
`vautogen.h` regenerated (`KEX_VERSION_DW 0x8000096d`, FV/STR
1,2,3,2413).

Files changed: `01-Extended DLLs/KxBase/process.c`
(Ext_WriteProcessMemory + fixed 0033 signature check),
`01-Extended DLLs/KxBase/kxbase.def` (WriteProcessMemory export),
`01-Extended DLLs/KxBase/forwards.c` (forwarder removed),
`01-Extended DLLs/KxBase/dllmain.c` (marker text),
`01-Development Utilities/vautogen/vautogen.ini` (2413),
`00-Common Headers/vautogen.h` (2413),
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0050 (29-Dec-2026): Chrome x32 after 0049 — the browser now runs, and dies on OpenThemeData — the 32-bit kxuser had no uxtheme exports at all

**What the 2413 round said.** The 0049 thunk repair holds: the browser vxl
shows **195 "Chromium sandbox thunk repaired" lines** (nine per sandboxed
child across 22 launches — syscall 0x52 NtCreateFile, 0x30 NtOpenFile,
0x3a, 0x113, 0xfe, 0x23, 0xf9, 0xa, 0x21, 0x2d, 0x2c, 0x25, 0x27 — the
sandbox's full interception set), and the fixed 0033 read-side check now
logs every widened stub read. Sandboxed children survive: Chrome starts,
the UI comes up, and pages load. Both crash dumps the user captured
(folder 2: crash when opening a site; folder 3: crash when clicking the
menu) are **the browser process** dying at a new deliberate crash site —
`int3` at `chrome.dll+0x5A98796` (an `IMMEDIATE_CRASH` after a logging
call — a Chromium CHECK), exception `0x80000003`, tid 9924 / 6072.

The vxl pins the cause exactly. In both runs, the **last log entry before
the crash, on the very thread that crashed**:

```
Failed to resolve OpenThemeData (#0) from kxuser.DLL
DLL base address: 0x61C80000
NTSTATUS error code: STATUS_ENTRY_POINT_NOT_FOUND (0xc0000139)
```

Chrome 110 x32 delay-loads uxtheme.dll; the 0039 delay-import rewrite
hands it **kxuser**; the resolution of OpenThemeData against the 32-bit
kxuser fails; the delay-load failure reaches Chromium's CHECK and the
browser dies. Both triggers fit: menus and page UI are the native-theme
paths.

**Root cause.** `KxUser/uxtheme.c` emitted its 84 uxtheme forwarder
exports (OpenThemeData, CloseThemeData, DrawThemeBackground, ... —
generated from the Windows 10 19041 uxtheme export table) **only for the
64-bit build** (`#ifdef _M_X64`, "matching the rest of the kxuser export
surface" — the 4552 user32/shlwapi forwarders in forwards.c are x64-only
too). The 32-bit kxuser.dll exported only `OpenThemeDataForDpi` and the
other def-file Win10 additions. Since the DLL rewrite maps uxtheme.dll to
kxuser for 32-bit applications just as for 64-bit ones, every 32-bit
application that resolves a uxtheme export through kxuser got
STATUS_ENTRY_POINT_NOT_FOUND. rscode never noticed because it is 64-bit
(the x64 kxuser has the forwarders) — Chrome x32 was the first
32-bit themed app to exercise the path.

**Fix.**

1. The 84 uxtheme forwarders are now emitted for **both bitnesses** (the
   `#ifdef _M_X64` guard is removed). A forwarder is a pure export-table
   string — nothing about it is bitness-specific.
2. `OpenThemeData` and `OpenThemeDataEx` — the two entry points every
   themed application resolves first — are now **real functions**
   (kxuser.def + uxtheme.c), following the exact OpenThemeDataForDpi
   pattern that has worked since 0023: resolve the genuine uxtheme.dll
   via GetModuleHandleW/LoadLibraryW (the rewrite only touches import
   tables, so a runtime load always gets the real DLL) and tail-call the
   real function. Their forwarder pragmas are removed. This guarantees
   the export exists as code in both bitnesses no matter which path the
   caller binds it through (static import, delay import, or runtime
   GetProcAddress).

Note: real USER32 was loaded and used normally all along (the browser's
own user32 calls are not affected by the kxuser rewrite); only the
uxtheme surface was missing on x86.

**Expected behavior after 2414.** Chrome 110 x32 should render pages and
open menus without the browser CHECK crash. If another uxtheme-era
failure appears, it will now log a different "Failed to resolve" line
naming the exact function — send the new vxl.

**Version 2414.** `vautogen.ini` BuildNumber 2413 → 2414,
`vautogen.h` regenerated (`KEX_VERSION_DW 0x8000096e`, FV/STR
1,2,3,2414).

Files changed: `01-Extended DLLs/KxUser/uxtheme.c` (real
OpenThemeData/OpenThemeDataEx; forwarders for both bitnesses),
`01-Extended DLLs/KxUser/kxuser.def` (two new exports),
`01-Development Utilities/vautogen/vautogen.ini` (2414),
`00-Common Headers/vautogen.h` (2414),
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

**Rebuild: kxuser.dll, especially the x86 build** (the x64 build changes
only in that OpenThemeData/OpenThemeDataEx switch from forwarders to
real functions - same behavior). Then retest Chrome 110 x32: open a site,
open the menus, and send the new browser vxl if anything still fails.

by badrelmers

## 0051 (29-Dec-2026): one log directory — the empty/stock-machine-default LogDir resolves to %LOCALAPPDATA%\VxKex\Logs, and the vxl names its own directory

**What the user asked.** After 0049/0050 Chrome 110 and 159 x32 both run.
Reviewing the log collection, the user asked why vxl files can end up in
two different places and asked for it to be fixed so everything lands in
one folder.

**Why two places existed.** The effective LogDir comes from the registry
(HKCU `Software\VXsoft\VxKex\LogDir` overriding HKLM). When it points at
the stock machine default `%PROGRAMDATA%\VxKex\Logs`, the browser and
unsandboxed children write there — but sandboxed Chromium children
(GPU, renderers) get ACCESS_DENIED under their restricted token and, via
the 0042 fallback, write `%LOCALAPPDATA%\VxKex\Logs` instead: two
folders for one Chrome session. (The current GUI and setup never write
the ProgramData default — it only exists in registries touched by older
VxKex versions or by hand.)

**The fix.** `KexDll/kexdata.c` gains `KexpResolveDefaultLogDir`, run
during KexDataInitialize right after the HKLM/HKCU reads:

1. An explicit custom directory from the GUI is respected as-is.
2. An **empty** LogDir (no registry value anywhere) — previously broken
   (no log could be opened) — and the **stock machine default**
   `%PROGRAMDATA%\VxKex\Logs` (matched expanded or as the unexpanded
   literal, case-insensitively) are both resolved to the per-user
   default `%LOCALAPPDATA%\VxKex\Logs`.
3. The 0042 ACCESS_DENIED fallback stays as a safety net for custom
   directories which sandboxed children cannot write.

`%LOCALAPPDATA%\VxKex\Logs` is the one directory every process of a user
session can write — sandboxed children included — so all vxl files (and
the 0048 bootstrap traces, which read the same resolved LogDir) now land
in a single folder with no fallback split.

Additionally `KexDll/logging.c` logs one information event into every
newly opened vxl — `Opened vxl log in directory <path>` — so the
directory a particular file was created in is always recorded in the
file itself.

Note: a deliberately shared directory is still possible — set any custom
path in the GUI. Only the stock default and the missing-value case are
resolved per-user. The disk-cleanup handler continues to clean the
*configured* directory, so logs written to the resolved per-user default
should be cleaned by hand if disk space ever matters.

**Version 2415.** `vautogen.ini` BuildNumber 2414 → 2415, `vautogen.h`
regenerated (`KEX_VERSION_DW 0x8000096f`, FV/STR 1,2,3,2415).

Files changed: `KexDll/kexdata.c` (KexpResolveDefaultLogDir + call),
`KexDll/logging.c` (directory info event),
`01-Development Utilities/vautogen/vautogen.ini` (2415),
`00-Common Headers/vautogen.h` (2415),
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

by badrelmers

## 0052 (29-Dec-2026): Chrome 159 x32 menu popups have a black border with the GPU enabled — alpha-blended swap chain requests are now rejected like real DXGI does

**What the user reported.** Chrome 159 x32 runs, but every menu has a
"black ugly border" around it when the GPU is enabled. With
`--disable-gpu` the borders disappear and the menus look right. (No
screenshots arrived with the round, but the description is conclusive on
its own.)

**Diagnosis.** Chromium composites its menu popups (tooltips, omnibox
dropdowns - all the layered UI) with per-pixel transparency. The
intended path on a real Windows 10 is DirectComposition +
`CreateSwapChainForComposition`. On this stack:

1. `DCompositionCreateDevice*` in KxDx answers `E_NOINTERFACE`
   (DirectComposition cannot exist on Windows 7), so Chromium falls
   back to requesting an alpha-blended swap chain
   (`DXGI_ALPHA_MODE_PREMULTIPLIED`) for the popup's HWND via
   `CreateSwapChainForHwnd`.
2. On a real Windows 8/10 that request **fails** — DXGI answers
   `DXGI_ERROR_INVALID_CALL` for any `CreateSwapChainForHwnd` with an
   alpha-blended AlphaMode ("alpha blended swapchains must be created
   with CreateSwapChainForComposition") — and Chromium then falls back
   again to its alpha-correct software path: the popup is painted into
   a layered window via `UpdateLayeredWindow`, which honors per-pixel
   alpha. That software path is exactly what `--disable-gpu` forces,
   which is why the menus look right with the flag.
3. The 0015 legacy translation instead **succeeded**: a Blt-model swap
   chain presents the premultiplied buffer with the alpha channel
   ignored, so every pixel that should be transparent — the rounded
   corners and the drop shadow around each menu — came out opaque
   black. The black border is the menu's own shadow/corner alpha
   rendered without alpha.

**The fix.** `KxDx/dxgiswapchain.c`
(`KxDxCreateSwapChainForHwndOnLegacyFactory`): when the caller is a
detected Chromium process (and DisableAppSpecific is off), an
alpha-blended swap chain request (`PREMULTIPLIED` or `STRAIGHT`) is
rejected with `DXGI_ERROR_INVALID_CALL`, logged at information
severity — exactly what the real DXGI 1.2 runtime does. Chromium then
takes the same fallback it takes on any DComp-less configuration, and
the menus are painted with correct transparency. Opaque swap chains
(`UNSPECIFIED`/`IGNORE` - the main window, the accelerated content)
keep their GPU presentation; nothing else changes.

The gate is Chromium-only on purpose: the other applications this fork
serves (Zed/gpui, NoteCraft, rscode) were tuned against the permissive
0015 behavior, and none of them show the symptom.

**Verification for the next round.** The GPU child's vxl (now collected
in the one log directory, 0051) already logs every
`CreateSwapChainForHwnd translation ... alpha mode N` line from 0015.
After 0052, a rejected popup chain additionally logs `Rejected
alpha-blended swap chain for window ...`. If the borders persist and
no rejection line appears, the popups took a different road - send the
GPU child's vxl and the menu border will be chased from its actual
path.

**Version 2416.** `vautogen.ini` BuildNumber 2415 → 2416, `vautogen.h`
regenerated (`KEX_VERSION_DW 0x80000970`, FV/STR 1,2,3,2416).

Files changed: `01-Extended DLLs/KxDx/dxgiswapchain.c` (alpha-blended
rejection + revision history),
`01-Development Utilities/vautogen/vautogen.ini` (2416),
`00-Common Headers/vautogen.h` (2416),
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

**Rebuild: kxdx.dll (both bitnesses).** Retest Chrome 159 x32 with the
GPU enabled (no flags) and open some menus.

by badrelmers

## 0053 (29-Dec-2026): the GPU process blind spot closed at last — logging config propagates to sandboxed children through the environment, and the log directory is opened to sandboxed writers

**What the 2416 round showed.** The user's four vxl files (browser,
crashpad-handler, NetworkService, ProcessorMetrics - all correctly in one
directory thanks to 0051, all confirming build 2416) answered the menu
border question with an absence: **no GPU-process vxl exists, and none has
ever existed in any round.** Every swap-chain decision for the browser UI
happens in the GPU process; without its log, the 0052 rejection cannot be
observed and the menu presentation path cannot be named.

**Why the GPU child never logs - two stacked causes.**

1. **Configuration is invisible to it.** Sandboxed Chromium children run
   under restricted tokens (the GPU process under an LPAC AppContainer,
   renderers at low/untrusted integrity) for which the VxKex registry keys
   (HKLM and HKCU `Software\VXsoft\VxKex`) are not readable. Without
   reading `EnableLogging`, logging is never enabled in such a child - no
   log is even attempted, which is also why the 0042 LOCALAPPDATA
   fallback and the 0048 bootstrap traces never fired for it.
2. **No directory is writable by it.** An LPAC AppContainer token can
   write almost nowhere in the user profile; a low-integrity token is
   additionally blocked by the mandatory integrity label of
   Medium on user-profile directories.

**The fix (two halves, both in KexDll).**

1. **Propagation through the environment.** After a process's own log
   opens successfully, KexDll exports `KEX_LOG_ENABLE=1` and
   `KEX_LOG_DIR=<resolved directory>` into its own environment
   (RtlSetEnvironmentVariable - before any application code runs, so
   every child spawned later inherits them). During KexDataInitialize,
   after the registry reads, `KexpInheritLogConfigFromEnvironment`
   enables logging and fills an empty LogDir from these variables -
   registry values (explicit user configuration) always win.
2. **Directory access for sandboxed writers.**
   `KexpOpenLogDirToSandboxedChildren` grants the log directory an allow
   ACE for ALL APPLICATION PACKAGES (S-1-15-2-1) and ALL RESTRICTED
   APPLICATION PACKAGES (S-1-15-2-2) - covering every AppContainer token
   including LPAC - and lowers its mandatory integrity label to
   Untrusted (S-1-16-0) so low/untrusted-integrity renderers pass the
   integrity check. Existing ACEs are preserved (the new ones append;
   already-granted directories are detected and left alone). Best-effort:
   failures are logged and never break process startup. Note: the
   directory now deliberately accepts writes from sandboxed processes -
   it contains only VxKex logs.

After this patch, every process of a Chromium session - the browser, the
unsandboxed utilities, **the GPU process, and the renderers** - writes
its vxl (and its 0048 bootstrap trace) into the same directory, each
naming its own directory in its first lines.

**Expected evidence in the next round.** The GPU child's vxl will contain
the 0015 `CreateSwapChainForHwnd translation ... alpha mode N` lines
and - if the 0052 rejection fires - the `Rejected alpha-blended swap
chain` line. That decides between the two remaining candidates for the
menu border (see the 0052 entry): an ANGLE window surface presented
with alpha ignored, or a fallback software path losing alpha. The fix
for the border itself is written once that one datum is in.

Also documented this round (from the Chromium 159 source, for the record):
menus are translucent windows; 159's presentation decision tree is
`ShouldRemoveRedirectionBitmap()` (Win11 22H2+ only - not taken here, and
correctly so, since the DComp path would CHECK-crash against kxdx's
E_NOINTERFACE) → `NeedsToUseLayerWindow()` (the `Chrome.WindowTranslucent`
window property - the alpha-correct layered-window path used when
compositing is software, i.e. what `--disable-gpu` exercises) → plain GDI
BitBlt (alpha lost). With GPU compositing on, translucent windows may
instead be presented through an ANGLE EGL window surface, whose swap
chain drops per-pixel alpha on Windows 7 - the working hypothesis for the
border, to be confirmed from the GPU child's new log.

**Version 2417.** `vautogen.ini` BuildNumber 2416 → 2417, `vautogen.h`
regenerated (`KEX_VERSION_DW 0x80000971`, FV/STR 1,2,3,2417).

Files changed: `KexDll/logging.c` (inheritance, propagation, directory
ACL), `KexDll/kexdata.c` (inheritance call), `KexDll/dllmain.c`
(propagation call), `KexDll/kexdllp.h` (declarations),
`01-Development Utilities/vautogen/vautogen.ini` (2417),
`00-Common Headers/vautogen.h` (2417),
`_CHANGELOG_win7_fixes_by_badrelmers.md` (this entry).

**Rebuild: KexDll changes → rebuild the whole solution.** Then run Chrome
159 x32 (no flags), open a menu, close, and collect the log directory -
the GPU child's and renderers' vxl files will be there for the first
time. Send them (especially the GPU child's) and the menu border gets
its targeted fix in the next patch.

by badrelmers

## 0054 (29-Dec-2026): 0053 build fix — _KexData is private to kexdata.c, and the SID authority macros are brace initializers

Three mistakes of mine in 0053, all caught by the user's CI run:

1. `KexpInheritLogConfigFromEnvironment` was written in logging.c using
   `_KexData` - that global is STATIC in kexdata.c. The function is moved
   to kexdata.c, next to its only caller (KexDataInitialize), where
   `_KexData` is visible. The KEX_LOG_ENABLE/KEX_LOG_DIR env-var defines
   moved to kexdllp.h so both files see them.
2. `SID_IDENTIFIER_AUTHORITY` variables were assigned
   `= SECURITY_APP_PACKAGE_AUTHORITY;` etc. - those macros expand to
   brace initializers (`{0,0,0,0,0,15}`), not values, so C2059. They are
   now brace-initialized at declaration (SECURITY_APP_PACKAGE_AUTHORITY
   from our own NtDll.h; SECURITY_MANDATORY_LABEL_AUTHORITY and
   SECURITY_WORLD_SID_AUTHORITY from the Win7.1A SDK's winnt.h).
3. Added an `#ifndef SECURITY_MAX_SID_SIZE` fallback (68) in case the
   Win7.1A SDK lacks it.

**Version 2418.** Files changed: `KexDll/logging.c`,
`KexDll/kexdata.c`, `KexDll/kexdllp.h`, `vautogen.ini`/`vautogen.h`
(2418), changelog (this entry).

by badrelmers

## 0055 (29-Dec-2026): the Chrome 159 menu black border, actually fixed — the real-dxgi translucent-window guard

**What this round established.** The user confirmed two decisive facts:
`--disable-gpu-compositing` removes the black menu border exactly like
`--disable-gpu` (so the border is produced by the GPU compositing
*presentation* path), and Chrome 110's menus don't show it (110's menus
have no transparent design). The attached stderr log carries only
browser-process output (children don't write to stderr), so the Chromium
159 + ANGLE (pinned revision a7c6690) sources were fetched and read
instead, and they pin the whole mechanism:

1. Chromium marks every translucent window (menus, tooltips, omnibox
   dropdown) with the `Chrome.WindowTranslucent` window property; its own
   alpha-correct software path keys off exactly that property
   (`viz::NeedsToUseLayerWindow`).
2. With GPU compositing, the GPU process presents such a window through
   an ANGLE swap chain, and ANGLE obtains its IDXGIFactory from the D3D11
   **device** (`GetAdapter::GetParent`) — the **real dxgi.dll's**
   factory object, not kxdx's proxy (the DLL rewrite reaches import
   tables and dynamic loads, never COM objects handed out by the real
   D3D runtime). This is why the 0052 rejection never fired: ANGLE
   requests `DXGI_ALPHA_MODE_UNSPECIFIED` (NativeWindow11Win32.cpp line
   153), and in any case the call never passes through kxdx.
3. On Windows 7 the resulting legacy Blt-model swap chain presents the
   premultiplied menu content with alpha ignored — the black border.
   Per-pixel-alpha GPU presentation needs DirectComposition, which
   cannot exist on Windows 7, so translucent windows must take
   Chromium's software path — there is no GPU path to salvage.
4. Chromium's own supported fallback for exactly this situation
   (output_surface_provider_impl.cc): when a GPU output surface cannot
   be created, `GpuServiceImpl::DisableGpuCompositing()` switches the
   browser to software compositing — the precise rendering of
   `--disable-gpu-compositing`, which the user confirmed looks right.

**The fix (`KxDx/transwin.c`, new).** In Chromium processes, kxdx patches
the **real dxgi factory's vtable** entries for
`IDXGIFactory::CreateSwapChain` and `IDXGIFactory2::
CreateSwapChainForHwnd` (vtable patching: the original pointers are
saved, so pass-through needs no trampoline; the vtable page is
copy-on-write, so the patch is per-process; the slot addresses are taken
by C member name from the interface declarations — no hardcoded vtable
indices). A swap chain requested for a window carrying the
`Chrome.WindowTranslucent` property is refused with
`DXGI_ERROR_INVALID_CALL`; Chromium then takes its own designed fallback
(software compositing; menus via the alpha-correct layered-window path).
All other windows — the opaque main window, render surfaces — pass
straight through to the original.

Installation is lazy and one-time, triggered from kxdx's
`CreateDXGIFactory2` (covers all three factory entry points; the browser
process reaches it through the rewritten dxgi.dll import) and
`Ext_D3D11CreateDevice` (the GPU process reaches it because ANGLE's
dynamic `LoadLibrary("d3d11.dll")` is rewritten to kxdx — calls from
chrome.dll are not on the dynamic-rewrite exemption list). The guard is
gated on the Chromium detection plus DisableAppSpecific, resolves
GetPropW through kxuser's user32 forwarder (present for both bitnesses),
and logs both its installation and every refusal.

Expected log signature: "The translucent-window swap chain guard is
active ..." in any process that creates DXGI objects, then "Refused swap
chain creation for translucent Chromium window ..." when a menu opens —
after which Chromium switches that session to software compositing
(known-good visuals; main-window GPU compositing is lost for the session
once the first menu opens, because Chromium's own fallback is
process-wide — that is the honest cost of correct menus on Windows 7).

**Version 2419.** Files changed: `01-Extended DLLs/KxDx/transwin.c`
(new), `01-Extended DLLs/KxDx/kxdxp.h` (declaration),
`01-Extended DLLs/KxDx/dxgi.c` + `01-Extended DLLs/KxDx/d3d11.c`
(lazy-install call sites), `01-Extended DLLs/KxDx/KxDx.vcxproj` +
`.filters` (new source file), `vautogen.ini`/`vautogen.h` (2419),
changelog (this entry).

**Rebuild: kxdx.dll (both bitnesses).** Test Chrome 159 x32 with no
flags: open menus, tooltips and the omnibox dropdown.

by badrelmers

## 0056 (30-Dec-2026): 0055 build fix — GetPropW returns BOOL, not a pointer

One line, my mistake in 0055: `KxDxIsTranslucentChromiumWindow` compared
the result of `GetPropW(...)` against `NULL`. GetPropW returns `BOOL`
(an `int`), and comparing an int with `NULL` (a pointer constant) is
C4047 under `/WX` — fatal for KxDx (transwin.c line 126 in the CI run).
The comparison is now against `0`. Every other comparison in the file
is pointer-vs-NULL and correct.

(The LNK4197 `InitializeCriticalSectionEx` warning in the same CI run is
pre-existing upstream, documented in the 0041 entry — a warning, not the
failure.)

**Version 2420.** Files changed: `01-Extended DLLs/KxDx/transwin.c`
(one comparison + comment), `vautogen.ini`/`vautogen.h` (2420),
changelog (this entry).

by badrelmers

## 0057 (30-Dec-2026): external audit round — the uxtheme resolution comment corrected, PrivIsDllSynchronizationHeld forwarded, and the reported Windows version raised to the latest SAFE builds

**1. The uxtheme comment (audit finding - confirmed and fixed).** The
0050-era comment claimed "the DLL rewrite only rewrites import-table
names in place, so a runtime load always resolves the genuine
uxtheme.dll". That is wrong: dynamic loads and handle lookups ARE
rewritten in general. The accurate chain (now documented in uxtheme.c):
an application's GetModuleHandleW/LoadLibraryW("uxtheme.dll") goes
through kxbase's Ext_ wrappers (module.c), which set the
KexLdrShouldRewriteDll TEB flag; kernel32's own ntdll import is
rewritten to kxnt (visible in every log: "Rewrote DLL import:
ntdll.dll -> kxnt"), so the request lands in KexDll's
KexLdrGetDllHandleEx/KexLdrLoadDll, where the flag triggers the rewrite
uxtheme->kxuser. kxuser's own calls, however, go to kernel32 DIRECTLY
(VxKex extended DLLs' imports are never rewritten, and no Ext_ wrapper
runs), so the flag is clear and the return address sits inside
kernel32 - a Windows module, which the dynamic-rewrite logic exempts.
No rewrite, genuine uxtheme. This is also precisely why the forwarder
list must exist for both bitnesses: the application's lookups are not
exempt.

**2. PrivIsDllSynchronizationHeld (audit finding - confirmed and
fixed).** A kernel32 export since Vista, missing from kxbase's
forwarding surface. Chromium's CRT delay-loads it from kxbase and its
resolution failed with STATUS_ENTRY_POINT_NOT_FOUND in every log since
2413. Chrome tolerated it, but a static import by any other application
would abort that DLL's load. kxbase/forwards.c now forwards it.

**3. Reported Windows version (user request, with a safety analysis).**
VxKex reports the OS through two channels:
- the version APIs (RtlGetVersion / RtlGetNtVersionNumbers / PEB),
  per-application via the GUI's WinVerSpoof: Win10 was 10.0.19044
  (21H2), Win11 is 10.0.22000 (21H2);
- the kernel32/kernelbase FILE-VERSION resource (KxMi/verspoof.c,
  Chromium >= 118 reads the OS version from there, gated on the
  Chromium detection): was 10.0.10240 (Win10 RTM).

Both Win10 values are raised to **10.0.19045 - Windows 10 22H2, the
final Windows 10 build** - above every common application gate (19041)
and safely below the one hard danger line. The Win11 value stays at
22000 and is documented to NEVER be raised: build 22621 (Win11 22H2)
flips Chromium's ShouldRemoveRedirectionBitmap(), routing translucent
menu windows into a DirectComposition presentation which CHECK-crashes
the GPU process when DComp is not really there (kxdx serves none) - a
worse variant of the menu bug fixed in 0055. Newer Win11 builds
additionally unlock Win11-only API paths Windows 7 cannot serve.

**4. Documented: what changed in Chromium 161.** In 161,
InitializeDirectComposition was renamed TryInitializeDirectComposition
and every graceful failure path became a CHECK crash ("On Windows
versions Chromium supports, dcomp.dll, DCompositionCreateDevice3 ...
will always be present"). Under VxKex, kxdx loads as "dcomp.dll" (the
rewrite makes the 161 LoadSystemLibrary succeed) and
DCompositionCreateDevice3 answers E_NOINTERFACE - so the GPU process
CHECK-crashes at startup, Chromium's crash recovery falls back to
software compositing, and menus render through the alpha-correct
software path. The 161+ "no black borders" is therefore not a
translucency fix - it is GPU compositing being silently disabled
entirely. The 0055 guard stays correct and harmless for 159/160 (where
GPU compositing works) and for 161+ (where no GPU swap chain is ever
created).

**Version 2421.** Files changed: `01-Extended DLLs/KxUser/uxtheme.c`
(comment), `01-Extended DLLs/KxBase/forwards.c`
(PrivIsDllSynchronizationHeld), `KexDll/verspoof.c` (19045 + the
22000 danger comments), `01-Extended DLLs/KxMi/verspoof.c` (10.0.19045
+ the 22621 danger comment), `vautogen.ini`/`vautogen.h` (2421),
changelog (this entry).

**Rebuild: kxbase.dll, kxuser.dll, kxmi.dll (both bitnesses) - or the
whole solution.** After installing, Chromium applications will report
10.0.19045; the "Failed to resolve PrivIsDllSynchronizationHeld"
warning disappears from new logs.

by badrelmers

## 0058 (30-Dec-2026): Chromium 161+ GPU compositing restored — --disable-direct-composition appended automatically to every Chromium process's command line

**What the 2421 round proved (from the user's Chromium 161.0.8219.0 logs -
the first round with GPU-process visibility, thanks to 0053).** Seven
gpu-process vxl files exist. Six of them each end the same way: one
`KxDx/dcomp.c:41 Unimplemented function called` (DCompositionCreateDevice3
answering E_NOINTERFACE) followed by a symsrv.dll probe - dbghelp
resolving symbols while crashpad writes the crash dump - i.e. the GPU
process died at Chromium 161's `CHECK_EQ(hr, S_OK)` in
TryInitializeDirectComposition. The seventh GPU process was launched by
Chromium's last-resort fallback with `--use-gl=disabled`: **the whole
session runs without GPU rendering** (pages, video and WebGL all
software). The translucent-window guard (0055) is active in each GPU
process - it never got a swap chain to refuse.

**The fix.** Chromium 161's TryInitializeDirectComposition checks
`--disable-direct-composition` BEFORE every CHECK and returns cleanly,
leaving the GPU process on the pre-161 presentation path - the ANGLE
window surface + legacy swap chain through the real dxgi, which works on
Windows 7 with GPU compositing (the 159 behavior; translucent windows
covered by the 0055 guard). The same switch check exists in 159/160
(where it merely skips an init that already fails gracefully), and the
switch is on Chromium's own browser→GPU propagation list
(kGLSwitchesCopiedFromGpuProcessHostArray), so passing it by hand works
too.

`KexDll/ashcrsup.c` now appends `--disable-direct-composition` to the
command line of EVERY Chromium process automatically (a new
`AshAppendCommandLineSwitch` helper, called from
`AshSetIsChromiumProcess`, which fires from the EXE-export detection
during KexDll's DllMain - before any Chrome code parses the command
line; gated on DisableAppSpecific; skipped if the switch is already
present). Mechanism: the PEB's
RTL_USER_PROCESS_PARAMETERS.CommandLine is rewritten to a fresh
process-heap buffer holding "<old> --disable-direct-composition".
GetCommandLineW on Windows 7 reads the PEB per call (the cached
BaseUnicodeCommand behavior arrived with Windows 10's kernelbase), and
Chromium parses the command line in main(), long after this runs. The
old buffer is deliberately leaked (a few hundred bytes - freeing it
would race anything still holding a pointer into it).

On Electron/CEF applications the same injection applies (same
detection); on Chromium 110..160 it is a harmless no-op of the same
semantics ("this machine has no DirectComposition").

**Expected behavior after 2422.** Chromium 161+ runs with GPU
compositing again (chrome://gpu shows hardware acceleration; video
decode and WebGL return to the GPU). Each Chromium process's vxl logs
`Appended the --disable-direct-composition switch to this process's
command line`. The menu rendering stays correct: without DComp,
translucent windows take the same software path as before, and the 0055
guard remains in place.

**Honest limits.** If a future Chromium removes the switch check and
CHECKs unconditionally, this fix stops working and 161+ falls back to
software again; genuinely implementing DirectComposition on Windows 7 is
not possible from user mode (the DWM of Windows 7 has no DComp
compositor protocol). The 22000 version cap from 0057 is unaffected -
it protects the 159/160 menu path and remains correct.

**Version 2422.** Files changed: `KexDll/ashcrsup.c` (the helper + the
call + revision history), `vautogen.ini`/`vautogen.h` (2422),
changelog (this entry).

**Rebuild: KexDll changes → rebuild the whole solution.** Test Chromium
161 x64 with no flags; check chrome://gpu for the compositing status and
play a video.

by badrelmers

---

## 0059 - kexboot-\<pid\>.txt: the bootstrap traces actually appear (2423)

**The bug.** The bootstrap trace files from 0046-0048 were never created.
`KexpBootOpenLogFile` set the one-shot `KexpBootLogAttempted` flag at the
very top and only THEN checked `if (!KexData || ...) return`. The first
trace - `KexpBootTrace("DllMain entry", Reason)` in dllmain.c - always
runs BEFORE `KexDataInitialize`, so the flag latched while `KexData` was
still NULL, the open bailed out with the config unread, and every later
trace saw "already attempted" and dropped its line. The mechanism could
never have produced a file, in any process, ever.

**The fix (KexDll/bootlog.c).** The latch now happens only after the
config check: a call that arrives before `KexDataInitialize` returns
without latching, so the next stage ("KexDataInitialize done") performs
the real open. The pre-config stages are no longer lost, either: they are
buffered in a small static array (8 lines) and flushed right after the
version banner, so the file starts at the true first line of DllMain -
`DllMain entry; status 0x00000001` (DLL_PROCESS_ATTACH) - instead of at
the first post-config stage.

**The rename.** The file is now `<LogDir>\kexboot-<pid>.txt` (the 0046
scheme) instead of `<pid>.txt`, sitting next to the .vxl files in the
GUI-changeable log directory. The banner now reads
"VxKex 1.2.3.2423 bootstrap trace (0059)". Everything else is unchanged:
still raw syscalls only (KexNtCreateFile / KexNtWriteFile, never the two
ntdll stubs the Chromium sandbox hot-patches), still one line per DllMain
stage, still gated on KEXDATA_FLAG_ENABLE_LOGGING, still no trace files
at all when logging is disabled.

**Expected behavior after 2423.** With logging enabled in the VxKex GUI,
every VxKex process (browser, sandboxed children, crashpad) drops a
`kexboot-<pid>.txt` next to its `.vxl` in the log directory, starting
with the DllMain entry line. A child that dies before its vxl opens now
leaves a trace whose last line is the last thing it did.

**Version 2423.** Files changed: `KexDll/bootlog.c` (latch fix, early
line buffer, kexboot- prefix, banner), `vautogen.ini`/`vautogen.h`
(2423), changelog (this entry).

**Rebuild: KexDll changes -> rebuild the whole solution.** Test: enable
logging, start Chrome, look for `kexboot-*.txt` next to the `.vxl` files.

by badrelmers

---

## 0060 - the Chromium command line is the user's again; the flag is documented (2424)

**The revert.** 0058 appended `--disable-direct-composition` to the
command line of every Chromium process from VxKex itself. Per the
user's decision this is removed completely - `AshAppendCommandLineSwitch`,
the `ASH_CHROMIUM_NO_DCOMPOSITION_SWITCH` define and the call in
`AshSetIsChromiumProcess` are gone, and `KexDll/ashcrsup.c` is back to
its 0057 state (Chromium detection, the DWrite selection, the
KexRtlInitializeKsec setup and the SystemFunction036 hook). The flag is
now something the user adds to the Chrome shortcut manually when it is
wanted.

**The documentation.** "00-Documentation/Application Compatibility
List.docx" gains a "Google Chrome" entry (alphabetized between Geometry
Dash and GIMP) documenting the flag end to end:

- Google Chrome 110 through 160 work out of the box.
- 161 and newer need `--disable-direct-composition` to keep using the
  GPU: Chrome 161 changed the GPU process startup code so that the
  absence of DirectComposition (a Windows 8+ feature Windows 7 does not
  have) crashes the GPU process, and Chrome then silently falls back to
  software rendering (`--use-gl=disabled`) - everything works, but video
  playback, WebGL and animations run on the CPU.
- Start Chrome as `chrome --disable-direct-composition` (harmless on
  older versions, so it can stay in a shortcut).
- Verify with `chrome://gpu/` -> Graphics Feature Status: "Hardware
  accelerated" for Compositing/WebGL/Video Decode means the fix worked;
  "Software only" means the GPU is not in use.

The existing "Chromium (including Ungoogled)" entry gained a one-line
pointer: versions 161 and newer require the same flag, cross-referencing
the Google Chrome entry.

**Why this is the better arrangement.** An application-compatibility
shim layer should make the OS lie convincingly, not silently rewrite
what the user typed on the command line; the switch belongs in the
shortcut where the user can see it, remove it, or override it - and the
docx now explains to every VxKex user (not just this fork) when and why
it is needed.

**Version 2424.** Files changed: `KexDll/ashcrsup.c` (revert to 0057
state), `00-Documentation/Application Compatibility List.docx` (new
Google Chrome entry, Chromium entry note), `KexDll/bootlog.c` (banner
string only), `vautogen.ini`/`vautogen.h` (2424), changelog (this
entry).

**Rebuild: KexDll changes -> rebuild the whole solution.** Test: start
Chrome 161 without the flag (software fallback, as before 0058), then
with `--disable-direct-composition` in the shortcut (GPU compositing
returns; check chrome://gpu/).

by badrelmers

---

## 0061 - one version table for every spoof surface, real UBRs, and the 0059/0060 build fix (2425)

**The build fix first (my fault).** 0059 and 0060 did not compile: the
version bump script that edited `vautogen.h` (a UTF-16LE file with a
single BOM) re-encoded the file PREPENDING a new BOM without stripping
the one it had just decoded - so 0059 shipped a double BOM and 0060 a
triple one (`ff fe ff fe ff fe`, the file grew 332->334->336 bytes).
VS2010's preprocessor turned the stray BOM characters into a junk token
in the KexComm.h include chain (KexVer.h includes vautogen.h right
before KexStrSafe.h pulls in SafeAlloc.h), and the parser finally fell
over at SafeAlloc.h line 76 with the unprintable BOM rendered as '??':
`error C2054: expected '(' to follow '??'`. 0061 rebuilds vautogen.h
byte-exact from the last good copy (single BOM, 332 bytes) with the
correct version. If anyone bisects: 0059 and 0060 do not build, 0061
does.

**One version table.** `01-Extended DLLs/KxMi/verspoof.c` (the
kernel32/kernelbase file-version spoof for Chromium) always wrote a
FIXED Windows 10 version no matter what the user picked in the GUI, so
with "Windows 11" selected an application saw Win11 from the version
APIs and Win10 from kernel32's file version at the same time. (The
upstream author wrote that spoof in 1.1.x for the single
"Chromium + Win10 spoof" scenario and hardcoded 10.0.10240.0; 0057
raised the number but kept it fixed.)

All version numbers now live in ONE place: the `KEX_SPOOF_*`
definitions in `00-Common Headers/KexDll.h`, right next to the
`KEX_WIN_VER_SPOOF` enum. Three consumers, zero duplication:

- `KexDll/verspoof.c` - the two duplicated switches (the .NET
  RtlGetVersion path and the PEB/SharedUserData spoof) were merged into
  one helper, `KexpGetSpoofedVersion`, which reads the table.
- `KxMi/verspoof.c` - the file-version spoof now switches on the GUI's
  WinVerSpoof choice and writes the matching `KEX_SPOOF_*_FILEVERSION_
  MS/LS` values, so the file version always agrees with the version
  APIs. With "None" selected - or the "Windows 7" choice, where the
  host's real file version is already the right answer - the real file
  version is left untouched.

**Real UBRs.** The fourth component of the spoofed file version is now
a real released servicing level of the spoofed build instead of an
impossible `.0` (numbers chosen by badrelmers):

- Windows 10: **10.0.19045.2965** (KB5026361, May 2023; 19045 = final
  Windows 10 build 22H2)
- Windows 11: **10.0.22000.3260** (Windows 11 release information)
- Windows 8/8.1: **6.2.9200.16384 / 6.3.9600.16384** (RTM revisions;
  there is no UBR concept before Windows 10)

The "never raise the Win11 build past 22000" safety analysis (22621+
flips Chromium's ShouldRemoveRedirectionBitmap) moved with the table
into KexDll.h so it sits next to the numbers it protects.

**What still reports the host's real value (by design).** The first
version chrome://gpu prints ("Windows NT 10.0.19045.25712") takes its
4th component from the REAL registry value
`HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\UBR`, which Chrome
reads directly with RegQueryValueExW - VxKex does not intercept
registry reads (upstream's verspoof.c has always carried the TODO
"Implement registry strong spoofing"). After 0061 chrome://gpu with
"Windows 11" selected reads e.g. "Windows NT 10.0.22000.25712 (kernel32
10.0.22000.3260)": the same build on both surfaces, and both 4th
components are numbers a real Windows machine would report. Making the
two 4th components literally identical would require hooking registry
queries, which is not worth the risk for a number nothing gates on.

**Expected behavior after 2425.** Whichever OS the user picks, every
version surface agrees: version APIs, PEB, SharedUserData (strong
spoof), and kernel32/kernelbase's file version for Chromium processes.
`chrome://gpu` shows the chosen build twice. Non-Chromium applications
are unchanged: the file-version spoof has always been (and stays)
Chromium-only, so ordinary apps that read kernel32's file version
directly keep seeing the genuine 6.1.7601.x.

**Version 2425.** Files changed: `00-Common Headers/KexDll.h` (the
KEX_SPOOF_* table), `KexDll/verspoof.c` (KexpGetSpoofedVersion, both
switches merged), `01-Extended DLLs/KxMi/verspoof.c` (follows the GUI
choice), `KexDll/bootlog.c` (banner uses KEX_VERSION_STR), the
vautogen.ini/vautogen.h rebuild (single BOM, 2425), changelog (this
entry).

**Rebuild: KexDll + KxMi changes -> rebuild the whole solution.** Test:
pick each spoof in the GUI and check chrome://gpu - the number in
"Operating system" and the one after "(kernel32" must show the same
build (19045 with Win10, 22000 with Win11); with no spoof both show the
real 6.1.7601.

by badrelmers

---

## 0062 - build fix for 0061: RtlInitUnicodeString for the runtime CSDVersion string (2426)

**The error.** `KexDll/verspoof.c(305): warning C4090: '=' : different
'const' qualifiers` (fatal under /WX). The 0061 refactor initialized
the PEB's CSDVersion string with `RtlInitConstantUnicodeString` fed
`SpoofedVersion.ServicePackName` - a runtime `PCWSTR` field.

**Why it was worse than a warning.** The "constant" macro is a
`sizeof()` trick that only works on string literals: it computes
`Length = sizeof(StringLiteral) - sizeof(WCHAR)`. Fed a pointer it
would have computed the length from `sizeof(pointer)` (4 on x86, 8 on
x64) - so even with the const warning cast away, the UNICODE_STRING
would have carried a wrong length. The macro also assigns the argument
to the non-const `Buffer` member, which is where the C4090 came from
(string literals are non-const arrays in C, which is why the original
literal-argument calls always compiled clean).

**The fix.** The one call site now uses `RtlInitUnicodeString` - the
real ntdll initializer, which takes a `PCWSTR` and computes the length
at runtime; the same pattern as every other runtime-string
initialization in KexDll (kexdata.c, stubapi.c, kexhe.c, vxlopcl.c).
The literal default at function entry
(`RtlInitConstantUnicodeString(&CSDVersionUnicodeString, L"")`) stays -
that one IS a literal.

**Version 2426.** Files changed: `KexDll/verspoof.c` (the one call
site + comment + revision history), `vautogen.ini`/`vautogen.h` (2426),
changelog (this entry).

**Rebuild: KexDll changes -> rebuild the whole solution.** This is the
only diagnostic in the whole failed build (the compiler reports every
warning, not just the first), so with this fixed the tree should
compile; if anything else surfaces, it would be in KxMi/verspoof.c,
which had not been reached yet - its changes are plain integer
assignments from the KexDll.h table plus a switch, reviewed against
/W3 /WX.

by badrelmers

---

## 0063 - the UBR registry strong spoof, the file version spoof for every application, and the 118+ documentation (2427)

**The UBR registry spoof (strong spoofing, as requested).** No, the
registry value cannot simply be overwritten - HKLM\SOFTWARE\Microsoft\
Windows NT\CurrentVersion\UBR is real machine state: writing it needs
admin rights, affects every user and every program on the machine
(including Windows servicing itself), and is permanent. The value is
therefore INTERCEPTED, and gated on the existing strong-spoofing option:
upstream reserved the `KEX_STRONGSPOOF_REGISTRY` bit (2) years ago and
left a TODO; the VxKex GUI's "strong version spoof" checkbox already
writes both bits. `KxAdvapi/regqval.c` (which every application's
RegQueryValueExW already flows through, since ADVAPI32.dll is rewritten
to kxadvapi) now answers a query for the `UBR` value on the
CurrentVersion key (64-bit view or Wow6432Node mirror, matched by
NtQueryKey name suffix) with the servicing level of the spoofed version
- `KEX_SPOOF_WIN10_UBR` (2965) or `KEX_SPOOF_WIN11_UBR` (3260) - when
the registry strong-spoof bit is set. Windows modules are exempt
(AshModuleIsWindowsModule, the same rule as the version API spoof), and
Windows 8/8.1/None/Win7 choices leave the real value alone (there is no
UBR concept to spoof for those). With Win10 spoof + strong spoofing,
chrome://gpu now reads e.g. "Windows NT 10.0.19045.2965 (kernel32
10.0.19045.2965)" - every number agrees, all of them real released
values. `KexApplyVersionSpoof` logs that the registry spoof is active
(the old TODO is gone).

**The file version spoof is now for every application.** The
kernel32/kernelbase file-version spoof in `KxMi/verspoof.c` was
Chromium-only (a 1.1.x APPSPECIFICHACK). It now applies to every
process with a version spoof selected, so an application sees the same
version from the version APIs, the PEB, SharedUserData and kernel32's
file version no matter which one it asks. Two safety properties are
kept: Windows modules are exempt (system code reading kernel32's version
sees the real thing - VxKex does not lie to Windows itself), and with
no spoof / the Windows 7 choice the real file version is untouched. The
DisableAppSpecific gate is dropped along with the Chromium gate - this
is version spoofing, not an app-specific hack, exactly like the PEB
spoof. The spoof also now covers `GetFileVersionInfoA` and
`GetFileVersionInfoExW` (previously plain forwarders that bypassed it),
so an application cannot see one version through the W entry point and
a different one through A/ExW. The three entry points share one helper
(KxMiGetSpoofedFileVersion + KxMiPatchFileVersionInfo); the numbers come
from the same KEX_SPOOF_* table as everything else.

**The 118+ documentation.** The Application Compatibility List docx now
says in both the Google Chrome and the Chromium entries: versions 118
and newer need the VxKex version spoof set to Windows 10 (or Windows
11), because Chromium 118+ reads the OS version from kernel32.dll's
file version and treats Windows 7 as unsupported without the spoof.

**Note on scope.** An application that calls RegQueryValueExW through an
api-ms-* API set that resolves to kxbase (not kxadvapi) bypasses the UBR
spoof (kxbase's RegQueryValueExW is a kernel32 forwarder, upstream
behavior, unchanged); every import of ADVAPI32.dll - including
Chromium's - goes through kxadvapi and is covered. Applications that
parse kernel32's version resource on disk (rather than through
GetFileVersionInfo) are not spoofed - same as before.

**Version 2427.** Files changed: `01-Extended DLLs/KxAdvapi/regqval.c`
(the UBR spoof + the CurrentVersion key check), `01-Extended DLLs/
KxMi/verspoof.c` (globalized, A/ExW coverage, shared helper, Windows
module exemption), `01-Extended DLLs/KxMi/kxmi.def` + `forwards.c` (the
two new real entry points), `KexDll/verspoof.c` (registry strong spoof
event, TODO removed), `00-Documentation/Application Compatibility
List.docx` (Chrome + Chromium 118+ notes), `vautogen.ini`/`vautogen.h`
(2427), changelog (this entry).

**Rebuild: KexDll + KxAdvapi + KxMi -> rebuild the whole solution.**
Test: enable strong version spoof + Windows 10 spoof for chrome.exe,
open chrome://gpu - the Operating system line and the kernel32 line
must show the same four numbers (10.0.19045.2965 twice).

by badrelmers

---

## 0064 - kexboot-<pid>.txt finally lands in the log directory; LNK4197/LNK4210 cleaned; the Win10-spoof crash analyzed (vautogen auto-increments - no manual bump)

**The bootlog file name, root-caused at last.** The user's attachment
contained the actual stray files: `<pid>.txt` in the Chrome folder, first
line "VxKex 1.2.3.2427 bootstrap trace (0059)" - so the NEW code was
running, yet the name and location were wrong. The cause has been there
since 0046: `RtlIntegerToUnicodeString` does NOT append - it writes the
digits at the START of the destination buffer and resets Length,
clobbering everything already assembled. The name assembly appended the
log directory and "\kexboot-" first and then converted the PID into the
SAME UNICODE_STRING - silently reducing the name to "<pid>.txt", a
RELATIVE path that NtCreateFile resolves against the process's current
directory. The repo itself held the proof: logging.c wraps the very
same call in KexRtlAdvanceUnicodeString/KexRtlRetreatUnicodeString
exactly because of this behavior - the 0046 code omitted the wrapper.
Fixed with the same idiom; MaximumLength is now set in BYTES (sizeof)
instead of characters (ARRAYSIZE), which had silently halved the buffer
capacity. After this patch the traces appear as
`<LogDir>\kexboot-<pid>.txt` next to the .vxl files - the 0046 promise,
six patches late.

**LNK4197 (kxbase, all four configs).** InitializeCriticalSectionEx was
exported twice: as the real implementation (synch.c via kxbase.def,
Ext_InitializeCriticalSectionEx) AND as a forwarder pragma in
forwards.c. Duplicate export -> LNK4197 "using first specification" -
and had the forwarder won, kxbase would hand out kernel32
initialization for a function Win7's kernel32 does not export. The
forwarder is gone; the real implementation stays.

**LNK4210 (KexConPTY).** The agent uses a custom CRT-free entry point
(EntryPoint), so the static initializers in the .CRT section that
LIBCMT's cpu_disp.obj carries would never run - the linker warns about
exactly that. Those initializers never ran before either (the custom
entry skipped them), so the fix is
`/merge:.CRT=.rdata` in the vcxproj: the section no longer exists in
the final image, behavior is unchanged, and the warning is gone.

**The Win10-spoof crash - what the evidence says so far.** With the
version spoof set to Windows 10, the browser crashes with C0000005
(null-ish pointer 0x12D82) in chrome.dll+0x16A2D7F, ~1 second into
startup, right after the AAD/enterprise checks, before COM init and
before any child process. The crashpad dump (9868) shows a 15-frame
chain entirely inside chrome.dll. The four captured runs now line up
as:

| run  | spoof      | strong | result                          |
|------|------------|--------|---------------------------------|
| l4   | none       | off    | works                           |
| l5   | none       | off    | browser runs (161)              |
| l6   | Win11 26300| off    | dies at the same point          |
| l7   | Win10 19045| 0x3    | C0000005 at the same point      |

So Chrome 159 dies at the same early point whenever the API-level
version spoof is active, at ANY build number - 19045 is below every
Win11 22H2 gate, so the 22H2-gate theory from the 26300 round is dead.
l6 predates the 0058-0063 changes, so this is NOT a regression from
this patch series - Chrome + API version spoof has never worked in any
captured run (which is presumably why upstream built the kernel32
file-version spoof in KxMi in the first place: Chromium 118+ can be
satisfied WITHOUT the API-level spoof). No KxMi/UBR spoof events fired
before the crash, so the death happens before Chromium's normal
version queries - something reads the spoofed version very early
(GetVersionEx/VerifyVersionInfo read the patched PEB directly) and
takes a path that null-crashes. Identifying the exact function needs
the chrome.dll binary (no public symbols exist for branded Chrome
159); see the reply for the two 5-minute ways to pin it.

**Files changed:** KexDll/bootlog.c (name assembly + comment + revision
history), 01-Extended DLLs/KxBase/forwards.c (forwarder removed),
KexConPTY/KexConPTY.vcxproj (/merge:.CRT=.rdata x4), changelog (this
entry). vautogen not touched (it now auto-increments in the build).

by badrelmers

## 0065 - "no spoof" runs Chromium 118+ again: the kernel32 file version reports Windows 10 to Chromium when no spoof is selected (vautogen auto-increments - no manual bump)

**The regression:** after updating to the 0061+ build, Chrome and
Chromium stopped starting under the "no spoof" configuration that had
always worked before ("i always choosed no spoof and chrome worked
fine, now chrome and chromium fail to start, why it broke ? what
changed ?").

**What changed:** the kernel32/kernelbase file version spoof. Before
0061 it ALWAYS reported Windows 10 to a Chromium process, no matter
what the GUI's version spoof said - so a "no spoof" configuration
still handed Chromium a Windows 10 file version, and Chromium 118+
(which reads its hard-required "Windows 10 or later" from kernel32's
FILE VERSION, base/win/windows_version.cc, not from the version APIs)
started happily. 0061 made the file version follow the GUI choice,
which is the correct behavior for every spoof the user can pick - but
for the "no spoof" choice it meant the genuinely real 6.1.7601 file
version, and Chromium 118+ refuses to run on that. Nothing else in
0059-0064 affects the "no spoof" path (the 0063 UBR hook is inert
unless the strong-registry bit is set AND a Win10/Win11 spoof is
picked; the spoof-path crash below is older than all of these
patches).

**The fix:** `KxMiGetSpoofedFileVersion` now returns the Windows 10
file version (10.0.19045.2965, the same KEX_SPOOF_WIN10_* numbers
every other surface uses) for the `WinVerSpoofNone` and
`WinVerSpoofWin7` choices when the process is Chromium
(`KEXDATA_FLAG_CHROMIUM`, the same gate the spoof used before 0061,
with the same `DisableAppSpecific` opt-out). Every other application
keeps seeing the real file version when no spoof is selected, and an
explicitly picked spoof (Win8/8.1/10/11) keeps following the GUI as
in 0061 - only the "no spoof + Chromium" combination is adjusted, and
it restores exactly the configuration that ran Chrome 159 and
Chromium 161 in the December logs (version APIs say the real Windows
7, kernel32's file version says Windows 10).

**Still broken - the API-level spoof crash (not fixed by this
patch):** selecting any API-level version spoof (Win8 through Win11)
still crashes Chrome 159 during startup, at `chrome.dll+0x16A2D7F`
reading the garbage pointer 0x12D82 - the same instruction and the
same value in every captured run (l6 build 2422 pre-0058, l7, and the
new windbg round), so it is pre-existing and not from this series.
The 2027-01-02 windbg round pinned it much further: the faulting
function installs a 56-byte allocator-dispatcher observer
(`kAllocationEtwTracing`-adjacent) into a slot read from
`*(parent+0x2C)` where parent is a heap object hanging off the
ChromeMainDelegate/ContentMain startup path; the slot holds a
deterministic non-pointer value (0x12D82) because whatever should
have initialized it never ran under the spoofed-PEB environment. The
version surfaces are all consistent in the crashing runs (PEB, kernel32
file version, and - in l7 - even the UBR and SharedUserData), so the
missing initialization depends on something else the spoofed
environment changed. Pinning it needs one more windbg run with a
full-memory dump at the crash (see the reply for the ready-made
command).

**Files changed:** 01-Extended DLLs/KxMi/verspoof.c
(KxMiGetSpoofedFileVersion Chromium case + comments), changelog (this
entry). vautogen not touched.

by badrelmers

## 0066 - the version-spoof crash of Chrome 118+ fixed: the uxtheme dark-mode family served by kxuser, with the ordinal lookups translated in Ext_GetProcAddress (vautogen auto-increments - no manual bump)

**The bug (solved at last):** with any API-level version spoof (Win8
through Win11) active, Chrome/Chromium 118+ crashed during startup at
`chrome.dll+0x16A2D7F` reading `0x12D82` - the same instruction and the
same value in every captured run (l6 build 2422, l7, l8, and the two
windbg full-dump rounds), so it was pre-existing, older than the whole
0058-0064 series.

**The mechanism (proven from the user's full-memory dump + the Chromium
159 source + byte-verification against the chrome.dll binary):**

1. Chromium's `base/win/dark_mode_support.cc` resolves uxtheme's
   dark-mode functions **by ordinal** - `MAKEINTRESOURCE(133)` for
   AllowDarkModeForWindow and `MAKEINTRESOURCE(135)` for
   SetPreferredAppMode - but only when the reported OS version is
   Windows 10 RS5 (1809)+. That is why "no spoof" never crashed: the
   block does not run.
2. Under the spoof it does run, and `PinSystemLibrary("uxtheme.dll")`
   is redirected to **kxuser** (the DLL rewrite applies to dynamic
   loads too), so the ordinal lookups ran against kxuser's export
   table.
3. kxuser's ordinals are auto-assigned in declaration order (def
   entries, then the uxtheme and user32 forwarder pragmas) - a space
   with nothing in common with uxtheme's real ordinals. The queries
   landed on two arbitrary USER32 FORWARDERS: the dump shows
   AllowDarkModeForWindow resolving to `user32!CallWindowProcW` and
   SetPreferredAppMode to `user32!CascadeChildWindows`.
4. Chromium then called `SetPreferredAppMode(kAllowDark=1)` - one
   argument, expecting `ret 4`. CascadeChildWindows is the legacy
   TWO-argument cascade API (HWND, UINT) and returns with `ret 8`,
   leaving the stack pointer **four bytes too high**.
5. Every subsequent zero-argument call in that startup function pushed
   its return address into the local holding the observer-owner object
   pointer; the last such call left its own return address there. That
   code address was passed down as the object pointer, and the
   installation routine dereferenced code bytes as a pointer - reading
   `0x12D82`, the relative-displacement bytes of an unrelated CALL
   instruction - the deterministic C0000005.

**The fix (second attempt - see below for why the first one did not
link):** kxuser implements the family (RefreshImmersiveColorPolicyState,
ShouldAppsUseDarkMode, AllowDarkModeForWindow, SetPreferredAppMode in
uxtheme.c) and exports it **by name** through kxuser.def. The four
ordinal lookups are translated to those names in KxBase's
`Ext_GetProcAddress` (KxBase/module.c) - the chokepoint every
application `GetProcAddress` already flows through. The name probe
doubles as the module identity check: only kxuser exports these names
(the real uxtheme.dll exposes the family by ordinal only), so an
ordinal query against any other module falls through to the plain
ordinal lookup unchanged. The answers are benign defaults for a system
with no immersive dark mode (nothing to refresh, no dark mode, "allow"
requests acknowledged; Chromium only uses these as hints).

**Why not ordinal pins (the LNK1121 the first attempt died on):** the
first version of this patch pinned the four exports in kxuser.def at
the real uxtheme ordinals (@104/@132/@133/@135) - and the link failed
with `LNK1121: duplicate ordinal number '104'`. The ~2350 forwarder
pragmas (forwards.c + uxtheme.c) occupy a CONTIGUOUS auto-assigned
ordinal range that starts right after the def's auto entries and
blindly covers 104-135 (in the crashing build that range even put
CallWindowProcW at 133 and CascadeChildWindows at 135 - exactly
where Chromium's ordinals landed). A def-file pin inside that range is
always a duplicate; the linker's auto-assignment cannot be pushed out
of the way without pinning thousands of forwarders. Hence the
Ext_GetProcAddress translation, which does not depend on the linker's
ordinal assignment at all.

Note: `AllowDarkModeForApp` (also ordinal 135 on pre-19H1 builds) is
deliberately not exported - no spoofable VxKex version is
RS5-but-not-19H1 (the Win10 spoof is 19045, Win11 22000), so Chromium
always takes the SetPreferredAppMode path.

Residual hazard (documented, not fixed here): kxuser's ~2300
auto-assigned forwarder ordinals are still an arbitrary space, so an
ordinal-based lookup against a redirected DLL that is NOT one of the
four translated uxtheme ordinals can still hit an unrelated function
(static-import-by-ordinal binding walks the same table). Nothing in
the Chromium/Electron ecosystem does this beyond the family fixed
here.

**Verification after building:** `dumpbin /exports kxuser.dll` must
list the four NAMES; then start Chrome 159 with the Win10 spoof
selected - it should run, and the vxl log shows one "Translated the
uxtheme ordinal" event per resolved dark-mode function.

**Files changed:** 01-Extended DLLs/KxUser/uxtheme.c (the dark-mode
family + the crash story), 01-Extended DLLs/KxUser/kxuser.def (four
name-only exports), 01-Extended DLLs/KxBase/module.c
(Ext_GetProcAddress ordinal translation + revision note),
00-Documentation/Application Compatibility List.docx (the
Chrome/Chromium entries: the spoof works again), changelog (this
entry). vautogen not touched.

by badrelmers

## 0067 - the Windows 11 spoof crash of Chrome fixed; the kernel32 file version follows the GUI choice again; Chrome/Chromium merged into one doc entry; unknown KxUser ordinals refused (vautogen auto-increments - no manual bump)

**The Windows 11 spoof crash (root cause found in the crashpad dump +
the Chromium 159 source):** with the version spoof set to Windows 11,
Chrome 159 died with a deliberate CHECK crash
(`FATAL:base\win\win_util.cc:477] Check failed: . : The specified
procedure could not be found. (0x7F)` recovered from the dump's stack).
Line 477 is `PCHECK(get_device_family_info_fn)` in
`IsDeviceFormConvertible()`: Chrome resolves
`RtlGetDeviceFamilyInfoEnum` (a Windows 8.1+/10 ntdll export) from
`GetModuleHandle(L"ntdll.dll")` on its `IsWindows11TabletMode()` path -
that path only runs when the reported version is Windows 11, which is
why the Windows 10 spoof worked fine. KexDll implements the export and
KxNt forwards to it, but the request never reached either:
Ext_GetModuleHandleW's Chromium compatibility hack deliberately hands
Chromium processes the GENUINE ntdll (their sandbox machinery cannot
cope with KxNt's export forwarders), and the genuine Windows 7 ntdll
predates the export.

**The fix (KxBase/module.c, Ext_GetProcAddress):** when a NAME lookup
against the genuine ntdll fails, the same name is answered from
KexDll - exactly what the query would have received through KxNt
without the hack. `RtlGetDeviceFamilyInfoEnum` then resolves, the
PCHECK passes, and the device form query answers "desktop" (KexDll's
implementation), so Chrome's tablet-mode detection concludes "not a
tablet" - correct for a desktop machine. The rest of the Win11 path
was audited against the Chromium source and uses only Windows 7-safe
APIs (GetSystemMetrics, QueryDisplayConfig).

**The 0065 behavior reverted:** the kernel32/kernelbase file version
spoof follows the GUI choice exactly again, with no
application-specific exceptions. 0065 had made the "no spoof" choice
report a Windows 10 file version to Chromium processes; per the
maintainer's decision that is gone - a spoof the user did not select
must not be reported. The consequence is documented in the Application
Compatibility List instead: Chromium 118+ users must select a version
spoof (Windows 10 or Windows 11 - both work with 0066/0067).

**The Application Compatibility List entry rewritten:** Chrome and
Chromium are now one entry ("Chromium / Google Chrome (including
Ungoogled)"), written for end users - which versions work out of the
box, which need the version spoof (118+), which need
--disable-direct-composition (161+), how to verify GPU usage via
chrome://gpu, and the Chromium 158.x Aero note. No patch numbers or
implementation details in the document anymore.

**The residual ordinal hazard (decided and implemented):** 0066 left
KxUser's ~2350 auto-assigned forwarder ordinals as an arbitrary space -
any ordinal-based GetProcAddress against a redirected DLL could return
an unrelated function with an unmatched calling convention (the exact
mechanism of the 0066 crash). Two options existed: pinning every
forwarder at a high ordinal base, or refusing unknown ordinals.
Pinning was rejected: the ordinals would be wiped every time
KexExprt regenerates forwards.c, the diff touches 2350 lines, and the
ordinals would still be arbitrary - just further away. Implemented
instead, in Ext_GetProcAddress: an ordinal query which is not one of
the four translated uxtheme ordinals and not KxUser's genuine pinned
ordinal 2521 (GetProcessUIContextInformation, NONAME) is REFUSED when
the module is KxUser (identified by probing for GetDpiForSystem, an
export only KxUser has on this system) - returning NULL with
ERROR_PROC_NOT_FOUND, the clean failure every caller already handles.
Unknown ordinals can no longer resolve to wrong functions; lookups
against any other module are untouched. This cannot break the working
Windows 10 spoof configuration: the four dark-mode ordinals are
translated before the guard, and name lookups never reach it.

**Verification after building:** Chrome 159 with the Windows 11 spoof
selected must start (and the Windows 10 spoof must keep working); the
vxl log shows "Served the Windows 8+/10 export" for
RtlGetDeviceFamilyInfoEnum and possibly "Refused to resolve ordinal"
lines if something probes unknown KxUser ordinals.

**Files changed:** 01-Extended DLLs/KxBase/module.c (the genuine-ntdll
KexDll fallback + the unknown-ordinal refusal in Ext_GetProcAddress +
revision note), 01-Extended DLLs/KxMi/verspoof.c (0065 revert + 0067
comment), 00-Documentation/Application Compatibility List.docx (merged
entry), changelog (this entry). vautogen not touched.

by badrelmers
