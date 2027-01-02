///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     module.c
//
// Abstract:
//
//     Thjs file contains functions related to DLL loading.
//     The main purpose of the files in here is to rewrite the names of DLLs
//     which the application requests to dynamically load.
//
// Author:
//
//     Author (10-Feb-2024)
//
// Environment:
//
//     Win32 mode.
//
// Revision History:
//
//     vxiiduu              10-Feb-2024    Initial creation.
//     vxiiduu              02-Mar-2024    Fix GetModuleHandleExW logging when
//										   GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
//										   flag is passed.
//     vxiiduu              13-Mar-2024    Move most of the code here to kexldr.
//     vxiiduu              13-May-2025    Make Chromium compat code respect the
//                                         IfeoParameters->DisableAppSpecific value.
//     vxiiduu              02-May-2026    The KexLdrShouldRewriteDll flag is now
//                                         cleared inside KexLdrLoadDll. Remove code
//                                         from KxBase which clears the flag.
//     vxiiduu              02-May-2026    Move Ext_GetProcAddress to here.
//                                         Hide VirtualAlloc2 from apps by default.
//     badrelmers           02-Jan-2027    0066: Ext_GetProcAddress translates
//                                         the four uxtheme dark-mode ordinals
//                                         (104/132/133/135) into the named
//                                         KxUser exports - the fix for the
//                                         Chrome version-spoof crash (the
//                                         ordinals used to hit arbitrary
//                                         user32 forwarders with mismatched
//                                         calling conventions).
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxbasep.h"
#include <KexW32ML.h>
#include <Shlwapi.h>

//
// The TebExtension->KexLdrShouldRewriteDll flag tells KexDll that an Ext_* module
// function was called. It causes KexDll to rewrite the DLL names which the Ext_*
// module functions have received.
//
// KexDll functions are responsible for clearing the flag.
//

KXBASEAPI HMODULE WINAPI Ext_GetModuleHandleA(
	IN	PCSTR	ModuleName)
{
	KexCurrentTebExtension()->KexLdrShouldRewriteDll = TRUE;
	return GetModuleHandleA(ModuleName);
}

KXBASEAPI HMODULE WINAPI Ext_GetModuleHandleW(
	IN	PCWSTR	ModuleName)
{
	//
	// APPSPECIFICHACK: Chromium-based software uses a bootleg knockoff version of
	// GetProcAddress that fails miserably and crashes the whole app when we rewrite
	// NTDLL, because their shitty implementation doesn't work properly with
	// the export forwarders in KxNt. Neither does it properly work with stubs,
	// because they actually scan the instruction code of system calls.
	//

	unless (KexData->IfeoParameters.DisableAppSpecific) {
		if ((KexData->Flags & KEXDATA_FLAG_CHROMIUM) &&
			ModuleName != NULL &&
			StringEqual(ModuleName, L"ntdll.dll")) {

			KexLogDebugEvent(L"Not rewriting NTDLL for Chromium compatibility");
			return (HMODULE) KexData->SystemDllBase;
		}
	}

	KexCurrentTebExtension()->KexLdrShouldRewriteDll = TRUE;
	return GetModuleHandleW(ModuleName);
}

KXBASEAPI BOOL WINAPI Ext_GetModuleHandleExA(
	IN	ULONG	Flags,
	IN	PCSTR	ModuleName,
	OUT	HMODULE	*ModuleHandleOut)
{
	KexCurrentTebExtension()->KexLdrShouldRewriteDll = TRUE;
	return GetModuleHandleExA(Flags, ModuleName, ModuleHandleOut);
}

KXBASEAPI BOOL WINAPI Ext_GetModuleHandleExW(
	IN	ULONG	Flags,
	IN	PCWSTR	ModuleName,
	OUT	HMODULE	*ModuleHandleOut)
{
	KexCurrentTebExtension()->KexLdrShouldRewriteDll = TRUE;
	return GetModuleHandleExW(Flags, ModuleName, ModuleHandleOut);
}

KXBASEAPI HMODULE WINAPI Ext_LoadLibraryA(
	IN	PCSTR	FileName)
{
	KexCurrentTebExtension()->KexLdrShouldRewriteDll = TRUE;
	return LoadLibraryA(FileName);
}

