///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     vtinput.c
//
// Abstract:
//
//     VT input parser for the ConPTY agent.
//
//     Reads UTF-8 bytes and VT sequences from the terminal (the hInput pipe
//     passed to CreatePseudoConsole) and translates them into console
//     INPUT_RECORDs, which are injected into the console with
//     WriteConsoleInput.
//
//     This is the same translation the real ConPTY performs inside conhost:
//     the terminal speaks xterm-style input, and the client program sees
//     ordinary Win32 console input.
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
//     badrelmers              24-Dec-2026  0024: the input-pipe EOF path
//                                       now terminates the console's
//                                       client processes before the
//                                       agent exits.
//     badrelmers              26-Dec-2026  0026: a terminal ^C byte now
//                                       raises the console Ctrl-C event
//                                       itself (GenerateConsoleCtrlEvent)
//                                       in addition to the injected key
//                                       record, so Ctrl-C has its effect
//                                       no matter whether the client
//                                       reads cooked or raw input; a lone
//                                       ESC byte at the end of a read
//                                       batch is recognized as the Esc key
//                                       after a short grace period (it
//                                       used to be swallowed until the
//                                       next key arrived, and was then
//                                       misparsed as Alt+key); an OSC
//                                       string which never terminates
//                                       can no longer wedge the parser and
//                                       swallow every subsequent input
//                                       byte; WriteConsoleInput is retried
//                                       instead of silently dropping
//                                       records when the console input
//                                       buffer is momentarily full; and
//                                       the diagnostic counters for
//                                       KEXCONPTY_DIAG were added.
//     badrelmers              27-Dec-2026  0027: the explicit Ctrl-C
//                                       event is now raised only when the
//                                       console is in raw input mode (a
//                                       cooked-mode console gets the signal
//                                       from the queued record; the double
//                                       signal aborted the client's read
//                                       mid-line and left the prompt
//                                       swallowing keystrokes), and the
//                                       OSC ESC-\ terminator no longer
//                                       leaks its '\' into the input line
//                                       as a typed character.
//     badrelmers              28-Dec-2026  0028: the Ctrl-C split now
//                                       matches conhost exactly (the
//                                       cooked-mode record was proven
//                                       NOT to signal on the agent's
//                                       console - `date` kept running
//                                       after ^C - so the event is sent
//                                       in every mode and the record is
//                                       suppressed in cooked processed
//                                       mode, where the event alone is
//                                       the faithful conhost behavior);
//                                       and a CPR reply to the renderer's
//                                       cursor-position self-check is
//                                       no longer mistaken for the
//                                       INHERIT_CURSOR handshake reply.
//
///////////////////////////////////////////////////////////////////////////////

#include "conptyag.h"

//
// Parser states.
//

#define VT_STATE_GROUND 0
#define VT_STATE_ESC 1
#define VT_STATE_CSI 2
#define VT_STATE_SS3 3
#define VT_STATE_OSC 4
#define VT_STATE_X10MOUSE 5
#define VT_STATE_OSC_ST 6   // 0027: the byte after the ESC of an OSC terminator

#define VT_MAX_PARAMETERS 16

//
// Input events are batched and flushed with one WriteConsoleInput call.
//

#define VT_INPUT_EVENT_BATCH 128

typedef struct _VT_PARSER_STATE {
	ULONG State;
	ULONG Parameters[VT_MAX_PARAMETERS];
	ULONG ParameterCount;
	ULONG CurrentParameter;
	BOOLEAN HaveCurrentParameter;
	ULONG PrivateMarker;      // 0, '?', '>', '<', '='
	BOOLEAN Utf8Pending;      // in the middle of a multi-byte sequence
	ULONG Utf8Accumulator;
	ULONG Utf8BytesRemaining;
	ULONG X10MouseBytesRemaining;
	ULONG X10MouseData[3];
	ULONG OscBytesSeen;	// 0026: runaway-OSC guard
} VT_PARSER_STATE;

STATIC VT_PARSER_STATE VtParser;

STATIC INPUT_RECORD VtEventBatch[VT_INPUT_EVENT_BATCH];
STATIC ULONG VtEventCount;

//
// Diagnostic counters (0026), read by the diagnostic log writer in
// vtoutput.c.
//

ULONG ConPtyDiagInputBytes;
ULONG ConPtyDiagCtrlCCount;
ULONG ConPtyDiagEventsInjected;

