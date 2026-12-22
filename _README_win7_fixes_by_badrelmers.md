# VxKex Windows 7 fixes by badrelmers - readme

This is the documentation for the win7-fixes patch series. See
`_CHANGELOG_win7_fixes_by_badrelmers.md` for the complete list of changes.

## What this is

A series of patches on top of upstream VxKex 1.2.3.2383 (commit `c8cc15d`)
which makes modern applications start and work on Windows 7:

- **ConPTY** (the Windows 10 pseudo console) - makes Zed's and VS Code's
  integrated terminals work (patch 0001).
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

Additional per-topic documentation: `README-CONPTY.md` (ConPTY and the
D3D11 interop, at the repository root) and
`README-COREMESSAGING.md` (patch 3, delivered alongside patch 3).

## How to apply

### Option 1 - git patches (chained)

Apply the patches in the numbered order, each on top of the previous one:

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

## Testing after patch 0012 (Zed and NoteCraft round)

1. Redeploy and verify the version markers first (see the previous
   section; the build is now **1.2.3.2386**). The stale-kxdx symptom from
   the patch-0011 notes (the `Failed to create DXGI factory:
   {41E7D1F2-...}` entry) is worth eliminating before judging this round:
   check that `D:\Program Files\VxKex\Kex64\kxdx.dll` reports file
   version 2385/2386.
2. **NoteCraft**: run it. The VxKex log must no longer contain the
   `Failed to resolve "wglCreateContext" ...` block (the core wgl
   functions now resolve from opengl32.dll through
   `Ext_wglGetProcAddress`), and NoteCraft should open its window
   (rendered through the NVIDIA OpenGL driver). `WGPU_BACKEND=gl` forces
   the GL backend only if you want to exclude DX12 attempts from the
   log.
3. **Zed**: set the user (or system) environment variable
   `GPUI_DISABLE_DIRECT_COMPOSITION=1`, then run Zed. The VxKex log must
   show one `CreateWindowExW: removed the Windows 8+ extended style
   WS_EX_NOREDIRECTIONBITMAP ...` information entry (kxuser) and one
   `Served IDXGIFactory2::CreateSwapChainForHwnd on Windows 7 ...`
   information entry (kxdx) per window. If Zed stops elsewhere, capture
   its stderr the usual way and send the text.

## Verifying the deployed build is current

The build number was 2384 for the whole series so far, which made a stale
DLL indistinguishable from a fresh one. As of patch 0011 the build is
**1.2.3.2385**. After redeploying:

1. VxlView's first line for every application must read
   `The VxKex version is 1.2.3.2385 (Debug)`. A log still showing 2384 is
   running stale DLLs.
2. A WER APPCRASH fault module must report version `1.2.3.2385`.
3. The `Failed to create DXGI factory: {41E7D1F2-...}` entry is a second
   freshness marker: with the patch-0007+ code it cannot occur (machine
   verified - see the changelog for patch 0011). If it appears, the
   `kxdx.dll` in `D:\Program Files\VxKex\Kex64` is older than patch 0007.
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
