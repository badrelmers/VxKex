///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     regqval.c
//
// Abstract:
//
//     Contains RegQueryValue extensions.
//
// Author:
//
//     vxiiduu (23-Jun-2026)
//
// Revision History:
//
//     vxiiduu              23-Jun-2026  Initial creation.
//     badrelmers           31-Dec-2026  0063: the UBR registry strong
//                                           spoof - a query for the UBR
//                                           value on the CurrentVersion
//                                           key reports the spoofed
//                                           servicing level when the
//                                           KEX_STRONGSPOOF_REGISTRY bit
//                                           is set.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxadvapip.h"

//
// 0063: Returns TRUE when KeyHandle refers to
// HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion (the 64-bit view or
// its Wow6432Node mirror - the values are reflected for 32-bit
// processes). The native name of the key is compared as a
// case-insensitive path suffix, so any handle to that key matches no
// matter how it was opened.
//

STATIC BOOLEAN KxAdvapiIsCurrentVersionKey(
	IN	HKEY	KeyHandle)
{
	UCHAR Buffer[1024];
	PKEY_NAME_INFORMATION KeyNameInfo;
	UNICODE_STRING KeyName;
	UNICODE_STRING Suffix;
	UNICODE_STRING Tail;
	ULONG ResultLength;
	ULONG Index;
	NTSTATUS Status;

	Status = NtQueryKey(
		KeyHandle,
		KeyNameInformation,
		Buffer,
		sizeof(Buffer),
		&ResultLength);

	if (!NT_SUCCESS(Status)) {
		//
		// A path longer than the buffer (or an exotic handle) simply
		// does not match; nothing under CurrentVersion has a name that
		// long.
		//

		return FALSE;
	}

	KeyNameInfo = (PKEY_NAME_INFORMATION) Buffer;
	KeyName.Buffer = KeyNameInfo->Name;
	KeyName.Length = (USHORT) KeyNameInfo->NameLength;
	KeyName.MaximumLength = KeyName.Length;

	for (Index = 0; Index < 2; ++Index) {
		//
		// The two suffixes are string LITERALS (not const arrays):
		// RtlInitConstantUnicodeString is a sizeof() macro whose
		// Buffer assignment is C4090-fatal under /WX when fed anything
		// const.
		//

		if (Index == 0) {
			RtlInitConstantUnicodeString(
				&Suffix,
				L"\\SOFTWARE\\MICROSOFT\\WINDOWS NT\\CURRENTVERSION");
		} else {
			RtlInitConstantUnicodeString(
				&Suffix,
				L"\\SOFTWARE\\WOW6432NODE\\MICROSOFT\\WINDOWS NT\\CURRENTVERSION");
		}

		if (KeyName.Length < Suffix.Length) {
			continue;
		}

		//
		// Compare the tail of the key name against the suffix.
		//

		Tail.Buffer = KeyName.Buffer + (KeyName.Length - Suffix.Length) / sizeof(WCHAR);
		Tail.Length = Suffix.Length;
		Tail.MaximumLength = Tail.Length;

		if (RtlEqualUnicodeString(&Tail, &Suffix, TRUE)) {
			return TRUE;
		}
	}

	return FALSE;
}

