///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     verspoof.c
//
// Abstract:
//
//     Contains routines for spoofing Windows version.
//
// Author:
//
//     vxiiduu (06-Nov-2022)
//
// Revision History:
//
//     vxiiduu              06-Nov-2022  Initial creation.
//     vxiiduu              07-Nov-2022  Increase resilience of KexApplyVersionSpoof
//     vxiiduu              05-Jan-2023  Convert to user friendly NTSTATUS.
//     badrelmers           30-Dec-2026  0061: all version numbers now come
//                                           from the shared KEX_SPOOF_*
//                                           definitions in KexDll.h (also
//                                           used by KxMi's file version
//                                           spoof), and the two duplicated
//                                           switches were merged into
//                                           KexpGetSpoofedVersion.
//     badrelmers           31-Dec-2026  0062: build fix - the CSDVersion
//                                           string is initialized with
//                                           RtlInitUnicodeString (runtime
//                                           lengths) instead of the
//                                           literal-only constant macro.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kexdllp.h"

PCWSTR HumanReadableWinVerSpoof[] = {
	L"None",
	L"Windows 7 SP1",
	L"Windows 8",
	L"Windows 8.1",
	L"Windows 10",
	L"Windows 11"
};

UNICODE_STRING CSDVersionUnicodeString;

//
// 0061: The one place that maps a WinVerSpoof choice to version
// numbers. The RtlGetVersion hook below (for .NET applications) and the
// PEB spoof in KexApplyVersionSpoof both use it, and KxMi's
// kernel32/kernelbase file version spoof uses the same KEX_SPOOF_*
// definitions through KexDll.h - so every version surface an
// application can read reports the same version. The numbers themselves
// live in 00-Common Headers/KexDll.h; do not hardcode them anywhere
// else.
//

typedef struct _KEXP_SPOOFED_VERSION {
	ULONG				MajorVersion;
	ULONG				MinorVersion;
	ULONG				BuildNumber;
	USHORT				ServicePack;			// (major << 8) | minor
	PCWSTR				ServicePackName;		// L"" when there is no service pack
} KEXP_SPOOFED_VERSION, *PKEXP_SPOOFED_VERSION;

STATIC VOID KexpGetSpoofedVersion(
	OUT	PKEXP_SPOOFED_VERSION	SpoofedVersion)
{
	RtlZeroMemory(SpoofedVersion, sizeof(KEXP_SPOOFED_VERSION));
	SpoofedVersion->ServicePackName = L"";

	switch (KexData->IfeoParameters.WinVerSpoof) {
	case WinVerSpoofWin7:
		// Spoofing Windows 7 on Windows 7 is mainly meant for users of Win7 RTM,
		// since there are some programs which require SP1.
		SpoofedVersion->MajorVersion	= KEX_SPOOF_WIN7_MAJOR;
		SpoofedVersion->MinorVersion	= KEX_SPOOF_WIN7_MINOR;
		SpoofedVersion->BuildNumber		= KEX_SPOOF_WIN7_BUILD;
		SpoofedVersion->ServicePack		= 0x100;
		SpoofedVersion->ServicePackName	= L"Service Pack 1";
		break;
	case WinVerSpoofWin8:
		SpoofedVersion->MajorVersion	= KEX_SPOOF_WIN8_MAJOR;
		SpoofedVersion->MinorVersion	= KEX_SPOOF_WIN8_MINOR;
		SpoofedVersion->BuildNumber		= KEX_SPOOF_WIN8_BUILD;
		break;
	case WinVerSpoofWin8Point1:
		SpoofedVersion->MajorVersion	= KEX_SPOOF_WIN8POINT1_MAJOR;
		SpoofedVersion->MinorVersion	= KEX_SPOOF_WIN8POINT1_MINOR;
		SpoofedVersion->BuildNumber		= KEX_SPOOF_WIN8POINT1_BUILD;
		break;
	case WinVerSpoofWin10:
		SpoofedVersion->MajorVersion	= KEX_SPOOF_WIN10_MAJOR;
		SpoofedVersion->MinorVersion	= KEX_SPOOF_WIN10_MINOR;
		SpoofedVersion->BuildNumber		= KEX_SPOOF_WIN10_BUILD;
		break;
	case WinVerSpoofWin11:
	default: // default case should always be at the highest win version
		SpoofedVersion->MajorVersion	= KEX_SPOOF_WIN11_MAJOR;
		SpoofedVersion->MinorVersion	= KEX_SPOOF_WIN11_MINOR;
		SpoofedVersion->BuildNumber		= KEX_SPOOF_WIN11_BUILD;
		break;
	}
}

