///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     vtoutput.c
//
// Abstract:
//
//     VT output renderer for the ConPTY agent.
//
//     Polls the console screen buffer (the visible window), computes a
//     minimal VT update, and writes it to the terminal (the hOutput pipe
//     passed to CreatePseudoConsole).
//
//     The renderer:
//       - detects whole-screen scroll and parks the terminal cursor
//         on the bottom row, emitting one linefeed per scrolled row, so
//         that the terminal's scrollback grows exactly like a real
//         console's (0024);
//       - repaints only the rows which actually changed;
//       - emits SGR color runs from the console attributes;
//       - keeps the terminal's cursor position, visibility, and window
//         title in sync;
//       - reports console size changes as CSI 8 ; rows ; cols t.
//
//     This is the same "screen scraper" model used by winpty (and ConEmu),
//     which is the standard way to bridge the classic Win32 console to a
//     terminal emulator. The client program never knows the difference: it
//     sees an ordinary Windows console, while the terminal application sees
//     a stream of ordinary VT output.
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
//     badrelmers              24-Dec-2026  0024: the shift comparison
//                                       ran past the end of the grid for
//                                       every shift above one row, so
//                                       output bursts never scrolled the
//                                       terminal; scrolls are now emitted
//                                       as linefeeds on the bottom row,
//                                       which every terminal emulator
//                                       turns into scrollback.
//     badrelmers              25-Dec-2026  0025: the row pairs were
//                                       compared in the wrong direction
//                                       (the new row Row+Shift against
//                                       the old row Row, instead of the
//                                       new row Row against the old row
//                                       Row+Shift), so real scrolls were
//                                       detected only on screens whose
//                                       old content repeated with period
//                                       2*Shift: text screens never
//                                       matched (the terminal got full
//                                       repaints and the scrollback never
//                                       grew), while blank screens
//                                       matched every shift and pushed
//                                       one blank scroll line into the
//                                       terminal's scrollback on every
//                                       10 ms poll. The detection now
//                                       compares the exact rows a scroll
//                                       makes equal, and only runs when
//                                       the grid actually changed.
//     badrelmers              26-Dec-2026  0026: the row under the console
//                                       cursor is now repainted on every
//                                       cycle in which anything changed,
//                                       unconditionally of what the row
//                                       comparison says. The active row
//                                       (the one the shell is echoing the
//                                       current input line into) is the
//                                       one row whose timely display is
//                                       user-visible, so it is never
//                                       left to the diff. Plus the
//                                       KEXCONPTY_DIAG per-cycle
//                                       diagnostic log.
//     badrelmers              27-Dec-2026  0027: three regression fixes
//                                       for the "terminal starts small
//                                       and everything typed is
//                                       invisible" report: the renderer
//                                       tolerates a transient
//                                       ReadConsoleOutputW failure
//                                       instead of killing the agent (a
//                                       resize racing the 10 ms poll used
//                                       to ExitProcess, which killed the
//                                       whole session); the output
//                                       thread skips its poll while a
//                                       resize dance is in flight so it
//                                       never reads a half-resized
//                                       console; and the cursor row is
//                                       force-repainted when the console
//                                       cursor moves, covering every
//                                       echo path including a fresh
//                                       session's first keystrokes.
//     badrelmers              25-Dec-2026  0029: the 0028 cursor-CUP block
//                                       used '.' on a pointer parameter
//                                       (Info, a PCONSOLE_SCREEN_BUFFER_INFO)
//                                       - MSVC error C2231, the whole
//                                       KexConPTY failed to build.
//                                       Fixed to '->'. Same fix in the
//                                       0028 comment claiming winpty
//                                       DSR-syncs output: winpty's DSR
//                                       is INPUT framing (Agent.cc),
//                                       this self-check is our own
//                                       technique, stated as such now.
//     badrelmers              25-Dec-2026  0031: the poll interval is 25 ms
//                                       (winpty's value, Agent.cc
//                                       setPollInterval(25)) and the grid
//                                       read and diff are skipped when
//                                       the console's cursor, window and
//                                       buffer geometry are unchanged
//                                       since the previous poll (a full
//                                       scrape still runs every 200 ms
//                                       at worst); and the end-of-cycle
//                                       CUP is now emitted whenever the
//                                       cycle produced any output at
//                                       all, not only when the console
//                                       cursor moved - row repaints
//                                       park the terminal cursor on the
//                                       last repainted row (usually the
//                                       bottom row), and an output cycle
//                                       which does not re-send the CUP
//                                       leaves it parked there, which
//                                       was the "terminal cursor always
//                                       on the last line" report.
//     badrelmers              25-Dec-2026  0032: the window-origin guard
//                                       from the first 0031 round is
//                                       kept on top of the cheap poll:
//                                       a console whose window origin
//                                       moved without a size change gets
//                                       its diff base invalidated and a
//                                       full repaint this cycle (the
//                                       grids and every CUP are
//                                       window-relative), otherwise
//                                       rows which read the same at both
//                                       origins are skipped as
//                                       "unchanged" while the terminal
//                                       scrollback disagrees with the
//                                       console - Zed's selection could
//                                       not reach past the first 6-8
//                                       lines, one window-origin's worth.
//     badrelmers              26-Dec-2026  0033: the dirty flags are now
//                                       cleared when the row they cover
//                                       is emitted (they were never
//                                       cleared before - a console which
//                                       had been resized, resynced or
//                                       scrolled retransmitted every
//                                       dirty row on EVERY render cycle,
//                                       which kept the terminal's
//                                       selection permanently canceled
//                                       and burned CPU; the 0032 cheap
//                                       poll could not help because the
//                                       periodic full scrape re-ran the
//                                       emit loop).
//
///////////////////////////////////////////////////////////////////////////////

#include "conptyag.h"

#ifndef COMMON_LVB_LEADING_BYTE
#define COMMON_LVB_LEADING_BYTE 0x0400
#define COMMON_LVB_TRAILING_BYTE 0x0200
#endif

#ifndef COMMON_LVB_REVERSE_VIDEO
#define COMMON_LVB_REVERSE_VIDEO 0x4000
#endif

#ifndef COMMON_LVB_UNDERSCORE
#define COMMON_LVB_UNDERSCORE 0x8000
#endif

#define VT_OUTPUT_INITIAL_CB (64 * 1024)

//
// 0031: 25 ms, the interval winpty has polled at since its first
// release (Agent.cc: setPollInterval(25)). The old 10 ms woke the
// agent 100 times per second and read and compared the entire
// visible grid on every wakeup, which measured as a constant few
// percent of CPU on an otherwise idle machine (rscode's terminal,
// reported as "4% CPU while nothing is happening"). 25 ms still
// updates the screen 40 times per second, which is faster than any
// interactive console produces user-visible output; the worst a user
// can notice is that a single keystroke's echo lands within 25 ms
// instead of within 10 ms - both are under a frame.
//

#define VT_OUTPUT_POLL_MS 25

//
// 0031: the cheap poll. Every cycle first compares the console
// cursor position, the window rectangle and the buffer geometry
// against the previous poll; if nothing moved, the
// ReadConsoleOutputW grid read and the row diff are skipped for
// this cycle. Console output which reaches the user moves the
// cursor (cooked and raw writes advance it; scroll moves the
// window), so the fast path misses nothing interactive; output
// which only rewrites cells in place without moving the cursor
// (progress spinners, WriteConsoleOutput* animation) is picked up
// by the periodic full scrape, which runs at least every
// VT_FULL_SCRAPE_MAX_CYCLES.
//

