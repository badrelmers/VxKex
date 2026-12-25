///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     conptyag.h
//
// Abstract:
//
//     Internal header for the ConPTY agent (KexConPTY.exe). The agent is a
//     standalone, dependency-free console program: it uses nothing but the
//     Win32 API, so that it works correctly whether or not VxKex happens to
//     be enabled for it (VxKex propagation may load KexDll into it).
//
// Author:
//
//     badrelmers (12-Dec-2026)
//
// Environment:
//
//     Win32
//
// Revision History:
//
//     badrelmers              12-Dec-2026  Initial creation.
//     badrelmers              24-Dec-2026  0024: declare ConPtyTerminateClients.
//     badrelmers              26-Dec-2026  0026: declare ConPtyConsoleGeometryMatches
//                                       and the input-side diagnostic counters.
//     badrelmers              27-Dec-2026  0027: the ResizeInProgress flag
//                                       (the output thread skips its polling
//                                       cycle while a resize dance runs).
//     badrelmers              28-Dec-2026  0028: the DSR cursor-position
//                                       self-check fields (the renderer
//                                       verifies the terminal's cursor
//                                       after every scroll it emits and
//                                       forces a full repaint when the
//                                       terminal desynced) and the resync
//                                       counter for the diagnostic line.
//
///////////////////////////////////////////////////////////////////////////////

#ifndef CONPTYAG_H
#define CONPTYAG_H

#include <windows.h>
#include "..\00-Common Headers\KexConPTY.h"

//
// The agent is built without the CRT, so provide the few helper macros that
// VxKex code is used to having available.
//

#ifndef STATIC
#define STATIC static
#endif

#ifndef UNREFERENCED_PARAMETER
#define UNREFERENCED_PARAMETER(P) (P)
#endif

//
// Console limits we enforce (the Win7 console allows more, but ConPTY
// clients never exceed these).
//

#define CONPTY_MAX_WIDTH  500
#define CONPTY_MAX_HEIGHT 500

#define CONPTY_MAX_TITLE_CCH 256

//
// Global agent state shared by all three agent threads.
//

typedef struct _CONPTY_AGENT_STATE {
	HANDLE ConOut;                 // active screen buffer (CONOUT$)
	HANDLE ConIn;                  // console input buffer (CONIN$)
	HANDLE ControlPipe;            // inherited control pipe (read end)
	HANDLE OutputPipe;             // stdout - VT output to the terminal
	HANDLE InputPipe;              // stdin  - VT input from the terminal
	BOOLEAN InheritCursorPending;   // waiting for CPR reply (DSR 6n)
	BOOLEAN ResizeInProgress;       // 0027: a resize dance is mid-flight;
	                                // the output thread skips its poll while
	                                // this is set, so it never reads a
	                                // half-resized console
	ULONG ResyncCount;             // 0028: cursor resyncs forced so far
	                                // (terminal desync detected and healed
	                                // by a full repaint); reported in the
	                                // diagnostic line
	SHORT DsrExpectedRow;         // 0028: the row (1-based) the terminal's
	SHORT DsrExpectedCol;         // cursor is expected to report in its
	                                // next CPR reply (ESC[6n); 0 row means
	                                // no check is pending
	BOOLEAN ResyncNeeded;         // 0028: the CPR reply disagreed - the
	                                // terminal scrolled more or fewer rows
	                                // than the renderer emitted; the next
	                                // output cycle repaints the whole grid
	                                // and re-adopts the geometry
} CONPTY_AGENT_STATE;

extern CONPTY_AGENT_STATE ConPtyAgentState;

//
// Input-side diagnostic counters (0026), updated by vtinput.c and read by
// the diagnostic log writer in vtoutput.c. These count what actually
// arrived from the terminal and what actually reached the console, which is
// the ground truth needed to pin down any residual "the terminal shows
// something other than what I typed" behavior.
//

extern ULONG ConPtyDiagInputBytes;	// total VT input bytes received
extern ULONG ConPtyDiagCtrlCCount;	// ^C (0x03) bytes received from the terminal
extern ULONG ConPtyDiagEventsInjected;	// input records injected into the console

//
// agent.c
//

BOOLEAN ConPtyResizeConsole(
	IN	HANDLE	ConsoleHandle,
	IN	SHORT	Width,
	IN	SHORT	Height);

//
// Returns TRUE when both the console screen buffer and the visible window
// have exactly the requested dimensions.
//

BOOLEAN ConPtyConsoleGeometryMatches(
	IN	HANDLE	ConsoleHandle,
	IN	SHORT	Width,
	IN	SHORT	Height);

BOOLEAN ConPtyWriteOutput(
	IN	CONST BYTE *	Buffer,
	IN	ULONG		BufferCb);

VOID ConPtyTerminateClients(
	VOID);

//
// vtinput.c
//

DWORD WINAPI ConPtyInputThread(
	IN	PVOID	Parameter);

VOID ConPtyInputResetCursorPending(
	VOID);

//
// vtoutput.c
//

DWORD WINAPI ConPtyOutputThread(
	IN	PVOID	Parameter);

#endif
