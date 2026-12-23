# Direct Manipulation inside VxKex - patch 0016-kxcom-dmanip

Supersedes the standalone `dmanip-stub.dll` round (`README-dmanip-stub.txt`,
`dmanip-stub-HKCU.reg`). This is the same fix, integrated into the VxKex
source tree as patch 0016 of the win7-fixes series, exactly as requested
("0016-kxcom-dmanip in your series format").

## Do you still need to run `dmanip-stub-HKCU.reg`?

**No - and you should REMOVE the old registration.**

- Patch 0016 serves the Direct Manipulation classes **in-process, inside
  kxcom.dll**: KxCom already replaces `ole32.dll`, and its
  `CoCreateInstance` / `CoCreateInstanceEx` / `CoGetClassObject` funnels
  intercept the two Direct Manipulation CLSIDs *before* the real ole32
  ever consults the registry. There is nothing to register, per-user or
  per-machine: it is done automatically for every VxKex-enabled program.
- Registry entries (HKCU or HKLM) cannot shadow the interception either -
  the interception is earlier in the call chain. So the old
  `dmanip-stub.dll` + `HKCU\Software\Classes\CLSID\{54E211B6-...}` entry
  is dead weight from now on.
- Remove it so a stale `The DLL dmanip-stub.dll was mapped` log line
  (like the one in your log18) cannot mislead future diagnosis:
  1. Run `dmanip-stub-uninstall.reg` (deletes the HKCU + HKLM keys).
  2. Delete `E:\_TODO\+TODO\Zed\dmanip-stub.dll`.

## What was applied

- `0016-kxcom-dmanip.patch` / `0016-files.zip` - the code:
  `01-Extended DLLs/KxCom/dmanip.c` (new) + the intercepts in
  `create.c`, the interface/GUID block in `00-Common Headers/KxCom.h`,
  and the full gating plumbing:
  - `KEX_DISABLEDIRECTMANIPULATION` IFEO value (`00-Common Headers/KexIfeo.h`),
    default **off** = stub active (gated exactly like ConPTY).
  - New **"Disable Direct Manipulation support"** checkbox in the Explorer
    property sheet (KexShlEx; the six checkboxes are now 10 units apart so
    all fit in the unchanged "Advanced options" group) and in the VxKex
    Loader options panel (VxKexLdr; the panel grew one row).
  - `KexCfg.exe /DISABLEDIRECTMANIPULATION:<boolean>` parameter.
  - `KxCfgHlp` elevation + preserved-configuration version 4.
- Served classes:
  - `{54E211B6-3650-4F75-8334-FA359598E1C5}` (DirectManipulationManager) ->
    the manager singleton (IUnknown / `IDirectManipulationManager` /
    `IDirectManipulationManager2`).
  - `{99793286-77CC-4B57-96DB-3B354F6F9FB5}` (DirectManipulationSharedManager)
    -> the update-manager singleton.
  - `GetUpdateManager` / `CreateViewport` hand out the update manager and
    viewport (`Viewport` + `Viewport2`); `CoGetClassObject` gets a factory.
  - `IDirectManipulationManager3` is deliberately NOT served (only verified
    layouts are exposed; it fails cleanly with `E_NOINTERFACE` + a log
    warning).
- Every served object is inert: every method returns `S_OK` and does
  nothing; `ProcessInput` reports "not handled"; `GetStatus` reports
  `READY`; `AddEventHandler` keeps the handler object alive but never
  calls it. Vtable slot counts (11 / 6 / 34 / 5) are enforced by
  compile-time checks, and the whole file was compiled and exercised
  against a stub harness (the exact Zed call pattern from your log -
  CLSID `{54E211B6-...}` with IID `{FBF5D3B4-...}` - returns `S_OK` and
  the manager; foreign CLSIDs fall through untouched; the MULTI_QI and
  aggregation paths verified).

## What you should see after rebuilding + redeploying

In the VxKex log (VxlView), instead of:

    The DLL dmanip-stub.dll was mapped // "E:\_TODO\+TODO\Zed\dmanip-stub.dll"
    Created COM object ({54E211B6-...}, {FBF5D3B4-...})

you will get an entry from the interception:

    Served the Direct Manipulation stub class DirectManipulationManager.
    IID: {FBF5D3B4-70C7-4163-9322-5A6F660D6FBC}
    HRESULT: 0x00000000
    Instance: ...

and Zed must not fail window creation with "initializing Direct
Manipulation". If the checkbox "Disable Direct Manipulation support" is
checked for the program, the entry disappears and the pre-0016 behavior
(REGDB_E_CLASSNOTREG) returns.