#define VT_FULL_SCRAPE_MAX_CYCLES 8

#define VT_TITLE_POLL_CYCLES 12
#define VT_CURSORINFO_POLL_CYCLES 5
#define VT_CLIENTCOUNT_POLL_CYCLES 50

#define VT_MAX_TITLE_CCH 256

//
// Diagnostics (0026): with KEXCONPTY_DIAG set in the environment, one line
// per interesting cycle is written to %TEMP%\KexConPTY-diag-<pid>.log.
//

#define VT_DIAG_LINE_CCH 256
#define VT_DIAG_CYCLE_MOD 50

//
// Output byte buffer (grown on demand).
//

STATIC PBYTE VtOut;
STATIC ULONG VtOutCb;
STATIC ULONG VtOutUsed;

//
// Current and previous cell grids, plus the per-row dirty flags used to
// force a repaint (e.g. after a scroll).
//

STATIC PCHAR_INFO VtCur;
STATIC PCHAR_INFO VtPrev;
STATIC PBOOLEAN VtRowDirty;
STATIC SHORT VtWidth;
STATIC SHORT VtHeight;

//
// Cached terminal state.
//

STATIC BOOLEAN VtHaveCursorVisible;
STATIC BOOLEAN VtLastCursorVisible;
STATIC BOOLEAN VtHaveTitle;
STATIC WCHAR VtLastTitle[VT_MAX_TITLE_CCH];

//
// 0028: whether this cycle emitted a scroll (linefeeds on the bottom
// row), and hence whether a cursor-position self-check should be sent
// after the flush. See VtDetectAndEmitScroll and ConPtyOutputThread.
//

STATIC BOOLEAN VtScrolledThisCycle;

//
// 0027: previous console cursor position, tracked cycle to cycle so the
// cursor row can be force-repainted on a cursor move alone (see
// VtRenderCycle).
//

STATIC SHORT VtLastCursorX;
STATIC SHORT VtLastCursorY;

//
// 0028: the terminal cursor position last REPORTED to the terminal
// (the CUP only re-occupies the position when it moved).
//

STATIC SHORT VtLastSentCursorRow;
STATIC SHORT VtLastSentCursorCol;

//
// 0031: the state of the previous cheap poll (cursor, window
// rectangle, buffer geometry) and the cycle of the last full grid
// read. See ConPtyOutputThread for the fast path which uses them.
//

STATIC SHORT VtLastPollCursorX;
STATIC SHORT VtLastPollCursorY;
STATIC SHORT VtLastPollWindowLeft;
STATIC SHORT VtLastPollWindowTop;
STATIC SHORT VtLastPollWindowRight;
STATIC SHORT VtLastPollWindowBottom;
STATIC SHORT VtLastPollBufferWidth;
STATIC SHORT VtLastPollBufferHeight;
STATIC ULONG VtLastFullScrapeCycle;
STATIC BOOLEAN VtPollStateValid;

//
// 0032: the window origin last rendered against (see the origin-guard
// in ConPtyOutputThread). The grids and every emitted CUP are
// window-relative, so an origin move without a size change means the
// diff base is stale.
//

STATIC SHORT VtLastWindowTop;
STATIC SHORT VtLastWindowLeft;

//
// Session lifetime tracking: once a client process has been seen attached
// to the console, the agent exits when the last client process leaves the
// console. This makes the VT streams break (EOF) the way the real ConPTY's
// do when the hosted program exits.
//

STATIC BOOLEAN VtSeenClient;

//
// Diagnostics state (0026). The file is opened lazily on the first write,
// and a failure to open it simply turns the diagnostics off.
//

STATIC BOOLEAN VtDiagEnabled;
STATIC HANDLE VtDiagFile;
STATIC SHORT VtDiagLastWindowLeft;
STATIC SHORT VtDiagLastWindowTop;
STATIC SHORT VtDiagLastWindowRight;
STATIC SHORT VtDiagLastWindowBottom;
STATIC SHORT VtDiagLastBufferWidth;
STATIC SHORT VtDiagLastBufferHeight;

//
// Append helpers for the diagnostic line. The agent is built without the
// CRT, so the line is assembled by hand into a fixed stack buffer.
//

STATIC PWSTR VtDiAppendString(
	IN OUT	PWSTR	Position,
	IN	PCWSTR	End,
	IN	PCWSTR	Text)
{
	while (Position < End && *Text != L'\0') {
                *Position++ = *Text++;
	}

	return Position;
}

STATIC PWSTR VtDiAppendDecimal(
	IN OUT	PWSTR	Position,
	IN	PCWSTR	End,
	IN	ULONG	Value)
{
	WCHAR Digits[12];
	ULONG DigitCount;
	ULONG Index;

	DigitCount = 0;

	if (Value == 0) {
		Digits[DigitCount++] = L'0';
	} else {
		while (Value != 0 && DigitCount < ARRAYSIZE(Digits)) {
			Digits[DigitCount++] = (WCHAR) (L'0' + Value % 10);
			Value /= 10;
		}
	}

	for (Index = 0; Index < DigitCount && Position < End; ++Index) {
                *Position++ = Digits[DigitCount - Index - 1];
	}

	return Position;
}

STATIC PWSTR VtDiAppendSignedDecimal(
	IN OUT	PWSTR	Position,
	IN	PCWSTR	End,
	IN	LONG	Value)
{
	if (Position < End && Value < 0) {
                *Position++ = L'-';
		Value = -Value;
	}

	return VtDiAppendDecimal(Position, End, (ULONG) Value);
}

STATIC BOOLEAN VtDiagOpen(
	VOID)
{
	WCHAR TempDirectory[MAX_PATH];
	WCHAR Path[MAX_PATH + 64];
	PWSTR Position;
	PCWSTR End;
	DWORD TempDirectoryCch;
	DWORD BytesWritten;
	CONST USHORT ByteOrderMark = 0xFEFF;

	TempDirectoryCch = GetTempPathW(ARRAYSIZE(TempDirectory), TempDirectory);

	if (TempDirectoryCch == 0 || TempDirectoryCch >= ARRAYSIZE(TempDirectory)) {
		return FALSE;
	}

	Position = Path;
	End = Path + ARRAYSIZE(Path) - 1;

	Position = VtDiAppendString(Position, End, TempDirectory);
	Position = VtDiAppendString(Position, End, L"KexConPTY-diag-");
	Position = VtDiAppendDecimal(Position, End, GetCurrentProcessId());
	Position = VtDiAppendString(Position, End, L".log");
        *Position = L'\0';

	VtDiagFile = CreateFileW(
		Path,
		GENERIC_WRITE,
		FILE_SHARE_READ,
		NULL,
		CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL,
		NULL);

	if (VtDiagFile == INVALID_HANDLE_VALUE) {
		VtDiagFile = NULL;
		return FALSE;
	}

	WriteFile(VtDiagFile, &ByteOrderMark, sizeof(ByteOrderMark), &BytesWritten, NULL);
	return TRUE;
}

//
// Write one diagnostic line. The console geometry, the grid the renderer is
// using, the VT bytes emitted this cycle, and the input counters make it
// possible to see, after the fact, exactly what the agent saw and what it
// sent while a glitch was happening.
//

