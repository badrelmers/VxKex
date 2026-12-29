#pragma once

#include <KexComm.h>
#include <KexDll.h>
#include <KxDx.h>

EXTERN PKEX_PROCESS_DATA KexData;

typedef interface IMFMediaBuffer                IMFMediaBuffer;
typedef interface IMFDXGIDeviceManager  IMFDXGIDeviceManager;

//
// The Windows 7 SDK's d3dcommon.h does not define the feature levels
// beyond 11_0, so they are defined here for the MSVC builds. The mingw
// toolchain's d3dcommon.h already defines them as enumerators, and a
// macro of the same name would collide with the enum, so the defines
// are skipped there.
//

#if !defined(__MINGW32__)
#define D3D_FEATURE_LEVEL_11_1  ((D3D_FEATURE_LEVEL) 0xb100)
#define D3D_FEATURE_LEVEL_12_0  ((D3D_FEATURE_LEVEL) 0xc000)
#define D3D_FEATURE_LEVEL_12_1  ((D3D_FEATURE_LEVEL) 0xc100)
#define D3D_FEATURE_LEVEL_12_2  ((D3D_FEATURE_LEVEL) 0xc200)
#endif

//
// IDXGIFactory proxy COM object (dxgifactory.c)
//

typedef struct _KXDX_DXGI_PROXY_FACTORY *PKXDX_DXGI_PROXY_FACTORY;

