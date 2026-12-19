# ConPTY (Pseudo Console) + WinRT D3D11 interop support for VxKex

This document describes a full, native-Windows implementation of the Windows 10
ConPTY API set for VxKex / Windows 7, plus the Windows 8 d3d11.dll WinRT
interop exports (`CreateDirect3D11DeviceFromDXGIDevice` and
`CreateDirect3D11SurfaceFromDXGISurface`) added to KxDx. Both changes are
integrated directly into the VxKex source tree. Together they make terminal
hosts such as **Zed**, VS Code's integrated terminal, and other
`CreatePseudoConsole` consumers start and work on Windows 7.

```
Windows API                Status before      Status after
------------------------   ----------------    ---------------------------
CreatePseudoConsole        E_NOTIMPL stub      Fully implemented
ResizePseudoConsole        E_NOTIMPL stub      Fully implemented
ClosePseudoConsole         E_NOTIMPL stub      Fully implemented
PROC_THREAD_ATTRIBUTE_     silently dropped    Interposed and honored
PSEUDOCONSOLE              by UpdateProc-       (shadow attribute table +
                           ThreadAttribute      console attach at spawn)
CreateDirect3D11Device-    missing export      Fully implemented
FromDXGIDevice              in kxdx.dll         (real interop object)
CreateDirect3D11Surface-    missing export      Fully implemented
FromDXGISurface              in kxdx.dll         (real interop object)
```

## 1. Why this design (research summary)

Three implementation strategies were evaluated:

1. **Port the real Windows 10 ConPTY** (`conhost.exe --headless --server` +
   `condrv.sys`). Rejected: the pseudo console on Windows 10 is built on the
   console *kernel driver* (ConDrv). The client-side attach happens through a
   `\Reference` handle to the ConDrv server, processed when the kernel sees the
   `PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE` attribute in `NtCreateUserProcess`.
   None of this exists on Windows 7, where the console lives in csrss.exe
   (ALPC) behind an entirely different protocol, and we cannot ship a kernel
   driver with VxKex.

2. **The Wine / ReactOS approach** (`dlls/kernelbase/console.c` in Wine):
   they implement `CreatePseudoConsole` by mapping it onto a **Unix PTY** on
   the other side of the wineserver. That works inside Wine because Wine
   *owns* both sides and the host OS provides real PTYs. On real Windows 7
   there is no Unix PTY underneath — the mapping has nothing to map onto.
   ReactOS's copy is literally Wine's file imported for future use.

3. **The winpty / ConEmu agent model** — a user-mode helper process owns an
   ordinary hidden Windows console, the client program is attached to that
   same console, and the helper bridges the console API to VT streams on a
   pair of pipes. This is proven technology: winpty used it for years as the
   de-facto "ConPTY" on Windows 7, and Microsoft's own conhost performs the
   same two translations (VT in -> INPUT_RECORDs; screen buffer -> VT out)
   inside ConPTY on Windows 10.

**Chosen: strategy 3**, implemented natively for Windows and integrated with
VxKex's import-redirection architecture so that *unmodified* terminal hosts
get a working pseudo console by simply enabling VxKex for them.

Key references used while designing the implementation:

- Microsoft's real implementation (MIT licensed), which defines the public
  contract this code honors: `src/winconpty/winconpty.cpp` in
  github.com/microsoft/terminal (handle duplication of hInput/hOutput,
  `STARTF_USESTDHANDLES` + `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` inheritance of
  the pipes, signal pipe with `USHORT` codes for resize/close, `HPCON` as a
  heap pointer, `PSEUDOCONSOLE_INHERIT_CURSOR` via a DSR/CPR handshake).
- winpty (github.com/rprichard/winpty): the hidden-console agent model, the
  line-diff screen scraper, scroll detection, and the VT input -> KEY_EVENT
  translation. `src/agent/Scraper.cc`, `ConsoleLine.cc`, `DefaultInputMap.cc`.
- VxKex itself: `Ext_UpdateProcThreadAttribute` in KxBase already special-
  cased `PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE` (it failed with
  `ERROR_NOT_SUPPORTED` on Win7 and was ignored) and `Ext_WriteConsoleW` /
  `conansi.c` already fake `ENABLE_VIRTUAL_TERMINAL_PROCESSING` for clients.

## 2. Architecture

