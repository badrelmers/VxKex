///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     conpty.c
//
// Abstract:
//
//     Implements the ConPTY (pseudo console) API on top of the Windows 7
//     console subsystem.
//
//     On Windows 10, the pseudo console API (CreatePseudoConsole et al.) is
//     implemented with a dedicated headless conhost.exe process connected to
//     the console driver (condrv.sys). None of that machinery exists on
//     Windows 7, where the console subsystem still lives behind csrss.exe.
//
//     This implementation instead uses the technique proven by winpty (and
//     ConEmu, and others): a helper process, KexConPTY.exe (the "agent"),
//     owns an ordinary, windowless Windows 7 console (created with the
//     CREATE_NO_WINDOW creation flag). The client program (e.g. cmd.exe) is
//     attached to that same console. The agent:
//
//       - polls the console screen buffer and emits VT/UTF-8 output to the
//         hOutput pipe supplied by the terminal application, and
//       - reads VT input bytes from the hInput pipe, translating them into
//         console INPUT_RECORDs via WriteConsoleInput.
//
//     Because the Windows 7 console API does not support the
//     PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE process creation attribute, we
//     cannot hand the pseudo console to the child through the normal
//     attribute list. Instead:
//
//       - Ext_UpdateProcThreadAttribute (process.c) records the pseudo
//         console handle in a shadow table, keyed by the caller's attribute
//         list pointer, instead of passing the attribute to the real
//         kernel32 (which rejects it with ERROR_NOT_SUPPORTED).
//       - Ext_CreateProcessA/W (this file) look up the shadow table when the
//         terminal application creates the client process. The client is
//         then attached to the agent's console using the documented
//         FreeConsole/AttachConsole pair before the real CreateProcess call,
//         so that the child inherits the agent's console (the same console
//         inheritance that any console application's child gets).
//
//     The result is that from the terminal application's point of view, the
//     documented ConPTY contract is honored:
//
//       CreatePseudoConsole(COORD size, HANDLE hInput, HANDLE hOutput,
//                           DWORD dwFlags, HPCON *phPC)
//       UpdateProcThreadAttribute(..., PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, hPC, ...)
//       CreateProcess(..., EXTENDED_STARTUPINFO_PRESENT, &siEx.StartupInfo, ...)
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

#include "buildcfg.h"
#include "kxbasep.h"
#include <KexConPTY.h>

#pragma region Pseudo console object and shadow attribute table

//
// The pseudo console object. HPCON is an opaque pointer to one of these.
//

typedef struct _CONPTY_OBJECT {
	ULONG Magic;            // KEXCONPTY_OBJECT_MAGIC
	ULONG AgentPid;         // PID of the KexConPTY.exe agent process
	HANDLE AgentProcess;    // handle to the agent process
	HANDLE ControlWrite;    // our end of the control pipe
	COORD Size;             // last known size of the pseudo console
} CONPTY_OBJECT, *PCONPTY_OBJECT;

//
// Shadow attribute table.
//
// When the terminal application calls UpdateProcThreadAttribute with the
// PSEUDOCONSOLE attribute, the real kernel32 call fails on Windows 7 with
// ERROR_NOT_SUPPORTED (the attribute is not valid on this OS), and the
// attribute never makes it into the attribute list. We therefore record the
// association (attribute list -> pseudo console handle) in this table, and
// Ext_CreateProcessA/W consult it when the process is finally created.
//

#define KEXCONPTY_ATTRIBUTE_TABLE_CAPACITY 32

typedef struct _CONPTY_ATTRIBUTE_ENTRY {
	PPROC_THREAD_ATTRIBUTE_LIST AttributeList;
	HPCON PseudoConsole;
} CONPTY_ATTRIBUTE_ENTRY, *PCONPTY_ATTRIBUTE_ENTRY;

STATIC CRITICAL_SECTION ConptyLock;
STATIC CONPTY_ATTRIBUTE_ENTRY ConptyAttributeTable[KEXCONPTY_ATTRIBUTE_TABLE_CAPACITY];
STATIC ULONG ConptyAttributeTableCount;

//
// Called from DllMain at DLL_PROCESS_ATTACH time. Only initializes data
// structures; safe to call under loader lock.
//

VOID ConptyInitialize(
	VOID)
{
	InitializeCriticalSection(&ConptyLock);
	RtlZeroMemory(
		ConptyAttributeTable,
		sizeof(ConptyAttributeTable));
	ConptyAttributeTableCount = 0;
}

//
// Returns TRUE if the ConPTY implementation is enabled for this program.
// (It can be disabled with the "Disable ConPTY" option in the VxKex
// configuration GUI, the KEX_DISABLECONPTY IFEO value, or KexCfg.exe.)
//

BOOLEAN ConptyIsEnabled(
	VOID)
{
	return KexData->IfeoParameters.DisableConPTY == 0;
}

//
// Validate an HPCON handed to us by an application.
//

BOOLEAN ConptyIsValidPseudoConsole(
	IN	HPCON	PseudoConsole)
{
	PCONPTY_OBJECT Object;

	if (PseudoConsole == NULL) {
		return FALSE;
	}

	Object = (PCONPTY_OBJECT) PseudoConsole;

	return Object->Magic == KEXCONPTY_OBJECT_MAGIC;
}

//
// Returns TRUE if [Address, Address + Size) is committed and readable.
// Used to guard the validation of candidate pseudo console values passed
// to UpdateProcThreadAttribute, so that a bogus attribute value can never
// fault the process. (0021)
//

STATIC BOOLEAN ConptyIsReadableMemory(
	IN         PVOID  Address,
	IN         SIZE_T Size)
{
	MEMORY_BASIC_INFORMATION MemoryInfo;
	SIZE_T BytesReturned;

	if (Address == NULL) {
		return FALSE;
	}

	BytesReturned = VirtualQuery(
		Address,
		&MemoryInfo,
		sizeof(MemoryInfo));

	if (BytesReturned != sizeof(MemoryInfo)) {
		return FALSE;
	}

	if (MemoryInfo.State != MEM_COMMIT) {
		return FALSE;
	}

	if (MemoryInfo.Protect & (PAGE_NOACCESS | PAGE_GUARD)) {
		return FALSE;
	}

	//
	// The whole range must lie inside the region VirtualQuery described,
	// so the caller's read can never cross into a neighboring region.
	//

	if ((ULONG_PTR) Address + Size >
		(ULONG_PTR) MemoryInfo.BaseAddress + MemoryInfo.RegionSize) {
		return FALSE;
	}

	return TRUE;
}

