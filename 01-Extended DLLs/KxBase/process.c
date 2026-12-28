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
	// is widened to 32 bytes into a local buffer (so the log entry
	// can name the syscall) and the caller's 16 bytes are filled
	// from the start of the real stub. NOTE (0049): this read-side
	// interposition cannot fix the truncation by itself - the
	// broker's own code memcpy's exactly 16 bytes into the 24-byte
	// "original" slot of the child's thunk no matter what this
	// function returns. The actual repair is done on the write
	// side, in Ext_WriteProcessMemory below; this interposition is
	// kept as a diagnostic so the vxl names every sandbox stub
	// read (the widened read also verifies the full stub shape).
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
			// The Win7 x86 WoW64 stub signature (24 bytes total):
			//   b8 <id>             mov eax, <syscall id>
			//   33 c9               xor ecx, ecx
			//   8d 54 24 04         lea edx, [esp+4]
			//   64 ff 15 c0000000   call fs:[C0]
			//   83 c4 04            add esp, 4
			//   c2 <n>              ret <param bytes>
			//
			// 0049: the old check looked for the ret (C2) at offsets
			// 16/17, but a real Win7 stub has 00 00 there (the last
			// two bytes of the call displacement); its ret sits at
			// offset 21. The old check could never match, which is
			// why this interposition appeared dead even though the
			// nttrace capture shows it being called twice for every
			// intercepted syscall.
			//

			if (Wide[0] == 0xB8 && Wide[5] == 0x33 && Wide[6] == 0xC9 &&
				Wide[7] == 0x8D && Wide[8] == 0x54 && Wide[9] == 0x24 &&
				Wide[10] == 0x04 && Wide[11] == 0x64 && Wide[12] == 0xFF &&
				Wide[13] == 0x15 && Wide[18] == 0x83 && Wide[19] == 0xC4 &&
				Wide[20] == 0x04 && Wide[21] == 0xC2) {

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

KXBASEAPI BOOL WINAPI Ext_WriteProcessMemory(
	IN	HANDLE		ProcessHandle,
	IN	LPVOID		BaseAddress,
	IN	LPCVOID	Buffer,
	IN	SIZE_T		Size,
	OUT	SIZE_T		*NumberOfBytesWritten OPTIONAL)
{
	BOOL Success;

	//
	// APPSPECIFICHACK (0049, x86 only): repair the Chromium sandbox's
	// truncated "original stub" copies inside its child processes.
	//
	// For every ntdll function it intercepts, the Chromium sandbox
	// broker (sandbox/win/src/service_resolver_32.cc,
	// ServiceResolverThunk::Setup/PerformPatch, called from
	// InterceptionManager::PatchNtdll while the child is still
	// suspended):
	//
	//   1. reads 16 bytes of the child's real ntdll syscall stub
	//      (sizeof(ServiceEntryWow64) - the size of a Windows 10
	//      WoW64 stub, which is what the code was written for),
	//   2. memcpy's those 16 bytes into the 24-byte "original" slot
	//      of a thunk it allocates inside the child (the slot is
	//      sized for the 24-byte Windows Vista/7 WoW64 stub), the
	//      remaining 8 bytes being uninitialized heap bytes,
	//   3. writes the thunk (54 bytes) into the child, and
	//   4. overwrites the first 12 bytes of the child's real stub
	//      with:  b8 <id>  mov eax, <syscall id>
	//              ba <ptr> mov edx, <thunk + 24>   (the internal
	//                                        thunk, which forwards
	//                                        to the interceptor)
	//              ff e2    jmp edx
	//
	// A Windows 7 x86 WoW64 stub is 24 bytes (mov eax,id; xor ecx,ecx;
	// lea edx,[esp+4]; call fs:[C0]; add esp,4; ret N), so the saved
	// copy in the thunk is cut mid-instruction: the "call fs:[C0]"
	// loses the high half of its displacement and absorbs two bytes
	// of heap garbage instead. The first time the child calls any
	// intercepted ntdll function - which happens inside the 32-bit
	// loader (LdrInitializeThunk), while loading the first DLLs,
	// long before kernel32 or KexDll are mapped - the sandbox
	// interceptor calls the "original" through this truncated copy
	// and the child dies instantly:
	//   access violation, read of 0xFFFFFFFF (an FS segment limit
	//   violation), at a faulting address ending in 0x9B (the
	//   corrupted call), exit code 0xC0000005.
	// Every sandboxed child (GPU, renderer, StorageService) dies
	// this way before executing a single instruction of its own,
	// and after nine failed GPU launches the browser kills itself
	// with the deliberate IMMEDIATE_CRASH in
	// gpu_data_manager_impl_private.cc ("GPU process isn't usable.
	// Goodbye.") - the int3/ud2 pair at chrome.dll+0x4e0931/2.
	//
	// Why the repair happens here (on the 12-byte patch write) and
	// not on the read side: the broker's own memcpy copies exactly
	// 16 bytes into the 24-byte slot no matter what
	// ReadProcessMemory returns, so no read-side interposition can
	// ever fix the thunk. But when the broker writes the 12-byte
	// stub patch, the child's real stub at BaseAddress is still
	// byte-for-byte original (this very call is what overwrites
	// it), and the patch buffer itself names the thunk (the mov edx
	// operand points at the internal thunk, i.e. thunk+24). So we
	// read the real 24-byte stub, validate its shape and its
	// syscall id against the patch, and copy the real stub over the
	// thunk's truncated "original" slot before letting the patch
	// write proceed. The child then executes a byte-exact copy of
	// its own real stub when the interceptor calls the original.
	// The thunk pages are PAGE_EXECUTE_READWRITE at this point (the
	// broker locks them read-only only after all interceptions are
	// installed).
	//

#ifdef _M_IX86
	if (!KexData->IfeoParameters.DisableAppSpecific &&
		(KexData->Flags & KEXDATA_FLAG_CHROMIUM) &&
		Size == 12) {

		UCHAR Patch[12];
		UCHAR OriginalStub[24];
		SIZE_T BytesRead;
		ULONG SyscallId;
		ULONG InternalThunkAddress;

		CopyMemory(Patch, Buffer, sizeof(Patch));

		if (Patch[0] == 0xB8 && Patch[5] == 0xBA &&
			Patch[10] == 0xFF && Patch[11] == 0xE2) {

			SyscallId = *((PULONG) (Patch + 1));
			InternalThunkAddress = *((PULONG) (Patch + 6));

			if (ReadProcessMemory(
					ProcessHandle,
					BaseAddress,
					OriginalStub,
					sizeof(OriginalStub),
					&BytesRead) &&
				BytesRead == sizeof(OriginalStub) &&
				OriginalStub[0] == 0xB8 &&
				*((PULONG) (OriginalStub + 1)) == SyscallId &&
				OriginalStub[5] == 0x33 && OriginalStub[6] == 0xC9 &&
				OriginalStub[7] == 0x8D && OriginalStub[8] == 0x54 &&
				OriginalStub[9] == 0x24 && OriginalStub[10] == 0x04 &&
				OriginalStub[11] == 0x64 && OriginalStub[12] == 0xFF &&
				OriginalStub[13] == 0x15 && OriginalStub[18] == 0x83 &&
				OriginalStub[19] == 0xC4 && OriginalStub[20] == 0x04 &&
				OriginalStub[21] == 0xC2) {

				SIZE_T BytesWritten;

				Success = WriteProcessMemory(
					ProcessHandle,
					(LPVOID) (InternalThunkAddress - 24),
					OriginalStub,
					sizeof(OriginalStub),
					&BytesWritten);

				KexLogInformationEvent(
					L"Chromium sandbox thunk repaired: the saved copy of "
					L"ntdll syscall 0x%x at thunk 0x%p was truncated to 16 "
					L"bytes by the sandbox broker; the full 24-byte "
					L"Windows 7 stub (ret 0x%x) was restored%ws.",
					SyscallId,
					(PVOID) (InternalThunkAddress - 24),
					(ULONG) *((PUSHORT) (OriginalStub + 22)),
					Success ? L"" : L" (repair write failed)");
			}
		}
	}
#endif

	Success = WriteProcessMemory(
		ProcessHandle,
		BaseAddress,
		Buffer,
		Size,
		NumberOfBytesWritten);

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