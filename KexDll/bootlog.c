///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     bootlog.c
//
// Abstract:
//
//     0046: Sandbox-safe bootstrap trace file. The GPU child of Chrome 110
//     x32 still dies with 0xC0000005 / 0xC00000FD before a single vxl byte
//     is written, and crashpad never captures it either (its own handler
//     starts too late). This module writes a plain-ASCII trace file under
//     %LOCALAPPDATA%\VxKex\Bootstrap\kexboot-<pid>.txt using ONLY raw
//     syscalls (KexNtCreateFile / KexNtWriteFile, never the ntdll exports
//     the Chromium sandbox may have hot-patched) and no other loader or
//     mapping machinery, so it works even in the earliest seconds of DllMain
//     inside the sandboxed child. Every DllMain stage appends one line; if
//     the child dies mid-initialization, the last line in the file is the
//     last thing it ever did.
//
//     0047: compile fix for the 0046 CI build - two errors the VS2010
//     compiler flagged. (1) the KexNtWriteFile buffer argument was cast
//     to PCVOID while the prototype takes PVOID, and with /WX the C4090
//     'different const qualifiers' warning was fatal; now a plain
//     (PVOID) cast like every other call site. (2) RtlStringCchPrintfA
//     does not exist in this project's headers for a DLL target (only
//     NtStrSafe.h defines it, and that header is only included for
//     KEX_TARGET_TYPE_SYS), so it compiled as undeclared (C4013, also
//     fatal); the status suffix is now formatted by hand from a static
//     hex-digit table. Version 2411.
//
//     0048: location + gating, per the user's tests of 2411. The trace
//     files are now written into KexData->LogDir - the SAME directory the
//     .vxl debug logs go to (the GUI-changeable one) - as <pid>.txt, no
//     Bootstrap subdirectory, no kexboot- prefix, so the traces sit next
//     to their vxl files and follow the GUI's log directory. And the
//     whole mechanism is now gated on KEXDATA_FLAG_ENABLE_LOGGING: no
//     trace files at all unless logging is enabled in VxKex. Version
//     2412.
//
//     0059: the files were never created, and the reason is a bug in the
//     0048 open routine: it set KexpBootLogAttempted BEFORE checking
//     whether the config was available, and the first trace
//     ("DllMain entry" in dllmain.c) always runs BEFORE
//     KexDataInitialize - so the one-shot flag latched while KexData was
//     still NULL, the open returned early, and no later stage ever tried
//     again. The latch now happens only after the config check; the
//     pre-config stages are buffered and flushed into the file when it
//     opens (so the trace starts at the true first line of DllMain, not
//     after it), and the file is named kexboot-<pid>.txt - the 0046
//     naming scheme - instead of a bare <pid>.txt, so the traces stand
//     out next to the .vxl logs. Version 2423.
//
//     0061: the banner version now comes from vautogen (KEX_VERSION_STR,
//     via NEED_VERSION_DEFS) instead of a hardcoded string, so it always
//     matches the build.
//
//     0064: the file name is finally assembled correctly. Since 0046 the
//     PID was converted with RtlIntegerToUnicodeString called on the
//     same UNICODE_STRING that already held the directory and prefix -
//     but that routine writes at the START of the buffer, clobbering
//     everything, so the file was created as a relative <pid>.txt in
//     the current directory (the user saw exactly that from 0046
//     through 0063). The conversion now goes through the
//     KexRtlAdvanceUnicodeString/KexRtlRetreatUnicodeString idiom
//     logging.c uses, and MaximumLength is in bytes.
//
// Author:
//
//     badrelmers (27-Dec-2026)
//
// Environment:
//
//     Any.
//
///////////////////////////////////////////////////////////////////////////////

//
// 0061: KEX_VERSION_STR (vautogen) is used for the banner below; see
// KexVer.h for why this define must come before any includes.
//

#define NEED_VERSION_DEFS

#include "buildcfg.h"
#include "kexdllp.h"

//
// The bootstrap file is opened on the first KexpBootTrace call and kept
// open until process exit. All calls happen from DllMain on the loader-lock
// thread, so no additional synchronization is needed; KexpBootLogAttempted
// makes the open strictly single-shot so a failed open never re-enters.
//

STATIC HANDLE KexpBootLogFileHandle;
STATIC BOOLEAN KexpBootLogAttempted;

//
// 0059: the trace lines emitted before KexDataInitialize (at minimum
// "DllMain entry") are kept here and written once a later stage manages
// to open the file, so the trace starts at the true first line of DllMain
// instead of silently losing everything that happened before the config
// existed. All KexpBootTrace calls happen on the loader-lock thread from
// DllMain, so no synchronization is needed; eight lines is ample headroom
// over the single pre-config trace that exists today.
//

