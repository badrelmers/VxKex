///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     createproc.c
//
// Abstract:
//
//     Contains the CreateProcessAsUserW interposition entry point that the
//     DELAY-LOAD path of Chromium's sandbox broker needs.
//
// Author:
//
//     badrelmers (27-Dec-2026)
//
// Revision History:
//
//     badrelmers            27-Dec-2026  0040: initial creation.
//     badrelmers            27-Dec-2026  0041: fixed the build - the Win7.1A
//                                          SDK has no PSTARTUPINFOW /
//                                          PPROCESS_INFORMATION typedefs,
//                                          so the signature now uses the
//                                          LP* spellings that joblist.c
//                                          (which compiles everywhere in
//                                          this solution) uses.
//
// Why this file exists (0039/0040 history):
//
//     Chromium 110 delay-loads ADVAPI32.dll (build/config/win/BUILD.gn,
//     delayloads_not_for_child_dll), and the linker binds
//     CreateProcessAsUserW through the advapi32.lib forwarder, so the
//     sandbox broker's TargetProcess::Create (sandbox/win/src/
//     target_process.cc) actually calls it through a DELAY import, not the
//     static KERNEL32 import which VxKex rewrites to kxbase. Patch 0039
//     added the delay import directory rewrite, so the delay-load helper
//     now LoadLibrary("kxadvapi.dll") - but the delay helper resolves the
//     function with GetProcAddress, and GetProcAddress FOLLOWS FORWARDER
//     EXPORTS: kxadvapi's CreateProcessAsUserW export was a linker
//     forwarder to advapi32.CreateProcessAsUserW (forwards.c), so the
//     thunk ended up pointing at the REAL OS function again, the real
//     advapi32.dll got mapped into the process (visible in the 2404 vxl
//     right after kxadvapi), and Ext_CreateProcessAsUserW still never
//     ran - GPU launches still failed with error 18 (9x) in the 2404
//     round.
//
//     The fix: export a REAL function here (not a forwarder), whose body
//     calls kxbase's Ext_CreateProcessAsUserW - the full interposition
//     from patches 0034-0037 (JOB_LIST shadow attributes, extended
//     STARTUPINFO handling, failure logging, plain-STARTUPINFO retry,
//     post-CreateAssignToJobObject) - so that every call path (static
//     import, delay import, GetProcAddress) lands in kxbase code.
//
//     kxbase is resolved dynamically (GetModuleHandle/GetProcAddress) so
//     kxadvapi keeps no link-time dependency on it; if kxbase is somehow
//     unavailable we fall back to the real OS function the way the
//     forwarder did.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxadvapip.h"

//
// Note: the Win7.1A SDK does not define PSTARTUPINFOW or
// PPROCESS_INFORMATION, so the LP* spellings from winbase.h are used
// throughout (exactly matching joblist.c's Ext_CreateProcessAsUserW).
//

typedef BOOL (WINAPI *PFN_CREATE_PROCESS_AS_USER_W)(
	IN		HANDLE				TokenHandle,
	IN		LPCWSTR				ApplicationName,
	IN OUT	LPWSTR				CommandLine,
	IN		LPSECURITY_ATTRIBUTES	ProcessAttributes,
	IN		LPSECURITY_ATTRIBUTES	ThreadAttributes,
	IN		BOOL				InheritHandles,
	IN		ULONG				CreationFlags,
	IN		LPVOID				Environment,
	IN		LPCWSTR				CurrentDirectory,
	IN		LPSTARTUPINFOW		StartupInfo,
	OUT	LPPROCESS_INFORMATION	ProcessInformation);

//
// Note on export: this function is exported as CreateProcessAsUserW via
// kxadvapi.def (the forwards.c linker forwarder line was removed in 0040).
// GetProcAddress therefore returns the address of THIS function (a real
// code entry point), and both the delay-load thunks of chrome.dll and any
// GetProcAddress-based resolution now land in kxbase's interposition.
//

KXADVAPI BOOL WINAPI Ext_CreateProcessAsUserW(
	IN		HANDLE				TokenHandle,
	IN		LPCWSTR				ApplicationName,
	IN OUT	LPWSTR				CommandLine,
	IN		LPSECURITY_ATTRIBUTES	ProcessAttributes,
	IN		LPSECURITY_ATTRIBUTES	ThreadAttributes,
	IN		BOOL				InheritHandles,
	IN		ULONG				CreationFlags,
	IN		LPVOID				Environment,
	IN		LPCWSTR				CurrentDirectory,
	IN		LPSTARTUPINFOW		StartupInfo,
	OUT	LPPROCESS_INFORMATION	ProcessInformation)
{
	static PFN_CREATE_PROCESS_AS_USER_W KxBaseCreateProcessAsUserW;

	PFN_CREATE_PROCESS_AS_USER_W Function;

	//
	// Resolve kxbase!Ext_CreateProcessAsUserW once and cache it. The
	// interposition is what /EXPORT:CreateProcessAsUserW=Ext_CreateProcessAsUserW
	// in kxbase.def exports under the CreateProcessAsUserW name, so we look
	// the name up exactly as an importer would.
	//
	// Two threads racing the first call are harmless: both resolve the
	// same address and both store it, so the cache needs no interlocked
	// guard.
	//

	Function = KxBaseCreateProcessAsUserW;

	if (Function == NULL) {
		HMODULE KxBaseModule;

		KxBaseModule = GetModuleHandle(L"kxbase.dll");

		if (KxBaseModule != NULL) {
			Function = (PFN_CREATE_PROCESS_AS_USER_W) GetProcAddress(
				KxBaseModule, "CreateProcessAsUserW");
		}

		//
		// Fall back to the real OS function if kxbase is not present
		// (e.g. a process that uses kxadvapi without the rest of VxKex).
		// advapi32's export is a forwarder to kernel32, so LoadLibrary
		// of advapi32 resolves fine on a real system.
		//

		if (Function == NULL) {
			HMODULE Advapi32Module;

			Advapi32Module = LoadLibrary(L"advapi32.dll");

			if (Advapi32Module != NULL) {
				Function = (PFN_CREATE_PROCESS_AS_USER_W) GetProcAddress(
					Advapi32Module, "CreateProcessAsUserW");
			}
		}

		KxBaseCreateProcessAsUserW = Function;
	}

	if (Function == NULL) {
		//
		// Neither kxbase nor advapi32 could provide the function.
		// Fail exactly like the OS would with ERROR_PROC_NOT_FOUND so
		// callers see a recognizable failure.
		//

		SetLastError(ERROR_PROC_NOT_FOUND);
		return FALSE;
	}

	//
	// The one log line that proves the delay-load path finally reached
	// VxKex code (nothing in kxbase logs at this level for the GPU
	// launches, because the Ext_ body only logs entry when
	// EXTENDED_STARTUPINFO_PRESENT is set - the sandbox broker sets it,
	// so the kxbase entry log is the real confirmation in the vxl).
	//

	KexLogInformationEvent(
		L"CreateProcessAsUserW (delay-load path) -> kxbase interposition");

	return Function(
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
}
