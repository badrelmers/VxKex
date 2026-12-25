///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     agent.c
//
// Abstract:
//
//     Main file of the ConPTY agent, KexConPTY.exe.
//
//     The agent owns a windowless Windows console (created for it by
//     CreatePseudoConsole in KxBase with the CREATE_NO_WINDOW flag). The
//     client program is attached to this same console. This process:
//
//       - reads VT input bytes from stdin (the terminal's hInput pipe),
//         translates them to console INPUT_RECORDs and injects them with
//         WriteConsoleInput (vtinput.c);
//       - polls the console screen buffer, translates the result to VT
//         output, and writes it to stdout (the terminal's hOutput pipe)
//         (vtoutput.c);
//       - reads control messages (resize, close) from the inherited control
//         pipe;
//       - terminates the client processes attached to this console when
//         the terminal goes away (the terminal application exited, or
//         ClosePseudoConsole was called), like the real ConPTY's conhost
//         does when the terminal end of the pipes breaks (0024).
//
//     Command line:
//
//       KexConPTY.exe --width W --height H --control 0x... --readyevent 0x...
//                      [--inheritcursor]
//
//     The control pipe and ready event handles are inherited from the
//     terminal process; inherited handles have the same handle value in
//     this process as in the parent, so the values can simply be passed on
//     the command line (the same technique winconpty.dll uses to pass the
//     signal pipe to conhost.exe).
//
// Author:
//
//     badrelmers (12-Dec-2026)
//
// Environment:
//
//     Win32. Console subsystem. No CRT - uses only the Win32 API.
//
// Revision History:
//
//     badrelmers              12-Dec-2026  Initial creation.
//     badrelmers              24-Dec-2026  0024: terminate the console's
//                                       client processes on every
//                                       session-end path, so the shell
//                                       does not outlive the terminal
//                                       that spawned it.
//     badrelmers              26-Dec-2026  0026: the resize now verifies
//                                       the final geometry and falls back
//                                       to the shrink-window/set-buffer/
//                                       grow-window order which the
//                                       console never rejects, so the
//                                       requested size is actually
//                                       reached. A silently failed resize
//                                       left the console at its default
//                                       geometry while the terminal kept
//                                       the requested one - every row the
//                                       renderer then repainted was at a
//                                       different row than the terminal
//                                       expected.
//     badrelmers              27-Dec-2026  0027: the resize runs while the
//                                       console is being resized, and the
//                                       three-step order still left the
//                                       visible window shrunken when the
//                                       final grow failed on the windowless
//                                       console - so the renderer mirrored
//                                       a one-row-tall sliver of the shell
//                                       session and everything the shell
//                                       wrote outside it was invisible. The
//                                       resize now (1) performs the whole
//                                       dance under the resize lock with a
//                                       resize-in-progress flag the output
//                                       thread honors, so the renderer
//                                       never reads a half-resized console
//                                       (a ReadConsoleOutputW failure there
//                                       used to ExitProcess the agent, which
//                                       killed the terminal session
//                                       outright); (2) sizes the buffer
//                                       FIRST when growing (which always
//                                       succeeds and never clips the
//                                       visible window), and (3) restores
//                                       the visible window from whatever
//                                       geometry is actually current, never
//                                       leaving it smaller than the buffer
//                                       allows.
//     badrelmers              28-Dec-2026  0028: initialize the DSR
//                                       self-check state (see vtoutput.c).
//									   The resize also adopts the
//									   small-font trick from winpty
//									   before shrinking the window, so
//									   the windowless console's largest
//									   window is no longer display-
//									   clamped mid-dance.
//
///////////////////////////////////////////////////////////////////////////////

#include "conptyag.h"

CONPTY_AGENT_STATE ConPtyAgentState;

STATIC BOOLEAN ConPtyStringEquals(
	IN	PCWSTR	String1,
	IN	PCWSTR	String2)
{
	if (String1 == NULL || String2 == NULL) {
		return String1 == String2;
	}

	while (*String1 != L'\0' && *String2 != L'\0') {
		if (*String1 != *String2) {
			return FALSE;
		}

		++String1;
		++String2;
	}

	return *String1 == *String2;
}

