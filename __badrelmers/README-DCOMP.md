# DirectComposition and this fork - patch 0031 documentation

by badrelmers

This document answers the questions asked around patch 0031: what
DirectComposition is, what `01-Extended DLLs/KxDx/dcomp.c` in this fork
actually does, what it fixes, whether it is the same thing as Direct
Manipulation (it is not), and whether it deserves its own "disable"
checkbox in the configuration GUI (it does not, and the reason why is
the interesting part).

## What DirectComposition is

DirectComposition (dcomp.dll, Windows 8+) is a **retained-mode
composition API**: the application builds a tree of visuals
(`IDCompositionVisual`), attaches content to them (a swap chain, a
D3D11 texture, or nothing for colored quads), sets transforms, opacity
and clip rectangles, and commits the tree. The Desktop Window Manager
(DWM) then composites the tree on the application's behalf, and every
frame the application renders into its swap chain appears in the
window without the application touching the clip/region/paint path of
GDI or DXGI `Present`.

What it is used for, in practice:

- **Flicker-free layered/transparent windows**: the classic Win32
  transparent-window path (`WS_EX_LAYERED` + `UpdateLayeredWindow`)
  repaints the whole window; a DComp visual with per-visual clip and
  opacity composites incrementally. Chromium uses it for its "native
  frame" path and font/gpu overlays; Firefox reached for the same
  design (WebRender "DMABUF/ANGLE overlays").
- **Swap chain presentation without a child HWND**: an application
  that renders with D3D11 wants its swap chain composited into a
  rectangular region of its own top-level window. The classic answer
  is a child window + `IDXGISwapChain1` present; the DirectComposition
  answer is one visual on the root of the window's visual tree.
  **This is what Zed's and rscode's renderer (gpui) uses it for.**

The API surface an application sees is small (`DCompositionCreateDevice`
and then COM interfaces: `IDCompositionDevice`, `IDCompositionVisual`,
`IDCompositionTarget`, `IDCompositionSurface`...), but the machinery
behind it is not: dcomp.dll talks to the **DWM's visual tree channel**,
which exists in the Windows 8+ DWM. It is that channel - not the
function exports - which makes DirectComposition a Windows 8 feature.

## Is DirectComposition the same as Direct Manipulation?

**No. The names are neighbors in the API index, the technologies are
unrelated.**

| | Direct Manipulation (dmanip.dll) | DirectComposition (dcomp.dll) |
|---|---|---|
| What it is | touch/gesture **input** manipulation engine | retained-mode **output** composition engine |
| Direction | consumes input events, produces manipulation transforms | consumes rendered content, produces composited frames |
| Win8+ because | the touch stack (Windows 8 input) | the DWM visual tree channel |
| Who uses it | modern scroll/pan UIs (Zed registers it for its windows) | renderers (gpui, Chromium overlays) |
| This fork | **fully served** inside KxCom (patches 0016/0018): a windowless in-process stub of `DirectManipulationManager`, so apps that create it at startup don't die | **politely declined** (see below): no implementation, `E_NOINTERFACE` |

They also break in completely different ways on Windows 7, which is why
they got completely different treatments in this fork:

- An app that creates the Direct Manipulation manager at startup dies
  **immediately** (`CoCreateInstance` fails, the app aborts). The fix
  is to hand it an inert object: cheap, complete, done.
- An app that creates the DirectComposition device at startup does not
  die; it falls back - IF it has a fallback. gpui's
  `DirectXRenderer` has one (`GPUI_DISABLE_DIRECT_COMPOSITION`), and
  that fallback path (`CreateSwapChainForHwnd`) is a Windows 7 API
  which this fork fully serves (patches 0012/0014). The fix is
  therefore to make sure every gpui app takes its own fallback: also
  cheap, also complete.

## What this fork does about DirectComposition today

Two pieces, both already in place before this documentation round:

1. **`KxDx` exports `DCompositionCreateDevice`, `DCompositionCreateDevice2`
   and `DCompositionCreateDevice3`** (`01-Extended DLLs/KxDx/dcomp.c`),
   and all three **decline with `E_NOINTERFACE`** after logging the
   call. This is deliberate: any application that links dcomp.dll
   directly (gpui does) must find *some* export in the rewritten
   `kxdx.dll`, or the loader kills the process with
   `STATUS_ENTRYPOINT_NOT_FOUND` before main() runs. The export is
   required; the implementation is impossible (see below); a clean
   `E_NOINTERFACE` is the correct answer for "this API set does not
   exist here".

2. **The App-Specific Hack auto-sets `GPUI_DISABLE_DIRECT_COMPOSITION=1`
   for every gpui-based process** (patch 0028, `KexDll/ashinit.c`).
   gpui's DirectXRenderer reads that variable and presents through
   `IDXGIFactory2::CreateSwapChainForHwnd` instead of the
   DirectComposition path - the same fallback that used to be set by
   hand in the environment for Zed. The detection is generic
   (`AshIsGpuiImage`: one binary importing dwrite + dcomp + d3d11 +
   dxgi + imm32 together is a gpui Windows platform), so Zed, rscode,
   and every future gpui application are covered without a name list.

