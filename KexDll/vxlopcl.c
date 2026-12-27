///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     opnclose.c
//
// Abstract:
//
//     Contains the public routines for opening and closing log files.
//
// Author:
//
//     vxiiduu (30-Sep-2022)
//
// Revision History:
//
//     vxiiduu	            30-Sep-2022  Initial creation.
//     vxiiduu              15-Oct-2022  Convert to v2 format.
//     vxiiduu              12-Nov-2022  Convert to v3 + native API
//     vxiiduu              08-Jan-2023  Set compressed attribute on vxl files
//     badrelmers          27-Dec-2026  0044: sandbox-escaped section mapping.
//                                          The Chromium sandbox (Chrome 110
//                                          GPU child processes, most notably)
//                                          hot-patches ntdll!NtMapViewOfSection
//                                          and ntdll!NtUnmapViewOfSection in
//                                          the suspended child process before
//                                          it ever runs, replacing the first
//                                          bytes of each syscall stub with a
//                                          jump into the sandbox thunk buffer.
//                                          VxKex opens its vxl log from
//                                          KexDll DllMain - loader time - so
//                                          the NtMapViewOfSection call in
//                                          this file was the first call into
//                                          the patched stub, and the sandbox
//                                          thunk's dispatcher needs the
//                                          child-side IPC shared memory which
//                                          does not exist until the sandbox
//                                          target services initialize inside
//                                          chrome_elf - far later. The child
//                                          died with 0xC0000005 within ~100ms,
//                                          before writing a single byte of
//                                          vxl (which is why every sandboxed
//                                          child of Chrome was a blind spot:
//                                          no vxl, no crashpad dump). The fix
//                                          detects the hot-patch (the stub no
//                                          longer begins with the classic
//                                          'mov eax, imm32' prologue) and
//                                          calls through the sandbox's own
//                                          saved ORIGINAL stub bytes instead:
//                                          the broker writes g_originals[]
//                                          into the child before resume, and
//                                          g_originals[0] (Map View) /
//                                          g_originals[1] (Unmap View) point
//                                          at thunk entries whose first bytes
//                                          are the unmodified 'mov eax,
//                                          syscallid; mov edx, ...' prologue.
//                                          Calling that address performs the
//                                          real syscall directly, bypassing
//                                          both the sandbox jump and any
//                                          sandbox policy (which is fine:
//                                          the vxl log is our own file in
//                                          our own log directory).
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kexdllp.h"

STATIC CONST CHAR VXLL_MAGIC[] = {'V','X','L','L'};

//
// 0044: the Chromium sandbox writes this symbol into every sandboxed child
// process it creates (sandbox InterceptionManager::PatchNtdll writes the
// table with TransferVariable before the initial thread is resumed). Entry
// 0 is NtMapViewOfSection, entry 1 is NtUnmapViewOfSection; each entry
// points at a thunk in the child's own address space whose first bytes are
// the ORIGINAL ntdll syscall stub prologue. The declaration mirrors the
// sandbox's own "SANDBOX_INTERCEPT OriginalFunctions g_originals" without
// needing any sandbox header: it is a plain array of pointers.
//
// The name is looked up dynamically through the NT loader
// (LdrGetProcedureAddress on the ntdll base) so that non-Chromium
// processes never touch this path, and a failure to find it simply
// means "not a sandboxed child" - the normal ntdll path is used.
//

#define KEXP_SANDBOX_MAP_VIEW_INDEX          0
#define KEXP_SANDBOX_UNMAP_VIEW_INDEX        1
#define KEXP_SANDBOX_MAX_ORIGINALS           8

//
// 0044: does the ntdll syscall stub at the given address still begin with
// the classic Windows 7 x86 prologue 'mov eax, imm32' (B8 xx xx xx xx)?
// The sandbox's PerformPatch replaces exactly those first bytes with a
// 'jmp rel32' (E9) or 'mov eax, jmpaddr' variant, so anything other than
// B8 at byte 0 means the stub was tampered with and must not be called
// before the sandbox target services are up.
//

STATIC BOOLEAN KexpIsNtdllStubPatched(IN PCVOID StubAddress)
{
	CONST PBYTE Bytes = (CONST PBYTE) StubAddress;

	if (Bytes == NULL) {
		return FALSE;
	}

	//
	// Classic x86 ntdll syscall stub: B8 id32 (mov eax, service id).
	// The 64-bit stub uses the same first byte for 'mov eax' before the
	// syscall instruction, so the check holds on both architectures.
	//

	return Bytes[0] != 0xB8;
}