//
// Determine the pseudo console an application handed to
// UpdateProcThreadAttribute as the attribute value. Returns NULL if the
// value carries no recognizable pseudo console.
//
// Applications pass the HPCON in one of two ways:
//
//  1. The documented UpdateProcThreadAttribute contract -
//     lpValue points at the attribute value, i.e. &hPC.
//
//  2. The Microsoft "Creating a Pseudoconsole session" sample
//     convention - lpValue is the HPCON itself. Windows Terminal and
//     alacritty (the terminal backend Zed embeds) pass it this way.
//
// The candidates are only dereferenced after a ConptyIsReadableMemory
// guard, so a bogus attribute value can never fault the process. (0021:
// previously the value was always read as *(HPCON *) lpValue; under the
// sample convention that reads the first 8 bytes of the CONPTY_OBJECT -
// Magic | (AgentPid << 32) - as the HPCON, and validating that garbage
// pointer faulted kxbase at the Object->Magic read (RVA 0x1872), taking
// the whole application down the moment it opened a terminal panel.)
//

HPCON ConptyPseudoConsoleFromAttributeValue(
	IN         PVOID  Value)
{
	HPCON Candidates[2];
	ULONG Index;

	//
	// The sample convention first: it needs only one dereference when it
	// matches. (A heap allocated CONPTY_OBJECT is 16 byte aligned and the
	// magic's low nibble is 0xB, so the first ULONG of a pointer to an HPCON
	// variable - the documented convention - can never look like the magic.)
	//

	Candidates[0] = (HPCON) Value;

	//
	// The documented contract: lpValue points at the HPCON.
	//

	Candidates[1] = NULL;
	if (ConptyIsReadableMemory(Value, sizeof(HPCON))) {
		Candidates[1] = *(HPCON *) Value;
	}

	for (Index = 0; Index < (sizeof(Candidates) / sizeof(Candidates[0])); ++Index) {
		PCONPTY_OBJECT Object;

		Object = (PCONPTY_OBJECT) Candidates[Index];

		if (ConptyIsReadableMemory((PVOID) Object, sizeof(Object->Magic)) &&
			Object->Magic == KEXCONPTY_OBJECT_MAGIC) {
			return (HPCON) Object;
		}
	}

	return NULL;
}

//
// Record an association between a caller's attribute list and a pseudo
// console. If an entry for the same attribute list pointer already exists
// (e.g. the caller recycled heap memory for a new attribute list), it is
// overwritten. On table overflow, the oldest entry is discarded.
//
// This function acquires ConptyLock itself.
//

VOID ConptyRegisterPseudoConsoleAttribute(
	IN	PPROC_THREAD_ATTRIBUTE_LIST	AttributeList,
	IN	HPCON					PseudoConsole)
{
	ULONG Index;
	ULONG ReplaceIndex;

	ASSERT (AttributeList != NULL);
	ASSERT (ConptyIsValidPseudoConsole(PseudoConsole));

	if (AttributeList == NULL) {
		return;
	}

	EnterCriticalSection(&ConptyLock);

	ReplaceIndex = KEXCONPTY_ATTRIBUTE_TABLE_CAPACITY;

	for (Index = 0; Index < KEXCONPTY_ATTRIBUTE_TABLE_CAPACITY; ++Index) {
		if (ConptyAttributeTable[Index].AttributeList == AttributeList) {
			// Existing entry - overwrite it.
			ConptyAttributeTable[Index].PseudoConsole = PseudoConsole;
			LeaveCriticalSection(&ConptyLock);
			return;
		}

		if (ReplaceIndex == KEXCONPTY_ATTRIBUTE_TABLE_CAPACITY &&
			ConptyAttributeTable[Index].AttributeList == NULL) {
			ReplaceIndex = Index;
		}
	}

	if (ReplaceIndex == KEXCONPTY_ATTRIBUTE_TABLE_CAPACITY) {
		// Table is full. Recycle the oldest entry.
		ReplaceIndex = ConptyAttributeTableCount % KEXCONPTY_ATTRIBUTE_TABLE_CAPACITY;
	}

	ConptyAttributeTable[ReplaceIndex].AttributeList = AttributeList;
	ConptyAttributeTable[ReplaceIndex].PseudoConsole = PseudoConsole;

	ConptyAttributeTableCount++;

	LeaveCriticalSection(&ConptyLock);
}

//
// Find the pseudo console associated with an attribute list, if any.
// Returns NULL if the attribute list has no recorded pseudo console.
//
// The caller must hold ConptyLock.
//

STATIC HPCON ConptyLookupAttribute(
	IN	PPROC_THREAD_ATTRIBUTE_LIST	AttributeList)
{
	ULONG Index;

	ASSERT (AttributeList != NULL);

	for (Index = 0; Index < KEXCONPTY_ATTRIBUTE_TABLE_CAPACITY; ++Index) {
		if (ConptyAttributeTable[Index].AttributeList == AttributeList) {
			HPCON PseudoConsole;

			PseudoConsole = ConptyAttributeTable[Index].PseudoConsole;

			//
			// The HPCON may have been closed since it was recorded. If the
			// object is no longer valid, clean the table entry up.
			//

			if (!ConptyIsValidPseudoConsole(PseudoConsole)) {
				ConptyAttributeTable[Index].AttributeList = NULL;
				ConptyAttributeTable[Index].PseudoConsole = NULL;
				return NULL;
			}

			return PseudoConsole;
		}
	}

	return NULL;
}

//
// Remove all table entries referring to a pseudo console, e.g. because it
// was closed. (Entries referring to the same HPCON are dangerous: the
// memory could be reused by a new pseudo console object.)
//
// The caller must hold ConptyLock.
//

STATIC VOID ConptyUnregisterAttributes(
	IN	HPCON	PseudoConsole)
{
	ULONG Index;

	for (Index = 0; Index < KEXCONPTY_ATTRIBUTE_TABLE_CAPACITY; ++Index) {
		if (ConptyAttributeTable[Index].PseudoConsole == PseudoConsole) {
			ConptyAttributeTable[Index].AttributeList = NULL;
			ConptyAttributeTable[Index].PseudoConsole = NULL;
		}
	}
}

#pragma endregion

#pragma region String helpers (no CRT / no printf family)

//
// Append a string, a decimal number, or a pointer-sized hexadecimal number
// to a wide character buffer. Each function returns the new write position,
// or NULL if the buffer is too small. These exist so that we do not depend
// on the CRT (StringCchPrintf pulls in _vscwprintf) while building the agent
// command line.
//

STATIC PWSTR ConptyAppendString(
	IN OUT	PWSTR	Position,
	IN		PWSTR	BufferEnd,
	IN		PCWSTR	Text)
{
	while (*Text != L'\0') {
		if (Position >= BufferEnd) {
			return NULL;
		}

		*Position++ = *Text++;
	}

	return Position;
}

