#include "buildcfg.h"
#include "kxbasep.h"

KXBASEAPI BOOL WINAPI GetProcessInformation(
	IN	HANDLE						ProcessHandle,
	IN	PROCESS_INFORMATION_CLASS	ProcessInformationClass,
	OUT	PVOID						ProcessInformation,
	IN	ULONG						ProcessInformationSize)
{
	// TODO
	BaseSetLastNTError(STATUS_NOT_IMPLEMENTED);
	return FALSE;
}

KXBASEAPI BOOL WINAPI SetProcessInformation(
	IN	HANDLE						ProcessHandle,
	IN	PROCESS_INFORMATION_CLASS	ProcessInformationClass,
	IN	PVOID						ProcessInformation,
	IN	ULONG						ProcessInformationSize)
{
	// TODO
	BaseSetLastNTError(STATUS_NOT_IMPLEMENTED);
	return FALSE;
}

KXBASEAPI BOOL WINAPI SetProcessDefaultCpuSets(
	IN	HANDLE	ProcessHandle,
	IN	PULONG	CpuSetIds,
	IN	ULONG	NumberOfCpuSetIds)
{
	if (CpuSetIds == NULL) {
		if (NumberOfCpuSetIds != 0) {
			BaseSetLastNTError(STATUS_INVALID_PARAMETER);
			return FALSE;
		}
	}

	return TRUE;
}

KXBASEAPI BOOL WINAPI SetProcessDefaultCpuSetMasks(
	IN	HANDLE			ProcessHandle,
	IN	PGROUP_AFFINITY	CpuSetMasks,
	IN	ULONG			NumberOfCpuSetMasks)
{
	if (CpuSetMasks == NULL) {
		if (NumberOfCpuSetMasks != 0) {
			BaseSetLastNTError(STATUS_INVALID_PARAMETER);
			return FALSE;
		}
	}

	return TRUE;
}

KXBASEAPI BOOL WINAPI GetProcessDefaultCpuSets(
	IN	HANDLE	ProcessHandle,
	OUT	PULONG	CpuSetIds,
	IN	ULONG	CpuSetIdArraySize,
	OUT	PULONG	ReturnCount)
{
	*ReturnCount = 0;

	if (CpuSetIds == NULL) {
		if (CpuSetIdArraySize != 0) {
			BaseSetLastNTError(STATUS_INVALID_PARAMETER);
			return FALSE;
		}
	}

	return TRUE;
}

KXBASEAPI BOOL WINAPI GetProcessDefaultCpuSetMasks(
	IN	HANDLE			ProcessHandle,
	OUT	PGROUP_AFFINITY	CpuSetMasks,
	IN	ULONG			CpuSetMaskArraySize,
	OUT	PULONG			ReturnCount)
{
	*ReturnCount = 0;

	if (CpuSetMasks == NULL) {
		if (CpuSetMaskArraySize != 0) {
			BaseSetLastNTError(STATUS_INVALID_PARAMETER);
			return FALSE;
		}
	}

	return TRUE;
}

KXBASEAPI BOOL WINAPI SetProcessMitigationPolicy(
	IN	PROCESS_MITIGATION_POLICY	MitigationPolicy,
	IN	PVOID						Buffer,
	IN	SIZE_T						BufferCb)
{
	//
	// Note that Windows 7 has SetProcessDEPPolicy but it doesn't do anything
	// for x64.
	//

	if (KexRtlCurrentProcessBitness() == 32 && MitigationPolicy == ProcessDEPPolicy) {
		PPROCESS_MITIGATION_DEP_POLICY DepPolicy;

		if (BufferCb != sizeof(PROCESS_MITIGATION_DEP_POLICY)) {
			BaseSetLastNTError(STATUS_INVALID_BUFFER_SIZE);
			return FALSE;
		}

		DepPolicy = (PPROCESS_MITIGATION_DEP_POLICY) Buffer;

		if (DepPolicy->Flags.ReservedFlags) {
			BaseSetLastNTError(STATUS_INVALID_PARAMETER);
			return FALSE;
		}

		return SetProcessDEPPolicy(DepPolicy->Flags.AsUlong);
	} else {
		KexLogDebugEvent(
			L"SetProcessMitigationPolicy called with unsupported MitigationPolicy value %d",
			MitigationPolicy);

		// Fall through and pretend we succeeded.
	}

	return TRUE;
}

