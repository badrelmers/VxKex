///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     ashcrsup.c
//
// Abstract:
//
//     This file contains routines which detect Chromium-based browsers and
//     frameworks.
//
// Author:
//
//     vxiiduu (16-Mar-2024)
//
// Environment:
//
//     Native mode
//
// Revision History:
//
//     vxiiduu              16-Mar-2024  Initial creation.
//     vxiiduu              29-Nov-2025  Detect Deno and Node.js as Chromium processes
//     vxiiduu              22-Nov-2026  Add code to override SystemFunction036
//     badrelmers           30-Dec-2026  0058: append --disable-direct-composition
//                                       to the command line of every Chromium
//                                       process (161+ CHECK-crashes the GPU
//                                       process without it; see
//                                       AshAppendCommandLineSwitch).
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kexdllp.h"

//
// 0058: append a switch to this process's own command line.
//
// Chromium 161 made DirectComposition a hard requirement of the GPU process:
// TryInitializeDirectComposition (ui/gl/direct_composition_support.cc) loads
// dcomp.dll, resolves DCompositionCreateDevice3 and CHECK-crashes the GPU
// process unless every step succeeds - "On Windows versions Chromium supports,
// dxgi.dll, dcomp.dll, DCompositionCreateDevice3 ... will always be present".
// Under VxKex, "dcomp.dll" is kxdx, whose DCompositionCreateDevice3 answers
// E_NOINTERFACE, so every GPU process of Chromium 161+ dies at startup; after
// the retry loop Chromium gives up and relaunches the GPU process with
// --use-gl=disabled - the whole browser falls back to software rendering
// (confirmed in the field: six GPU process logs each ending at the dcomp
// refusal, the seventh running with --use-gl=disabled).
//
// The same function checks --disable-direct-composition BEFORE any of the
// CHECKs and returns cleanly, leaving the GPU process on the pre-161
// presentation path (ANGLE window surface + legacy swap chain through the
// real dxgi) - exactly the path which works on Windows 7 with GPU compositing,
// with translucent windows handled by the 0055 guard. Chromium's own switch
// propagation list (kGLSwitchesCopiedFromGpuProcessHostArray) carries this
// switch from the browser to the GPU process, so a user could also pass it by
// hand; appending it here makes it automatic for every Chromium process
// (browser, GPU, renderers, utilities - the detection runs from the EXE
// exports during KexDll's DllMain, before any Chrome code parses the command
// line).
//
// On Chromium 110..160 the same switch simply skips the DComp initialization
// which already fails gracefully there (they check the same switch before
// initializing), so it is safe for every version - and it is the semantically
// true statement: this machine has no DirectComposition.
//
// Mechanism: the PEB's RTL_USER_PROCESS_PARAMETERS.CommandLine is rewritten
// to a fresh process-heap buffer holding "<old> <switch>". GetCommandLineW on
// Windows 7 reads the PEB on every call (the cached BaseUnicodeCommand
// behavior is a Windows 10 kernelbase change), and Chromium parses the
// command line from GetCommandLineW in main() - long after this runs. The
// old buffer is deliberately leaked (a few hundred bytes; freeing it would
// race anything still holding a pointer into it).
//

#define ASH_CHROMIUM_NO_DCOMPOSITION_SWITCH	L"disable-direct-composition"