```
Terminal app (e.g. Zed, VxKex'd)          KexConPTY.exe (agent)            cmd.exe (client)
──────────────────────────────────         ─────────────────────────        ─────────────────
CreatePseudoConsole(size,in,out,0,&hPC)          │                                │
  │ KxBase/conpty.c:                             │                                │
  │  - duplicate in/out pipes (inheritable)      │                                │
  │  - CreatePipe (control)                       │                                │
  │  - CreateEvent (ready handshake)              │                                │
  │  - CreateProcessW(KexConPTY.exe,              │ owns a windowless console      │
  │      CREATE_NO_WINDOW, stdio = pipe ends) ────┤ (CREATE_NO_WINDOW allocates   │
  │  - WaitForSingleObject(readyEvent)            │  a real console w/o window)   │
  │                                               │                                │
UpdateProcThreadAttribute(...,                  │                                │
   PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, hPC)    │                                │
  │ KxBase Ext_ variant records (attrList, hPC)  │                                │
  │ in a shadow table (kernel32 would reject it) │                                │
  │                                               │                                │
CreateProcessW("cmd.exe", EXTENDED_STARTUPINFO)  │                                │
  │ KxBase Ext_CreateProcessW finds the shadow    │                                │
  │ entry and performs the console attach dance:  │                                │
  │   FreeConsole + AttachConsole(agentPid)       │◄──── shares agent's console ──┤
  │   real CreateProcessW (console flags cleared)│                                │
  │   FreeConsole + restore previous console      │                                │
  │                                               │                                │
Zed writes input bytes ─────────────────────────►│ vtinput.c: VT parser →        │
                                                │  INPUT_RECORDs →                ├► cmd reads keys
                                                │  WriteConsoleInput             │  via ReadConsole
                                                │                                │
Zed reads output bytes ◄────────────────────────┤ vtoutput.c: poll (10ms),       │
                                                │  ReadConsoleOutput, diff,      │◄─ cmd writes via
                                                │  scroll detect, SGR, CUP,     │  WriteConsole
                                                │  OSC title, → VT/UTF-8        │
                                                │                                │
ResizePseudoConsole(hPC, size)                   │◄ control pipe: resize message   │
ClosePseudoConsole(hPC)                          │◄ control pipe: close message   │
```

Important properties of this design:

- **The public contract is the Microsoft one.** The terminal provides two
  pipes; it gets UTF-8 VT output and sends UTF-8 VT input; it spawns the
  client with `EXTENDED_STARTUPINFO_PRESENT` and the PSEUDOCONSOLE attribute.
  Everything it observes behaves like real ConPTY.
- **The client program sees an ordinary console.** It is attached to a real
  Windows 7 console (allocation, modes, cooked line input, CTRL_C_EVENTS,
  screen buffer, ReadConsoleOutput-visibility - all stock). Console apps
  need no modification; VxKex'd clients additionally get the existing
  `conansi.c` VT *output* interpretation for free.
- **No kernel driver, no services, no system file changes.** Everything runs
  in three ordinary user-mode processes.

## 3. What was added / changed

New files:

| File | Purpose |
|---|---|
| `00-Common Headers/KexConPTY.h` | Shared protocol: control-pipe messages, agent command line, constants. Included by KxBase and the agent. |
| `01-Extended DLLs/KxBase/conpty.c` | The API itself: pseudo console object, agent spawn, `Ext_CreateProcessA/W` interception + console attach dance, shadow attribute table. |
| `KexConPTY/` | The agent executable: `agent.c` (entry, console setup, control thread), `vtinput.c` (VT input → INPUT_RECORDs), `vtoutput.c` (screen buffer → VT output renderer), `conptyag.h`, `KexConPTY.vcxproj` (+filters), `KexConPTY.rc`, `buildcfg.h`. |
| `01-Extended DLLs/KxDx/d3d11interop.c` | The two Windows 8 WinRT interop exports of d3d11.dll and the interop COM object behind them (see section 10). |

Modified files (ConPTY):

