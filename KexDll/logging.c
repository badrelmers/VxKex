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

///////////////////////////////////////////////////////////////////////////////
// 0053: sandboxed-child logging (the GPU process blind spot)
///////////////////////////////////////////////////////////////////////////////

//
// ntdll functions not declared in NtDll.h (all exported by Windows 7 ntdll).
//

NTSYSAPI NTSTATUS NTAPI RtlAddAccessAllowedAceEx(
	IN OUT	PACL			Acl,
	IN		ULONG			Revision,
	IN		ULONG			AceFlags,
	IN		ACCESS_MASK		AccessMask,
	IN		PSID				Sid);

NTSYSAPI NTSTATUS NTAPI RtlGetAce(
	IN		PACL			Acl,
	IN		ULONG			AceIndex,
	OUT		PPVOID			Ace);

NTSYSAPI NTSTATUS NTAPI RtlAddAce(
	IN OUT	PACL			Acl,
	IN		ULONG			Revision,
	IN		ULONG			AceIndex,
	IN		PCVOID			AceList,
	IN		ULONG			AceListLength);

NTSYSAPI BOOLEAN NTAPI RtlEqualSid(
	IN		PSID			Sid1,
	IN		PSID			Sid2);

NTSYSAPI NTSTATUS NTAPI RtlGetDaclSecurityDescriptor(
	IN		PSECURITY_DESCRIPTOR	SecurityDescriptor,
	OUT		PBOOLEAN				DaclPresent,
	OUT		PACL					*Dacl,
	OUT		PBOOLEAN				DaclDefaulted);

//
// The environment variables through which the effective logging
// configuration travels from a parent process to its children.
//

#define KEX_LOG_ENABLE_ENV_VAR		L"KEX_LOG_ENABLE"
#define KEX_LOG_DIR_ENV_VAR			L"KEX_LOG_DIR"

//
// 0053: inherit the logging configuration from the parent process's
// environment. Sandboxed Chromium children (the GPU process and the
// renderers - the only processes whose logs were still missing after
// 0042 and 0051) run under restricted tokens for which the VxKex
// registry keys (HKLM and HKCU Software\VXsoft\VxKex) are not readable,
// so EnableLogging was never set in them and no log was even attempted.
// The parent exports KEX_LOG_ENABLE=1 and KEX_LOG_DIR=<directory> into
// its environment before any child is spawned; children inherit them
// and read them here.
//
// Runs during KexDataInitialize, after the registry configuration and
// before KexpResolveDefaultLogDir fills an empty LogDir with the
// per-user default (which matches KEX_LOG_DIR in the default
// configuration anyway).
//

VOID KexpInheritLogConfigFromEnvironment(
	VOID)
{
	UNICODE_STRING Name;
	UNICODE_STRING Value;
	WCHAR ValueBuffer[8];
	NTSTATUS Status;

	//
	// KEX_LOG_ENABLE=1 - the parent had logging enabled.
	//

	RtlInitConstantUnicodeString(&Name, KEX_LOG_ENABLE_ENV_VAR);
	RtlInitEmptyUnicodeString(&Value, ValueBuffer, ARRAYSIZE(ValueBuffer));

	Status = RtlQueryEnvironmentVariable_U(NULL, &Name, &Value);

	if (NT_SUCCESS(Status) &&
		Value.Length == sizeof(L"1") - sizeof(WCHAR) &&
		Value.Buffer[0] == L'1') {

		_KexData.Flags |= KEXDATA_FLAG_ENABLE_LOGGING;
	}

	//
	// KEX_LOG_DIR - the parent's resolved log directory. Only used when
	// the registry (which an explicit user configuration always wins
	// through) did not provide one.
	//

	if (_KexData.LogDir.Length == 0) {
		RtlInitConstantUnicodeString(&Name, KEX_LOG_DIR_ENV_VAR);

		Status = RtlQueryEnvironmentVariable_U(NULL, &Name, &_KexData.LogDir);

		if (!NT_SUCCESS(Status)) {
			_KexData.LogDir.Length = 0;
		}
	}
}

