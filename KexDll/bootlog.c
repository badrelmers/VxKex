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
// Author:
//
//     badrelmers (27-Dec-2026)
//
// Environment:
//
//     Any.
//
///////////////////////////////////////////////////////////////////////////////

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
		(PCVOID) Line->Buffer,
		Line->Length,
		&ByteOffset,
		NULL);
}

//
// 0046: open (or create) the bootstrap trace file. The directory
// %LOCALAPPDATA%\VxKex\Bootstrap is created up front with
// KexRtlCreateDirectoryRecursive (plain NtCreateFile, not one of the two
// sandbox-patched stubs, and it worked fine in the 0042 fallback inside
// the very same sandboxed children). Any failure is remembered so we
// never retry per line.
//

STATIC NTSTATUS KexpBootOpenLogFile(VOID)
{
	UNICODE_STRING LocalAppData;
	UNICODE_STRING DosDirectory;
	UNICODE_STRING NtDirectory;
	WCHAR DosDirectoryBuffer[64];
	WCHAR FileNameBuffer[MAX_PATH];
	UNICODE_STRING FileName;
	OBJECT_ATTRIBUTES ObjectAttributes;
	IO_STATUS_BLOCK IoStatusBlock;
	HANDLE DirectoryHandle;
	ANSI_STRING BannerLine;
	NTSTATUS Status;

	if (KexpBootLogAttempted) {
		return STATUS_UNSUCCESSFUL;
	}

	KexpBootLogAttempted = TRUE;

	//
	// %LOCALAPPDATA% is the one location the Chromium sandbox reliably
	// grants to the child (crashpad writes its reports there in the same
	// child). We do not consult KexData->LogDir (ProgramData is
	// ACCESS_DENIED in the child) or the registry.
	//

	RtlInitConstantUnicodeString(&LocalAppData, L"LOCALAPPDATA");

	RtlInitEmptyUnicodeString(
		&DosDirectory,
		DosDirectoryBuffer,
		ARRAYSIZE(DosDirectoryBuffer));

	Status = RtlQueryEnvironmentVariable_U(
		NULL,
		&LocalAppData,
		&DosDirectory);

	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	RtlAppendUnicodeToString(&DosDirectory, L"\\VxKex\\Bootstrap");

	//
	// Create the directory (recursive). On failure, the sandbox denied
	// the profile too - nothing we can do, the child just has no trace.
	//

	Status = RtlDosPathNameToNtPathName_U_WithStatus(
		DosDirectory.Buffer,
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
	// Assemble <LOCALAPPDATA>\VxKex\Bootstrap\kexboot-<pid>.txt.
	//

	RtlInitEmptyUnicodeString(&FileName, FileNameBuffer, ARRAYSIZE(FileNameBuffer));
	RtlAppendUnicodeStringToString(&FileName, &DosDirectory);
	RtlAppendUnicodeToString(&FileName, L"\\kexboot-");

	Status = RtlIntegerToUnicodeString(
		(ULONG) NtCurrentTeb()->ClientId.UniqueProcess,
		10,
		&FileName);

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
	// self-identifying.
	//

	RtlInitConstantAnsiString(&BannerLine,
		"VxKex 1.2.3.2410 bootstrap trace (0046)\r\n");
	KexpBootWriteLine(&BannerLine);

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
	CHAR LineBuffer[96];
	ANSI_STRING Line;
	ULONG Offset;

	if (KexpBootLogFileHandle == NULL && !KexpBootLogAttempted) {
		KexpBootOpenLogFile();
	}

	if (KexpBootLogFileHandle == NULL) {
		return;
	}

	//
	// "message; status 0xC000009A" or just "message". All ASCII, CRLF.
	//

	Offset = 0;
	while (Message[Offset] != '\0' && Offset < sizeof(LineBuffer) - 40) {
		LineBuffer[Offset] = Message[Offset];
		Offset++;
	}

	if (Status != 0) {
		CHAR StatusBuffer[32];
		ULONG StatusLength;

		RtlStringCchPrintfA(
			StatusBuffer,
			ARRAYSIZE(StatusBuffer),
			"; status 0x%08X\r\n",
			(ULONG) Status);

		StatusLength = 0;
		while (StatusBuffer[StatusLength] != '\0') {
			StatusLength++;
		}

		RtlCopyMemory(LineBuffer + Offset, StatusBuffer, StatusLength);
		Offset += StatusLength;
	} else {
		LineBuffer[Offset++] = '\r';
		LineBuffer[Offset++] = '\n';
		LineBuffer[Offset] = '\0';
	}

	Line.Buffer = LineBuffer;
	Line.Length = (USHORT) Offset;
	Line.MaximumLength = sizeof(LineBuffer);

	KexpBootWriteLine(&Line);
}