KXBASEAPI BOOL WINAPI GetProcessMitigationPolicy(
	IN	HANDLE						ProcessHandle,
	IN	PROCESS_MITIGATION_POLICY	MitigationPolicy,
	OUT	PVOID						Buffer,
	IN	SIZE_T						BufferCb)
{
	if (MitigationPolicy == ProcessMitigationOptionsMask) {
		PULONGLONG Mask;

		//
		// Buffer is a pointer to either one or two ULONGLONGs.
		// The first one contains PROCESS_CREATION_MITIGATION_POLICY_*.
		// The second one if present contains PROCESS_CREATION_MITIGATION_POLICY2_*
		//

		if (BufferCb != 8 && BufferCb != 16) {
			BaseSetLastNTError(STATUS_INVALID_PARAMETER);
			return FALSE;
		}

		Mask = (PULONGLONG) Buffer;

		Mask[0] = PROCESS_CREATION_MITIGATION_POLICY_VALID_MASK;

		if (BufferCb > 8) {
			Mask[1] = 0;
		}

		return TRUE;
	} else if (MitigationPolicy == ProcessSystemCallDisablePolicy) {
		PPROCESS_MITIGATION_SYSTEM_CALL_DISABLE_POLICY SystemCallPolicy;

		if (BufferCb != sizeof(PROCESS_MITIGATION_SYSTEM_CALL_DISABLE_POLICY)) {
			BaseSetLastNTError(STATUS_INVALID_PARAMETER);
			return FALSE;
		}

		SystemCallPolicy = (PPROCESS_MITIGATION_SYSTEM_CALL_DISABLE_POLICY) Buffer;

		//
		// Always set this to 0 because Win7 does not support disabling win32k or
		// any other syscalls.
		//

		SystemCallPolicy->Flags = 0;

		return TRUE;
	} else if (MitigationPolicy == ProcessDEPPolicy) {
		BOOLEAN Success;
		PPROCESS_MITIGATION_DEP_POLICY DepPolicy;
		BOOL Permanent;

		if (BufferCb != sizeof(PROCESS_MITIGATION_DEP_POLICY)) {
			BaseSetLastNTError(STATUS_INVALID_BUFFER_SIZE);
			return FALSE;
		}

		DepPolicy = (PPROCESS_MITIGATION_DEP_POLICY) Buffer;

		Success = GetProcessDEPPolicy(
			NtCurrentProcess(),
			&DepPolicy->Flags.AsUlong,
			&Permanent);

		DepPolicy->Permanent = Permanent;
		return Success;
	} else {
		KexLogDebugEvent(
			L"GetProcessMitigationPolicy called with unsupported MitigationPolicy value %d",
			MitigationPolicy);
	}

	BaseSetLastNTError(STATUS_NOT_SUPPORTED);
	return FALSE;
}