STATIC PWSTR ConptyAppendDecimal(
	IN OUT	PWSTR	Position,
	IN		PWSTR	BufferEnd,
	IN		ULONG	Value)
{
	WCHAR Digits[12];
	ULONG DigitCount;
	ULONG Index;

	if (Position >= BufferEnd) {
		return NULL;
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
		if (Position >= BufferEnd) {
			return NULL;
		}

		*Position++ = Digits[DigitCount - Index - 1];
	}

	return Position;
}

STATIC PWSTR ConptyAppendHexPointer(
	IN OUT	PWSTR	Position,
	IN		PWSTR	BufferEnd,
	IN		ULONG_PTR	Value)
{
	CONST PCWSTR HexDigits = L"0123456789abcdef";
	ULONG Index;

	Position = ConptyAppendString(Position, BufferEnd, L"0x");
	if (Position == NULL) {
		return NULL;
	}

	for (Index = 0; Index < sizeof(ULONG_PTR) * 2; ++Index) {
		ULONG Shift;

		if (Position >= BufferEnd) {
			return NULL;
		}

		Shift = (sizeof(ULONG_PTR) * 8) - 4 - (Index * 4);
		*Position++ = HexDigits[(Value >> Shift) & 0xF];
	}

	return Position;
}

#pragma endregion

#pragma region Pseudo console API

//
// Build the full path of the KexConPTY.exe agent executable, which is
// installed in the VxKex installation directory.
//

STATIC BOOLEAN ConptyGetAgentPath(
	OUT	PWSTR	AgentPath,
	IN	ULONG	AgentPathCch)
{
	HRESULT Result;

	ASSERT (AgentPath != NULL);
	ASSERT (AgentPathCch > 0);

	if (KexData->KexDir.Buffer == NULL) {
		return FALSE;
	}

	Result = StringCchCopyW(
		AgentPath,
		AgentPathCch,
		KexData->KexDir.Buffer);

	if (FAILED(Result)) {
		return FALSE;
	}

	Result = StringCchCatW(
		AgentPath,
		AgentPathCch,
		L"\\" KEXCONPTY_AGENT_NAME);

	return SUCCEEDED(Result);
}

