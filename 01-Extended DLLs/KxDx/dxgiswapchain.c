///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     dxgiswapchain.c
//
// Abstract:
//
//     Implementation of the IDXGISwapChain1 COM proxy object which wraps a
//     Windows 7 legacy (Blt model) swap chain.
//
//     IDXGIFactory2::CreateSwapChainForHwnd does not exist on Windows 7; it
//     is part of DXGI 1.2, introduced with Windows 8, and the flip model
//     swap effects it implies are not supported by the Windows 7 display
//     driver model. KxDxCreateSwapChainForHwndOnLegacyFactory, called from
//     the factory proxy (dxgifactory.c) whenever the native factory level
//     is below 2, translates the caller's DXGI_SWAP_CHAIN_DESC1 into the
//     legacy DXGI_SWAP_CHAIN_DESC, creates the swap chain through
//     IDXGIFactory1::CreateSwapChain (which exists on Windows 7) and wraps
//     the resulting IDXGISwapChain in the proxy object implemented in this
//     file, so that the caller still receives the IDXGISwapChain1 it asked
//     for.
//
//     The IDXGISwapChain base methods forward to the inner swap chain. The
//     IDXGISwapChain1-only methods answer with benign values: Present1
//     delegates to the base Present (the legacy Blt model always presents
//     the whole back buffer, so the dirty-rect parameters are not needed),
//     GetBackgroundColor and GetRotation return the values passed to their
//     setters, GetHwnd returns the window of the swap chain, and
//     GetCoreWindow fails with E_NOINTERFACE because core windows do not
//     exist on Windows 7.
//
// Author:
//
//     badrelmers (22-Dec-2026)
//
// Environment:
//
//     Win32 mode
//
// Revision History:
//
//     badrelmers              22-Dec-2026  Initial creation.
//     badrelmers              29-Dec-2026  0052: alpha-blended swap chain
//                                          requests from Chromium are
//                                          rejected (DXGI_ERROR_INVALID_CALL)
//                                          like real DXGI 1.2 does, so
//                                          Chromium's popup surfaces fall
//                                          back to the alpha-correct
//                                          software path instead of
//                                          presenting premultiplied content
//                                          with alpha ignored (the black
//                                          border around every menu).
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxdxp.h"
#include <dxgi.h>

///////////////////////////////////////////////////////////////////////////////
// IDXGISwapChain1 methods
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE AddRef(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This);

//
// IUnknown
//

STATIC HRESULT STDMETHODCALLTYPE QueryInterface(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      REFIID                          RefIID,
                OUT     PPVOID                          Object)
{
        *Object = NULL;

        if (IsEqualIID(RefIID, &IID_IUnknown) ||
                        IsEqualIID(RefIID, &IID_IDXGIObject) ||
                        IsEqualIID(RefIID, &IID_IDXGISwapChain) ||
                        IsEqualIID(RefIID, &IID_IDXGISwapChain1)) {

                AddRef(This);
                *Object = This;
                return S_OK;
        }

        //
        // On Windows 8 and later the object handed out for IDXGISwapChain1 is
        // the swap chain object itself, so callers can QueryInterface it for
        // other swap chain interfaces. The inner chain cannot serve any of them
        // on Windows 7; the failure is logged instead of asserted.
        //

        ReportNoInterfaceError(
                RefIID,
                E_NOINTERFACE,
                L"IDXGISwapChain1::QueryInterface failed");

        return E_NOINTERFACE;
}

STATIC ULONG STDMETHODCALLTYPE AddRef(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This)
{
        return InterlockedIncrement(&This->RefCount);
}

STATIC ULONG STDMETHODCALLTYPE Release(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This)
{
        LONG NewRefCount;

        NewRefCount = InterlockedDecrement(&This->RefCount);

        if (NewRefCount == 0) {
                SafeRelease(This->InnerSwapChain);
                SafeRelease(This->RestrictToOutput);
                SafeRelease(This->Factory);
                SafeFree(This);
        }

        return NewRefCount;
}

//
// IDXGIObject
//

STATIC HRESULT STDMETHODCALLTYPE SetPrivateData(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      REFGUID                         Name,
                IN      UINT                            DataCb,
                IN      PCVOID                          Data)
{
        return IDXGISwapChain_SetPrivateData(
                This->InnerSwapChain, Name, DataCb, Data);
}

