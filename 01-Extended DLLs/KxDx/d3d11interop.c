///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     d3d11interop.c
//
// Abstract:
//
//     Implements the Windows 8 Windows Runtime (WinRT) interop exports of
//     d3d11.dll, CreateDirect3D11DeviceFromDXGIDevice and
//     CreateDirect3D11SurfaceFromDXGISurface.
//
//     d3d11.dll is one of the DLLs which VxKex rewrites to kxdx (see
//     redirects.h). The real Windows 7 d3d11.dll does not have these two
//     exports, so applications which statically import them (e.g. the Zed
//     editor, which pulls them in through the Rust "windows" crate) fail
//     to start with the error:
//
//       The procedure entry point CreateDirect3D11DeviceFromDXGIDevice
//       could not be located in the dynamic link library kxdx.
//
//     On Windows 8+, these functions wrap a DXGI object (an IDXGIDevice or
//     an IDXGISurface) in a WinRT interop object implementing the
//     Windows.Graphics.DirectX.Direct3D11.IDirect3DDevice or
//     IDirect3DSurface interface. The WinRT APIs which consume these
//     interfaces (Windows.Graphics.Capture, Win2D, and so on) do not exist
//     on Windows 7 anyway, but the interop objects themselves are plain
//     COM objects which can be recreated without any WinRT infrastructure:
//
//       - QueryInterface for the WinRT interface IID, IID_IUnknown or
//         IID_IInspectable returns the main view of the object.
//       - QueryInterface for IID_IDirect3DDxgiInterfaceAccess returns a
//         separate sub-object whose vtbl (IUnknown + GetInterface at slot
//         3) matches the interface contract; GetInterface retrieves the
//         original COM interface.
//       - QueryInterface for anything else (e.g. IID_IDXGIDevice) is
//         forwarded to the wrapped COM object, which is what the real
//         d3d11.dll implementation does. This makes the interop fully
//         round-trippable.
//       - IDirect3DDevice::Trim and IDirect3DSurface::get_Description are
//         implemented as a no-op and an IDXGISurface::GetDesc pass-through
//         respectively, so a vtbl call to either method lands on a real
//         function instead of reading past the end of the vtbl.
//
//     The interface IIDs used here were verified against the IIDs which
//     the "windows" crate (the Rust bindings generated from the Windows OS
//     metadata) compiles into its callers, so QueryInterface results match
//     what such callers expect.
//
// Author:
//
//     vxiiduu (19-Dec-2026)
//
// Environment:
//
//     Win32 mode
//
// Revision History:
//
//     vxiiduu              19-Dec-2026  Initial creation.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxdxp.h"

///////////////////////////////////////////////////////////////////////////////
// Interop object: main (WinRT) view
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE D3D11InteropAddRef(
	IN	PKXDX_D3D11_INTEROP_OBJECT	This);

//
// IUnknown
//

STATIC HRESULT STDMETHODCALLTYPE D3D11InteropQueryInterface(
	IN	PKXDX_D3D11_INTEROP_OBJECT	This,
	IN	REFIID						RefIID,
	OUT	PPVOID						Object)
{
	if (Object == NULL) {
		return E_POINTER;
	}

	//
	// The WinRT interfaces (IUnknown, IInspectable and the interface this
	// object claims to implement) are served by the main view. Returning
	// the same pointer for IUnknown from every view of the object also
	// satisfies the COM identity rule.
	//

	if (IsEqualIID(RefIID, &IID_IUnknown) ||
		IsEqualIID(RefIID, &IID_IInspectable) ||
		IsEqualIID(RefIID, This->WinRTIID)) {

		D3D11InteropAddRef(This);
		*Object = This;
		return S_OK;
	}

	//
	// IDirect3DDxgiInterfaceAccess is served by the embedded sub-object,
	// whose vtbl has GetInterface at slot 3 as the interface contract
	// requires.
	//

	if (IsEqualIID(RefIID, &IID_IDirect3DDxgiInterfaceAccess)) {
		D3D11InteropAddRef(This);
		*Object = &This->AccessObject;
		return S_OK;
	}

	//
	// For any other interface, forward the query to the wrapped COM
	// object (an IDXGIDevice or IDXGISurface). This mirrors the behavior
	// of the real Windows 8 d3d11.dll interop objects and allows the
	// caller to retrieve the original COM interface with a plain
	// QueryInterface call.
	//

	return IUnknown_QueryInterface(
		This->InnerObject,
		RefIID,
		Object);
}

