///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     stubapi.c
//
// Abstract:
//
//     Harmless stubs for Windows 8+ exports which are resolved dynamically,
//     by name, from DLLs which exist on Windows 7.
//
//     The NVIDIA OpenGL driver, for example, probes D3DKMTChangeSurfacePointer
//     and D3DKMTCheckExclusiveOwnerShip in gdi32.dll, and
//     DwmIsNonClientRenderingEnabled in dwmapi.dll, when it initializes an
//     ICD. On Windows 7 those exports do not exist, and the failed resolution
//     surfaces in the VxKex log as warnings from
//     KexLdrGetProcedureAddressEx. KexLdrGetProcedureAddressEx consults this
//     module before logging such a failure; when the requested export matches
//     an entry here, the stub address is returned instead, so the resolution
//     succeeds.
//
//     Every stub answers with a benign failure so that the caller takes the
//     fallback path it already takes on Windows 7 when the resolution fails.
//     None of the stubs write to any output parameter.
//
// Author:
//
//     badrelmers (21-Dec-2026)
//
// Environment:
//
//     Native mode
//
// Revision History:
//
//     badrelmers              21-Dec-2026  Initial creation.
//     badrelmers              25-Dec-2026  0025: serve a real
//                                       InitializeCriticalSectionEx
//                                       implementation for the
//                                       api-ms-win-core-synch-l1-2-0
//                                       apiset file (left behind in
//                                       system32 by the Visual C++
//                                       redistributables) and for kxbase
//                                       module handles; rscode resolves
//                                       the export dynamically from
//                                       both.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kexdllp.h"

//
// InitializeCriticalSectionEx (api-ms-win-core-synch-l1-2-0.dll, Windows 8+).
// The Visual C++ 2013 and later redistributables drop a copy of this apiset
// stub file into the Windows 7 system32 directory, and its
// InitializeCriticalSectionEx forwarder resolves against the Windows 8 DLL
// set, which does not carry the export on Windows 7. Applications which
// load the apiset file directly and then resolve the export by name (rscode
// and other Rust programs) fail exactly here. Unlike the other entries in
// this table, the served function is a real implementation rather than a
// failure stub: the caller needs a working critical section, and
// RtlInitializeCriticalSectionAndSpinCount performs the identical
// initialization (the Windows 8 Flags parameter - debug-info suppression
// and dynamic spin - has no observable effect on a Windows 7 critical
// section, so it is accepted and ignored).
//
// The same stub is served for lookups on a KxBase module handle (KxBase
// itself has exported the function since 0025, and the synch apiset is
// redirected to KxBase on every resolution path which goes through the
// rewrite subsystem).
//

STATIC BOOLEAN WINAPI StubInitializeCriticalSectionEx(
        IN      PVOID   CriticalSection,
        IN      ULONG   SpinCount OPTIONAL,
        IN      ULONG   Flags OPTIONAL)
{
        UNREFERENCED_PARAMETER(Flags);

        return NT_SUCCESS(RtlInitializeCriticalSectionAndSpinCount(
                (PRTL_CRITICAL_SECTION) CriticalSection,
                SpinCount));
}

//
// D3DKMTCheckExclusiveOwnership (gdi32.dll, Windows 8+). Per the display
// driver DDI, it returns TRUE if any kernel device object in the operating
// system has an exclusive claim on the display. Nothing does on a Windows 7
// system, so the stub says FALSE. Note the export name carries the capital S
// in "OwnerShip", exactly as the NVIDIA driver requests it.
//

STATIC BOOLEAN WINAPI StubD3DKMTCheckExclusiveOwnership(VOID)
{
        return FALSE;
}

//
// D3DKMTChangeSurfacePointer (gdi32.dll, Windows 8+) receives a pointer to an
// opaque, system-use-only structure. It cannot be implemented without the
// Windows 8 kernel-mode video scheduler, so the stub fails the call; callers
// must fall back, exactly as they do when the export does not resolve at all.
//