typedef struct {
        //
        // IUnknown
        //

        HRESULT (STDMETHODCALLTYPE *QueryInterface)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      REFIID                                          RefIID,
                OUT     PPVOID                                          Object);

        ULONG (STDMETHODCALLTYPE *AddRef)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This);

        ULONG (STDMETHODCALLTYPE *Release)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This);

        //
        // IDXGIObject
        //

        HRESULT (STDMETHODCALLTYPE *SetPrivateData)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      REFGUID                                         Name,
                IN      UINT                                            DataCb,
                IN      PCVOID                                          Data);

        HRESULT (STDMETHODCALLTYPE *SetPrivateDataInterface)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      REFGUID                                         Name,
                IN      CONST IUnknown                          *Interface OPTIONAL);

        HRESULT (STDMETHODCALLTYPE *GetPrivateData)(
                IN              PKXDX_DXGI_PROXY_FACTORY        This,
                IN              REFGUID                                         Name,
                IN OUT  PULONG                                          DataCb,
                OUT             PVOID                                           Data);

        HRESULT (STDMETHODCALLTYPE *GetParent)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      REFIID                                          RefIID,
                OUT     PPVOID                                          Parent);

        //
        // IDXGIFactory
        //

        HRESULT (STDMETHODCALLTYPE *EnumAdapters)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      ULONG                                           Index,
                OUT     IDXGIAdapter                            **Adapter);

        HRESULT (STDMETHODCALLTYPE *MakeWindowAssociation)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      HWND                                            Window,
                IN      UINT                                            Flags);

        HRESULT (STDMETHODCALLTYPE *GetWindowAssociation)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                OUT     HWND                                            *Window);

        HRESULT (STDMETHODCALLTYPE *CreateSwapChain)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      IUnknown                                        *Device,
                IN      DXGI_SWAP_CHAIN_DESC            *Desc,
                OUT     IDXGISwapChain                          **SwapChain);

        HRESULT (STDMETHODCALLTYPE *CreateSoftwareAdapter)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      HMODULE                                         Module,
                OUT     IDXGIAdapter                            **Adapter);

        //
        // IDXGIFactory1
        //

        HRESULT (STDMETHODCALLTYPE *EnumAdapters1)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      ULONG                                           Index,
                OUT     IDXGIAdapter1                           **Adapter);

        BOOL (STDMETHODCALLTYPE *IsCurrent)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This);

        //
        // IDXGIFactory2
        //

        BOOL (STDMETHODCALLTYPE *IsWindowedStereoEnabled)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This);

        HRESULT (STDMETHODCALLTYPE *CreateSwapChainForHwnd)(
                IN      PKXDX_DXGI_PROXY_FACTORY                                This,
                IN      IUnknown                                                                *Device,
                IN      HWND                                                                    Window,
                IN      PCDXGI_SWAP_CHAIN_DESC1                                 Desc,
                IN      CONST DXGI_SWAP_CHAIN_FULLSCREEN_DESC   *FullscreenDesc OPTIONAL,
                IN      IDXGIOutput                                                             *RestrictToOutput OPTIONAL,
                OUT     IDXGISwapChain1                                                 **SwapChain);

        HRESULT (STDMETHODCALLTYPE *CreateSwapChainForCoreWindow)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      IUnknown                                        *Device,
                IN      IUnknown                                        *Window,
                IN      PCDXGI_SWAP_CHAIN_DESC1         Desc,
                IN      IDXGIOutput                                     *RestrictToOutput OPTIONAL,
                OUT     IDXGISwapChain1                         **SwapChain);

        HRESULT (STDMETHODCALLTYPE *GetSharedResourceAdapterLuid)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      HANDLE                                          Resource,
                OUT     PLUID                                           Luid);

        HRESULT (STDMETHODCALLTYPE *RegisterStereoStatusWindow)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      HWND                                            Window,
                IN      UINT                                            Message,
                OUT     PULONG                                          Cookie);

        HRESULT (STDMETHODCALLTYPE *RegisterStereoStatusEvent)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      HANDLE                                          EventHandle,
                OUT     PULONG                                          Cookie);

        VOID (STDMETHODCALLTYPE *UnregisterStereoStatus)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      ULONG                                           Cookie);

        HRESULT (STDMETHODCALLTYPE *RegisterOcclusionStatusWindow)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      HWND                                            Window,
                IN      UINT                                            Message,
                OUT     PULONG                                          Cookie);

        HRESULT (STDMETHODCALLTYPE *RegisterOcclusionStatusEvent)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      HANDLE                                          EventHandle,
                OUT     PULONG                                          Cookie);

        VOID (STDMETHODCALLTYPE *UnregisterOcclusionStatus)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      ULONG                                           Cookie);

        HRESULT (STDMETHODCALLTYPE *CreateSwapChainForComposition)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      IUnknown                                        *Device,
                IN      PCDXGI_SWAP_CHAIN_DESC1         Desc,
                IN      IDXGIOutput                                     *RestrictToOutput OPTIONAL,
                OUT     IDXGISwapChain1                         **SwapChain);

        //
        // IDXGIFactory3
        //

        ULONG (STDMETHODCALLTYPE *GetCreationFlags)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This);

        //
        // IDXGIFactory4
        //

        HRESULT (STDMETHODCALLTYPE *EnumAdapterByLuid)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      LUID                                            AdapterLuid,
                IN      REFIID                                          RefIID,
                OUT     PPVOID                                          Adapter);

        HRESULT (STDMETHODCALLTYPE *EnumWarpAdapter)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      REFIID                                          RefIID,
                OUT     PPVOID                                          Adapter);

        //
        // IDXGIFactory5
        //

        HRESULT (STDMETHODCALLTYPE *CheckFeatureSupport)(
                IN              PKXDX_DXGI_PROXY_FACTORY        This,
                IN              DXGI_FEATURE                            Feature,
                IN OUT  PVOID                                           FeatureSupportData,
                IN              ULONG                                           FeatureSupportDataSize);

        //
        // IDXGIFactory6
        //

        HRESULT (STDMETHODCALLTYPE *EnumAdapterByGpuPreference)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      ULONG                                           Index,
                IN      DXGI_GPU_PREFERENCE                     Preference,
                IN      REFIID                                          RefIID,
                OUT     PPVOID                                          Adapter);

        //
        // IDXGIFactory7
        //

        HRESULT (STDMETHODCALLTYPE *RegisterAdaptersChangedEvent)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      HANDLE                                          Event,
                OUT     PULONG                                          Cookie);

        HRESULT (STDMETHODCALLTYPE *UnregisterAdaptersChangedEvent)(
                IN      PKXDX_DXGI_PROXY_FACTORY        This,
                IN      ULONG                                           Cookie);
} TYPEDEF_TYPE_NAME(KXDX_DXGI_PROXY_FACTORY_VTBL);