STATIC NTSTATUS NTAPI Ext_RtlGetVersion(
	OUT	PRTL_OSVERSIONINFOEXW	Version)
{
	PPEB Peb;

	Peb = NtCurrentPeb();

	Version->dwMajorVersion	= Peb->OSMajorVersion;
	Version->dwMinorVersion	= Peb->OSMinorVersion;
	Version->dwBuildNumber	= Peb->OSBuildNumber;
	Version->dwPlatformId	= Peb->OSPlatformId;

	if (Peb->CSDVersion.Buffer && Peb->CSDVersion.Buffer[0] != '\0') {
		StringCchCopy(
			Version->szCSDVersion,
			ARRAYSIZE(Version->szCSDVersion),
			Peb->CSDVersion.Buffer);
	} else {
		Version->szCSDVersion[0] = '\0';
	}

	if (Version->dwOSVersionInfoSize == sizeof(RTL_OSVERSIONINFOEXW)) {
		NT_PRODUCT_TYPE ProductType;

		Version->wServicePackMajor	= HIBYTE(Peb->OSCSDVersion);
		Version->wServicePackMinor	= LOBYTE(Peb->OSCSDVersion);
		Version->wSuiteMask			= (WORD) SharedUserData->SuiteMask;
		Version->wProductType		= 0;

		if (RtlGetNtProductType(&ProductType)) {
			Version->wProductType = ProductType;
		}

		if (ProductType == NtProductWinNt) {
			Version->wSuiteMask &= ~VER_SUITE_TERMINAL;
		}
	}

	if (AshModuleIsWindowsModule(ReturnAddress()) &&
		!AshModuleBaseNameIs(ReturnAddress(), L"kernelbase.dll") &&
		!AshModuleBaseNameIs(ReturnAddress(), L"ntdll.dll")) {

		//
		// WinInet calls RtlGetVersion at some point in its DllMain and if we
		// don't return 6.1 then it will cause problems with connectivity.
		//
		// We'll return the real Windows version for all Windows DLLs except
		// for kernelbase and ntdll, which call RtlGetVersion and can leak the
		// real version number to the target application.
		//

		Version->dwMajorVersion	= 6;
		Version->dwMinorVersion	= 1;
		Version->dwBuildNumber	= 7601;
	} else if (AshModuleBaseNameIs(ReturnAddress(), L"System.Private.CoreLib.dll")) {
		//
		// As far as I can tell, System.Private.CoreLib is what tells "managed code" the
		// Windows version, so that's all we need to spoof.
		// Keep in mind that we need all this code here because the PEB version is not
		// spoofed for .NET applications because it will break .NET.
		//

		KEXP_SPOOFED_VERSION SpoofedVersion;

		Version->szCSDVersion[0] = '\0';

		if (Version->dwOSVersionInfoSize == sizeof(RTL_OSVERSIONINFOEXW)) {
			Version->wServicePackMajor = 0;
			Version->wServicePackMinor = 0;
		}

		//
		// 0061: the numbers come from KexpGetSpoofedVersion, which reads
		// the KEX_SPOOF_* definitions shared with KxMi's file version
		// spoof.
		//

		KexpGetSpoofedVersion(&SpoofedVersion);

		Version->dwMajorVersion	= SpoofedVersion.MajorVersion;
		Version->dwMinorVersion	= SpoofedVersion.MinorVersion;
		Version->dwBuildNumber	= SpoofedVersion.BuildNumber;

		if (SpoofedVersion.ServicePackName[0] != '\0') {
			if (Version->dwOSVersionInfoSize == sizeof(RTL_OSVERSIONINFOEXW)) {
				Version->wServicePackMajor	= HIBYTE(SpoofedVersion.ServicePack);
				Version->wServicePackMinor	= LOBYTE(SpoofedVersion.ServicePack);
			}

			StringCchCopy(
				Version->szCSDVersion,
				ARRAYSIZE(Version->szCSDVersion),
				SpoofedVersion.ServicePackName);
		}
	}

	return STATUS_SUCCESS;
}

