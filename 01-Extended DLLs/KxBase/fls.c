///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     fls.c
//
// Abstract:
//
//     Implements the FlsGetValue2 extended DLL API.
//
//     FlsGetValue2 was introduced with the Windows 8 kernelbase (and is
//     exported by kernel32 and the api-ms-win-core-fibers apiset on Windows
//     10). Modern toolchains reference it from the UCRT, which delay-loads
//     it and probes for it; when the probe fails, the delay-load hook
//     raises an exception which terminates the process. Zed and NoteCraft
//     both hit exactly this failure ("Failed to resolve FlsGetValue2 (#0)
//     from kxbase.DLL") before this file existed.
//
//     Like FlsGetValue, it retrieves the value stored in the calling
//     fiber's FLS slot. Unlike FlsGetValue, it never touches the calling
//     thread's last error code (this is the same relationship as between
//     TlsGetValue and TlsGetValue2). The implementation runs on top of
//     kernel32's FlsGetValue with the last error preserved and restored,
//     which produces the documented behavior on every Windows 7
//     kernel32.
//
// Author:
//
//     badrelmers (20-Dec-2026)
//
// Environment:
//
//     Win32 mode
//
// Revision History:
//
//     badrelmers              20-Dec-2026  Initial creation.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxbasep.h"

KXBASEAPI PVOID WINAPI FlsGetValue2(
		IN		DWORD	FlsIndex)
{
	PVOID Value;
	ULONG SavedLastError;

	//
	// FlsGetValue reports invalid indices through the last error code
	// (like TlsGetValue). FlsGetValue2's contract is to leave the last
	// error untouched in every case, so the current value is saved across
	// the kernel32 call and restored before returning.
	//

	SavedLastError = GetLastError();
	Value = FlsGetValue(FlsIndex);
	SetLastError(SavedLastError);

	return Value;
}