//
// This function is called only when something calls RegQueryValueExW through
// a DLL or API-set that resolves to kxadvapi. When an application calls
// RegQueryValueExW through kxbase, this function is not called.
//
// This is fine because this extended function currently only has a single purpose,
// which is to cause SSPICLI to load KxSChanl as a SSP.
// See sspicli!SecpReadPackageList.
//
KXADVAPI LSTATUS WINAPI Ext_RegQueryValueExW(
	IN		HKEY	KeyHandle,
	IN		PCWSTR	ValueName OPTIONAL,
	IN		PULONG	Reserved OPTIONAL,
	OUT		PULONG	DataType OPTIONAL,
	OUT		PBYTE	Buffer OPTIONAL,
	IN OUT	PULONG	BufferCb OPTIONAL)
{
	LSTATUS LStatus;
	ULONG OriginalBufferCb;

	OriginalBufferCb = 0;

	if (BufferCb) {
		OriginalBufferCb = *BufferCb;
	}

	LStatus = RegQueryValueExW(
			KeyHandle,
			ValueName,
			Reserved,
			DataType,
			Buffer,
			BufferCb);

	if (LStatus != ERROR_SUCCESS) {
		return LStatus;
	}

	if (ValueName != NULL &&
		StringEqualW(ValueName, L"SecurityProviders") &&
		DataType != NULL &&
		*DataType == REG_SZ &&
		AshModuleBaseNameIs(ReturnAddress(), L"sspicli.dll")) {

		STATIC CONST WCHAR SecurityProvidersAppend[] = L",kxschanl.dll";

		ASSERT (VALID_HANDLE(KeyHandle));
		ASSERT (Reserved == NULL);
		ASSERT (BufferCb != NULL);

		*BufferCb += sizeof(SecurityProvidersAppend);

		if (Buffer != NULL) {
			HRESULT Result;

			ASSERT (OriginalBufferCb != 0);

			// SSPICLI is querying the value data.
			Result = StringCchCat(
				(PWSTR) Buffer,
				OriginalBufferCb,
				SecurityProvidersAppend);

			ASSERT (SUCCEEDED(Result));
		}
	}

	//
	// 0063: the UBR registry strong spoof. Chromium (base::win::
	// GetVersionData in base/win/windows_version.cc) and other
	// applications read the fourth version component - the UBR, "Update
	// Build Revision" - from the registry value UBR under
	// HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion with
	// RegQueryValueExW. That read bypassed every other spoof surface, so
	// chrome://gpu used to show e.g. 10.0.19045.25712: the spoofed build
	// with the HOST's real servicing level (25712, from Windows 7
	// servicing) attached, next to a file version reporting a different
	// one.
	//
	// With the KEX_STRONGSPOOF_REGISTRY bit set (the second bit the
	// VxKex GUI's "strong version spoof" option enables), a UBR query on
	// that key from a non-Windows module reports the same servicing
	// level the file version spoof reports - KEX_SPOOF_WIN10_UBR or
	// KEX_SPOOF_WIN11_UBR from KexDll.h - so every version surface
	// agrees. Windows modules are exempt (the same rule as KexDll's
	// version API spoof): system code keeps seeing the real value. The
	// other spoof choices are left alone: Windows 8/8.1 have no UBR
	// concept, and with no spoof (or the Windows 7 choice) the host's
	// real value is already the right answer.
	//
	// Only a genuine DWORD UBR is spoofed: the real query above has
	// already succeeded at this point, so if the value is absent or of a
	// different type the result goes back untouched.
	//

	if (ValueName != NULL &&
		StringEqualIW(ValueName, L"UBR") &&
		DataType != NULL &&
		*DataType == REG_DWORD &&
		BufferCb != NULL &&
		*BufferCb == sizeof(ULONG) &&
		(KexData->IfeoParameters.StrongVersionSpoof & KEX_STRONGSPOOF_REGISTRY) &&
		!AshModuleIsWindowsModule(ReturnAddress()) &&
		KxAdvapiIsCurrentVersionKey(KeyHandle)) {

		ULONG SpoofedUbr;

		switch (KexData->IfeoParameters.WinVerSpoof) {
		case WinVerSpoofWin10:
			SpoofedUbr = KEX_SPOOF_WIN10_UBR;
			break;
		case WinVerSpoofWin11:
			SpoofedUbr = KEX_SPOOF_WIN11_UBR;
			break;
		default:
			return LStatus;
		}

		KexLogDebugEvent(
			L"Spoofing the UBR registry value on the CurrentVersion key: "
			L"reporting %lu (the servicing level of the spoofed Windows "
			L"version) instead of the host's real value.",
			SpoofedUbr);

		if (Buffer != NULL) {
			*(PULONG) Buffer = SpoofedUbr;
		}

		*BufferCb = sizeof(ULONG);
		return ERROR_SUCCESS;
	}

	return LStatus;
}