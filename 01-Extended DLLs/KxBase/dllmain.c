///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     dllmain.c
//
// Abstract:
//
//     Main file for KXBASE.
//     The DLLs "kernel32" and "kernelbase" are redirected to this DLL.
//
// Author:
//
//     vxiiduu (07-Nov-2022)
//
// Environment:
//
//     Win32 mode.
//     This module can import from NTDLL, KERNEL32, and KERNELBASE.
//
// Revision History:
//
//     vxiiduu              07-Nov-2022  Initial creation.
//     vxiiduu              10-Feb-2024  Rename to KXBASE (from kernel33).
//     vxiiduu              27-Jun-2026  CPIW patch moved to KexDll.
//     vxiiduu              24-Sep-2026  Console ANSI support enabled by default now.
//     vxiiduu              12-Dec-2026  Initialize ConPTY support (conpty.c).
//     badrelmers           26-Dec-2026  0038: log the KxBase build marker so a
//                                       stale kxbase.DLL is detectable from the
//                                       vxl (the 2402 round showed 0036-era
//                                       kxbase behavior next to a 2402 KxDx
//                                       marker).
//
///////////////////////////////////////////////////////////////////////////////

#define NEED_VERSION_DEFS
#include "buildcfg.h"
#include "kxbasep.h"
#include <KexW32ML.h>

PKEX_PROCESS_DATA KexData = NULL;

BOOL WINAPI DllMain(
	IN	PVOID		DllBase,
	IN	ULONG		Reason,
	IN	PCONTEXT	Context)
{
	if (Reason == DLL_PROCESS_ATTACH) {
		NTSTATUS Status;

		Status = LdrDisableThreadCalloutsForDll(DllBase);
		ASSERT (NT_SUCCESS(Status));

		Status = KexDataInitialize(&KexData);
		ASSERT (NT_SUCCESS(Status));

		//
		// Get the base address of Kernel32 and store it in KexData.
		//

		BaseGetBaseDllHandle();
		ASSERT (KexData->BaseDllBase != NULL);

		//
		// If we are doing SharedUserData-based version spoofing, we need to
		// hook GetSystemTime and GetSystemTimeAsFileTime.
		//

		if (KexData->IfeoParameters.StrongVersionSpoof & KEX_STRONGSPOOF_SHAREDUSERDATA) {
			KexHkInstallBasicHook(GetSystemTime, KxBasepGetSystemTimeHook, NULL);
			KexHkInstallBasicHook(GetSystemTimeAsFileTime, KxBasepGetSystemTimeAsFileTimeHook, NULL);
		}

		//
		// Get base named object directories and put handles to them in KexData.
		//

		KexData->BaseNamedObjects = BaseGetNamedObjectDirectory();
		KexData->UntrustedNamedObjects = BaseGetUntrustedNamedObjectDirectory();

		//
		// Initialize the ConPTY (pseudo console) support.
		//

		ConptyInitialize();

		//
		// Initialize the JOB_LIST shadow attribute table (0034).
		//

		KexJobInitialize();

		//
		// 0038: log the KxBase build marker, so the vxl always states which
		// kxbase build the process actually loaded. In the 2402 round the
		// browser vxl showed the KxDx marker as 2402 while kxbase behaved
		// like the 0036 build (the 0037 Ext_CreateProcessAsUserW logging
		// never fired, though the attribute warnings from the same file
		// did) - a stale kxbase.DLL can only be diagnosed if kxbase
		// identifies itself the same way KxDx does.
		//

		{
			WCHAR DllPath[MAX_PATH];

			if (GetModuleFileNameW((HMODULE) DllBase, DllPath, ARRAYSIZE(DllPath)) != 0) {
				KexLogInformationEvent(
					L"KxBase build marker: VxKex %hs + win7-fixes patch 0038 "
					L"(joblist.c Ext_CreateProcessAsUserW: failure logging and "
					L"plain-STARTUPINFO retry). Full path to the DLL: %ws.",
					KEX_VERSION_STR,
					DllPath);
			}
		}

		//
		// Enable console ANSI support by default.
		// This matches newer versions of Win10 and Win11 which enable it by default.
		// Some apps don't call SetConsoleMode and we get garbled output, even though
		// it works on Win10/11.
		//

		unless (KexData->IfeoParameters.DisableConsoleEnhancements) {
			HANDLE StdOutputHandle;

			StdOutputHandle = GetStdHandle(STD_OUTPUT_HANDLE);

			if (IsConsoleHandle(StdOutputHandle)) {
				BaseEnableConsoleAnsiSupport(StdOutputHandle);
			}
		}
	}

	return TRUE;
}