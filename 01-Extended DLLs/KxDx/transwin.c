///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     transwin.c
//
// Abstract:
//
//     The Chromium translucent-window swap chain guard (0055).
//
//     Chromium marks every window which must be rendered with per-pixel
//     transparency (menu popups, tooltips, the omnibox dropdown) with the
//     "Chrome.WindowTranslucent" window property (ui/base/win/
//     internal_constants.h); its own software path keys off exactly that
//     property (viz::NeedsToUseLayerWindow).
//
//     With GPU compositing enabled, the GPU process presents such a window
//     through an ANGLE swap chain. ANGLE obtains its IDXGIFactory from the
//     D3D11 device (IDXGIDevice::GetAdapter::GetParent) - that factory is
//     the REAL dxgi.dll's object, NOT kxdx's proxy (the DLL rewrite only
//     reaches import tables and the dynamic-load path, not COM objects
//     handed out by the real D3D runtime). On Windows 7 the resulting
//     legacy Blt-model swap chain (IDXGIFactory::CreateSwapChain) - or the
//     CreateSwapChainForHwnd call when the platform update is installed -
//     presents the premultiplied menu content with the alpha channel
//     ignored: every pixel which should be transparent (rounded corners,
//     drop shadow) renders opaque black. This is the "black ugly border"
//     around every menu of Chrome 159 with the GPU enabled.
//
//     Windows 7 cannot present a GPU surface with per-pixel alpha at all
//     (that needs DirectComposition, which does not exist here), so the
//     correct behavior for a translucent window is the one Chromium
//     itself falls back to when a GPU output surface cannot be created:
//     viz disables GPU compositing
//     (OutputSurfaceProviderImpl::CreateOutputSurface ->
//     GpuServiceImpl::DisableGpuCompositing) and the window is drawn
//     through the software compositor's layered-window path, which is
//     alpha-correct - the exact rendering of --disable-gpu-compositing,
//     which the user confirmed looks right.
//
//     This module implements that fallback surgically: in Chromium
//     processes, the REAL dxgi factory's vtable entries for
//     IDXGIFactory::CreateSwapChain and IDXGIFactory2::
//     CreateSwapChainForHwnd are patched (the original pointers are
//     saved - vtable patching needs no trampoline) so that a swap chain
//     requested for a window carrying the Chrome.WindowTranslucent
//     property is refused with DXGI_ERROR_INVALID_CALL, exactly like a
//     genuinely unsupported configuration. Chromium then takes its own
//     supported fallback path. All other windows (the opaque main window,
//     ordinary render surfaces) pass straight through to the original.
//
//     The patch is per-process (the vtable page is copy-on-write), the
//     slot addresses are taken by C member name from the interface
//     declarations (no hardcoded vtable indices), and the whole guard is
//     gated on the Chromium detection plus DisableAppSpecific.
//
// Author:
//
//     badrelmers (29-Dec-2026)
//
// Environment:
//
//     Win32 mode
//
// Revision History:
//
//     badrelmers              29-Dec-2026  Initial creation (0055).
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxdxp.h"
#include <dxgi.h>

//
// The window property Chromium sets on translucent windows. This is
// ui::kWindowTranslucent from ui/base/win/internal_constants.h - the same
// property viz::NeedsToUseLayerWindow checks to route a window to the
// layered-window (alpha-correct) software path.
//

#define CHROME_TRANSLUCENT_WINDOW_PROPERTY	L"Chrome.WindowTranslucent"

//
// The original (real dxgi.dll) method pointers, saved before the vtable
// slots are overwritten. Read-only after installation.
//

typedef HRESULT (STDMETHODCALLTYPE * PFN_REAL_CREATE_SWAP_CHAIN)(
	IDXGIFactory				*This,
	IUnknown					*pDevice,
	DXGI_SWAP_CHAIN_DESC		*pDesc,
	IDXGISwapChain				**ppSwapChain);

typedef HRESULT (STDMETHODCALLTYPE * PFN_REAL_CREATE_SWAP_CHAIN_FOR_HWND)(
	IDXGIFactory2								*This,
	IUnknown									*pDevice,
	HWND										hWnd,
	CONST DXGI_SWAP_CHAIN_DESC1					*pDesc,
	CONST DXGI_SWAP_CHAIN_FULLSCREEN_DESC		*pFullscreenDesc,
	IDXGIOutput									*pRestrictToOutput,
	IDXGISwapChain1								**ppSwapChain);

typedef BOOL (WINAPI * PFN_GET_PROP_W)(HWND, LPCWSTR);