//
// Flush pending input records into the console. The console input buffer is
// finite; if a client is not reading for a moment (startup, a modal dialog,
// a big paste), WriteConsoleInput can accept fewer records than requested,
// and a failed or partial write used to drop the remainder silently. The
// write is now retried for a while before giving up, so keystrokes are not
// lost (0026).
//

#define VT_INPUT_WRITE_ATTEMPTS 50

STATIC VOID VtFlushEvents(
	VOID)
{
	ULONG Remaining;
	ULONG Attempt;

	if (VtEventCount == 0) {
		return;
	}

	Remaining = VtEventCount;
	Attempt = 0;

	while (Remaining > 0) {
		ULONG Written;

		Written = 0;

		if (WriteConsoleInputW(
		ConPtyAgentState.ConIn,
			&VtEventBatch[VtEventCount - Remaining],
			Remaining,
			&Written) && Written > 0) {

			ConPtyDiagEventsInjected += Written;
			Remaining -= Written;
			Attempt = 0;
			continue;
		}

		if (++Attempt >= VT_INPUT_WRITE_ATTEMPTS) {
			break;
		}

		Sleep(10);
	}

	VtEventCount = 0;
}

//
// Add an event to the batch, flushing if necessary.
//

STATIC VOID VtAddEvent(
	IN	CONST INPUT_RECORD *Event)
{
	if (VtEventCount == ARRAYSIZE(VtEventBatch)) {
		VtFlushEvents();
	}

	VtEventBatch[VtEventCount] = *Event;
	++VtEventCount;
}

//
// Build a KEY_EVENT record. KeyDown is always TRUE: the Win32 console input
// queue is level-triggered for most clients, and cooked-mode line editing
// only cares about down events.
//

STATIC VOID VtEmitKey(
	IN	WORD	VirtualKey,
	IN	WCHAR	Character,
	IN	ULONG	ControlKeyState,
	IN	ULONG	ExtraFlags)
{
	INPUT_RECORD Event;

	Event.EventType = KEY_EVENT;
	Event.Event.KeyEvent.bKeyDown = TRUE;
	Event.Event.KeyEvent.wRepeatCount = 1;
	Event.Event.KeyEvent.wVirtualKeyCode = VirtualKey;
	Event.Event.KeyEvent.wVirtualScanCode = (WORD) MapVirtualKeyW(
		VirtualKey,
		MAPVK_VK_TO_VSC);
	Event.Event.KeyEvent.uChar.UnicodeChar = Character;
	Event.Event.KeyEvent.dwControlKeyState = ControlKeyState | ExtraFlags;

	VtAddEvent(&Event);
}

//
// Build a MOUSE_EVENT record. X and Y are 1-based (as in the VT sequence).
//

STATIC VOID VtEmitMouse(
	IN	ULONG	ButtonState,
	IN	ULONG	ControlKeyState,
	IN	ULONG	EventFlags,
	IN	SHORT	X,
	IN	SHORT	Y)
{
	INPUT_RECORD Event;

	Event.EventType = MOUSE_EVENT;
	Event.Event.MouseEvent.dwMousePosition.X = (SHORT) (X - 1);
	Event.Event.MouseEvent.dwMousePosition.Y = (SHORT) (Y - 1);
	Event.Event.MouseEvent.dwButtonState = ButtonState;
	Event.Event.MouseEvent.dwControlKeyState = ControlKeyState;
	Event.Event.MouseEvent.dwEventFlags = EventFlags;

	VtAddEvent(&Event);
}

//
// Map a Win32 virtual key to the console control key state and emit helper
// for "navigation" keys (they also set the ENHANCED_KEY flag, exactly as a
// real keyboard would).
//

STATIC VOID VtEmitNavigationKey(
	IN	WORD	VirtualKey,
	IN	ULONG	ControlKeyState)
{
	//
	// Navigation keys on a real keyboard arrive with the ENHANCED_KEY flag
	// set, so the console clients (e.g. cmd.exe's line editor) can tell them
	// apart from numpad keys.
	//

	VtEmitKey(
		VirtualKey,
		0,
		ControlKeyState,
		ENHANCED_KEY);
}

//
// Emit a plain character, filling in the virtual key code with VkKeyScanW.
//

