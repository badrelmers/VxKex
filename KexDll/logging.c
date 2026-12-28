///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     logging.c
//
// Abstract:
//
//     Logging-related utility functions.
//
// Author:
//
//     vxiiduu (23-Feb-2024)
//
// Environment:
//
//     During initialization.
//
// Revision History:
//
//     vxiiduu              23-Feb-2024  Initial creation.
//     vxiiduu              30-Apr-2026  Change logging to disabled by default
//     badrelmers            27-Dec-2026  0042: sandboxed-process fallback
//                                          log directory. When VxlOpenLog
//                                          fails with STATUS_ACCESS_DENIED
//                                          (the default log directory lives
//                                          in %ProgramData%, which Chromium
//                                          sandboxed child processes - the
//                                          GPU process, renderers - cannot
//                                          write), retry the whole
//                                          open-log sequence once with
//                                          %LOCALAPPDATA%\VxKex\Logs,
//                                          which the Windows sandbox does
//                                          grant write access to inside the
//                                          user's own profile. Without this,
//                                          every sandboxed child is a blind
//                                          spot: no vxl, no crashpad dump
//                                          (the GPU child dies with
//                                          0xC0000005 before its own
//                                          crashpad machinery can report),
//                                          and its access violation is
//                                          invisible in every round of logs.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kexdllp.h"

//
// 0042: open the log file in the given directory (DOS path). This is the
// second half of KexOpenVxlLogForCurrentApplication (assemble name, open
// directory, VxlOpenLog) split out so the LOCALAPPDATA retry can reuse it
// verbatim. Returns the NTSTATUS from VxlOpenLog; on ACCESS_DENIED the
// caller may retry elsewhere.
//

STATIC NTSTATUS KexpOpenVxlLogInDirectory(
	OUT	PVXLHANDLE	LogHandle,
	IN	PUNICODE_STRING DosLogDir)
{
	NTSTATUS Status;
	UNICODE_STRING NtLogDir;
	UNICODE_STRING LogFileName;
	WCHAR LogFileBuffer[MAX_PATH];
	UNICODE_STRING SourceApplication;
	HANDLE LogDirHandle;
	OBJECT_ATTRIBUTES ObjectAttributes;
	USHORT TemporaryLength;

	Status = RtlDosPathNameToNtPathName_U_WithStatus(
		DosLogDir->Buffer,
		&NtLogDir,
		NULL,
		NULL);

	ASSERT (NT_SUCCESS(Status));

	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	LogDirHandle = NULL;

	try {
		//
		// Open the root log directory.
		//

		InitializeObjectAttributes(
			&ObjectAttributes,
			&NtLogDir,
			OBJ_CASE_INSENSITIVE,
			NULL,
			NULL);

		Status = KexRtlCreateDirectoryRecursive(
			&LogDirHandle,
			FILE_TRAVERSE,
			&ObjectAttributes,
			FILE_SHARE_READ | FILE_SHARE_WRITE);

		if (!NT_SUCCESS(Status)) {
			leave;
		}

		//
		// Assemble the log file name.
		//

		RtlInitEmptyUnicodeString(&LogFileName, LogFileBuffer, ARRAYSIZE(LogFileBuffer));
		RtlAppendUnicodeStringToString(&LogFileName, &KexData->ImageBaseName);
		KexRtlPathRemoveExtension(&LogFileName, &LogFileName);

		// append system time, zero-padded to 20 characters for easy sorting
		RtlAppendUnicodeToString(&LogFileName, L"-");
		TemporaryLength = LogFileName.Length;
		KexRtlAdvanceUnicodeString(&LogFileName, TemporaryLength);
		RtlInt64ToUnicodeString(*(PULONGLONG) &SharedUserData->SystemTime, 10, &LogFileName);
		KexRtlShiftUnicodeString(&LogFileName, 20 - (LogFileName.Length / sizeof(WCHAR)), '0');
		KexRtlRetreatUnicodeString(&LogFileName, TemporaryLength);

		// Append process ID. This combats situations where 2 processes with same name are
		// started at the same time.
		RtlAppendUnicodeToString(&LogFileName, L"-");
		TemporaryLength = LogFileName.Length;
		KexRtlAdvanceUnicodeString(&LogFileName, TemporaryLength);
		RtlIntegerToUnicodeString((ULONG) NtCurrentTeb()->ClientId.UniqueProcess, 10, &LogFileName);
		KexRtlRetreatUnicodeString(&LogFileName, TemporaryLength);

		RtlAppendUnicodeToString(&LogFileName, L".vxl");

		//
		// Open the log file.
		//

		InitializeObjectAttributes(
			&ObjectAttributes,
			&LogFileName,
			OBJ_CASE_INSENSITIVE,
			LogDirHandle,
			NULL);

		RtlInitConstantUnicodeString(&SourceApplication, L"VxKex");
		Status = VxlOpenLog(
			LogHandle,
			&SourceApplication,
			&ObjectAttributes,
			GENERIC_WRITE,
			FILE_OVERWRITE_IF);
	} finally {
		RtlFreeUnicodeString(&NtLogDir);
		SafeClose(LogDirHandle);
	}

	return Status;
}

