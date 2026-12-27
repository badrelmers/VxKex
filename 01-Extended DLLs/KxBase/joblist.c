///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     joblist.c
//
// Abstract:
//
//     Shadow emulation of the PROC_THREAD_ATTRIBUTE_JOB_LIST startup
//     attribute, which Windows 10+ kernel32 honors but Windows 7 rejects
//     inside UpdateProcThreadAttribute.
//
//     Chromium's sandbox broker (BrokerServicesBase::SpawnTarget ->
//     StartupInformationHelper::BuildStartupInformation) attaches the
//     child to the sandbox job object with the JOB_LIST attribute. On
//     Windows 7 UpdateProcThreadAttribute fails for that attribute,
//     BuildStartupInformation returns false, and SpawnTarget fails with
//     SBOX_ERROR_PROC_THREAD_ATTRIBUTES (17) - the browser then reports
//     "GPU process launch failed: error_code=17" nine times and finally
//     int3's in gpu_data_manager_impl_private ("GPU process isn't
//     usable. Goodbye."). The child is never created, so nothing the
//     child does (including the 0033 ReadProcessMemory interposition)
//     ever gets a chance to run.
//
//     Like the ConPTY shadow attribute table (conpty.c), we record the
//     (attribute list -> job handles) association when the attribute is
//     set, report success to the caller, and perform the equivalent
//     Win7-compatible work (AssignProcessToJobObject) when the process
//     is actually created - from Ext_CreateProcessA/W (conpty.c) and
//     Ext_CreateProcessAsUserW (this file), the two creation entry
//     points a Chromium broker goes through.
//
// Author:
//
//     badrelmers            26-Dec-2026  Initial creation.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxbasep.h"

#pragma region Shadow job attribute table

//
// The shadow job table. On Windows 10 the JOB_LIST attribute makes
// CreateProcess put the child into the listed job objects at creation
// time. On Windows 7 the attribute does not exist, so we remember the
// job handles here and assign them ourselves right after the child is
// created (while it is still suspended, in the Chromium broker's case,
// because SpawnTarget creates its children with CREATE_SUSPENDED).
//
// KEXJOB_MAXIMUM_JOB_COUNT is our own capacity for one shadow entry.
// There is no usable SDK macro to build it from: Windows 7.1A/VC10
// headers predate the attribute entirely, and the newer SDKs spell the
// limit differently (MAXIMUM_PROC_THREAD_ATTRIBUTE_JOBS is not in the
// 10.0.10240.0 SDK's WinBase.h either; Wine's tests show the only
// documented cbSize rule is a whole number of HANDLEs). 16 matches the
// Win10 attribute-list capacity and is 64 bytes of HANDLEs - far more
// jobs than any real caller (Chromium's sandbox uses exactly one).
//

#define KEXJOB_ATTRIBUTE_TABLE_CAPACITY 32
#define KEXJOB_MAXIMUM_JOB_COUNT 16

typedef struct _KEXJOB_ATTRIBUTE_ENTRY {
	PPROC_THREAD_ATTRIBUTE_LIST AttributeList;
	HANDLE JobHandles[KEXJOB_MAXIMUM_JOB_COUNT];
	ULONG JobHandleCount;
} KEXJOB_ATTRIBUTE_ENTRY, *PKEXJOB_ATTRIBUTE_ENTRY;

#ifndef PROC_THREAD_ATTRIBUTE_JOB_LIST
#  define PROC_THREAD_ATTRIBUTE_JOB_LIST 0x0002000d
#endif

STATIC CRITICAL_SECTION KexJobLock;
STATIC KEXJOB_ATTRIBUTE_ENTRY KexJobAttributeTable[KEXJOB_ATTRIBUTE_TABLE_CAPACITY];

//
// Close the duplicated handles of an entry and reset it.
// The caller must hold KexJobLock.
//

STATIC VOID KexJobCloseEntryHandles(
	IN OUT	PKEXJOB_ATTRIBUTE_ENTRY	Entry);

//
// Called from DllMain at DLL_PROCESS_ATTACH time.
//

VOID KexJobInitialize(
	VOID)
{
	InitializeCriticalSection(&KexJobLock);
	RtlZeroMemory(
		KexJobAttributeTable,
		sizeof(KexJobAttributeTable));
}

//
// Record the job handles an UpdateProcThreadAttribute(JOB_LIST) call
// wanted to attach to the attribute list. The handles are duplicated so
// that the caller closing its handles does not invalidate the entry.
// (DuplicateHandle of a job object handle requires the same access
// rights; if duplication fails for a handle, it is skipped and the
// count reflects only the handles that were duplicated.)
//

