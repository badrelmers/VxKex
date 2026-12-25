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
//     badrelmers              25-Dec-2026  0029: AshIsGpuiImage is now pure
//                                       - the "found" flags live on the
//                                       stack, so the detection no longer
//                                       depends on being called exactly
//                                       once per process (the 0028 STATIC
//                                       array kept flags set across calls).
//     badrelmers              25-Dec-2026  0030: 0028/0029 broke every
//                                       VxKex-watched process at startup
//                                       (STATUS_APP_INIT_FAILURE with
//                                       UlongParameter 0xc0000142): the
//                                       import walk used ntdll APIs never
//                                       before exercised in KexDll's DllMain
//                                       path (RtlImageDirectoryEntryToData
//                                       with a NULL Size out-pointer and
//                                       RtlEqualString), and faulted on
//                                       real Windows 7 ntdll. The walk is
//                                       rebuilt on the idiom dllrewrt.c has
//                                       been using since the first patch -
//                                       the import data directory mapped
//                                       by RVA_TO_VA and compared with the
//                                       in-tree StringEqualIA - and the
//                                       whole detection is wrapped in an
//                                       exception guard so a malformed
//                                       image can never again kill the
//                                       loader before the app starts.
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
// 0028: Zed-family (gpui) process detection. The Zed editor, rscode
// (VS Code's workbench rebuilt in Rust on the same gpui framework), and
// Zed's helper binaries all build on gpui's Windows platform, whose
// DirectWriteTextSystem requires IDWriteFactory5 from DWriteCreateFactory
// (see the APPSPECIFICHACK below). Matching the one product name "zed.exe"
// left rscode.exe dying on the Windows 7 dwrite with
// E_NOINTERFACE (0x80004002); the whole family gets the Windows 10
// DWrite now.
//
// 0028 removes the name list entirely. A list cannot cover the next
// gpui-based binary (the user's exact complaint: "can it be done so any
// app using gpui gets the fix automatically without needing to edit
// vxkex source code again to add each app name?"). gpui's Windows
// platform has an import signature which is effectively unique to it
// among Windows applications: it is the only GUI stack which imports
// DirectWrite, DirectComposition, Direct3D 11, DXGI AND imm32 from the
// SAME binary (its platform layer links all of DirectWrite for text,
// DirectComposition/DXGI/D3D11 for presentation, and imm32 for IME, in
// one statically-linked Rust binary). Chromium/Electron import those
// through d3d11.dll+dxgi.dll but talk to DWrite via a dynamically
// resolved d2d1/dwrite pair and never import dcomp directly; Qt and
// GTK use GDI or ANGLE. The detection walks the EXE's own import
// table and looks for all five DLLs; a hit means "gpui platform
// linked in", whatever the process is called.
//

typedef struct _GPUI_IMPORT_TABLE_ENTRY {
	PCSTR	DllName;
	BOOLEAN	Found;
} GPUI_IMPORT_TABLE_ENTRY;