#define KEXP_BOOTLOG_MAX_LINE_LENGTH	96
#define KEXP_BOOTLOG_EARLY_LINE_COUNT	8

STATIC CHAR KexpBootEarlyLines[KEXP_BOOTLOG_EARLY_LINE_COUNT]
                              [KEXP_BOOTLOG_MAX_LINE_LENGTH];
STATIC USHORT KexpBootEarlyLineLength[KEXP_BOOTLOG_EARLY_LINE_COUNT];
STATIC ULONG KexpBootEarlyLineCount;

//
// 0047: hex digits for the hand-rolled status formatter in
// KexpBootTrace (see the comment there).
//

STATIC CONST CHAR HexDigit[16] = "0123456789ABCDEF";

//
// 0046: write one ASCII line to the bootstrap trace file at the current
// end of file. KexNtWriteFile is a raw syscall (ntcondrv.c already uses
// it); NtQueryInformationFile is deliberately the plain export because it
// is NOT one of the two stubs the Chromium sandbox hot-patches
// (NtMapViewOfSection / NtUnmapViewOfSection), so it is safe at loader
// time.
//

STATIC NTSTATUS KexpBootWriteLine(
	IN		PCANSI_STRING	Line)
{
	IO_STATUS_BLOCK IoStatusBlock;
	FILE_STANDARD_INFORMATION StandardInfo;
	LARGE_INTEGER ByteOffset;
	NTSTATUS Status;

	if (KexpBootLogFileHandle == NULL) {
		return STATUS_INVALID_HANDLE;
	}

	StandardInfo.EndOfFile.QuadPart = 0;
	Status = NtQueryInformationFile(
		KexpBootLogFileHandle,
		&IoStatusBlock,
		&StandardInfo,
		sizeof(StandardInfo),
		FileStandardInformation);

	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	ByteOffset = StandardInfo.EndOfFile;

	return KexNtWriteFile(
		KexpBootLogFileHandle,
		NULL,
		NULL,
		NULL,
		&IoStatusBlock,
		(PVOID) Line->Buffer,
		Line->Length,
		&ByteOffset,
		NULL);
}

//
// 0048: open (or create) the bootstrap trace file in the SAME directory
// the vxl log files go to - KexData->LogDir, the GUI-configurable log
// directory (%ProgramData%\VxKex\Logs by default) - so the traces sit
// right next to the .vxl files and follow whatever directory the user
// picks in the VxKex GUI. No subdirectory; since 0059 the name carries
// the "kexboot-" prefix: kexboot-<pid>.txt. The directory is created
// with KexRtlCreateDirectoryRecursive (plain NtCreateFile, not one of the
// two sandbox-patched stubs). Any failure is remembered so we never retry
// per line. 0048 also gates the whole mechanism on
// KEXDATA_FLAG_ENABLE_LOGGING: the traces only exist when logging is
// actually enabled in VxKex.
//
// 0059: KexpBootLogAttempted is now latched only AFTER the config check.
// The 0048 code latched it first, which permanently disabled the file:
// the first trace ("DllMain entry") runs before KexDataInitialize, so the
// flag latched while KexData was still NULL and every later stage saw
// "attempted already" and gave up without ever creating the file.
//