VOID KexJobRegisterAttribute(
	IN	PPROC_THREAD_ATTRIBUTE_LIST	AttributeList,
	IN	CONST HANDLE				*JobHandles,
	IN	SIZE_T						JobHandleCount)
{
	ULONG Index;
	ULONG ReplaceIndex;
	ULONG StoredCount;

	ASSERT (AttributeList != NULL);

	if (AttributeList == NULL || JobHandles == NULL) {
		return;
	}

	if (JobHandleCount > KEXJOB_MAXIMUM_JOB_COUNT) {
		//
		// More jobs than a Win10 JOB_LIST would accept anyway. Keep the
		// first ones; Chromium sandbox policies use exactly one job.
		//

		JobHandleCount = KEXJOB_MAXIMUM_JOB_COUNT;
	}

	EnterCriticalSection(&KexJobLock);

	//
	// Find an existing entry for this attribute list, or a free slot.
	//

	ReplaceIndex = KEXJOB_ATTRIBUTE_TABLE_CAPACITY;

	for (Index = 0; Index < KEXJOB_ATTRIBUTE_TABLE_CAPACITY; ++Index) {
		if (KexJobAttributeTable[Index].AttributeList == AttributeList) {
			//
			// The caller overwrote the attribute value - drop the old
			// duplicated handles before refilling the entry.
			//

			KexJobCloseEntryHandles(&KexJobAttributeTable[Index]);
			ReplaceIndex = Index;
			break;
		}

		if (ReplaceIndex == KEXJOB_ATTRIBUTE_TABLE_CAPACITY &&
			KexJobAttributeTable[Index].AttributeList == NULL) {
			ReplaceIndex = Index;
		}
	}

	if (ReplaceIndex == KEXJOB_ATTRIBUTE_TABLE_CAPACITY) {
		//
		// Table full: recycle the first entry. This is not expected -
		// the ConPTY table has the same capacity and the same recycle
		// policy, and 32 concurrent in-flight attribute lists is far
		// beyond what a process creates at once.
		//

		ReplaceIndex = 0;
		KexJobCloseEntryHandles(&KexJobAttributeTable[0]);
	}

	StoredCount = 0;

	{
		ULONG JobIndex;

		for (JobIndex = 0; JobIndex < JobHandleCount; ++JobIndex) {
			HANDLE DuplicatedHandle;

			if (DuplicateHandle(
				NtCurrentProcess(),
				JobHandles[JobIndex],
				NtCurrentProcess(),
				&DuplicatedHandle,
				0,
				FALSE,
				DUPLICATE_SAME_ACCESS)) {

				KexJobAttributeTable[ReplaceIndex].JobHandles[StoredCount] = DuplicatedHandle;
				StoredCount++;
			}
		}
	}
	KexJobAttributeTable[ReplaceIndex].AttributeList = AttributeList;
	KexJobAttributeTable[ReplaceIndex].JobHandleCount = StoredCount;

	LeaveCriticalSection(&KexJobLock);

	KexLogDebugEvent(
		L"UpdateProcThreadAttribute(JOB_LIST) emulated on Windows 7; "
		L"%u job handle(s) recorded against attribute list %p "
		L"(the jobs will be assigned when the process is created).",
		StoredCount,
		AttributeList);
}

//
// Close the duplicated handles of an entry and reset it.
// The caller must hold KexJobLock.
//

STATIC VOID KexJobCloseEntryHandles(
	IN OUT	PKEXJOB_ATTRIBUTE_ENTRY	Entry)
{
	ULONG Index;

	for (Index = 0; Index < Entry->JobHandleCount; ++Index) {
		if (Entry->JobHandles[Index] != NULL) {
			NtClose(Entry->JobHandles[Index]);
		}
	}

	Entry->AttributeList = NULL;
	Entry->JobHandleCount = 0;
}

//
// Look up the job handles recorded for an attribute list.
// Returns the number of handles copied into JobHandlesOut (0 if none).
//

ULONG KexJobLookupAttribute(
	IN	PPROC_THREAD_ATTRIBUTE_LIST	AttributeList,
	OUT	HANDLE				*JobHandlesOut,
	IN	ULONG				JobHandlesOutCapacity)
{
	ULONG Index;
	ULONG CopiedCount;

	ASSERT (AttributeList != NULL);

	CopiedCount = 0;

	if (AttributeList == NULL || JobHandlesOut == NULL) {
		return 0;
	}

	EnterCriticalSection(&KexJobLock);

	for (Index = 0; Index < KEXJOB_ATTRIBUTE_TABLE_CAPACITY; ++Index) {
		if (KexJobAttributeTable[Index].AttributeList == AttributeList) {
			ULONG JobIndex;

			for (JobIndex = 0;
				 JobIndex < KexJobAttributeTable[Index].JobHandleCount &&
				 CopiedCount < JobHandlesOutCapacity;
				 ++JobIndex) {

				JobHandlesOut[CopiedCount] = KexJobAttributeTable[Index].JobHandles[JobIndex];
				CopiedCount++;
			}

			break;
		}
	}

	LeaveCriticalSection(&KexJobLock);

	return CopiedCount;
}