STATIC VOID NTAPI Ext_RtlGetNtVersionNumbers(
	OUT	PULONG	MajorVersion OPTIONAL,
	OUT	PULONG	MinorVersion OPTIONAL,
	OUT	PULONG	BuildNumber OPTIONAL)
{
	PPEB Peb;
	ULONG ReturnMajorVersion;
	ULONG ReturnMinorVersion;
	ULONG ReturnBuildNumber;

	Peb = NtCurrentPeb();
	ReturnMajorVersion = Peb->OSMajorVersion;
	ReturnMinorVersion = Peb->OSMinorVersion;
	ReturnBuildNumber = Peb->OSBuildNumber;

	//
	// If a call to this function comes from a native Windows DLL, we will
	// return the real version numbers.
	//
	// MSVCRT.DLL checks to see if it's running on the intended OS
	// version and will fail in its DllMain if that isn't the case.
	//

	if (AshModuleIsWindowsModule(ReturnAddress())) {
		ReturnMajorVersion = 6;
		ReturnMinorVersion = 1;
		ReturnBuildNumber = 7601;
	}

	if (MajorVersion) {
		*MajorVersion = ReturnMajorVersion;
	}

	if (MinorVersion) {
		*MinorVersion = ReturnMinorVersion;
	}

	if (BuildNumber) {
		*BuildNumber = ReturnBuildNumber | 0xF0000000;
	}
}