KXBASEAPI HMODULE WINAPI Ext_LoadLibraryW(
	IN	PCWSTR	FileName)
{
	KexCurrentTebExtension()->KexLdrShouldRewriteDll = TRUE;
	return LoadLibraryW(FileName);
}

KXBASEAPI HMODULE WINAPI Ext_LoadLibraryExA(
	IN	PCSTR	FileName,
	IN	HANDLE	FileHandle,
	IN	ULONG	Flags)
{
	KexCurrentTebExtension()->KexLdrShouldRewriteDll = TRUE;
	return LoadLibraryExA(FileName, FileHandle, Flags);
}

KXBASEAPI HMODULE WINAPI Ext_LoadLibraryExW(
	IN	PCWSTR	FileName,
	IN	HANDLE	FileHandle,
	IN	ULONG	Flags)
{
	KexCurrentTebExtension()->KexLdrShouldRewriteDll = TRUE;
	return LoadLibraryExW(FileName, FileHandle, Flags);
}

//
// 0066: The uxtheme dark-mode family is exposed by Windows by ORDINAL
// only (104 RefreshImmersiveColorPolicyState, 132 ShouldAppsUseDarkMode,
// 133 AllowDarkModeForWindow, 135 SetPreferredAppMode), and Chromium 118+
// and Electron resolve it exactly that way (base/win/dark_mode_support.cc
// - the well-known win32-darkmode technique). Under VxKex, uxtheme.dll
// resolves to kxuser, whose ordinal space is auto-assigned and unrelated
// to uxtheme's, so an untranslated ordinal lookup returns an arbitrary
// USER32 FORWARDER with a different calling convention - the Chrome 159
// "version spoof" crash: Chromium called user32!CascadeChildWindows as
// SetPreferredAppMode, the extra RET 4 left the stack unbalanced, and
// startup died at chrome.dll+0x16A2D7F reading 0x12D82 in every spoofed
// run. (The version gate in Chromium's resolver - Win10 1809+ - is why
// "no spoof" never crashed.)
//
// kxuser implements the family and exports it BY NAME (uxtheme.c and
// kxuser.def); this table translates the ordinal to that name. The name
// probe is also the module identity check: only kxuser exports these
// names (the real uxtheme.dll has them by ordinal only, and nothing else
// exports them at all), so an ordinal query against any other module
// falls through to the plain ordinal lookup unchanged.
//
// Ordinal pins in kxuser.def cannot be used instead: the ~2350
// user32/uxtheme forwarder pragmas occupy a contiguous auto-assigned
// ordinal range covering 104-135, and a pinned ordinal inside that range
// is a duplicate (LNK1121).
//

typedef struct _KXBASE_UXTHEME_ORDINAL_EXPORT {
	WORD	Ordinal;
	PCSTR	ExportName;
} KXBASE_UXTHEME_ORDINAL_EXPORT, *PKXBASE_UXTHEME_ORDINAL_EXPORT;

STATIC CONST KXBASE_UXTHEME_ORDINAL_EXPORT UxThemeOrdinalExports[] = {
	{ 104,	"RefreshImmersiveColorPolicyState" },
	{ 132,	"ShouldAppsUseDarkMode" },
	{ 133,	"AllowDarkModeForWindow" },
	{ 135,	"SetPreferredAppMode" },
};

