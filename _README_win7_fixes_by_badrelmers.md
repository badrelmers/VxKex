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
```

(or `git am <patch>` if you want them as commits). The numbered series is
regenerated: 0001 carries the ConPTY work only, 0002 the complete (final)
D3D11 interop, 0003 the CoreMessaging/Windows.Data.Pdf/C4789 round, 0004
the mmdevapi/stream round, 0005 the link fix for that round, 0006 the
KxUser compile fix for the stream round, and 0007 the FlsGetValue2/media
factory round. A tree which already has the previously delivered patches
applied can skip 0001-0006 and apply only 0007 - its hunks do not overlap
them (the attribution correction is already part of the regenerated
series; the old delivery carried the wrong author name in the new-file
headers).

### Option 2 - copy the files

Copy the contents of the overlay (`files/` in the zip) over a clean
upstream VxKex source tree - the files keep their original folder layout,
so a plain "copy + overwrite" is enough to reach the exact final state of
the series.

## Building

Build the solution with the usual VxKex toolchain (VS2010, Windows 7.1
SDK; the GitHub Actions workflow builds Debug and Release, x64). After
applying patch 0007, rebuild and redeploy these binaries:

- `kxbase.DLL` (KxBase) - `FlsGetValue2` (fls.c), the import whose failed
delay-load probe made both applications exit at startup.
- `KxDx` (dxgi replacement) - the `IDXGIFactoryMedia` proxy, which
  NoteCraft requests when it initializes its rendering stack.
- `kx.dll` (KxMi) and `kxuser` (KxUser) - unchanged behavior, but they
  carry the new failure-path logging, so redeploy them too (or rebuild
  everything and redeploy the whole Kex64 directory).

## Testing

1. Debug and Release builds succeed - the `C4789` from the first delivery,
   the `LNK4104`/`LNK1218` link failure and the `stream.c` `C4133`/`C2220`
   compile failure (both of the latter two introduced or first reached in
   the rounds after patch 0004) are gone.
2. **Zed** no longer exits at startup: the `Failed to resolve FlsGetValue2
   (#0) from kxbase.DLL` entry must be gone from the VxKex log.
3. **NoteCraft** no longer exits at startup: the `FlsGetValue2` entry is
gone and the `Failed to create DXGI factory:
{41E7D1F2-A591-4F7B-A2E5-FA9C843E1C12}` entry is gone (the media factory
is served now).

If a loader stops on a different missing import next, send the exact dialog
text - the series resolves them one import at a time.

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
   and the HRESULT. With the patch 0007 logging in place, every failure
   path in the badrelmers modules which used to fail silently now leaves
   one of these entries.

## Known limitations (patches 0004-0007)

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
  warning - there is no DirectComposition on Windows 7.
- VxKex does not redirect `gdi32` or `dwmapi`, so Windows 8+ imports of
  those DLLs (`D3DKMTCheckExclusiveOwnerShip`,
  `D3DKMTChangeSurfacePointer`, `DwmIsNonClientRenderingEnabled`) fail to
  resolve against the real Windows 7 DLLs and remain log warnings. If an
  application needs one of them to run, the series will add the redirect
  and stubs on request.
- CoreMessaging's remaining flat exports (`GetDispatcherQueueForCurrentThread`,
  `CreateDispatcherQueueForCurrentThread`) are not implemented: their flat
  signatures are undocumented and no application import of them has been
  observed. If a loader reports one of them, send the dialog text and it
  will be added.