STATIC PFN_REAL_CREATE_SWAP_CHAIN OriginalCreateSwapChain;
STATIC PFN_REAL_CREATE_SWAP_CHAIN_FOR_HWND OriginalCreateSwapChainForHwnd;
STATIC PFN_GET_PROP_W GetPropWProc;

//
// 0 = not installed yet, 1 = installed (or installation was attempted and
// declined). The first caller performs the installation.
//

STATIC VOLATILE LONG TranslucentWindowGuardInstalled;

//
// Returns TRUE when the window is one of Chromium's translucent windows.
//

STATIC BOOLEAN KxDxIsTranslucentChromiumWindow(
	IN	HWND	Window)
{
	//
	// GetPropW returns BOOL (an int), so the presence test compares
	// against 0 - comparing against NULL (a pointer) is C4047 under
	// /WX (the 0055 CI failure).
	//

	return (BOOLEAN) (Window != NULL &&
		GetPropWProc != NULL &&
		GetPropWProc(Window, CHROME_TRANSLUCENT_WINDOW_PROPERTY) != 0);
}

//
// The guarded IDXGIFactory::CreateSwapChain.
//

STATIC HRESULT STDMETHODCALLTYPE GuardedCreateSwapChain(
	IDXGIFactory				*This,
	IUnknown					*pDevice,
	DXGI_SWAP_CHAIN_DESC		*pDesc,
	IDXGISwapChain				**ppSwapChain)
{
	if (pDesc != NULL && KxDxIsTranslucentChromiumWindow(pDesc->OutputWindow)) {
		KexLogInformationEvent(
			L"Refused swap chain creation for translucent Chromium window "
			L"0x%p (IDXGIFactory::CreateSwapChain): a GPU-presented swap "
			L"chain cannot carry per-pixel alpha on Windows 7, so the "
			L"window would render with a black border. Chromium is expected "
			L"to fall back to software compositing for it.",
			pDesc->OutputWindow);

		if (ppSwapChain != NULL) {
			*ppSwapChain = NULL;
		}

		return DXGI_ERROR_INVALID_CALL;
	}

	return OriginalCreateSwapChain(This, pDevice, pDesc, ppSwapChain);
}

//
// The guarded IDXGIFactory2::CreateSwapChainForHwnd.
//

STATIC HRESULT STDMETHODCALLTYPE GuardedCreateSwapChainForHwnd(
	IDXGIFactory2								*This,
	IUnknown									*pDevice,
	HWND										hWnd,
	CONST DXGI_SWAP_CHAIN_DESC1					*pDesc,
	CONST DXGI_SWAP_CHAIN_FULLSCREEN_DESC		*pFullscreenDesc,
	IDXGIOutput									*pRestrictToOutput,
	IDXGISwapChain1								**ppSwapChain)
{
	if (KxDxIsTranslucentChromiumWindow(hWnd)) {
		KexLogInformationEvent(
			L"Refused swap chain creation for translucent Chromium window "
			L"0x%p (IDXGIFactory2::CreateSwapChainForHwnd): a GPU-presented "
			L"swap chain cannot carry per-pixel alpha on Windows 7, so the "
			L"window would render with a black border. Chromium is expected "
			L"to fall back to software compositing for it.",
			hWnd);

		if (ppSwapChain != NULL) {
			*ppSwapChain = NULL;
		}

		return DXGI_ERROR_INVALID_CALL;
	}

	return OriginalCreateSwapChainForHwnd(
		This, pDevice, hWnd, pDesc, pFullscreenDesc, pRestrictToOutput,
		ppSwapChain);
}

//
// Overwrite one vtable slot, saving the original pointer. Returns FALSE
// if the slot could not be written.
//

STATIC BOOLEAN KxDxPatchVtableSlot(
	OUT	PPVOID	OriginalFunction,
	IN	PPVOID	VtableSlot,
	IN	PVOID	GuardFunction)
{
	ULONG OldProtect;

	if (*VtableSlot == GuardFunction) {
		// Already patched (paranoia - should not happen).
		return TRUE;
	}

	if (!VirtualProtect(VtableSlot, sizeof(PVOID), PAGE_READWRITE, &OldProtect)) {
		return FALSE;
	}

	*OriginalFunction = *VtableSlot;
	*VtableSlot = GuardFunction;

	VirtualProtect(VtableSlot, sizeof(PVOID), OldProtect, &OldProtect);
	return TRUE;
}

//
// Install the translucent-window guard. Lazy and one-time: called from
// kxdx's DXGI factory and D3D11 device entry points, which every Chromium
// process reaches before creating any swap chain (ANGLE's dynamic
// LoadLibrary("d3d11.dll") is rewritten to kxdx, and the browser process
// creates DXGI factories through the rewritten dxgi.dll import).
//