STATIC NTSTATUS KexpBootOpenLogFile(VOID)
{
	UNICODE_STRING NtDirectory;
	UNICODE_STRING FileName;
	WCHAR FileNameBuffer[MAX_PATH];
	OBJECT_ATTRIBUTES ObjectAttributes;
	IO_STATUS_BLOCK IoStatusBlock;
	HANDLE DirectoryHandle;
	ANSI_STRING BannerLine;
	ANSI_STRING EarlyLine;
	ULONG FlushIndex;
	USHORT PidLength;
	NTSTATUS Status;

	if (KexpBootLogAttempted) {
		return STATUS_UNSUCCESSFUL;
	}

	//
	// 0059: the config has not been read yet (a trace from before
	// KexDataInitialize reached this function). Return WITHOUT latching
	// the flag so a later stage retries the open - the caller normally
	// buffers pre-config lines itself and never gets here, but the check
	// guarantees the 0048 failure mode (permanently disabled by the first
	// pre-config trace) cannot come back.
	//

	if (!KexData) {
		return STATUS_UNSUCCESSFUL;
	}

	//
	// The config is final from this point on (KexDataInitialize has
	// completed; the log-enable flag reflects the registry - HKLM plus
	// the HKCU override - and the 0053/0054 environment inheritance,
	// exactly like the vxl-open decision), so this is where the one-shot
	// latch belongs: disabled means disabled for the rest of the process.
	//

	KexpBootLogAttempted = TRUE;

	//
	// Only trace when logging is enabled in VxKex. KexData->LogDir is the
	// GUI-changeable log directory, the same one the .vxl files live in.
	//

	if (!(KexData->Flags & KEXDATA_FLAG_ENABLE_LOGGING)) {
		return STATUS_USER_DISABLED;
	}

	//
	// A missing/empty LogDir (no registry value and no default) means
	// there is nowhere to put the trace; treat like disabled.
	//

	if (KexData->LogDir.Length == 0 || KexData->LogDir.Buffer == NULL) {
		return STATUS_OBJECT_NAME_NOT_FOUND;
	}

	//
	// Make sure the directory exists (recursive). For the default
	// ProgramData directory it already does; this is what also makes a
	// freshly picked GUI directory work without a restart.
	//

	Status = RtlDosPathNameToNtPathName_U_WithStatus(
		KexData->LogDir.Buffer,
		&NtDirectory,
		NULL,
		NULL);

	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	DirectoryHandle = NULL;

	InitializeObjectAttributes(
		&ObjectAttributes,
		&NtDirectory,
		OBJ_CASE_INSENSITIVE,
		NULL,
		NULL);

	Status = KexRtlCreateDirectoryRecursive(
		&DirectoryHandle,
		FILE_TRAVERSE,
		&ObjectAttributes,
		FILE_SHARE_READ | FILE_SHARE_WRITE);

	RtlFreeUnicodeString(&NtDirectory);

	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	SafeClose(DirectoryHandle);

	//
	// Assemble <LogDir>\kexboot-<pid>.txt - same folder as the .vxl files,
	// with the "kexboot-" prefix (0059) so the trace files stand out next
	// to the .vxl logs.
	//
	// 0064: RtlIntegerToUnicodeString does NOT append - it writes the
	// digits at the START of the destination buffer and resets Length,
	// clobbering everything already assembled there. The 0046-0063 code
	// called it on the same UNICODE_STRING that already held the log
	// directory and the prefix, so the assembled name was silently
	// reduced to "<pid>.txt" - a RELATIVE path, which NtCreateFile
	// resolves against the process's CURRENT directory. That is exactly
	// what the user observed ever since 0046: bare <pid>.txt files
	// appearing in the application's folder instead of kexboot-<pid>.txt
	// in the log directory. The PID digits are now converted through the
	// same KexRtlAdvanceUnicodeString / KexRtlRetreatUnicodeString idiom
	// logging.c uses for the vxl file name, and MaximumLength is set in
	// BYTES (sizeof) as UNICODE_STRING requires - not in characters
	// (ARRAYSIZE), which silently halved the capacity.
	//

	RtlInitEmptyUnicodeString(&FileName, FileNameBuffer, sizeof(FileNameBuffer));
	RtlAppendUnicodeStringToString(&FileName, &KexData->LogDir);
	RtlAppendUnicodeToString(&FileName, L"\\kexboot-");

	PidLength = FileName.Length;
	KexRtlAdvanceUnicodeString(&FileName, PidLength);

	Status = RtlIntegerToUnicodeString(
		(ULONG) NtCurrentTeb()->ClientId.UniqueProcess,
		10,
		&FileName);

	KexRtlRetreatUnicodeString(&FileName, PidLength);

	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	RtlAppendUnicodeToString(&FileName, L".txt");

	//
	// Convert to an NT path and open it with the raw-syscall creator.
	//

	Status = RtlDosPathNameToNtPathName_U_WithStatus(
		FileName.Buffer,
		&FileName,
		NULL,
		NULL);

	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	InitializeObjectAttributes(
		&ObjectAttributes,
		&FileName,
		OBJ_CASE_INSENSITIVE,
		NULL,
		NULL);

	Status = KexNtCreateFile(
		&KexpBootLogFileHandle,
		GENERIC_WRITE | SYNCHRONIZE,
		&ObjectAttributes,
		&IoStatusBlock,
		NULL,
		FILE_ATTRIBUTE_NORMAL,
		FILE_SHARE_READ,
		FILE_OPEN_IF,
		FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
		NULL,
		0);

	RtlFreeUnicodeString(&FileName);

	if (!NT_SUCCESS(Status)) {
		KexpBootLogFileHandle = NULL;
		return Status;
	}

	//
	// First line: version banner, so every bootstrap file is
	// self-identifying. 0061: the version comes from vautogen's
	// KEX_VERSION_STR, so the banner always matches the build without
	// editing this file.
	//

	RtlInitConstantAnsiString(&BannerLine,
		"VxKex " KEX_VERSION_STR " bootstrap trace (0059)\r\n");
	KexpBootWriteLine(&BannerLine);

	//
	// 0059: flush the lines that were traced before the config existed
	// (at minimum "DllMain entry; <reason>"), so the file starts at the
	// true first stage of DllMain rather than at the first stage that
	// happened to run after KexDataInitialize.
	//

	for (FlushIndex = 0; FlushIndex < KexpBootEarlyLineCount; ++FlushIndex) {
		EarlyLine.Buffer = KexpBootEarlyLines[FlushIndex];
		EarlyLine.Length = KexpBootEarlyLineLength[FlushIndex];
		EarlyLine.MaximumLength = KEXP_BOOTLOG_MAX_LINE_LENGTH;
		KexpBootWriteLine(&EarlyLine);
	}

	KexpBootEarlyLineCount = 0;

	return STATUS_SUCCESS;
}