| File | Change |
|---|---|
| `01-Extended DLLs/KxBase/console.c` | Removed the three `E_NOTIMPL` ConPTY stubs (now real implementations in conpty.c). |
| `01-Extended DLLs/KxBase/process.c` | `Ext_UpdateProcThreadAttribute` now *records* the PSEUDOCONSOLE attribute in the shadow table when ConPTY is enabled. |
| `01-Extended DLLs/KxBase/forwards.c` | Removed the `CreateProcessA/W` forwarders to kernel32 (they are now implemented locally). |
| `01-Extended DLLs/KxBase/kxbase.def` | `CreateProcessA = Ext_CreateProcessA`, `CreateProcessW = Ext_CreateProcessW`. |
| `01-Extended DLLs/KxBase/kxbasep.h` | Declarations for the ConPTY functions. |
| `01-Extended DLLs/KxBase/kxbase.vcxproj` | Added `conpty.c`. |
| `01-Extended DLLs/KxBase/dllmain.c` | `ConptyInitialize()` at DLL_PROCESS_ATTACH. |
| `00-Common Headers/KexIfeo.h` | New IFEO parameter `DisableConPTY` (registry: `KEX_DISABLECONPTY`). |
| `KxCfgHlp/preserve.c` | `KXCFG_PRESERVED_CONFIGURATION_VERSION` 2 → 3 (new structure member). |
| `KxCfgHlp/elevate.c` | The elevated KexCfg command line now carries `/DISABLECONPTY:%lu`. |
| `KexCfg/cmdline.c` | Parses `/DISABLECONPTY:`. |
| `KexShlEx/*` (resource.h, .rc, gui.c) | New "Disable ConPTY support" checkbox on the VxKex property page (rows compressed to keep the layout tidy). |
| `VxKexLdr/*` (resource.h, .rc, gui.c) | Same checkbox in the loader's "More options" dialog (dialog + window height adjusted). |
| `VxKex.sln` | The KexConPTY project is registered under "VxKex Components". |

Modified files (KxDx interop, see section 10):

| File | Change |
|---|---|
| `00-Common Headers/KxDx.h` | Declares `IID_IDirect3DDevice`, `IID_IDirect3DSurface`, `IID_IDirect3DDxgiInterfaceAccess`, `IID_IInspectable` (none exist in the Win7 SDK). |
| `01-Extended DLLs/KxDx/iid.c` | Provides the GUID storage for the new IIDs. |
| `01-Extended DLLs/KxDx/kxdxp.h` | The `KXDX_D3D11_INTEROP_OBJECT` COM object type + vtbl, minimal `HSTRING` / `IInspectable` declarations. |
| `01-Extended DLLs/KxDx/kxdx.def` | Exports `CreateDirect3D11DeviceFromDXGIDevice` and `CreateDirect3D11SurfaceFromDXGISurface`. |
| `01-Extended DLLs/KxDx/KxDx.vcxproj` (+filters) | Added `d3d11interop.c`. |

## 4. Building

Requirements are the same as VxKex itself: Visual Studio 2010 (the
Windows7.1SDK / v100 toolset — everything here compiles with VS2010 C
semantics: C89 declarations, no CRT, no C99 constructs) and the standard
VxKex repository layout.

```
"Build VxKex.bat"          (or open VxKex.sln in VS2010 and build)
```

`KexConPTY.vcxproj` is a console-subsystem, CRT-free, custom-entry
(`EntryPoint`) executable, exactly like the other VxKex components. It links
against nothing but kernel32.

The KxDx changes build as part of the ordinary `KxDx` project (a normal DLL
build - no special steps). If you have already built the ConPTY patch and
only need the d3d11 interop fix, it is enough to build the **KxDx** project
and replace `kxdx.dll` in the VxKex install directory.

**Packaging/installation:** during release assembly, `KexConPTY.exe` must be
placed in the same folder the other native core files go into (the `Core64`
step that `KexSetupInstallFiles` moves into the VxKex directory, e.g.
`C:\Program Files\VxKex\KexConPTY.exe` on 64-bit). `KexSetupInstallFiles`
already uses wildcard moves (`.\Core64\*` → KexDir), so nothing needs to
change in the installer. For development builds, copy
`x64\Release\KexConPTY.exe` next to `KxBase.dll` in the VxKex install
directory and re-register nothing else.

## 5. Enabling / disabling

- **GUI:** right-click the program → Properties → VxKex tab →
  *Disable ConPTY support* (checked = off, default = on). Also present in the
  VxKex loader's "More options" dialog.
- **KexCfg.exe:** `kexcfg /EXE:"C:\path\zed.exe" /DISABLECONPTY:1` (0 = enabled).
- **Registry:** `HKLM\...\Image File Execution Options\zed.exe\Kex_DISABLECONPTY`
  (REG_DWORD, nonzero = disabled).

