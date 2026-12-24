///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     ashinit.c
//
// Abstract:
//
//     This file contains helper routines for app-specific hacks.
//
// Author:
//
//     vxiiduu (30-Apr-2026)
//
// Environment:
//
//     Native mode
//
// Revision History:
//
//     vxiiduu              16-Feb-2024  Initial creation.
//     vxiiduu              30-Apr-2026  Add Deno environment variable hack
//     vxiiduu              30-Apr-2026  Move early ASH initialization from
//                                       DllMain to AshInitialize
//     vxiiduu              23-Jun-2026  Added generic statically linked Qt6
//                                       detection.
//     vxiiduu              28-Jun-2026  Add Godot detection and app specific
//                                       hack to disable Vulkan.
//     vxiiduu              14-Nov-2026  Remove DirectX rewrites if WDDM2
//                                       backport is installed on the system.
//     vxiiduu              02-Dec-2026  Change Godot ASH to set a flag instead.
//                                       Vulkan dll blocking moved to ashdetec.c
//                                       and dllnotif.c
//     badrelmers              21-Dec-2026  Add Zed ASH: select the Windows 10
//                                       DWrite for zed.exe (gpui requires
//                                       IDWriteFactory5).
//     badrelmers              27-Dec-2026  0027: the Zed DWrite hack now
//                                       covers the whole gpui family -
//                                       rscode.exe (VS Code's workbench
//                                       rebuilt in Rust on gpui) died with
//                                       the same E_NOINTERFACE panic
//                                       because only "zed.exe" was matched.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kexdllp.h"

STATIC BOOLEAN AshDoesImageContainSection(
	IN	PVOID	ModuleBase,
	IN	PCSTR	Section)
{
	PIMAGE_NT_HEADERS NtHeaders;
	ANSI_STRING SectionName;
	PIMAGE_SECTION_HEADER SectionHeader;

	NtHeaders = RtlImageNtHeader(ModuleBase);
	ASSERT (NtHeaders != NULL);

	if (NtHeaders == NULL) {
		return FALSE;
	}

	RtlInitAnsiString(&SectionName, Section);

	SectionHeader = KexRtlSectionTableFromName(NtHeaders, &SectionName);

	return (SectionHeader != NULL) ? TRUE : FALSE;
}

//
// Statically linked Qt6 applications tend to have a .qtmimed PE section in their
// EXE file. We can check for this section to determine that an application has
// statically-linked Qt6.
//
STATIC BOOLEAN AshIsStaticallyLinkedQt6Image(
	IN	PVOID	ModuleBase)
{
	return AshDoesImageContainSection(ModuleBase, ".qtmimed");
}

//
// Godot games have a "pck" section.
//
STATIC BOOLEAN AshIsGodotImage(
	IN	PVOID	ModuleBase)
{
	return AshDoesImageContainSection(ModuleBase, "pck");
}

//
// Zig programs *seem* to always have a non-standard .buildid section.
//
STATIC BOOLEAN AshIsZigImage(
	IN	PVOID	ModuleBase)
{
	return AshDoesImageContainSection(ModuleBase, ".buildid");
}

//
// 0027: Zed-family (gpui) process detection. The Zed editor, rscode
// (VS Code's workbench rebuilt in Rust on the same gpui framework), and
// Zed's helper binaries all build on gpui's Windows platform, whose
// DirectWriteTextSystem requires IDWriteFactory5 from DWriteCreateFactory
// (see the APPSPECIFICHACK below). Matching the one product name "zed.exe"
// left rscode.exe dying on the Windows 7 dwrite with
// E_NOINTERFACE (0x80004002); the whole family gets the Windows 10
// DWrite now.
//

STATIC BOOLEAN AshIsGpuiProcess(
	VOID)
{
	STATIC CONST PCWSTR GpuiProcessNames[] = {
		L"zed.exe",
		L"zed_editor.exe",
		L"zed_cli.exe",
		L"zed_builder.exe",
		L"rscode.exe",
	};

	ULONG Index;

	for (Index = 0; Index < ARRAYSIZE(GpuiProcessNames); ++Index) {
		if (AshExeBaseNameIs(GpuiProcessNames[Index])) {
			return TRUE;
		}
	}

	return FALSE;
}

