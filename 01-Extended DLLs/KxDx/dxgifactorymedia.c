///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     dxgifactorymedia.c
//
// Abstract:
//
//     Implementation of the IDXGIFactoryMedia COM proxy object.
//
//     IDXGIFactoryMedia (dxgi1_3.h, introduced in Windows 8.1) is an
//     IUnknown based interface with two methods which create swap chains
//     for DirectComposition surface handles. Its methods do not extend the
//     IDXGIFactory vtable, so it cannot be served from the proxy factory's
//     vtable - callers receive this dedicated proxy object instead, whether
//     they ask for the media factory through CreateDXGIFactory[1/2] or
//     through QueryInterface/GetParent on the factory or adapter proxies.
//
//     NoteCraft (AlienTechSoftware) requests IID_IDXGIFactoryMedia from
//     CreateDXGIFactory during startup; without this object the call fails
//     with E_NOINTERFACE and the process exits.
//
//     Both media methods need a DirectComposition surface handle, which
//     does not exist on Windows 7, so they fail with E_NOTIMPL after
//     writing a warning into the VxKex log (visible in VxlView). Callers
//     which use the media factory only to reach the factory methods
//     continue to work normally.
//
// Author:
//
//     badrelmers (20-Dec-2026)
//
// Environment:
//
//     Win32 mode
//
// Revision History:
//
//     badrelmers              20-Dec-2026  Initial creation.
//     badrelmers              20-Dec-2026  QueryInterface now serves the
//                                          IDXGIFactory0..7 interfaces by
//                                          returning the factory proxy;
//                                          proxy creation failures are
//                                          logged instead of asserted.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxdxp.h"

///////////////////////////////////////////////////////////////////////////////
// IDXGIFactoryMedia methods
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE MediaFactoryAddRef(
		IN	PKXDX_DXGI_MEDIA_FACTORY	This);

//
// IUnknown
//

STATIC HRESULT STDMETHODCALLTYPE MediaFactoryQueryInterface(
		IN	PKXDX_DXGI_MEDIA_FACTORY	This,
		IN	REFIID						RefIID,
		OUT	PPVOID						Object)
{
	ULONG Index;

	*Object = NULL;

	if (IsEqualIID(RefIID, &IID_IUnknown) ||
			IsEqualIID(RefIID, &IID_IDXGIFactoryMedia)) {

		MediaFactoryAddRef(This);
		*Object = This;
		return S_OK;
	}

	//
	// On Windows 8.1 and later the object handed out for
	// IID_IDXGIFactoryMedia is the factory object itself, so callers
	// can QueryInterface it for the IDXGIFactory0..7 interfaces in
	// order to reach the factory methods. Mirror that by returning
	// the normal factory proxy object (dxgifactory.c), which wraps
	// the same inner factory.
	//

	if (This->InnerFactory1 != NULL) {
		for (Index = 0; Index < ARRAYSIZE(SupportedDXGIFactoryIIDs); ++Index) {
			if (IsEqualIID(RefIID, SupportedDXGIFactoryIIDs[Index])) {
				return WrapDXGIFactory(
					(IDXGIFactory *) This->InnerFactory1,
					(PPKXDX_DXGI_PROXY_FACTORY) Object);
			}
		}
	}

	ReportNoInterfaceError(
		RefIID,
		E_NOINTERFACE,
		L"IDXGIFactoryMedia::QueryInterface failed");

	return E_NOINTERFACE;
}

STATIC ULONG STDMETHODCALLTYPE MediaFactoryAddRef(
		IN	PKXDX_DXGI_MEDIA_FACTORY	This)
{
	return InterlockedIncrement(&This->RefCount);
}

STATIC ULONG STDMETHODCALLTYPE MediaFactoryRelease(
		IN	PKXDX_DXGI_MEDIA_FACTORY	This)
{
	LONG NewRefCount;

	NewRefCount = InterlockedDecrement(&This->RefCount);

	if (NewRefCount == 0) {
		SafeRelease(This->InnerFactory1);
		SafeFree(This);
	}

	return NewRefCount;
}

//
// IDXGIFactoryMedia
//