**What this fixes:** Zed 0.x's original "GPU crash on startup" chain
(the 0009-0012-era rounds), rscode's silent renderer death at the same
wall (the 0027 round: WinRT UISettings queries succeed, then nothing -
the dcomp device creation declining silently, and gpui without the
variable never took its fallback), and in general every application
that imports dcomp.dll and expects to be told "no" instead of being
killed by the loader.

## Should there be a "Disable DirectComposition support" checkbox?

**No - it would be a dead switch, and this is why:**

The three checkboxes that exist (Disable console enhancements, Disable
ConPTY support, Disable Direct Manipulation support) all mean the same
thing: **"turn off an emulation this fork actively performs"**. There is
code behind each of them that can misbehave: the ANSI console
translation, the whole pseudo-console agent, the dmanip stub server.
If one of them misfires on some machine, the checkbox is the escape
hatch.

DirectComposition in this fork **performs no emulation**. There is
nothing behind it to turn off: `DCompositionCreateDevice` declines,
the gpui hack routes renderers to a Windows 7 API that needs no help.
A checkbox would toggle the difference between "declines" and
"declines harder". The one behavior that IS configurable - whether
the ASH sets `GPUI_DISABLE_DIRECT_COMPOSITION` - is already governed
by the existing **"Disable all application-specific workarounds"**
checkbox (unchecking that restores the plain environment; an app which
then insists on dcomp gets the honest `E_NOINTERFACE` and its own
fallback logic decides what happens).

A DirectComposition toggle becomes worth adding only on the day this
fork grows a real DComp emulation (below) - because that, unlike a
polite refusal, would be code that can misbehave and would need an
escape hatch.

## Could DirectComposition be ported to Windows 7, like ConPTY was?

Honest answer: **not as a translation, only as a reimplementation, and
it is not worth it.** The comparison with ConPTY explains the
difference:

- ConPTY is a **user-mode protocol** between a client and a terminal.
  The real ConPTY is conhost + VT streams; our KexConPTY is a Win32
  console + a VT translator. Both sides of the protocol are ordinary
  user-mode code, so an equivalent implementation can be built entirely
  in user mode - the philosophy carries over, and we did it.
- DirectComposition's other half **lives inside the DWM**, a system
  process. `IDCompositionDevice::Commit` hands a serialized visual
  tree to the Windows 8+ DWM, which keeps the tree, applies animations
  on its own clock, and composites it against every other window.
  Windows 7's DWM has no such channel; a `Commit` has nowhere to go.
  The pieces of DComp an application can observe (visual tree, commit,
  content updates) would have to be reimplemented as a renderer: keep
  the tree in kxdx, rasterize every visual into a private swap chain,
  present the result with `CreateSwapChainForHwnd`, fake the
  per-visual animations with a timer. At that point the "compatibility
  layer" is a retained-mode GUI engine with its own frame loop - an
  order of magnitude more machinery than any other Kx component, to
  reproduce what the gpui fallback path already gives: the same
  content, presented by a Windows 7 API, today.

That is the same conclusion the gpui authors encoded in
`GPUI_DISABLE_DIRECT_COMPOSITION`: the present-path swap chain is the
supported configuration; the DComp path is the optimization.

## Diagnostics

- An application probing dcomp sees, in the VxKex log:
  `KexLdrTryServeW8ExportStub` / `KexLogUnimplementedFunctionEvent`
  entries for `DCompositionCreateDevice*` - these are the polite
  declines, not errors to chase.
- A gpui process gets, early in its log:
  `App-Specific Hack applied for <name> (gpui process, Windows 10
  DWrite)` followed by `App-Specific Hack:
  GPUI_DISABLE_DIRECT_COMPOSITION=1 set for <name>` - the renderer
  is on the CreateSwapChainForHwnd path.
- A gpui-family program that is somehow NOT detected (custom fork of
  gpui that drops an import from the signature set) still runs if the
  user sets `GPUI_DISABLE_DIRECT_COMPOSITION=1` in the environment by
  hand; if it is detected and the behavior is unwanted, uncheck
  "Disable all application-specific workarounds" for it.

## What changed in patch 0031 specifically

Nothing in the dcomp path itself - this round's changes are the
surroundings the questions came with: the ferrite WGL regression fix
(`KxDx/opengl.c` - the dcomp-adjacent "decline" contract bug of this
round was in WGL, not dcomp), the Direct Manipulation checkbox
persistence fix (the option existed but never survived an OK/Apply),
this document, and the readme's technology list finally mentioning
the composition story. The dcomp behavior is stable since 0028 and is
described above as it stands.