STATIC VOID VtEmitChar(
	IN	WCHAR	Character,
	IN	ULONG	ControlKeyState)
{
	SHORT ScanResult;
	WORD VirtualKey;

	if (ControlKeyState == 0) {
		ScanResult = VkKeyScanW(Character);
	} else {
		ScanResult = -1;
	}

	VirtualKey = 0;

	if (ScanResult != -1) {
		BYTE ShiftState;

		VirtualKey = (WORD) (ScanResult & 0xFF);
		ShiftState = (BYTE) ((ScanResult >> 8) & 0xFF);

		//
		// VkKeyScanW's shift state: 1 = Shift, 2 = Ctrl, 4 = Alt.
		//

		if (ShiftState & 1) {
			ControlKeyState |= SHIFT_PRESSED;
		}

		if (ShiftState & 2) {
			ControlKeyState |= LEFT_CTRL_PRESSED;
		}

		if (ShiftState & 4) {
			ControlKeyState |= LEFT_ALT_PRESSED;
		}
	}

	VtEmitKey(
		VirtualKey,
		Character,
		ControlKeyState,
		0);
}

//
// Emit one C0 control character (or 0x7F) as a Ctrl+key combination, the
// way a real terminal keyboard does. 0x03 arrives here as Ctrl-C; with
// ENABLE_PROCESSED_INPUT the console turns it into a CTRL_C_EVENT for the
// client.
//
// 0026: for ^C the console Ctrl-C event is raised explicitly as well
// (GenerateConsoleCtrlEvent), exactly like the real ConPTY's conhost does
// for a terminal ^C. The injected key record above is what a raw-input
// client (PSReadLine-style line editors) processes; the explicit event
// guarantees the signal reaches every attached process even when nobody is
// sitting in the cooked read path. A cooked-mode client which also derives
// a signal from the queued record sees the interrupt twice, which is
// cosmetic; a missing Ctrl-C entirely, which is what log29-era sessions
// had, is not.
//
// 0027: the explicit event is now guarded by the console's input mode.
// GenerateConsoleCtrlEvent delivers a CTRL_C_EVENT to every attached
// client IMMEDIATELY - including one sitting in a cooked ReadFile on the
// input buffer, whose read is then aborted before the key record the same
// byte injected ever reaches it. PowerShell's prompt (cooked input) took
// BOTH signals: the record arrived after the event had already cancelled
// the read, and the second ^C landed on a half-reset line state - the
// prompt then swallowed subsequent keystrokes, which read as "Ctrl-C
// breaks the console: I type and nothing shows". The event is now raised
// only when no client can see the record path (raw / processed-input-off
// mode, i.e. the mode a PSReadLine-style client sets, where the console
// does not turn the queued record into a signal by itself); when the
// console IS in processed cooked mode, the queued record alone is the
// faithful conhost behavior and no redundant event is sent.
//

STATIC VOID VtEmitControlChar(
	IN	BYTE	Character)
{
	ULONG ControlKeyState;
	WORD VirtualKey;
	WCHAR UnicodeChar;
	BOOLEAN InjectRecord;

	ControlKeyState = LEFT_CTRL_PRESSED;
	UnicodeChar = (WCHAR) Character;
	InjectRecord = TRUE;

	switch (Character) {
	case 0x08:
	case 0x7F:
		VirtualKey = VK_BACK;
		UnicodeChar = 0x08;
		break;

	case 0x09:
		VirtualKey = VK_TAB;
		break;

	case 0x0A:
	case 0x0D:
		VirtualKey = VK_RETURN;
		break;

	default:
		if (Character == 0) {
			// Ctrl-@ has no letter.
			VirtualKey = 0;
		} else {
			//
			// Ctrl-A .. Ctrl-Z: the letter is character + 'A' - 1.
			//

			VirtualKey = (WORD) (Character + 'A' - 1);
		}

		break;
	}

	//
	// 0028: the Ctrl-C delivery now follows the real conhost split
	// exactly. GenerateConsoleCtrlEvent delivers CTRL_C_EVENT to every
	// attached client IMMEDIATELY, interrupting any cooked read in
	// progress (ERROR_OPERATION_ABORTED) - this is what makes `date`,
	// `pause`, and every other internal cmd.exe command abort, and what
	// a real keyboard Ctrl-C does. The 0027 code sent the event ONLY in
	// raw mode and left the cooked path to the queued key record; the
	// record's cooked-read processing turned out NOT to raise the signal
	// on the console the agent owns (the record is simply echoed as
	// literal "^C" text - the user's `date` session ended with
	// "Enter the new date: (mm-dd-yy) ^C" and the command kept running),
	// so the event must be sent in cooked mode too.
	//
	// To avoid the 0026 double-signal regression (the event aborts a
	// PowerShell cooked read; the record then arrived on the half-reset
	// prompt and the prompt swallowed keystrokes), the RECORD is now
	// suppressed in cooked processed mode: the event alone is the
	// faithful conhost behavior there (it is also why no "^C" echoes).
	// Raw mode keeps the record (PSReadLine-style line editors process
	// the key record themselves; the console derives no signal from it
	// in that mode) and also gets the event, since raw-mode clients
	// register no cooked-read abort path at all.
	//

	if (Character == 0x03) {
		DWORD Mode;

		if (!GetConsoleMode(ConPtyAgentState.ConIn, &Mode)) {
			Mode = 0;
		}

		GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0);

		if (Mode & ENABLE_PROCESSED_INPUT) {
			InjectRecord = FALSE;
		}
	}

	if (InjectRecord) {
		VtEmitKey(
			VirtualKey,
			UnicodeChar,
			ControlKeyState,
			0);
	}
}