typedef struct _KXDX_DXGI_PROXY_FACTORY {
        PCKXDX_DXGI_PROXY_FACTORY_VTBL  lpVtbl;

        union {
                IDXGIFactory1                           *InnerFactory1;
                IDXGIFactory2                           *InnerFactory2;
        };

        LONG                                                    RefCount;

        // Either 1 or 2. If 1, InnerFactory is an IDXGIFactory1*; if 2, InnerFactory2
        // is an IDXGIFactory2*.
        ULONG                                                   NativeOSFactoryLevel;
} TYPEDEF_TYPE_NAME(KXDX_DXGI_PROXY_FACTORY);

EXTERN REFIID SupportedDXGIFactoryIIDs[8];

HRESULT WrapDXGIFactory(
        IN      IDXGIFactory                            *InnerFactory,
        OUT     PPKXDX_DXGI_PROXY_FACTORY       ProxyFactory);

//
// IDXGIFactoryMedia proxy COM object (dxgifactorymedia.c)
//
// IDXGIFactoryMedia (dxgi1_3.h, Windows 8.1) is an IUnknown based
// interface; its methods do not extend the IDXGIFactory vtable, so it
// cannot be served from the proxy factory's vtable and gets its own
// proxy type instead. The two media methods are logged stubs, because
// DirectComposition surface handles do not exist on Windows 7.
//

typedef struct _KXDX_DXGI_MEDIA_FACTORY *PKXDX_DXGI_MEDIA_FACTORY;

typedef struct {
        //
        // IUnknown
        //

        HRESULT (STDMETHODCALLTYPE *QueryInterface)(
                IN      PKXDX_DXGI_MEDIA_FACTORY        This,
                IN      REFIID                                  RefIID,
                OUT     PPVOID                                  Object);

        ULONG (STDMETHODCALLTYPE *AddRef)(
                IN      PKXDX_DXGI_MEDIA_FACTORY        This);

        ULONG (STDMETHODCALLTYPE *Release)(
                IN      PKXDX_DXGI_MEDIA_FACTORY        This);

        //
        // IDXGIFactoryMedia
        //

        HRESULT (STDMETHODCALLTYPE *CreateSwapChainForCompositionSurfaceHandle)(
                IN      PKXDX_DXGI_MEDIA_FACTORY        This,
                IN      IUnknown                                *Device,
                IN      HANDLE                                  Surface OPTIONAL,
                IN      PCDXGI_SWAP_CHAIN_DESC1         Desc,
                IN      IDXGIOutput                                     *RestrictToOutput OPTIONAL,
                OUT     IDXGISwapChain1                         **SwapChain);

        HRESULT (STDMETHODCALLTYPE *CreateDecodeSwapChainForCompositionSurfaceHandle)(
                IN      PKXDX_DXGI_MEDIA_FACTORY        This,
                IN      IUnknown                                *Device,
                IN      HANDLE                                  Surface OPTIONAL,
                IN      PVOID                                   Desc,   // DXGI_DECODE_SWAP_CHAIN_DESC*
                IN      IDXGIResource                           *YuvDecodeBuffers,
                IN      IDXGIOutput                                     *RestrictToOutput OPTIONAL,
                OUT     PVOID                                   SwapChain);     // IDXGIDecodeSwapChain**
} TYPEDEF_TYPE_NAME(KXDX_DXGI_MEDIA_FACTORY_VTBL);

typedef struct _KXDX_DXGI_MEDIA_FACTORY {
        PCKXDX_DXGI_MEDIA_FACTORY_VTBL  lpVtbl;

        IDXGIFactory1                                   *InnerFactory1;

        LONG                                            RefCount;
} TYPEDEF_TYPE_NAME(KXDX_DXGI_MEDIA_FACTORY);

