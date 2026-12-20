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
```

(or `git am <patch>` if you want them as commits). The numbered series is
regenerated: 0001 carries the ConPTY work only, 0002 the complete (final)
D3D11 interop, 0003 the CoreMessaging/Windows.Data.Pdf/C4789 round, 0004
the mmdevapi/stream round, 0005 the link fix for that round, and 0006 the
KxUser compile fix for the stream round. A tree which already has the
previously delivered patches applied can skip 0001-0005 and apply only 0006
- its hunks do not overlap them (the attribution correction is already part
of the regenerated series; the old delivery carried the wrong author name
in the new-file headers).

### Option 2 - copy the files

Copy the contents of the overlay (`files/` in the zip) over a clean
upstream VxKex source tree - the files keep their original folder layout,
so a plain "copy + overwrite" is enough to reach the exact final state of
the series.

## Building

Build the solution with the usual VxKex toolchain (VS2010, Windows 7.1
SDK; the GitHub Actions workflow builds Debug and Release, x64). After
applying patch 0006, rebuild and redeploy this binary:

- `kxuser` (KxUser) - the fixed `stream.c`; nothing else changed in this
  round.

## Testing

1. Debug and Release builds succeed - the `C4789` from the first delivery,
   the `LNK4104`/`LNK1218` link failure and the `stream.c` `C4133`/`C2220`
   compile failure (both of the latter two introduced or first reached in
   the rounds after patch 0004) are gone.
2. **Zed** starts without the `ActivateAudioInterfaceAsync` dialog; screen
   recording (with the dispatcher queue) works, and the audio loopback
   activation completes - the default render endpoint is activated.
3. **NoteCraft** starts without the `CreateRandomAccessStreamOnFile`
   dialog; the file streams actually read and write files.

If a loader stops on a different missing import next, send the exact dialog
text - the series resolves them one import at a time.

## Known limitations (patches 0004-0005)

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
  HSTRING on Windows 7).
- CoreMessaging's remaining flat exports (`GetDispatcherQueueForCurrentThread`,
  `CreateDispatcherQueueForCurrentThread`) are not implemented: their flat
  signatures are undocumented and no application import of them has been
  observed. If a loader reports one of them, send the dialog text and it
  will be added.