//
// Convert an xterm modifier parameter (1..8) to console control key state.
// The parameter value is (1 + shift | 2 alt | 4 ctrl).
//

STATIC ULONG VtModifiersToControlKeyState(
	IN	ULONG	ModifierParameter)
{
	ULONG Bits;
	ULONG ControlKeyState;

	Bits = (ModifierParameter - 1) & 0x7;
	ControlKeyState = 0;

	if (Bits & 0x1) {
		ControlKeyState |= SHIFT_PRESSED;
	}

	if (Bits & 0x2) {
		ControlKeyState |= LEFT_ALT_PRESSED;
	}

	if (Bits & 0x4) {
		ControlKeyState |= LEFT_CTRL_PRESSED;
	}

	return ControlKeyState;
}

//
// Handle a CSI sequence which is known to be a key.
// Parameters[0] is the (possibly implicit) primary parameter;
// Parameters[1], when present, is the modifier.
//

STATIC VOID VtDispatchCsiKey(
	IN	WCHAR	FinalCharacter,
	IN	ULONG	KeyParameter)
{
	ULONG ControlKeyState;
	WORD VirtualKey;

	if (VtParser.ParameterCount >= 2) {
		ControlKeyState = VtModifiersToControlKeyState(VtParser.Parameters[1]);
	} else {
		ControlKeyState = 0;
	}

	VirtualKey = 0;

	switch (FinalCharacter) {
	case L'A': VirtualKey = VK_UP; break;
	case L'B': VirtualKey = VK_DOWN; break;
	case L'C': VirtualKey = VK_RIGHT; break;
	case L'D': VirtualKey = VK_LEFT; break;
	case L'E': VirtualKey = VK_CLEAR; break;
	case L'F': VirtualKey = VK_END; break;
	case L'H': VirtualKey = VK_HOME; break;
	default: break;
	}

	if (VirtualKey != 0) {
		VtEmitNavigationKey(VirtualKey, ControlKeyState);
		return;
	}

	//
	// Tilde-encoded keys.
	//

	switch (FinalCharacter) {
	case L'~':
		switch (KeyParameter) {
		case 1: case 7: VtEmitNavigationKey(VK_HOME, ControlKeyState); break;
		case 2: VtEmitNavigationKey(VK_INSERT, ControlKeyState); break;
		case 3: VtEmitNavigationKey(VK_DELETE, ControlKeyState); break;
		case 4: case 8: VtEmitNavigationKey(VK_END, ControlKeyState); break;
		case 5: VtEmitNavigationKey(VK_PRIOR, ControlKeyState); break;
		case 6: VtEmitNavigationKey(VK_NEXT, ControlKeyState); break;
		case 11: VtEmitNavigationKey(VK_F1, ControlKeyState); break;
		case 12: VtEmitNavigationKey(VK_F2, ControlKeyState); break;
		case 13: VtEmitNavigationKey(VK_F3, ControlKeyState); break;
		case 14: VtEmitNavigationKey(VK_F4, ControlKeyState); break;
		case 15: VtEmitNavigationKey(VK_F5, ControlKeyState); break;
		case 17: VtEmitNavigationKey(VK_F6, ControlKeyState); break;
		case 18: VtEmitNavigationKey(VK_F7, ControlKeyState); break;
		case 19: VtEmitNavigationKey(VK_F8, ControlKeyState); break;
		case 20: VtEmitNavigationKey(VK_F9, ControlKeyState); break;
		case 21: VtEmitNavigationKey(VK_F10, ControlKeyState); break;
		case 23: VtEmitNavigationKey(VK_F11, ControlKeyState); break;
		case 24: VtEmitNavigationKey(VK_F12, ControlKeyState); break;
		default: break; // includes 200~/201~ bracketed paste markers
		}

		break;

	case L'Z':
		// Shift-Tab.
		VtEmitKey(VK_TAB, 0, SHIFT_PRESSED, 0);
		break;

	default:
		break;
	}
}