//
// 0046: public entry point - one trace line per DllMain stage. The
// message is ASCII; an optional NTSTATUS is appended in hex. Cheap by
// design: two syscalls per line (EOF query + write), nothing allocated.
//

VOID KexpBootTrace(
	IN		PCSTR			Message,
	IN		NTSTATUS		Status OPTIONAL)
{
	CHAR LineBuffer[KEXP_BOOTLOG_MAX_LINE_LENGTH];
	ANSI_STRING Line;
	ULONG Offset;

	//
	// 0059: the line is formatted BEFORE the file is considered, so that
	// it can be kept in the early-line buffer when the file cannot be
	// opened yet (the pre-KexDataInitialize stages). The 0046-0048 code
	// opened first and formatted only afterwards, which is exactly what
	// made the pre-config stages unwitnessable once the open had already
	// failed for the lack of a config.
	//

	//
	// "message; status 0xC000009A" or just "message". All ASCII, CRLF.
	//

	Offset = 0;
	while (Message[Offset] != '\0' && Offset < sizeof(LineBuffer) - 40) {
		LineBuffer[Offset] = Message[Offset];
		Offset++;
	}

	if (Status != 0) {
		ULONG Remaining;

		//
		// 0047: no printf machinery is available here. KexDll compiles
		// with KexStrSafe.h (the user-mode StrSafe.h flavor), which has
		// no RtlStringCchPrintfA - that lives only in NtStrSafe.h, which
		// KEX_TARGET_TYPE_DLL does not include, and the 0046 code used
		// it undeclared (C4013, fatal under /WX). Formatting the status
		// by hand is eight hex digits of shifting, needs no CRT, no
		// va_list, and cannot fault.
		//

		LineBuffer[Offset++] = ';';
		LineBuffer[Offset++] = ' ';
		LineBuffer[Offset++] = 's';
		LineBuffer[Offset++] = 't';
		LineBuffer[Offset++] = 'a';
		LineBuffer[Offset++] = 't';
		LineBuffer[Offset++] = 'u';
		LineBuffer[Offset++] = 's';
		LineBuffer[Offset++] = ' ';
		LineBuffer[Offset++] = '0';
		LineBuffer[Offset++] = 'x';

		Remaining = (ULONG) Status;
		LineBuffer[Offset++] = HexDigit[(Remaining >> 28) & 0xF];
		LineBuffer[Offset++] = HexDigit[(Remaining >> 24) & 0xF];
		LineBuffer[Offset++] = HexDigit[(Remaining >> 20) & 0xF];
		LineBuffer[Offset++] = HexDigit[(Remaining >> 16) & 0xF];
		LineBuffer[Offset++] = HexDigit[(Remaining >> 12) & 0xF];
		LineBuffer[Offset++] = HexDigit[(Remaining >> 8) & 0xF];
		LineBuffer[Offset++] = HexDigit[(Remaining >> 4) & 0xF];
		LineBuffer[Offset++] = HexDigit[Remaining & 0xF];

		LineBuffer[Offset++] = '\r';
		LineBuffer[Offset++] = '\n';
		LineBuffer[Offset] = '\0';
	} else {
		LineBuffer[Offset++] = '\r';
		LineBuffer[Offset++] = '\n';
		LineBuffer[Offset] = '\0';
	}

	Line.Buffer = LineBuffer;
	Line.Length = (USHORT) Offset;
	Line.MaximumLength = sizeof(LineBuffer);

	//
	// 0059: while the config does not exist yet (a stage from before
	// KexDataInitialize), remember the formatted line and return; the
	// first post-config stage opens the file and flushes the buffer. Once
	// the open has been attempted (KexpBootLogAttempted set), the outcome
	// is final and lines are simply dropped if no file exists.
	//

	if (KexpBootLogFileHandle == NULL && !KexpBootLogAttempted) {
		if (KexData == NULL) {
			if (KexpBootEarlyLineCount < KEXP_BOOTLOG_EARLY_LINE_COUNT) {
				RtlCopyMemory(
					KexpBootEarlyLines[KexpBootEarlyLineCount],
					LineBuffer,
					Line.Length);

				KexpBootEarlyLineLength[KexpBootEarlyLineCount] = Line.Length;
				KexpBootEarlyLineCount++;
			}

			return;
		}

		KexpBootOpenLogFile();
	}

	if (KexpBootLogFileHandle == NULL) {
		return;
	}

	KexpBootWriteLine(&Line);
}