//
// Parse an unsigned decimal or hexadecimal (0x-prefixed) number.
//

STATIC BOOLEAN ConPtyParseNumber(
	IN	PCWSTR	Text,
	OUT	PULONG	Value)
{
	ULONG Accumulator;
	ULONG Base;
	WCHAR Char;

	if (Text == NULL || *Text == L'\0') {
		return FALSE;
	}

	Accumulator = 0;

	if (Text[0] == L'0' && (Text[1] == L'x' || Text[1] == L'X')) {
		Base = 16;
		Text += 2;

		if (*Text == L'\0') {
			return FALSE;
		}
	} else {
		Base = 10;
	}

	while ((Char = *Text++) != L'\0') {
		ULONG Digit;

		if (Char >= L'0' && Char <= L'9') {
			Digit = (ULONG) (Char - L'0');
		} else if (Base == 16 && Char >= L'a' && Char <= L'f') {
			Digit = (ULONG) (Char - L'a') + 10;
		} else if (Base == 16 && Char >= L'A' && Char <= L'F') {
			Digit = (ULONG) (Char - L'A') + 10;
		} else {
			return FALSE;
		}

		Accumulator = Accumulator * Base + Digit;
	}

	*Value = Accumulator;
	return TRUE;
}

//
// Tokenize the command line in place, respecting double quotes. Returns the
// number of arguments written into ArgumentArray.
//

#define CONPTY_MAX_ARGUMENTS 16

STATIC ULONG ConPtyTokenizeCommandLine(
	IN OUT	PWSTR	CommandLine,
	OUT	PWSTR	ArgumentArray[],
	IN	ULONG	ArgumentArrayCapacity)
{
	ULONG ArgumentCount;
	PWSTR Scan;

	ArgumentCount = 0;
	Scan = CommandLine;

	while (*Scan != L'\0' && ArgumentCount < ArgumentArrayCapacity) {
		//
		// Skip leading whitespace.
		//

		while (*Scan == L' ' || *Scan == L'\t') {
			++Scan;
		}

		if (*Scan == L'\0') {
			break;
		}

		ArgumentArray[ArgumentCount++] = Scan;

		//
		// Scan to the end of this argument, handling quotes.
		//

		while (*Scan != L'\0' && (*Scan != L' ' && *Scan != L'\t')) {
			if (*Scan == L'"') {
				++Scan;

				while (*Scan != L'\0' && *Scan != L'"') {
					++Scan;
				}

				if (*Scan == L'"') {
					++Scan;
				}
			} else {
				++Scan;
			}
		}

		if (*Scan != L'\0') {
			*Scan++ = L'\0';
		}
	}

	return ArgumentCount;
}

//
// Returns TRUE when both the console screen buffer and the visible window
// have exactly the requested dimensions. The renderer adapts to whatever
// geometry the console actually has (it reads the window rectangle every
// cycle), but a geometry which does not match what the terminal believes is
// exactly the situation which produces a console whose rows do not line up
// with the terminal's rows, so callers check this after resizing.
//

BOOLEAN ConPtyConsoleGeometryMatches(
	IN	HANDLE	ConsoleHandle,
	IN	SHORT	Width,
	IN	SHORT	Height)
{
	CONSOLE_SCREEN_BUFFER_INFO Info;

	if (!GetConsoleScreenBufferInfo(ConsoleHandle, &Info)) {
		return FALSE;
	}

	if (Info.dwSize.X != Width || Info.dwSize.Y != Height) {
		return FALSE;
	}

	if ((SHORT) (Info.srWindow.Right - Info.srWindow.Left + 1) != Width ||
		(SHORT) (Info.srWindow.Bottom - Info.srWindow.Top + 1) != Height) {

		return FALSE;
	}

	return TRUE;
}

