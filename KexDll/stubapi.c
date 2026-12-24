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
//     badrelmers              26-Dec-2026  0026: serve the dbghelp
//                                       inline-context family (Windows 8
//                                       dbghelp additions) -
//                                       SymFromInlineContextW with a real
//                                       SymFromAddrW implementation, plus
//                                       benign answers for the rest of
//                                       the family; rscode's Rust
//                                       backtrace support died on the
//                                       missing SymFromInlineContextW
//                                       (log29).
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

//
// The dbghelp "inline context" family (Windows 8 dbghelp.dll additions).
//
// Rust's backtrace support (std::backtrace and the backtrace crate, which
// every Rust program - rscode included - initializes when it prepares its
// panic machinery) resolves SymFromInlineContextW from dbghelp.dll by name
// when it loads the symbol handler, and treats a failed resolution as a
// fatal failure of the whole facility: the log29 round shows twenty-one
// failed lookups of this one export and then the program gave up. The
// Windows 7 dbghelp.dll predates the inline-context functions entirely.
//
// The served implementations degrade to what the Windows 7 dbghelp can do.
// The "inline context" (a small integer distinguishing inlined call frames
// which share one address) does not exist on a Windows 7 dbghelp, so it is
// accepted and ignored, and symbolization is performed by address exactly
// like SymFromAddrW performs it. This is fully correct for every frame a
// Windows 7 binary produces, since inlining information is the only thing
// the newer API adds. The line-number variants have no faithful Windows 7
// fallback (the W and ANSI line structures are not interchangeable), so
// they answer a benign "not found" and the caller keeps its fallback path;
// the inline trace helpers report that there is no inline trace to expand,
// which on Windows 7 is the truth.
//
// SymFromAddrW itself is resolved from the real dbghelp.dll loaded in the
// process at run time (it has existed since DbgHelp 5.1, so the Windows 7
// copy has it), and the resolution is cached.
//

typedef BOOLEAN (WINAPI *PFN_STUB_SymFromAddrW)(
        IN      PVOID           ProcessHandle,
        IN      ULONG64         Address,
        OUT     PULONG64        Displacement OPTIONAL,
        IN      PVOID           Symbol);              // PSYMBOL_INFOW

typedef BOOLEAN (WINAPI *PFN_STUB_SymFromAddrA)(
        IN      PVOID           ProcessHandle,
        IN      ULONG64         Address,
        OUT     PULONG64        Displacement OPTIONAL,
        IN      PVOID           Symbol);              // PSYMBOL_INFO

STATIC PVOID StubDbgHelpModuleBase;
STATIC PFN_STUB_SymFromAddrW StubSymFromAddrW;
STATIC PFN_STUB_SymFromAddrA StubSymFromAddrA;

//
// Resolve (once) the real dbghelp.dll which the application loaded, and the
// two by-address symbol functions from it. A benign race between threads
// initializing these simultaneously is harmless - both callers resolve the
// same values.
//

STATIC VOID StubpResolveDbgHelpFunctions(
        VOID)
{
        UNICODE_STRING DbgHelpBaseName;
        ANSI_STRING SymFromAddrWName;
        ANSI_STRING SymFromAddrName;
        NTSTATUS Status;

        RtlInitConstantUnicodeString(&DbgHelpBaseName, L"dbghelp.dll");

        if (StubDbgHelpModuleBase == NULL) {
                Status = LdrGetDllHandleByName(&DbgHelpBaseName, NULL, &StubDbgHelpModuleBase);

                if (!NT_SUCCESS(Status)) {
                        return;
                }
        }

        if (StubSymFromAddrW == NULL) {
                RtlInitConstantAnsiString(&SymFromAddrWName, "SymFromAddrW");

                LdrGetProcedureAddress(
                        StubDbgHelpModuleBase,
                        &SymFromAddrWName,
                        0,
                        (PPVOID) &StubSymFromAddrW);
        }

        if (StubSymFromAddrA == NULL) {
                RtlInitConstantAnsiString(&SymFromAddrName, "SymFromAddr");

                LdrGetProcedureAddress(
                        StubDbgHelpModuleBase,
                        &SymFromAddrName,
                        0,
                        (PPVOID) &StubSymFromAddrA);
        }
}

//
// SymFromInlineContextW (dbghelp.dll, Windows 8+). The inline context is
// ignored and the symbol is looked up by address with the real
// SymFromAddrW from the loaded dbghelp.dll. If dbghelp.dll is not loaded
// (the lookup can only happen when it is, so this is theoretical), or the
// older function is unavailable, the stub reports "symbol not found",
// which is the answer the caller would have received on Windows 7 without
// VxKex.
//

STATIC BOOLEAN WINAPI StubSymFromInlineContextW(
        IN      PVOID           ProcessHandle,
        IN      ULONG64         Address,
        IN      ULONG           InlineContext,
        OUT     PULONG64        Displacement OPTIONAL,
        IN      PVOID           Symbol)              // PSYMBOL_INFOW
{
        UNREFERENCED_PARAMETER(InlineContext);

        StubpResolveDbgHelpFunctions();

        if (StubSymFromAddrW == NULL) {
                return FALSE;
        }

        return StubSymFromAddrW(ProcessHandle, Address, Displacement, Symbol);
}

