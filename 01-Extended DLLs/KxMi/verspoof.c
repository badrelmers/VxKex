#include "buildcfg.h"
#include "kxmip.h"

//
// Chromium checks the OS version by calling GetFileVersionInfo on kernel32.
// For versions of Chromium above 118, this spoof is necessary to get it to run,
// and on prior versions, this spoof removes the annoying Windows 7 deprecation
// notice.
//
// 0061: the spoofed file version now follows the WinVerSpoof the user
// picked in the VxKex GUI, using the same KEX_SPOOF_* definitions as the
// version API spoof in KexDll (00-Common Headers/KexDll.h). Before 0061
// this spoof always wrote a fixed Windows 10 version, so a user who
// picked "Windows 11" had applications seeing Win11 from the version
// APIs and Win10 from kernel32's file version at the same time. The
// fourth component is a real released servicing level of the spoofed
// build (Win10 19045.2965 - KB5026361; Win11 22000.3260), so the
// version is one Microsoft actually shipped. With no spoof selected -
// or the Windows 7 choice, where the host's real file version is
// already the right answer - the real file version is left untouched.
//

KXMIAPI BOOL WINAPI Ext_GetFileVersionInfoW(
	IN	PCWSTR	FileName,
	IN	ULONG	Unused,
	IN	ULONG	BufferCb,
	OUT	PVOID	VersionInfo)
{
	BOOLEAN Success;
	ULONG OriginalFileVersionMS;
	ULONG OriginalFileVersionLS;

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

				OriginalFileVersionMS = VerHead->vsf.dwFileVersionMS;
				OriginalFileVersionLS = VerHead->vsf.dwFileVersionLS;

				//
				// 0061: same numbers the version API spoof reports for
				// the chosen OS (see the KEX_SPOOF_* definitions and the
				// safety comments in KexDll.h - in particular, never
				// raise the Win11 build past 22000).
				//

				switch (KexData->IfeoParameters.WinVerSpoof) {
				case WinVerSpoofNone:
				case WinVerSpoofWin7:
					// No spoof, or spoofing Windows 7 on Windows 7: the
					// host's real file version is already correct.
					return Success;
				case WinVerSpoofWin8:
					VerHead->vsf.dwFileVersionMS = KEX_SPOOF_WIN8_FILEVERSION_MS;
					VerHead->vsf.dwFileVersionLS = KEX_SPOOF_WIN8_FILEVERSION_LS;
					break;
				case WinVerSpoofWin8Point1:
					VerHead->vsf.dwFileVersionMS = KEX_SPOOF_WIN8POINT1_FILEVERSION_MS;
					VerHead->vsf.dwFileVersionLS = KEX_SPOOF_WIN8POINT1_FILEVERSION_LS;
					break;
				case WinVerSpoofWin10:
					VerHead->vsf.dwFileVersionMS = KEX_SPOOF_WIN10_FILEVERSION_MS;
					VerHead->vsf.dwFileVersionLS = KEX_SPOOF_WIN10_FILEVERSION_LS;
					break;
				case WinVerSpoofWin11:
				default:
					VerHead->vsf.dwFileVersionMS = KEX_SPOOF_WIN11_FILEVERSION_MS;
					VerHead->vsf.dwFileVersionLS = KEX_SPOOF_WIN11_FILEVERSION_LS;
					break;
				}

				KexLogDebugEvent(
					L"Spoofing Kernel32/Kernelbase file version for Chromium\r\n\r\n"
					L"Original dwFileVersionMS = 0x%08lx\r\n"
					L"Original dwFileVersionLS = 0x%08lx\r\n"
					L"New dwFileVersionMS = 0x%08lx\r\n"
					L"New dwFileVersionLS = 0x%08lx\r\n",
					OriginalFileVersionMS,
					OriginalFileVersionLS,
					VerHead->vsf.dwFileVersionMS,
					VerHead->vsf.dwFileVersionLS);
			}
		}
	}

	return Success;
}