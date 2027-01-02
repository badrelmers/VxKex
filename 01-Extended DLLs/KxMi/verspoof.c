#include "buildcfg.h"
#include "kxmip.h"

//
// The kernel32/kernelbase file version spoof.
//
// Applications (most notably Chromium 118 and newer, in
// base/win/windows_version.cc) can read the OS version from the file
// version resource of kernel32.dll via GetFileVersionInfo(W/A/ExW)
// instead of the version APIs. That read bypassed every other spoof
// surface, so it is spoofed here: the VS_FIXEDFILEINFO of kernel32.dll
// and kernelbase.dll is patched, in the caller's buffer, to the version
// the user picked in the VxKex GUI.
//
// 0061: the spoofed numbers follow the WinVerSpoof choice, from the same
// KEX_SPOOF_* definitions as the version API spoof in KexDll
// (00-Common Headers/KexDll.h). Before 0061 this spoof always wrote a
// fixed Windows 10 version, so a user who picked "Windows 11" had
// applications seeing Win11 from the version APIs and Win10 from
// kernel32's file version at the same time.
//
// 0063: the spoof is no longer Chromium-only - every application gets
// the same version from every surface (file version included), which is
// the whole point of a version spoof. Windows modules are exempt
// (AshModuleIsWindowsModule, the same rule as KexDll's version API
// spoof): system code that reads kernel32's version keeps seeing the
// real thing, so VxKex never lies to Windows itself. The
// DisableAppSpecific gate is gone too - this is now part of version
// spoofing in general (like the PEB spoof in KexApplyVersionSpoof, which
// is not app-specific either), not an application-specific hack.
//
// The fourth component is a real released servicing level of the spoofed
// build (Win10 19045.2965 - KB5026361; Win11 22000.3260), so the
// reported version is one Microsoft actually shipped. With no spoof
// selected - or the Windows 7 choice, where the host's real file version
// is already the right answer - the real file version is left untouched
// (except for Chromium processes; see the 0065 note below).
//
// 0063: the spoof also covers GetFileVersionInfoA and
// GetFileVersionInfoExW (forwarders to the real version.dll before) -
// applications must not see one version through the W entry point and a
// different one through the A/ExW entry points.
//
// 0065: the "no spoof" and "Windows 7" choices report a Windows 10
// file version to Chromium processes again (the pre-0061 behavior,
// gated on KEXDATA_FLAG_CHROMIUM). Chromium 118+ reads its
// hard-required "Windows 10 or later" from this file version; with the
// fully-real version it reported between 0061 and 0064, every
// Chromium 118+ browser fails to start under a "no spoof"
// configuration that used to work. Other applications keep seeing the
// real version when no spoof is selected.
//

//
// Map the GUI's WinVerSpoof choice to the file version to report.
// Returns FALSE when the file version should be left alone (no spoof
// for a non-Chromium application, or the Windows 7 choice on a host
// that is not Chromium, where the real file version is already the
// right answer).
//
// 0065: with no spoof (or the Windows 7 choice) selected, a Chromium
// process is still told the kernel32/kernelbase file version is
// Windows 10. Chromium 118 and newer hard-require a Windows 10+
// operating system and read that requirement from kernel32's FILE
// VERSION (base/win/windows_version.cc) rather than from the version
// APIs - the same reason this spoof exists at all. Between 0061 and
// 0064 the "no spoof" choice reported the genuinely real file version
// everywhere, which made every Chromium 118+ browser fail to start
// under a "no spoof" configuration that had worked for years -
// because before 0061 this spoof always reported Windows 10 to
// Chromium no matter what the GUI said. In this configuration the
// version APIs keep reporting the real Windows 7; only the file
// version is adjusted, and only for Chromium (the same
// KEXDATA_FLAG_CHROMIUM gate the spoof used before 0061, and the same
// DisableAppSpecific opt-out), so no other application sees a
// fabricated version. Users who pick an explicit spoof
// (Win8/8.1/10/11) keep the 0061 behavior: the file version follows
// the GUI choice.
//