HRESULT WrapDXGIFactoryMedia(
        IN      IDXGIFactory                            *InnerFactory,
        OUT     PPKXDX_DXGI_MEDIA_FACTORY       ProxyFactory);

//
// IDXGISwapChain1 proxy COM object (dxgiswapchain.c)
//
// Wraps a Windows 7 legacy (Blt model) IDXGISwapChain so that callers of
// IDXGIFactory2::CreateSwapChainForHwnd receive an IDXGISwapChain1. The
// IDXGISwapChain base methods forward to the inner chain; the
// IDXGISwapChain1-only methods answer with benign values.
//

typedef struct _KXDX_DXGI_PROXY_SWAPCHAIN *PKXDX_DXGI_PROXY_SWAPCHAIN;

typedef struct {
        //
        // IUnknown
        //

        HRESULT (STDMETHODCALLTYPE *QueryInterface)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      REFIID                          RefIID,
                OUT     PPVOID                          Object);

        ULONG (STDMETHODCALLTYPE *AddRef)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This);

        ULONG (STDMETHODCALLTYPE *Release)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This);

        //
        // IDXGIObject
        //

        HRESULT (STDMETHODCALLTYPE *SetPrivateData)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      REFGUID                         Name,
                IN      UINT                            DataCb,
                IN      PCVOID                          Data);

        HRESULT (STDMETHODCALLTYPE *SetPrivateDataInterface)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      REFGUID                         Name,
                IN      CONST IUnknown          *Interface OPTIONAL);

        HRESULT (STDMETHODCALLTYPE *GetPrivateData)(
                IN              PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN              REFGUID                         Name,
                IN OUT  PUINT                           DataCb,
                OUT     PVOID                           Data);

        // named SwapChainGetParent to avoid a conflict with GetParent in winuser.h
        HRESULT (STDMETHODCALLTYPE *SwapChainGetParent)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      REFIID                          RefIID,
                OUT     PPVOID                          Parent);

        //
        // IDXGIDeviceSubObject
        //

        HRESULT (STDMETHODCALLTYPE *GetDevice)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      REFIID                          RefIID,
                OUT     PPVOID                          Device);

        //
        // IDXGISwapChain
        //

        HRESULT (STDMETHODCALLTYPE *Present)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      UINT                            SyncInterval,
                IN      UINT                            Flags);

        HRESULT (STDMETHODCALLTYPE *GetBuffer)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      UINT                            Buffer,
                IN      REFIID                          RefIID,
                OUT     PPVOID                          Surface);

        HRESULT (STDMETHODCALLTYPE *SetFullscreenState)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      BOOL                            Fullscreen,
                IN      IDXGIOutput                     *Target OPTIONAL);

        HRESULT (STDMETHODCALLTYPE *GetFullscreenState)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     PBOOL                           Fullscreen OPTIONAL,
                OUT     IDXGIOutput                     **Target OPTIONAL);

        HRESULT (STDMETHODCALLTYPE *GetDesc)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     DXGI_SWAP_CHAIN_DESC            *Desc);

        HRESULT (STDMETHODCALLTYPE *ResizeBuffers)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      UINT                            BufferCount,
                IN      UINT                            Width,
                IN      UINT                            Height,
                IN      DXGI_FORMAT                     NewFormat,
                IN      UINT                            SwapChainFlags);

        HRESULT (STDMETHODCALLTYPE *ResizeTarget)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      CONST DXGI_MODE_DESC            *NewTargetParameters);

        HRESULT (STDMETHODCALLTYPE *GetContainingOutput)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     IDXGIOutput                     **Output);

        HRESULT (STDMETHODCALLTYPE *GetFrameStatistics)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     DXGI_FRAME_STATISTICS           *Stats);

        HRESULT (STDMETHODCALLTYPE *GetLastPresentCount)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     PUINT                           LastPresentCount);

        //
        // IDXGISwapChain1
        //

        HRESULT (STDMETHODCALLTYPE *GetDesc1)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     DXGI_SWAP_CHAIN_DESC1           *Desc);

        HRESULT (STDMETHODCALLTYPE *GetFullscreenDesc)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     DXGI_SWAP_CHAIN_FULLSCREEN_DESC *Desc);

        HRESULT (STDMETHODCALLTYPE *GetHwnd)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     HWND                            *Window);

        HRESULT (STDMETHODCALLTYPE *GetCoreWindow)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      REFIID                          RefIID,
                OUT     PPVOID                          CoreWindow);

        HRESULT (STDMETHODCALLTYPE *Present1)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      UINT                            SyncInterval,
                IN      UINT                            PresentFlags,
                IN      CONST DXGI_PRESENT_PARAMETERS   *PresentParameters OPTIONAL);

        BOOL (STDMETHODCALLTYPE *IsTemporaryMonoSupported)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This);

        HRESULT (STDMETHODCALLTYPE *GetRestrictToOutput)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     IDXGIOutput                     **RestrictToOutput);

        HRESULT (STDMETHODCALLTYPE *SetBackgroundColor)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      CONST DXGI_RGBA                 *Color);

        HRESULT (STDMETHODCALLTYPE *GetBackgroundColor)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     DXGI_RGBA                       *Color);

        HRESULT (STDMETHODCALLTYPE *SetRotation)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                IN      DXGI_MODE_ROTATION              Rotation);

        HRESULT (STDMETHODCALLTYPE *GetRotation)(
                IN      PKXDX_DXGI_PROXY_SWAPCHAIN      This,
                OUT     DXGI_MODE_ROTATION              *Rotation);
} TYPEDEF_TYPE_NAME(KXDX_DXGI_PROXY_SWAPCHAIN_VTBL);

