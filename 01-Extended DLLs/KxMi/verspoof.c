#include "buildcfg.h"
#include "kxmip.h"

//
// Chromium checks the OS version by calling GetFileVersionInfo on kernel32.
// For versions of Chromium above 118, this spoof is necessary to get it to run,
// and on prior versions, this spoof removes the annoying Windows 7 deprecation
// notice.
//

KXMIAPI BOOL WINAPI Ext_GetFileVersionInfoW(
	IN	PCWSTR	FileName,
	IN	ULONG	Unused,
	IN	ULONG	BufferCb,
	OUT	PVOID	VersionInfo)
{
	BOOLEAN Success;

	Success = GetFileVersionInfoW(FileName, Unused, BufferCb, VersionInfo);

	if (!Success) {
		return FALSE;
	}

	//
	// APPSPECIFICHACK: Spoof kernel32.dll version for Chromium.
	//
	unless (KexData->IfeoParameters.DisableAppSpecific) {
		if (KexData->Flags & KEXDATA_FLAG_CHROMIUM) {
			ASSERT (FileName != NULL);

			if (StringEqual(FileName, L"kernel32.dll") || StringEqual(FileName, L"kernelbase.dll")) {
				PVERHEAD VerHead;

				ASSERT (VersionInfo != NULL);
				ASSERT (BufferCb >= sizeof(VERHEAD));

				if (BufferCb < sizeof(VERHEAD)) {
					// bail out and don't do anything
					return Success;
				}

				VerHead = (PVERHEAD) VersionInfo;

				KexLogDebugEvent(
					L"Spoofing Kernel32/Kernelbase file version for Chromium\r\n\r\n"
					L"Original dwFileVersionMS = 0x%08lx\r\n"
					L"Original dwFileVersionLS = 0x%08lx\r\n",
					VerHead->vsf.dwFileVersionMS,
					VerHead->vsf.dwFileVersionLS);

				// 10.0.19045.0 (Windows 10 22H2, the final Windows 10
				// build) - 0057. Chromium (118+) reads the OS version from
				// kernel32's file-version resource, so this number IS what
				// base::win::GetVersion() reports to Chromium code. The
				// previous value was 10.0.10240.0 (Win10 RTM).
				//
				// NEVER raise this to a Win11 22H2+ build (22621/22631/
				// 26100): Chromium's ShouldRemoveRedirectionBitmap()
				// (viz/common/features.cc) gates on Win11 22H2 and would
				// switch translucent windows (menus) to a DirectComposition
				// presentation, which CHECK-crashes the GPU process when
				// DComp is not really available (kxdx serves none) - a
				// worse version of the menu bug this series fixed in 0055.
				// 19045 sits above every common Win10 gate (19041) and
				// safely below that line.
				//
				// (In Chromium 161+ the GPU process CHECK-crashes on DComp
				// at startup regardless - DirectComposition became a hard
				// requirement there - so on 161+ Chromium silently falls
				// back to software compositing; see the 0057 changelog.)
				VerHead->vsf.dwFileVersionMS = 0x000A0000;
				VerHead->vsf.dwFileVersionLS = 0x4A650000;
			}
		}
	}

	return Success;
}