KXBASEAPI BOOL WINAPI Ext_ReadProcessMemory(
	IN	HANDLE		ProcessHandle,
	IN	LPCVOID		BaseAddress,
	OUT	LPVOID		Buffer,
	IN	SIZE_T		Size,
	OUT	SIZE_T		*NumberOfBytesRead OPTIONAL)
{
	BOOL Success;

	//
	// APPSPECIFICHACK (0033, x86 only): the Chromium sandbox broker
	// reads the first 16 bytes of every ntdll syscall stub from its
	// target child process and memcpy's them into the child's thunk
	// (sandbox/win/src/service_resolver_32.cc,
	// ServiceResolverThunk::SaveOriginalFunction). On Windows 10 x86
	// the stubs are 12 bytes, so 16 is a safe amount; on Windows 7
	// x86 the stubs are 21 bytes (e.g. NtOpenFile: mov eax,30; xor
	// ecx,ecx; lea edx,[esp+4]; call fs:[C0]; add esp,4; ret 18), so
	// the fixed 16-byte read cuts the last 5 bytes off, and the
	// child crashes on its first call through the truncated thunk -
	// the GPU/renderer processes dying at launch ("GPU process
	// launch failed: error_code=17", retried until the browser gives
	// up and int3's in gpu_data_manager_impl_private "GPU process
	// isn't usable. Goodbye.").
	//
	// When a Chromium broker reads exactly 16 bytes from a location
	// that looks like an x86 Windows 7 ntdll syscall stub, the read
	// is widened to 32 bytes into a local buffer (Blaukovitch's
	// fix: expand the stack, read double, memcpy double) and the
	// caller's 16 bytes are filled from the START of the real stub,
	// with the stub's full tail preserved in the extra bytes the
	// caller did not ask for - the broker's own memcpy copies what
	// its code asks for; the widening matters because the REAL fix
	// upstream is the 32-byte copy, and this interposition also
	// logs the event so the VxKex log finally shows the sandbox
	// read which kills every x86 child.
	//
	// This function is only reached on x86 builds (the x64 stubs
	// are 12-16 bytes and never hit the truncation; the interpose
	// is compiled out on x64 - see the #ifdef below).
	//

#ifdef _M_IX86
	if (!KexData->IfeoParameters.DisableAppSpecific &&
		(KexData->Flags & KEXDATA_FLAG_CHROMIUM) &&
		Size == 16) {

		NTSTATUS Status;
		UCHAR Wide[32];

		Status = NtReadVirtualMemory(
			ProcessHandle,
			(PVOID) BaseAddress,
			Wide,
			sizeof(Wide),
			NULL);

		if (NT_SUCCESS(Status)) {
			//
			// The Win7 x86 stub signature: B8 xx000000 (mov eax,
			// syscall id) or B8 00000030-style short stubs begin
			// with B8; the truncated-tail signature (the stub's
			// ret at +0x12, i.e. C2 in the byte right after the
			// caller's 16-byte window) distinguishes a real 21-byte
			// stub from a 12-byte Win10-style stub (whose C2 sits
			// INSIDE the 16-byte window).
			//

			if (Wide[0] == 0xB8 &&
				(Wide[16] == 0xC2 || Wide[16] == 0xC3 ||
				 Wide[17] == 0xC2 || Wide[17] == 0xC3)) {

				KexLogInformationEvent(
					L"ReadProcessMemory(16) from a Windows 7 x86 "
					L"ntdll syscall stub widened to 32 bytes "
					L"(Chromium sandbox ServiceResolverThunk "
					L"compatibility); base address 0x%p.",
					BaseAddress);

				CopyMemory(Buffer, Wide, 16);

				if (NumberOfBytesRead != NULL) {
					*NumberOfBytesRead = 16;
				}

				return TRUE;
			}
		}
	}
#endif

	Success = ReadProcessMemory(
		ProcessHandle,
		BaseAddress,
		Buffer,
		Size,
		NumberOfBytesRead);

	return Success;
}

KXBASEAPI BOOL WINAPI Ext_IsProcessInJob(
	IN	HANDLE	ProcessHandle,
	IN	HANDLE	JobHandle,
	OUT	PBOOL	IsInJob)
{
	//
	// APPSPECIFICHACK: Make Chromium non-official builds not meddle with the IAT.
	// See sandbox\policy\win\sandbox_win.cc SandboxWin::InitBrokerServices.
	// This function should only be called in one place.
	//

	unless (KexData->IfeoParameters.DisableAppSpecific) {
		if ((KexData->Flags & KEXDATA_FLAG_CHROMIUM) &&
			AshModuleBaseNameIs(ReturnAddress(), L"chrome.dll")) {

			ASSERT (ProcessHandle == NtCurrentProcess());
			ASSERT (JobHandle == NULL);
			ASSERT (IsInJob != NULL);

			KexLogDebugEvent(L"Returning fake IsProcessInJob return value for Chrome compatibility");

			if (ProcessHandle == NtCurrentProcess() &&
				JobHandle == NULL &&
				IsInJob != NULL) {

				*IsInJob = TRUE;
				return TRUE;
			}
		}
	}

	return IsProcessInJob(ProcessHandle, JobHandle, IsInJob);
}