The `DisableForChild` and all other VxKex options are orthogonal. The option
is read per-program through the standard VxKex IFEO parameter machinery
(KexIfeo.h / kexdata.c), so it propagates like the other options.

## 6. Implementation details worth knowing

**Handle plumbing.** `CreatePseudoConsole` duplicates the caller's hInput and
hOutput as inheritable handles and passes them as the agent's std handles,
with a `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` restricting inheritance to
{input dup, output dup, control-pipe read end, ready event} - the same
arrangement as Microsoft's `winconpty.cpp`. The control pipe and ready event
handle *values* are passed on the agent's command line
(`--control 0x… --readyevent 0x…`); inherited handles keep their value in the
child, which is precisely how conhost receives `--signal 0x…` on Windows 10.

**The attribute problem.** Win7's `UpdateProcThreadAttribute` rejects
attribute `0x00020016` with `ERROR_NOT_SUPPORTED`. KxBase's existing
`Ext_UpdateProcThreadAttribute` used to swallow the failure and pretend
success. Now, when ConPTY is enabled and the value is a valid HPCON, the
association is stored in a small shadow table keyed by the caller's attribute
list pointer. `Ext_CreateProcessA/W` consult the table when the caller spawns
the client.

**The console attach dance.** To give the child the agent's console without
Win7 having any attribute for it, the interceptor temporarily attaches the
*terminal's own process* to the agent's console
(`FreeConsole` → `AttachConsole(agentPid)` → real `CreateProcessW` →
`FreeConsole` → re-attach to the saved console), with `DETACHED_PROCESS`,
`CREATE_NEW_CONSOLE` and `CREATE_NO_WINDOW` cleared for the call. A child
created by a process attached to console X inherits console X - the same
mechanism every console app's child uses. All CreateProcess calls are
serialized through one critical section so a concurrent plain spawn cannot
inherit the temporarily-attached console. If the caller had a console, it is
restored via `GetConsoleProcessList`.

**The renderer** (vtoutput.c) polls the screen buffer every 10 ms and:

- detects whole-window scrolls (new grid == old grid shifted up K rows) and
  emits `CSI K S` so the terminal grows real scrollback;
- repaints only rows that actually changed, in attribute runs with full SGR
  (fg 30-37/90-97, bg 40-47/100-107, reverse video via color swap,
  underline);
- emits `CSI 2J` when the whole grid went blank (`cls`);
- repositions the cursor (`CUP`, viewport-relative) every cycle so the
  terminal's cursor always matches the console's;
- tracks cursor visibility (`DECTCEM`) and the window title (`OSC 0`);
- emits `CSI 8 ; rows ; cols t` when the console size changes (either from
  ResizePseudoConsole or from the client, e.g. `mode con`), so the terminal
  resizes its pane;
- converts cells to UTF-8, combining surrogate pairs across cells and
  skipping the trailing cell of double-width characters.

**The input parser** (vtinput.c) is a state machine over the pipe bytes:
UTF-8 decoding, C0 controls as Ctrl+key combinations (`0x03` → CTRL_C_EVENT
through ENABLE_PROCESSED_INPUT), full xterm key encodings (CSI letters,
tilde codes 1-24 incl. F1-F12, SS3 arrows/F1-F4, modifier params
1-8 → Shift/Alt/Ctrl), bracketed paste passthrough, SGR mouse (1006) →
MOUSE_EVENT_RECORDs (buttons, motion, wheel), `CSI u` basic support, and the
CPR reply (`CSI row;col R`) used by the `PSEUDOCONSOLE_INHERIT_CURSOR`
handshake (the agent sends `CSI 6 n` exactly like real ConPTY does).

**Session end.** When the last client process exits, the agent notices it is
alone on the console (`GetConsoleProcessList == 1`, after having seen at
least one client) and exits, which closes the VT streams - the terminal
observes the same EOF a real ConPTY would produce. `ClosePseudoConsole`
sends a CLOSE control message; the agent broadcasts a Ctrl-C to the
remaining console processes (mimicking closing a console window) and exits.

**Client-side VT.** A VxKex'd client (e.g. pwsh, node, python) that writes
ANSI sequences keeps working through VxKex's existing `conansi.c`
interpreter - the sequences land in the screen buffer and the agent renders
them to the terminal. The whole chain is: client VT → conansi → console
buffer → scraper → terminal VT.

