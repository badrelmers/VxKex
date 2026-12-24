///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     synch.c
//
// Abstract:
//
//     Contains functions related to thread synchronization.
//
// Author:
//
//     vxiiduu (11-Feb-2022)
//
// Environment:
//
//     Win32 mode.
//
// Revision History:
//
//     vxiiduu              11-Feb-2022  Initial creation.
//     badrelmers              25-Dec-2026  0025: add
//                                       Ext_InitializeCriticalSectionEx.
//                                       Windows 8 introduced the function
//                                       in the api-ms-win-core-synch-l1-2-0
//                                       apiset, and programs which resolve
//                                       it dynamically (rscode and other
//                                       Rust applications) need KxBase to
//                                       carry it for the redirected
//                                       lookups; kernel32 on this system
//                                       only has
//                                       InitializeCriticalSectionAndSpinCount.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxbasep.h"

//
// This function is a wrapper around (Kex)RtlWaitOnAddress.
//
KXBASEAPI BOOL WINAPI WaitOnAddress(
        IN      VOLATILE VOID   *Address,
        IN      PVOID                   CompareAddress,
        IN      SIZE_T                  AddressSize,
        IN      DWORD                   Milliseconds OPTIONAL)
{
        NTSTATUS Status;
        PLARGE_INTEGER TimeOutPointer;
        LARGE_INTEGER TimeOut;

        TimeOutPointer = BaseFormatTimeOut(&TimeOut, Milliseconds);

        Status = RtlWaitOnAddress(
                Address,
                CompareAddress,
                AddressSize,
                TimeOutPointer);

        BaseSetLastNTError(Status);
        
        if (NT_SUCCESS(Status) && Status != STATUS_TIMEOUT) {
                return TRUE;
        } else {
                return FALSE;
        }
}

//
// InitializeCriticalSectionEx (Windows 8, api-ms-win-core-synch-l1-2-0).
// The Flags parameter selects Windows 8 critical-section features
// (debug-info suppression, dynamic spin) which have no observable effect
// on a Windows 7 critical section, so it is accepted and ignored. The
// underlying initialization is carried out with the Windows 7 kernel32
// function, which unlike InitializeCriticalSection does not raise an
// exception on failure; the return value is therefore always TRUE, which
// is also what the real Windows 8 implementation returns on a healthy
// system.
//
KXBASEAPI BOOL WINAPI Ext_InitializeCriticalSectionEx(
        IN      LPCRITICAL_SECTION     CriticalSection,
        IN      DWORD                   SpinCount OPTIONAL,
        IN      DWORD                   Flags OPTIONAL)
{
        UNREFERENCED_PARAMETER(Flags);

        InitializeCriticalSectionAndSpinCount(CriticalSection, SpinCount);
        return TRUE;
}