STATIC BOOLEAN KxMiGetSpoofedFileVersion(
	OUT	PULONG	FileVersionMS,
	OUT	PULONG	FileVersionLS)
{
	switch (KexData->IfeoParameters.WinVerSpoof) {
	case WinVerSpoofNone:
	case WinVerSpoofWin7:
		if (!(KexData->IfeoParameters.DisableAppSpecific) &&
			(KexData->Flags & KEXDATA_FLAG_CHROMIUM)) {
			*FileVersionMS = KEX_SPOOF_WIN10_FILEVERSION_MS;
			*FileVersionLS = KEX_SPOOF_WIN10_FILEVERSION_LS;
			return TRUE;
		}

		return FALSE;
	case WinVerSpoofWin8:
		*FileVersionMS = KEX_SPOOF_WIN8_FILEVERSION_MS;
		*FileVersionLS = KEX_SPOOF_WIN8_FILEVERSION_LS;
		return TRUE;
	case WinVerSpoofWin8Point1:
		*FileVersionMS = KEX_SPOOF_WIN8POINT1_FILEVERSION_MS;
		*FileVersionLS = KEX_SPOOF_WIN8POINT1_FILEVERSION_LS;
		return TRUE;
	case WinVerSpoofWin10:
		*FileVersionMS = KEX_SPOOF_WIN10_FILEVERSION_MS;
		*FileVersionLS = KEX_SPOOF_WIN10_FILEVERSION_LS;
		return TRUE;
	case WinVerSpoofWin11:
	default:
		*FileVersionMS = KEX_SPOOF_WIN11_FILEVERSION_MS;
		*FileVersionLS = KEX_SPOOF_WIN11_FILEVERSION_LS;
		return TRUE;
	}
}

//
// Patch the VS_FIXEDFILEINFO in a buffer returned by one of the
// GetFileVersionInfo* entry points. Shared by the A, W and ExW variants.
//

STATIC VOID KxMiPatchFileVersionInfo(
	IN	PVOID	VersionInfo,
	IN	ULONG	BufferCb)
{
	PVERHEAD VerHead;
	ULONG OriginalFileVersionMS;
	ULONG OriginalFileVersionLS;
	ULONG FileVersionMS;
	ULONG FileVersionLS;

	ASSERT (VersionInfo != NULL);
	ASSERT (BufferCb >= sizeof(VERHEAD));

	if (BufferCb < sizeof(VERHEAD)) {
		// bail out and don't do anything
		return;
	}

	if (!KxMiGetSpoofedFileVersion(&FileVersionMS, &FileVersionLS)) {
		return;
	}

	VerHead = (PVERHEAD) VersionInfo;

	OriginalFileVersionMS = VerHead->vsf.dwFileVersionMS;
	OriginalFileVersionLS = VerHead->vsf.dwFileVersionLS;

	VerHead->vsf.dwFileVersionMS = FileVersionMS;
	VerHead->vsf.dwFileVersionLS = FileVersionLS;

	KexLogDebugEvent(
		L"Spoofing the Kernel32/Kernelbase file version\r\n\r\n"
		L"Original dwFileVersionMS = 0x%08lx\r\n"
		L"Original dwFileVersionLS = 0x%08lx\r\n"
		L"New dwFileVersionMS = 0x%08lx\r\n"
		L"New dwFileVersionLS = 0x%08lx\r\n",
		OriginalFileVersionMS,
		OriginalFileVersionLS,
		FileVersionMS,
		FileVersionLS);
}

KXMIAPI BOOL WINAPI Ext_GetFileVersionInfoW(
	IN	PCWSTR	FileName,
	IN	ULONG	Unused,
	IN	ULONG	BufferCb,
	OUT	PVOID	VersionInfo)
{
	BOOLEAN Success;

	Success = GetFileVersionInfoW(FileName, Unused, BufferCb, VersionInfo);

	if (Success &&
		FileName != NULL &&
		!AshModuleIsWindowsModule(ReturnAddress()) &&
		(StringEqualIW(FileName, L"kernel32.dll") ||
		 StringEqualIW(FileName, L"kernelbase.dll"))) {

		KxMiPatchFileVersionInfo(VersionInfo, BufferCb);
	}

	return Success;
}

KXMIAPI BOOL WINAPI Ext_GetFileVersionInfoExW(
	IN	ULONG	Flags,
	IN	PCWSTR	FileName,
	IN	ULONG	Language,
	IN	ULONG	BufferCb,
	OUT	PVOID	VersionInfo)
{
	BOOLEAN Success;

	Success = GetFileVersionInfoExW(Flags, FileName, Language, BufferCb, VersionInfo);

	if (Success &&
		FileName != NULL &&
		!AshModuleIsWindowsModule(ReturnAddress()) &&
		(StringEqualIW(FileName, L"kernel32.dll") ||
		 StringEqualIW(FileName, L"kernelbase.dll"))) {

		KxMiPatchFileVersionInfo(VersionInfo, BufferCb);
	}

	return Success;
}

KXMIAPI BOOL WINAPI Ext_GetFileVersionInfoA(
	IN	PCSTR	FileName,
	IN	ULONG	Unused,
	IN	ULONG	BufferCb,
	OUT	PVOID	VersionInfo)
{
	BOOLEAN Success;

	Success = GetFileVersionInfoA(FileName, Unused, BufferCb, VersionInfo);

	if (Success &&
		FileName != NULL &&
		!AshModuleIsWindowsModule(ReturnAddress()) &&
		(StringEqualIA(FileName, "kernel32.dll") ||
		 StringEqualIA(FileName, "kernelbase.dll"))) {

		KxMiPatchFileVersionInfo(VersionInfo, BufferCb);
	}

	return Success;
}
