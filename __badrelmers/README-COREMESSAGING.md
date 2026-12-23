# VxKex patch 3 - CoreMessaging (DispatcherQueue) + Windows.Data.Pdf

This patch is the third in a series and **must be applied on top of the
previous two, in order**:

1. `vxkex-conpty.patch` (phase 1 - ConPTY)
2. `vxkex-kxdx-d3d11interop.patch` (phase 2 - `CreateDirect3D11DeviceFromDXGIDevice`)
3. `vxkex-kxmi-coremessaging.patch` (this patch)

Apply with `git apply <patch>` (or copy the files from the overlay zip,
`vxkex-kxmi-coremessaging-overlay.zip`, over a tree that has patches 1 and 2
applied).

## What this patch fixes

### 1. Debug build failure: `conpty.c(1312) warning C4789`

This was a **real bug in the ConPTY code, not a memory problem**. In
`Ext_CreateProcessA`, the `STARTUPINFO` conversion buffer was declared as a
plain `STARTUPINFOW` (104 bytes), but the extended-startup-info path wrote
the `lpAttributeList` member **8 bytes past the end of that buffer**. The
write happened in both Release and Debug builds; only the Debug build's
buffer analysis (`/Od`) flags it as C4789. The conversion now uses a real
`STARTUPINFOEXW` buffer, so the attribute list pointer is stored inside the
object.

ConPTY callers that pass a `STARTUPINFOEX` (e.g. terminal-style
applications) no longer corrupt the stack of `Ext_CreateProcessA`.

### 2. Zed: "The procedure entry point CreateDispatcherQueueController could
not be located in the dynamic link library kx"

Zed statically imports `CreateDispatcherQueueController` from
`CoreMessaging.dll` (through the Rust `windows` crate - it is used by the
windows-capture library that powers Zed's screen recording). VxKex already
rewrites `coremessaging` imports to `kx` (kx.dll, built by the KxMi project),
but kx.dll had no `CreateDispatcherQueueController` export.

This patch implements it for real, in
`01-Extended DLLs/KxMi/coremessaging.c`:

- `CreateDispatcherQueueController(options, controller)` with
  `DQTYPE_THREAD_CURRENT` (the mode windows-capture and Windows App SDK
  apps use) creates:
  - an `IDispatcherQueueController` (get_DispatcherQueue, ShutdownQueueAsync)
  - an `IDispatcherQueue` (CreateTimer, TryEnqueue, TryEnqueueWithPriority,
    shutdown events) whose `TryEnqueue` posts the caller's delegate to a
    hidden message-only window on the creating thread - which is exactly
    how the real DQTYPE_THREAD_CURRENT queue works: it is serviced by the
    thread pumping messages
  - an `IDispatcherQueue2` view (HasThreadAccess), `IDispatcherQueueTimer`
    objects backed by user timers, and the `IAsyncAction`/`IAsyncInfo`
    pair returned by `ShutdownQueueAsync`
- The `ShutdownQueueAsync` completion follows the WinRT contract that the
  whole windows-capture shutdown flow depends on: the action completes when
  the queue thread dispatches the shutdown message, and a Completed handler
  installed on an already-completed action is invoked immediately (that
  handler is what makes windows-capture's final `GetMessage` loop exit via
  `PostQuitMessage`).
- user32.dll is loaded dynamically (RegisterClassW / CreateWindowExW /
  PostMessageW / SetTimer / KillTimer), so kx.dll does not gain a static
  user32 dependency in processes that never use a dispatcher queue.

All interface IIDs and vtable layouts in the implementation were checked
against the bindings the `windows` crate (generated from Windows OS
metadata) compiles into its callers, and the complete object machinery
(creation, QueryInterface matrix, enqueue/dispatch, timers, shutdown
completion, post-shutdown behavior, reference counting) was verified with
an automated test harness.

Not implemented (all documented in the source file header):
`DQTYPE_THREAD_DEDICATED` queues (E_NOTIMPL), `GetRuntimeClassName`
(E_NOTIMPL - no HSTRING infrastructure on Win7), and the
ShutdownStarting/ShutdownCompleted/Tick events are accepted but never
raised.

### 3. NoteCraft: "The program can't start because windows.data.pdf.dll is
missing from your computer"

NoteCraft's print pipeline (the `winprint` Rust crate, via the `windows`
crate's `Win32_System_WinRT_Pdf` feature) statically imports
`PdfCreateRenderer` from `windows.data.pdf.dll` - a Windows 8+ WinRT DLL
that does not exist on Windows 7 at all.

This patch adds a `Windows.Data.Pdf -> kx` rewrite entry (KexDll) and
implements `PdfCreateRenderer` in `01-Extended DLLs/KxMi/datapdf.c` as a
stub that returns `E_NOTIMPL`, so NoteCraft starts. What you get:

- NoteCraft's **editor and PDF viewer keep working** (the viewer uses the
  pure-Rust hayro PDF engine and does not touch Windows.Data.Pdf).
- **Printing a PDF through the Windows.Data.Pdf path fails gracefully**
  (an error is reported instead of the application failing to start).
  A real PDF rasterizer is out of scope for this patch. WinRT activation
  of Windows.Data.Pdf types continues to go through KxCom and fails
  gracefully as before.

## Files changed (7)

| File | Change |
| --- | --- |
| `01-Extended DLLs/KxBase/conpty.c` | C4789 fix: STARTUPINFOEXW conversion buffer |
| `01-Extended DLLs/KxMi/coremessaging.c` | NEW - CreateDispatcherQueueController implementation |
| `01-Extended DLLs/KxMi/datapdf.c` | NEW - PdfCreateRenderer stub |
| `01-Extended DLLs/KxMi/kxmi.def` | Export the two new functions |
| `01-Extended DLLs/KxMi/KxMi.vcxproj` | Compile the two new files |
| `01-Extended DLLs/KxMi/KxMi.vcxproj.filters` | Filter entries for the new files |
| `KexDll/redirects.h` | `Windows.Data.Pdf` rewrite entry |

No new projects or solution entries; both files compile into the existing
KxMi project (kx.dll).

## Building and deploying

Rebuild the solution (Debug and Release; the new code was syntax-checked
with warning flags stricter than the project's /W3 /WX and functionally
tested). Deploy the changed binaries:

- `kxbase.dll` (conpty.c fix)
- `kx.dll` (the two new exports)
- `kexdll.dll` (the new Windows.Data.Pdf rewrite lives in the redirect
  table compiled into KexDll)

## Testing checklist

1. **Debug and Release builds succeed** (the previous C4789 is gone).
2. **Zed starts** without the CreateDispatcherQueueController entry-point
   dialog; screen recording (which drives the capture thread's dispatcher
   queue) should work - including stopping a recording, which exercises the
   ShutdownQueueAsync completion path.
3. **NoteCraft starts** without the windows.data.pdf.dll dialog; PDF
   viewing works; printing via Windows.Data.Pdf reports an error instead
   of killing the app.

If Zed's loader stops on a *different* missing import next, send the exact
dialog text - this patch series resolves them one import at a time.
