#pragma once

#include <KexComm.h>
#include <KexDll.h>
#include <KxCom.h>

#define WM_DDE_FIRST 0x3E0
#define WM_DDE_LAST 0x3E8

EXTERN PKEX_PROCESS_DATA KexData;

//
// Direct Manipulation stub (dmanip.c). Each serve function first checks
// DmanipIsEnabled (the KEX_DISABLEDIRECTMANIPULATION configuration gate)
// and then the CLSID; it returns TRUE if the class was served (and *Result
// holds the HRESULT to return to the caller), FALSE if the call must fall
// through to the real CoCreateInstance/CoGetClassObject.
//

BOOLEAN DmanipIsEnabled(
	VOID);

BOOLEAN DmanipTryServeCoCreateInstance(
	IN	REFCLSID			RefCLSID,
	IN	LPUNKNOWN			OuterUnknown,
	IN	ULONG				ClassContext,
	IN	REFIID				RefIID,
	OUT	PPVOID				Instance,
	OUT	HRESULT			*Result);

BOOLEAN DmanipTryServeCoCreateInstanceEx(
	IN	REFCLSID			RefCLSID,
	IN	LPUNKNOWN			OuterUnknown,
	IN	ULONG				ClassContext,
	IN	ULONG				NumberOfInterfaces,
	IN OUT	MULTI_QI	*Interfaces,
	OUT	HRESULT			*Result);

BOOLEAN DmanipTryServeGetClassObject(
	IN	REFCLSID			RefCLSID,
	IN	ULONG				ClassContext,
	IN	REFIID				RefIID,
	OUT	PPVOID				ClassObject,
	OUT	HRESULT			*Result);

KXCOMAPI HRESULT STDMETHODCALLTYPE CActivationFactory_QueryInterface(
	IN	IActivationFactory	*This,
	IN	REFIID				RefIID,
	OUT	PPVOID				Object);