STATIC VOID VtDiagWriteLine(
	IN	PCONSOLE_SCREEN_BUFFER_INFO	Info,
	IN	ULONG	Cycle,
	IN	ULONG	OutputBytes)
{
	WCHAR Line[VT_DIAG_LINE_CCH];
	PWSTR Position;
	PCWSTR End;
	DWORD BytesWritten;

	if (!VtDiagEnabled) {
		return;
	}

	if (VtDiagFile == NULL && !VtDiagOpen()) {
		VtDiagEnabled = FALSE;
		return;
	}

	Position = Line;
	End = Line + ARRAYSIZE(Line) - 3;	// reserve room for \r\n and the terminator

	Position = VtDiAppendString(Position, End, L"cycle=");
	Position = VtDiAppendDecimal(Position, End, Cycle);
	Position = VtDiAppendString(Position, End, L" buffer=");
	Position = VtDiAppendDecimal(Position, End, (ULONG) (USHORT) Info->dwSize.X);
        *Position++ = L'x';
	Position = VtDiAppendDecimal(Position, End, (ULONG) (USHORT) Info->dwSize.Y);
	Position = VtDiAppendString(Position, End, L" window=(");
	Position = VtDiAppendSignedDecimal(Position, End, Info->srWindow.Left);
        *Position++ = L',';
	Position = VtDiAppendSignedDecimal(Position, End, Info->srWindow.Top);
        *Position++ = L',';
	Position = VtDiAppendSignedDecimal(Position, End, Info->srWindow.Right);
        *Position++ = L',';
	Position = VtDiAppendSignedDecimal(Position, End, Info->srWindow.Bottom);
	Position = VtDiAppendString(Position, End, L") cursor=(");
	Position = VtDiAppendSignedDecimal(Position, End, Info->dwCursorPosition.X);
        *Position++ = L',';
	Position = VtDiAppendSignedDecimal(Position, End, Info->dwCursorPosition.Y);
	Position = VtDiAppendString(Position, End, L") grid=");
	Position = VtDiAppendDecimal(Position, End, (ULONG) (USHORT) VtWidth);
        *Position++ = L'x';
	Position = VtDiAppendDecimal(Position, End, (ULONG) (USHORT) VtHeight);
	Position = VtDiAppendString(Position, End, L" out=");
	Position = VtDiAppendDecimal(Position, End, OutputBytes);
	Position = VtDiAppendString(Position, End, L" in=");
	Position = VtDiAppendDecimal(Position, End, ConPtyDiagInputBytes);
	Position = VtDiAppendString(Position, End, L" ctrc=");
	Position = VtDiAppendDecimal(Position, End, ConPtyDiagCtrlCCount);
	Position = VtDiAppendString(Position, End, L" events=");
	Position = VtDiAppendDecimal(Position, End, ConPtyDiagEventsInjected);
        *Position++ = L'\r';
        *Position++ = L'\n';
        *Position = L'\0';

	WriteFile(
		VtDiagFile,
		Line,
		(DWORD) ((Position - Line) * sizeof(WCHAR)),
		&BytesWritten,
		NULL);
}

#define VT_OUT_ENSURE(BytesNeeded) \
        if (VtOutEnsure((BytesNeeded)) == FALSE) { return; }

STATIC BOOLEAN VtOutEnsure(
        IN      ULONG   BytesNeeded)
{
        ULONG NewCb;
        PBYTE NewBuffer;

        if (VtOutUsed + BytesNeeded <= VtOutCb) {
                return TRUE;
        }

        NewCb = VtOutCb ? VtOutCb : VT_OUTPUT_INITIAL_CB;

        while (NewCb < VtOutUsed + BytesNeeded) {
                NewCb *= 2;
        }

        NewBuffer = (PBYTE) HeapAlloc(
                GetProcessHeap(),
                HEAP_ZERO_MEMORY,
                NewCb);

        if (NewBuffer == NULL) {
                return FALSE;
        }

        if (VtOut != NULL) {
                CopyMemory(NewBuffer, VtOut, VtOutUsed);
                HeapFree(GetProcessHeap(), 0, VtOut);
        }

        VtOut = NewBuffer;
        VtOutCb = NewCb;
        return TRUE;
}

STATIC VOID VtOutByte(
        IN      BYTE    Value)
{
        if (!VtOutEnsure(1)) {
                return;
        }

        VtOut[VtOutUsed++] = Value;
}

STATIC VOID VtOutRaw(
        IN      CONST BYTE *    Text,
        IN      ULONG           TextCb)
{
        if (!VtOutEnsure(TextCb)) {
                return;
        }

        CopyMemory(VtOut + VtOutUsed, Text, TextCb);
        VtOutUsed += TextCb;
}

//
// Emit a decimal number (used inside CSI sequences and CSI 8 t reports).
//

STATIC VOID VtOutDecimal(
        IN      ULONG   Value)
{
        WCHAR Digits[12];
        ULONG DigitCount;
        ULONG Index;

        if (!VtOutEnsure(12)) {
                return;
        }

        DigitCount = 0;

        if (Value == 0) {
                Digits[DigitCount++] = L'0';
        } else {
                while (Value != 0 && DigitCount < ARRAYSIZE(Digits)) {
                        Digits[DigitCount++] = (WCHAR) (L'0' + (Value % 10));
                        Value /= 10;
                }
        }

        for (Index = 0; Index < DigitCount; ++Index) {
                VtOutByte((BYTE) Digits[DigitCount - Index - 1]);
        }
}

//
// Emit the SGR sequence for a console attribute. Reverse video is
// implemented by swapping the foreground and background colors (more
// reliable across terminals than SGR 7).
//

STATIC VOID VtOutSgr(
        IN      WORD    Attributes)
{
        ULONG Foreground;
        ULONG Background;
        ULONG BrightForeground;
        ULONG BrightBackground;

        if (!VtOutEnsure(16)) {
                return;
        }

        Foreground = 0;
        Background = 0;

        if (Attributes & FOREGROUND_BLUE) {
                Foreground |= 1;
        }

        if (Attributes & FOREGROUND_GREEN) {
                Foreground |= 2;
        }

        if (Attributes & FOREGROUND_RED) {
                Foreground |= 4;
        }

        if (Attributes & BACKGROUND_BLUE) {
                Background |= 1;
        }

        if (Attributes & BACKGROUND_GREEN) {
                Background |= 2;
        }

        if (Attributes & BACKGROUND_RED) {
                Background |= 4;
        }

        BrightForeground = (Attributes & FOREGROUND_INTENSITY) != 0;
        BrightBackground = (Attributes & BACKGROUND_INTENSITY) != 0;

        if (Attributes & COMMON_LVB_REVERSE_VIDEO) {
                ULONG Swap;

                Swap = Foreground;
                Foreground = Background;
                Background = Swap;

                Swap = BrightForeground;
                BrightForeground = BrightBackground;
                BrightBackground = (ULONG) Swap;
        }

        VtOutRaw((CONST BYTE *) "\x1b[0", 3);

        if (Foreground < 8 && !BrightForeground) {
                VtOutByte(';');
                VtOutDecimal(30 + Foreground);
        } else if (BrightForeground) {
                VtOutByte(';');
                VtOutDecimal(90 + Foreground);
        }

        if (Background < 8 && !BrightBackground) {
                VtOutByte(';');
                VtOutDecimal(40 + Background);
        } else if (BrightBackground) {
                VtOutByte(';');
                VtOutDecimal(100 + Background);
        }

        if (Attributes & COMMON_LVB_UNDERSCORE) {
                VtOutRaw((CONST BYTE *) ";4", 2);
        }

        VtOutByte('m');
}