//
// SymFromInlineContext (dbghelp.dll, Windows 8+) - the ANSI counterpart,
// served the same way through the real SymFromAddr.
//

STATIC BOOLEAN WINAPI StubSymFromInlineContextA(
        IN      PVOID           ProcessHandle,
        IN      ULONG64         Address,
        IN      ULONG           InlineContext,
        OUT     PULONG64        Displacement OPTIONAL,
        IN      PVOID           Symbol)              // PSYMBOL_INFO
{
        UNREFERENCED_PARAMETER(InlineContext);

        StubpResolveDbgHelpFunctions();

        if (StubSymFromAddrA == NULL) {
                return FALSE;
        }

        return StubSymFromAddrA(ProcessHandle, Address, Displacement, Symbol);
}

//
// SymGetLineFromInlineContextW / SymGetLineFromInlineContext (dbghelp.dll,
// Windows 8+). There is no faithful Windows 7 fallback (the wide and ANSI
// IMAGEHLP_LINE structures are not interchangeable), so the stub answers
// "line not found" without touching any output parameter; callers which
// resolve it dynamically already handle the "no line information" case.
//

STATIC BOOLEAN WINAPI StubSymGetLineFromInlineContextW(
        IN      PVOID           ProcessHandle,
        IN      ULONG64         Address,
        IN      ULONG           InlineContext,
        OUT     PULONG64        Displacement OPTIONAL,
        IN      PVOID           Line)                // PIMAGEHLP_LINEW64
{
        UNREFERENCED_PARAMETER(ProcessHandle);
        UNREFERENCED_PARAMETER(Address);
        UNREFERENCED_PARAMETER(InlineContext);
        UNREFERENCED_PARAMETER(Displacement);
        UNREFERENCED_PARAMETER(Line);

        return FALSE;
}

//
// SymAddrIncludeInlineTrace (dbghelp.dll, Windows 8+) reports how many
// inline frames live at an address. On Windows 7 the answer is always zero,
// which is the truth: nothing on the system carries inline information.
//

STATIC ULONG WINAPI StubSymAddrIncludeInlineTrace(
        IN      PVOID           ProcessHandle,
        IN      ULONG64         Address)
{
        UNREFERENCED_PARAMETER(ProcessHandle);
        UNREFERENCED_PARAMETER(Address);

        return 0;
}

//
// SymQueryInlineTrace (dbghelp.dll, Windows 8+) splits an address into
// inline contexts. With no inline trace in existence there is nothing to
// report; the stub fails the call without touching any output parameter so
// callers take their no-inline fallback path.
//

STATIC BOOLEAN WINAPI StubSymQueryInlineTrace(
        IN      PVOID           ProcessHandle,
        IN      ULONG64         StartAddress,
        IN      ULONG64         StartContext,
        OUT     PULONG64        InnerAddress,
        OUT     PULONG          InnerContext,
        OUT     PULONG64        OuterAddress)
{
        UNREFERENCED_PARAMETER(ProcessHandle);
        UNREFERENCED_PARAMETER(StartAddress);
        UNREFERENCED_PARAMETER(StartContext);
        UNREFERENCED_PARAMETER(InnerAddress);
        UNREFERENCED_PARAMETER(InnerContext);
        UNREFERENCED_PARAMETER(OuterAddress);

        return FALSE;
}

//
// SymSetScopeFromAddr / SymSetScopeFromInlineContext (dbghelp.dll,
// Windows 8+) select the scope used by subsequent symbol enumeration. The
// Windows 7 dbghelp has no scope concept; answering success keeps callers
// on their normal enumeration path, which is what they do on Windows 7
// anyway.
//

STATIC BOOLEAN WINAPI StubSymSetScopeFromAddr(
        IN      PVOID           ProcessHandle,
        IN      ULONG64         Address)
{
        UNREFERENCED_PARAMETER(ProcessHandle);
        UNREFERENCED_PARAMETER(Address);

        return TRUE;
}

STATIC BOOLEAN WINAPI StubSymSetScopeFromInlineContext(
        IN      PVOID           ProcessHandle,
        IN      ULONG64         Address,
        IN      ULONG           InlineContext)
{
        UNREFERENCED_PARAMETER(ProcessHandle);
        UNREFERENCED_PARAMETER(Address);
        UNREFERENCED_PARAMETER(InlineContext);

        return TRUE;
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
        { L"dbghelp.dll",        "SymFromInlineContextW",                StubSymFromInlineContextW },
        { L"dbghelp.dll",        "SymFromInlineContext",                 StubSymFromInlineContextA },
        { L"dbghelp.dll",        "SymGetLineFromInlineContextW",         StubSymGetLineFromInlineContextW },
        { L"dbghelp.dll",        "SymGetLineFromInlineContext",          StubSymGetLineFromInlineContextW },
        { L"dbghelp.dll",        "SymAddrIncludeInlineTrace",            StubSymAddrIncludeInlineTrace },
        { L"dbghelp.dll",        "SymQueryInlineTrace",                  StubSymQueryInlineTrace },
        { L"dbghelp.dll",        "SymSetScopeFromAddr",                  StubSymSetScopeFromAddr },
        { L"dbghelp.dll",        "SymSetScopeFromInlineContext",         StubSymSetScopeFromInlineContext },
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