KXBASEAPI HRESULT WINAPI CreatePseudoConsole(
	IN	COORD	Size,
	IN	HANDLE	InputHandle,
	IN	HANDLE	OutputHandle,
	IN	ULONG	Flags,
	IN OUT	PHPCON	PseudoConsole)
{
	HRESULT Result;
	PCONPTY_OBJECT Object;
	HANDLE DuplicatedInput;
	HANDLE DuplicatedOutput;
	HANDLE ControlRead;
	HANDLE ControlWrite;
	HANDLE ReadyEvent;
	WCHAR AgentPath[MAX_PATH];
	WCHAR CommandLine[512];
	PWSTR Position;
	PWSTR BufferEnd;
	STARTUPINFOEXW StartupInfoEx;
	SIZE_T AttributeListSize;
	LPPROC_THREAD_ATTRIBUTE_LIST AttributeList;
	HANDLE InheritedHandles[4];
	PROCESS_INFORMATION ProcessInfo;
	BOOL Success;

	//
	// Validate arguments in the same way the real implementation does.
	//

	if (PseudoConsole == NULL) {
		return E_INVALIDARG;
	}

	*PseudoConsole = NULL;

	if (Size.X == 0 || Size.Y == 0) {
		return E_INVALIDARG;
	}

	if ((InputHandle == NULL || InputHandle == INVALID_HANDLE_VALUE) &&
		(OutputHandle == NULL || OutputHandle == INVALID_HANDLE_VALUE)) {

		return E_INVALIDARG;
	}

	if (!ConptyIsEnabled()) {
		KexLogUnimplementedFunctionEvent();
		return E_NOTIMPL;
	}

	//
	// 0019: diagnostic instrumentation. Log the entry so that a crash
	// between this point and the "returning" log at the end can be
	// attributed correctly.
	//

	KexLogDebugEvent(
			L"CreatePseudoConsole: entry (size %u x %u, input handle %p, "
			L"output handle %p, flags 0x%lx)",
			(ULONG) Size.X,
			(ULONG) Size.Y,
			InputHandle,
			OutputHandle,
			Flags);

	//
	// Create the pseudo console object early so that cleanup is simple.
	//

	Object = (PCONPTY_OBJECT) HeapAlloc(
		GetProcessHeap(),
		HEAP_ZERO_MEMORY,
		sizeof(CONPTY_OBJECT));

	if (Object == NULL) {
		return E_OUTOFMEMORY;
	}

	Object->Magic = KEXCONPTY_OBJECT_MAGIC;
	Object->Size = Size;

	//
	// Duplicate the input and output handles so that (a) they are marked
	// inheritable for the agent process, and (b) we don't disturb the
	// caller's handles when the pseudo console is closed. This mirrors the
	// real CreatePseudoConsole, which duplicates both handles before
	// starting conhost.
	//

	Success = DuplicateHandle(
		NtCurrentProcess(),
		InputHandle,
		NtCurrentProcess(),
		&DuplicatedInput,
		0,
		TRUE,
		DUPLICATE_SAME_ACCESS);

	if (!Success) {
		Result = HRESULT_FROM_WIN32(GetLastError());
		goto CleanupFailure;
	}

	Success = DuplicateHandle(
		NtCurrentProcess(),
		OutputHandle,
		NtCurrentProcess(),
		&DuplicatedOutput,
		0,
		TRUE,
		DUPLICATE_SAME_ACCESS);

	if (!Success) {
		Result = HRESULT_FROM_WIN32(GetLastError());
		goto CleanupFailure;
	}

	//
	// Create the control pipe. We write control messages (resize, close)
	// into ControlWrite; the agent reads them from the inherited
	// ControlRead handle.
	//

	{
		SECURITY_ATTRIBUTES SecurityAttributes;

		SecurityAttributes.nLength = sizeof(SecurityAttributes);
		SecurityAttributes.lpSecurityDescriptor = NULL;
		SecurityAttributes.bInheritHandle = FALSE;

		Success = CreatePipe(
			&ControlRead,
			&ControlWrite,
			&SecurityAttributes,
			0);

		if (!Success) {
			Result = HRESULT_FROM_WIN32(GetLastError());
			goto CleanupFailure;
		}

		Success = SetHandleInformation(
			ControlRead,
			HANDLE_FLAG_INHERIT,
			HANDLE_FLAG_INHERIT);

		if (!Success) {
			Result = HRESULT_FROM_WIN32(GetLastError());
			goto CleanupFailure;
		}
	}

	//
	// Create the ready event, used by the agent to signal that it has
	// finished initializing (allocating and resizing) its console. The
	// event must be inheritable so that the agent can set it.
	//

	{
		SECURITY_ATTRIBUTES SecurityAttributes;

		SecurityAttributes.nLength = sizeof(SecurityAttributes);
		SecurityAttributes.lpSecurityDescriptor = NULL;
		SecurityAttributes.bInheritHandle = TRUE;

		ReadyEvent = CreateEventW(
			&SecurityAttributes,
			TRUE,   // manual reset
			FALSE,  // non-signaled
			NULL);

		if (ReadyEvent == NULL) {
			Result = HRESULT_FROM_WIN32(GetLastError());
			goto CleanupFailure;
		}
	}

	//
	// Build the agent command line. The control pipe and ready event handle
	// values are passed on the command line; this is the same technique used
	// by Microsoft's winconpty.dll, which passes the signal pipe handle to
	// conhost.exe as "--signal 0x%tx". Inherited handles have the same value
	// in the child process as in the parent process.
	//

	if (!ConptyGetAgentPath(AgentPath, ARRAYSIZE(AgentPath))) {
		Result = HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
		goto CleanupFailure;
	}

	Position = CommandLine;
	BufferEnd = CommandLine + ARRAYSIZE(CommandLine);

	Position = ConptyAppendString(Position, BufferEnd, L"\"");
	Position = ConptyAppendString(Position, BufferEnd, AgentPath);
	Position = ConptyAppendString(Position, BufferEnd, L"\" ");

	Position = ConptyAppendString(Position, BufferEnd, KEXCONPTY_WIDTH_OPTION L" ");
	Position = ConptyAppendDecimal(Position, BufferEnd, (ULONG) (USHORT) Size.X);
	Position = ConptyAppendString(Position, BufferEnd, L" ");

	Position = ConptyAppendString(Position, BufferEnd, KEXCONPTY_HEIGHT_OPTION L" ");
	Position = ConptyAppendDecimal(Position, BufferEnd, (ULONG) (USHORT) Size.Y);
	Position = ConptyAppendString(Position, BufferEnd, L" ");

	Position = ConptyAppendString(Position, BufferEnd, KEXCONPTY_CONTROL_OPTION L" ");
	Position = ConptyAppendHexPointer(Position, BufferEnd, (ULONG_PTR) ControlRead);
	Position = ConptyAppendString(Position, BufferEnd, L" ");

	Position = ConptyAppendString(Position, BufferEnd, KEXCONPTY_READYEVENT_OPTION L" ");
	Position = ConptyAppendHexPointer(Position, BufferEnd, (ULONG_PTR) ReadyEvent);

	if (Flags & PSEUDOCONSOLE_INHERIT_CURSOR) {
		Position = ConptyAppendString(Position, BufferEnd, L" ");
		Position = ConptyAppendString(Position, BufferEnd, KEXCONPTY_INHERITCURSOR_OPTION);
	}

	if (Position == NULL || Position >= BufferEnd) {
		Result = E_UNEXPECTED;
		goto CleanupFailure;
	}

	*Position = L'\0';

	//
	// Create the agent process. The agent is a console subsystem program
	// started with CREATE_NO_WINDOW, so it owns a genuine Windows console
	// which has no window. Its standard handles are the duplicated ends of
	// the caller's pipes, and the control pipe read end and the ready event
	// are inherited via the handle list.
	//
	// NOTE: the real CreateProcessW is called here, not our interceptor -
	// KxBase's own imports of kernel32 are not redirected, so the direct
	// call goes to the real kernel32.
	//

	RtlZeroMemory(&StartupInfoEx, sizeof(StartupInfoEx));
	StartupInfoEx.StartupInfo.cb = sizeof(STARTUPINFOEXW);
	StartupInfoEx.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	StartupInfoEx.StartupInfo.hStdInput = DuplicatedInput;
	StartupInfoEx.StartupInfo.hStdOutput = DuplicatedOutput;
	StartupInfoEx.StartupInfo.hStdError = DuplicatedOutput;

	AttributeListSize = 0;
	InitializeProcThreadAttributeList(NULL, 1, 0, &AttributeListSize);

	AttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST) HeapAlloc(
		GetProcessHeap(),
		HEAP_ZERO_MEMORY,
		AttributeListSize);

	if (AttributeList == NULL) {
		Result = E_OUTOFMEMORY;
		goto CleanupFailure;
	}

	Success = InitializeProcThreadAttributeList(
		AttributeList,
		1,
		0,
		&AttributeListSize);

	if (!Success) {
		Result = HRESULT_FROM_WIN32(GetLastError());
		goto CleanupFailure;
	}

	InheritedHandles[0] = DuplicatedInput;
	InheritedHandles[1] = DuplicatedOutput;
	InheritedHandles[2] = ControlRead;
	InheritedHandles[3] = ReadyEvent;

	Success = UpdateProcThreadAttribute(
		AttributeList,
		0,
		PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
		InheritedHandles,
		sizeof(InheritedHandles),
		NULL,
		NULL);

	if (!Success) {
		Result = HRESULT_FROM_WIN32(GetLastError());
		DeleteProcThreadAttributeList(AttributeList);
		goto CleanupFailure;
	}

	StartupInfoEx.lpAttributeList = AttributeList;

	RtlZeroMemory(&ProcessInfo, sizeof(ProcessInfo));

	Success = CreateProcessW(
		AgentPath,
		CommandLine,
		NULL,
		NULL,
		TRUE,
		CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT |
		CREATE_DEFAULT_ERROR_MODE,
		NULL,
		NULL,
		&StartupInfoEx.StartupInfo,
		&ProcessInfo);

	DeleteProcThreadAttributeList(AttributeList);
	HeapFree(GetProcessHeap(), 0, AttributeList);

	if (!Success) {
		KexLogWarningEvent(
			L"Failed to start the ConPTY agent (%s): error %lu",
			AgentPath,
			GetLastError());

		Result = HRESULT_FROM_WIN32(GetLastError());
		goto CleanupFailure;
	}

	//
	// Wait for the agent to finish initializing its console before handing
	// the pseudo console back to the caller. This is important because the
	// caller will immediately spawn the client process, which must be
	// attached to an already correctly-sized console.
	//

	{
		DWORD WaitResult;

		WaitResult = WaitForSingleObject(
			ReadyEvent,
			KEXCONPTY_STARTUP_TIMEOUT_MS);

		if (WaitResult != WAIT_OBJECT_0) {
			KexLogWarningEvent(
				L"The ConPTY agent did not signal readiness within %lu ms. "
				L"Wait result: %lu",
				KEXCONPTY_STARTUP_TIMEOUT_MS,
				WaitResult);

			TerminateProcess(ProcessInfo.hProcess, STATUS_UNSUCCESSFUL);

			if (WaitResult == WAIT_TIMEOUT) {
				Result = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
			} else {
				Result = E_FAIL;
			}

			goto CleanupFailure;
		}

			KexLogDebugEvent(
					L"CreatePseudoConsole: the ConPTY agent (PID %lu) signaled "
					L"readiness; handing the pseudo console to the caller",
					ProcessInfo.dwProcessId);
	}

	Object->AgentPid = ProcessInfo.dwProcessId;
	Object->AgentProcess = ProcessInfo.hProcess;
	Object->ControlWrite = ControlWrite;
	SafeClose(ProcessInfo.hThread);

	//
	// The duplicated pipe ends and the ready event are no longer needed in
	// this process. The agent keeps its own inherited copies alive.
	// The control pipe read end belongs exclusively to the agent.
	//

	SafeClose(DuplicatedInput);
	SafeClose(DuplicatedOutput);
	SafeClose(ControlRead);
	SafeClose(ReadyEvent);

	*PseudoConsole = (HPCON) Object;

	KexLogDebugEvent(
		L"Created pseudo console %p (size %u x %u), agent PID %lu",
		Object,
		(ULONG) Size.X,
		(ULONG) Size.Y,
		Object->AgentPid);

	//
	// 0019: diagnostic instrumentation. This is the very last statement
	// before the function returns to the caller. If the debug log ends
	// with the "Created pseudo console" line but not with this one, the
	// process died inside this function's epilogue (e.g. a /GS stack
	// cookie check) and not in the caller.
	//

	KexLogDebugEvent(L"CreatePseudoConsole: returning S_OK to the caller");

	return S_OK;