//
// Handle a CPR (cursor position report) reply, "ESC [ row ; col R". The
// reply is expected when the agent sent "ESC [ 6 n" as part of the
// PSEUDOCONSOLE_INHERIT_CURSOR handshake.
//

STATIC VOID VtDispatchCursorPositionReport(
	IN	ULONG	Row,
	IN	ULONG	Column)
{
	COORD Position;

	if (Row == 0 || Column == 0) {
		return;
	}

	//
	// 0028: the renderer's cursor-position self-check (see vtoutput.c)
	// sends its own "ESC[6n" after every scroll it emits, and the reply
	// used to fall through to the INHERIT_CURSOR branch below, moving
	// the console cursor to a stale position. Serve the self-check
	// first: when a check is pending, the reply either confirms the
	// expected position (the terminal's scrollback is in sync) or
	// flags a resync (the terminal scrolled a different number of rows
	// than the renderer emitted - every row below the disagreement is
	// misaligned, which is exactly the "text eaten / wrong text under
	// the cursor" state). The INHERIT_CURSOR handshake runs at session
	// start, before any self-check is pending, so ordering alone
	// separates the two.
	//

	if (ConPtyAgentState.DsrExpectedRow != 0) {
		if ((ULONG) (USHORT) ConPtyAgentState.DsrExpectedRow == Row &&
			(ULONG) (USHORT) ConPtyAgentState.DsrExpectedCol == Column) {

			ConPtyAgentState.DsrExpectedRow = 0;
		} else {
			ConPtyAgentState.DsrExpectedRow = 0;
			ConPtyAgentState.ResyncNeeded = TRUE;
		}

		return;
	}

	Position.X = (SHORT) (Column - 1);
	Position.Y = (SHORT) (Row - 1);

	SetConsoleCursorPosition(ConPtyAgentState.ConOut, Position);

	ConPtyAgentState.InheritCursorPending = FALSE;
}

//
// Handle an SGR mouse report, "ESC [ < b ; x ; y M/m", where b has the
// button number in bits 0-1 and flags in bits 2-6, and the final character
// is M for press/motion and m for release.
//

STATIC VOID VtDispatchSgrMouse(
	IN	ULONG	ButtonParameter,
	IN	ULONG	X,
	IN	ULONG	Y,
	IN	WCHAR	FinalCharacter)
{
	ULONG ButtonNumber;
	ULONG ControlKeyState;
	ULONG ButtonState;
	ULONG EventFlags;
	BOOLEAN Press;

	ButtonNumber = ButtonParameter & 0x3;
	ControlKeyState = 0;

	if (ButtonParameter & 0x4) {
		ControlKeyState |= SHIFT_PRESSED;
	}

	if (ButtonParameter & 0x8) {
		ControlKeyState |= LEFT_ALT_PRESSED;
	}

	if (ButtonParameter & 0x10) {
		ControlKeyState |= LEFT_CTRL_PRESSED;
	}

	Press = (FinalCharacter == L'M');
	ButtonState = 0;
	EventFlags = 0;

	if (ButtonParameter & 0x40) {
		//
		// Wheel: 0x41 = up, 0x42 = down... but b=64/65 (0x40/0x41) arrive
		// here as 64+1/64+2 depending on the terminal. The common encoding
		// is b=64 for wheel-up and b=65 for wheel-down (i.e. 0x40/0x41 with
		// the 0x40 wheel flag and button bits 0/1).
		//

		EventFlags = MOUSE_WHEELED;
		ButtonState = (ButtonParameter & 0x1) ? (ULONG) (DWORD) -120 : 120;

		VtEmitMouse(
			ButtonState,
			ControlKeyState,
			EventFlags,
			(SHORT) X,
			(SHORT) Y);

		return;
	}

	if (ButtonParameter & 0x20) {
		//
		// Motion. If no button is held this is a plain move.
		//

		EventFlags = MOUSE_MOVED;
	}

	if (Press) {
		switch (ButtonNumber) {
		case 0: ButtonState = FROM_LEFT_1ST_BUTTON_PRESSED; break;
		case 1: ButtonState = RIGHTMOST_BUTTON_PRESSED; break;
		case 2: ButtonState = FROM_LEFT_2ND_BUTTON_PRESSED; break;
		case 3: ButtonState = 0; break; // no button (release of scroll wheel)
		}
	}

	VtEmitMouse(
		ButtonState,
		ControlKeyState,
		EventFlags,
		(SHORT) X,
		(SHORT) Y);
}