//
// 0053: grant sandboxed child processes write access to the log
// directory. The GPU process (LPAC AppContainer) and the renderers
// (low/untrusted integrity level) can write almost nowhere in the user
// profile; without an explicit grant their log open fails even when the
// configuration reaches them through the environment. The directory is
// given:
//
//   - an allow ACE for "ALL APPLICATION PACKAGES"
//     (S-1-15-2-1) and "ALL RESTRICTED APPLICATION PACKAGES"
//     (S-1-15-2-2) - the AppContainer SID groups, covering every
//     AppContainer token including LPAC;
//   - a mandatory integrity label of "Untrusted" (S-1-16-0), the lowest
//     level, so that low and untrusted integrity tokens pass the
//     mandatory integrity check for writes.
//
// Existing ACEs are preserved (the new ACEs are appended). The label
// replaces the directory's current label (the inherited one is Medium,
// which would block low-integrity writers). All operations are
// best-effort: this runs in every process whose log opened successfully
// (that process can write the DACL - it owns the directory); sandboxed
// children reaching this point fail the directory open harmlessly.
//
// Note: this makes the log directory writable by sandboxed processes
// which could not write it before - that is its entire purpose; the
// directory contains only VxKex logs.
//

VOID KexpOpenLogDirToSandboxedChildren(
	VOID)
{
	NTSTATUS Status;
	UNICODE_STRING NtLogDir;
	OBJECT_ATTRIBUTES ObjectAttributes;
	IO_STATUS_BLOCK IoStatusBlock;
	HANDLE DirHandle;

	SID_IDENTIFIER_AUTHORITY AppPackageAuthority;
	SID_IDENTIFIER_AUTHORITY LabelAuthority;
	SID_IDENTIFIER_AUTHORITY WorldAuthority;
	UCHAR AppPackagesSidBuffer[SECURITY_MAX_SID_SIZE];
	UCHAR RestrictedAppPackagesSidBuffer[SECURITY_MAX_SID_SIZE];
	UCHAR LabelSidBuffer[SECURITY_MAX_SID_SIZE];
	UCHAR WorldSidBuffer[SECURITY_MAX_SID_SIZE];
	PSID AppPackagesSid;
	PSID RestrictedAppPackagesSid;
	PSID LabelSid;
	PSID WorldSid;

	UCHAR OldSdBuffer[1024];
	ULONG OldSdLength;
	SECURITY_INFORMATION SecurityInformation;
	BOOLEAN DaclPresent;
	BOOLEAN DaclDefaulted;
	PACL OldDacl;
	ULONG Index;
	PVOID Ace;
	BOOLEAN AlreadyGranted;

	UCHAR NewDaclBuffer[2048];
	PACL NewDacl;
	ACCESS_MASK SandboxAccess;

	UCHAR LabelSaclBuffer[128];
	PACL LabelSacl;
	SECURITY_DESCRIPTOR NewSd;

	if (KexData->LogDir.Length == 0) {
		return;
	}

	//
	// Build the SIDs: S-1-15-2-1 (ALL APPLICATION PACKAGES),
	// S-1-15-2-2 (ALL RESTRICTED APPLICATION PACKAGES),
	// S-1-16-0 (untrusted mandatory label) and S-1-1-0 (Everyone).
	//

	AppPackageAuthority = SECURITY_APP_PACKAGE_AUTHORITY;
	LabelAuthority = SECURITY_MANDATORY_LABEL_AUTHORITY;
	WorldAuthority = SECURITY_WORLD_SID_AUTHORITY;

	AppPackagesSid = (PSID) AppPackagesSidBuffer;
	RtlInitializeSid(AppPackagesSid, &AppPackageAuthority, 2);
	*RtlSubAuthoritySid(AppPackagesSid, 0) = 2;
	*RtlSubAuthoritySid(AppPackagesSid, 1) = 1;

	RestrictedAppPackagesSid = (PSID) RestrictedAppPackagesSidBuffer;
	RtlInitializeSid(RestrictedAppPackagesSid, &AppPackageAuthority, 2);
	*RtlSubAuthoritySid(RestrictedAppPackagesSid, 0) = 2;
	*RtlSubAuthoritySid(RestrictedAppPackagesSid, 1) = 2;

	LabelSid = (PSID) LabelSidBuffer;
	RtlInitializeSid(LabelSid, &LabelAuthority, 1);
	*RtlSubAuthoritySid(LabelSid, 0) = SECURITY_MANDATORY_UNTRUSTED_RID;

	WorldSid = (PSID) WorldSidBuffer;
	RtlInitializeSid(WorldSid, &WorldAuthority, 1);
	*RtlSubAuthoritySid(WorldSid, 0) = 0;

	//
	// Open the log directory for security modification. The owner of a
	// directory is always granted READ_CONTROL and WRITE_DAC; the standard
	// user-profile DACL additionally grants the user full control (which
	// includes WRITE_OWNER, needed for the label).
	//

	Status = RtlDosPathNameToNtPathName_U_WithStatus(
		KexData->LogDir.Buffer,
		&NtLogDir,
		NULL,
		NULL);

	if (!NT_SUCCESS(Status)) {
		return;
	}

	InitializeObjectAttributes(
		&ObjectAttributes,
		&NtLogDir,
		OBJ_CASE_INSENSITIVE,
		NULL,
		NULL);

	DirHandle = NULL;

	Status = NtOpenFile(
		&DirHandle,
		READ_CONTROL | WRITE_DAC | WRITE_OWNER,
		&ObjectAttributes,
		&IoStatusBlock,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		FILE_OPEN);

	if (!NT_SUCCESS(Status)) {
		//
		// Expected in sandboxed children (they do not own the directory)
		// and whenever the DACL was already fixed by an earlier process.
		//

		return;
	}

	try {
		//
		// Query the current DACL.
		//

		SecurityInformation = DACL_SECURITY_INFORMATION;
		OldSdLength = sizeof(OldSdBuffer);

		Status = NtQuerySecurityObject(
			DirHandle,
			SecurityInformation,
			(PSECURITY_DESCRIPTOR) OldSdBuffer,
			OldSdLength,
			&OldSdLength);

		if (!NT_SUCCESS(Status)) {
			leave;
		}

		Status = RtlGetDaclSecurityDescriptor(
			(PSECURITY_DESCRIPTOR) OldSdBuffer,
			&DaclPresent,
			&OldDacl,
			&DaclDefaulted);

		if (!NT_SUCCESS(Status)) {
			leave;
		}

		//
		// Build the new DACL: all existing ACEs preserved, our two
		// sandbox grants appended (unless already present from an
		// earlier run).
		//

		NewDacl = (PACL) NewDaclBuffer;
		RtlCreateAcl(NewDacl, sizeof(NewDaclBuffer), ACL_REVISION);

		if (DaclPresent && OldDacl != NULL) {
			for (Index = 0; Index < OldDacl->AceCount; Index++) {
				Ace = NULL;

				if (!NT_SUCCESS(RtlGetAce(OldDacl, Index, &Ace)) || Ace == NULL) {
					continue;
				}

				RtlAddAce(
					NewDacl,
					ACL_REVISION,
					NewDacl->AceCount,
					Ace,
					((PACE_HEADER) Ace)->AceSize);
			}
		} else {
			//
			// A NULL DACL grants everyone everything; replacing it with
			// an explicit DACL must keep that grant for regular tokens.
			//

			RtlAddAccessAllowedAceEx(NewDacl, ACL_REVISION, 0, FILE_ALL_ACCESS, WorldSid);
		}

		SandboxAccess = FILE_GENERIC_READ | FILE_GENERIC_WRITE | FILE_GENERIC_EXECUTE;

		AlreadyGranted = FALSE;

		if (NewDacl->AceCount != 0) {
			for (Index = 0; Index < NewDacl->AceCount; Index++) {
				Ace = NULL;

				if (NT_SUCCESS(RtlGetAce(NewDacl, Index, &Ace)) && Ace != NULL &&
					((PACE_HEADER) Ace)->AceType == ACCESS_ALLOWED_ACE_TYPE &&
					RtlEqualSid(&((PACCESS_ALLOWED_ACE) Ace)->SidStart, RestrictedAppPackagesSid)) {

					AlreadyGranted = TRUE;
					break;
				}
			}
		}

		if (!AlreadyGranted) {
			RtlAddAccessAllowedAceEx(
				NewDacl, ACL_REVISION, 0, SandboxAccess, AppPackagesSid);

			RtlAddAccessAllowedAceEx(
				NewDacl, ACL_REVISION, 0, SandboxAccess, RestrictedAppPackagesSid);
		}

		//
		// Apply the new DACL.
		//

		RtlCreateSecurityDescriptor(&NewSd, SECURITY_DESCRIPTOR_REVISION);
		RtlSetDaclSecurityDescriptor(&NewSd, TRUE, NewDacl, FALSE);

		Status = NtSetSecurityObject(
			DirHandle,
			DACL_SECURITY_INFORMATION,
			&NewSd);

		if (!NT_SUCCESS(Status)) {
			KexLogWarningEvent(
				L"Could not grant sandboxed child processes access to the "
				L"log directory %wZ (NtSetSecurityObject DACL, %s 0x%08lx). "
				L"Sandboxed children will keep writing no logs.",
				&KexData->LogDir,
				KexRtlNtStatusToString(Status), Status);
			leave;
		}

		//
		// Lower the mandatory integrity label to Untrusted so that low and
		// untrusted integrity processes (Chromium renderers) may write.
		//

		LabelSacl = (PACL) LabelSaclBuffer;
		RtlCreateAcl(LabelSacl, sizeof(LabelSaclBuffer), ACL_REVISION);

		Status = RtlAddMandatoryAce(
			LabelSacl,
			ACL_REVISION,
			0,
			LabelSid,
			SYSTEM_MANDATORY_LABEL_ACE_TYPE,
			SYSTEM_MANDATORY_LABEL_NO_WRITE_UP);

		if (!NT_SUCCESS(Status)) {
			leave;
		}

		RtlSetSaclSecurityDescriptor(&NewSd, TRUE, LabelSacl, FALSE);

		Status = NtSetSecurityObject(
			DirHandle,
			LABEL_SECURITY_INFORMATION,
			&NewSd);

		if (!NT_SUCCESS(Status)) {
			KexLogWarningEvent(
				L"Granted sandboxed child processes access to the log "
				L"directory %wZ, but lowering its integrity label failed "
				L"(%s 0x%08lx); low-integrity renderers may still be "
				L"unable to write logs.",
				&KexData->LogDir,
				KexRtlNtStatusToString(Status), Status);
			leave;
		}

		if (!AlreadyGranted) {
			KexLogInformationEvent(
				L"The log directory %wZ is now writable by sandboxed "
				L"child processes (granted all application packages and "
				L"all restricted application packages; integrity label "
				L"lowered to Untrusted). Their vxl logs will appear in "
				L"the same directory.",
				&KexData->LogDir);
		}
	} finally {
		SafeClose(DirHandle);
	}
}

//
// 0053: export the effective logging configuration into the process
// environment so that child processes - including sandboxed Chromium
// children which cannot read the VxKex registry keys - log into the
// same directory as this process. Called after this process's own log
// was opened successfully; the environment is inherited by every child
// spawned from now on.
//

VOID KexPropagateLogConfigToChildren(
	VOID)
{
	UNICODE_STRING Name;
	UNICODE_STRING Value;
	NTSTATUS Status;

	if (!(KexData->Flags & KEXDATA_FLAG_ENABLE_LOGGING)) {
		return;
	}

	RtlInitConstantUnicodeString(&Name, KEX_LOG_ENABLE_ENV_VAR);
	RtlInitConstantUnicodeString(&Value, L"1");

	Status = RtlSetEnvironmentVariable(NULL, &Name, &Value);
	ASSERT (NT_SUCCESS(Status));

	if (KexData->LogDir.Length != 0) {
		RtlInitConstantUnicodeString(&Name, KEX_LOG_DIR_ENV_VAR);

		Status = RtlSetEnvironmentVariable(NULL, &Name, &KexData->LogDir);
		ASSERT (NT_SUCCESS(Status));
	}

	KexpOpenLogDirToSandboxedChildren();
}