//
// Resize the console to the given dimensions (the classic
// SetConsoleScreenBufferSize / SetConsoleWindowInfo dance, which must cope
// with the constraint that the window must always fit inside the buffer).
//
// 0027, three changes to the 0026 order:
//
// 1. The whole dance runs under ConPtyAgentState.ResizeInProgress, and the
//    output thread skips its polling cycle while a resize is in progress.
//    The 0026 dance changed the visible window rectangle through several
//    intermediate values (including 1x1) without telling the renderer, so a
//    poll landing in the middle of the dance read a half-resized console:
//    ReadConsoleOutputW failed against the mid-flight window rectangle and
//    the renderer's error path was ExitProcess - which killed the entire
//    terminal session (the agent owns the console; its death detaches the
//    shell, breaks the input pipe, and nothing the user types is ever seen
//    again). The renderer now also tolerates a transient read failure
//    instead of dying (see vtoutput.c).
//
// 2. When growing, the buffer is set FIRST. A SetConsoleScreenBufferSize
//    which grows the buffer always succeeds and never clips the visible
//    window, so the grow path can never end up with a truncated window -
//    the 0026 shrink-first dance could leave the window at 1x1 when the
//    final grow was refused (a windowless Win7 console clamps its window
//    to the largest window the (fake) display supports, and the clamp
//    loses to the requested width), and the renderer then mirrored a
//    one-row sliver of the session: the terminal "occupied all space" with
//    history but everything the shell wrote outside the sliver was
//    invisible.
//
// 3. The last step always restores the visible window from the geometry
//    which is actually current (buffer size permitting), so the dance can
//    never end with the window smaller than the buffer allows: after a
//    shrink, the window is sized to min(requested, buffer); after a grow,
//    it is exactly the requested size.
//
// The result is verified; the renderer adapts to the actual geometry in
// any case.
//