CleanupFailure:

	SafeClose(ProcessInfo.hProcess);
	SafeClose(ProcessInfo.hThread);
	SafeClose(DuplicatedInput);
	SafeClose(DuplicatedOutput);
	SafeClose(ControlRead);
	SafeClose(ControlWrite);
	SafeClose(ReadyEvent);
	HeapFree(GetProcessHeap(), 0, Object);

	return Result;
}

KXBASEAPI HRESULT WINAPI ResizePseudoConsole(
	IN	HPCON	PseudoConsole,
	IN	COORD	Size)
{
	PCONPTY_OBJECT Object;
	KEXCONPTY_CONTROL_MESSAGE Message;
	ULONG BytesWritten;
	BOOL Success;

	if (!ConptyIsValidPseudoConsole(PseudoConsole)) {
		return E_INVALIDARG;
	}

	if (Size.X < 0 || Size.Y < 0) {
		return E_INVALIDARG;
	}

	Object = (PCONPTY_OBJECT) PseudoConsole;

	//
	// The sizes are USHORTs, so the cast is safe.
	//

	Message.Code = KEXCONPTY_SIGNAL_RESIZE_WINDOW;
	Message.Width = (USHORT) Size.X;
	Message.Height = (USHORT) Size.Y;
	Message.Spare = 0;

	//
	// 0020: on Windows 7, WriteFile dereferences lpNumberOfBytesWritten
	// even when the operation is synchronous (lpOverlapped == NULL), so
	// passing NULL for both parameters is an access violation there (the
	// same Win7 quirk that Ext_DeviceIoControl / Ext_WriteFile in file.c
	// work around for applications). This internal call binds directly
	// to the real kernel32 WriteFile - Ext_WriteFile never sees it - so a
	// real variable must be supplied here. (This was the access violation
	// that killed the terminal application on every resize / close:
	// WRITE to a NULL byte-count pointer inside KERNELBASE.)
	//

	Success = WriteFile(
		Object->ControlWrite,
		&Message,
		KEXCONPTY_CONTROL_MESSAGE_CB,
		&BytesWritten,
		NULL);

	if (Success) {
		Object->Size = Size;
		return S_OK;
	} else {
		return HRESULT_FROM_WIN32(GetLastError());
	}
}

KXBASEAPI VOID WINAPI ClosePseudoConsole(
	IN	HPCON	PseudoConsole)
{
	PCONPTY_OBJECT Object;

	if (!ConptyIsValidPseudoConsole(PseudoConsole)) {
		return;
	}

	Object = (PCONPTY_OBJECT) PseudoConsole;

	//
	// Ask the agent to shut down. Like the real ClosePseudoConsole, we do
	// not wait for the console host (here, the agent) to exit; the agent
	// also makes a best effort to send a Ctrl-C event to the remaining
	// client processes, mirroring what happens when a real console window
	// is closed.
	//

	{
		KEXCONPTY_CONTROL_MESSAGE Message;
		ULONG BytesWritten;

		Message.Code = KEXCONPTY_SIGNAL_CLOSE;
		Message.Width = 0;
		Message.Height = 0;
		Message.Spare = 0;

		//
		// 0020: see the comment in ResizePseudoConsole - WriteFile on
		// Windows 7 dereferences lpNumberOfBytesWritten when the write is
		// synchronous, so NULL is not allowed here either.
		//

		WriteFile(
			Object->ControlWrite,
			&Message,
			KEXCONPTY_CONTROL_MESSAGE_CB,
			&BytesWritten,
			NULL);
	}

	EnterCriticalSection(&ConptyLock);
	ConptyUnregisterAttributes(PseudoConsole);
	LeaveCriticalSection(&ConptyLock);

	SafeClose(Object->ControlWrite);
	SafeClose(Object->AgentProcess);

	HeapFree(GetProcessHeap(), 0, Object);
}

#pragma endregion

#pragma region Process creation interception

//
// Attach the current process to the agent's console, create the child
// process, and restore the previous console attachment. Because console
// (dis)attachment is per-process, this whole sequence must be serialized
// against every other process creation in this process; Ext_CreateProcess
// takes ConptyLock for this reason.
//
// The child process inherits the agent's console because it is created by
// a process which is (temporarily) attached to it, and because all console
// window creation flags have been cleared.
//