STATIC HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      REFGUID                         Name,
                IN      CONST IUnknown          *Interface OPTIONAL)
{
        return IDXGISwapChain_SetPrivateDataInterface(
                This->InnerSwapChain, Name, Interface);
}

STATIC HRESULT STDMETHODCALLTYPE GetPrivateData(
                IN              PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN              REFGUID                         Name,
                IN OUT  PUINT                           DataCb,
                OUT     PVOID                           Data)
{
        return IDXGISwapChain_GetPrivateData(
                This->InnerSwapChain, Name, DataCb, Data);
}

// named SwapChainGetParent to avoid a conflict with GetParent in winuser.h
STATIC HRESULT STDMETHODCALLTYPE SwapChainGetParent(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      REFIID                          RefIID,
                OUT     PPVOID                          Parent)
{
        //
        // The parent of a swap chain is its factory. The inner chain returns
        // the real system factory, unwrapped; callers which continue through
        // it see the native Windows 7 DXGI behavior (which is what an
        // unmodified Windows 7 process would see as well).
        //

        return IDXGISwapChain_GetParent(
                This->InnerSwapChain, RefIID, Parent);
}

//
// IDXGIDeviceSubObject
//

STATIC HRESULT STDMETHODCALLTYPE GetDevice(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      REFIID                          RefIID,
                OUT     PPVOID                          Device)
{
        return IDXGISwapChain_GetDevice(
                This->InnerSwapChain, RefIID, Device);
}

//
// IDXGISwapChain
//

STATIC HRESULT STDMETHODCALLTYPE Present(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      UINT                            SyncInterval,
                IN      UINT                            Flags)
{
        return IDXGISwapChain_Present(
                This->InnerSwapChain, SyncInterval, Flags);
}

STATIC HRESULT STDMETHODCALLTYPE GetBuffer(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      UINT                            Buffer,
                IN      REFIID                          RefIID,
                OUT     PPVOID                          Surface)
{
        return IDXGISwapChain_GetBuffer(
                This->InnerSwapChain, Buffer, RefIID, Surface);
}

STATIC HRESULT STDMETHODCALLTYPE SetFullscreenState(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      BOOL                            Fullscreen,
                IN      IDXGIOutput                     *Target OPTIONAL)
{
        return IDXGISwapChain_SetFullscreenState(
                This->InnerSwapChain, Fullscreen, Target);
}

STATIC HRESULT STDMETHODCALLTYPE GetFullscreenState(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     PBOOL                           Fullscreen OPTIONAL,
                OUT     IDXGIOutput                     **Target OPTIONAL)
{
        return IDXGISwapChain_GetFullscreenState(
                This->InnerSwapChain, Fullscreen, Target);
}

STATIC HRESULT STDMETHODCALLTYPE GetDesc(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     DXGI_SWAP_CHAIN_DESC            *Desc)
{
        return IDXGISwapChain_GetDesc(This->InnerSwapChain, Desc);
}

STATIC HRESULT STDMETHODCALLTYPE ResizeBuffers(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      UINT                            BufferCount,
                IN      UINT                            Width,
                IN      UINT                            Height,
                IN      DXGI_FORMAT                     NewFormat,
                IN      UINT                            SwapChainFlags)
{
        if (BufferCount > 2) {
                //
                // The inner chain is a legacy Blt-model DISCARD chain (see
                // KxDxCreateSwapChainForHwndOnLegacyFactory), which accepts at most
                // two buffers; flip model callers resize with three or more.
                //

                BufferCount = 2;
        }

        return IDXGISwapChain_ResizeBuffers(
                This->InnerSwapChain, BufferCount, Width, Height,
                NewFormat, SwapChainFlags);
}

STATIC HRESULT STDMETHODCALLTYPE ResizeTarget(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      CONST DXGI_MODE_DESC            *NewTargetParameters)
{
        return IDXGISwapChain_ResizeTarget(
                This->InnerSwapChain, NewTargetParameters);
}

STATIC HRESULT STDMETHODCALLTYPE GetContainingOutput(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     IDXGIOutput                     **Output)
{
        return IDXGISwapChain_GetContainingOutput(
                This->InnerSwapChain, Output);
}

STATIC HRESULT STDMETHODCALLTYPE GetFrameStatistics(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     DXGI_FRAME_STATISTICS           *Stats)
{
        return IDXGISwapChain_GetFrameStatistics(
                This->InnerSwapChain, Stats);
}