//
// Assign a freshly created process to the job handles recorded for its
// attribute list. Called after a successful CreateProcess-family call;
// the process handle is valid. A failure to assign one job is logged
// and not fatal (the child will simply run outside that job, the same
// way a Win10 child runs when the broker's job is set to JOB_OBJECT_
// LIMIT_SILENT_BREAKAWAY_OK), because the alternative - failing the
// whole CreateProcess after the OS has already created the child -
// leaks the child and loses the real error.
//

VOID KexJobAssignJobsToCreatedProcess(
	IN	PPROC_THREAD_ATTRIBUTE_LIST	AttributeList,
	IN	HANDLE					ProcessHandle)
{
	HANDLE Jobs[KEXJOB_MAXIMUM_JOB_COUNT];
	ULONG JobCount;
	ULONG Index;

	ASSERT (ProcessHandle != NULL);

	if (AttributeList == NULL || ProcessHandle == NULL) {
		return;
	}

	JobCount = KexJobLookupAttribute(
		AttributeList,
		Jobs,
		ARRAYSIZE(Jobs));

	if (JobCount == 0) {
		return;
	}

	for (Index = 0; Index < JobCount; ++Index) {
		if (!AssignProcessToJobObject(Jobs[Index], ProcessHandle)) {
			KexLogWarningEvent(
				L"Failed to assign the created process to job handle %p "
				L"recorded from PROC_THREAD_ATTRIBUTE_JOB_LIST.\r\n\r\n"
				L"Win32 error: (%d) %s",
				Jobs[Index],
				GetLastError(),
				Win32ErrorAsString(GetLastError()));
		}
	}

	KexLogDebugEvent(
		L"Assigned the created process %p to %u job(s) recorded "
		L"from PROC_THREAD_ATTRIBUTE_JOB_LIST.",
		ProcessHandle,
		JobCount);
}

#pragma endregion

#pragma region CreateProcessAsUserW interposition

//
// Chromium's sandbox broker creates its children with
// CreateProcessAsUserW (sandbox/win/src/target_process.cc,
// TargetProcess::Create), passing the same extended STARTUPINFOEX
// (attribute list included) that Ext_UpdateProcThreadAttribute has
// already seen. The JOB_LIST entries in that list were swallowed by the
// shadow table on Win7, so the real CreateProcessAsUserW succeeds; the
// job assignment this emulation owes the caller happens right here.
//
// The ConPTY console attachment dance does not apply to
// CreateProcessAsUserW (the sandbox broker never passes a pseudoconsole
// attribute), so this interposition is the simple pattern: forward the
// call, then assign the recorded jobs.
//