VOID KexApplyVersionSpoof(
	VOID)
{
	PPEB Peb;
	KEXP_SPOOFED_VERSION SpoofedVersion;

	if (KexData->IfeoParameters.WinVerSpoof == WinVerSpoofNone) {
		KexLogDebugEvent(L"Not spoofing Windows version since it is not requested.");
		return;
	}

	KexLogInformationEvent(
		L"Applying Windows version spoof: %s",
		ARRAY_LOOKUP_BOUNDS_CHECKED(HumanReadableWinVerSpoof, KexData->IfeoParameters.WinVerSpoof));

	//
	// Hook RtlGetVersion specially because its return value needs to be different
	// depending on what module is calling it.
	//

	KexHkInstallBasicHook(RtlGetVersion, Ext_RtlGetVersion, NULL);

	//
	// APPSPECIFICHACK: Spoof version of .NET applications without breaking .NET
	// Only leave the RtlGetVersion hook active and leave everything else the same.
	//

	unless (KexData->IfeoParameters.DisableAppSpecific) {
		if (AshExeBaseNameIs(L"HandBrake.exe") ||
			AshExeBaseNameIs(L"HandBrake.Worker.exe") ||
			AshExeBaseNameIs(L"osu!.exe") ||
			AshExeBaseNameIs(L"paintdotnet.exe") ||
			AshExeBaseNameIs(L"ChocolateyGui.exe")) {
			
			return;
		}
	}

	Peb = NtCurrentPeb();

	//
	// CSDVersion is the service pack number, and therefore should be 0
	// for anything higher than Windows 7 since those OSes don't have any
	// service packs.
	//

	RtlInitConstantUnicodeString(&CSDVersionUnicodeString, L"");

	//
	// 0061: the numbers come from KexpGetSpoofedVersion, which reads the
	// KEX_SPOOF_* definitions in KexDll.h - the same table KxMi's
	// kernel32/kernelbase file version spoof uses, so the version APIs
	// and the file version of kernel32 always agree. (The 0057 comments
	// about never raising the Win10/Win11 builds past 19045/22000 now
	// live with the KEX_SPOOF_* definitions in KexDll.h.)
	//

	KexpGetSpoofedVersion(&SpoofedVersion);

	//
	// 0062: RtlInitUnicodeString (the runtime initializer), NOT
	// RtlInitConstantUnicodeString. The "constant" macro is a sizeof()
	// trick that only works on string literals: fed a pointer it
	// computes Length from sizeof(pointer) (the 0061 CI failure - C4090
	// assigning the const field to the non-const Buffer, and a wrong
	// length even if that were cast away). ServicePackName is a runtime
	// PCWSTR, so the length must be computed at runtime, exactly like
	// the other RtlInitUnicodeString callers in KexDll.
	//

	RtlInitUnicodeString(
		&CSDVersionUnicodeString,
		SpoofedVersion.ServicePackName);

	Peb->OSMajorVersion		= SpoofedVersion.MajorVersion;
	Peb->OSMinorVersion		= SpoofedVersion.MinorVersion;
	Peb->OSBuildNumber		= (USHORT) SpoofedVersion.BuildNumber;
	Peb->OSCSDVersion		= SpoofedVersion.ServicePack;
	Peb->CSDVersion			= CSDVersionUnicodeString;

	//
	// RtlGetNtVersionNumbers has hard coded numbers, so we have to hook and
	// replace it with a custom function.
	//

	KexHkInstallBasicHook(RtlGetNtVersionNumbers, Ext_RtlGetNtVersionNumbers, NULL);

	//
	// Strong version spoofing is anything that involves runtime performance
	// penalty, or a potential application compatibility penalty to apply.
	// For example, spoofing the version number in the registry, in the file
	// system, or in SharedUserData.
	//
	// The StrongVersionSpoof IFEO parameter is a bit field.
	//
	
	if (KexData->IfeoParameters.StrongVersionSpoof & KEX_STRONGSPOOF_SHAREDUSERDATA) {
		NTSTATUS Status;
		PVOID SharedUserDataPageAddress;
		SIZE_T SharedUserDataSize;
		ULONG OldProtect;

		//
		// SharedUserData spoofing requires additional support from BASE dlls
		// and even then, may cause an app compat problem if anything reads
		// from it directly.
		//
		// We are lucky in that it can be made read-write, but any write to it
		// will cause the system time fields to stop updating, as the page is
		// copy on write.
		//

		SharedUserDataPageAddress = SharedUserData;
		SharedUserDataSize = sizeof(KUSER_SHARED_DATA);
		Status = NtProtectVirtualMemory(
			NtCurrentProcess(),
			&SharedUserDataPageAddress,
			&SharedUserDataSize,
			PAGE_READWRITE,
			&OldProtect);

		if (NT_SUCCESS(Status)) {
			SharedUserData->NtMajorVersion = SpoofedVersion.MajorVersion;
			SharedUserData->NtMinorVersion = SpoofedVersion.MinorVersion;

			if (SpoofedVersion.MajorVersion >= 10) {
				// win10+ only field, reserved in win7
				SharedUserData->NtBuildNumber = SpoofedVersion.BuildNumber;
			}

			//
			// Performance counter is queried from SharedUserData directly
			// unless bit 1 of TscQpcData (i.e. TscQpcEnabled) is cleared.
			// See RtlQueryPerformanceCounter for more information.
			//
			SharedUserData->TscQpcEnabled = FALSE;

			//
			// The NtQuerySystemTime stub actually reads from SharedUserData,
			// which is why we need to redirect it to the custom syscall stub.
			//
			KexHkInstallBasicHook(NtQuerySystemTime, KexNtQuerySystemTime, NULL);
		} else {
			KexLogWarningEvent(
				L"Failed to make SharedUserData read-write.\r\n\r\n"
				L"NTSTATUS error code: %s",
				KexRtlNtStatusToString(Status));
		}
	}
	
	//
	// 0063: registry strong spoofing is implemented in kxadvapi
	// (KxAdvapi/regqval.c, Ext_RegQueryValueExW): with the
	// KEX_STRONGSPOOF_REGISTRY bit set, a query for the UBR value on the
	// CurrentVersion key from a non-Windows module reports the spoofed
	// servicing level (KEX_SPOOF_WIN10_UBR / KEX_SPOOF_WIN11_UBR)
	// instead of the host's real one, so the registry-derived fourth
	// version component agrees with the version APIs and the kernel32
	// file version. There is nothing to patch here at DllMain time; the
	// check happens per query. Say it is active so a vxl log shows why
	// an application sees a different UBR than the real machine.
	//

	if (KexData->IfeoParameters.StrongVersionSpoof & KEX_STRONGSPOOF_REGISTRY) {
		KexLogInformationEvent(
			L"Registry strong spoof active: UBR reads on the CurrentVersion "
			L"key will report the servicing level of the spoofed Windows "
			L"version instead of the host's real one.");
	}

}