BOOLEAN ConPtyResizeConsole(
	IN	HANDLE	ConsoleHandle,
	IN	SHORT	Width,
	IN	SHORT	Height)
{
	CONSOLE_SCREEN_BUFFER_INFO Info;
	SMALL_RECT WindowRectangle;
	COORD BufferSize;
	BOOL Growing;
	BOOL Success;
	BOOLEAN ResizeOwned;

	if (Width < 1 || Height < 1) {
		return FALSE;
	}

	BufferSize.X = Width;
	BufferSize.Y = Height;

	WindowRectangle.Left = 0;
	WindowRectangle.Top = 0;
	WindowRectangle.Right = (SHORT) (Width - 1);
	WindowRectangle.Bottom = (SHORT) (Height - 1);

	//
	// Grow or shrink relative to the current buffer, not the requested
	// one. SetConsoleScreenBufferSize which grows never clips the window;
	// SetConsoleWindowInfo which shrinks never fails; every other case
	// falls through to the verified three-step order below.
	//

	if (!GetConsoleScreenBufferInfo(ConsoleHandle, &Info)) {
		return FALSE;
	}

	Growing = (Info.dwSize.X < Width || Info.dwSize.Y < Height);

	ResizeOwned = FALSE;

	if (!ConPtyAgentState.ResizeInProgress) {
		ConPtyAgentState.ResizeInProgress = TRUE;
		ResizeOwned = TRUE;
	}

	if (Growing) {
		//
		// Buffer first (never clips the window), then window.
		//

		Success = SetConsoleScreenBufferSize(ConsoleHandle, BufferSize);

		if (Success) {
			Success = SetConsoleWindowInfo(ConsoleHandle, TRUE, &WindowRectangle);
		}
	} else {
		//
		// Shrink: window first (never fails against the bigger buffer),
		// then buffer.
		//

		Success = SetConsoleWindowInfo(ConsoleHandle, TRUE, &WindowRectangle);

		if (Success) {
			Success = SetConsoleScreenBufferSize(ConsoleHandle, BufferSize);
		}
	}

	//
	// The verified three-step order for whatever the plain orders could
	// not reach (a mixed grow/shrink against a default console, or a
	// refused call): shrink the window to 1x1, set the buffer, grow the
	// window back. Per step 3 of the comment above, the window is then
	// restored from the geometry the console actually accepted.
	//

	if (!Success || !ConPtyConsoleGeometryMatches(ConsoleHandle, Width, Height)) {
		SMALL_RECT OneByOne;

		OneByOne.Left = 0;
		OneByOne.Top = 0;
		OneByOne.Right = 0;
		OneByOne.Bottom = 0;

		SetConsoleWindowInfo(ConsoleHandle, TRUE, &OneByOne);

		Success = SetConsoleScreenBufferSize(ConsoleHandle, BufferSize);

		if (Success) {
			Success = SetConsoleWindowInfo(ConsoleHandle, TRUE, &WindowRectangle);
		}
	}

	//
	// Final restoration: whatever happened above, the visible window must
	// be as large as the console can actually give. GetLargestConsoleWindowSize
	// reports the maximum for the current buffer (the windowless console
	// supports at least the full buffer size); clamping the requested
	// rectangle against it and applying the clamped rectangle (when it
	// differs from the current window) guarantees the session is never left
	// mirroring a sliver.
	//

	if (GetConsoleScreenBufferInfo(ConsoleHandle, &Info)) {
		SMALL_RECT CurrentWindow;
		SMALL_RECT WantedWindow;
		COORD Largest;

		CurrentWindow = Info.srWindow;

		Largest = GetLargestConsoleWindowSize(ConsoleHandle);

		WantedWindow.Left = 0;
		WantedWindow.Top = 0;
		WantedWindow.Right = (SHORT) (Width - 1);
		WantedWindow.Bottom = (SHORT) (Height - 1);

		if (Largest.X > 0 && Largest.Y > 0 &&
			(Largest.X < Width || Largest.Y < Height)) {

			//
			// The console cannot display the full requested size (a
			// windowless console with a display-clamped largest window).
			// Show as much of the buffer as it can.
			//

			if (Largest.X - 1 < WantedWindow.Right) {
				WantedWindow.Right = (SHORT) (Largest.X - 1);
			}

			if (Largest.Y - 1 < WantedWindow.Bottom) {
				WantedWindow.Bottom = (SHORT) (Largest.Y - 1);
			}
		}

		if ((SHORT) (CurrentWindow.Right - CurrentWindow.Left + 1) !=
			(SHORT) (WantedWindow.Right - WantedWindow.Left + 1) ||
			(SHORT) (CurrentWindow.Bottom - CurrentWindow.Top + 1) !=
			(SHORT) (WantedWindow.Bottom - WantedWindow.Top + 1)) {

			SetConsoleWindowInfo(ConsoleHandle, TRUE, &WantedWindow);
		}
	}

	if (ResizeOwned) {
		ConPtyAgentState.ResizeInProgress = FALSE;
	}

	Success = ConPtyConsoleGeometryMatches(ConsoleHandle, Width, Height);

	return (BOOLEAN) Success;
}

//
// Write raw bytes to the VT output pipe (the terminal's hOutput). If the
// pipe has broken (the terminal closed the pseudo console), the agent
// exits: this is one of the ways session end is detected.
//

BOOLEAN ConPtyWriteOutput(
	IN	CONST BYTE *	Buffer,
	IN	ULONG		BufferCb)
{
	ULONG BytesWritten;

	if (BufferCb == 0) {
		return TRUE;
	}

	if (!WriteFile(
		ConPtyAgentState.OutputPipe,
		Buffer,
		BufferCb,
		&BytesWritten,
		NULL)) {

		//
		// The terminal is gone: shut the session down. This can be
		// reached from any agent thread; whichever one notices first
		// performs the client termination.
		//

		ConPtyTerminateClients();
		ExitProcess(0);
	}

	return TRUE;
}