## 7. Testing guide

1. Build, deploy `KxBase.dll` and `KexConPTY.exe` into the VxKex directory.
2. Enable VxKex for a terminal host (start with `zed.exe`; it uses
   portable-pty → CreatePseudoConsole exactly as this implementation
   expects).
3. Baseline checks in the embedded terminal:
   - `cmd.exe`: prompt, `dir`, colors (`ipconfig /all`), `cls`, history
     recall (arrows/`F7`), Ctrl-C interrupt.
   - `powershell.exe`: profiles, `Write-Host -ForegroundColor`, progress
     bars (`Start-Sleep 10` with a progress bar), Ctrl-C.
   - python/`git`/node REPLs: colored output, line editing, Ctrl-D/Ctrl-Z.
   - TUI programs (e.g. `vim`/`less` style): full-screen repaint, resize
     while running.
4. Resize: drag the terminal pane → shell wraps correctly in both
   directions; `mode con cols=100` from inside the session should resize the
   terminal pane (CSI 8 t report).
5. Scrollback: `for /L %i in (1,1,200) do @echo %i` → scrollback accumulates
   (CSI S path); the visible page matches `cmd`'s output.
6. Unicode: `echo héllo → 世界` on a UTF-8-aware console; emoji (surrogate
   pairs) on VxKex'd clients.
7. Ctrl handling: `pause` + Ctrl-C; `timeout 60` + closing the tab
   (ClosePseudoConsole) should interrupt the child like a closed window.
8. Toggle the *Disable ConPTY support* checkbox off and verify the terminal
   fails the old way (E_NOTIMPL) - proving the switch routes everything.

## 8. Limitations