typedef struct _KXDX_DXGI_PROXY_SWAPCHAIN {
        PCKXDX_DXGI_PROXY_SWAPCHAIN_VTBL        lpVtbl;

        IDXGISwapChain                                  *InnerSwapChain;
        PKXDX_DXGI_PROXY_FACTORY                        Factory;

        HWND                                            Window;
        IDXGIOutput                                     *RestrictToOutput;

        DXGI_RGBA                                       BackgroundColor;
        DXGI_MODE_ROTATION                              Rotation;

        LONG                                            RefCount;
} TYPEDEF_TYPE_NAME(KXDX_DXGI_PROXY_SWAPCHAIN);

HRESULT WrapDXGISwapChain(
        IN      PKXDX_DXGI_PROXY_FACTORY                Factory,
        IN      IDXGISwapChain                          *InnerSwapChain,
        IN      HWND                                    Window,
        IN      IDXGIOutput                             *RestrictToOutput OPTIONAL,
        OUT     IDXGISwapChain1                         **SwapChain);

HRESULT KxDxCreateSwapChainForHwndOnLegacyFactory(
        IN      PKXDX_DXGI_PROXY_FACTORY                This,
        IN      IUnknown                                *Device,
        IN      HWND                                    Window,
        IN      PCDXGI_SWAP_CHAIN_DESC1                 Desc,
        IN      CONST DXGI_SWAP_CHAIN_FULLSCREEN_DESC   *FullscreenDesc OPTIONAL,
        IN      IDXGIOutput                             *RestrictToOutput OPTIONAL,
        OUT     IDXGISwapChain1                         **SwapChain);

// transwin.c (0055: the Chromium translucent-window swap chain guard;
// patches the real dxgi factory vtable so translucent windows are refused
// a GPU swap chain and Chromium falls back to the alpha-correct software
// path)

VOID KxDxInstallTranslucentWindowGuard(
        VOID);

//
// IDXGIAdapter proxy COM object (dxgiadapter.c)
//

typedef struct _KXDX_DXGI_PROXY_ADAPTER *PKXDX_DXGI_PROXY_ADAPTER;