STATIC VOID AshAppendCommandLineSwitch(
	IN	PCWSTR	SwitchName)
{
	PPEB Peb;
	PRTL_USER_PROCESS_PARAMETERS Parameters;
	UNICODE_STRING SwitchNameString;
	UNICODE_STRING OldCommandLine;
	PWCHAR NewBuffer;
	SIZE_T NewBufferCb;

	ASSERT (SwitchName != NULL && SwitchName[0] != L'\0');

	if (SwitchName == NULL || SwitchName[0] == L'\0') {
		return;
	}

	Peb = NtCurrentPeb();
	Parameters = Peb->ProcessParameters;

	if (Parameters == NULL) {
		return;
	}

	OldCommandLine = Parameters->CommandLine;
	RtlInitUnicodeString(&SwitchNameString, SwitchName);

	if (OldCommandLine.Buffer == NULL || OldCommandLine.Length == 0 ||
		(OldCommandLine.Length & 1) != 0 ||
		SwitchNameString.Length == 0) {

		return;
	}

	//
	// If the switch is already present anywhere in the command line
	// (case-insensitive), there is nothing to do. (A substring match may
	// over-match - e.g. inside a quoted URL - in which case we skip the
	// append; harmless.)
	//

	if (RtlFindUnicodeSubstring(&OldCommandLine, &SwitchNameString, TRUE) != NULL) {
		return;
	}

	//
	// "<old> <switch>\0"
	//

	NewBufferCb = OldCommandLine.Length +
		sizeof(WCHAR) +						// separating space
		SwitchNameString.Length +
		sizeof(WCHAR);						// null terminator

	NewBuffer = (PWCHAR) RtlAllocateHeap(Peb->ProcessHeap, 0, NewBufferCb);

	if (NewBuffer == NULL) {
		KexLogWarningEvent(
			L"Could not allocate a new command line buffer; the --%ws "
			L"switch was not appended.",
			SwitchName);
		return;
	}

	KexRtlCopyMemory(NewBuffer, OldCommandLine.Buffer, OldCommandLine.Length);
	NewBuffer[OldCommandLine.Length / sizeof(WCHAR)] = L' ';
	KexRtlCopyMemory(
		(PBYTE) NewBuffer + OldCommandLine.Length + sizeof(WCHAR),
		SwitchNameString.Buffer,
		SwitchNameString.Length);
	NewBuffer[NewBufferCb / sizeof(WCHAR) - 1] = L'\0';

	Parameters->CommandLine.Buffer = NewBuffer;
	Parameters->CommandLine.Length = (USHORT) (NewBufferCb - sizeof(WCHAR));
	Parameters->CommandLine.MaximumLength = (USHORT) NewBufferCb;

	KexLogInformationEvent(
		L"Appended the --%ws switch to this process's command line "
		L"(the original command line was %lu characters long).",
		SwitchName,
		(ULONG) (OldCommandLine.Length / sizeof(WCHAR)));
}

//
// This function is called when we reach a conclusion that the current process
// either is Chromium/Electron, or has loaded a Chromium-based framework.
//
NTSTATUS AshSetIsChromiumProcess(
	VOID)
{
	NTSTATUS Status;

	ASSUME (KexData != NULL);
	ASSUME (!(KexData->Flags & KEXDATA_FLAG_CHROMIUM));

	KexData->Flags |= KEXDATA_FLAG_CHROMIUM;

	KexLogInformationEvent(L"Detected Chromium, applying compatibility fixes");

	//
	// 0058: opt out of DirectComposition for every Chromium process.
	// Chromium 161+ CHECK-crashes its GPU process when DComp is unavailable
	// (it always is under VxKex) and then falls back to full software
	// rendering; --disable-direct-composition makes it take the supported
	// no-DComp path instead, keeping GPU compositing (ANGLE window surface +
	// legacy swap chain). Harmless on 110..160. See
	// AshAppendCommandLineSwitch above for the full story.
	//

	unless (KexData->IfeoParameters.DisableAppSpecific) {
		AshAppendCommandLineSwitch(ASH_CHROMIUM_NO_DCOMPOSITION_SWITCH);
	}

	//
	// Chromium uses dwrite factories introduced in win10.
	// Will AV if we don't use the win10 dwrite.
	//

	Status = AshSelectDWriteImplementation(DWriteWindows10Implementation);
	ASSERT (NT_SUCCESS(Status));

	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	//
	// Ensure the random number generator is initialized as soon as possible.
	// Once Chromium locks down the sandbox this call will fail.
	//

	Status = KexRtlInitializeKsec();
	ASSERT (NT_SUCCESS(Status));

	return Status;
}

STATIC BOOLEAN NTAPI Ext_SystemFunction036(
	OUT	PVOID	RandomBuffer,
	IN	ULONG	RandomBufferLength)
{
	NTSTATUS Status;

	Status = KexRtlGenerateRandomData(RandomBuffer, RandomBufferLength);
	ASSERT (NT_SUCCESS(Status));

	return NT_SUCCESS(Status);
}

