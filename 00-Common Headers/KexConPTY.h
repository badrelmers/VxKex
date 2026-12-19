///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     KexConPTY.h
//
// Abstract:
//
//     Shared definitions for the VxKex ConPTY (pseudo console) support.
//
//     This header is included by:
//
//       1. 01-Extended DLLs/KxBase (the ConPTY API provider, which runs
//          inside the terminal application, e.g. Zed, VS Code, Windows
//          Terminal, ...)
//       2. KexConPTY (the pseudo console host agent process, which owns a
//          windowless Windows 7 console shared with the client application)
//
//     The two processes communicate over two anonymous pipes:
//
//       - the PTY data channel, which is made up of the hInput/hOutput
//         handles passed to CreatePseudoConsole by the terminal application.
//         The agent reads VT input bytes from hInput and writes VT output
//         bytes to hOutput. This matches the real ConPTY contract, where the
//         two caller-provided pipes are used directly as the pseudo console
//         data streams.
//
//       - the control pipe, created by KxBase and inherited by the agent.
//         KxBase writes fixed-size control messages (resize, close) into it.
//
//     In addition, an inheritable event object is used for the startup
//     handshake (the agent signals the event once it has allocated and
//     resized its console), and the handle values of the control pipe and
//     the event object are passed to the agent on its command line. This is
//     the same technique that Microsoft's winconpty.dll uses to pass the
//     signal pipe handle to conhost.exe ("--signal 0x%tx").
//
// Author:
//
//     vxiiduu (12-Dec-2026)
//
// Environment:
//
//     Win32
//
// Revision History:
//
//     vxiiduu              12-Dec-2026  Initial creation.
//
///////////////////////////////////////////////////////////////////////////////

#pragma once

//
// Flags for CreatePseudoConsole. The real consoleapi.h (from a newer SDK)
// defines these; Windows 7 SDKs don't, so provide them if missing.
//

#ifndef PSEUDOCONSOLE_INHERIT_CURSOR
#  define PSEUDOCONSOLE_INHERIT_CURSOR 0x1
#endif

//
// Magic number identifying the pseudo console object. It allows us to
// validate opaque HPCON handles in a world where any invalid pointer could
// otherwise be passed to us.
//

#define KEXCONPTY_OBJECT_MAGIC 0x5950434B // 'KCPY'

//
// Command line options understood by KexConPTY.exe.
//

#define KEXCONPTY_WIDTH_OPTION L"--width"
#define KEXCONPTY_HEIGHT_OPTION L"--height"
#define KEXCONPTY_CONTROL_OPTION L"--control"
#define KEXCONPTY_READYEVENT_OPTION L"--readyevent"
#define KEXCONPTY_INHERITCURSOR_OPTION L"--inheritcursor"

//
// Control pipe messages. These are sent by KxBase (inside the terminal
// application) to the agent process. The messages are all the same size,
// so the agent can parse the stream trivially.
//
// The values were chosen to match the PTY_SIGNAL_* values used by the real
// ConPTY implementation in Microsoft's winconpty.dll, so that anyone
// debugging the system with a pipe sniffer sees familiar codes.
//

#define KEXCONPTY_SIGNAL_RESIZE_WINDOW 3 // PTY_SIGNAL_RESIZE_WINDOW
#define KEXCONPTY_SIGNAL_CLEAR_WINDOW 4  // PTY_SIGNAL_CLEAR_WINDOW
#define KEXCONPTY_SIGNAL_CLOSE 7        // PTY_SIGNAL_REAP? (we define our own)

#pragma pack(push, 1)
typedef struct _KEXCONPTY_CONTROL_MESSAGE {
        USHORT Code;    // KEXCONPTY_SIGNAL_*
        USHORT Width;   // new width (resize only)
        USHORT Height;  // new height (resize only)
        USHORT Spare;
} KEXCONPTY_CONTROL_MESSAGE, *PKEXCONPTY_CONTROL_MESSAGE;
#pragma pack(pop)

#define KEXCONPTY_CONTROL_MESSAGE_CB sizeof(KEXCONPTY_CONTROL_MESSAGE)

//
// How long CreatePseudoConsole waits for the agent to finish initializing
// its console (and signal the ready event) before failing the call.
//

#define KEXCONPTY_STARTUP_TIMEOUT_MS 10000

//
// The name of the agent executable, located in the VxKex installation
// directory (e.g. C:\Program Files\VxKex\KexConPTY.exe).
//

#define KEXCONPTY_AGENT_NAME L"KexConPTY.exe"