//
// Complete a CSI sequence.
//

STATIC VOID VtDispatchCsi(
	IN	WCHAR	FinalCharacter)
{
	ULONG PrimaryParameter;

	PrimaryParameter = VtParser.ParameterCount > 0 ?
		VtParser.Parameters[0] : 0;

	switch (VtParser.PrivateMarker) {
	case L'<':
		//
		// SGR mouse report.
		//

		VtDispatchSgrMouse(
			PrimaryParameter,
			VtParser.ParameterCount > 1 ? VtParser.Parameters[1] : 1,
			VtParser.ParameterCount > 2 ? VtParser.Parameters[2] : 1,
			FinalCharacter);

		break;

	case L'?':
	case L'>':
	case L'=':
		//
		// Private modes reported by the terminal; ignore.
		//

		break;

	default:
		switch (FinalCharacter) {
		case L'R':
			//
			// CPR.
			//

			VtDispatchCursorPositionReport(
				PrimaryParameter,
				VtParser.ParameterCount > 1 ? VtParser.Parameters[1] : 1);

			break;

		case L'M':
			//
			// X10 mouse encoding: three raw bytes follow. This is
			// unsupported by most modern terminals, but harmless to handle.
			//

			if (VtParser.ParameterCount == 0 &&
				VtParser.PrivateMarker == 0) {

				VtParser.State = VT_STATE_X10MOUSE;
				VtParser.X10MouseBytesRemaining = 3;
				return;
			}

			break;

		case L'u':
			//
			// CSI u ("kitty" / Win32-adjacent encoding): the character code
			// is the first parameter. Emit it as text with modifiers.
			//

			if (PrimaryParameter >= 32) {
				ULONG ControlKeyState;

				ControlKeyState = 0;

				if (VtParser.ParameterCount >= 2) {
					ControlKeyState = VtModifiersToControlKeyState(
						VtParser.Parameters[1]);
				}

				VtEmitChar((WCHAR) PrimaryParameter, ControlKeyState);
			}

			break;

		default:
			VtDispatchCsiKey(FinalCharacter, PrimaryParameter);
			break;
		}

		break;
	}

	VtParser.State = VT_STATE_GROUND;
}

//
// Complete an SS3 sequence (ESC O x).
//

STATIC VOID VtDispatchSs3(
	IN	WCHAR	FinalCharacter)
{
	WORD VirtualKey;

	VirtualKey = 0;

	switch (FinalCharacter) {
	case L'A': VirtualKey = VK_UP; break;
	case L'B': VirtualKey = VK_DOWN; break;
	case L'C': VirtualKey = VK_RIGHT; break;
	case L'D': VirtualKey = VK_LEFT; break;
	case L'F': VirtualKey = VK_END; break;
	case L'H': VirtualKey = VK_HOME; break;
	case L'P': VirtualKey = VK_F1; break;
	case L'Q': VirtualKey = VK_F2; break;
	case L'R': VirtualKey = VK_F3; break;
	case L'S': VirtualKey = VK_F4; break;
	default: break;
	}

	if (VirtualKey != 0) {
		VtEmitNavigationKey(VirtualKey, 0);
	}

	VtParser.State = VT_STATE_GROUND;
}

//
// Feed one byte to the parser.
//

