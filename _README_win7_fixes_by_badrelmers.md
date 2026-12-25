# VxKex Windows 7 fixes by badrelmers - readme

This is the documentation for the win7-fixes patch series. See
`_CHANGELOG_win7_fixes_by_badrelmers.md` for the complete list of changes.

## What this is

A series of patches on top of upstream VxKex 1.2.3.2383 (commit `c8cc15d`)
which makes modern applications start and work on Windows 7. The big
technologies added by the series:

- **ConPTY** (the Windows 10 pseudo console) - a complete, native pseudo
  console for Windows 7: the `CreatePseudoConsole` API family in KxBase,
  the `KexConPTY.exe` agent (a windowless Win32 console scraped and
  translated to VT at winpty's 25 ms cadence), the VT input parser and
  the client spawn/attach dance. It is what makes the integrated
  terminals of Zed, rscode and every ConPTY-aware host work
  (patch 0001 and the terminal rounds 0017-0028, hardened in 0031).
- **WGL/OpenGL interposition** - kxdx serves the core `wgl` entry points
  and translates versioned/context-attribs requests for Windows 7
  drivers (core profile without a version, the Win7 `wglGetProcAddress`
  needs-a-current-context limitation, and the legacy swap chain flags),
  so OpenGL 3.x/4.x apps written for Win8+ semantics create contexts on
  Win7 (patches 0012-0015, ferrite's first-context case fixed in 0031).
- **Windows 10 DirectWrite for gpui applications** - the App-Specific
  Hack selects the `dwrw10.dll` shipped with VxKex for processes
  detected as gpui (the generic import-signature detection of 0028:
  dwrite + dcomp + d3d11 + dxgi + imm32 in one binary), so Zed, rscode
  and every future gpui app get the `IDWriteFactory5` surface their text
  system requires (patch 0009, generalized in 0027/0028).
- **DirectComposition handling** - gpui's DirectComposition present path
  cannot work on Windows 7 (no DWM visual tree channel), so KxDx answers
  `DCompositionCreateDevice*` with a clean `E_NOINTERFACE` and the ASH
  auto-sets `GPUI_DISABLE_DIRECT_COMPOSITION=1` for gpui processes,
  which routes their renderer to `CreateSwapChainForHwnd` - a path
  VxKex fully serves. See `__badrelmers/README-DCOMP.md` (patch 0028).
- **Direct Manipulation** - the `DirectManipulationManager` COM classes
  which modern touch-aware apps create for every window, served as an
  inert in-process stub inside KxCom on every CoCreateInstance path, so
  startup succeeds with no foreign stub DLL or registry entry needed
  (patches 0016 and 0018; the GUI option is persisted since 0031).
- **D3D11 WinRT interop** - `CreateDirect3D11DeviceFromDXGIDevice`, used by
  Zed's GPU stack (patches 0001-0002).
- **CoreMessaging** - `CreateDispatcherQueueController`, used by
  screen-recording libraries (patch 0003).
- **Windows.Data.Pdf** - `PdfCreateRenderer` stub so NoteCraft starts
  (patch 0003).
- **mmdevapi** - `ActivateAudioInterfaceAsync`, used for audio loopback
  capture (patch 0004).
- **Storage streams** - `CreateRandomAccessStreamOnFile` and its two
  sibling exports, used by NoteCraft's print pipeline (patch 0004).

Additional per-topic documentation, in the `__badrelmers` folder:
`README-CONPTY.md` (the ConPTY architecture and the D3D11 interop),
`README-COREMESSAGING.md` (the DispatcherQueue round),
`README-DMANIP.md` (the Direct Manipulation round) and
`README-DCOMP.md` (DirectComposition: what it is, how the fork handles
it, and why it has no disable option).

## How to apply

### Option 1 - git patches (chained)

Apply the patches in the numbered order, each on top of the previous
one. (0026 and later: the patch is generated directly from a fresh clone
of the repository at the commit the round starts from - "Patch 0025",
1c3a005 for 0026 - so its pre-images match the tree byte for byte; commit
the accepted rounds to the repository and every future patch keeps that
guarantee. The 0025 patch's four failing files were the last one produced
from a reconstruction instead.)

```
git apply 0001-conpty-kexconpty-win10-terminal-support.patch
git apply 0002-kxdx-d3d11interop-fixes.patch
git apply 0003-kxmi-coremessaging-datapdf-c4789-fix.patch
git apply 0004-kxmi-mmdevapi-kxuser-streams.patch
git apply 0005-kxmi-lnk4104-private-forwarders.patch
git apply 0006-kxuser-stream-c4133-setfilepointerex-type-fix.patch
git apply 0007-kxbase-flsgetvalue2-kxdx-dxgifactorymedia.patch
git apply 0008-kxdx-assert-hardening-media-factory-qi.patch
git apply 0009-kexdll-ash-zed-win10-dwrite.patch
git apply 0010-kexdll-stubapi-w8-exports.patch
git apply 0011-build-marker-mapfiles-ci-artifact.patch
git apply 0012-kxdx-wgl-createwindowex-swapchain.patch
git apply 0013-wgl-diagnostics-round.patch
git apply 0014-kxdx-wgl-core-profile-version-swapchain-fallback.patch
git apply 0015-kxdx-legacy-swapchain-flags-fix-v2.patch
git apply 0016-kxcom-dmanip.patch
git apply 0017-build-ship-kexconpty-agent.patch
git apply 0018-kxcom-dmanip-createinstance-funnel.patch
git apply 0019-kxbase-conpty-diagnose.patch
git apply 0020-kxbase-conpty-resize-close-writefile-fix.patch
git apply 0021-kxbase-conpty-upta-both-conventions.patch
```

(or `git am <patch>` if you want them as commits). The numbered series is
regenerated: 0001 carries the ConPTY work only, 0002 the complete (final)
D3D11 interop, 0003 the CoreMessaging/Windows.Data.Pdf/C4789 round, 0004
the mmdevapi/stream round, 0005 the link fix for that round, 0006 the
KxUser compile fix for the stream round, 0007 the FlsGetValue2/media
factory round, 0008 the KxDx debug-assert round, 0009 the Zed
DirectWrite selection round, 0010 the Windows 8+ gdi32/dwmapi stub
round, 0011 the build-marker/map-file round, and 0012 the Zed/NoteCraft
window-and-surface round (wgl core functions, WS_EX_NOREDIRECTIONBITMAP,
Win7 swap chains for CreateSwapChainForHwnd). A tree which already
has the patches up to 0007 applied can skip 0001-0007 and apply only
0008 - its hunks do not overlap them (the attribution correction is
already part of the regenerated series; the old delivery carried the
wrong author name in the new-file headers).

Patch 0015 exists in two deliveries; use the **v2** one (`0015-kxdx-legacy-swapchain-flags-fix-v2.patch` / `0015-files-v2.zip`). The original delivery did not pass `git apply` on a tree carrying 0012-0014 (its `vautogen.h` hunk was based on the pre-0014 blob), and its `KxDx/dllmain.c` carried a local `GetModuleFileNameW` prototype that failed the MSVC `/WX` build with C4273 (inconsistent dll linkage). If the original 0015 files were already copied into a tree, overwriting `01-Extended DLLs/KxDx/dllmain.c` with the v2 file is enough to build.

### Option 2 - copy the files

Copy the contents of the overlay (`files/` in the zip) over a clean
upstream VxKex source tree - the files keep their original folder layout,
so a plain "copy + overwrite" is enough to reach the exact final state of
the series.

## Building

Build the solution with the usual VxKex toolchain (VS2010, Windows 7.1
SDK; the GitHub Actions workflow builds Debug and Release, x64). After
applying patch 0011, rebuild and **redeploy the whole Kex64 directory**
(`kxbase`, `kxdx`, `kx`, `kxuser`, `kxcom`, `kxnt`, and KexDll in
system32). Patch 0012 bumps the version to **1.2.3.2386** - see the
verification section below for how to confirm the deployed files are the
new build (a stale `kxdx.dll` was diagnosed in this round - the evidence
is in the changelog under patch 0011).

## Testing

1. Debug and Release builds succeed - all compile and link failures from
   the earlier rounds are gone (0001-0006).
2. **Verify the deployed build is 1.2.3.2385 first** (see the next
   section) - a stale binary shows the same symptoms as a broken one.
3. **Zed**: with patch 0009 the `Error creating DirectWriteTextSystem`
   panic (Zed requests `IDWriteFactory5` from `DWriteCreateFactory`) is
   resolved by selecting the Windows 10 dwrite for `zed.exe`. The VxKex
   log must show `App-Specific Hack applied for Zed (Windows 10 DWrite)`
   and the mapping of `dwrw10.dll` (instead of `dwrite.dll`), and the
   `FlsGetValue2` entry stays gone. If Zed then stops elsewhere, capture
   its stderr (see the Zed diagnostics section below) - the next missing
   capability is named there.
4. **NoteCraft**: the `FlsGetValue2` entry is gone and the `Failed to
   create DXGI factory: {41E7D1F2-A591-4F7B-A2E5-FA9C843E1C12}` entry is
   **gone** (the media factory is served; if it still appears, the
   deployed `kxdx.dll` is stale - see the next section). The
   `D3DKMTChangeSurfacePointer` / `D3DKMTCheckExclusiveOwnerShip` /
   `DwmIsNonClientRenderingEnabled` resolve warnings are replaced by
   `Served a stub for the Windows 8+ export ...` information entries
   (patch 0010).
5. **NoteCraft** no longer crashes with `APPCRASH` in `kxdx.DLL`
   (exception `c0000420`): the debug-assert sites were removed in patch
   0008 - which only takes effect once the new `kxdx.dll` is really
   deployed. If it crashes again, resolve the new fault offset against
   `kxdx.map` (the KxDx x64 builds now produce it; the CI uploads it in
   the `VxKex-raw-x64-...` artifact) and send the function name from the
   map - it will be fixed directly.

If a loader stops on a different missing import next, send the exact dialog
text - the series resolves them one import at a time.

## Testing after patch 0013 (corrected diagnosis round)

Patch 0013 corrects two wrong claims from the previous round and adds the
instrumentation which the remaining failures need.

**What the log12 round actually showed (corrected analysis):**

1. The `Failed to create DXGI factory: {41E7D1F2-A591-4F7B-A2E5-
   FA9C843E1C12}` entry is **not** a staleness marker and **not** a
   blocker. That GUID is `IID_IDXGIFactoryMedia`, and the caller is
   wgpu's `DxgiLib::create_factory_media()` (wgpu-hal v30,
   `auxil/dxgi/factory.rs`): wgpu asks for the media factory and **tolerates
   the failure** (`.ok()`, the result is `None`). The entry is produced by
   current code and can appear in any future log; it says nothing about
   DLL freshness. The earlier "it cannot occur with patch-0007+" claim was
   wrong, as was the conclusion that the deployed kxdx.dll was stale.
2. **Zed still exits with 0x80070057**: the error text ("The parameter is
   incorrect", no prefix) is the raw `windows`-crate error of
   `CreateWindowExW` failing with `ERROR_INVALID_PARAMETER`, i.e.
   `WS_EX_NOREDIRECTIONBITMAP` reaching the real Windows 7 user32. The
   log12 evidence chain: the last visible call before the exit is the
   UISettings query which GPUI's window-open path performs, and there is
   **no** `CreateWindowExW: removed ...` entry, **no** swap chain entry and
   **no** DirectComposition stub entry afterwards - WM_NCCREATE never ran,
   so the window was never created. If the patched `kxuser.dll` (with
   `Ext_CreateWindowExW`) were loaded, it would either strip the style and
   log, or (style absent) at least log its one-time activation marker.
   Conclusion: **the `kxuser.dll` actually loaded in Zed's process is
   older than patch 0012.** kxdx.dll was verified as 2386; kxuser.dll was
   not checked.
3. **NoteCraft still fails with the empty backend map**: NoteCraft's
   start-up probe (craft-gpu) first creates a throw-away wgpu instance
   with `Backends::DX12`, enumerates adapters (each adapter needs a real
   `D3D12CreateDevice`, which Windows 7 cannot serve), finds none usable,
   and therefore plans **GL only** for the real instance. The empty
   `FailedToCreateSurfaceForAnyBackend({})` map means exactly that: no
   backend instance survived `Instance::new`. The GL (WGL) backend
   initialization then fails **silently**: in log11 it got as far as
   resolving the core wgl functions (so `wglCreateContext` and
   `wglMakeCurrent` both worked), and in log12 the core-function
   resolution failures are gone (the patch-0012 fallback works), yet the
   backend still dies - the failing call is beyond the point the VxKex log
   can see today (most likely the versioned context negotiation through
   `wglCreateContextAttribsARB`).

**What patch 0013 adds:**

1. `KxDx` now interposes `wglCreateContext` and `wglMakeCurrent`
   (previously plain forwarders) and logs their failures with
   `GetLastError()`.
2. `wglGetProcAddress("wglCreateContextAttribsARB")` now returns a
   logging trampoline which writes the requested OpenGL version/profile
   and the driver's answer (context handle or NULL) into the log - the
   next NoteCraft log will show exactly which context request fails.
3. `KxDx` logs which step inside the `IDXGIFactoryMedia` creation failed
   (the inner `CreateDXGIFactory` call vs. the proxy wrap), settling the
   remaining E_NOINTERFACE curiosity.
4. `KxUser`'s `Ext_CreateWindowExW` writes a one-time activation marker
   ("KxUser is interposing CreateWindowExW in this process") so that any
   future log immediately shows whether the patched kxuser.dll is really
   loaded in that process.

**Procedure:**

1. Redeploy (all Kex64 DLLs, no VxKex-enabled app running), verify
   VxlView's first line reads **1.2.3.2387** and that **both**
   `kxdx.dll` **and `kxuser.dll`** report file version 2387. The old
   install can leave an in-use DLL un-replaced; if the version does not
   update, delete the Kex64 directory contents and reinstall.
2. **Zed**: keep `GPUI_DISABLE_DIRECT_COMPOSITION=1` set, run it. The log
   must show the `KxUser is interposing CreateWindowExW` marker (proof the
   hook is loaded) and the `removed the Windows 8+ extended style`
   entry; then one `Served IDXGIFactory2::CreateSwapChainForHwnd on
   Windows 7 ...` entry per window. If the marker is absent while Zed
   still fails with 0x80070057, the kxuser.dll in Kex64 is stale - fix
   the deployment first.
3. **NoteCraft**: run it once and send the VxKex log. The new entries to
   look for: `wglCreateContextAttribsARB(major=..., minor=...,
   profile=..., flags=..., share=...) returned context 0x...` (one line
   per version tried, 4.6 down to 3.3) - the line where the returned
   context is `0x0000000000000000` (or the absence of all lines) marks
   the exact failure.
4. **NoteCraft, second capture** (in addition to the VxKex log): set
   `RUST_LOG=debug` in the environment, run NoteCraft, then attach
   `%APPDATA%\NoteCraft\notecraft.log`. The app routes wgpu's debug
   messages there, so it will contain the literal backend failure text
   (for example "unable to create OpenGL context"), which together with
   the new kxdx entries names the failing call for the next patch.

## Verifying the deployed build is current

The build number is **1.2.3.2392** as of patch 0027 (2391 for 0026, 2390 for 0025,
the number having been bumped out-of-tree on the build machine; 2387 for
0013, 2386 for 0012, 2385 for 0011; 2384 before that). After
redeploying:

1. VxlView's first line for every application must read
   `The VxKex version is 1.2.3.2392 (Debug)`. A log still showing an
   older number is running stale DLLs.
2. **Every** application log must contain the line
   `KxDx build marker: VxKex 1.2.3.2389 + win7-fixes patch 0015 ...`
   as soon as kxdx.dll is loaded. This line is printed by kxdx.dll
   itself, so it proves the freshness of that one DLL no matter what the
   rest of the deployment is: a log which shows the new number in the KexDll
   banner but no "KxDx build marker" line is mixing an old kxdx.dll
   into a new install (exactly the failure mode of the log15 round).
3. A WER APPCRASH fault module must report version `1.2.3.2392`.
4. Check the **file version of every DLL you care about** in
   `D:\Program Files\VxKex\Kex64` (kxdx.dll, kxuser.dll, ...), not
   just one of them: an in-use DLL can silently stay behind during an
   upgrade.
4. If a reinstall does not update the files (an in-use DLL can block a
   copy), update the Kex64 directory directly from the CI artifact
   `VxKex-raw-x64-Debug-<sha>` (fresh x64 DLLs, PDBs and map files), with
   no VxKex-enabled application running, or delete the Kex64 directory
   contents and reinstall.

## Diagnostics - reading the VxKex log (VxlView)

The debug build of VxKex records every failure the shim layer sees. After
applying patch 0007, use this procedure when an application still misbehaves:

1. Clear the log (VxlView), run the application, refresh the log.
2. `Failed to resolve <name> (#0) from <DLL>` entries are import
   resolutions that failed. Two flavors:
   - The DLL is a VxKex extended DLL (`kxbase`, `kxuser`, `kx`, `kxdx`...):
     the fix belongs in the series - send the entry.
   - The DLL is a real Windows 7 DLL (`GDI32.dll`, `dwmapi.dll`,
     `nvoglv64.dll`...): VxKex cannot supply the export without adding a
     new DLL redirect. If the entry appears and the application still
     works, it is a harmless probe. If the application exits right after
     it, the import is being called - send the entry and a redirect plus
     stubs will be added.
3. `warning:` entries naming a function (`IDXGIFactoryMedia::...`,
   `IRandomAccessStream::GetRuntimeClassName`, ... are the new ones from
   patch 0007) mean the application called a shimmed capability which is
   not available on Windows 7 - the call failed with `E_NOTIMPL`, but the
   application kept running. These name exactly which feature will be
   missing in that session.
4. `error:` entries (`Failed to create ...`) name the call which failed
   and the HRESULT. With the patch 0007/0008 logging in place, every
   failure path in the badrelmers modules which used to fail silently now
   leaves one of these entries.
5. A WER `APPCRASH` with exception code `c0000420` in a VxKex extended
   DLL used to be a debug-build `ASSERT` (an `int 2C` whose `DbgPrint`
   never reaches the VxKex log). Patch 0008 removed every such site from
   KxDx; if another extended DLL (`kxbase`, `kxuser`, `kx`, ...) crashes
   this way, send the faulting DLL name and offset and the same
   conversion will be applied there.

## Zed-specific diagnostics (silent exit)

Zed exits cleanly at startup (no WER dialog, no VxKex log entries): the
exit happens inside the application, so the reason is in Zed's own
output, not in the shim layer. To capture it:

1. Run it from a console with redirection:
   `"E:\_TODO\+TODO\Zed\Zed.exe" > zed-stdout.txt 2> zed-stderr.txt`
   then read `zed-stderr.txt` (Rust panics print the message and the
   failing call there).
2. Check `%LOCALAPPDATA%\zed\log\Zed.log` (Zed's own log; on some builds
   `%LOCALAPPDATA%\Zed\logs\`).
3. Run `echo %ERRORLEVEL%` afterwards: `101` is a Rust panic, `0` a
clean early return (a deliberate version/capability check Zed made).

Send the stderr text or the log tail and the missing call will be added
to the series the same way `FlsGetValue2` was.

## Known limitations (patches 0004-0011)

- `ActivateAudioInterfaceAsync` ignores the device interface path (the
  default render endpoint is activated instead) and does not forward the
  activation PROPVARIANT; the completion callback arrives on the worker
  thread. Windows 7 supports `IID_IAudioClient` this way; interfaces added
  in Windows 8+ (e.g. `IAudioClient2`) fail with `E_NOINTERFACE`, which the
  caller receives as the activation result.
- `ReadAsync`/`WriteAsync` can only fill an `IBuffer` which answers a
  `QueryInterface` for `IMemoryBufferByteAccess` (the documented interop
  path). Buffers which do not are rejected with `E_NOINTERFACE`.
- The `IAsyncOperationWithProgress`-shaped objects returned by
  `ReadAsync`/`WriteAsync` answer `QueryInterface` for `IAsyncInfo` but
  not for the generic instantiation GUIDs (they are computed GUIDs;
  callers receive the operation pointer directly from the method).
- `CreateStreamOverRandomAccessStream` only accepts random access streams
  which were produced by this module (foreign implementations cannot be
  driven synchronously on Windows 7).
- `GetRuntimeClassName` returns `E_NOTIMPL` on the WinRT objects (no
  HSTRING on Windows 7); patch 0007 added a log warning on every such
  call.
- `IDXGIFactoryMedia` is served as a proxy whose two media methods
  (composition surface handle swap chains) return `E_NOTIMPL` with a log
  warning - there is no DirectComposition on Windows 7. `QueryInterface`
  on the proxy serves `IUnknown`, the media IID and (since patch 0008)
  the `IDXGIFactory0..7` IIDs via the normal factory proxy.
- `gdi32` and `dwmapi` are still not redirected; instead, the three
  Windows 8+ exports which the NVIDIA driver probes at GL init
  (`D3DKMTCheckExclusiveOwnerShip`, `D3DKMTChangeSurfacePointer`,
  `DwmIsNonClientRenderingEnabled`) are served as harmless stubs from the
  `KexLdrGetProcedureAddressEx` funnel (patch 0010). Each stub returns a
  benign failure; the probes resolve now and the failure warnings are
  gone. `DrvSwapMultipleBuffers` (probed from `nvoglv64.dll` itself) is
  left as-is - it is the driver's own optional export.
- CoreMessaging's remaining flat exports (`GetDispatcherQueueForCurrentThread`,
  `CreateDispatcherQueueForCurrentThread`) are not implemented: their flat
  signatures are undocumented and no application import of them has been
  observed. If a loader reports one of them, send the dialog text and it
  will be added.

- **Direct Manipulation (patch 0016)** is served as inert in-process
  stubs: precision-touchpad pan/zoom gestures are never delivered (they
  are the only capability the applications use Direct Manipulation for);
  ordinary mouse-wheel scrolling is unaffected. `IDirectManipulationManager3`
  is not served - only the Manager/Manager2/UpdateManager/Viewport/Viewport2
  layouts are verified; requests fail with `E_NOINTERFACE` and a log
  warning. After deploying patch 0016, remove the standalone stub from the
  earlier round (`dmanip-stub.dll` next to Zed + its
  `HKCU\Software\Classes\CLSID\{54E211B6-...}` registration, deleted by
  `dmanip-stub-uninstall.reg`) - the in-process interception runs before any
  registry lookup, so the old entry is dead weight which can only confuse
  future diagnosis.

## Testing after patch 0014 (core profile WGL + swap chain fallback)

1. **NoteCraft**: run `notecraft.exe` as before (no `WGPU_BACKEND` needed).
   The app's GL backend should now initialize: the VxKex log contains the
   "driver refused the core profile request without a version ...
   An OpenGL 4.x core profile context was created instead" entry right
   after the first `wglCreateContextAttribsARB(major=0, minor=0...)` line,
   and the window should open and render through the OpenGL driver.
   If it still fails, send the VxKex log plus `notecraft.log`; the new
   entries name the exact version that was refused.
2. **Zed**: keep `GPUI_DISABLE_DIRECT_COMPOSITION=1` set. The swap chain
   is now served through the legacy Blt-model translation (logged as
   "Served IDXGIFactory2::CreateSwapChainForHwnd on Windows 7 ...") even
   when the system DXGI 1.2 runtime refuses the flip model first, and the
   buffer count is clamped from three to two (logged). The window should
   open and render through the D3D11 device.
3. The `Served IID_IDXGIFactoryMedia through the IDXGIFactoryMedia proxy
   object (WrapDXGIFactoryMedia returned 0x...)` entry now states the
   wrap HRESULT on every NoteCraft run; the earlier
   `Failed to create DXGI factory: {41E7D1F2...}` line should be gone
   (the media proxy is no longer allowed to fail the creation call).


## Testing after patch 0015 (the Flags fix - the Zed 0x887A0001 root cause)

The log15 round (clean reinstall of 1.2.3.2388) proved the 0014 build was
current and its fallback fired, and then revealed the real bug: the legacy
translation itself failed with 0x887A0001 because it passed an
**uninitialized `Flags` field** to `IDXGIFactory::CreateSwapChain` (every
other field of the legacy description was assigned; `Flags` was left as
stack garbage). Patch 0015 zeroes the description, logs the full request
and the exact legacy parameters, and retries once with canonical BitBlt
parameters if the translated request is still refused.

1. **Zed** (with `GPUI_DISABLE_DIRECT_COMPOSITION=1`): the window should
   finally open. In the VxKex log, in order:
   - `KxDx build marker: VxKex 1.2.3.2389 + win7-fixes patch 0015 ...`
   - `IDXGIFactory2::CreateSwapChainForHwnd on the system DXGI 1.2
     runtime failed with 0x887a0001; falling back ...` (unchanged)
   - `CreateSwapChainForHwnd translation for window 0x...: the caller
     requested 1x1, format 87, ... serving it as a legacy DISCARD swap
     chain with SampleDesc ... flags 0x00000000.`
   - `Served IDXGIFactory2::CreateSwapChainForHwnd on Windows 7 by
     creating a legacy Blt-model swap chain ...`
   If the window still does not open, the new log lines name both
   HRESULTs of the two creation attempts - send them.
2. **The reference test**: run
   `kxdx_swapchain_translation_reference_x64.exe` with VxKex enabled -
   the `CreateSwapChainForHwnd(FLIP_SEQUENTIAL)` / `(FLIP_DISCARD)` lines
   should now print `[ OK ]` (the requests are served by the fixed
   translation inside kxdx.dll) instead of `0x887A0001`. Without VxKex
   the same lines keep failing - that is the native Windows 7 behavior.

## Quick deployment - prebuilt kxdx.dll overlay (patch 0015)

A binary build of the patched kxdx.dll is delivered in
`kxdx-win7-fixes-0015-overlay.zip` (built with the llvm-mingw toolchain
from the patched tree; only kxdx.dll changes, no other component of the
deployment is touched).

1. Close every VxKex-enabled application (Zed, NoteCraft, ...).
2. Copy `kxdx.dll` from the zip's `Kex64/` folder over
   `D:\Program Files\VxKex\Kex64\kxdx.dll`.
   Optionally copy `Kex32/kxdx.dll` over the 32-bit VxKex directory
   (`...\VxKex\Kex32\kxdx.dll`, wherever the (x86) install put it) -
   only 32-bit applications use it.
3. Keep a copy of the old DLL (rename it `kxdx.dll.2388`) the first time,
   so you can roll back by renaming back if anything regresses.
4. Run Zed again and export the log: the `KxDx build marker: VxKex
   1.2.3.2389 + win7-fixes patch 0015` line is the proof that the new
   file is in place (its absence means the copy did not land or an
   in-use copy blocked it - see the verification section above).

The overlay binary imports only `kexdll.dll`, `kexw32ml.dll`,
`ntdll.dll`, `dxgi.dll`, `d3d11.dll`, `opengl32.dll`, `ole32.dll`,
`msvcrt.dll` and `kernel32.dll` - all present in every Windows 7
VxKex deployment - and exports the complete kxdx surface (the same
def-file entry set as the MSVC build, including the 786 import
forwarders and the d3d12 ordinals). It carries no version resource
(right-click -> Properties -> Details shows nothing); the log marker is
the intended freshness indicator. When the full CI/VS2010 build of
patch 0015 is deployed later, the overlay copy is simply replaced by it.

## Testing after patch 0016 (Direct Manipulation served inside KxCom)

1. Rebuild and redeploy the whole Kex64 directory (the change is in
   `kxcom.dll`; `KexDll` and the GUI tools also changed).
2. Remove the standalone stub from the earlier round first, or at least
   do not rely on it: run `dmanip-stub-uninstall.reg` (deletes the
   `HKCU\Software\Classes\CLSID\{54E211B6-...}` key) and delete
   `dmanip-stub.dll` from the Zed folder. The KxCom interception runs
   before any registry lookup, so the stub is ignored either way - but a
   stale `The DLL dmanip-stub.dll was mapped` log line would mislead the
   next diagnosis round.
3. Start Zed with VxKex enabled. The VxKex log must contain
   `Served the Direct Manipulation stub class DirectManipulationManager`
   (with the IID `{FBF5D3B4-...}`) instead of the foreign stub's DLL
   mapping entry, and Zed must reach window creation without the
   "initializing Direct Manipulation" failure.
4. The "Disable Direct Manipulation support" checkbox is on the Explorer
   property sheet and the VxKex Loader options panel; with it enabled
   (checked), the stub is bypassed and the log entry from step 3
   disappears, reproducing the pre-0016 behavior.

## Testing after patch 0017 (the ConPTY agent finally shipped)

The log18 round proved that patch 0001's agent executable was built by CI
but never packaged: `makesfx.bat` did not list `KexConPTY.exe`, so the
setup archive never carried it, and `CreatePseudoConsole` failed with
`error 2` (file not found) when it tried to spawn
`<VxKex dir>\KexConPTY.exe` - which made Zed's terminal creation crash.

1. Rebuild; the SFX step now packs the agent (and the raw x64 CI artifact
   carries `KexConPTY.exe` as well, for direct drop-in updates).
2. Install from the new setup executable and verify that
   `KexConPTY.exe` is present in the VxKex installation directory root
   (`D:\Program Files\VxKex\KexConPTY.exe`), not in `Kex64`.
3. Start Zed with VxKex enabled and open the integrated terminal: the
   log18 `Failed to start the ConPTY agent ... error 2` entry must be
   gone, and the terminal pane must show a working shell. The
   `powershell.exe -NonInteractive -NoProfile -Command "Set-Location ...;
   & zed.exe --printenv"` process which also appears in the log is Zed's
   environment probing (it re-executes itself under the default shell to
   collect a login-shell environment; it is unrelated to the terminal
   shell setting), and `Zed.exe --crash-handler <dir>` is Zed's standby
   crash-handler process - both are expected and harmless.

## Patch 0019 - ConPTY terminal crash instrumentation

When a terminal panel opens, Zed dies instantly after the pseudo console
is created. `0019-kxbase-conpty-diagnose.patch` adds
`KexLogDebugEvent` instrumentation at every step of the ConPTY path in
`KxBase/conpty.c` (pure logging, no behavior change) so the next crash
log pinpoints the faulting call. Delivered alongside:
`conpty-probe.c` (a standalone reproducer of Zed's exact terminal
spawn sequence with per-step progress logging - build with
`cl /W4 conpty-probe.c /link kernel32.lib` and run under VxKex) and
`README-CONPTY-CRASH.md` (the full log analysis and the artifacts to
collect with the next crash: redirected stderr, `zed.log`, the Event
Viewer Application-Error entry with the exception code, and the new
VxKex debug log).

## Patch 0020 - the resize/close access violation

When a terminal panel opened and got its first real size, Zed died with
an access violation inside `kxbase.dll`: `ResizePseudoConsole` and
`ClosePseudoConsole` both send their control message to the KexConPTY
agent with a synchronous `WriteFile` whose lpNumberOfBytesWritten was
NULL - and on Windows 7 that parameter is dereferenced even for
synchronous writes (the kernel writes the byte count through it).
0020 passes a real byte-count variable in both functions.

Verified by the conpty-probe v3 run (log22): the full sequence -
create, attribute, CreateProcessW, pty output with the `ver` text,
resize, close - survives, and ResizePseudoConsole now returns 0x00000000
instead of faulting. (The v3 probe also fixed the exception reporter's
module attribution - v2 labeled every fault above kxbase's base as
kxbase, which is why the log22 crash showed as
"kxbase.dll+0x1f6f1b44" instead of KERNELBASE.dll+0x1b44.)

1. Rebuild and redeploy `Kex64` (kxbase.dll changes).
2. Re-run conpty-probe: the Resize and Close stages must pass.
3. In Zed, open the terminal - with only 0020, Zed still dies at
   UpdateProcThreadAttribute; that is what 0021 fixes.

## Patch 0021 - UpdateProcThreadAttribute: accept both HPCON conventions

With 0020 installed, Zed still crashed opening a terminal, this time
inside kxbase itself: WER reported fault module `kxbase.DLL`, exception
`c0000005`, offset `0x1872` - the `Object->Magic` read inside
`ConptyIsValidPseudoConsole`, reached from
`Ext_UpdateProcThreadAttribute`. The VxKex log of the crashing session
ends at `CreatePseudoConsole: returning S_OK to the caller` and never
shows the `PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE specified` entry, and the
probe v3's deliberate garbage-value stage faulted at exactly the same
RVA - pinning the faulting instruction.

The cause: alacritty (Zed's terminal backend) passes the HPCON itself
as lpValue - the Microsoft ConPTY sample convention, also used by
Windows Terminal - while the old kxbase code read the HPCON as
`*(HPCON *) lpValue` (the documented "lpValue points at the value"
contract). Under the sample convention that reads the object header
(`Magic | AgentPid << 32`) as the HPCON, and validating that garbage
pointer is the access violation that kills Zed.

0021 adds `ConptyPseudoConsoleFromAttributeValue` (conpty.c): both
conventions are accepted - the value itself, and the HPCON behind the
pointer - and each candidate is validated under a VirtualQuery
readability guard, so a bogus attribute value is ignored (and answered
with TRUE) instead of faulting the process.

1. Apply 0021, rebuild and redeploy `Kex64` (conpty.c, process.c and
   kxbasep.h change).
2. Rebuild conpty-probe v4 (`cl /W4 /D_CRT_SECURE_NO_WARNINGS
   conpty-probe.c /link kernel32.lib`) and run it: the new stage 5b -
   `UpdateProcThreadAttribute (sample convention)` - must return 1
   without crashing (it faults at `kxbase.DLL+0x1872` on a build without
   0021, exactly like Zed does), and the BaselineKernel32 garbage-value
   stage must also stop faulting.
3. In Zed, open the integrated terminal: the shell must appear and stay
   alive across resizes. The VxKex log must now contain the
   `PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE specified. Pseudo console: %p`
   entry right after `CreatePseudoConsole: returning S_OK to the
   caller`, followed by the `Ext_CreateProcess` shadow lookup entries.
4. If anything still fails, collect: conpty-probe.log, the Zed VxKex
   debug log, `Zed.log` and the WER report text.

## Testing after patch 0022 (the ConPTY client std handles)

The log25 round: with 0021 installed, Zed.exe no longer crashes, the
terminal panel opens - and the spawned powershell.exe dies after about
two seconds with WER CLR20r3 (faulting assembly
System.Management.Automation, FatalError). psenv-probe's ConPTY stage
passed cleanly in the same session, and the environment-detection
PowerShell (plain STARTUPINFO) survived too - the victim was only the
terminal shell. alacritty passes STARTF_USESTDHANDLES with all three
std handles NULL; Windows 10's ConPTY machinery overwrites those nulls
with the pty's std devices, Windows 7 + this emulation did not, so the
client had no std handles at all and the .NET Console class took
PowerShell down (CLR20r3).

1. Apply 0022, rebuild and redeploy `Kex64` (conpty.c changes).
2. Rebuild psenv-probe v2 and run it BEFORE installing 0022: stage E
   (the ConPTY shell spawned with STARTF_USESTDHANDLES and null
   handles - the exact alacritty form) must crash the powershell the
   same way Zed does, while stage D (no flag) exits 0. Then install
   0022, run it again: stages D and E must both exit 0 now.
3. In Zed, open the integrated terminal: the PowerShell banner must
   appear and a prompt must come up. The VxKex log must contain the new
   `ConptySpawnClientProcess: client requested STARTF_USESTDHANDLES
   with null handles; clearing the flag so the client's console
   supplies std handles` entry during the client spawn.
4. If the shell still dies, the dump instructions apply: either upload
   the small minidump produced after the LocalDumps-Mini.reg switch, or
   run DumpInfo.ps1 against the existing big dump and upload its output
   text file.

## Testing after patch 0023 (uxtheme / OpenThemeDataForDpi)

The log27 round: rscode (github.com/rokartur/rscode, an Electron / VS Code
fork) refused to start - the VxKex hard error handler logged
STATUS_ENTRYPOINT_NOT_FOUND naming OpenThemeDataForDpi in uxtheme.dll, a
Windows 10 1607 export which the Windows 7 uxtheme.dll does not have, and a
static import which the loader resolves before any rscode code runs.

1. Apply 0023, rebuild and redeploy both `KexDll` (redirects.h) and
   `KxUser` (uxtheme.c, kxuser.def, the vcxproj wiring) into `Kex64` (and
   `Kex32` if you build it).
2. Run rscode: it must get past the entry-point failure and reach its
   window. If another "procedure entry point could not be located" hard
   error appears for a different API, note the DLL and the function name
   from the VxKex log (the hard error entry lists them) - Electron apps
   can carry more Windows 10 imports, and each one gets the same treatment
   in the next patch.
3. Sanity-check the redirection against apps that already work: any other
   Chromium/Electron app (Firefox, Chrome-based browsers) and any themed
   Win32 app must still render themed UI - the forwarder set is a superset
   of the Windows 7 uxtheme export table, so nothing that resolved before
   the redirection may change behavior.

## Testing after patch 0024 (scrollback + client termination)

1. Apply 0024, rebuild and redeploy `KexConPTY.exe` (the agent is a
   standalone exe; nothing else changes).
2. In Zed's terminal panel, run something with a burst of output - `dir
   /s` or `Get-Process` - more rows than the panel is tall. The scrollbar
   must fill in, mouse wheel (and Shift+PageUp) must scroll back to the
   old lines, and new output must keep arriving at the bottom while
   scrolled-up.
3. Close Zed entirely while a shell is sitting at a prompt, then check
   Task Manager: powershell.exe (and KexConPTY.exe) must be gone within
   about a second. Close only the terminal panel (which routes through
   ClosePseudoConsole) and verify the same.
4. The unchanged paths: `exit` inside the shell must still end the
   session cleanly, and resizing the panel must still reflow the console.
5. If scrollback still does not grow in Zed after this, then the
   remaining gap is in Zed's terminal view itself, not in this layer -
   the agent's output stream then demonstrably carries the scrolls, and
   that would be an upstream Zed issue to file (test the same KexConPTY
   stream against another terminal to prove it).


## Testing after patch 0025 (rscode APIs, phantom scrollback, GUI long paths)

Build and redeploy, per component:

- **KexDll** (kexldr.c, stubapi.c): `KexDLL.dll` in Kex64.
- **KxBase** (synch.c, kxbase.def): `kxbase.DLL` in Kex64.
- **KexConPTY** (vtoutput.c): `KexConPTY.exe`.
- **KexCfg + KxCfgHlp** (cmdline.c, elevate.c): `KexCfg.exe` and
  `KxCfgHlp.dll`. The property sheet runs inside explorer.exe and loads
  KxCfgHlp.dll, so restart explorer (or re-log-on) after copying these,
  or the old code is still in memory and the GUI test below will use it.

Then:

1. **Terminal (Zed)**: run a burst of output (`dir /s`, `Get-Process`).
   The scrollback must grow by roughly the number of scrolled rows - not
   hundreds of blank lines. Leave the shell sitting idle at a blank
   prompt for a minute: the scrollbar must NOT creep upward while
   nothing happens. Scroll up: what you scroll through must be real
   history. Type at the bottom: the echo must appear within a poll
   (~10 ms), including after scrolling back down.
2. **rscode**: run it. The VxKex log must show the 0025 marker
   `Dynamically loaded api-ms-win-core-fibers-l1-1-1 as kxbase after the
   direct load failed`, and no more `InitializeCriticalSectionEx`
   warnings. If rscode still fails, note the exact text of the
   missing-API message and send the VxKex logs of its child processes
   (the extension host runs on Bun; every child writes its own .vxl) -
   that identifies the next entry point.
3. **GUI enable with a long path**: right-click an application with a
   path of 100-250 characters -> Properties -> the VxKex page -> check
   "Use VxKex" -> OK. The IFEO key must appear immediately (the key is
   named after the exe's base name; its `FilterFullPath` value must hold
   the full long path). The same must now work from KexCfg's Add button.
   The `KexCfgTask-*.dat` file which briefly appears in `%TEMP%` must be
   gone after the task runs. Short paths and the CLI must keep working
   exactly as before.

## Testing after patch 0026 (rscode dbghelp APIs, the invisible input line, Ctrl-C, console hardening)

Build and redeploy, per component:

- **KexDll** (stubapi.c): `KexDLL.dll` in Kex64.
- **KexConPTY** (agent.c, conptyag.h, vtinput.c, vtoutput.c):
  `KexConPTY.exe`.

Then:

1. **rscode**: run it. The VxKex log must show the 0026 stub marker
   `Served a stub for the Windows 8+ export "SymFromInlineContextW"`,
   and rscode must get past the point where it died in log29 (the
   twenty-one failed lookups). If it still fails, send the new VxKex
   debug log - the next missing API, if any, is what the log will say.
2. **The invisible input line**: open a terminal in Zed, run enough
   output to reach the bottom (`Get-Process` twice is enough), then
   type a command and press Enter. The typed text and the result must
   appear immediately - not one Enter later. Type a few more commands
   in a row: each must appear as it happens.
3. **Ctrl-C**: press Ctrl-C at the powershell prompt: the line must be
   discarded (new prompt). Run `ping -t 127.0.0.1` and press Ctrl-C:
   the ping must stop.
4. **Esc key**: press Esc at the prompt (with some text typed first):
   the line must clear immediately, not on the next key.
5. **Paste**: paste a 50+ line block into the prompt: nothing may be
   lost (a partial paste previously lost the tail whenever the console
   input buffer filled).
6. **Resizes**: drag the Zed terminal pane around and make it big and
   small; open a second pane and back. Output, echo, and selection must
   stay aligned to the pane's grid - the console is now forced to the
   requested geometry (window and buffer) by a verified three-step
   resize.
7. **If anything still misbehaves**: set the environment variable
   `KEXCONPTY_DIAG=1` (system-wide, so the agent - a child of Zed -
   inherits it; or in the shell that launches Zed), reproduce the
   glitch, close the terminal, and send
   `%TEMP%\KexConPTY-diag-<pid>.log` (one file per terminal pane; the
   pid matches KexConPTY.exe in Task Manager). It records the console
   geometry, the grid the renderer used, the emitted VT bytes, and the
   input counters per cycle - that file alone settles any remaining
   "the terminal shows something other than the console" report.

## Testing after patch 0027 (rscode's DirectWriteTextSystem, the terminal regression round)

Build and redeploy, per component:

- **KexDll** (ashinit.c): `KexDLL.dll` in Kex64.
- **KexConPTY** (agent.c, conptyag.h, vtinput.c, vtoutput.c):
  `KexConPTY.exe`.

Then:

1. **rscode**: run it. The VxKex log must show
   `App-Specific Hack applied for rscode.exe (gpui process, Windows 10
   DWrite)` and `dwrw10.dll` being mapped (NOT
   `D:\Windows\system32\dwrite.dll`), and rscode must get past the
   `Error creating DirectWriteTextSystem` panic. The stub markers from
   0026 (`SymFromInlineContextW` etc.) keep appearing as before. If
   rscode now fails further along, send the new VxKex log and the exact
   panic text - the log's `dwrw10.dll` line is the proof this fix is in
   place.
2. **Terminal, session start**: open a terminal in Zed. The pane must
   come up at the right size immediately (not small until the first
   keystroke) and the shell banner and prompt must be visible. Type:
   every keystroke must echo as it happens.
3. **Terminal, resize**: drag the pane border around, make it very
   small and very large, and confirm the shell (echo of `mode con` or
   any output) stays visible and aligned at every size; no state where
   output or typed text is invisible until the next resize.
4. **Ctrl-C**: press Ctrl-C at the PowerShell prompt: the line must be
   discarded and a fresh prompt must appear which still accepts input
   (this was broken: after the double signal the prompt swallowed
   keystrokes). Run `ping -t 127.0.0.1` and press Ctrl-C: the ping must
   stop.
5. **The `\` leak**: click into another pane and back (focus events);
   no stray `\` character may appear in the shell's input line.
6. **If anything still misbehaves**: `KEXCONPTY_DIAG=1` as before and
   send `%TEMP%\KexConPTY-diag-<pid>.log` - it now survives resizes too.

## Patch 0028 notes

- The gpui detection is now **generic** (import signature: dwrite +
  dcomp + d3d11 + dxgi + imm32 imported by the one binary). Any gpui
  application - present or future - is covered without editing VxKex.
- `GPUI_DISABLE_DIRECT_COMPOSITION=1` is set automatically for every
  detected gpui process; the manual environment variable is no longer
  required for Zed (it still works if set, simply redundant).
- Zed terminal: text selection works (the renderer no longer emits a
  cursor sequence on every poll); scroll-eaten text self-heals (DSR
  cursor-position verification after each emitted scroll); Ctrl-C
  aborts cooked-mode prompts like `date` (CTRL_C_EVENT delivered in
  every mode).

## Patch 0029 notes

- **If 0028's zip was applied and the build failed with C2231 in
  `vtoutput.c` (1147/1148)**: 0029 fixes exactly that - apply this
  patch on top and rebuild; the rest of 0028 was audited and is clean.
- Two 0028 comments cited winpty for techniques it does not use for
  those purposes (output DSR sync, a resize small-font step); the
  comments now state what the code actually does. The code itself was
  never wrong - only the citations.

## Patch 0030 notes

- **If build 2394 broke every VxKex-watched application at startup
  (STATUS_APP_INIT_FAILURE / 0xc0000142, logs end after "Successfully
  initialized DLL rewrite subsystem")**: 0030 fixes exactly that. The
  0028 gpui import-signature detection called
  `RtlImageDirectoryEntryToData` with NULL for the Size out-pointer
  and used `RtlEqualString`, neither previously exercised anywhere in
  KexDll's DllMain path; it faulted on real Windows 7 and, because the
  detection runs for every watched process, it killed them all.
- The walk is rebuilt on the dllrewrt.c idiom (optional-header data
  directory + `RVA_TO_VA` + `StringEqualIA`) and the whole detection is
  inside an exception guard: even a malformed image can no longer take
  the process down - on a fault the hack is skipped and the process
  starts normally.
- After applying 0030 (build 2395) the expected log sequence is:
  "Successfully initialized DLL rewrite subsystem" ->
  "App-Specific Hack applied for <exe> (gpui process, Windows 10
  DWrite)" for Zed/rscode, and normal startup for everything else.

## Testing after patch 0031

1. **Ferrite** (`ferrite-portable-windows-x64\ferrite.exe`, VxKex
   enabled): it must start and render again. The regression was in
   the WGL trampoline (patch 0014's logging interposition):
   `wglGetProcAddress("wglCreateContextAttribsARB")` returns NULL on
   Windows 7 until a context is current, and ferrite creates its FIRST
   context through `wglCreateContextAttribsARB` - upstream VxKex
   answered NULL here (apps fall back to plain `wglCreateContext` and
   run), while our trampoline answered NULL *after* being called, and
   ferrite exited. 0031 bootstraps a temporary context to resolve the
   driver entry point, and if even that fails, serves a plain
   compatibility-profile context instead of failing. The log shows
   either the bootstrap information event or the fallback warning.
2. **The "Disable Direct Manipulation support" checkbox must now
   persist**: check it in the Explorer property sheet (or the VxKexLdr
   "More options" panel - its handler was missing entirely and is now
   wired too), OK/Apply, reopen - still checked; uncheck, OK, reopen -
   unchecked. The value travels through the whole chain now:
   checkbox -> configuration -> elevated KexCfg handoff
   (`/DISABLEDIRECTMANIPULATION:<boolean>`, new parameter) ->
   registry. The 0016 delivery documented the parameter but never
   implemented it - the GUI wrote it nowhere.
3. **The terminal cursor must sit where the console cursor is**: open
   a Zed terminal with a four-line shell banner - the cursor belongs
   next to the prompt, not on the last row. The renderer now ends
   every cycle which produced output with a CUP to the console cursor
   (row repaints park the cursor mid-screen; previously a cycle which
   repainted but whose console cursor didn't move could skip the final
   CUP and leave the terminal cursor parked on the bottom row).
4. **Idle CPU**: an idle terminal (Zed or rscode, nothing happening)
   must drop from the constant ~4% to noise: the poll is 25 ms (winpty
   parity, was 10 ms) and a cycle whose cursor, window and geometry
   are unchanged skips the full-screen `ReadConsoleOutputW` + diff
   entirely (a full scrape still runs every ~200 ms for in-place
   redraws). Typing must still render within a frame.
5. **Selection in the Zed terminal** should not regress (idle cycles
   are still byte-silent); if the first-rows-only selection quirk is
   still there, set `KEXCONPTY_DIAG=1`, reproduce it, and send
   `%TEMP%\KexConPTY-diag-<pid>.log` - the per-cycle geometry, cursor
   and grid data is what will pin it.