STATIC BOOL ConptySpawnClientProcess(
	IN		HPCON			PseudoConsole,
	IN		PCWSTR			ApplicationName,
	IN		PWSTR			CommandLine,
	IN		LPSECURITY_ATTRIBUTES	ProcessAttributes,
	IN		LPSECURITY_ATTRIBUTES	ThreadAttributes,
	IN		BOOL			InheritHandles,
	IN OUT	ULONG			CreationFlags,
	IN		LPVOID			Environment,
	IN		LPCWSTR			CurrentDirectory,
	IN		LPSTARTUPINFOW		StartupInfo,
	OUT	LPPROCESS_INFORMATION	ProcessInformation)
{
	PCONPTY_OBJECT Object;
	BOOL HadConsole;
	BOOL RestoreConsole;
	ULONG RestoreConsolePid;
	ULONG ConsolePids[64];
	ULONG ConsolePidCount;
	ULONG Index;
	BOOL Success;
	DWORD CreateProcessError;

	Object = (PCONPTY_OBJECT) PseudoConsole;

	//
	// If the caller is currently attached to a console (e.g. the terminal
	// application was started from cmd.exe), remember which console it was
	// attached to so that we can re-attach afterwards. GetConsoleProcessList
	// gives us the PIDs of every process attached to the current console;
	// any PID other than ours will do.
	//

	HadConsole = IsConsoleAttached();
	RestoreConsole = FALSE;
	RestoreConsolePid = 0;

	//
	// 0019: diagnostic instrumentation.
	//

	KexLogDebugEvent(
			L"ConptySpawnClientProcess: entry; will attach this process to "
			L"the agent console (agent PID %lu), currently has a console: %u",
			Object->AgentPid,
			HadConsole);

	if (HadConsole) {
		ConsolePidCount = GetConsoleProcessList(
			ConsolePids,
			ARRAYSIZE(ConsolePids));

		if (ConsolePidCount > 0 && ConsolePidCount <= ARRAYSIZE(ConsolePids)) {
			for (Index = 0; Index < ConsolePidCount; ++Index) {
				if (ConsolePids[Index] != GetCurrentProcessId()) {
					RestoreConsole = TRUE;
					RestoreConsolePid = ConsolePids[Index];
					break;
				}
			}
		}
	}

	//
	// Attach to the pseudo console's console.
	//

	if (HadConsole) {
		FreeConsole();
	}

	Success = AttachConsole(Object->AgentPid);

	if (!Success) {
		DWORD AttachError;

		AttachError = GetLastError();

		KexLogWarningEvent(
			L"Failed to attach to the ConPTY agent's console (PID %lu): error %lu",
			Object->AgentPid,
			AttachError);

		//
		// Try to get the caller back onto its original console, then fail
		// the process creation.
		//

		if (RestoreConsole) {
			AttachConsole(RestoreConsolePid);
		}

		SetLastError(AttachError);
		return FALSE;
	}

	//
	// Clear all flags which would cause the child process to get a new
	// console rather than inheriting the agent's console.
	//

	CreationFlags &= ~(ULONG) (DETACHED_PROCESS | CREATE_NEW_CONSOLE |
		CREATE_NO_WINDOW);

	//
	// 0019: diagnostic instrumentation.
	//

	KexLogDebugEvent(
			L"ConptySpawnClientProcess: attached to the agent console; "
			L"spawning the client process");

	//
	// 0022: the pseudo console client std handle fixup.
	//
	// Terminal front ends (alacritty - the terminal backend Zed embeds -
	// Windows Terminal, node-pty) set STARTF_USESTDHANDLES and leave all
	// three std handles NULL, so that the client process inherits no
	// handles from the terminal process. On Windows 10 the pseudo console
	// machinery (conhost, driven by the PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
	// attribute) installs the pseudo console's std devices over those nulls
	// while the client initializes its console. Windows 7 has no such
	// machinery, so the client simply comes up with no stdin/stdout/stderr
	// at all - and a console application built on the .NET Console class
	// dies at startup: PowerShell 5.1 crashes with a fatal error inside
	// System.Management.Automation (WER event CLR20r3), which is what
	// killed the Zed terminal panel shells after 0021 fixed Zed.exe
	// itself.
	//
	// Emulate the Windows 10 behavior: when the client is created with
	// STARTF_USESTDHANDLES but every std handle is NULL (or
	// INVALID_HANDLE_VALUE), clear the flag in the local copy of the
	// STARTUPINFO passed to the real CreateProcessW. The client is
	// attached to this console - the agent's - during the dance above, so
	// its ordinary console initialization installs fresh
	// stdin/stdout/stderr handles for the pseudo console, exactly like the
	// child of any Windows 7 console application. A caller which passes
	// real handles (deliberate redirection) is not touched.
	//

	{
		STARTUPINFOEXW LocalStartupInfoEx;
		ULONG StartupInfoCopyCb;

		StartupInfoCopyCb = StartupInfo->cb;

		if (StartupInfoCopyCb > sizeof(STARTUPINFOEXW)) {
			StartupInfoCopyCb = sizeof(STARTUPINFOEXW);
		}

		CopyMemory(
			&LocalStartupInfoEx,
			StartupInfo,
			StartupInfoCopyCb);

		if ((LocalStartupInfoEx.StartupInfo.dwFlags & STARTF_USESTDHANDLES) &&
			(LocalStartupInfoEx.StartupInfo.hStdInput == NULL ||
				LocalStartupInfoEx.StartupInfo.hStdInput == INVALID_HANDLE_VALUE) &&
			(LocalStartupInfoEx.StartupInfo.hStdOutput == NULL ||
				LocalStartupInfoEx.StartupInfo.hStdOutput == INVALID_HANDLE_VALUE) &&
			(LocalStartupInfoEx.StartupInfo.hStdError == NULL ||
				LocalStartupInfoEx.StartupInfo.hStdError == INVALID_HANDLE_VALUE)) {

			KexLogDebugEvent(
						L"ConptySpawnClientProcess: client requested "
						L"STARTF_USESTDHANDLES with null handles; clearing the "
						L"flag so the client's console supplies std handles");

			LocalStartupInfoEx.StartupInfo.dwFlags &= ~(DWORD) STARTF_USESTDHANDLES;
		}

		Success = CreateProcessW(
			ApplicationName,
			CommandLine,
			ProcessAttributes,
			ThreadAttributes,
			InheritHandles,
			CreationFlags,
			Environment,
			CurrentDirectory,
			&LocalStartupInfoEx.StartupInfo,
			ProcessInformation);
	}

	CreateProcessError = GetLastError();

	//
	// 0019: diagnostic instrumentation.
	//

	KexLogDebugEvent(
			L"ConptySpawnClientProcess: CreateProcessW returned %u, "
			L"last error %lu; restoring console attachment",
			Success,
			CreateProcessError);

	//
	// Restore the caller's console attachment.
	//

	FreeConsole();

	if (RestoreConsole) {
		if (!AttachConsole(RestoreConsolePid)) {
			KexLogWarningEvent(
				L"Failed to restore console attachment (PID %lu): error %lu",
				RestoreConsolePid,
				GetLastError());
		}
	}

	SetLastError(CreateProcessError);
	return Success;
}

//
// Common worker for Ext_CreateProcessA and Ext_CreateProcessW. Returns TRUE
// and sets *SpawnedWithPseudoConsole if a pseudo console attribute was found
// (whether or not the process creation succeeded).
//