STATIC VOID VtProcessByte(
	IN	BYTE	Character)
{
	WCHAR WideCharacter;

	switch (VtParser.State) {
	case VT_STATE_GROUND:
		//
		// UTF-8 decoding.
		//

		if (VtParser.Utf8Pending) {
			if ((Character & 0xC0) == 0x80) {
				VtParser.Utf8Accumulator =
					(VtParser.Utf8Accumulator << 6) | (Character & 0x3F);

				--VtParser.Utf8BytesRemaining;

				if (VtParser.Utf8BytesRemaining == 0) {
					VtParser.Utf8Pending = FALSE;

					if (VtParser.Utf8Accumulator <= 0xFFFF) {
						VtEmitChar((WCHAR) VtParser.Utf8Accumulator, 0);
					} else {
						//
						// Emit a surrogate pair as two events, like a
						// real console does for supplementary characters.
						//

						ULONG CodePoint;
						ULONG HighSurrogate;
						ULONG LowSurrogate;

						CodePoint = VtParser.Utf8Accumulator - 0x10000;

						HighSurrogate = 0xD800 | (CodePoint >> 10);
						LowSurrogate = 0xDC00 | (CodePoint & 0x3FF);

						VtEmitChar((WCHAR) HighSurrogate, 0);
						VtEmitChar((WCHAR) LowSurrogate, 0);
					}
				}

				return;
			} else {
				//
				// Invalid continuation byte: drop the sequence.
				//

				VtParser.Utf8Pending = FALSE;
				return;
			}
		}

		if (Character == 0x1B) {
			VtParser.State = VT_STATE_ESC;
			return;
		}

		if (Character < 0x80) {
			if (Character >= 0x20) {
				VtEmitChar((WCHAR) Character, 0);
			} else if (Character != 0x1B) {
				VtEmitControlChar(Character);
			}

			return;
		}

		if ((Character & 0xE0) == 0xC0) {
			VtParser.Utf8Pending = TRUE;
			VtParser.Utf8BytesRemaining = 1;
			VtParser.Utf8Accumulator = Character & 0x1F;
		} else if ((Character & 0xF0) == 0xE0) {
			VtParser.Utf8Pending = TRUE;
			VtParser.Utf8BytesRemaining = 2;
			VtParser.Utf8Accumulator = Character & 0x0F;
		} else if ((Character & 0xF8) == 0xF0) {
			VtParser.Utf8Pending = TRUE;
			VtParser.Utf8BytesRemaining = 3;
			VtParser.Utf8Accumulator = Character & 0x07;
		} else {
			// Invalid UTF-8; drop.
		}

		return;

	case VT_STATE_ESC:
		switch (Character) {
		case L'[':
			VtParser.State = VT_STATE_CSI;
			VtParser.ParameterCount = 0;
			VtParser.CurrentParameter = 0;
			VtParser.HaveCurrentParameter = FALSE;
			VtParser.PrivateMarker = 0;
			return;

		case L'O':
		case L'o':
			VtParser.State = VT_STATE_SS3;
			return;

		case L']':
			VtParser.State = VT_STATE_OSC;
			VtParser.OscBytesSeen = 0;
			return;

		case 0x1B:
			//
			// ESC ESC - treat as the Esc key.
			//

			VtEmitKey(VK_ESCAPE, 0, 0, 0);
			VtParser.State = VT_STATE_GROUND;
			return;

		default:
			//
			// ESC x - Alt+x.
			//

			WideCharacter = (WCHAR) Character;

			if (WideCharacter >= 0x20 && WideCharacter < 0x80) {
				VtEmitChar(WideCharacter, LEFT_ALT_PRESSED);
			}

			VtParser.State = VT_STATE_GROUND;
			return;
		}

	case VT_STATE_CSI:
		if (Character >= L'0' && Character <= L'9') {
			VtParser.CurrentParameter =
				VtParser.CurrentParameter * 10 + (Character - L'0');
			VtParser.HaveCurrentParameter = TRUE;
			return;
		}

		if (Character == L';' || Character == L':') {
			if (VtParser.ParameterCount < VT_MAX_PARAMETERS) {
				VtParser.Parameters[VtParser.ParameterCount++] =
					VtParser.CurrentParameter;
			}

			VtParser.CurrentParameter = 0;
			VtParser.HaveCurrentParameter = FALSE;
			return;
		}

		if (VtParser.ParameterCount == 0 && !VtParser.HaveCurrentParameter &&
			(Character == L'<' || Character == L'?' || Character == L'>' ||
			Character == L'=')) {

			VtParser.PrivateMarker = Character;
			return;
		}

		if (Character >= 0x20 && Character <= 0x2F) {
			//
			// Intermediate bytes; ignore.
			//

			return;
		}

		if (Character >= 0x40 && Character <= 0x7E) {
			//
			// Final byte.
			//

			if (VtParser.HaveCurrentParameter ||
				VtParser.ParameterCount != 0) {

				if (VtParser.ParameterCount < VT_MAX_PARAMETERS) {
					VtParser.Parameters[VtParser.ParameterCount++] =
						VtParser.CurrentParameter;
				}
			}

			VtDispatchCsi((WCHAR) Character);
			return;
		}

		VtParser.State = VT_STATE_GROUND;
		return;

	case VT_STATE_SS3:
		if (Character >= 0x40 && Character <= 0x7E) {
			VtDispatchSs3((WCHAR) Character);
		} else {
			VtParser.State = VT_STATE_GROUND;
		}

		return;

	case VT_STATE_OSC:
                //
                // An OSC string ends at BEL or ESC \. A malformed or hostile
                // string which never terminates would otherwise wedge the
                // parser in this state forever and silently swallow every
                // input byte which follows (0026), so the state is reset after
                // a generous maximum length.
                //

		if (++VtParser.OscBytesSeen > 4096) {
			VtParser.State = VT_STATE_GROUND;
			VtParser.OscBytesSeen = 0;
			return;
		}

		if (Character == 0x07) {
			VtParser.State = VT_STATE_GROUND;
		} else if (Character == 0x1B) {
			//
			// ST (ESC \) terminates the OSC. The byte which follows the
			// ESC is the terminator's own '\' (0x5C), not a new character:
			// consume it (0027). The 0026 code jumped straight to ground,
			// so the '\' fell through to the GROUND state and was injected
			// into the console as a typed backslash - every OSC the
			// terminal sent which ended with the ESC \ form (focus events,
			// title reports) leaked a stray '\' character into the shell
			// input line.
			//

			VtParser.State = VT_STATE_OSC_ST;
		}

		return;

	case VT_STATE_OSC_ST:
		//
		// The byte after the ESC which terminated an OSC. '\' completes
		// the ST; anything else means the ESC was a new escape sequence
		// the OSC ended before - reprocess it from the ESC state so
		// nothing is lost.
		//

		VtParser.State = VT_STATE_GROUND;

		if (Character == L'\\') {
			return;
		}

		VtProcessByte(0x1B);
		VtProcessByte(Character);
		return;

	case VT_STATE_X10MOUSE:
		VtParser.X10MouseData[3 - VtParser.X10MouseBytesRemaining] = Character;
		--VtParser.X10MouseBytesRemaining;

		if (VtParser.X10MouseBytesRemaining == 0) {
			ULONG Button;
			ULONG X;
			ULONG Y;

			Button = VtParser.X10MouseData[0] - 32;
			X = VtParser.X10MouseData[1] - 32;
			Y = VtParser.X10MouseData[2] - 32;

			VtDispatchSgrMouse(
				Button & 0x3,
				X,
				Y,
				(Button & 0x20) ? L'M' : L'M');

			VtParser.State = VT_STATE_GROUND;
		}

		return;

	default:
		VtParser.State = VT_STATE_GROUND;
		return;
	}
}