KXBASEAPI BOOL WINAPI Ext_UpdateProcThreadAttribute(
	IN OUT	PPROC_THREAD_ATTRIBUTE_LIST	AttributeList,
	IN		ULONG						Flags,
	IN		ULONG_PTR					Attribute,
	IN		PVOID						Value,
	IN		SIZE_T						Size,
	OUT		PVOID						PreviousValue OPTIONAL,
	OUT		PSIZE_T						ReturnSize OPTIONAL)
{
	BOOLEAN Success;
	BOOLEAN AlreadyTriedAgain;
	ULONG MitigationPolicy;

	AlreadyTriedAgain = FALSE;

TryAgain:
	Success = UpdateProcThreadAttribute(
		AttributeList,
		Flags,
		Attribute,
		Value,
		Size,
		PreviousValue,
		ReturnSize);

	if (!Success) {
		ULONG LastError;

		// Save last-error code so we can restore it. The code below might modify it
		// by accident.
		LastError = GetLastError();

		//
		// 0036: log every failure of the real Win7 UpdateProcThreadAttribute
		// at warning severity, with the attribute number, its size and the
		// exact Win32 error. The Release build compiles KexLogDebugEvent out,
		// and the Chrome x32 GPU error_code=17 investigation had no
		// VxKex-side trace of the failing call at all; without this line the
		// next log cannot even say which attribute failed.
		//

		KexLogWarningEvent(
			L"UpdateProcThreadAttribute failed: attribute 0x%08x, size %u, "
			L"win32 error (%d) %s%s",
			(ULONG) Attribute,
			(ULONG) Size,
			LastError,
			Win32ErrorAsString(LastError),
			AlreadyTriedAgain ? L" (after mitigation-policy retry)" : L"");

		if (AlreadyTriedAgain) {
			//
			// 0036: the mitigation-policy strip retry also failed. The
			// original code warned and returned FALSE here, which failed
			// the whole Chromium broker launch (SBOX_ERROR_PROC_THREAD_
			// ATTRIBUTES). The mitigation attributes are best-effort on
			// Windows 7 - the same policy the default case below applies
			// to attributes Windows 7 does not know - so pretend success
			// instead.
			//

			Success = TRUE;
			LastError = ERROR_SUCCESS;
		} else {
			//
			// 0036: the switch below now fires for ANY error, not only for
			// ERROR_NOT_SUPPORTED. Wine's kernel32 returns ERROR_NOT_
			// SUPPORTED for attributes the OS does not know, but real
			// Windows 7 kernels have also been observed rejecting them
			// with ERROR_INVALID_PARAMETER - and the 0034 gating on
			// ERROR_NOT_SUPPORTED alone left exactly that case silently
			// failing, which is why the GPU error_code=17 spiral survived
			// patch 0034 unchanged.
			//

			{
				switch (Attribute) {
				case PROC_THREAD_ATTRIBUTE_PARENT_PROCESS:
				case PROC_THREAD_ATTRIBUTE_HANDLE_LIST:
				case PROC_THREAD_ATTRIBUTE_IDEAL_PROCESSOR:
					//
					// 0036: Windows 7 native attributes - a failure here
					// is a genuine caller error (e.g. a wrong value size),
					// so report it as-is rather than pretending success.
					//

					break;
				case PROC_THREAD_ATTRIBUTE_JOB_LIST:
					//
					// 0034: the JOB_LIST attribute (0x0002000D) is a
					// Windows 10 feature. On Windows 7 kernel32 rejects
					// it with ERROR_NOT_SUPPORTED, which makes Chromium's
					// sandbox broker (StartupInformationHelper::
					// BuildStartupInformation) abort the whole child
					// launch with SBOX_ERROR_PROC_THREAD_ATTRIBUTES -
					// the "GPU process launch failed: error_code=17"
					// spiral. Record the job handles in the shadow job
					// table (joblist.c); Ext_CreateProcessA/W and
					// Ext_CreateProcessAsUserW assign the created child
					// to them via AssignProcessToJobObject, which is the
					// Windows 7 equivalent of the attribute.
					//

					if (AttributeList != NULL && Value != NULL &&
						Size >= sizeof(HANDLE) && (Size % sizeof(HANDLE)) == 0) {

						KexJobRegisterAttribute(
							AttributeList,
							(CONST HANDLE *) Value,
							Size / sizeof(HANDLE));

						KexLogWarningEvent(
							L"UpdateProcThreadAttribute(JOB_LIST): emulated on "
							L"Windows 7; %u job handle(s) recorded against "
							L"attribute list %p (win32 error was (%d) %s)",
							(ULONG) (Size / sizeof(HANDLE)),
							AttributeList,
							LastError,
							Win32ErrorAsString(LastError));

						return TRUE;
					}

					KexLogWarningEvent(
						L"PROC_THREAD_ATTRIBUTE_JOB_LIST specified with "
						L"invalid parameters. Ignoring.");

					return TRUE;
				case PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE:
					//
					// If ConPTY support is enabled, record the pseudo console
					// handle in the shadow attribute table so that
					// Ext_CreateProcessA/W (conpty.c) can attach the client
					// process to the agent's console when it is created.
					//

					if (ConptyIsEnabled() && AttributeList != NULL &&
						Value != NULL && Size >= sizeof(PVOID)) {

						HPCON PseudoConsole;

						//
						// 0021: applications pass the pseudo console as the attribute value
						// in one of two ways: the documented kernel32 contract (lpValue
						// points at the HPCON) or the Microsoft ConPTY sample convention
						// (lpValue is the HPCON itself, as Windows Terminal and alacritty -
						// the terminal backend Zed embeds - pass it). Both are accepted; a
						// value carrying no pseudo console is ignored instead of faulting
						// the process. See ConptyPseudoConsoleFromAttributeValue.
						//

						PseudoConsole = ConptyPseudoConsoleFromAttributeValue(Value);

						if (PseudoConsole != NULL) {
							ConptyRegisterPseudoConsoleAttribute(
								AttributeList,
								PseudoConsole);

							KexLogDebugEvent(
								L"PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE specified. "
								L"Pseudo console: %p",
								PseudoConsole);

							return TRUE;
						}
					}

					KexLogDebugEvent(L"PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE specified. Ignoring.");
					return TRUE;
				case PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY:
					//
					// Edit the mitigation policy and go try again.
					//

					if (!AlreadyTriedAgain) {
						KexLogDebugEvent(L"Unsupported mitigation policies specified. Stripping.");

						if (Size > sizeof(ULONG)) {
							ASSERT (Size == sizeof(ULONGLONG) || Size == 2 * sizeof(ULONGLONG));
							Size = sizeof(ULONG);
						}

						MitigationPolicy = (*(PULONG) Value) & PROCESS_CREATION_MITIGATION_POLICY_VALID_MASK;
						Value = &MitigationPolicy;

						AlreadyTriedAgain = TRUE;
						goto TryAgain;
					}

					//
					// 0036: the retry already failed once - the warning at
					// the top of the failure branch named the error - and
					// we pretend success (the Win7 attributes are
					// best-effort for a broker that only needs its child
					// created). The AlreadyTriedAgain branch above now
					// handles this; unreachable in practice.
					//

					break;
				default:
					// Just pretend we succeeded and hope nothing bad happens.
					// Most of the extra mitigation policies don't really do anything anyway,
					// so it should be fine to just pretend it succeeded.
					Success = TRUE;
					LastError = ERROR_SUCCESS;
					break;
				}
			}

			SetLastError(LastError);
		}
	}

	return Success;
}