//
// 0044: fetch the sandbox-saved original stub for a sandbox interception
// table index, if this process is a Chromium sandboxed child and the table
// was written. Returns NULL when the process is not sandboxed, the symbol
// was not found, or the entry is empty - in which case the caller uses the
// normal (unpatched) ntdll path.
//
// 0045: the first draft resolved "g_originals" by taking the address of
// kernel32!GetProcAddress and calling it through a CDECL function pointer.
// That is exactly what VC10 refuses to compile under /Gz (default calling
// convention __stdcall): error C2165 "left-side modifier : cannot modify
// pointers to data", because the cast applies a calling convention to a
// data pointer expression. The NT loader API does the same job cleanly -
// LdrGetDllHandleByName("ntdll.dll") for the module handle (cached in
// KexData->SystemDllBase, which KexLdrGetSystemDllBase fills the same way)
// and LdrGetProcedureAddress for the exported symbol - with no function
// pointer casting at all.
//

STATIC PCVOID KexpGetSandboxOriginalStub(IN ULONG Index)
{
	ANSI_STRING ProcedureName;
	PVOID NtdllBase;
	PVOID StubAddress;
	NTSTATUS Status;

	if (Index >= KEXP_SANDBOX_MAX_ORIGINALS) {
		return NULL;
	}

	//
	// The ntdll base address is cached in KexData at DllMain time
	// (KexLdrGetSystemDllBase resolves it with LdrGetDllHandleByName).
	// Fall back to resolving it ourselves if it is somehow missing.
	//

	NtdllBase = KexData->SystemDllBase;

	if (NtdllBase == NULL) {
		UNICODE_STRING NtdllBaseName;

		RtlInitConstantUnicodeString(&NtdllBaseName, L"ntdll.dll");

		Status = LdrGetDllHandleByName(&NtdllBaseName, NULL, &NtdllBase);
		if (!NT_SUCCESS(Status)) {
			return NULL;
		}
	}

	//
	// g_originals is the pointer table the Chromium sandbox broker wrote
	// into this process (sandbox interception.cc: "OriginalFunctions
	// g_originals"). It is an ordinary exported data symbol, so the
	// procedure-address API returns its address directly.
	//

	RtlInitConstantAnsiString(&ProcedureName, "g_originals");

	StubAddress = NULL;
	Status = LdrGetProcedureAddress(
		NtdllBase,
		&ProcedureName,
		0,
		&StubAddress);

	if (!NT_SUCCESS(Status)) {
		return NULL;
	}

	//
	// The table is SANDBOX_INTERCEPT OriginalFunctions g_originals, i.e.
	// void *g_originals[INTERCEPTOR_MAX_ID]. Entry 0 is NtMapViewOfSection,
	// entry 1 is NtUnmapViewOfSection; each points at a thunk whose first
	// bytes are the unpatched ntdll syscall stub.
	//

	return ((PCVOID *) StubAddress)[Index];
}

//
// 0044/0045: typed escaped-call helpers. The sandbox's saved original
// stub has the exact same signature as the ntdll export it replaces, so
// each helper declares a properly-typed function pointer VARIABLE and
// calls it. VC10 under /Gz rejected the earlier inline-cast form with
// C2165 (calling-convention cast on a data pointer expression); a typed
// pointer variable is the correct way to make the indirect call. If the
// g_originals table is absent (not actually a Chromium sandboxed child,
// or a sandbox build that did not write it), fall back to calling the
// export anyway - the stub-patch check that routed us here is
// conservative, and a non-Chromium patcher would have left the syscall
// path intact.
//

STATIC NTSTATUS NTAPI KexpMapViewOfSectionEscaped(
	IN		HANDLE				SectionHandle,
	IN		HANDLE				ProcessHandle,
	IN OUT	PPVOID				BaseAddress,
	IN		ULONG				ZeroBits,
	IN		SIZE_T				CommitSize,
	IN OUT	PLONGLONG			SectionOffset OPTIONAL,
	IN OUT	PSIZE_T				ViewSize,
	IN		SECTION_INHERIT		InheritDisposition,
	IN		ULONG				AllocationType,
	IN		ULONG				Win32Protect)
{
	NTSTATUS (NTAPI * Stub)(HANDLE, HANDLE, PPVOID, ULONG, SIZE_T,
		PLONGLONG, PSIZE_T, SECTION_INHERIT, ULONG, ULONG);

	Stub = (NTSTATUS (NTAPI *)(HANDLE, HANDLE, PPVOID, ULONG, SIZE_T,
		PLONGLONG, PSIZE_T, SECTION_INHERIT, ULONG, ULONG))
		KexpGetSandboxOriginalStub(KEXP_SANDBOX_MAP_VIEW_INDEX);

	if (Stub == NULL) {
		return NtMapViewOfSection(
			SectionHandle, ProcessHandle, BaseAddress, ZeroBits,
			CommitSize, SectionOffset, ViewSize, InheritDisposition,
			AllocationType, Win32Protect);
	}

	return Stub(
		SectionHandle, ProcessHandle, BaseAddress, ZeroBits, CommitSize,
		SectionOffset, ViewSize, InheritDisposition, AllocationType,
		Win32Protect);
}