//
// This is called from DllMain before any app's DLLs are loaded.
//
VOID AshInitialize(
	VOID)
{
	NTSTATUS Status;
	UNICODE_STRING VariableName;
	UNICODE_STRING VariableValue;

	if (KexData->IfeoParameters.DisableAppSpecific) {
		if (KexData->Flags & KEXDATA_FLAG_WDDM2) {
			// WDDM2 is a special case because it's not really an "app" but a system-wide
			// extension. Breaking it because of "no app specific hacks" is unhelpful.
			goto Wddm2Installed;
		} else {
			return;
		}
	}

	if (!(KexData->Flags & KEXDATA_FLAG_QT6) &&
		AshIsStaticallyLinkedQt6Image(NtCurrentPeb()->ImageBaseAddress)) {

		//
		// APPSPECIFICHACK: Usually Qt6 applications get Win10 DWrite based on
		// detection of loaded Qt6 DLLs. Some applications have statically linked
		// Qt6 so we need to handle it specifically.
		//

		AshSetIsQt6Process();
	}

	if (AshIsGodotImage(NtCurrentPeb()->ImageBaseAddress)) {
		//
		// APPSPECIFICHACK: Godot games use Vulkan, which can cause crashes on some
		// Intel graphics drivers. Set a flag so that we can block the load of the
		// Intel Vulkan driver later.
		//

		KexLogInformationEvent(L"App-Specific Hack applied for Godot");
		KexData->Flags |= KEXDATA_FLAG_GODOT;
	}

	if (AshIsZigImage(NtCurrentPeb()->ImageBaseAddress)) {
		KexLogInformationEvent(L"App-Specific Hack applied for Zig");
		KexData->Flags |= KEXDATA_FLAG_CONDRV_EMULATION;
	}

	if (AshExeBaseNameIs(L"node.exe")) {
		//
		// APPSPECIFICHACK: Node.js requires this environment variable, otherwise it
		// will refuse to run, stating Windows 10 is required. Spoofing Windows version
		// to Windows 10 causes the application to crash; therefore, this environment
		// variable spoof is the best way to make it work.
		//

		KexLogInformationEvent(L"App-Specific Hack applied for Node.js");
		RtlInitConstantUnicodeString(&VariableName, L"NODE_SKIP_PLATFORM_CHECK");
		RtlInitConstantUnicodeString(&VariableValue, L"1");
		RtlSetEnvironmentVariable(NULL, &VariableName, &VariableValue);
	} else if (AshExeBaseNameIs(L"python.exe")) {
		//
		// APPSPECIFICHACK: Newer Python versions will, when run interactively, display
		// the warning message "warning: can't use pyrepl: Windows 10 TH2 or later required".
		// We can set PYTHON_BASIC_REPL=1 to remove the warning and make Python not use
		// ANSI escape sequences.
		//

		if (KexData->IfeoParameters.WinVerSpoof < WinVerSpoofWin10) {
			KexLogInformationEvent(L"App-Specific Hack applied for Python");
			RtlInitConstantUnicodeString(&VariableName, L"PYTHON_BASIC_REPL");
			RtlInitConstantUnicodeString(&VariableValue, L"1");
			RtlSetEnvironmentVariable(NULL, &VariableName, &VariableValue);
		}
	} else if (AshExeBaseNameIs(L"cavalry.exe")) {
		UNICODE_STRING RewriteEntry;

		//
		// APPSPECIFICHACK: Cavalry bundles its own icuuc.dll which is newer than the
		// version present in Windows 10 (which VxKex includes). Remove icuuc from the
		// DLL rewrite list to solve this problem.
		//

		KexLogInformationEvent(L"App-Specific Hack applied for Cavalry");
		RtlInitConstantUnicodeString(&RewriteEntry, L"icuuc");
		Status = KexRemoveDllRewriteEntry(&RewriteEntry);
		ASSERT (NT_SUCCESS(Status));

		Status = AshSetIsQt6Process();
		ASSERT (NT_SUCCESS(Status));

		// Do not use Win10 DWrite; I have heard reports it causes "weird" text.
		Status = AshSelectDWriteImplementation(DWriteNoImplementation);
		ASSERT (NT_SUCCESS(Status));
	} else if (AshIsGpuiProcess()) {
		//
		// APPSPECIFICHACK: Zed's gpui Windows platform requires
		// IDWriteFactory5 (font sets, in-memory font loading) from
		// DWriteCreateFactory. Windows 7's dwrite.dll answers
		// E_NOINTERFACE, and the editor panics during startup with
		// "failed to initialize Windows platform: Error creating
		// DirectWriteTextSystem". The Windows 10 DWrite implementation
		// shipped with VxKex (dwrw10.dll, build 17763) provides the
		// complete factory surface, the same one VxKex already selects
		// for Qt6 and Chromium processes.
		//
		// 0027: the hack used to match only "zed.exe". rscode
		// (RSCode-1.151.0.5, VS Code's workbench rebuilt in Rust on the
		// same gpui framework - see its backtrace naming
		// crates\gpui_platform\src\gpui_platform.rs) dies the same death:
		// its log shows dwrw10.dll never mapped, no "App-Specific Hack
		// applied" entry, and the panic "failed to initialize Windows
		// platform: Error creating DirectWriteTextSystem. Caused by: No
		// such interface supported (0x80004002)". Every gpui-family
		// process needs the same Windows 10 DWrite, so the match now
		// covers the family (zed.exe, rscode.exe, and Zed's helper
		// binaries zed_editor.exe / zed_cli.exe / zed_builder.exe) rather
		// than the one product name.
		//

		KexLogInformationEvent(
			L"App-Specific Hack applied for %s (gpui process, Windows 10 DWrite)",
			KexData->ImageBaseName.Buffer);

		Status = AshSelectDWriteImplementation(DWriteWindows10Implementation);
		ASSERT (NT_SUCCESS(Status));
	} else if (KexRtlCurrentProcessBitness() == 64 &&
			   AshExeBaseNameIs(L"NieR Replicant ver.1.22474487139.exe")) {

		UNICODE_STRING RewriteEntry;

		//
		// APPSPECIFICHACK: NieR:Replicant tries to resolve MFCreateDXGIDeviceManager
		// from both MFPlat.dll and MshtmlMedia.dll. If it finds it in MFPlat, it uses
		// an alternate Win8+ code path, which causes a cutscene softlock.
		//
		// In order to fix this we will remove the MFPlat redirection from the DLL
		// rewrite list.
		//

		KexLogInformationEvent(L"App-Specific Hack applied for NieR Replicant");
		RtlInitConstantUnicodeString(&RewriteEntry, L"MFPlat");
		Status = KexRemoveDllRewriteEntry(&RewriteEntry);
		ASSERT (NT_SUCCESS(Status));
	}

	// APPSPECIFICHACK: Detect Chromium based on EXE exports.
	AshPerformChromiumDetectionFromModuleExports(NtCurrentPeb()->ImageBaseAddress);

	//
	// Avoid conflicting with the Windows 7 WDDM2 backport by eazyblack. If it's installed,
	// remove DirectX-related DLL rewrites.
	//
	// This is run after all other ASH code so that it can remove entries added on a per-
	// program basis as well.
	//

	if (KexData->Flags & KEXDATA_FLAG_WDDM2) {
		STATIC CONST UNICODE_STRING Wddm2DoNotRewriteDlls[] = {
			RTL_CONSTANT_STRING(L"d3d11"),
			RTL_CONSTANT_STRING(L"d3d12"),
			RTL_CONSTANT_STRING(L"dxgi"),
			RTL_CONSTANT_STRING(L"d2d1"),
			RTL_CONSTANT_STRING(L"DWrite"),
		};

		ULONG Index;

Wddm2Installed:
		for (Index = 0; Index < ARRAYSIZE(Wddm2DoNotRewriteDlls); ++Index) {
			Status = KexRemoveDllRewriteEntry(&Wddm2DoNotRewriteDlls[Index]);
			ASSERT (NT_SUCCESS(Status) || Status == STATUS_STRING_MAPPER_ENTRY_NOT_FOUND);

			if (NT_SUCCESS(Status)) {
				KexLogDebugEvent(
					L"Removed %wZ.dll from rewrite list due to presence of WDDM 2.0",
					&Wddm2DoNotRewriteDlls[Index]);
			}
		}
	}
}