typedef struct {
        //
        // IUnknown
        //

        HRESULT (STDMETHODCALLTYPE *QueryInterface)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                IN      REFIID                                          RefIID,
                OUT     PPVOID                                          Object);

        ULONG (STDMETHODCALLTYPE *AddRef)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This);

        ULONG (STDMETHODCALLTYPE *Release)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This);

        //
        // IDXGIObject
        //

        HRESULT (STDMETHODCALLTYPE *SetPrivateData)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                IN      REFGUID                                         Name,
                IN      ULONG                                           DataCb,
                IN      PCVOID                                          Data);

        HRESULT (STDMETHODCALLTYPE *SetPrivateDataInterface)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                IN      REFGUID                                         Name,
                IN      CONST IUnknown                          *Interface OPTIONAL);

        HRESULT (STDMETHODCALLTYPE *GetPrivateData)(
                IN              PKXDX_DXGI_PROXY_ADAPTER        This,
                IN              REFGUID                                         Name,
                IN OUT  PULONG                                          DataCb,
                OUT             PVOID                                           Data);

        HRESULT (STDMETHODCALLTYPE *GetParent)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                IN      REFIID                                          RefIID,
                OUT     PPVOID                                          Parent);

        //
        // IDXGIAdapter
        //

        HRESULT (STDMETHODCALLTYPE *EnumOutputs)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                IN      ULONG                                           Index,
                OUT     IDXGIOutput                                     **Output);

        HRESULT (STDMETHODCALLTYPE *GetDesc)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                OUT     DXGI_ADAPTER_DESC                       *Desc);

        HRESULT (STDMETHODCALLTYPE *CheckInterfaceSupport)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                IN      REFGUID                                         InterfaceName,
                OUT     PLARGE_INTEGER                          UMDVersion);

        //
        // IDXGIAdapter1
        //

        HRESULT (STDMETHODCALLTYPE *GetDesc1)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                OUT     DXGI_ADAPTER_DESC1                      *Desc);

        //
        // IDXGIAdapter2
        //

        HRESULT (STDMETHODCALLTYPE *GetDesc2)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                OUT     PDXGI_ADAPTER_DESC2                     Desc);

        //
        // IDXGIAdapter3
        //

        HRESULT (STDMETHODCALLTYPE *RegisterHardwareContentProtectionTeardownStatusEvent)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                IN      HANDLE                                          EventHandle,
                OUT     PULONG                                          Cookie);

        VOID (STDMETHODCALLTYPE *UnregisterHardwareContentProtectionTeardownStatus)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                IN      ULONG                                           Cookie);

        HRESULT (STDMETHODCALLTYPE *QueryVideoMemoryInfo)(
                IN      PKXDX_DXGI_PROXY_ADAPTER                This,
                IN      ULONG                                                   NodeIndex,
                IN      DXGI_MEMORY_SEGMENT_GROUP               MemorySegmentGroup,
                OUT     PDXGI_QUERY_VIDEO_MEMORY_INFO   VideoMemoryInfo);

        HRESULT (STDMETHODCALLTYPE *SetVideoMemoryReservation)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                IN      ULONG                                           NodeIndex,
                IN      DXGI_MEMORY_SEGMENT_GROUP       MemorySegmentGroup,
                IN      ULONGLONG                                       Reservation);

        HRESULT (STDMETHODCALLTYPE *RegisterVideoMemoryBudgetChangeNotificationEvent)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                IN      HANDLE                                          EventHandle,
                OUT     PULONG                                          Cookie);

        VOID (STDMETHODCALLTYPE *UnregisterVideoMemoryBudgetChangeNotification)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                IN      ULONG                                           Cookie);

        //
        // IDXGIAdapter4
        //

        HRESULT (STDMETHODCALLTYPE *GetDesc3)(
                IN      PKXDX_DXGI_PROXY_ADAPTER        This,
                OUT     PDXGI_ADAPTER_DESC3                     Desc);
} TYPEDEF_TYPE_NAME(KXDX_DXGI_PROXY_ADAPTER_VTBL);