STATIC HRESULT STDMETHODCALLTYPE GetLastPresentCount(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     PUINT                           LastPresentCount)
{
        return IDXGISwapChain_GetLastPresentCount(
                This->InnerSwapChain, LastPresentCount);
}

//
// IDXGISwapChain1
//

STATIC HRESULT STDMETHODCALLTYPE GetDesc1(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     DXGI_SWAP_CHAIN_DESC1           *Desc)
{
        HRESULT Result;
        DXGI_SWAP_CHAIN_DESC LegacyDesc;

        if (Desc == NULL) {
                return DXGI_ERROR_INVALID_CALL;
        }

        Result = IDXGISwapChain_GetDesc(This->InnerSwapChain, &LegacyDesc);

        if (SUCCEEDED(Result)) {
                Desc->Width = LegacyDesc.BufferDesc.Width;
                Desc->Height = LegacyDesc.BufferDesc.Height;
                Desc->Format = LegacyDesc.BufferDesc.Format;
                Desc->Stereo = FALSE;
                Desc->SampleDesc = LegacyDesc.SampleDesc;
                Desc->BufferUsage = LegacyDesc.BufferUsage;
                Desc->BufferCount = LegacyDesc.BufferCount;
                Desc->Scaling = DXGI_SCALING_NONE;
                Desc->SwapEffect = LegacyDesc.SwapEffect;
                Desc->AlphaMode = DXGI_ALPHA_MODE_IGNORE;
                Desc->Flags = 0;
        }

        return Result;
}