// Note: A stubbed or extended GetProcAddress is required for Themida to function.
// Do not remove this.
KXBASEAPI FARPROC WINAPI Ext_GetProcAddress(
	IN	HMODULE	ModuleHandle,
	IN	PCSTR	ProcedureName)
{
	FARPROC ProcedureAddress;

	//
	// Hide VirtualAlloc2 from code which uses dynamic linking.
	// Most apps which want VirtualAlloc2 want to use the placeholder API
	// and if they find both VirtualAlloc and MapViewOfFile3 then they will
	// attempt to use placeholders which are not supported in VxKex.
	//
	// Examples of apps that do this: Chromium, .NET runtime.
	//

	if ((ULONG_PTR) ProcedureName > 0xFFFF &&
		StringEqualIA(ProcedureName, "VirtualAlloc2")) {

		KexLogInformationEvent(L"VirtualAlloc2 hidden from application");
		return NULL;
	}

	//
	// 0066: translate the uxtheme dark-mode ordinals to the named kxuser
	// exports. Only these four ordinals are examined; every other ordinal
	// (and every name) lookup is untouched.
	//

	if ((ULONG_PTR) ProcedureName <= 0xFFFF) {
		ULONG Index;

		for (Index = 0; Index < ARRAYSIZE(UxThemeOrdinalExports); ++Index) {
			if ((ULONG_PTR) ProcedureName ==
				(ULONG_PTR) UxThemeOrdinalExports[Index].Ordinal) {

				ProcedureAddress = GetProcAddress(
					ModuleHandle,
					UxThemeOrdinalExports[Index].ExportName);

				if (ProcedureAddress != NULL) {
					KexLogInformationEvent(
						L"Translated the uxtheme ordinal %lu into the named "
						L"export \"%hs\" of the module (the uxtheme dark-mode "
						L"family is ordinal-only in Windows; KxUser, which "
						L"uxtheme.dll resolves to under VxKex, exports it "
						L"by name).",
						(ULONG) (ULONG_PTR) ProcedureName,
						UxThemeOrdinalExports[Index].ExportName);

					return ProcedureAddress;
				}

				break;
			}
		}

		//
		// 0067: an ordinal query which is not one of the four translated
		// uxtheme ordinals must not be answered from KxUser's auto-assigned
		// forwarder ordinals - those are unrelated functions with arbitrary
		// calling conventions, and calling one corrupts the caller's stack
		// (the Chrome version-spoof crash was exactly that; see the 0066
		// comment above). KxUser is identified by probing for a named export
		// only KxUser has - GetDpiForSystem, which the Windows 7 user32
		// predates and no other module serves. The probe failing means the
		// module is not KxUser and the ordinal lookup proceeds unchanged
		// (e.g. against the genuine ntdll or the genuine user32).
		//
		// Ordinal 2521 is exempt: KxUser genuinely exports
		// GetProcessUIContextInformation there (kxuser.def, NONAME), so the
		// plain ordinal lookup below answers it correctly.
		//

		if (ProcedureName != NULL &&
			(ULONG_PTR) ProcedureName != 2521 &&
			GetProcAddress(ModuleHandle, "GetDpiForSystem") != NULL) {

			KexLogInformationEvent(
				L"Refused to resolve ordinal %lu from KxUser: the ordinal "
				L"falls into KxUser's auto-assigned forwarder range, whose "
				L"functions have unrelated calling conventions. Returning "
				L"NULL so the caller keeps its failure path.",
				(ULONG) (ULONG_PTR) ProcedureName);

			SetLastError(ERROR_PROC_NOT_FOUND);
			return NULL;
		}
	}

	ProcedureAddress = GetProcAddress(ModuleHandle, ProcedureName);

	//
	// 0067: the Chromium compatibility hack in Ext_GetModuleHandleW hands
	// Chromium processes the GENUINE ntdll for "ntdll.dll" (their sandbox
	// machinery cannot cope with KxNt's export forwarders). The genuine
	// Windows 7 ntdll lacks the Windows 8.1+/10 exports those processes
	// then resolve dynamically - RtlGetDeviceFamilyInfoEnum, which
	// Chrome 159 resolves on its Windows-11 tablet-mode path
	// (base/win/win_util.cc, PCHECK), being the one that crashed the
	// Windows 11 spoof. KexDll implements those exports and KxNt forwards
	// to them, so when a NAME lookup against the genuine ntdll fails, the
	// same name is answered from KexDll - exactly what the query would
	// have received through KxNt without the hack.
	//

	if (ProcedureAddress == NULL &&
		ModuleHandle == (HMODULE) KexData->SystemDllBase &&
		(ULONG_PTR) ProcedureName > 0xFFFF) {

		ProcedureAddress = GetProcAddress(
			(HMODULE) KexData->KexDllBase,
			ProcedureName);

		if (ProcedureAddress != NULL) {
			KexLogInformationEvent(
				L"Served the Windows 8+/10 export \"%hs\" from KexDll for a "
				L"query against the genuine ntdll (the Chromium compatibility "
				L"hack in GetModuleHandle hands Chromium processes the real "
				L"ntdll, which predates these exports).",
				ProcedureName);

			return ProcedureAddress;
		}
	}

	return ProcedureAddress;
}