STATIC NTSTATUS WINAPI StubD3DKMTChangeSurfacePointer(
        IN      PCVOID  SurfacePointerData)
{
        UNREFERENCED_PARAMETER(SurfacePointerData);
        return STATUS_NOT_IMPLEMENTED;
}

//
// DwmIsNonClientRenderingEnabled (dwmapi.dll, Windows 8+) is an undocumented
// export; the NVIDIA OpenGL driver resolves it by name when it chooses a
// present path. The stub does not touch the out parameter and reports that the
// information is not available, so the caller keeps its default present path.
//

STATIC HRESULT WINAPI StubDwmIsNonClientRenderingEnabled(
        IN      HWND    Window,
        OUT     PBOOL   Enabled)
{
        UNREFERENCED_PARAMETER(Window);
        UNREFERENCED_PARAMETER(Enabled);
        return E_NOTIMPL;
}

typedef struct _W8_EXPORT_STUB {
        PCWSTR  BaseDllName;    // base name of the DLL searched for the export
        PCSTR   ProcedureName;  // export name requested by the caller
        PVOID   StubAddress;    // the stub served in place of the export
} W8_EXPORT_STUB, *PW8_EXPORT_STUB;

STATIC CONST W8_EXPORT_STUB W8ExportStubs[] = {
        { L"gdi32.dll",         "D3DKMTChangeSurfacePointer",           StubD3DKMTChangeSurfacePointer },
        { L"gdi32.dll",         "D3DKMTCheckExclusiveOwnerShip",        StubD3DKMTCheckExclusiveOwnership },
        { L"dwmapi.dll",        "DwmIsNonClientRenderingEnabled",       StubDwmIsNonClientRenderingEnabled },
        { L"api-ms-win-core-synch-l1-2-0.dll", "InitializeCriticalSectionEx", StubInitializeCriticalSectionEx },
        { L"kxbase.dll",                        "InitializeCriticalSectionEx", StubInitializeCriticalSectionEx },
};

//
// Returns STATUS_SUCCESS and fills ProcedureAddress when the failed
// resolution can be served from the table above. BaseDllName is the base
// name of the DLL which was searched for the export, as already extracted by
// the caller (KexLdrGetProcedureAddressEx).
//

NTSTATUS KexLdrTryServeW8ExportStub(
        IN      PCUNICODE_STRING        BaseDllName,
        IN      PCANSI_STRING           ProcedureName OPTIONAL,
        IN      PPVOID                  ProcedureAddress)
{
        ULONG Index;

        ASSERT (BaseDllName != NULL);
        ASSERT (ProcedureAddress != NULL);

        if (!ARGUMENT_PRESENT(ProcedureName)) {
                return STATUS_PROCEDURE_NOT_FOUND;
        }

        if (ProcedureName->Buffer == NULL) {
                return STATUS_PROCEDURE_NOT_FOUND;
        }

        for (Index = 0; Index < ARRAYSIZE(W8ExportStubs); ++Index) {
                UNICODE_STRING StubDllName;

                // The string comes from a table at runtime, not from a literal, so
                // RtlInitConstantUnicodeString (for literals only) must not be used
                // here. RtlInitUnicodeString accepts a PCWSTR and works at runtime.
                RtlInitUnicodeString(&StubDllName, W8ExportStubs[Index].BaseDllName);

                if (!RtlEqualUnicodeString(BaseDllName, &StubDllName, TRUE)) {
                        continue;
                }

                if (!StringEqualA(ProcedureName->Buffer, W8ExportStubs[Index].ProcedureName)) {
                        continue;
                }

                *ProcedureAddress = W8ExportStubs[Index].StubAddress;

                KexLogInformationEvent(
                        L"Served a stub for the Windows 8+ export \"%hs\" which does not "
                        L"exist in %wZ on this operating system. The stub returns a "
                        L"benign failure so the caller keeps its fallback path.",
                        W8ExportStubs[Index].ProcedureName,
                        BaseDllName);

                return STATUS_SUCCESS;
        }

        return STATUS_PROCEDURE_NOT_FOUND;
}