STATIC HRESULT STDMETHODCALLTYPE MediaFactoryCreateSwapChainForCompositionSurfaceHandle(
		IN	PKXDX_DXGI_MEDIA_FACTORY	This,
		IN	IUnknown					*Device,
		IN	HANDLE						Surface OPTIONAL,
		IN	PCDXGI_SWAP_CHAIN_DESC1		Desc,
		IN	IDXGIOutput					*RestrictToOutput OPTIONAL,
		OUT	IDXGISwapChain1				**SwapChain)
{
	UNREFERENCED_PARAMETER(This);
	UNREFERENCED_PARAMETER(Device);
	UNREFERENCED_PARAMETER(Surface);
	UNREFERENCED_PARAMETER(Desc);
	UNREFERENCED_PARAMETER(RestrictToOutput);
	UNREFERENCED_PARAMETER(SwapChain);

	KexLogWarningEvent(
		L"IDXGIFactoryMedia::CreateSwapChainForCompositionSurfaceHandle is "
		L"not implemented: DirectComposition surface handles do not exist "
		L"on Windows 7.");

	return E_NOTIMPL;
}

//
// Desc is a DXGI_DECODE_SWAP_CHAIN_DESC* and SwapChain receives an
// IDXGIDecodeSwapChain* in the real interface; the layouts are not used by
// this stub, so the pointers are left generic here.
//

STATIC HRESULT STDMETHODCALLTYPE MediaFactoryCreateDecodeSwapChainForCompositionSurfaceHandle(
		IN	PKXDX_DXGI_MEDIA_FACTORY	This,
		IN	IUnknown					*Device,
		IN	HANDLE						Surface OPTIONAL,
		IN	PVOID						Desc,
		IN	IDXGIResource				*YuvDecodeBuffers,
		IN	IDXGIOutput					*RestrictToOutput OPTIONAL,
		OUT	PVOID						SwapChain)
{
	UNREFERENCED_PARAMETER(This);
	UNREFERENCED_PARAMETER(Device);
	UNREFERENCED_PARAMETER(Surface);
	UNREFERENCED_PARAMETER(Desc);
	UNREFERENCED_PARAMETER(YuvDecodeBuffers);
	UNREFERENCED_PARAMETER(RestrictToOutput);
	UNREFERENCED_PARAMETER(SwapChain);

	KexLogWarningEvent(
		L"IDXGIFactoryMedia::CreateDecodeSwapChainForCompositionSurfaceHandle "
		L"is not implemented: DirectComposition surface handles do not "
		L"exist on Windows 7.");

	return E_NOTIMPL;
}

///////////////////////////////////////////////////////////////////////////////
// Wrapper creation
///////////////////////////////////////////////////////////////////////////////

//
// InnerFactory: an IDXGIFactory (or IDXGIFactory1 obtained through
// QueryInterface, which takes its own reference here). The caller is
// responsible for releasing InnerFactory when it is no longer needed.
//
// ProxyFactory: outputs an IDXGIFactoryMedia compatible COM proxy object.
//

HRESULT WrapDXGIFactoryMedia(
		IN	IDXGIFactory				*InnerFactory,
		OUT	PPKXDX_DXGI_MEDIA_FACTORY	ProxyFactory)
{
	STATIC CONST KXDX_DXGI_MEDIA_FACTORY_VTBL Vtbl = {
		MediaFactoryQueryInterface,
		MediaFactoryAddRef,
		MediaFactoryRelease,
		MediaFactoryCreateSwapChainForCompositionSurfaceHandle,
		MediaFactoryCreateDecodeSwapChainForCompositionSurfaceHandle,
	};

	HRESULT Result;
	PKXDX_DXGI_MEDIA_FACTORY Proxy;

	*ProxyFactory = NULL;
	Proxy = SafeAlloc(KXDX_DXGI_MEDIA_FACTORY, 1);

	if (Proxy == NULL) {
		return E_OUTOFMEMORY;
	}

	KexRtlZeroMemory(Proxy, sizeof(*Proxy));
	Proxy->lpVtbl = &Vtbl;
	Proxy->RefCount = 1;

	Result = IDXGIFactory_QueryInterface(
		InnerFactory,
		&IID_IDXGIFactory1,
		(PPVOID) &Proxy->InnerFactory1);

	if (FAILED(Result)) {
		//
		// IDXGIFactory1 was expected to succeed on every Windows 7
		// installation, but the system DXGI factory refused the
		// QueryInterface. The proxy is still handed out: its two media
		// methods are logged stubs either way, and callers which treat
		// the factory interfaces as optional then keep working. The
		// factory interfaces themselves are not served from this proxy
		// (QueryInterface for them answers E_NOINTERFACE, logged below),
		// because there is no inner factory interface to wrap.
		//

		Proxy->InnerFactory1 = NULL;

		KexLogWarningEvent(
			L"IDXGIFactoryMedia proxy: QueryInterface for "
			L"IID_IDXGIFactory1 on the system DXGI factory returned "
			L"0x%08lx; the proxy is served without the factory "
			L"interfaces.",
			Result);
	}

	*ProxyFactory = Proxy;
	return S_OK;
}