//
// Emit a CUP (cursor position) sequence. Row and column are 1-based.
//

STATIC VOID VtOutCup(
        IN      ULONG   Row,
        IN      ULONG   Column)
{
        VtOutRaw((CONST BYTE *) "\x1b[", 2);
        VtOutDecimal(Row);
        VtOutByte(';');
        VtOutDecimal(Column);
        VtOutByte('H');
}

//
// Append one Unicode character as UTF-8.
//

STATIC VOID VtOutUtf8Char(
        IN      WCHAR   Character)
{
        if (!VtOutEnsure(4)) {
                return;
        }

        if (Character < 0x80) {
                VtOutByte((BYTE) Character);
        } else if (Character < 0x800) {
                VtOutByte((BYTE) (0xC0 | (Character >> 6)));
                VtOutByte((BYTE) (0x80 | (Character & 0x3F)));
        } else {
                VtOutByte((BYTE) (0xE0 | (Character >> 12)));
                VtOutByte((BYTE) (0x80 | ((Character >> 6) & 0x3F)));
                VtOutByte((BYTE) (0x80 | (Character & 0x3F)));
        }
}

STATIC VOID VtOutUtf8SurrogatePair(
        IN      WCHAR   HighSurrogate,
        IN      WCHAR   LowSurrogate)
{
        ULONG CodePoint;

        if (!VtOutEnsure(4)) {
                return;
        }

        CodePoint = 0x10000 + (((ULONG) HighSurrogate & 0x3FF) << 10) +
                ((ULONG) LowSurrogate & 0x3FF);

        VtOutByte((BYTE) (0xF0 | (CodePoint >> 18)));
        VtOutByte((BYTE) (0x80 | ((CodePoint >> 12) & 0x3F)));
        VtOutByte((BYTE) (0x80 | ((CodePoint >> 6) & 0x3F)));
        VtOutByte((BYTE) (0x80 | (CodePoint & 0x3F)));
}

//
// Allocate the grid buffers for the current console size. Returns FALSE if
// out of memory (the renderer will retry next cycle).
//

STATIC BOOLEAN VtAllocateGrids(
        IN      SHORT   Width,
        IN      SHORT   Height)
{
        ULONG CellCount;

        CellCount = (ULONG) Width * (ULONG) Height;

        if (VtCur != NULL) {
                HeapFree(GetProcessHeap(), 0, VtCur);
                HeapFree(GetProcessHeap(), 0, VtPrev);
                HeapFree(GetProcessHeap(), 0, VtRowDirty);
        }

        VtCur = (PCHAR_INFO) HeapAlloc(
                GetProcessHeap(),
                HEAP_ZERO_MEMORY,
                CellCount * sizeof(CHAR_INFO));

        VtPrev = (PCHAR_INFO) HeapAlloc(
                GetProcessHeap(),
                HEAP_ZERO_MEMORY,
                CellCount * sizeof(CHAR_INFO));

        VtRowDirty = (PBOOLEAN) HeapAlloc(
                GetProcessHeap(),
                HEAP_ZERO_MEMORY,
                Height * sizeof(BOOLEAN));

        if (VtCur == NULL || VtPrev == NULL || VtRowDirty == NULL) {
                return FALSE;
        }

        VtWidth = Width;
        VtHeight = Height;

        return TRUE;
}

//
// Mark every row dirty, e.g. after a resize.
//

STATIC VOID VtDirtyAllRows(
        VOID)
{
        ULONG Index;

        for (Index = 0; Index < (ULONG) VtHeight; ++Index) {
                VtRowDirty[Index] = TRUE;
        }
}

//
// CRT-free comparison of two grid rows.
//

STATIC BOOLEAN VtRowsEqual(
        IN      PCHAR_INFO      Row1,
        IN      PCHAR_INFO      Row2)
{
        ULONG Column;

        for (Column = 0; Column < (ULONG) VtWidth; ++Column) {
                if (Row1[Column].Char.UnicodeChar != Row2[Column].Char.UnicodeChar ||
                        Row1[Column].Attributes != Row2[Column].Attributes) {
                        return FALSE;
                }
        }

        return TRUE;
}

//
// Detect a whole-screen scroll: the new grid equals the old grid shifted up
// by K rows. When detected, park the terminal cursor on the bottom row and
// emit one linefeed per scrolled row - a linefeed on the bottom row of the
// screen is the one scrolling operation every terminal emulator turns into
// scrollback (0024; this used to emit CSI K S, which some terminal
// emulators apply to the scroll region without growing scrollback) - move
// the previous grid up, and mark the bottom K rows dirty.
//
// A scroll up by K moves old row X to new row X-K, so the new row Row
// equals the old row Row+K, and the bottom K rows are new content which is
// not compared at all. The whole detection is skipped when the grid did
// not change since the previous cycle - not only as an optimization: an
// unchanged all-blank grid matches every shift (blank equals blank at any
// offset), so without the guard the renderer would detect a "scroll" on
// every 10 ms poll while the console sits blank and push a blank line
// into the terminal's scrollback each time; the scrollbar keeps filling
// with blank history while the visible console does not move at all
// (0025).
//

STATIC BOOLEAN VtGridsEqual(
        VOID)
{
        ULONG Cells;
        ULONG Index;

        Cells = (ULONG) VtWidth * (ULONG) VtHeight;

        for (Index = 0; Index < Cells; ++Index) {
                if (VtCur[Index].Char.UnicodeChar != VtPrev[Index].Char.UnicodeChar ||
                        VtCur[Index].Attributes != VtPrev[Index].Attributes) {
                        return FALSE;
                }
        }

        return TRUE;
}