KXBASEAPI HMODULE WINAPI LoadPackagedLibrary(
	IN	PCWSTR	LibFileName,
	IN	ULONG	Reserved)
{
	RTL_PATH_TYPE PathType;
	ULONG Index;

	if (Reserved) {
		BaseSetLastNTError(STATUS_INVALID_PARAMETER);
		return NULL;
	}

	PathType = RtlDetermineDosPathNameType_U(LibFileName);

	if (PathType != RtlPathTypeRelative) {
		BaseSetLastNTError(STATUS_INVALID_PARAMETER);
		return NULL;
	}

	for (Index = 0; LibFileName[Index] != '\0'; ++Index) {
		if (LibFileName[Index] == '.' && LibFileName[Index+1] == '.' &&
			(LibFileName[Index+2] == '\\' || LibFileName[Index+2] == '/')) {

			BaseSetLastNTError(STATUS_INVALID_PARAMETER);
			return NULL;
		}

		do {
			++Index;
		} until (LibFileName[Index] == '\0' ||
				 LibFileName[Index] == '\\' ||
				 LibFileName[Index] == '/');
	}

	// On Windows 8 this would be the point where this function would call
	// LoadLibraryExW with the undocumented flag 0x04. However, this flag and
	// its underlying implementation inside LdrLoadDll is not present on Windows
	// 7, so we will just return an error straight away (as documented).
	RtlSetLastWin32Error(APPMODEL_ERROR_NO_PACKAGE);
	return NULL;
}

STATIC NTSTATUS BasepGetDllDirectoryProcedure(
	IN		PCSTR	ProcedureName,
	IN OUT	PPVOID	ProcedureAddress)
{
	NTSTATUS Status;

	Status = STATUS_SUCCESS;

	ASSERT (ProcedureName != NULL);
	ASSERT (ProcedureAddress != NULL);

	if (!*ProcedureAddress) {
		ANSI_STRING ProcedureNameAS;

		Status = RtlInitAnsiStringEx(&ProcedureNameAS, ProcedureName);
		if (!NT_SUCCESS(Status)) {
			return Status;
		}

		ASSUME (KexData->BaseDllBase != NULL);

		Status = LdrGetProcedureAddress(
			KexData->BaseDllBase,
			&ProcedureNameAS,
			0,
			ProcedureAddress);

		if (!NT_SUCCESS(Status)) {
			KexLogErrorEvent(
				L"%hs is not available on this computer\r\n\r\n"
				L"This function is only available on Windows 7 with the KB2533623 "
				L"security update.", ProcedureName);

			BaseSetLastNTError(Status);
		}
	}

	if (NT_SUCCESS(Status)) {
		ASSUME (*ProcedureAddress != NULL);
	}

	return Status;
}

KXBASEAPI DLL_DIRECTORY_COOKIE WINAPI Ext_AddDllDirectory(
	IN	PCWSTR	NewDirectory)
{
	STATIC DLL_DIRECTORY_COOKIE (WINAPI *AddDllDirectory) (PCWSTR) = NULL;

	BasepGetDllDirectoryProcedure("AddDllDirectory", (PPVOID) &AddDllDirectory);

	if (AddDllDirectory) {
		return AddDllDirectory(NewDirectory);
	} else {
		return NULL;
	}
}

KXBASEAPI BOOL WINAPI Ext_RemoveDllDirectory(
	IN	DLL_DIRECTORY_COOKIE	Cookie)
{
	STATIC BOOL (WINAPI *RemoveDllDirectory) (DLL_DIRECTORY_COOKIE) = NULL;

	BasepGetDllDirectoryProcedure("RemoveDllDirectory", (PPVOID) &RemoveDllDirectory);

	if (RemoveDllDirectory) {
		return RemoveDllDirectory(Cookie);
	} else {
		return FALSE;
	}
}

KXBASEAPI BOOL WINAPI Ext_SetDefaultDllDirectories(
	IN	ULONG	DirectoryFlags)
{
	STATIC BOOL (WINAPI *SetDefaultDllDirectories) (ULONG) = NULL;

	BasepGetDllDirectoryProcedure("SetDefaultDllDirectories", (PPVOID) &SetDefaultDllDirectories);

	if (SetDefaultDllDirectories) {
		DirectoryFlags |= LOAD_LIBRARY_SEARCH_USER_DIRS;
		return SetDefaultDllDirectories(DirectoryFlags);
	} else {
		return FALSE;
	}
}