- `CreateProcessAsUserW` is not intercepted (rare in terminal hosts); the
  PSEUDOCONSOLE attribute path only works through `CreateProcessA/W`.
  (AsUser still spawns; the child just won't be attached to the pty console.)
- The client console's scrollback is the terminal's scrollback: the buffer
  is sized to the requested dimensions, like real ConPTY. Clients that grow
  the buffer themselves (`mode con lines=500`) still work - the scraper
  renders the viewport - but scrollback stays in the console buffer.
- `CSI S`-based scroll requires a terminal that implements scroll-up (Zed,
  Windows Terminal, Alacritty, kitty, xterm do); terminals without it show a
  correct final frame after the next repaint anyway.
- `GetConsoleWindow()` inside the client returns NULL (windowless console) -
  consistent with ConPTY's headless consoles.
- The renderer is a 10 ms poll of the visible window: extremely fast
  full-screen output (e.g. `type bigfile`) is batched across cycles; this is
  the same latency class as winpty and generally imperceptible.
- One agent process per pseudo console (mirroring one conhost per ConPTY).
  Long-lived hosts open one agent per terminal tab.

## 9. Troubleshooting

- Enable VxKex's debug logging and look for `KexConPTY` / "pseudo console"
  entries: agent start, ready timeout, attach failures, and the shadow-table
  registration are all logged through `KexLog*`.
- "The terminal starts but shows nothing": check that `KexConPTY.exe` is
  present in the VxKex install directory; a ready-timeout is logged if it
  could not start.
- "Child opens a separate console window": the host did not use the
  attribute path (it may spawn via `CreateProcessAsUser` or a resolved
  kernel32 function pointer) - see limitations.
- Per-app isolation: everything is scoped by the existing VxKex per-program
  IFEO configuration; the `KEX_DISABLECONPTY` value participates in
  propagation and preserved configuration like every other option.
- "The procedure entry point ... could not be located in the dynamic
  link library kxdx": the pre-fix kxdx.dll is still installed - rebuild
  and replace kxdx.dll (see section 10).

## 10. KxDx: WinRT D3D11 interop exports (Zed load-time fix)

### The error

Running Zed (or another Win10-era application that links the Rust `windows`
crate with Direct3D 11 bindings) under VxKex aborted at process start with:

```
The procedure entry point CreateDirect3D11DeviceFromDXGIDevice could not be
located in the dynamic link library kxdx.
```

### Root cause

VxKex's DLL rewrite (KexDll/redirects.h) rewrites the whole import name
`d3d11.dll` -> `kxdx.dll` for application images. KxDx then has to provide
the complete d3d11.dll export surface: it forwards everything that exists in
the Windows 7 d3d11.dll via linker forwarders (forwards.c) and implements or
stubs the newer exports itself. `CreateDirect3D11DeviceFromDXGIDevice` and
`CreateDirect3D11SurfaceFromDXGISurface` were introduced in Windows 8, so
they could neither be forwarded (not in Win7's d3d11.dll) nor were they
implemented in KxDx. An application importing either one could not even load.

### Implementation

`01-Extended DLLs/KxDx/d3d11interop.c` implements both exports exactly as
Windows 8+ d3d11.dll does semantically: each function wraps the caller's
`IDXGIDevice` / `IDXGISurface` in a WinRT interop object implementing
`Windows.Graphics.DirectX.Direct3D11.IDirect3DDevice` /
`IDirect3DSurface`. Both interfaces derive from `IInspectable` and add
exactly one method (`Trim` and the `Description` property respectively),
which the interop object also implements (Trim as a safe no-op; Description
via the wrapped surface's `GetDesc`, since the WinRT `DirectXPixelFormat`
enum uses the same numeric values as `DXGI_FORMAT`). The interop object:

- answers `QueryInterface` for `IUnknown`, `IInspectable` and the WinRT
  interface (`{a37624ab-8d5f-4650-9d3e-9eae3d9bc670}` /
  `{0bf4a146-13c1-4694-bee3-7abf15eaf586}`, both verified against the IIDs
  the Rust `windows` crate compiles into real callers) with its main view,
- answers `QueryInterface` for `IDirect3DDxgiInterfaceAccess`
  (`{a9b3d012-3df2-4ee3-b8d1-8695f457d3c1}`) with a **separate
  sub-object** with its own vtbl: that interface derives from `IUnknown`,
  so its `GetInterface` sits at vtbl slot 3, which is incompatible with
  `IInspectable`'s `GetIids` at the same slot. A single vtbl cannot serve
  both layouts, so the object exposes two views, as standard COM
  multiple-interface objects do; the sub-object's methods share the outer
  object's reference count and delegate `QueryInterface` appropriately,
- forwards every other `QueryInterface` to the wrapped COM object - so
  `IUnknown::QueryInterface(IID_IDXGIDevice)` unwraps the original device,
  exactly like the real interop objects,
- implements `IDirect3DDxgiInterfaceAccess::GetInterface`, the documented
  way to retrieve the original COM interface back,
- implements `IInspectable::GetIids` (returns the WinRT IID and the access
  IID, in CoTaskMemAlloc memory per the WinRT contract - KxDx therefore
  links `ole32.lib`, see the added pragma in `KxDx/buildcfg.h`) and
  `GetTrustLevel` (BaseTrust); `GetRuntimeClassName` returns `E_NOTIMPL`
  because Windows 7 has no HSTRING infrastructure and KxDx does not depend
  on KxCom - no caller is known to use it on an interop object.

This makes the interop fully round-trippable (wrap -> QI -> unwrap) without
any WinRT runtime being present.

### Windows 7.1 SDK note (VS2010 build)

The Win7.1 SDK's `guiddef.h` defines `REFIID` as `const IID * __MIDL_CONST`,
where `__MIDL_CONST` expands to `const` - i.e. `REFIID` is a **const
pointer**, unlike the modern SDK's `const IID *`. A struct member declared
as `REFIID` therefore cannot be assigned at runtime (MSVC error C2166,
"l-value specifies const object"); the interop object's `WinRTIID` member
is declared as `CONST IID *` for exactly this reason.

### What this does and does not enable

- Import resolution: the process starts. This was the load-time blocker.
- The interop objects themselves are real and usable.
- The WinRT features that *consume* IDirect3DDevice (Windows.Graphics.
  Capture, i.e. Zed's screen sharing) still require the Windows 10 runtime
  classes (`RoGetActivationFactory` on `Windows.Graphics.Capture.*`), which
  do not exist on Windows 7 - those features fail gracefully at call time,
  not at load time.

### Rebuilding only this fix

Build the `KxDx` project and replace `kxdx.dll` in the VxKex install
directory (the directory containing KxBase.dll / kxdx.dll, e.g.
`C:\Program Files\VxKex`). No registry or configuration change is needed;
the new exports participate in the existing `d3d11.dll` -> `kxdx.dll`
rewrite automatically.