//
// This function is called from the post-initialization APC in initapc.c.
//
// Firefox (which is detected as Chromium because it uses the Chromium sandbox)
// requires this to avoid failing CoInitialize calls.
//
// The failure mode is ole32!CoInitialize -> rpcrt4!UuidCreate -> delay-loaded
// SystemFunction036 from cryptbase.dll, which fails with STATUS_ACCESS_DENIED due
// to an inability to communicate with KsecDD.
//
// We will pre-load cryptbase and override SystemFunction036 with our own one.
//
NTSTATUS AshOverrideCryptBaseRng(
	VOID)
{
	NTSTATUS Status;
	UNICODE_STRING DllName;
	PVOID DllHandle;
	ANSI_STRING ProcedureName;
	BOOLEAN (NTAPI *SystemFunction036)(PVOID, ULONG);

	RtlInitConstantUnicodeString(&DllName, L"cryptbase.dll");

	Status = LdrLoadDll(
		NULL,
		NULL,
		&DllName,
		&DllHandle);

	ASSERT (NT_SUCCESS(Status));
	ASSERT (DllHandle != NULL);

	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	RtlInitConstantAnsiString(&ProcedureName, "SystemFunction036");

	Status = LdrGetProcedureAddress(
		DllHandle,
		&ProcedureName,
		0,
		(PPVOID) &SystemFunction036);

	ASSERT (NT_SUCCESS(Status));
	ASSERT (SystemFunction036 != NULL);

	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	Status = KexHkInstallBasicHook(SystemFunction036, Ext_SystemFunction036, NULL);
	ASSERT (NT_SUCCESS(Status));

	return Status;
}

NTSTATUS AshPerformChromiumDetectionFromModuleExports(
	IN	PCVOID	ModuleBase)
{
	NTSTATUS Status;
	ANSI_STRING GetHandleVerifier;
	ANSI_STRING IsSandboxedProcess;
	ANSI_STRING NapiGetVersion;
	PVOID ProcedureAddress;

	ASSUME (ModuleBase != NULL);

	RtlInitConstantAnsiString(&GetHandleVerifier, "GetHandleVerifier");
	RtlInitConstantAnsiString(&IsSandboxedProcess, "IsSandboxedProcess");
	RtlInitConstantAnsiString(&NapiGetVersion, "napi_get_version");

	//
	// napi_get_version is exported from the NodeJS and Deno JavaScript
	// runtimes, which are based on the Chromium V8 javascript engine.
	// They require the same compatibility fixes as Chromium, so we'll
	// treat them identically.
	//
	// Specifically, they require VirtualAlloc2 being hidden from them
	// in order to avoid an out of memory error.
	//

	Status = LdrGetProcedureAddress(
		ModuleBase,
		&NapiGetVersion,
		0,
		&ProcedureAddress);

	ASSERT (
		NT_SUCCESS(Status) ||
		Status == STATUS_PROCEDURE_NOT_FOUND ||
		Status == STATUS_ENTRYPOINT_NOT_FOUND);

	if (NT_SUCCESS(Status)) {
		goto IsChromiumProcess;
	}

	//
	// These two function names are exported from Chrome and Electron
	// EXEs. Also from firefox too because firefox uses the same sandbox
	// as chrome.
	//

	Status = LdrGetProcedureAddress(
		ModuleBase,
		&GetHandleVerifier,
		0,
		&ProcedureAddress);

	ASSERT (
		NT_SUCCESS(Status) ||
		Status == STATUS_PROCEDURE_NOT_FOUND ||
		Status == STATUS_ENTRYPOINT_NOT_FOUND);

	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	Status = LdrGetProcedureAddress(
		ModuleBase,
		&IsSandboxedProcess,
		0,
		&ProcedureAddress);

	ASSERT (
		NT_SUCCESS(Status) ||
		Status == STATUS_PROCEDURE_NOT_FOUND ||
		Status == STATUS_ENTRYPOINT_NOT_FOUND);

	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	//
	// Both functions found. This is a chromium process.
	//

IsChromiumProcess:
	Status = AshSetIsChromiumProcess();
	ASSERT (NT_SUCCESS(Status));

	return Status;
}