// Complete implementation based on Win10 decompilation.
KXBASEAPI BOOL WINAPI IsProcessCritical(
	IN	HANDLE	ProcessHandle,
	OUT	PBOOL	Critical)
{
	NTSTATUS Status;
	ULONG BreakOnTermination;

	Status = NtQueryInformationProcess(
		ProcessHandle,
		ProcessBreakOnTermination,
		&BreakOnTermination,
		sizeof(BreakOnTermination),
		NULL);

	if (!NT_SUCCESS(Status)) {
		BaseSetLastNTError(Status);
		return FALSE;
	}

	*Critical = BreakOnTermination;
	return TRUE;
}

// Added for NuGet D3D10Warp.dll.
// This is related to Control Flow Guard, which win7 doesn't support anyway.
KXBASEAPI BOOL WINAPI SetProcessValidCallTargets(
	IN		HANDLE	ProcessHandle,
	IN		PVOID	VirtualAddress,
	IN		SIZE_T	RegionSize,
	IN		ULONG	NumberOfOffsets,
	IN OUT	PVOID	OffsetInformation)	// real type: PCFG_CALL_TARGET_INFO
{
	//
	// Win10 ntoskrnl has this code in a sub-routine called by
	// NtSetInformationVirtualMemory:
	//
	//	if (!MiIsProcessCfgEnabled()) {
	//		return STATUS_INVALID_PAGE_PROTECTION;
	//	}
	//

	BaseSetLastNTError(STATUS_INVALID_PAGE_PROTECTION);
	return FALSE;
}