STATIC BOOL ConptyCreateProcessWorker(
	IN		PCWSTR				ApplicationName,
	IN		PWSTR				CommandLine,
	IN		LPSECURITY_ATTRIBUTES		ProcessAttributes,
	IN		LPSECURITY_ATTRIBUTES		ThreadAttributes,
	IN		BOOL				InheritHandles,
	IN		ULONG				CreationFlags,
	IN		LPVOID				Environment,
	IN		LPCWSTR				CurrentDirectory,
	IN		LPSTARTUPINFOW		StartupInfo,
	OUT	LPPROCESS_INFORMATION		ProcessInformation,
	OUT	PBOOL				SpawnedWithPseudoConsole)
{
	HPCON PseudoConsole;
	BOOL Success;

	*SpawnedWithPseudoConsole = FALSE;
	PseudoConsole = NULL;

	//
	// Fast path: if this isn't an extended STARTUPINFO, or the attribute
	// list doesn't have a recorded pseudo console, just forward the call to
	// the real CreateProcessW.
	//
	// Every CreateProcess call passes through ConptyLock so that the
	// console attachment dance performed for pseudo console clients cannot
	// race a plain process creation on another thread (during the dance,
	// this process is attached to the agent's console; a plain child
	// process creation on another thread would otherwise inherit the agent's
	// console too!).
	//

	EnterCriticalSection(&ConptyLock);

	if ((CreationFlags & EXTENDED_STARTUPINFO_PRESENT) &&
		StartupInfo != NULL &&
		StartupInfo->cb >= sizeof(STARTUPINFOEXW)) {

		LPPROC_THREAD_ATTRIBUTE_LIST AttributeList;

		AttributeList = ((LPSTARTUPINFOEXW) StartupInfo)->lpAttributeList;

		if (AttributeList != NULL) {
			PseudoConsole = ConptyLookupAttribute(AttributeList);
		} else {
			PseudoConsole = NULL;
		}

			//
			// 0019: diagnostic instrumentation. Log the attribute list we
			// looked up and what the shadow table returned for it, so that a
			// mismatch between the list UpdateProcThreadAttribute saw and the
			// list CreateProcess sees is visible in the log.
			//

			KexLogDebugEvent(
					L"Ext_CreateProcess: extended startup info present; "
					L"attribute list %p, shadow lookup result %p",
					AttributeList,
					PseudoConsole);

		if (PseudoConsole != NULL && ConptyIsEnabled()) {
			*SpawnedWithPseudoConsole = TRUE;

			Success = ConptySpawnClientProcess(
				PseudoConsole,
				ApplicationName,
				CommandLine,
				ProcessAttributes,
				ThreadAttributes,
				InheritHandles,
				CreationFlags,
				Environment,
				CurrentDirectory,
				StartupInfo,
				ProcessInformation);

			LeaveCriticalSection(&ConptyLock);
			return Success;
		}
	}

	Success = CreateProcessW(
		ApplicationName,
		CommandLine,
		ProcessAttributes,
		ThreadAttributes,
		InheritHandles,
		CreationFlags,
		Environment,
		CurrentDirectory,
		StartupInfo,
		ProcessInformation);

	if (Success &&
		(CreationFlags & EXTENDED_STARTUPINFO_PRESENT) &&
		StartupInfo != NULL &&
		StartupInfo->cb >= sizeof(STARTUPINFOEXW) &&
		((LPSTARTUPINFOEXW) StartupInfo)->lpAttributeList != NULL) {

		//
		// 0034: assign the child to the jobs recorded in the JOB_LIST
		// shadow table (joblist.c), emulating the Windows 10
		// PROC_THREAD_ATTRIBUTE_JOB_LIST attribute.
		//

		KexJobAssignJobsToCreatedProcess(
			((LPSTARTUPINFOEXW) StartupInfo)->lpAttributeList,
			ProcessInformation->hProcess);
	}

	LeaveCriticalSection(&ConptyLock);
	return Success;
}

KXBASEAPI BOOL WINAPI Ext_CreateProcessW(
	IN		PCWSTR				ApplicationName,
	IN OUT	PWSTR				CommandLine,
	IN		LPSECURITY_ATTRIBUTES		ProcessAttributes,
	IN		LPSECURITY_ATTRIBUTES		ThreadAttributes,
	IN		BOOL				InheritHandles,
	IN		ULONG				CreationFlags,
	IN		LPVOID				Environment,
	IN		LPCWSTR				CurrentDirectory,
	IN		LPSTARTUPINFOW		StartupInfo,
	OUT	LPPROCESS_INFORMATION		ProcessInformation)
{
	BOOL Success;
	BOOL SpawnedWithPseudoConsole;

	//
	// 0019: diagnostic instrumentation. Entry log, emitted before any real
	// work, so a crash inside the console attachment dance or inside the
	// real CreateProcessW is distinguishable from a crash before this
	// function was ever entered.
	//

	KexLogDebugEvent(
			L"Ext_CreateProcessW: entry (flags 0x%lx, cb %lu, inherit %u)",
			CreationFlags,
			StartupInfo != NULL ? StartupInfo->cb : 0,
			InheritHandles);

	Success = ConptyCreateProcessWorker(
		ApplicationName,
		CommandLine,
		ProcessAttributes,
		ThreadAttributes,
		InheritHandles,
		CreationFlags,
		Environment,
		CurrentDirectory,
		StartupInfo,
		ProcessInformation,
		&SpawnedWithPseudoConsole);

	if (SpawnedWithPseudoConsole) {
		KexLogDebugEvent(
			L"Created a ConPTY client process '%s' (PID %lu)",
			CommandLine ? CommandLine : (ApplicationName ? ApplicationName : L"?"),
			Success ? ProcessInformation->dwProcessId : 0);
	}

	return Success;
}