STATIC VOID VtDetectAndEmitScroll(
	OUT	PBOOLEAN	GridChanged)
{
        ULONG Shift;
        ULONG MaximumShift;
        ULONG ShiftedRows;
        ULONG Row;
        ULONG Column;
        BOOLEAN Scrolled;

        *GridChanged = !VtGridsEqual();

	if (!*GridChanged) {
                return;
        }

        MaximumShift = (ULONG) VtHeight - 1;

        for (Shift = 1; Shift <= MaximumShift; ++Shift) {
                Scrolled = TRUE;

                //
                // Exactly the rows a scroll up by Shift makes equal are
                // compared: the new row (Row) against the old row
                // (Row + Shift), for Row in 0..(Height - Shift - 1).
                //
                // (0025: this used to compare the new row Row+Shift against
                // the old row Row - the pairs a scroll does NOT make equal,
                // which are equal only when the old content repeated with
                // period 2*Shift. Blank screens therefore matched every
                // shift and the renderer emitted a phantom scroll line on
                // every poll, while real scrolls on a screen full of
                // distinct text lines matched nothing and fell through to
                // the full repaint without ever growing the terminal's
                // scrollback.)
                //

                ShiftedRows = (ULONG) VtHeight - Shift;

                for (Row = 0; Row < ShiftedRows; ++Row) {
                        PCHAR_INFO NewRow;
                        PCHAR_INFO OldRow;

                        NewRow = VtCur + (Row * (ULONG) VtWidth);
                        OldRow = VtPrev + ((Row + Shift) * (ULONG) VtWidth);

                        for (Column = 0; Column < (ULONG) VtWidth; ++Column) {
                                if (NewRow[Column].Char.UnicodeChar != OldRow[Column].Char.UnicodeChar ||
                                                NewRow[Column].Attributes != OldRow[Column].Attributes) {

                                        Scrolled = FALSE;
                                        break;
                                }
                        }

                        if (!Scrolled) {
                                break;
                        }
                }

                if (Scrolled) {
                        //
                        // Park the terminal cursor on the bottom row and emit one
                        // linefeed per scrolled row; each one scrolls the whole screen
                        // up by a row and moves the top row into the terminal's
                        // scrollback. The Shift new bottom rows are repainted right
                        // after this, and the terminal cursor is put back at the
                        // console's position at the end of the render cycle.
                        //

                        VtOutCup((ULONG) VtHeight, 1);

                        for (Row = 0; Row < Shift; ++Row) {
                                VtOutByte('\n');
                        }

                        //
                        // 0028: a scroll was emitted, so the cycle ends
                        // with a cursor-position self-check (see
                        // ConPtyOutputThread). The scrollback itself only
                        // stays in sync when the terminal applied exactly
                        // Shift linefeeds to exactly the right screen; the
                        // check is what detects the cycles where it did
                        // not (the "text eaten by scrolling" report).
                        //

                        VtScrolledThisCycle = TRUE;

                        //
                        // Move the previous grid content up by Shift rows and mark the
                        // bottom Shift rows dirty.
                        //

                        {
                                ULONG RowsToMove;

                                RowsToMove = (ULONG) VtHeight - Shift;

                                CopyMemory(
                                                VtPrev,
                                                VtPrev + (Shift * (ULONG) VtWidth),
                                                RowsToMove * (ULONG) VtWidth * sizeof(CHAR_INFO));
                        }

                        for (Row = (ULONG) VtHeight - Shift; Row < (ULONG) VtHeight; ++Row) {
                                VtRowDirty[Row] = TRUE;
                        }

                        return;
                }
        }
}

//
// Repaint one changed row.
//

STATIC VOID VtEmitRow(
        IN      ULONG   Row)
{
        PCHAR_INFO Cells;
        ULONG Column;
        ULONG LastNonBlankColumn;
        BOOLEAN AllBlank;
        WORD BlankAttributes;

        Cells = VtCur + (Row * (ULONG) VtWidth);

        //
        // Find the last non-blank cell, and check whether the row is entirely
        // blank.
        //

        AllBlank = TRUE;
        BlankAttributes = Cells[0].Attributes;
        LastNonBlankColumn = 0;

        for (Column = 0; Column < (ULONG) VtWidth; ++Column) {
                if (Cells[Column].Char.UnicodeChar != L' ' &&
                        Cells[Column].Char.UnicodeChar != 0) {

                        AllBlank = FALSE;
                        LastNonBlankColumn = Column;
                } else if (Cells[Column].Attributes != BlankAttributes) {
                        //
                        // A blank cell with a different color still needs to be
                        // painted.
                        //

                        AllBlank = FALSE;
                        LastNonBlankColumn = Column;
                }
        }

        VtOutCup(Row + 1, 1);

        if (AllBlank) {
                //
                // Clear the whole line with the blank color.
                //

                VtOutSgr(BlankAttributes);
                VtOutRaw((CONST BYTE *) "\x1b[2K", 4);
                return;
        }

        //
        // Emit the text of the row in attribute runs.
        //
        {
                ULONG RunStart;

                RunStart = 0;

                while (RunStart <= LastNonBlankColumn) {
                        WORD RunAttributes;
                        ULONG RunEnd;
                        ULONG RunColumn;

                        RunAttributes = Cells[RunStart].Attributes;
                        RunEnd = RunStart;

                        while (RunEnd + 1 <= LastNonBlankColumn &&
                                Cells[RunEnd + 1].Attributes == RunAttributes) {
                                ++RunEnd;
                        }

                        VtOutSgr(RunAttributes);

                        for (RunColumn = RunStart; RunColumn <= RunEnd; ++RunColumn) {
                                WCHAR Character;
                                WCHAR NextCharacter;

                                Character = Cells[RunColumn].Char.UnicodeChar;

                                if (Character == 0) {
                                        Character = L' ';
                                }

                                //
                                // Combine surrogate pairs; skip the trailing cell of a
                                // full-width (DBCS) character.
                                //

                                if (Character >= 0xD800 && Character <= 0xDBFF &&
                                        RunColumn < RunEnd) {

                                        NextCharacter = Cells[RunColumn + 1].Char.UnicodeChar;

                                        if (NextCharacter >= 0xDC00 && NextCharacter <= 0xDFFF) {
                                                VtOutUtf8SurrogatePair(Character, NextCharacter);
                                                ++RunColumn;
                                                continue;
                                        }
                                }

                                if (Cells[RunColumn].Attributes & COMMON_LVB_TRAILING_BYTE) {
                                        // Second cell of a double-width character: the terminal
                                        // renders it automatically.

                                        continue;
                                }

                                VtOutUtf8Char(Character);
                        }

                        RunStart = RunEnd + 1;
                }
        }

                //
                // If the line got shorter, erase the rest of it with the color of
                // the first trailing blank cell.
                //

                if (LastNonBlankColumn + 1 < (ULONG) VtWidth) {
                        VtOutSgr(Cells[LastNonBlankColumn + 1].Attributes);
                        VtOutRaw((CONST BYTE *) "\x1b[K", 3);
                }
        }

//
// One rendering cycle.
//