typedef struct _KXDX_DXGI_PROXY_ADAPTER {
        PCKXDX_DXGI_PROXY_ADAPTER_VTBL  lpVtbl;
        PKXDX_DXGI_PROXY_FACTORY                ParentFactory;

        union {
                IDXGIAdapter1                           *InnerAdapter1;
                IDXGIAdapter2                           *InnerAdapter2;
        };

        LONG                                                    RefCount;
        ULONG                                                   NativeOSAdapterLevel;
} TYPEDEF_TYPE_NAME(KXDX_DXGI_PROXY_ADAPTER);

EXTERN REFIID SupportedDXGIAdapterIIDs[5];

HRESULT WrapDXGIAdapter(
        IN      IDXGIAdapter                            *InnerAdapter,
        IN      PKXDX_DXGI_PROXY_FACTORY        ParentFactory,
        OUT     PPKXDX_DXGI_PROXY_ADAPTER       ProxyAdapter);

//
// d3d11interop.c
//
// Minimal WinRT type declarations. The Windows 7 SDK predates WinRT, so
// HSTRING and IInspectable do not exist in its headers. As far as we are
// concerned they are opaque pointer types.

#ifndef _WINSTRING_H_
typedef struct HSTRING__ *HSTRING;
#endif

typedef struct IInspectable IInspectable;

//
// Windows.Graphics.DirectX.Direct3D11.Direct3DMultisampleDescription and
// Direct3DSurfaceDescription. These are plain inline structures. Note that
// the WinRT DirectXPixelFormat enum uses numeric values identical to
// DXGI_FORMAT, so the Format field is simply the DXGI_FORMAT value
// reinterpreted as DirectXPixelFormat.
//

typedef struct _DIRECT3D_MULTISAMPLE_DESCRIPTION {
        LONG                                                                    Count;
        LONG                                                                    Quality;
} TYPEDEF_TYPE_NAME(DIRECT3D_MULTISAMPLE_DESCRIPTION);

typedef struct _DIRECT3D_SURFACE_DESCRIPTION {
        LONG                                                                    Width;
        LONG                                                                    Height;
        LONG                                                                    Format;                         // DirectXPixelFormat == DXGI_FORMAT
        DIRECT3D_MULTISAMPLE_DESCRIPTION        Multisample;
} TYPEDEF_TYPE_NAME(DIRECT3D_SURFACE_DESCRIPTION);

//
// The WinRT D3D11 interop object. It wraps a COM object (an IDXGIDevice or
// an IDXGISurface) and presents it as a Windows.Graphics.DirectX.
// Direct3D11.IDirect3DDevice or IDirect3DSurface. Those interfaces derive
// from IInspectable and add exactly one method each - IDirect3DDevice adds
// Trim() and IDirect3DSurface adds the Description property - at vtbl slot
// 6.
//
// The interop object also implements Direct3D11.IDirect3DDxgiInterfaceAccess,
// which is how callers retrieve the original COM interface. Since
// IDirect3DDxgiInterfaceAccess derives from IUnknown rather than
// IInspectable, its GetInterface method occupies vtbl slot 3, which is
// incompatible with the IInspectable GetIids slot layout. The interop
// object therefore exposes it through a separate sub-object (the
// AccessObject member below) with its own vtbl; QueryInterface for
// IID_IDirect3DDxgiInterfaceAccess returns the address of that sub-object,
// as per standard COM multiple-interface rules.
//

typedef struct _KXDX_D3D11_INTEROP_OBJECT *PKXDX_D3D11_INTEROP_OBJECT;
typedef struct _KXDX_D3D11_INTEROP_ACCESS *PKXDX_D3D11_INTEROP_ACCESS;