KXBASEAPI BOOL WINAPI Ext_CreateProcessA(
	IN		PCSTR				ApplicationName,
	IN OUT	PSTR				CommandLine,
	IN		LPSECURITY_ATTRIBUTES		ProcessAttributes,
	IN		LPSECURITY_ATTRIBUTES		ThreadAttributes,
	IN		BOOL				InheritHandles,
	IN		ULONG				CreationFlags,
	IN		LPVOID				Environment,
	IN		PCSTR				CurrentDirectory,
	IN		LPSTARTUPINFOA		StartupInfo,
	OUT	LPPROCESS_INFORMATION		ProcessInformation)
{
	WCHAR ApplicationNameW[MAX_PATH];
	WCHAR CurrentDirectoryW[MAX_PATH];
	PWSTR CommandLineW;
	LPVOID EnvironmentW;

	//
	// The startup info is stored in a STARTUPINFOEXW buffer, not a plain
	// STARTUPINFOW, because the extended (EXTENDED_STARTUPINFO_PRESENT)
	// path stores the attribute list pointer in the extra member. Writing
	// it through a cast into a plain STARTUPINFOW would smash the stack
	// (detected by the compiler as C4789 in Debug builds).
	//

	STARTUPINFOEXW StartupInfoExW;
	LPSTARTUPINFOW StartupInfoW;
	BOOL Success;
	BOOL SpawnedWithPseudoConsole;

	//
	// The ANSI variant of CreateProcess also supports the
	// EXTENDED_STARTUPINFO_PRESENT / STARTUPINFOEX path, so we convert
	// everything to wide characters and call the worker.
	//
	// Note on the environment: an ANSI environment block is converted to a
	// Unicode environment block, and CREATE_UNICODE_ENVIRONMENT is set.
	//

	EnvironmentW = NULL;
	StartupInfoW = &StartupInfoExW.StartupInfo;
	StartupInfoW->cb = 0;

	if (ApplicationName != NULL) {
		if (MultiByteToWideChar(
			CP_ACP, 0,
			ApplicationName, -1,
			ApplicationNameW, ARRAYSIZE(ApplicationNameW)) == 0) {

			SetLastError(ERROR_FILENAME_EXCED_RANGE);
			return FALSE;
		}
	}

	if (CurrentDirectory != NULL) {
		if (MultiByteToWideChar(
			CP_ACP, 0,
			CurrentDirectory, -1,
			CurrentDirectoryW, ARRAYSIZE(CurrentDirectoryW)) == 0) {

			SetLastError(ERROR_FILENAME_EXCED_RANGE);
			return FALSE;
		}
	}

	CommandLineW = NULL;

	if (CommandLine != NULL) {
		ULONG CommandLineCch;

		CommandLineCch = (ULONG) lstrlenA(CommandLine) + 1;
		CommandLineW = (PWSTR) HeapAlloc(
			GetProcessHeap(),
			0,
			CommandLineCch * sizeof(WCHAR));

		if (CommandLineW == NULL) {
			SetLastError(ERROR_NOT_ENOUGH_MEMORY);
			return FALSE;
		}

		if (MultiByteToWideChar(
			CP_ACP, 0,
			CommandLine, -1,
			CommandLineW, CommandLineCch) == 0) {

			HeapFree(GetProcessHeap(), 0, CommandLineW);
			SetLastError(ERROR_INVALID_PARAMETER);
			return FALSE;
		}
	}

	if (Environment != NULL && (CreationFlags & CREATE_UNICODE_ENVIRONMENT) == 0) {
		//
		// Walk the ANSI environment block and build a Unicode one.
		//

		PCSTR Source;
		ULONG UnicodeCch;

		Source = (PCSTR) Environment;

		//
		// Count the total number of ANSI characters. A wide conversion never
		// expands an entry, so the ANSI character count is a safe bound.
		//

		UnicodeCch = 2; // final NUL of the block, plus slack
		Source = (PCSTR) Environment;

		while (*Source != '\0') {
			ULONG EntryCch;

			EntryCch = (ULONG) lstrlenA(Source) + 1;
			UnicodeCch += EntryCch;
			Source += EntryCch;
		}

		UnicodeCch += 8; // safety margin

		EnvironmentW = HeapAlloc(
			GetProcessHeap(),
			HEAP_ZERO_MEMORY,
			UnicodeCch * sizeof(WCHAR));

		if (EnvironmentW == NULL) {
			if (CommandLineW != NULL) {
				HeapFree(GetProcessHeap(), 0, CommandLineW);
			}

			SetLastError(ERROR_NOT_ENOUGH_MEMORY);
			return FALSE;
		}

		{
			PWSTR Destination;

			Destination = (PWSTR) EnvironmentW;
			Source = (PCSTR) Environment;

			while (*Source != '\0') {
				ULONG EntryCch;

				EntryCch = (ULONG) lstrlenA(Source) + 1;

				if (MultiByteToWideChar(
					CP_ACP, 0,
					Source, EntryCch,
					Destination, UnicodeCch - (ULONG) (Destination - (PWSTR) EnvironmentW)) == 0) {

					HeapFree(GetProcessHeap(), 0, EnvironmentW);
					if (CommandLineW != NULL) {
						HeapFree(GetProcessHeap(), 0, CommandLineW);
					}

					SetLastError(ERROR_INVALID_PARAMETER);
					return FALSE;
				}

				Destination += EntryCch;
				Source += EntryCch;
			}

			*Destination = L'\0'; // final terminating NUL
		}

		CreationFlags |= CREATE_UNICODE_ENVIRONMENT;
	} else {
		EnvironmentW = Environment;
	}

	//
	// Convert the STARTUPINFO (either plain or extended).
	//

	RtlZeroMemory(&StartupInfoExW, sizeof(StartupInfoExW));

	if (StartupInfo != NULL && StartupInfo->cb >= sizeof(STARTUPINFOEXA)) {
		StartupInfoExW.StartupInfo.cb = sizeof(STARTUPINFOEXW);

		//
		// The A and W layouts are identical except for the string fields,
		// which we cannot convert meaningfully here. STARTUPINFOEX is used
		// for the attribute list pointer only, so a straight copy is fine.
		//

		RtlCopyMemory(
			&StartupInfoExW.StartupInfo,
			StartupInfo,
			sizeof(STARTUPINFOW));

		StartupInfoExW.lpAttributeList =
			((LPSTARTUPINFOEXA) StartupInfo)->lpAttributeList;
	} else if (StartupInfo != NULL) {
		RtlCopyMemory(&StartupInfoExW.StartupInfo, StartupInfo, sizeof(STARTUPINFOW));
		StartupInfoExW.StartupInfo.cb = sizeof(STARTUPINFOW);
	}

	Success = ConptyCreateProcessWorker(
		ApplicationName ? ApplicationNameW : NULL,
		CommandLineW,
		ProcessAttributes,
		ThreadAttributes,
		InheritHandles,
		CreationFlags,
		EnvironmentW,
		CurrentDirectory ? CurrentDirectoryW : NULL,
		StartupInfo != NULL ? StartupInfoW : NULL,
		ProcessInformation,
		&SpawnedWithPseudoConsole);

	if (SpawnedWithPseudoConsole && Success) {
		KexLogDebugEvent(
			L"Created a ConPTY client process (PID %lu)",
			ProcessInformation->dwProcessId);
	}

	if (CommandLineW != NULL) {
		HeapFree(GetProcessHeap(), 0, CommandLineW);
	}

	if (EnvironmentW != NULL && EnvironmentW != Environment) {
		HeapFree(GetProcessHeap(), 0, EnvironmentW);
	}

	return Success;
}

#pragma endregion