KXBASEAPI BOOL WINAPI Ext_CreateProcessAsUserW(
	IN		HANDLE				TokenHandle,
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
	ULONG CreateProcessError;

	//
	// 0038: the 2402 round produced a decisive contradiction: the vxl
	// showed the 0034/0036 joblist.c behavior (JOB_LIST emulation, the
	// attribute warnings) firing in the browser process, but the 0037
	// failure logging in this very function never appeared even though
	// the GPU launch failed nine times with SBOX_ERROR_CREATE_PROCESS
	// - whose only return site in Chromium 110 is the
	// ::CreateProcessAsUserW call this function forwards. Since the
	// broker's chrome.dll import table is provably rewritten to kxbase
	// ("Rewrote DLL import: KERNEL32.dll -> kxbase" for chrome.dll in the
	// same vxl), the Ext_ must be reached; an entry log at warning
	// severity makes the presence/absence of this function visible in
	// every future vxl regardless of outcome. (Its absence in the next
	// log set would point at a stale kxbase.DLL - see the 0038 KxBase
	// build marker in dllmain.c.)
	//

	if (CreationFlags & EXTENDED_STARTUPINFO_PRESENT) {
		KexLogWarningEvent(
			L"Ext_CreateProcessAsUserW: entry (flags 0x%08lx, inherit %u, "
			L"startupinfo cb %lu)",
			CreationFlags,
			(ULONG) InheritHandles,
			StartupInfo != NULL ? StartupInfo->cb : 0);
	}

	Success = CreateProcessAsUserW(
		TokenHandle,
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

	CreateProcessError = GetLastError();

	//
	// 0037: the 0036 log round proved the attribute-set phase now succeeds
	// (the GPU error moved from SBOX_ERROR_PROC_THREAD_ATTRIBUTES, 17, to
	// SBOX_ERROR_CREATE_PROCESS, 18), i.e. the real CreateProcessAsUserW
	// is now what fails on Windows 7 - and nothing logged which win32
	// error it returned, which kept the root cause invisible. Log every
	// failure at warning severity with the flags, the STARTUPINFO cb and
	// the exact error so the next vxl names it.
	//

	if (!Success) {
		KexLogWarningEvent(
			L"CreateProcessAsUserW failed: win32 error (%d) %s\r\n"
			L"    flags: 0x%08lx, inherit: %u, startupinfo cb: %lu%s",
			CreateProcessError,
			Win32ErrorAsString(CreateProcessError),
			CreationFlags,
			(ULONG) InheritHandles,
			StartupInfo != NULL ? StartupInfo->cb : 0,
			(CreationFlags & EXTENDED_STARTUPINFO_PRESENT) ? L" (extended)" : L"");
	}

	//
	// 0037: the same log round showed Chrome 110's broker believing it
	// runs on Windows 8+ (it passed an 8-byte mitigation-policy attribute,
	// which only a GetVersion() >= WIN8 code path produces), so it takes
	// the extended-attribute CreateProcess path. When the real Windows 7
	// CreateProcessAsUserW rejects that path outright, retry once with a
	// plain STARTUPINFO - no EXTENDED_STARTUPINFO_PRESENT, no attribute
	// list, none of the mitigations the OS-side list carried. The child
	// still gets the job (the shadow table below), the lockdown token
	// (still the first argument) and the broker's post-startup work
	// (SetThreadToken, the suspended-thread mitigations that
	// ApplyProcessMitigationsToSuspendedProcess performs); what is lost
	// are only the creation-time mitigation bits, which Windows 7 barely
	// honors anyway (0036 already strips them to the Win7 mask).
	//

	if (!Success &&
		(CreationFlags & EXTENDED_STARTUPINFO_PRESENT) &&
		StartupInfo != NULL &&
		StartupInfo->cb >= sizeof(STARTUPINFOEXW)) {

		STARTUPINFOW PlainStartupInfo;
		ULONG PlainCreationFlags;
		ULONG RetryError;

		RtlCopyMemory(
			&PlainStartupInfo,
			StartupInfo,
			sizeof(STARTUPINFOW));

		PlainStartupInfo.cb = sizeof(STARTUPINFOW);
		PlainCreationFlags = CreationFlags & ~EXTENDED_STARTUPINFO_PRESENT;

		Success = CreateProcessAsUserW(
			TokenHandle,
			ApplicationName,
			CommandLine,
			ProcessAttributes,
			ThreadAttributes,
			InheritHandles,
			PlainCreationFlags,
			Environment,
			CurrentDirectory,
			&PlainStartupInfo,
			ProcessInformation);

		RetryError = GetLastError();

		if (Success) {
			KexLogWarningEvent(
				L"CreateProcessAsUserW retry without the extended "
				L"attribute list succeeded (flags 0x%08lx; first attempt "
				L"failed with win32 error (%d) %s)",
				PlainCreationFlags,
				CreateProcessError,
				Win32ErrorAsString(CreateProcessError));
		} else {
			KexLogWarningEvent(
				L"CreateProcessAsUserW retry without the extended attribute "
				L"list also failed: win32 error (%d) %s",
				RetryError,
				Win32ErrorAsString(RetryError));
		}

		CreateProcessError = RetryError;
	}

	if (Success) {
		//
		// The job assignment the JOB_LIST shadow table owes the caller
		// (0034). On the retry path the attribute list was not passed to
		// the OS, but the shadow table still holds the recorded jobs for
		// the original AttributeList pointer, so look that up - it is the
		// STARTUPINFOEX the caller handed us, not the plain copy.
		//

		LPPROC_THREAD_ATTRIBUTE_LIST AttributeList;

		if ((CreationFlags & EXTENDED_STARTUPINFO_PRESENT) &&
			StartupInfo != NULL &&
			StartupInfo->cb >= sizeof(STARTUPINFOEXW)) {

			AttributeList = ((LPSTARTUPINFOEXW) StartupInfo)->lpAttributeList;
		} else {
			AttributeList = NULL;
		}

		if (AttributeList != NULL) {
			KexJobAssignJobsToCreatedProcess(
				AttributeList,
				ProcessInformation->hProcess);
		}
	}

	if (!Success) {
		SetLastError(CreateProcessError);
	}

	return Success;
}

#pragma endregion