VOID ConPtyInputResetCursorPending(
	VOID)
{
	ConPtyAgentState.InheritCursorPending = FALSE;
}

DWORD WINAPI ConPtyInputThread(
	IN	PVOID	Parameter)
{
	BYTE Buffer[512];
	ULONG BytesRead;

	UNREFERENCED_PARAMETER(Parameter);

	while (ReadFile(
		ConPtyAgentState.InputPipe,
		Buffer,
		sizeof(Buffer),
		&BytesRead,
		NULL)) {

		ULONG Index;

		ConPtyDiagInputBytes += BytesRead;

		for (Index = 0; Index < BytesRead; ++Index) {
			if (Buffer[Index] == 0x03) {
				++ConPtyDiagCtrlCCount;
			}

			VtProcessByte(Buffer[Index]);
		}

                //
                // A lone ESC byte at the very end of this batch is either the
                // Esc key, or the first byte of a sequence which the pipe split
                // across two reads. Give the pipe a short grace period: if more
                // input has arrived by then, the sequence continues in the next
                // read; if not, this was the Esc key on its own (0026 - it used
                // to sit in the parser until the next keystroke arrived and was
                // then misparsed as Alt+key).
                //

		if (VtParser.State == VT_STATE_ESC) {
			ULONG Available;

			Sleep(30);

			Available = 0;

			if (!PeekNamedPipe(
				ConPtyAgentState.InputPipe,
				NULL,
				0,
				NULL,
				&Available,
				NULL) || Available == 0) {

				VtEmitKey(VK_ESCAPE, 0, 0, 0);
				VtParser.State = VT_STATE_GROUND;
			}
		}

		VtFlushEvents();
	}

	//
	// The input pipe is gone: the terminal closed the pseudo console (or
	// the terminal process itself is gone). Terminate the client
	// processes attached to this console before exiting, like the real
	// ConPTY's conhost does when the terminal end of the pipes breaks.
	//

	ConPtyTerminateClients();
	ExitProcess(0);
	return 0;
}