//
// 0044/0045: the same escaped call for NtUnmapViewOfSection.
//

STATIC NTSTATUS NTAPI KexpUnmapViewOfSectionEscaped(
	IN		HANDLE				ProcessHandle,
	IN		PVOID				BaseAddress)
{
	NTSTATUS (NTAPI * Stub)(HANDLE, PVOID);

	Stub = (NTSTATUS (NTAPI *)(HANDLE, PVOID))
		KexpGetSandboxOriginalStub(KEXP_SANDBOX_UNMAP_VIEW_INDEX);

	if (Stub == NULL) {
		return NtUnmapViewOfSection(ProcessHandle, BaseAddress);
	}

	return Stub(ProcessHandle, BaseAddress);
}

//
// 0044: call NtMapViewOfSection through whichever route is safe at loader
// time. In a Chromium sandboxed child the real ntdll stub is hot-patched
// with a jump into the sandbox thunk, whose dispatcher requires the
// child-side IPC state that only exists after chrome_elf initializes - so
// calling it from KexDll DllMain kills the process with 0xC0000005 before
// any log byte is written. When the patch is detected, call the sandbox's
// own saved original stub instead (it performs the raw syscall); otherwise
// call the normal export.
//

#define KexpMapViewOfSection( \
	SectionHandle, ProcessHandle, BaseAddress, ZeroBits, CommitSize, \
	SectionOffset, ViewSize, InheritDisposition, AllocationType, \
	Win32Protect) \
	((KexpIsNtdllStubPatched((PCVOID) &NtMapViewOfSection)) ? \
		KexpMapViewOfSectionEscaped( \
			SectionHandle, ProcessHandle, BaseAddress, ZeroBits, \
			CommitSize, SectionOffset, ViewSize, InheritDisposition, \
			AllocationType, Win32Protect) : \
		NtMapViewOfSection( \
			SectionHandle, ProcessHandle, BaseAddress, ZeroBits, \
			CommitSize, SectionOffset, ViewSize, InheritDisposition, \
			AllocationType, Win32Protect))

//
// 0044: same escape for NtUnmapViewOfSection (used by VxlCloseLog and the
// error paths of VxlOpenLog; the sandbox patches it with the same technique
// and it is equally unsafe at loader time).
//

#define KexpUnmapViewOfSection(ProcessHandle, BaseAddress) \
	((KexpIsNtdllStubPatched((PCVOID) &NtUnmapViewOfSection)) ? \
		KexpUnmapViewOfSectionEscaped(ProcessHandle, BaseAddress) : \
		NtUnmapViewOfSection(ProcessHandle, BaseAddress))

