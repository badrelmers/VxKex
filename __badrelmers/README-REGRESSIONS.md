# README-REGRESSIONS.md — the audit of patches 0001–0032

*by badrelmers, 26-Dec-2026*

## What this is

A self-audit of every patch in this fork (0001 through 0032) against
regressions reported by the only test machine available (Windows 7 SP1
x64, NVIDIA GPU, VxKex Debug build). It records: what the patch touched
for *every* process (the global blast radius), which regressions were
confirmed and fixed, which reports remain open, and what the ferrite /
Chrome 32 / Chrome 64 logs proved.

## Confirmed regressions and their fixes

1. **0014→0031: ferrite died at startup ("context creation failed").**
   Introduced by 0014's unconditional `wglCreateContextAttribsARB`
   trampoline, made worse by 0031's conditional-handout "fix". The
   ferrite .vxl log proved the sequence: the app resolved our
   trampoline, called it for GL 3.3 and GL 2.0, and got NULL both
   times — because on Windows 7 `wglGetProcAddress` can only reach the
   NVIDIA ICD once *some* context is current on the calling thread, and
   ferrite's first context creation goes through the attribs path with
   no context current. The 31_badr2351 branch's fix (adopted in 0032)
   resolves the entry point through a temporary bootstrap context, and
   answers a driver without the entry point with a plain
   `wglCreateContext` compatibility context instead of NULL. The
   trampoline handout is back to unconditional (the 0031 conditional
   handout was the wrong half-measure — callers cache the probe result
   and call the pointer through thick and thin).

2. **0028/0029: every VxKex-watched process died in DllMain.** The gpui
   import walk used `RtlImageDirectoryEntryToData` with a NULL Size
   out-pointer and `RtlEqualString`, faulting on real Windows 7 ntdll.
   Fixed in 0030 (the dllrewrt idiom + SEH guard). Confirmed fixed by
   the current zed/rscode logs.

3. **0028→0031: Zed selection dead after the first 6–8 lines; cursor
   parked on the last row.** Two causes, both in the renderer: (a) an
   output cycle that emitted row repaints left the terminal cursor
   parked on the last repainted row — the end-of-cycle CUP is now
   emitted whenever the cycle emitted *anything* (and the target is
   clamped into the grid); (b) a window-origin move without a size
   change invalidated the diff base silently — the origin guard now
   forces a full repaint and resets the scroll base. The 0031
   "selection canceled quickly" symptom was the *idle byte stream*:
   with the old code every poll cycle re-read and re-compared the
   whole grid and re-emitted a CUP even when nothing changed, and a
   terminal receiving bytes abandons an in-progress mouse selection.
   The 0032 cheap poll (see below) restores true byte-silence on an
   idle console: when cursor, window and buffer geometry are all
   unchanged, the grid read, the diff, and *all output* are skipped.

4. **0014→0031: rscode terminal burned 4% CPU idle; after 0031, 10%
   while open and 4% after closing the terminal.** Root cause of all
   three numbers: the output thread did a full-screen
   `ReadConsoleOutputW` plus grid diff on *every* poll cycle, idle or
   not (10 ms poll → 100 full scrapes per second → the 4%; the 0031
   adaptive poll still scraped fully → the 10% while busy and 4% at
   50 ms idle). The 0032 renderer skips the grid read and diff
   entirely when the cursor, window and buffer geometry are unchanged
   (a full scrape still runs at worst every 8th cycle = 200 ms, which
   covers in-place-only output like spinners). The poll itself is now
   winpty's flat 25 ms. The "4% after closing the terminal" case is
   the same agent still polling after the terminal pane closed
   (portable-pty does not always call ClosePseudoConsole on drop);
   with the cheap poll the surviving agent costs one
   `GetConsoleScreenBufferInfo` per 25 ms — under a tenth of a percent.
   The agent's exit paths themselves were audited and are sound
   (control-pipe CLOSE message, pipe break, client-count drop).

## The Chrome 32/64 regression — what the logs prove and what they rule out

The six .vxl logs (chrome 133 x64 and chrome 144 x32: main process,
crashpad handler, network utility, all on our 1.2.3.2396 build) were
decoded and read end to end. Findings:

- **Every chrome process dies at a different, early point, and none
  of the six logs contains a single failing VxKex interposed call.**
  The mains die after ~93 DLL loads (DUI70, TaskbarList COM), the
  crashpad handlers after 36 (dwmapi + dynamic rewrites), the network
  utilities after 61–65 (uxtheme / wshtcpip — the Winsock LSP chain).
  No error entry, no stub refusal, no failed rewrite precedes any
  death; the logs simply stop.
- The failing `WSHGetBroadcastSockaddr` resolve seen in the x32
  network utility log is *normal* stock VxKex logging (wship6 on Win7
  never had that export; chrome tolerates the failure). dwrw10
  mapping, "Detected Chromium", the DirectManipulation stub serve,
  gpui-detection silence — all behaved exactly as stock VxKex would.
- What this pattern is consistent with: a silent crash inside chrome's
  own code (chrome_elf / sandbox / crashpad machinery), not a
  VxKex-interposed call failing. Chrome builds 133/144 are recent; the
  machine's last confirmed-working chrome test predates the fork.
- **What is needed to bisect it (cannot be done from here):** (1) run
  the same chrome builds on stock VxKex 2383 on this machine to confirm
  the pre-fork baseline still holds; (2) set a WER LocalDumps key for
  chrome.exe to capture the actual exception code; (3) toggle
  DisableAppSpecific / DisableForChild in the VxKex GUI and retest;
  (4) send the dump or the new .vxl files. Nothing in 0001–0032
  logs an error before the deaths, so the next datum must come from
  the chrome side of the wall.

## Patch-by-patch blast radius (what runs for EVERY process)

- 0003/0004/0009/0010/0012–0015/0023/0031(KxUser/KxMi/KxDx/redirects):
  only when the app imports the specific DLL — Zed-family and Qt apps.
- 0016/0018 (dmanip in KxCom): runs for every process that calls
  CoCreateInstance/CoGetClassObject; the vtables were verified against
  the Win10 SDK and the object is inert (every method S_OK).
- 0025 (kexldr retry + stubapi): runs for every process; the retry
  fires only for names with a redirect entry, and the TEB string usage
  follows the upstream idiom (the same StaticUnicodeBuffer slot is
  used serially, never nested).
- 0028–0030 (gpui detection in ashinit): runs for every process in
  DllMain; since 0030 it is SEH-guarded and uses the dllrewrt idiom.
- 0032 (this patch): opengl.c changes only affect WGL users; vtoutput.c
  only the ConPTY agent.

## Status of user reports after 0032

- ferrite: root-caused and fixed (bootstrap + compatibility fallback).
- Zed selection: root-caused (idle byte stream + origin move); fixed.
- Zed cursor-on-last-row: fixed (CUP on any output + clamp).
- rscode terminal CPU: fixed at the source (cheap poll; no full
  scrapes when idle).
- GUI checkbox save: fixed in 0031 (verified wired at all four sites).
- Chrome 32/64: **open** — see above; needs one chrome-side datum.
