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
} CONPTY_AGENT_STATE;

extern CONPTY_AGENT_STATE ConPtyAgentState;

//
// agent.c
//

BOOLEAN ConPtyResizeConsole(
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