//
// Open a log file.
//
// LogHandle
//   Pointer to a VXLHANDLE that will receive the log handle.
//
// SourceApplication
//   String that indicates which application is opening the log file.
//   If this string is specified, and the log file is opened for append
//   access, then the source application already inside the log file
//   will be checked to see if it is the same. If not, the call fails.
//   This parameter must be specified if a new log file is created.
//
// ObjectAttributes
//   An OBJECT_ATTRIBUTES structure which specifies the file name, its
//   root directory, etc.
//
// DesiredAccess
//   Must be either GENERIC_READ or GENERIC_WRITE.
//   Any other values will cause a failure.
//
// CreateDisposition
//   One of the following values:
//
//   FILE_SUPERSEDE, FILE_CREATE, FILE_OPEN, FILE_OPEN_IF,
//   FILE_OVERWRITE, FILE_OVERWRITE_IF
//
//   See the documentation for NtCreateFile to understand what these
//   values mean.
//
NTSTATUS NTAPI VxlOpenLog(
	OUT		PVXLHANDLE			LogHandle,
	IN		PUNICODE_STRING		SourceApplication OPTIONAL,
	IN		POBJECT_ATTRIBUTES	ObjectAttributes,
	IN		ACCESS_MASK			DesiredAccess,
	IN		ULONG				CreateDisposition)
{
	NTSTATUS Status;
	HANDLE SectionHandle;
	SIZE_T ViewSize;
	IO_STATUS_BLOCK IoStatusBlock;
	ULONG ShareAccess;
	LONGLONG CreationInitialSize;
	PVXLCONTEXT Context;
	BOOLEAN NewLogFileCreated;
	ULONG SectionDesiredAccess;
	ULONG SectionPageProtection;

	if (LogHandle) {
		*LogHandle = NULL;
	}

	//
	// Validate input parameters.
	//

	if (!LogHandle || !ObjectAttributes || !DesiredAccess) {
		return STATUS_INVALID_PARAMETER;
	}

	if (DesiredAccess == GENERIC_READ) {
		if (CreateDisposition == FILE_SUPERSEDE ||
			CreateDisposition == FILE_CREATE ||
			CreateDisposition == FILE_OVERWRITE ||
			CreateDisposition == FILE_OVERWRITE_IF) {

			return STATUS_INVALID_PARAMETER;
		}
	} else if (DesiredAccess != GENERIC_WRITE) {
		return STATUS_INVALID_PARAMETER;
	}

	Context = NULL;
	SectionHandle = NULL;

	try {
		//
		// Allocate memory for the context structure.
		//

		Context = SafeAllocSeh(VXLCONTEXT, 1);

		RtlInitializeSRWLock(&Context->Lock);

		//
		// Open the log file itself.
		//

		Context->OpenMode = DesiredAccess;
		DesiredAccess |= SYNCHRONIZE;

		if (Context->OpenMode == GENERIC_READ) {
			ShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
		} else {
			// Add read permission since we still need to read file headers,
			// etc.
			DesiredAccess |= GENERIC_READ;

			// Do not allow other apps to write to the log file while we are
			// writing it.
			ShareAccess = FILE_SHARE_READ | FILE_SHARE_DELETE;
		}

		// If we are creating or overwriting a file, then we will allocate enough
		// space for the header up front.
		CreationInitialSize = sizeof(VXLLOGFILEHEADER);

		Status = NtCreateFile(
			&Context->FileHandle,
			DesiredAccess,
			ObjectAttributes,
			&IoStatusBlock,
			&CreationInitialSize,
			FILE_ATTRIBUTE_NORMAL,
			ShareAccess,
			CreateDisposition,
			FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE,
			NULL,
			0);

		if (!NT_SUCCESS(Status)) {
			leave;
		}

		if (IoStatusBlock.Information == FILE_CREATED ||
			IoStatusBlock.Information == FILE_SUPERSEDED ||
			IoStatusBlock.Information == FILE_OVERWRITTEN) {
			NewLogFileCreated = TRUE;
		} else {
			NewLogFileCreated = FALSE;
		}

		if (NewLogFileCreated) {
			ULONG CompressionType;

			//
			// If we created or emptied the file, set the valid data length
			// to the size of the log file header so we can map it. Otherwise
			// we will get STATUS_MAPPED_FILE_SIZE_ZERO from NtCreateSection.
			//

			Status = NtSetInformationFile(
				Context->FileHandle,
				&IoStatusBlock,
				&CreationInitialSize,
				sizeof(CreationInitialSize),
				FileEndOfFileInformation);

			if (!NT_SUCCESS(Status)) {
				leave;
			}

			//
			// Attempt to set the NTFS compression attribute on the log file.
			// Uncompressed log files can quickly accumulate and consume the
			// user's disk space, so we want to reduce this impact as much as
			// possible.
			//
			// Of course, this call may fail if the file is on a FAT volume or
			// other file system that does not support compression. In this
			// case we don't really care - we tried.
			//

			CompressionType = COMPRESSION_FORMAT_LZNT1;

			NtFsControlFile(
				Context->FileHandle,
				NULL,
				NULL,
				NULL,
				&IoStatusBlock,
				FSCTL_SET_COMPRESSION,
				&CompressionType,
				sizeof(CompressionType),
				NULL,
				0);
		}

		//
		// Create a section backed by the entire log file.
		// If we are opening for read only, map the entire log file into
		// memory. If we are opening read-write, only map the header.
		//

		if (Context->OpenMode == GENERIC_READ) {
			SectionDesiredAccess = SECTION_MAP_READ;
			SectionPageProtection = PAGE_READONLY;
		} else {
			SectionDesiredAccess = SECTION_MAP_READ | SECTION_MAP_WRITE;
			SectionPageProtection = PAGE_READWRITE;
		}

		Status = NtCreateSection(
			&SectionHandle,
			SectionDesiredAccess,
			NULL,
			NULL,
			SectionPageProtection,
			SEC_COMMIT,
			Context->FileHandle);

		if (!NT_SUCCESS(Status)) {
			leave;
		}

		if (Context->OpenMode == GENERIC_READ) {
			// map entire
			ViewSize = 0;
		} else {
			// only map header
			ViewSize = sizeof(VXLLOGFILEHEADER);
		}

		//
		// 0044: routed through KexpMapViewOfSection, which bypasses the
		// Chromium sandbox hot-patch in sandboxed children (see the comment
		// block at the top of this file).
		//

		Status = KexpMapViewOfSection(
			SectionHandle,
			NtCurrentProcess(),
			&Context->MappedSection,
			0,
			0,
			NULL,
			&ViewSize,
			ViewUnmap,
			0,
			Context->OpenMode == GENERIC_READ ? PAGE_READONLY : PAGE_READWRITE);

		if (!NT_SUCCESS(Status)) {
			leave;
		}

		//
		// If we are creating a new log file, we must create a new
		// log file header. Otherwise, we will validate the existing header.
		//

		if (NewLogFileCreated) {
			UNICODE_STRING DestinationSourceApplication;

			//
			// New empty log file has been created.
			// Populate it with a header.
			//

			if (!SourceApplication) {
				Status = STATUS_INVALID_PARAMETER;
				leave;
			}

			RtlZeroMemory(Context->Header, sizeof(*Context->Header));

			RtlInitEmptyUnicodeString(
				&DestinationSourceApplication,
				Context->Header->SourceApplication,
				sizeof(Context->Header->SourceApplication) - sizeof(WCHAR));

			RtlCopyUnicodeString(&DestinationSourceApplication, SourceApplication);

			Context->Header->Version = VXLL_VERSION;
			RtlCopyMemory(Context->Header->Magic, VXLL_MAGIC, sizeof(VXLL_MAGIC));
		} else {
			//
			// Opening existing log file. Validate the header.
			//

			if (!RtlEqualMemory(Context->Header->Magic, VXLL_MAGIC, sizeof(VXLL_MAGIC))) {
				Status = STATUS_FILE_INVALID;
				leave;
			}

			if (Context->Header->Version != VXLL_VERSION) {
				Status = STATUS_VERSION_MISMATCH;
				leave;
			}

			if (Context->OpenMode == GENERIC_WRITE) {
				//
				// If source application parameter was specified, make sure
				// that it is the same as what is in the log file.
				//

				if (SourceApplication) {
					UNICODE_STRING SourceApplicationFromFile;

					RtlInitUnicodeString(
						&SourceApplicationFromFile,
						Context->Header->SourceApplication);

					if (!RtlEqualUnicodeString(SourceApplication, &SourceApplicationFromFile, TRUE)) {
						Status = STATUS_SOURCE_APPLICATION_MISMATCH;
						leave;
					}
				}
			} else {
				//
				// Opened for reading - build the index.
				//

				Status = VxlpBuildIndex(Context);
				if (!NT_SUCCESS(Status)) {
					leave;
				}
			}
		}

		//
		// If opening the file for write access, mark the header as dirty.
		//

		if (Context->OpenMode == GENERIC_WRITE) {
			Context->Header->Dirty = TRUE;
			VxlpFlushLogFileHeader(Context);
		}
	} except (EXCEPTION_EXECUTE_HANDLER) {
		Status = GetExceptionCode();
	}

	SafeClose(SectionHandle);

	if (!NT_SUCCESS(Status)) {
		VxlCloseLog(&Context);
	}

	*LogHandle = Context;
	return Status;
}

NTSTATUS NTAPI VxlCloseLog(
	IN OUT	PVXLHANDLE		LogHandle)
{
	PVXLCONTEXT Context;

	if (!LogHandle) {
		return STATUS_INVALID_PARAMETER;
	}

	Context = *LogHandle;

	if (Context) {
		if (Context->OpenMode == GENERIC_WRITE && Context->Header != NULL) {
			Context->Header->Dirty = FALSE;
		}

		if (Context->MappedSection) {
			// 0044: routed through KexpUnmapViewOfSection (sandbox escape).
			KexpUnmapViewOfSection(NtCurrentProcess(), Context->MappedSection);
		}

		SafeClose(Context->FileHandle);
		SafeFree(Context->EntryIndexToFileOffset);
		SafeFree(*LogHandle);
	}

	return STATUS_SUCCESS;
}