typedef struct {
        //
        // IUnknown
        //

        HRESULT (STDMETHODCALLTYPE *QueryInterface)(
                IN      PKXDX_D3D11_INTEROP_OBJECT      This,
                IN      REFIID                                          RefIID,
                OUT     PPVOID                                          Object);

        ULONG (STDMETHODCALLTYPE *AddRef)(
                IN      PKXDX_D3D11_INTEROP_OBJECT      This);

        ULONG (STDMETHODCALLTYPE *Release)(
                IN      PKXDX_D3D11_INTEROP_OBJECT      This);

        //
        // IInspectable
        //

        HRESULT (STDMETHODCALLTYPE *GetIids)(
                IN      PKXDX_D3D11_INTEROP_OBJECT      This,
                OUT     PULONG                                          NumberOfIids,
                OUT     IID                                             **Iids);

        HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(
                IN      PKXDX_D3D11_INTEROP_OBJECT      This,
                OUT     HSTRING                                         *ClassName);

        HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(
                IN      PKXDX_D3D11_INTEROP_OBJECT      This,
                OUT     PULONG                                          TrustLevel);

        //
        // Slot 6: the single method which the WinRT interface this object
        // claims to implement adds after IInspectable - either
        // IDirect3DDevice::Trim(This) or IDirect3DSurface::get_Description(This,
        // Description). The slot is declared with get_Description's signature
        // because it is the wider of the two; the Trim implementation ignores
        // its second parameter. This is safe because VxKex is x64-only, so a
        // Trim caller which passes only (This) merely leaves the second
        // argument register unused.
        //

        HRESULT (STDMETHODCALLTYPE *WinRTMethod)(
                IN      PKXDX_D3D11_INTEROP_OBJECT      This,
                OUT     PDIRECT3D_SURFACE_DESCRIPTION   Description);
} TYPEDEF_TYPE_NAME(KXDX_D3D11_INTEROP_OBJECT_VTBL);

typedef struct {
        //
        // IUnknown
        //

        HRESULT (STDMETHODCALLTYPE *QueryInterface)(
                IN      PKXDX_D3D11_INTEROP_ACCESS      This,
                IN      REFIID                                          RefIID,
                OUT     PPVOID                                          Object);

        ULONG (STDMETHODCALLTYPE *AddRef)(
                IN      PKXDX_D3D11_INTEROP_ACCESS      This);

        ULONG (STDMETHODCALLTYPE *Release)(
                IN      PKXDX_D3D11_INTEROP_ACCESS      This);

        //
        // IDirect3DDxgiInterfaceAccess
        //

        HRESULT (STDMETHODCALLTYPE *GetInterface)(
                IN      PKXDX_D3D11_INTEROP_ACCESS      This,
                IN      REFIID                                          RefIID,
                OUT     PPVOID                                          Object);
} TYPEDEF_TYPE_NAME(KXDX_D3D11_INTEROP_ACCESS_VTBL);

//
// The IDirect3DDxgiInterfaceAccess sub-object. This structure is embedded
// by value in the interop object; the sub-object's methods use
// CONTAINING_RECORD to reach the enclosing object.
//

typedef struct _KXDX_D3D11_INTEROP_ACCESS {
        PCKXDX_D3D11_INTEROP_ACCESS_VTBL        lpVtbl;
} TYPEDEF_TYPE_NAME(KXDX_D3D11_INTEROP_ACCESS);

typedef struct _KXDX_D3D11_INTEROP_OBJECT {
        //
        // The main (WinRT) view. lpVtbl points to either the device vtbl or
        // the surface vtbl, chosen when the object is created.
        //

        PCKXDX_D3D11_INTEROP_OBJECT_VTBL        lpVtbl;

        // The COM object wrapped by this interop object.
        IUnknown                                                                        *InnerObject;

        // Either &IID_IDirect3DDevice or &IID_IDirect3DSurface.
        CONST IID                                                                       *WinRTIID;

        LONG                                                                            RefCount;

        //
        // The IDirect3DDxgiInterfaceAccess sub-object.
        //

        KXDX_D3D11_INTEROP_ACCESS                       AccessObject;
} TYPEDEF_TYPE_NAME(KXDX_D3D11_INTEROP_OBJECT);



//
// rptnoint.c
//

VOID ReportNoInterfaceError(
        IN      REFIID  RefIID,
        IN      HRESULT Result,
        IN      PCWSTR  ErrorMessage);