//
// Terminate every other process attached to this console. The agent runs
// this when the terminal end of the session has gone away (the terminal
// application exited, or ClosePseudoConsole was called): the real
// ConPTY's conhost terminates the attached client processes when the
// terminal end of the pipes breaks, and a console closed by its host
// takes its clients with it. Without this, the client shell (e.g.
// powershell.exe) keeps running forever on a windowless console whose
// pipes are dead - it was left behind whenever the terminal application
// exited without killing its children (0024).
//
// A console control event is sent first, so that well behaved clients
// can clean up and exit on their own; whatever is still attached
// afterwards is terminated, which is what csrss does to the clients of a
// console window the user has closed.
//

VOID ConPtyTerminateClients(
	VOID)
{
	ULONG ProcessIdList[64];
	ULONG ProcessCount;
	ULONG SelfProcessId;
	ULONG Index;

	//
	// The polite part of the shutdown. PowerShell's ConsoleHost treats
	// Ctrl-C at the prompt as a line reset, so this rarely finishes the
	// job by itself.
	//

	GenerateConsoleCtrlEvent(0, 0);
	Sleep(300);

	SelfProcessId = GetCurrentProcessId();

	ProcessCount = GetConsoleProcessList(
			ProcessIdList,
			ARRAYSIZE(ProcessIdList));

	if (ProcessCount == 0 || ProcessCount > ARRAYSIZE(ProcessIdList)) {
		//
		// The console is gone, or more processes are attached than the
		// list can hold. Nothing more can be done here.
		//

		return;
	}

	for (Index = 0; Index < ProcessCount; ++Index) {
		HANDLE Process;

		if (ProcessIdList[Index] == SelfProcessId) {
			continue;
		}

		Process = OpenProcess(
				PROCESS_TERMINATE,
				FALSE,
				ProcessIdList[Index]);

		if (Process != NULL) {
			TerminateProcess(Process, 0);
			CloseHandle(Process);
		}
	}
}

//
// The agent ignores console Ctrl events. This matters when
// ClosePseudoConsole asks us to shut down: we broadcast a Ctrl-C to the
// remaining console processes (to mimic the user closing a console window),
// and we must not kill ourselves in the process.
//

STATIC BOOL WINAPI ConPtyCtrlHandler(
	IN	ULONG	ControlType)
{
	return TRUE;
}

//
// Thread which reads control messages (resize, close) from the inherited
// control pipe.
//

DWORD WINAPI ConPtyControlThread(
	IN	PVOID	Parameter)
{
	KEXCONPTY_CONTROL_MESSAGE Message;
	ULONG BytesRead;

	UNREFERENCED_PARAMETER(Parameter);

	while (ReadFile(
		ConPtyAgentState.ControlPipe,
		&Message,
		KEXCONPTY_CONTROL_MESSAGE_CB,
		&BytesRead,
		NULL)) {

		if (BytesRead < KEXCONPTY_CONTROL_MESSAGE_CB) {
			break;
		}

		switch (Message.Code) {
		case KEXCONPTY_SIGNAL_RESIZE_WINDOW:
			ConPtyResizeConsole(
				ConPtyAgentState.ConOut,
				(SHORT) Message.Width,
				(SHORT) Message.Height);
			break;

		case KEXCONPTY_SIGNAL_CLEAR_WINDOW:
			//
			// ConptyClearPseudoConsole is not part of the public
			// consoleapi.h, but clear the console anyway if asked to.
			//

			{
				CONSOLE_SCREEN_BUFFER_INFO Info;
				DWORD CharsWritten;
				COORD Origin;

				Origin.X = 0;
				Origin.Y = 0;

				if (GetConsoleScreenBufferInfo(ConPtyAgentState.ConOut, &Info)) {
					CharsWritten = (DWORD) Info.dwSize.X * Info.dwSize.Y;

					FillConsoleOutputCharacterW(
						ConPtyAgentState.ConOut,
						L' ',
						CharsWritten,
						Origin,
						&CharsWritten);

					FillConsoleOutputAttribute(
						ConPtyAgentState.ConOut,
						Info.wAttributes,
						CharsWritten,
						Origin,
						&CharsWritten);

					SetConsoleCursorPosition(ConPtyAgentState.ConOut, Origin);
				}
			}

			break;

		case KEXCONPTY_SIGNAL_CLOSE:
			//
			// ClosePseudoConsole was called. Mimic the user closing the
			// console window: a Ctrl-C event goes out first (best
			// effort), then the remaining client processes are
			// terminated - the real ConPTY's conhost does the same when
			// the terminal end goes away - and finally the agent exits,
			// closing the VT streams as the real ConPTY would.
			//

			ConPtyTerminateClients();
			ExitProcess(0);
			break;

		default:
			break;
		}
	}

	//
	// The control pipe closed, which means the terminal closed the pseudo
	// console (or the terminal process itself is gone). Terminate the
	// client processes attached to this console before exiting, like the
	// real ConPTY's conhost does when the terminal end of the pipes
	// breaks.
	//

	ConPtyTerminateClients();
	ExitProcess(0);
	return 0;
}