STATIC VOID VtRenderCycle(
        IN      PCONSOLE_SCREEN_BUFFER_INFO     Info)
{
        SMALL_RECT ReadRegion;
        BOOLEAN AllBlank;
        BOOLEAN HadContent;
	BOOLEAN GridChanged;
	ULONG CursorRow;
        ULONG Row;

        //
        // Read the visible window into the current grid.
        //

        ReadRegion = Info->srWindow;

        {
                COORD GridSize;
                COORD GridOrigin;

                GridSize.X = VtWidth;
                GridSize.Y = VtHeight;
                GridOrigin.X = 0;
                GridOrigin.Y = 0;

                if (!ReadConsoleOutputW(
                        ConPtyAgentState.ConOut,
                        VtCur,
                        GridSize,
                        GridOrigin,
                        &ReadRegion)) {

                        //
                        // A transient failure here is a resize racing the
                        // poll (the window rectangle changed between the
                        // GetConsoleScreenBufferInfo above and this read) -
                        // 0027: this used to be ExitProcess, and killing the
                        // agent mid-resize killed the whole terminal session
                        // (the agent owns the console; its death breaks the
                        // pipes, and everything typed afterwards is never
                        // seen). Skip this cycle instead; the geometry check
                        // at the top of the output loop reallocates the grids
                        // and repaints everything on the next cycle. Only a
                        // failure against an unchanged geometry for a
                        // sustained period means the console is really gone
                        // (the output thread's GetConsoleScreenBufferInfo
                        // above performs that check and exits).
                        //

                        return;
                }
        }

        //
        // Scroll detection (only meaningful if the grid sizes match, which they
        // do after the resize handling in the main loop).
        //

	VtDetectAndEmitScroll(&GridChanged);

        //
        // The console cursor's row, relative to the top of the visible window
        // and clamped to the grid. When anything at all changed this cycle,
        // this row is repainted unconditionally (0026): it is the row the
        // shell is echoing the current input line into, the one row whose
        // timely display is user-visible, so it is never left to the row
        // comparison. A missed repaint of this row is exactly the "I typed a
        // line and did not see it until I pressed Enter again" symptom.
        //
        // 0027: the row is also repainted whenever the console cursor MOVED
        // since the last cycle, even on a cycle where the grid compare says
        // nothing changed. Console echo writes the typed character at the
        // cursor and advances it, and the shell's own re-prompts repaint
        // rows by rewriting them - both produce a cursor move with no
        // corresponding grid change on the row under the CURSOR when the
        // change is a single echoed character whose cell compare happens to
        // land in the same poll batch as the move. Keying the forced
        // repaint off the cursor move itself (position tracked cycle to
        // cycle) covers every echo path, including the first echo of a
        // fresh session before any grid history exists.
        //

	{
		LONG SignedCursorRow;

		SignedCursorRow = (LONG) Info->dwCursorPosition.Y - (LONG) Info->srWindow.Top;

		if (SignedCursorRow < 0) {
			SignedCursorRow = 0;
		}

		if (SignedCursorRow >= (LONG) (ULONG) VtHeight) {
			SignedCursorRow = (LONG) VtHeight - 1;
		}

		CursorRow = (ULONG) SignedCursorRow;

		if (GridChanged == FALSE) {
			GridChanged = (BOOLEAN) (
				Info->dwCursorPosition.X != VtLastCursorX ||
				Info->dwCursorPosition.Y != VtLastCursorY);
		}

		VtLastCursorX = Info->dwCursorPosition.X;
		VtLastCursorY = Info->dwCursorPosition.Y;
	}

        //
        // Repaint changed rows.
        //

        AllBlank = TRUE;
        HadContent = FALSE;

        for (Row = 0; Row < (ULONG) VtHeight; ++Row) {
                PCHAR_INFO CurRow;
                PCHAR_INFO PrevRow;
                ULONG Column;

                CurRow = VtCur + (Row * (ULONG) VtWidth);
                PrevRow = VtPrev + (Row * (ULONG) VtWidth);

                for (Column = 0; Column < (ULONG) VtWidth; ++Column) {
                        WCHAR Character;

                        Character = CurRow[Column].Char.UnicodeChar;

                        if (Character != L' ' && Character != 0) {
                                AllBlank = FALSE;
                                HadContent = TRUE;
                        }

                        if (PrevRow[Column].Char.UnicodeChar != L' ' &&
                                PrevRow[Column].Char.UnicodeChar != 0) {
                                HadContent = TRUE;
                        }
                }

		if (VtRowDirty[Row] || !VtRowsEqual(CurRow, PrevRow) ||
			(GridChanged && Row == CursorRow)) {

			VtEmitRow(Row);
			VtRowDirty[Row] = FALSE;
		}
        }

        //
        // If the entire screen went blank (e.g. cls), a single ED is much
        // cheaper than 25 empty rows.
        //

                if (AllBlank && HadContent) {
                        VtOutRaw((CONST BYTE *) "\x1b[2J\x1b[H", 7);
                }

                //
                // 0033: every dirty flag has been consumed by the emit
                // loop above (each emitted row clears its own flag).
                // Before this, the flags set by VtDirtyAllRows and the
                // scroll path were never cleared: VtPrev was updated to
                // match VtCur, so the row comparison stopped firing, but
                // the DIRTY flags kept every row they covered emitting on
                // EVERY render cycle - a terminal which had been resized
                // or scrolled retransmitted its full screen every cycle
                // until the session ended. That constant repaint was the
                // rest of the idle byte stream which canceled Zed's
                // selections (a selection which starts between two
                // repaints is abandoned on the next one), and a good part
                // of the idle CPU. With the flags cleared, a cycle whose
                // grid did not change emits nothing, and the flags only
                // mark rows which genuinely need a repaint.
                //

        //
        // Position the terminal cursor where the console cursor is.
        // 0028: only when it MOVED - the 0027 code emitted this CUP on
        // every 10 ms cycle unconditionally, so the terminal received a
        // constant byte stream even while nothing changed, and a
        // terminal which is receiving output cannot start a mouse
        // selection (Zed's terminal pane abandoned every selection
        // attempt: "selecting text does not work... I can select
        // nothing"). Idling quietly when nothing changed both fixes the
        // selection and stops the needless redraws.
        //

	{
		SHORT TargetRow;
		SHORT TargetCol;

		TargetRow = (SHORT) (Info->dwCursorPosition.Y - Info->srWindow.Top) + 1;
		TargetCol = (SHORT) (Info->dwCursorPosition.X - Info->srWindow.Left) + 1;

		//
		// 0031: the target is clamped into the grid now; a CUP beyond
		// the screen edge is undefined in terminals (some park the
		// cursor at the bottom edge, some ignore the sequence).
		//

		if (TargetRow < 1) {
			TargetRow = 1;
		}

		if (TargetRow > VtHeight) {
			TargetRow = VtHeight;
		}

		if (TargetCol < 1) {
			TargetCol = 1;
		}

		if (TargetCol > VtWidth) {
			TargetCol = VtWidth;
		}

		//
		// 0031: the CUP is emitted whenever the console cursor moved,
		// AND whenever the cycle emitted anything at all. Row
		// repaints address rows with absolute CUPs, so an output
		// cycle moves the terminal cursor around; the last row
		// repaint parks it on the last repainted row - usually the
		// bottom row (the dirty rows after a scroll, or the full
		// repaint of a fresh session). A cycle which emits output
		// but skips the final CUP (which the 0028 "only when it
		// moved" rule allowed whenever the console cursor was at
		// the same position as the stale cached one - e.g. after a
		// resize or a scroll) leaves the terminal cursor parked on
		// the bottom row while the console cursor is four lines up:
		// exactly the "cursor always shows up at the end of the
		// terminal, in the last line, even with only 4 lines in
		// screen" report. A cycle which emitted nothing stays
		// byte-silent, preserving the 0028 property which lets the
		// terminal start mouse selections on an idle console.
		//

		if (VtOutUsed != 0 || TargetRow != VtLastSentCursorRow ||
			TargetCol != VtLastSentCursorCol) {

			VtOutCup((ULONG) TargetRow, (ULONG) TargetCol);

			VtLastSentCursorRow = TargetRow;
			VtLastSentCursorCol = TargetCol;
		}
	}

        //
        // Update the previous grid.
        //

        CopyMemory(VtPrev, VtCur, (ULONG) VtWidth * (ULONG) VtHeight * sizeof(CHAR_INFO));
}

