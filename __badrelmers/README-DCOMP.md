# DirectComposition on Windows 7 - what VxKex does about it

This document explains what DirectComposition is, how gpui (Zed's UI
framework) uses it, what VxKex actually implements for it today, what
the `GPUI_DISABLE_DIRECT_COMPOSITION` bypass is, and how all of that
relates to (and does *not* relate to) Direct **Manipulation** - two
similarly named, completely unrelated technologies.

## 1. What DirectComposition is

DirectComposition (dcomp.dll, Windows 8+) is a retained-mode **composition
API** built on top of Direct3D 11 and DXGI. An application creates:

1. A **DComposition device** from its DXGI or D3D11 device
   (`DCompositionCreateDevice[2/3]`), which yields an
   `IDCompositionDevice` COM interface.
2. A **visual tree**: `IDCompositionVisual` objects holding DXGI surfaces
   (or the older `IDCompositionSurface` swap chains), positioned and
   animated via `IDCompositionAnimation`/`IDCompositionTransform`.
3. A **DComposition target** bound to an HWND
   (`IDCompositionDevice::CreateTargetForHwnd`), with the visual tree
   attached. `Commit()` hands the tree to **DWM** (the Desktop Window
   Manager), which composites the visuals on the GPU without the app
   redrawing anything.

Its appeal for modern UI toolkits: a separate visual per UI layer
(scrollbars, overlays, text layers), animations driven by DWM instead of
the app's main thread, and zero-copy presentation of the app's own
D3D11/DXGI render target inside a normal HWND. Chromium, Firefox, and
several Rust GUI stacks use it exactly that way - as the present path of
choice on Windows.

## 2. How gpui uses it (why Zed and rscode care)

gpui (the UI framework of Zed / rscode) has a Windows "platform" layer
whose DirectX renderer follows this decision tree:

- If `GPUI_DISABLE_DIRECT_COMPOSITION` is set (checked at renderer
  initialization): use `IDXGIFactory2::CreateSwapChainForHwnd` - the
  classic bitblt/flip-model swap chain attached directly to the HWND.
- Otherwise: create a DComposition device, build a visual with the
  swap-chain surface, and present through a DComposition target.

The binary imports `dwrite.dll + dcomp.dll + d3d11.dll + dxgi.dll +
imm32.dll` - exactly the import signature VxKex's generic gpui detection
(`AshIsGpuiImage`, patch 0028/0030) matches.

## 3. What VxKex does today - and why

**Windows 7 has no DirectComposition at all.** No dcomp.dll, no
`IDCompositionDevice`, and no DWM API able to composite a third-party
visual tree - DWM on Win7 composites whole top-level windows and nothing
else. Backporting it is not a user-mode compatibility-layer task: the
API is a thin client-side handle factory over a DWM/kernel channel
(`dcomp.dll` talks to the composition engine inside DWM via
`ISurfaceComposition`-style private interfaces), so a faithful port
means porting the server half into DWM - not something VxKex can do
from user mode.

VxKex's actual behavior for a gpui process:

| Step | What happens under VxKex |
| --- | --- |
| `dcomp.dll` import | Rewritten to **kxdx** (redirects.h:48), VxKex's DirectX extension DLL, so the import resolves. |
| `DCompositionCreateDevice/2/3` | Served by KxDx (`01-Extended DLLs/KxDx/dcomp.c`) - declines with **`E_NOINTERFACE`** and a "not implemented" log line; no device is created. |
| gpui renderer decision | The gpui ASH (patch 0027/0028) sets **`GPUI_DISABLE_DIRECT_COMPOSITION=1`** in the process environment *before* any gpui code runs. |
| Actual present path | `IDXGIFactory2::CreateSwapChainForHwnd` - which VxKex *fully* implements (patches 0012/0014: `dxgifactory.c` serves it on a level-1 factory, with the legacy swap-chain translation for Win7's flip-model quirks). |

So the honest summary is: **DirectComposition is not implemented; it is
bypassed, automatically and per-application, via gpui's own supported
fallback switch.** The renderer takes the path VxKex can serve
end-to-end, and every gpui app (Zed, rscode, future ones - detected by
import signature, not by name) gets it without any per-app source edit.

Is the bypass lossy? Only in the ways that matter little here: DComp
would allow per-layer visuals and DWM-side animations (e.g. smooth
scrollbar-panning independent of the main frame); the swap-chain path
redraws the whole window per frame. For a text editor's window at
normal frame rates, the fallback is visually indistinguishable, and it
is the same path many other toolkits use on Win7.

## 4. Is DirectComposition the same as Direct Manipulation?

**No - completely unrelated, despite the names.**

| | Direct**Composition** | Direct**Manipulation** |
| --- | --- | --- |
| What | Composition/presentation of GPU-drawn visual trees via DWM | Touch/gesture input processing pipeline |
| DLL | dcomp.dll | directmanipulation.dll |
| First OS | Windows 8 | Windows 8 (real adoption Windows 8.1+) |
| Used by gpui for | the **present** path | **input**: scroll/pan gestures on touch screens |
| VxKex serves | Bypass (`GPUI_DISABLE_DIRECT_COMPOSITION=1`, KxDx declines device creation) | **Implemented** as inert in-process COM stubs in kxcom.dll (patch 0016, see `README-DMANIP.md`): the classes exist so touch-aware apps *start* on Win7; all methods are inert |
| GUI toggle | Not applicable (automatic per-app; see below) | Yes - "Disable Direct Manipulation support" checkbox |

Zed is one of the few editors that initializes *both* - which is why
your fork needed a Direct Manipulation stub (patch 0016) *and* the
DirectComposition bypass.

## 5. Should there be a "disable DirectComposition" GUI checkbox?

Recommendation: **no, it would be dead UI** - and this is why:

- The disable toggles that exist are for components that are *active*
  under VxKex (ConPTY, console enhancements, the dmanip stubs) - an
  option means "turn my implementation off, let a third-party one
  take over". Useful when the VxKex side is a *substitute* someone
  might want to swap out.
- DirectComposition under VxKex is not an implementation at all: it is
  the *absence* of one (an honest `E_NOINTERFACE` plus an automatic
  fallback to the supported path). There is nothing of ours to turn
  off, and no third-party dcomp substitute exists for Win7 to swap in.
- A checkbox that "disables" a bypass would at best re-place gpui on
  the present path that cannot work (create-device returns
  `E_NOINTERFACE`, and pre-0027 Zed *crashed exactly there*); that is
  a "break my app" button, not a feature.
- Users who really want to experiment already have the manual escape
  hatch: clear `GPUI_DISABLE_DIRECT_COMPOSITION` in the app's
  environment (the ASH sets it only when not already present).

If someday a partial DComp surface (e.g. serving device creation with
a swap-chain-backed visual) becomes real, *that* would merit an option.
Today the right UI is none, and the log lines
(`KexDll: AshInitialize - App-Specific Hack: GPUI_DISABLE_DIRECT_
COMPOSITION=1 set for zed.exe`) already make the state visible.

## 6. Where the code lives

- `01-Extended DLLs/KxDx/dcomp.c` - the three `DCompositionCreateDevice*`
  exports served by kxdx.dll (decline with `E_NOINTERFACE`).
- `KexDll/redirects.h` - `dcomp.dll -> kxdx` import redirection.
- `KexDll/ashinit.c` - `AshIsGpuiImage` (import-signature detection,
  patches 0028/0030) and the environment-variable set shown above.
- `01-Extended DLLs/KxDx/dxgifactory.c` - the present path that serves
  the fallback: `CreateSwapChainForHwnd` on the level-1 factory.
- `01-Extended DLLs/KxDx/dxgiswapchain.c` - the legacy swap-chain
  translation (patch 0015's 0x887A0001 fix) the present path rides on.
- `__badrelmers/README-DMANIP.md` - the Direct *Manipulation* story
  (input side), for contrast.

## 7. History in this fork

- **Patch 0009/0012/0014**: the foundation - Zed's dcomp import
  resolved to kxdx, dcomp device creation declined, Zed worked only
  when the user set `GPUI_DISABLE_DIRECT_COMPOSITION=1` by hand.
- **Patch 0027**: the Zed-name-gated ASH sets the variable
  automatically; rscode (same gpui platform) covered by name list.
- **Patch 0028/0030**: generic import-signature detection - any gpui
  app, any executable name. (0030 rebuilt the walk on the proven
  dllrewrt idiom with an SEH guard after the 2394 startup crash.)
