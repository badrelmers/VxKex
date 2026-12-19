#pragma once

//
// buildcfg.h for KexConPTY (the ConPTY agent).
//
// Note that this program is deliberately kept independent of the VxKex
// runtime DLLs (KexDll etc.): it is a plain Win32 console program so that
// it behaves the same whether or not VxKex is propagated to it.
//

#define WIN32_LEAN_AND_MEAN

#define KEX_TARGET_TYPE_EXE
#define KEX_COMPONENT L"KexConPTY"
#define FRIENDLYAPPNAME L"VxKex ConPTY Agent"