NTSTATUS KexOpenVxlLogForCurrentApplication(
	OUT	PVXLHANDLE	LogHandle)
{
	NTSTATUS Status;
	UNICODE_STRING LocalAppData;
	UNICODE_STRING FallbackDir;
	WCHAR FallbackDirBuffer[MAX_PATH];

	ASSERT (LogHandle != NULL);
	ASSERT (KexData != NULL);
	ASSERT (KexData->LogHandle == NULL);

	if (!(KexData->Flags & KEXDATA_FLAG_ENABLE_LOGGING)) {
		// Don't open a log file.
		*LogHandle = NULL;
		return STATUS_USER_DISABLED;
	}

	Status = KexpOpenVxlLogInDirectory(LogHandle, &KexData->LogDir);

	if (NT_SUCCESS(Status)) {
		//
		// 0051: name the directory in the log itself, so there is never
		// any doubt about where the file was created. (LogHandle points
		// at KexData->LogHandle, so this event lands in the file which
		// was just opened.)
		//

		KexLogInformationEvent(
			L"Opened vxl log in directory %wZ",
			&KexData->LogDir);

		return Status;
	}

	if (Status != STATUS_ACCESS_DENIED) {
		return Status;
	}

	//
	// 0042: we are a sandboxed process (Chromium GPU process / renderer
	// under a restricted token, most often) which cannot write the default
	// %ProgramData%\VxKex\Logs directory. Retry once under
	// %LOCALAPPDATA%\VxKex\Logs - inside the user's own profile, which the
	// Windows sandbox does allow writing. This single retry turns every
	// sandboxed child from a blind spot (no vxl at all - its crashes were
	// invisible across the whole 0033-0041 investigation) into a fully
	// logged process.
	//

	RtlInitConstantUnicodeString(&LocalAppData, L"LOCALAPPDATA");

	RtlInitEmptyUnicodeString(
		&FallbackDir,
		FallbackDirBuffer,
		ARRAYSIZE(FallbackDirBuffer));

	Status = RtlQueryEnvironmentVariable_U(
		NULL,
		&LocalAppData,
		&FallbackDir);

	if (!NT_SUCCESS(Status)) {
		return STATUS_ACCESS_DENIED;
	}

	RtlAppendUnicodeToString(&FallbackDir, L"\\VxKex\\Logs");

	Status = KexpOpenVxlLogInDirectory(LogHandle, &FallbackDir);

	if (NT_SUCCESS(Status)) {
		//
		// A marker event so the fallback is visible in the log itself:
		// the following entries in this file come from a sandboxed child.
		//

		KexLogInformationEvent(
			L"Opened log in fallback directory %wZ "
			L"(default log directory was access denied; this process is "
			L"most likely a sandboxed Chromium child process)",
			&FallbackDir);
	}

	return Status;
}