STATIC ULONG STDMETHODCALLTYPE D3D11InteropAddRef(
	IN	PKXDX_D3D11_INTEROP_OBJECT	This)
{
	return InterlockedIncrement(&This->RefCount);
}

STATIC ULONG STDMETHODCALLTYPE D3D11InteropRelease(
	IN	PKXDX_D3D11_INTEROP_OBJECT	This)
{
	LONG	NewRefCount;

	NewRefCount = InterlockedDecrement(&This->RefCount);

	if (NewRefCount == 0) {
		SafeRelease(This->InnerObject);
		SafeFree(This);
	}

	return (ULONG) NewRefCount;
}

//
// IInspectable
//

//
// GetIids must return an array allocated with CoTaskMemAlloc, which the
// caller will release with CoTaskMemFree (per the WinRT contract).
// (KxDx links ole32.lib - see buildcfg.h - for these two functions.)
//

STATIC HRESULT STDMETHODCALLTYPE D3D11InteropGetIids(
	IN	PKXDX_D3D11_INTEROP_OBJECT	This,
	OUT	PULONG						NumberOfIids,
	OUT	IID							**Iids)
{
	IID	*AllocatedIids;

	if (NumberOfIids == NULL || Iids == NULL) {
		return E_POINTER;
	}

	*NumberOfIids = 0;
	*Iids = NULL;

	AllocatedIids = (IID *) CoTaskMemAlloc(2 * sizeof(IID));

	if (AllocatedIids == NULL) {
		return E_OUTOFMEMORY;
	}

	AllocatedIids[0] = *This->WinRTIID;
	AllocatedIids[1] = IID_IDirect3DDxgiInterfaceAccess;

	*NumberOfIids = 2;
	*Iids = AllocatedIids;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE D3D11InteropGetRuntimeClassName(
	IN	PKXDX_D3D11_INTEROP_OBJECT	This,
	OUT	HSTRING						*ClassName)
{
	//
	// Creating a real HSTRING requires WindowsCreateString, which does not
	// exist on Windows 7 (KxDx does not depend on KxCom, which provides a
	// HSTRING implementation). No known caller invokes GetRuntimeClassName
	// on a D3D11 interop object, so we fail the call instead of returning a
	// fake string. The IIDs returned by GetIids are unaffected.
	//

	UNREFERENCED_PARAMETER(This);
	UNREFERENCED_PARAMETER(ClassName);

	KexLogWarningEvent(
			L"GetRuntimeClassName is not implemented on the D3D11 interop "
			L"objects: KxDx cannot create an HSTRING on Windows 7.");

	return E_NOTIMPL;
}

STATIC HRESULT STDMETHODCALLTYPE D3D11InteropGetTrustLevel(
	IN	PKXDX_D3D11_INTEROP_OBJECT	This,
	OUT	PULONG						TrustLevel)
{
	UNREFERENCED_PARAMETER(This);

	if (TrustLevel == NULL) {
		return E_POINTER;
	}

	*TrustLevel = 0; // BaseTrust
	return S_OK;
}

//
// IDirect3DDevice::Trim / IDirect3DSurface::get_Description (vtbl slot 6)
//

//
// Trim is a hint for the device driver that it may release some of the
// memory it has allocated on behalf of the device. Doing nothing is a safe
// implementation. Note that the real Trim method takes no argument besides
// This; the Description parameter is an artifact of sharing this vtbl slot
// with IDirect3DSurface::get_Description and is ignored (as it is at call
// sites which pass only This).
//

STATIC HRESULT STDMETHODCALLTYPE D3D11InteropTrim(
	IN	PKXDX_D3D11_INTEROP_OBJECT	This,
	OUT	PDIRECT3D_SURFACE_DESCRIPTION	Ignored OPTIONAL)
{
	UNREFERENCED_PARAMETER(This);
	UNREFERENCED_PARAMETER(Ignored);

	return S_OK;
}

//
// IDirect3DSurface::get_Description returns the dimensions, format and
// multisample parameters of the wrapped IDXGISurface. The WinRT
// DirectXPixelFormat enum uses the same numeric values as DXGI_FORMAT, so
// the format can be copied across directly.
//

STATIC HRESULT STDMETHODCALLTYPE D3D11InteropGetSurfaceDescription(
	IN	PKXDX_D3D11_INTEROP_OBJECT	This,
	OUT	PDIRECT3D_SURFACE_DESCRIPTION	Description)
{
	DXGI_SURFACE_DESC	Desc;
	HRESULT				Result;
	IDXGISurface		*Surface;

	if (Description == NULL) {
		return E_POINTER;
	}

	//
	// The inner object of a surface interop object is the IDXGISurface
	// which the caller passed to CreateDirect3D11SurfaceFromDXGISurface.
	//

	Surface = (IDXGISurface *) This->InnerObject;
	Result = Surface->lpVtbl->GetDesc(Surface, &Desc);

	if (FAILED(Result)) {
		return Result;
	}

	Description->Width = (LONG) Desc.Width;
	Description->Height = (LONG) Desc.Height;
	Description->Format = (LONG) Desc.Format;
	Description->Multisample.Count = (LONG) Desc.SampleDesc.Count;
	Description->Multisample.Quality = (LONG) Desc.SampleDesc.Quality;

	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// Interop object: IDirect3DDxgiInterfaceAccess sub-object
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE D3D11InteropAccessAddRef(
	IN	PKXDX_D3D11_INTEROP_ACCESS	This);

STATIC HRESULT STDMETHODCALLTYPE D3D11InteropAccessQueryInterface(
	IN	PKXDX_D3D11_INTEROP_ACCESS	This,
	IN	REFIID						RefIID,
	OUT	PPVOID						Object)
{
	PKXDX_D3D11_INTEROP_OBJECT	Outer;

	if (Object == NULL) {
		return E_POINTER;
	}

	*Object = NULL;

	Outer = CONTAINING_RECORD(This, KXDX_D3D11_INTEROP_OBJECT, AccessObject);

	//
	// QueryInterface for IID_IDirect3DDxgiInterfaceAccess returns this
	// sub-object itself. Every other interface is handled by the main
	// view, which returns the appropriate view of the object.
	//

	if (IsEqualIID(RefIID, &IID_IDirect3DDxgiInterfaceAccess)) {
		D3D11InteropAddRef(Outer);
		*Object = This;
		return S_OK;
	}

	return D3D11InteropQueryInterface(Outer, RefIID, Object);
}

STATIC ULONG STDMETHODCALLTYPE D3D11InteropAccessAddRef(
	IN	PKXDX_D3D11_INTEROP_ACCESS	This)
{
	PKXDX_D3D11_INTEROP_OBJECT	Outer;

	//
	// The sub-object shares the reference count of the interop object.
	//

	Outer = CONTAINING_RECORD(This, KXDX_D3D11_INTEROP_OBJECT, AccessObject);
	return D3D11InteropAddRef(Outer);
}

STATIC ULONG STDMETHODCALLTYPE D3D11InteropAccessRelease(
	IN	PKXDX_D3D11_INTEROP_ACCESS	This)
{
	PKXDX_D3D11_INTEROP_OBJECT	Outer;

	Outer = CONTAINING_RECORD(This, KXDX_D3D11_INTEROP_OBJECT, AccessObject);
	return D3D11InteropRelease(Outer);
}

//
// IDirect3DDxgiInterfaceAccess::GetInterface returns the wrapped COM
// interface (an IDXGIDevice or IDXGISurface, or anything else those objects
// respond to).
//

STATIC HRESULT STDMETHODCALLTYPE D3D11InteropAccessGetInterface(
	IN	PKXDX_D3D11_INTEROP_ACCESS	This,
	IN	REFIID						RefIID,
	OUT	PPVOID						Object)
{
	PKXDX_D3D11_INTEROP_OBJECT	Outer;

	Outer = CONTAINING_RECORD(This, KXDX_D3D11_INTEROP_OBJECT, AccessObject);

	return IUnknown_QueryInterface(
		Outer->InnerObject,
		RefIID,
		Object);
}

///////////////////////////////////////////////////////////////////////////////
// Static vtbls
///////////////////////////////////////////////////////////////////////////////

//
// Device interop objects claim to implement IDirect3DDevice, so slot 6 of
// their vtbl is IDirect3DDevice::Trim.
//

STATIC CONST KXDX_D3D11_INTEROP_OBJECT_VTBL D3D11InteropDeviceVtbl = {
	D3D11InteropQueryInterface,
	D3D11InteropAddRef,
	D3D11InteropRelease,
	D3D11InteropGetIids,
	D3D11InteropGetRuntimeClassName,
	D3D11InteropGetTrustLevel,
	D3D11InteropTrim
};

//
// Surface interop objects claim to implement IDirect3DSurface, so slot 6
// of their vtbl is IDirect3DSurface::get_Description.
//

STATIC CONST KXDX_D3D11_INTEROP_OBJECT_VTBL D3D11InteropSurfaceVtbl = {
	D3D11InteropQueryInterface,
	D3D11InteropAddRef,
	D3D11InteropRelease,
	D3D11InteropGetIids,
	D3D11InteropGetRuntimeClassName,
	D3D11InteropGetTrustLevel,
	D3D11InteropGetSurfaceDescription
};

STATIC CONST KXDX_D3D11_INTEROP_ACCESS_VTBL D3D11InteropAccessVtbl = {
	D3D11InteropAccessQueryInterface,
	D3D11InteropAccessAddRef,
	D3D11InteropAccessRelease,
	D3D11InteropAccessGetInterface
};

///////////////////////////////////////////////////////////////////////////////
// Interop object creation
///////////////////////////////////////////////////////////////////////////////

//
// InnerObject: the IDXGIDevice or IDXGISurface to wrap. The reference
// supplied by the caller is adopted (this function takes its own
// reference, and the caller is responsible for releasing its own).
//
// WinRTIID: &IID_IDirect3DDevice or &IID_IDirect3DSurface - the WinRT
// interface which the interop object will claim to implement.
//
// Vtbl: the static vtbl defining the WinRT interface's own method (Trim or
// get_Description) in slot 6.
//
// InteropObject: receives the new interop object as an IInspectable.
//

STATIC HRESULT D3D11InteropCreate(
	IN	IUnknown					*InnerObject OPTIONAL,
	IN	REFIID						WinRTIID,
	IN	PCKXDX_D3D11_INTEROP_OBJECT_VTBL	Vtbl,
	OUT	IInspectable				**InteropObject)
{
	PKXDX_D3D11_INTEROP_OBJECT	Object;

	if (InteropObject == NULL) {
		return E_POINTER;
	}

	*InteropObject = NULL;

	if (InnerObject == NULL) {
		return E_INVALIDARG;
	}

	Object = SafeAlloc(KXDX_D3D11_INTEROP_OBJECT, 1);

	if (Object == NULL) {
		return E_OUTOFMEMORY;
	}

	Object->lpVtbl = Vtbl;
	Object->InnerObject = InnerObject;
	Object->WinRTIID = WinRTIID;
	Object->RefCount = 1;
	Object->AccessObject.lpVtbl = &D3D11InteropAccessVtbl;

	IUnknown_AddRef(InnerObject);

	*InteropObject = (IInspectable *) Object;
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// Exported functions
///////////////////////////////////////////////////////////////////////////////

KXDXAPI HRESULT WINAPI CreateDirect3D11DeviceFromDXGIDevice(
	IN	IDXGIDevice	*DXGIDevice OPTIONAL,
	OUT	IInspectable	**GraphicsDevice)
{
	HRESULT	Result;

	if (GraphicsDevice == NULL) {
		return E_POINTER;
	}

	*GraphicsDevice = NULL;

	if (DXGIDevice == NULL) {
		return E_INVALIDARG;
	}

	Result = D3D11InteropCreate(
		(IUnknown *) DXGIDevice,
		&IID_IDirect3DDevice,
		&D3D11InteropDeviceVtbl,
		GraphicsDevice);

	if (SUCCEEDED(Result)) {
		KexLogDetailEvent(L"Created WinRT IDirect3DDevice interop object.");
	}

	return Result;
}

KXDXAPI HRESULT WINAPI CreateDirect3D11SurfaceFromDXGISurface(
	IN	IDXGISurface	*DXGISurface OPTIONAL,
	OUT	IInspectable	**GraphicsSurface)
{
	HRESULT	Result;

	if (GraphicsSurface == NULL) {
		return E_POINTER;
	}

	*GraphicsSurface = NULL;

	if (DXGISurface == NULL) {
		return E_INVALIDARG;
	}

	Result = D3D11InteropCreate(
		(IUnknown *) DXGISurface,
		&IID_IDirect3DSurface,
		&D3D11InteropSurfaceVtbl,
		GraphicsSurface);

	if (SUCCEEDED(Result)) {
		KexLogDetailEvent(L"Created WinRT IDirect3DSurface interop object.");
	}

	return Result;
}