DWORD WINAPI ConPtyOutputThread(
        IN      PVOID   Parameter)
{
        CONSOLE_SCREEN_BUFFER_INFO Info;
        ULONG Cycle;

        UNREFERENCED_PARAMETER(Parameter);

        ZeroMemory(&Info, sizeof(Info));

        //
        // Diagnostics are enabled by the presence of the KEXCONPTY_DIAG
        // environment variable (any value; set it to 1).
        //

	{
		WCHAR Scratch[4];

		VtDiagEnabled = (GetEnvironmentVariableW(
			L"KEXCONPTY_DIAG",
			Scratch,
			ARRAYSIZE(Scratch)) != 0 ||
			GetLastError() == ERROR_MORE_DATA);
	}

        //
        // Wait for the initial grid allocation to succeed.
        //

        while (VtCur == NULL) {
                if (!GetConsoleScreenBufferInfo(ConPtyAgentState.ConOut, &Info)) {
                        ExitProcess(0);
                }

                if (!VtAllocateGrids(
                        (SHORT) (Info.srWindow.Right - Info.srWindow.Left + 1),
                        (SHORT) (Info.srWindow.Bottom - Info.srWindow.Top + 1))) {

                        Sleep(1000);
                        continue;
                }

                //
                // 0032: adopt the initial window origin so the
                // origin-guard below does not fire on the very first
                // render cycle (the full repaint of a fresh session
                // already covers it).
                //

                VtLastWindowTop = Info.srWindow.Top;
                VtLastWindowLeft = Info.srWindow.Left;

                VtDirtyAllRows();
        }

        Cycle = 0;

        while (TRUE) {
                SHORT WindowWidth;
                SHORT WindowHeight;
		ULONG OutputBytes;
                BOOLEAN SkipRender;

                Sleep(VT_OUTPUT_POLL_MS);

                //
                // 0028: a CPR reply disagreed with the renderer's
                // expectation (the terminal's grid no longer lines up
                // with the console's, the "text eaten by scrolling"
                // state). Repaint the whole grid and re-adopt the
                // geometry this cycle, so every row the terminal shows
                // is rebuilt from the console - the ground truth - from
                // scratch. This runs BEFORE the geometry poll so the
                // repaint happens on the cycle which noticed it.
                //

                if (ConPtyAgentState.ResyncNeeded) {
                        VtDirtyAllRows();
                        ConPtyAgentState.ResyncNeeded = FALSE;
                        ++ConPtyAgentState.ResyncCount;

                        //
                        // 0031: the full repaint this cycle requires
                        // the grid read and diff to actually run, so
                        // the cheap-poll fast path is invalidated
                        // here too.
                        //

                        VtPollStateValid = FALSE;
                }

                //
                // 0027: while a resize dance is running (see
                // ConPtyResizeConsole), the window rectangle is
                // mid-flight; reading the console now would observe a
                // transient geometry (and before 0027 the read failure
                // against it killed the agent). Skip the poll cycle
                // entirely; the dance finishes within milliseconds.
                //

                if (ConPtyAgentState.ResizeInProgress) {
                        ++Cycle;
                        continue;
                }

                if (!GetConsoleScreenBufferInfo(ConPtyAgentState.ConOut, &Info)) {
                        //
                        // The console was destroyed (e.g. every client process exited).
                        //

                        ExitProcess(0);
                }

                WindowWidth = (SHORT) (Info.srWindow.Right - Info.srWindow.Left + 1);
                WindowHeight = (SHORT) (Info.srWindow.Bottom - Info.srWindow.Top + 1);

                if (WindowWidth != VtWidth || WindowHeight != VtHeight) {
                        //
                        // The console was resized (either by ResizePseudoConsole or by
                        // the client, e.g. "mode con"). Reallocate the grids, tell the
                        // terminal to resize its pane, and repaint everything.
                        //

                        if (!VtAllocateGrids(WindowWidth, WindowHeight)) {
                                continue;
                        }

                        VtDirtyAllRows();

                        //
                        // 0031: a new grid means the previous geometry's
                        // poll state and reported-cursor position are
                        // meaningless; invalidate both. The full
                        // repaint which follows emits the end-of-cycle
                        // CUP (any output guarantees it now), so the
                        // terminal cursor is re-parked at the console
                        // cursor rather than wherever the resize
                        // repaint's last row left it.
                        //

                        VtPollStateValid = FALSE;
                        VtLastSentCursorRow = 0;
                        VtLastSentCursorCol = 0;

                        //
                        // 0027: a new grid means the previous grid contents
                        // are meaningless as a diff base, so the whole
                        // screen is repainted this cycle; also reset the
                        // scroll-detection base by making VtPrev identical
                        // to the (not yet read) current grid, so the first
                        // comparison after the repaint does not mistake the
                        // re-read for a scroll. The CSI 8 t below tells the
                        // terminal to adopt the new geometry BEFORE the
                        // repaint is emitted, so the repaint lands on a
                        // terminal of the right size (the terminal showed a
                        // "small" pane until the next keystroke pushed a
                        // repaint when this ordering was not guaranteed by
                        // the caller's own resize notification path).
                        //

                        VtOutRaw((CONST BYTE *) "\x1b[8;", 4);
                        VtOutDecimal((ULONG) WindowHeight);
                        VtOutByte(';');
                        VtOutDecimal((ULONG) WindowWidth);
                        VtOutByte('t');
                }

                //
                // 0032: the window origin moved without the size
                // changing (the console scrolled its visible window
                // over the buffer while we were not mirroring that
                // scroll, e.g. a windowless console re-clamping its
                // window). Every row is now different content in the
                // same window-relative coordinates, so the diff base
                // is invalid: repaint everything this cycle, and
                // reset the scroll-detection base or the re-read
                // looks like a giant "scroll". Without this, rows
                // which happen to read the same at both origins are
                // skipped as "unchanged" while the terminal's
                // scrollback disagrees with the console by the origin
                // delta - on Zed, the terminal showed the first 6-8
                // lines (one origin's worth) and selection could not
                // reach anything past them until the console had been
                // filled past a full screen's worth of output. The
                // cheap poll already skips render cycles whose window
                // rectangle is unchanged, so this only fires when the
                // origin actually moved.
                //

                if (Info.srWindow.Top != VtLastWindowTop ||
                        Info.srWindow.Left != VtLastWindowLeft) {

                        VtDirtyAllRows();
                        VtLastWindowTop = Info.srWindow.Top;
                        VtLastWindowLeft = Info.srWindow.Left;

                        ZeroMemory(
                                VtPrev,
                                (ULONG) VtWidth * (ULONG) VtHeight * sizeof(CHAR_INFO));
                }

                //
                // 0031: the cheap poll. If the geometry, window
                // rectangle and cursor position are all unchanged
                // since the previous poll, and the periodic full
                // scrape is not due yet, the grid read and the row
                // diff are skipped this cycle: nothing interactive
                // changed (every user-visible console write moves
                // the cursor or the window), and the fast path costs
                // one GetConsoleScreenBufferInfo call instead of a
                // full-screen ReadConsoleOutputW plus a grid compare.
                // This is the same shape as winpty's scraper, which
                // on every 25 ms poll reads only the dirty line
                // range rather than the whole buffer.
                //
                // 0033: the periodic full scrape is now a full READ,
                // not a full REPAINT. Since the read still happens
                // every VT_FULL_SCRAPE_MAX_CYCLES, the cheap poll's
                // byte-silence guarantee was only holding between
                // scrapes; the scrape itself re-read the grid, and
                // the rows which had a dirty flag left over (see the
                // 0033 note in VtRenderCycle - the flags were never
                // cleared) re-emitted on every one of them. The
                // scrape now runs the same comparison as any other
                // cycle: rows whose contents are unchanged emit
                // nothing (the dirty flags are all clear by then
                // too), and output which writes cells in place
                // without moving the cursor (spinners) is still
                // picked up by the read. The 25 ms wakeups between
                // scrapes cost one GetConsoleScreenBufferInfo each -
                // not measurable against an idle machine.
                //

                SkipRender = (VtPollStateValid &&
                        Cycle - VtLastFullScrapeCycle < VT_FULL_SCRAPE_MAX_CYCLES &&
                        Info.dwCursorPosition.X == VtLastPollCursorX &&
                        Info.dwCursorPosition.Y == VtLastPollCursorY &&
                        Info.srWindow.Left == VtLastPollWindowLeft &&
                        Info.srWindow.Top == VtLastPollWindowTop &&
                        Info.srWindow.Right == VtLastPollWindowRight &&
                        Info.srWindow.Bottom == VtLastPollWindowBottom &&
                        Info.dwSize.X == VtLastPollBufferWidth &&
                        Info.dwSize.Y == VtLastPollBufferHeight);

                if (!SkipRender) {
                        VtRenderCycle(&Info);

                        //
                        // 0031: record the poll state and the cycle
                        // which last performed a full grid read.
                        //

                        VtLastPollCursorX = Info.dwCursorPosition.X;
                        VtLastPollCursorY = Info.dwCursorPosition.Y;
                        VtLastPollWindowLeft = Info.srWindow.Left;
                        VtLastPollWindowTop = Info.srWindow.Top;
                        VtLastPollWindowRight = Info.srWindow.Right;
                        VtLastPollWindowBottom = Info.srWindow.Bottom;
                        VtLastPollBufferWidth = Info.dwSize.X;
                        VtLastPollBufferHeight = Info.dwSize.Y;
                        VtLastFullScrapeCycle = Cycle;
                        VtPollStateValid = TRUE;
                }

                //
                // Cursor visibility.
                //

                if (Cycle % VT_CURSORINFO_POLL_CYCLES == 0) {
                        CONSOLE_CURSOR_INFO CursorInfo;

                        if (GetConsoleCursorInfo(ConPtyAgentState.ConOut, &CursorInfo)) {
                                if (!VtHaveCursorVisible || !!CursorInfo.bVisible != VtLastCursorVisible) {
                                        VtOutRaw(
                                                CursorInfo.bVisible ?
                                                (CONST BYTE *) "\x1b[?25h" : (CONST BYTE *) "\x1b[?25l",
                                                6);

                                        VtHaveCursorVisible = TRUE;
                                        VtLastCursorVisible = !!CursorInfo.bVisible;
                                }
                        }
                }

                //
                // Window title.
                //

                if (Cycle % VT_TITLE_POLL_CYCLES == 0) {
                        WCHAR Title[VT_MAX_TITLE_CCH];

                        if (GetConsoleTitleW(Title, ARRAYSIZE(Title)) > 0) {
                                ULONG Index;

                                //
                                // Sanitize the title: control characters would
                                // corrupt the OSC string.
                                //

                                for (Index = 0; Index < ARRAYSIZE(Title) && Title[Index] != L'\0'; ++Index) {
                                        if (Title[Index] < 0x20) {
                                                Title[Index] = L' ';
                                        }
                                }

                                if (!VtHaveTitle || lstrcmpiW(Title, VtLastTitle) != 0) {
                                        ULONG Length;

                                        Length = 0;
                                        while (Title[Length] != L'\0') {
                                                ++Length;
                                        }

                                        VtOutRaw((CONST BYTE *) "\x1b]0;", 4);

                                        for (Index = 0; Index < Length; ++Index) {
                                                VtOutUtf8Char(Title[Index]);
                                        }

                                        VtOutByte(0x07);

                                        CopyMemory(VtLastTitle, Title, (Length + 1) * sizeof(WCHAR));
                                        VtHaveTitle = TRUE;
                                }
                        }
                }

                //
                // Session lifetime: if a client has been seen attached, and we are
                // now alone on this console, the shell exited: close the VT streams
                // by terminating the agent.
                //

                if (Cycle % VT_CLIENTCOUNT_POLL_CYCLES == 0) {
                        ULONG ProcessIdList[64];
                        ULONG ProcessCount;

                        ProcessCount = GetConsoleProcessList(
                                ProcessIdList,
                                ARRAYSIZE(ProcessIdList));

                        if (ProcessCount != 0) {
                                if (ProcessCount > 1) {
                                        VtSeenClient = TRUE;
                                } else if (VtSeenClient) {
                                        ExitProcess(0);
                                }
                        }
                }

                //
                // Flush the output buffer.
                //

		OutputBytes = VtOutUsed;

                if (VtOutUsed != 0) {
                        ConPtyWriteOutput(VtOut, VtOutUsed);
                        VtOutUsed = 0;
                }

                //
                // 0028: the scroll self-check. A cycle which emitted a
                // scroll (linefeeds on the bottom row) follows the flush
                // with a cursor-position request ("ESC[6n"); the reply -
                // which arrives on the input thread within milliseconds -
                // either confirms the terminal cursor is where the cycle
                // left it (vtinput.c clears the expectation) or flags a
                // resync (the terminal scrolled a different number of rows
                // than emitted: every row below the disagreement is
                // misaligned; the next cycle repaints the whole grid).
                //
                // The check verifies the terminal applied the scroll
                // exactly as intended, which no amount of one-way output
                // can. (winpty uses a DSR on the INPUT side, to frame
                // complete keypresses - Agent.cc sendDsr; this check uses
                // the same request for a different purpose, verifying the
                // OUTPUT side's scroll application.) The expected
                // position is where this cycle's final CUP left the
                // terminal cursor
                // (the console cursor mapped into the window); the reply
                // must repeat it exactly. A reply of anything else means
                // the terminal's view of the screen diverged - the state
                // where Zed's terminal eats lines the console still
                // shows, and shows selectable ghost rows where none
                // exist.
                //

                if (VtScrolledThisCycle) {
                        VtScrolledThisCycle = FALSE;

                        if (ConPtyAgentState.DsrExpectedRow == 0) {
                                SHORT ExpectedRow;
                                SHORT ExpectedCol;

                                ExpectedRow = (SHORT) (Info.dwCursorPosition.Y - Info.srWindow.Top) + 1;
                                ExpectedCol = (SHORT) (Info.dwCursorPosition.X - Info.srWindow.Left) + 1;

                                if (ExpectedRow > 0 && ExpectedCol > 0) {
                                        ConPtyAgentState.DsrExpectedRow = ExpectedRow;
                                        ConPtyAgentState.DsrExpectedCol = ExpectedCol;

                                        ConPtyWriteOutput(
                                                (CONST BYTE *) "\x1b[6n",
                                                5);
                                }
                        }
                }

                //
                // Diagnostics: one line per geometry change (the console
                // geometry the renderer sees) and one summary line every
                // ~500 ms otherwise.
                //

		if (VtDiagEnabled) {
			if (Info.srWindow.Left != VtDiagLastWindowLeft ||
				Info.srWindow.Top != VtDiagLastWindowTop ||
				Info.srWindow.Right != VtDiagLastWindowRight ||
				Info.srWindow.Bottom != VtDiagLastWindowBottom ||
				Info.dwSize.X != VtDiagLastBufferWidth ||
				Info.dwSize.Y != VtDiagLastBufferHeight ||
				Cycle % VT_DIAG_CYCLE_MOD == 0) {

				VtDiagWriteLine(&Info, Cycle, OutputBytes);

				VtDiagLastWindowLeft = Info.srWindow.Left;
				VtDiagLastWindowTop = Info.srWindow.Top;
				VtDiagLastWindowRight = Info.srWindow.Right;
				VtDiagLastWindowBottom = Info.srWindow.Bottom;
				VtDiagLastBufferWidth = Info.dwSize.X;
				VtDiagLastBufferHeight = Info.dwSize.Y;
			}
		}

                ++Cycle;
        }
}