STATIC HRESULT STDMETHODCALLTYPE GetFullscreenDesc(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     DXGI_SWAP_CHAIN_FULLSCREEN_DESC *Desc)
{
        if (Desc == NULL) {
                return DXGI_ERROR_INVALID_CALL;
        }

        //
        // The legacy swap chain is always created inside a window on Windows 7;
        // exclusive fullscreen state is tracked by SetFullscreenState instead.
        //

        Desc->RefreshRate.Numerator = 0;
        Desc->RefreshRate.Denominator = 0;
        Desc->ScanlineOrdering = DXGI_MODE_SCANLINE_ORDER_UNSPECIFIED;
        Desc->Scaling = DXGI_MODE_SCALING_UNSPECIFIED;
        Desc->Windowed = TRUE;

        return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE GetHwnd(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     HWND                            *Window)
{
        if (Window == NULL) {
                return DXGI_ERROR_INVALID_CALL;
        }

        *Window = This->Window;
        return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE GetCoreWindow(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      REFIID                          RefIID,
                OUT     PPVOID                          CoreWindow)
{
        UNREFERENCED_PARAMETER(This);
        (void) RefIID;

        //
        // Core windows do not exist on Windows 7.
        //

        *CoreWindow = NULL;

        KexLogWarningEvent(
                L"IDXGISwapChain1::GetCoreWindow is not implemented: core windows "
                L"do not exist on Windows 7.");

        return E_NOINTERFACE;
}

STATIC HRESULT STDMETHODCALLTYPE Present1(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      UINT                            SyncInterval,
                IN      UINT                            PresentFlags,
                IN      CONST DXGI_PRESENT_PARAMETERS   *PresentParameters OPTIONAL)
{
        UNREFERENCED_PARAMETER(PresentParameters);

        //
        // The legacy Blt model always presents the whole back buffer, so the
        // dirty-rect and scroll parameters carry no meaning here.
        //

        return IDXGISwapChain_Present(
                This->InnerSwapChain, SyncInterval, PresentFlags);
}

STATIC BOOL STDMETHODCALLTYPE IsTemporaryMonoSupported(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This)
{
        UNREFERENCED_PARAMETER(This);
        return FALSE;
}

STATIC HRESULT STDMETHODCALLTYPE GetRestrictToOutput(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     IDXGIOutput                     **RestrictToOutput)
{
        if (RestrictToOutput == NULL) {
                return DXGI_ERROR_INVALID_CALL;
        }

        if (This->RestrictToOutput != NULL) {
                This->RestrictToOutput->lpVtbl->AddRef(This->RestrictToOutput);
        }

        *RestrictToOutput = This->RestrictToOutput;
        return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE SetBackgroundColor(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      CONST DXGI_RGBA                 *Color)
{
        if (Color == NULL) {
                return DXGI_ERROR_INVALID_CALL;
        }

        This->BackgroundColor = *Color;
        return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE GetBackgroundColor(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     DXGI_RGBA                       *Color)
{
        if (Color == NULL) {
                return DXGI_ERROR_INVALID_CALL;
        }

        *Color = This->BackgroundColor;
        return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE SetRotation(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      DXGI_MODE_ROTATION              Rotation)
{
        //
        // Rotation is a flip-model property; the value is stored and echoed
        // by GetRotation so that callers which set it do not fail.
        //

        This->Rotation = Rotation;
        return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE GetRotation(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     DXGI_MODE_ROTATION              *Rotation)
{
        if (Rotation == NULL) {
                return DXGI_ERROR_INVALID_CALL;
        }

        *Rotation = This->Rotation;
        return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// Wrapper creation
///////////////////////////////////////////////////////////////////////////////

//
// Factory: the factory proxy which created the swap chain. The proxy
// takes its own reference on it, so that callers of GetParent-like paths
// can be served from it later; the reference is released when the swap
// chain proxy is destroyed.
//
// InnerSwapChain: a Windows 7 legacy IDXGISwapChain. This function takes
// its own reference to the object.
//
// Window: the HWND the swap chain was created for.
//
// RestrictToOutput: the restrict-to-output the caller passed, if any. The
// proxy takes its own reference on it.
//
// SwapChain: outputs the IDXGISwapChain1 compatible COM proxy object.
//

HRESULT WrapDXGISwapChain(
                IN      PKXDX_DXGI_PROXY_FACTORY        Factory,
                IN      IDXGISwapChain                  *InnerSwapChain,
                IN      HWND                            Window,
                IN      IDXGIOutput                     *RestrictToOutput OPTIONAL,
        OUT     IDXGISwapChain1                 **SwapChain)
{
        STATIC CONST KXDX_DXGI_PROXY_SWAPCHAIN_VTBL Vtbl = {
                QueryInterface,
                AddRef,
                Release,
                SetPrivateData,
                SetPrivateDataInterface,
                GetPrivateData,
                SwapChainGetParent,
                GetDevice,
                Present,
                GetBuffer,
                SetFullscreenState,
                GetFullscreenState,
                GetDesc,
                ResizeBuffers,
                ResizeTarget,
                GetContainingOutput,
                GetFrameStatistics,
                GetLastPresentCount,
                GetDesc1,
                GetFullscreenDesc,
                GetHwnd,
                GetCoreWindow,
                Present1,
                IsTemporaryMonoSupported,
                GetRestrictToOutput,
                SetBackgroundColor,
                GetBackgroundColor,
                SetRotation,
                GetRotation,
        };

        PKXDX_DXGI_PROXY_SWAPCHAIN Proxy;

        *SwapChain = NULL;

        if (Factory == NULL || InnerSwapChain == NULL) {
                return DXGI_ERROR_INVALID_CALL;
        }

        Proxy = SafeAlloc(KXDX_DXGI_PROXY_SWAPCHAIN, 1);

        if (Proxy == NULL) {
                return E_OUTOFMEMORY;
        }

        KexRtlZeroMemory(Proxy, sizeof(*Proxy));
        Proxy->lpVtbl                           = &Vtbl;
        Proxy->RefCount                         = 1;
        Proxy->InnerSwapChain                   = InnerSwapChain;
        Proxy->Factory                          = Factory;
        Proxy->Window                           = Window;
        Proxy->Rotation                         = DXGI_MODE_ROTATION_IDENTITY;

        //
        // Take the proxy's own references on the factory and on the inner
        // swap chain. The caller keeps its own references and releases them
        // when it is done with them.
        //

        Factory->lpVtbl->AddRef(Factory);
        InnerSwapChain->lpVtbl->AddRef(InnerSwapChain);

        if (RestrictToOutput != NULL) {
                RestrictToOutput->lpVtbl->AddRef(RestrictToOutput);
                Proxy->RestrictToOutput = RestrictToOutput;
        }

        *SwapChain = (IDXGISwapChain1 *) Proxy;
        return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// Legacy swap chain creation for CreateSwapChainForHwnd
///////////////////////////////////////////////////////////////////////////////

//
// Serves IDXGIFactory2::CreateSwapChainForHwnd on a factory whose native OS
// level is 1 (Windows 7). The DXGI_SWAP_CHAIN_DESC1 is translated into the
// legacy DXGI_SWAP_CHAIN_DESC and the swap chain is created through
// IDXGIFactory1::CreateSwapChain; the caller receives an IDXGISwapChain1
// proxy object (WrapDXGISwapChain) wrapping the legacy chain.
//
// The flip model swap effects and the Windows 8+ swap chain flags
// (ALLOW_TEARING, ALLOW_TEARING... all of them) do not exist on Windows 7;
// the request is served with DXGI_SWAP_EFFECT_DISCARD, the Blt model, which
// is the closest equivalent Windows 7 can present.
//

HRESULT KxDxCreateSwapChainForHwndOnLegacyFactory(
                IN      PKXDX_DXGI_PROXY_FACTORY                This,
                IN      IUnknown                        *Device,
                IN      HWND                            Window,
                IN      PCDXGI_SWAP_CHAIN_DESC1         Desc,
                IN      CONST DXGI_SWAP_CHAIN_FULLSCREEN_DESC   *FullscreenDesc OPTIONAL,
                IN      IDXGIOutput                     *RestrictToOutput OPTIONAL,
        OUT     IDXGISwapChain1                 **SwapChain)
{
        HRESULT Result;
        HRESULT FirstResult;
        DXGI_SWAP_CHAIN_DESC LegacyDesc;
        IDXGISwapChain *InnerSwapChain;

        if (!ARGUMENT_PRESENT(Desc) || !ARGUMENT_PRESENT(SwapChain) ||
                !ARGUMENT_PRESENT(Device) || !ARGUMENT_PRESENT(Window)) {

                return DXGI_ERROR_INVALID_CALL;
        }

        *SwapChain = NULL;

        //
        // APPSPECIFICHACK (0052, Chromium only): reject alpha-blended swap
        // chains, exactly like the real DXGI 1.2 runtime does on Windows 8+.
        //
        // Chromium's GPU process composites menu popups (and other layered
        // UI - tooltips, omnibox dropdowns) with per-pixel transparency: on
        // a real Windows 10 it binds them through DirectComposition with a
        // CreateSwapChainForComposition swap chain. KxDx serves no
        // DirectComposition (dcomp.c answers E_NOINTERFACE), so Chromium
        // falls back to requesting an alpha-blended swap chain for the
        // popup's HWND. On real Windows that request FAILS - the DXGI
        // runtime answers DXGI_ERROR_INVALID_CALL for any
        // CreateSwapChainForHwnd with an alpha-blended AlphaMode ("alpha
        // blended swapchains must be created with
        // CreateSwapChainForComposition") - and Chromium then falls back
        // again, to its alpha-correct software path (the popup is painted
        // into a layered window with UpdateLayeredWindow, which honors
        // per-pixel alpha).
        //
        // The legacy translation below instead SUCCEEDED: a Blt-model
        // swap chain presents the premultiplied buffer with alpha ignored,
        // so every pixel which should be transparent (the rounded corners
        // and the drop shadow around a menu) came out opaque black - the
        // "black ugly border" around every menu of Chrome 159 x32 with the
        // GPU enabled (chrome --disable-gpu avoided the whole GPU popup
        // path, which is why the border disappeared there). Rejecting the
        // request like real DXGI does sends Chromium down its software
        // popup path, which paints the menus correctly, while the opaque
        // main-window swap chains (AlphaMode UNSPECIFIED/IGNORE) keep
        // their GPU presentation.
        //
        // The rejection is gated on the Chromium detection (and can be
        // disabled with DisableAppSpecific) because the other applications
        // this fork serves (Zed/gpui, NoteCraft, rscode) were tuned against
        // the permissive behavior of the 0015 translation.
        //

        if (!KexData->IfeoParameters.DisableAppSpecific &&
                (KexData->Flags & KEXDATA_FLAG_CHROMIUM) &&
                (Desc->AlphaMode == DXGI_ALPHA_MODE_PREMULTIPLIED ||
                 Desc->AlphaMode == DXGI_ALPHA_MODE_STRAIGHT)) {

                KexLogInformationEvent(
                        L"Rejected alpha-blended swap chain for window 0x%p "
                        L"(alpha mode %lu), matching the real DXGI 1.2 "
                        L"behavior (CreateSwapChainForHwnd fails these "
                        L"requests on Windows 8+; alpha blended swap chains "
                        L"require DirectComposition, which Windows 7 does "
                        L"not have). The caller is expected to fall back to "
                        L"its alpha-correct popup path.",
                        Window,
                        (ULONG) Desc->AlphaMode);

                return DXGI_ERROR_INVALID_CALL;
        }

        //
        // The legacy description is zeroed before any field is written.
        // The previous version of this function assigned every field of
        // DXGI_SWAP_CHAIN_DESC except Flags, so the uninitialized stack
        // garbage left in Flags was passed straight into
        // IDXGIFactory::CreateSwapChain, and the runtime answered every
        // translated request with DXGI_ERROR_INVALID_CALL (0x887A0001) -
        // the exact failure which ended Zed's renderer initialization on
        // builds 2388 and earlier. (The caller's flip-model flags, such as
        // DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING, have no DXGI 1.0 meaning and
        // must not be copied into the legacy description either; Flags
        // stays zero.)
        //

        KexRtlZeroMemory(&LegacyDesc, sizeof(LegacyDesc));

        LegacyDesc.BufferDesc.Width                     = Desc->Width;
        LegacyDesc.BufferDesc.Height                    = Desc->Height;
        LegacyDesc.BufferDesc.RefreshRate.Numerator     = 0;
        LegacyDesc.BufferDesc.RefreshRate.Denominator   = 0;
        LegacyDesc.BufferDesc.Format                    = Desc->Format;
        LegacyDesc.BufferDesc.ScanlineOrdering          = DXGI_MODE_SCANLINE_ORDER_UNSPECIFIED;
        LegacyDesc.BufferDesc.Scaling                   = DXGI_MODE_SCALING_UNSPECIFIED;

        LegacyDesc.SampleDesc                           = Desc->SampleDesc;
        LegacyDesc.BufferUsage                          = Desc->BufferUsage;
        LegacyDesc.BufferCount                          = Desc->BufferCount;

        LegacyDesc.OutputWindow                         = Window;
        LegacyDesc.Windowed                             = TRUE;
        LegacyDesc.SwapEffect                           = DXGI_SWAP_EFFECT_DISCARD;
        LegacyDesc.Flags                                = 0;

        if (FullscreenDesc != NULL) {
                LegacyDesc.Windowed = FullscreenDesc->Windowed;

                if (!FullscreenDesc->Windowed) {
                        LegacyDesc.BufferDesc.RefreshRate       = FullscreenDesc->RefreshRate;
                        LegacyDesc.BufferDesc.ScanlineOrdering  = FullscreenDesc->ScanlineOrdering;
                        LegacyDesc.BufferDesc.Scaling           = FullscreenDesc->Scaling;
                }
        }

        if (LegacyDesc.BufferCount == 0) {
                LegacyDesc.BufferCount = 1;
        }

        //
        // The legacy Blt-model IDXGIFactory::CreateSwapChain (DXGI 1.0) accepts
        // at most two buffers with DXGI_SWAP_EFFECT_DISCARD, while callers
        // translated here commonly ask for three (Zed's renderer asks for
        // three). A count above two is rejected with DXGI_ERROR_INVALID_CALL,
        // so it is clamped to two, which every driver accepts and which costs
        // one extra buffer at worst.
        //

        if (LegacyDesc.BufferCount > 2) {
                KexLogInformationEvent(
                        L"CreateSwapChainForHwnd translation: the caller requested %lu "
                        L"buffers; a legacy DISCARD swap chain accepts at most 2, so "
                        L"the chain is created with 2.",
                        (ULONG) LegacyDesc.BufferCount);

                LegacyDesc.BufferCount = 2;
        }

        //
        // The caller's request and the exact legacy parameters which are
        // about to be sent to IDXGIFactory::CreateSwapChain are logged
        // together, so that any remaining failure on a Windows 7 machine is
        // reproducible from the log alone.
        //

        KexLogInformationEvent(
                L"CreateSwapChainForHwnd translation for window 0x%p: the caller "
                L"requested %lux%lu, format %lu, SampleDesc %lu/%lu, usage 0x%lx, "
                L"%lu buffers, SwapEffect %lu, scaling %lu, alpha mode %lu, flags "
                L"0x%08lx; serving it as a legacy DISCARD swap chain with "
                L"SampleDesc %lu/%lu, usage 0x%lx, %lu buffers, windowed %lu, "
                L"flags 0x%08lx.",
                Window,
                Desc->Width,
                Desc->Height,
                Desc->Format,
                Desc->SampleDesc.Count,
                Desc->SampleDesc.Quality,
                (ULONG) Desc->BufferUsage,
                Desc->BufferCount,
                (ULONG) Desc->SwapEffect,
                (ULONG) Desc->Scaling,
                (ULONG) Desc->AlphaMode,
                Desc->Flags,
                LegacyDesc.SampleDesc.Count,
                LegacyDesc.SampleDesc.Quality,
                (ULONG) LegacyDesc.BufferUsage,
                LegacyDesc.BufferCount,
                (ULONG) LegacyDesc.Windowed,
                LegacyDesc.Flags);

        Result = IDXGIFactory1_CreateSwapChain(
                This->InnerFactory1, Device, &LegacyDesc, &InnerSwapChain);

        //
        // If the translated request is still refused, retry once with the
        // most conservative BitBlt parameters which every Windows 7 runtime
        // accepts. This catches callers whose SampleDesc, BufferUsage or
        // fullscreen description is unusual on a legacy factory, and the
        // second HRESULT is logged so the cause is visible either way.
        //

        if (FAILED(Result)) {
                FirstResult = Result;

                LegacyDesc.SampleDesc.Count               = 1;
                LegacyDesc.SampleDesc.Quality             = 0;
                LegacyDesc.BufferUsage                     = (DXGI_USAGE) 0x20;    // DXGI_USAGE_RENDER_TARGET_OUTPUT
                LegacyDesc.BufferCount                     = 1;
                LegacyDesc.Flags                           = 0;
                LegacyDesc.Windowed                        = TRUE;
                LegacyDesc.BufferDesc.RefreshRate.Numerator        = 0;
                LegacyDesc.BufferDesc.RefreshRate.Denominator      = 0;
                LegacyDesc.BufferDesc.ScanlineOrdering             = DXGI_MODE_SCANLINE_ORDER_UNSPECIFIED;
                LegacyDesc.BufferDesc.Scaling                      = DXGI_MODE_SCALING_UNSPECIFIED;

                KexLogWarningEvent(
                        L"The first legacy CreateSwapChain attempt for window 0x%p "
                        L"failed with 0x%08lx; retrying with canonical BitBlt "
                        L"parameters (SampleDesc 1/0, RENDER_TARGET_OUTPUT, 1 "
                        L"buffer, windowed, no flags).",
                        Window,
                        FirstResult);

                Result = IDXGIFactory1_CreateSwapChain(
                        This->InnerFactory1, Device, &LegacyDesc, &InnerSwapChain);

                if (FAILED(Result)) {
                        KexLogWarningEvent(
                                L"IDXGIFactory::CreateSwapChain failed while translating "
                                L"CreateSwapChainForHwnd for window 0x%p: the translated "
                                L"request failed with 0x%08lx and the canonical retry "
                                L"failed with 0x%08lx. The caller requested %lux%lu, %lu "
                                L"buffers, format %lu, SampleDesc %lu/%lu, usage 0x%lx, "
                                L"flags 0x%08lx.",
                                Window,
                                FirstResult,
                                Result,
                                Desc->Width,
                                Desc->Height,
                                Desc->BufferCount,
                                Desc->Format,
                                Desc->SampleDesc.Count,
                                Desc->SampleDesc.Quality,
                                (ULONG) Desc->BufferUsage,
                                Desc->Flags);

                        return Result;
                }
        }

        KexLogInformationEvent(
                L"Served IDXGIFactory2::CreateSwapChainForHwnd on Windows 7 by creating "
                L"a legacy Blt-model swap chain for window 0x%p through "
                L"IDXGIFactory::CreateSwapChain. The caller requested "
                L"SwapEffect=%lu, BufferCount=%lu, Flags=0x%08lx; the chain was "
                L"created with SwapEffect=DISCARD.",
                Window,
                (ULONG) Desc->SwapEffect,
                Desc->BufferCount,
                Desc->Flags);

        Result = WrapDXGISwapChain(
                This, InnerSwapChain, Window, RestrictToOutput, SwapChain);

        SafeRelease(InnerSwapChain);
        return Result;
}