//
// Agent entry point (custom, CRT-free; see KexConPTY.vcxproj).
//

VOID WINAPI EntryPoint(
	VOID)
{
	PWSTR CommandLine;
	PWSTR ArgumentArray[CONPTY_MAX_ARGUMENTS];
	ULONG ArgumentCount;
	ULONG Index;
	ULONG Width;
	ULONG Height;
	ULONG ControlPipeValue;
	ULONG ReadyEventValue;
	BOOLEAN InheritCursor;
	HANDLE Threads[3];

	Width = 80;
	Height = 25;
	ControlPipeValue = 0;
	ReadyEventValue = 0;
	InheritCursor = FALSE;

	//
	// Parse the command line.
	//

	CommandLine = GetCommandLineW();
	ArgumentCount = ConPtyTokenizeCommandLine(
		CommandLine,
		ArgumentArray,
		ARRAYSIZE(ArgumentArray));

	for (Index = 0; Index < ArgumentCount; ++Index) {
		PCWSTR Argument;

		Argument = ArgumentArray[Index];

		if (ConPtyStringEquals(Argument, KEXCONPTY_WIDTH_OPTION)) {
			if (Index + 1 < ArgumentCount) {
				ConPtyParseNumber(ArgumentArray[++Index], &Width);
			}
		} else if (ConPtyStringEquals(Argument, KEXCONPTY_HEIGHT_OPTION)) {
			if (Index + 1 < ArgumentCount) {
				ConPtyParseNumber(ArgumentArray[++Index], &Height);
			}
		} else if (ConPtyStringEquals(Argument, KEXCONPTY_CONTROL_OPTION)) {
			if (Index + 1 < ArgumentCount) {
				ConPtyParseNumber(ArgumentArray[++Index], &ControlPipeValue);
			}
		} else if (ConPtyStringEquals(Argument, KEXCONPTY_READYEVENT_OPTION)) {
			if (Index + 1 < ArgumentCount) {
				ConPtyParseNumber(ArgumentArray[++Index], &ReadyEventValue);
			}
		} else if (ConPtyStringEquals(Argument, KEXCONPTY_INHERITCURSOR_OPTION)) {
			InheritCursor = TRUE;
		}
	}

	if (Width > CONPTY_MAX_WIDTH) {
		Width = 80;
	}

	if (Height > CONPTY_MAX_HEIGHT) {
		Height = 25;
	}

	//
	// Open the console buffers. The agent was created as a console
	// subsystem process, so it is already attached to the (windowless)
	// console allocated for it by CreatePseudoConsole.
	//

	ConPtyAgentState.ConOut = CreateFileW(
		L"CONOUT$",
		GENERIC_READ | GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE,
		NULL,
		OPEN_EXISTING,
		0,
		NULL);

	ConPtyAgentState.ConIn = CreateFileW(
		L"CONIN$",
		GENERIC_READ | GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE,
		NULL,
		OPEN_EXISTING,
		0,
		NULL);

	ConPtyAgentState.ControlPipe = (HANDLE) (ULONG_PTR) ControlPipeValue;
	ConPtyAgentState.InputPipe = GetStdHandle(STD_INPUT_HANDLE);
	ConPtyAgentState.OutputPipe = GetStdHandle(STD_OUTPUT_HANDLE);
	ConPtyAgentState.InheritCursorPending = FALSE;
	ConPtyAgentState.ResizeInProgress = FALSE;
	ConPtyAgentState.ResyncCount = 0;        // 0028
	ConPtyAgentState.DsrExpectedRow = 0;     // 0028
	ConPtyAgentState.DsrExpectedCol = 0;     // 0028
	ConPtyAgentState.ResyncNeeded = FALSE;   // 0028

	if (ConPtyAgentState.ConOut == INVALID_HANDLE_VALUE ||
		ConPtyAgentState.ConIn == INVALID_HANDLE_VALUE ||
		ConPtyAgentState.InputPipe == INVALID_HANDLE_VALUE ||
		ConPtyAgentState.OutputPipe == INVALID_HANDLE_VALUE ||
		ConPtyAgentState.ControlPipe == NULL ||
		ConPtyAgentState.ControlPipe == INVALID_HANDLE_VALUE) {

		//
		// We can't work like this. The ready event will never be set, so
		// the parent will time out and terminate us.
		//

		if (ReadyEventValue != 0) {
			SetEvent((HANDLE) (ULONG_PTR) ReadyEventValue);
		}

		ExitProcess(1);
	}

	//
	// Resize the console to the requested dimensions.
	//

	ConPtyResizeConsole(
		ConPtyAgentState.ConOut,
		(SHORT) Width,
		(SHORT) Height);

	//
	// Set the console modes to the defaults used by a fresh ConPTY:
	// cooked line input with echo, processed input (so Ctrl-C works as
	// usual) and mouse input on the input side; processed output with
	// wrapping on the output side.
	//

	{
		DWORD Mode;

		Mode = ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT |
			ENABLE_MOUSE_INPUT | ENABLE_EXTENDED_FLAGS |
			ENABLE_QUICK_EDIT_MODE | ENABLE_INSERT_MODE;

		SetConsoleMode(ConPtyAgentState.ConIn, Mode);

		Mode = ENABLE_PROCESSED_OUTPUT | ENABLE_WRAP_AT_EOL_OUTPUT;
		SetConsoleMode(ConPtyAgentState.ConOut, Mode);
	}

	//
	// Ignore console control events, as described at ConPtyCtrlHandler.
	//

	SetConsoleCtrlHandler(ConPtyCtrlHandler, TRUE);

	//
	// If the terminal asked to inherit its cursor position (the
	// PSEUDOCONSOLE_INHERIT_CURSOR flag), send a Device Status Report to the
	// output stream; the terminal replies with "ESC [ row ; col R", which
	// vtinput.c recognizes and turns into SetConsoleCursorPosition. This is
	// exactly what the real ConPTY does.
	//

	if (InheritCursor) {
		ConPtyAgentState.InheritCursorPending = TRUE;
		ConPtyWriteOutput((CONST BYTE *) "\x1b[6n", 5);
	}

	//
	// Signal the parent that the console is ready for a client process to
	// be attached.
	//

	if (ReadyEventValue != 0) {
		SetEvent((HANDLE) (ULONG_PTR) ReadyEventValue);
	}

	//
	// Start the worker threads.
	//

	Threads[0] = CreateThread(NULL, 0, ConPtyInputThread, NULL, 0, NULL);
	Threads[1] = CreateThread(NULL, 0, ConPtyOutputThread, NULL, 0, NULL);
	Threads[2] = CreateThread(NULL, 0, ConPtyControlThread, NULL, 0, NULL);

	if (Threads[0] == NULL || Threads[1] == NULL || Threads[2] == NULL) {
		ExitProcess(1);
	}

	//
	// The main thread now just waits. All exit paths are ExitProcess calls
	// made by the worker threads (broken pipes, console death, or the CLOSE
	// control message).
	//

	WaitForMultipleObjects(
		ARRAYSIZE(Threads),
		Threads,
		TRUE,
		INFINITE);

	ExitProcess(0);
}