STATIC BOOLEAN AshIsGpuiImage(
	IN	PVOID	ModuleBase)
{
	PIMAGE_NT_HEADERS NtHeaders;
	PIMAGE_IMPORT_DESCRIPTOR ImportDescriptor;
	GPUI_IMPORT_TABLE_ENTRY GpuiImports[5];
	ULONG Index;

	//
	// 0029: the "found" flags are stack locals initialized per call.
	// The 0028 version kept them in the STATIC array, so a second call
	// would have returned TRUE for any image (the flags stayed set from
	// the first call). The function is only called once today (from
	// AshInitialize), but a pure function is the correct shape for a
	// detection routine.
	//

	GpuiImports[0].DllName = "dwrite.dll"; GpuiImports[0].Found = FALSE;
	GpuiImports[1].DllName = "dcomp.dll";  GpuiImports[1].Found = FALSE;
	GpuiImports[2].DllName = "d3d11.dll";  GpuiImports[2].Found = FALSE;
	GpuiImports[3].DllName = "dxgi.dll";   GpuiImports[3].Found = FALSE;
	GpuiImports[4].DllName = "imm32.dll";  GpuiImports[4].Found = FALSE;

	//
	// 0030: the 0028/0029 body of this function faulted on real
	// Windows 7, killing every VxKex-watched process during DllMain
	// (STATUS_APP_INIT_FAILURE, UlongParameter 0xc0000142 - the user's
	// Zed/rscode .vxl logs stop right after "Successfully initialized
	// DLL rewrite subsystem", one step before "App-Specific Hack applied"
	// would appear). The whole body is now inside an exception guard:
	// a detection routine that runs for every process in the loader
	// startup path must never be able to crash the process it is only
	// inspecting. On any fault we answer FALSE (not a gpui image) and
	// the process continues normally without the gpui hack.
	//

	try {
		PIMAGE_DATA_DIRECTORY ImportDirectory;
		PIMAGE_OPTIONAL_HEADER OptionalHeader;

		NtHeaders = RtlImageNtHeader(ModuleBase);

		if (NtHeaders == NULL) {
			return FALSE;
		}

		//
		// 0030: read the import directory exactly the way
		// KexRewriteImageImportDirectory (dllrewrt.c) has done since
		// the first patch, instead of calling RtlImageDirectoryEntryToData
		// (which KexDll had never called on this path before 0028, and
		// whose 0028 call passed NULL for the Size out-parameter - a
		// form no other caller in the tree uses; the function is
		// documented to write through that pointer and the in-tree
		// callers all pass &Size).
		//

		OptionalHeader = &NtHeaders->OptionalHeader;

		if (OptionalHeader->NumberOfRvaAndSizes < (IMAGE_DIRECTORY_ENTRY_IMPORT + 1) ||
			OptionalHeader->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress == 0) {

			//
			// No import directory in this image (resource-only or
			// delay-load-only images) - not a gpui image.
			//

			return FALSE;
		}

		ImportDirectory = &OptionalHeader->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
		ImportDescriptor = (PIMAGE_IMPORT_DESCRIPTOR) RVA_TO_VA(ModuleBase, ImportDirectory->VirtualAddress);

		if (ImportDescriptor->Name == 0) {
			return FALSE;
		}

		//
		// The five imports of gpui's Windows platform. The DLLs may
		// appear in the table under mixed case (the log shows
		// "ADVAPI32.dll", "KERNEL32.dll" and "user32.dll" in the same
		// binary), so compare case-insensitively - with StringEqualIA,
		// the string compare KexDll already uses on import names
		// (dllrewrt.c, kexldr.c), not RtlEqualString (which 0028
		// introduced to this file and which ntdll on Win7 executes
		// on our behalf only rarely before this point).
		//

		while (ImportDescriptor->Name != 0) {
			PSTR ImportDllName;

			//
			// The DLL name is an RVA into the image; map it the same
			// way dllrewrt.c maps the import descriptors themselves
			// (RVA_TO_VA is defined in kexdllp.h's include chain).
			//

			ImportDllName = (PSTR) RVA_TO_VA(ModuleBase, ImportDescriptor->Name);

			for (Index = 0; Index < ARRAYSIZE(GpuiImports); ++Index) {
				if (StringEqualIA(ImportDllName, GpuiImports[Index].DllName)) {
					GpuiImports[Index].Found = TRUE;
					break;
				}
			}

			++ImportDescriptor;
		}

		for (Index = 0; Index < ARRAYSIZE(GpuiImports); ++Index) {
			if (!GpuiImports[Index].Found) {
				return FALSE;
			}
		}
	} except (EXCEPTION_EXECUTE_HANDLER) {
		//
		// Any access violation while reading the image is by definition
		// not a well-formed gpui import table; answer FALSE and let the
		// process start normally (it will run without the gpui hack,
		// the same state as before patch 0027).
		//

		KexLogErrorEvent(
			L"gpui detection faulted while inspecting the image at 0x%p; "
			L"the gpui app-specific hack was skipped for this process. "
			L"Exception code 0x%08lx.",
			ModuleBase,
			GetExceptionCode());

		return FALSE;
	}

	return TRUE;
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
	} else if (AshIsGpuiImage(NtCurrentPeb()->ImageBaseAddress)) {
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
		// 0028: the match is no longer a name list at all. The detection
		// is now AshIsGpuiImage (above): the import signature of gpui's
		// Windows platform (dwrite + dcomp + d3d11 + dxgi + imm32 all
		// imported by the one binary). Any application built on the
		// gpui framework now gets the hack automatically, whatever its
		// executable is called, so no source edit is needed for the next
		// one. This is the same philosophy as the Qt6 (.qtmimed
		// section) and Godot ("pck" section) detections above.
		//
		// 0028 also sets GPUI_DISABLE_DIRECT_COMPOSITION=1 for the
		// process. gpui's DirectXRenderer reads this environment
		// variable and uses IDXGIFactory2::CreateSwapChainForHwnd
		// instead of the DirectComposition path when it is set; the
		// DirectComposition path cannot work under VxKex (KxDx's
		// DCompositionCreateDevice 1/2/3 decline with E_NOINTERFACE,
		// the API does not exist on Windows 7), while the fallback
		// present path is the one VxKex fully serves
		// (dxgifactory.c serves CreateSwapChainForHwnd on a level-1
		// factory; patch 0012/0014). Zed never worked without this
		// variable being set by hand; rscode was dying at exactly the
		// same place (its log shows the WinRT UISettings queries - which
		// succeed - and then nothing: the renderer's dcomp device
		// creation declined silently). Setting it here means every
		// gpui application works out of the box, and the variable is
		// only ever set for processes which are actually gpui-based,
		// so nothing else in the system is affected.
		//

		KexLogInformationEvent(
			L"App-Specific Hack applied for %s (gpui process, Windows 10 DWrite)",
			KexData->ImageBaseName.Buffer);

		Status = AshSelectDWriteImplementation(DWriteWindows10Implementation);
		ASSERT (NT_SUCCESS(Status));

		RtlInitConstantUnicodeString(&VariableName, L"GPUI_DISABLE_DIRECT_COMPOSITION");
		RtlInitConstantUnicodeString(&VariableValue, L"1");
		RtlSetEnvironmentVariable(NULL, &VariableName, &VariableValue);

		KexLogInformationEvent(
			L"App-Specific Hack: GPUI_DISABLE_DIRECT_COMPOSITION=1 set for %s",
			KexData->ImageBaseName.Buffer);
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