VOID KxDxInstallTranslucentWindowGuard(
	VOID)
{
	IDXGIFactory *Factory;
	IDXGIFactory2 *Factory2;
	HRESULT Result;
	HMODULE User32;
	BOOLEAN PatchedCreateSwapChain;
	BOOLEAN PatchedCreateSwapChainForHwnd;

	//
	// One-time. The first caller performs the installation; everyone else
	// (including callers on other threads) returns immediately.
	//

	if (InterlockedCompareExchange(&TranslucentWindowGuardInstalled, 1, 0) != 0) {
		return;
	}

	//
	// Only for Chromium, and only when app-specific hacks are allowed.
	//

	if (KexData->IfeoParameters.DisableAppSpecific ||
		!(KexData->Flags & KEXDATA_FLAG_CHROMIUM)) {

		return;
	}

	//
	// Resolve GetPropW. "user32.dll" resolves to kxuser under VxKex, whose
	// GetPropW is a forwarder to the genuine user32.dll - both bitnesses
	// forward the full user32 export set.
	//

	User32 = GetModuleHandleW(L"user32.dll");

	if (User32 == NULL) {
		User32 = LoadLibraryW(L"user32.dll");
	}

	if (User32 == NULL) {
		KexLogWarningEvent(
			L"The translucent-window swap chain guard could not resolve "
			L"GetPropW (user32 could not be loaded); it will not be "
			L"installed.");
		return;
	}

	GetPropWProc = (PFN_GET_PROP_W) GetProcAddress(User32, "GetPropW");

	if (GetPropWProc == NULL) {
		KexLogWarningEvent(
			L"The translucent-window swap chain guard could not resolve "
			L"GetPropW (GetProcAddress failed); it will not be installed.");
		return;
	}

	//
	// Create a REAL dxgi factory object (this call goes through kxdx's own
	// import of dxgi.dll, which the loader binds to the genuine dxgi.dll -
	// the same pattern dxgi.c uses for the proxy's inner factory). The
	// factory's vtable is the genuine dxgi.dll vtable shared by every
	// factory object in this process, including the one ANGLE obtains from
	// the D3D11 device.
	//

	Factory = NULL;
	Result = CreateDXGIFactory(&IID_IDXGIFactory, (PPVOID) &Factory);

	if (FAILED(Result) || Factory == NULL) {
		KexLogWarningEvent(
			L"The translucent-window swap chain guard could not create a "
			L"DXGI factory (0x%08lx); it will not be installed.",
			Result);
		return;
	}

	PatchedCreateSwapChain = KxDxPatchVtableSlot(
		(PPVOID) &OriginalCreateSwapChain,
		(PPVOID) &Factory->lpVtbl->CreateSwapChain,
		(PVOID) GuardedCreateSwapChain);

	PatchedCreateSwapChainForHwnd = FALSE;
	Factory2 = NULL;

	//
	// IDXGIFactory2 exists only with the Windows 8 platform update
	// installed; without it ANGLE uses the legacy CreateSwapChain only.
	//

	if (SUCCEEDED(Factory->lpVtbl->QueryInterface(
			Factory, &IID_IDXGIFactory2, (PPVOID) &Factory2)) &&
		Factory2 != NULL) {

		PatchedCreateSwapChainForHwnd = KxDxPatchVtableSlot(
			(PPVOID) &OriginalCreateSwapChainForHwnd,
			(PPVOID) &Factory2->lpVtbl->CreateSwapChainForHwnd,
			(PVOID) GuardedCreateSwapChainForHwnd);

		Factory2->lpVtbl->Release(Factory2);
	}

	Factory->lpVtbl->Release(Factory);

	if (!PatchedCreateSwapChain && !PatchedCreateSwapChainForHwnd) {
		KexLogWarningEvent(
			L"The translucent-window swap chain guard could not patch the "
			L"DXGI factory vtable (VirtualProtect refused); it will not be "
			L"installed. Translucent Chromium windows (menus) will render "
			L"with a black border while GPU compositing is enabled.");
		return;
	}

	KexLogInformationEvent(
		L"The translucent-window swap chain guard is active (patched the "
		L"real dxgi factory vtable: CreateSwapChain %ws, "
		L"CreateSwapChainForHwnd %ws). Translucent Chromium windows will be "
		L"refused a GPU swap chain so they fall back to the alpha-correct "
		L"software path.",
		PatchedCreateSwapChain ? L"yes" : L"no",
		PatchedCreateSwapChainForHwnd ? L"yes" : L"no");
}
