///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     dxgi.c
//
// Abstract:
//
//     Extended DXGI.dll exported APIs
//
// Author:
//
//     vxiiduu (02-Dec-2026)
//
// Environment:
//
//     Win32 mode
//
// Revision History:
//
//     vxiiduu               02-Dec-2026  Initial creation.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxdxp.h"

KXDXAPI HRESULT WINAPI Ext_CreateDXGIFactory(
	IN	REFIID	RefIID,
	OUT	PPVOID	Factory)
{
	return CreateDXGIFactory2(0, RefIID, Factory);
}

KXDXAPI HRESULT WINAPI Ext_CreateDXGIFactory1(
	IN	REFIID	RefIID,
	OUT	PPVOID	Factory)
{
	return CreateDXGIFactory2(0, RefIID, Factory);
}

//
// Function introduced in Windows 8.1.
//
KXDXAPI HRESULT WINAPI CreateDXGIFactory2(
	IN	ULONG	Flags,
	IN	REFIID	RefIID,
	OUT	PPVOID	Factory)
{
	HRESULT Result;
	BOOLEAN CallerRequestsDXGIFactory;
	ULONG Index;

	//
	// 0055: one-time installation of the translucent-window swap chain
	// guard (transwin.c). Every factory created through kxdx passes
	// through here, so this is the natural lazy trigger for the browser
	// process; the GPU process additionally reaches kxdx through
	// Ext_D3D11CreateDevice.
	//

	KxDxInstallTranslucentWindowGuard();

	*Factory = NULL;

	CallerRequestsDXGIFactory = FALSE;

	for (Index = 0; Index < ARRAYSIZE(SupportedDXGIFactoryIIDs); ++Index) {
		if (IsEqualIID(RefIID, SupportedDXGIFactoryIIDs[Index])) {
			CallerRequestsDXGIFactory = TRUE;
			break;
		}
	}

	//
	// For IDXGIFactory0..7, we will create a COM proxy object.
	//

	if (IsEqualIID(RefIID, &IID_IDXGIFactoryMedia)) {
		//
		// IDXGIFactoryMedia is a separate IUnknown based vtable
		// (dxgi1_3.h), not an extension of the IDXGIFactory vtable,
		// so callers receive the dedicated media proxy object
		// (dxgifactorymedia.c). Windows 7 has no DirectComposition
		// surface handles, so the two media methods are logged stubs;
		// callers which only reach the factory methods keep working.
		//

		IDXGIFactory *InnerFactory;

		Result = CreateDXGIFactory(&IID_IDXGIFactory, (PPVOID) &InnerFactory);

		if (SUCCEEDED(Result)) {
			Result = WrapDXGIFactoryMedia(
				InnerFactory, (PPKXDX_DXGI_MEDIA_FACTORY) Factory);
			SafeRelease(InnerFactory);

			KexLogInformationEvent(
				L"Served IID_IDXGIFactoryMedia through the "
				L"IDXGIFactoryMedia proxy object (WrapDXGIFactoryMedia "
				L"returned 0x%08lx).",
				Result);
		} else {
			//
			// The real dxgi.dll refused to create even the base IDXGIFactory
			// which the media proxy wraps. This should not happen on any
			// functioning system; the failure is logged with the HRESULT so
			// that the source of the E_NOINTERFACE which callers report for
			// IID_IDXGIFactoryMedia is visible in the VxKex log.
			//

			KexLogWarningEvent(
				L"Creating the inner IDXGIFactory for the IDXGIFactoryMedia proxy "
				L"failed with 0x%08lx.",
				Result);
		}
	} else if (CallerRequestsDXGIFactory) {
		IDXGIFactory *InnerFactory;

		Result = CreateDXGIFactory(&IID_IDXGIFactory, (PPVOID) &InnerFactory);

		if (SUCCEEDED(Result)) {
			Result = WrapDXGIFactory(InnerFactory, (PPKXDX_DXGI_PROXY_FACTORY) Factory);
			SafeRelease(InnerFactory);
		}
	} else {
		// Otherwise just pass through to CreateDXGIFactory1.
		Result = CreateDXGIFactory1(RefIID, Factory);
	}

	if (FAILED(Result)) {
		ReportNoInterfaceError(RefIID, Result, L"Failed to create DXGI factory");
		KexDebugCheckpoint();
	}
	
	return Result;
}

//
// Export added in Windows 8.1
//
KXDXAPI HRESULT WINAPI DXGIGetDebugInterface1(
	IN	UINT	Flags,
	IN	REFIID	RefIID,
	OUT	PPVOID	Interface)
{
	//
	// MSDN says: The DXGIGetDebugInterface1 function returns E_NOINTERFACE on systems
	// without the Windows Software Development Kit (SDK) installed, because it's a
	// development-time aid.
	//

	return E_NOINTERFACE;
}