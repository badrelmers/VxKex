///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     audio.c
//
// Abstract:
//
//     Implements the ActivateAudioInterfaceAsync export of mmdevapi.dll.
//
//     mmdevapi.dll exists on Windows 7, but ActivateAudioInterfaceAsync was
//     added in Windows 8, so applications which statically import it from
//     mmdevapi.dll (for example the Zed editor, through the Rust "windows"
//     crate's Win32_Media_Audio feature) fail to start with the error:
//
//       The procedure entry point ActivateAudioInterfaceAsync could not
//       be located in the dynamic link library mmdevapi.dll.
//
//     VxKex rewrites the mmdevapi.dll import to kx (see redirects.h; the
//     rest of mmdevapi.dll's exports are forwarded to the real DLL in
//     forwards.c), so this export makes such applications start again.
//
//     The implementation activates an audio interface on the default
//     audio endpoint through the Windows 7 MMDevice API:
//
//       - The operation object is returned immediately; the activation
//         itself happens on a worker thread, exactly like the real
//         asynchronous activation.
//       - The worker thread initializes COM (multi-threaded apartment),
//         creates the MMDeviceEnumerator, gets the default render
//         endpoint and activates the interface which the caller asked
//         for (riid) on it, then invokes the completion handler's
//         ActivateCompleted method.
//       - The caller retrieves the activation result with
//         IActivateAudioInterfaceAsyncOperation::GetActivateResult.
//
//     Documented deviations from the real implementation:
//
//       - The deviceInterfacePath is ignored. Windows 7 has no way to map
//         a device interface path (which is what Windows 8+ device
//         activation is designed around) to an MMDevice, so the default
//         render endpoint is activated instead. For callers which use
//         ActivateAudioInterfaceAsync for loopback capture of the
//         default audio output (like screen recording libraries), this
//         is the interface they are after anyway.
//       - The activation parameters (PROPVARIANT) are not forwarded to
//         IMMDevice::Activate. They are not used by the MMDevice
//         implementation for the interfaces in question.
//
//     The interface IIDs and the method signatures used here were
//     verified against the mmdeviceapi.h header of the MinGW-w64 project
//     and the bindings which the "windows" crate compiles into its
//     callers.
//
// Author:
//
//     badrelmers (20-Dec-2026)
//
// Environment:
//
//     Win32
//
// Revision History:
//
//     badrelmers           20-Dec-2026  Initial creation.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxmip.h"

#ifndef STDMETHODCALLTYPE
#define STDMETHODCALLTYPE __stdcall
#endif

//
// Values which the Windows 7 SDK headers either do not define here or
// which are declared locally to avoid depending on the COM headers.
//

#define KMA_CLSCTX_ALL                                          0x00000017
#define KMA_COINIT_MULTITHREADED                                0x00000000
#define KMA_ERENDER                                             0               // EDataFlow::eRender
#define KMA_ECONSOLE                                            0               // ERole::eConsole
#define KMA_E_ILLEGAL_METHOD_CALL                               ((HRESULT) 0x8000000E)

//
// IIDs and CLSIDs (verified against mmdeviceapi.h of MinGW-w64).
//

STATIC CONST GUID KmaIID_IUnknown = {
	0x00000000, 0x0000, 0x0000,
	{0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}
};

STATIC CONST GUID KmaIID_IActivateAudioInterfaceAsyncOperation = {
	0x72A22D78, 0xCDE4, 0x431D,
	{0xB8, 0xCC, 0x84, 0x3A, 0x71, 0x19, 0x9B, 0x6D}
};

STATIC CONST GUID KmaCLSID_MMDeviceEnumerator = {
	0xBCDE0395, 0xE52F, 0x467C,
	{0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}
};

STATIC CONST GUID KmaIID_IMMDeviceEnumerator = {
	0xA95664D2, 0x9614, 0x4F35,
	{0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}
};

///////////////////////////////////////////////////////////////////////////////
// Foreign objects, as seen by this module
///////////////////////////////////////////////////////////////////////////////

//
// The caller's IActivateAudioInterfaceCompletionHandler (IUnknown +
// ActivateCompleted, which we call but never implement).
//

typedef struct _KMA_COMPLETION_HANDLER_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *ActivateCompleted)(PVOID, PVOID);
} KMA_COMPLETION_HANDLER_VTBL, *PKMA_COMPLETION_HANDLER_VTBL;

typedef struct _KMA_COMPLETION_HANDLER {
	PKMA_COMPLETION_HANDLER_VTBL lpVtbl;
} KMA_COMPLETION_HANDLER, *PKMA_COMPLETION_HANDLER;

//
// IMMDeviceEnumerator, as seen by this module. Only the slots this module
// calls are declared; GetDefaultAudioEndpoint is the fifth slot (index 4).
//

typedef struct _KMA_DEVICEENUM_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	PVOID ReservedEnumAudioEndpoints;
	HRESULT (STDMETHODCALLTYPE *GetDefaultAudioEndpoint)(PVOID, ULONG, ULONG, PVOID *);
} KMA_DEVICEENUM_VTBL, *PKMA_DEVICEENUM_VTBL;

typedef struct _KMA_DEVICEENUM {
	PKMA_DEVICEENUM_VTBL lpVtbl;
} KMA_DEVICEENUM, *PKMA_DEVICEENUM;

//
// IMMDevice, as seen by this module. Activate is the fourth slot
// (index 3).
//

typedef struct _KMA_DEVICE_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *Activate)(PVOID, REFIID, DWORD, PVOID, PVOID *);
} KMA_DEVICE_VTBL, *PKMA_DEVICE_VTBL;

typedef struct _KMA_DEVICE {
	PKMA_DEVICE_VTBL lpVtbl;
} KMA_DEVICE, *PKMA_DEVICE;

///////////////////////////////////////////////////////////////////////////////
// Object types
///////////////////////////////////////////////////////////////////////////////

//
// The IActivateAudioInterfaceAsyncOperation object. It is a plain COM
// object (not an IInspectable one).
//

typedef struct _KMA_AUDIO_OPERATION KMA_AUDIO_OPERATION, *PKMA_AUDIO_OPERATION;

typedef struct _KMA_AUDIO_OPERATION_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PKMA_AUDIO_OPERATION, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PKMA_AUDIO_OPERATION);
	ULONG (STDMETHODCALLTYPE *Release)(PKMA_AUDIO_OPERATION);
	HRESULT (STDMETHODCALLTYPE *GetActivateResult)(PKMA_AUDIO_OPERATION, HRESULT *, PPVOID);
} KMA_AUDIO_OPERATION_VTBL, *PKMA_AUDIO_OPERATION_VTBL;
typedef CONST KMA_AUDIO_OPERATION_VTBL *PCKMA_AUDIO_OPERATION_VTBL;

typedef struct _KMA_AUDIO_OPERATION {
	PCKMA_AUDIO_OPERATION_VTBL lpVtbl;
	volatile LONG RefCount;

	//
	// Set once the worker thread has finished the activation. The result
	// members are only valid after this flag has been set.
	//

	volatile BOOLEAN IsCompleted;
	HRESULT ActivateResult;
	PVOID ActivatedInterface;       // IUnknown *, or NULL on failure
} KMA_AUDIO_OPERATION;

//
// The parameters of the worker thread.
//

typedef struct _KMA_AUDIO_WORK {
	GUID Riid;
	PKMA_COMPLETION_HANDLER CompletionHandler;
	PKMA_AUDIO_OPERATION Operation;
} KMA_AUDIO_WORK, *PKMA_AUDIO_WORK;

///////////////////////////////////////////////////////////////////////////////
// Prototypes
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE AudioOperationAddRef(
	IN      PKMA_AUDIO_OPERATION    Operation);

STATIC ULONG STDMETHODCALLTYPE AudioOperationRelease(
	IN      PKMA_AUDIO_OPERATION    Operation);

STATIC HRESULT STDMETHODCALLTYPE AudioOperationQueryInterface(
	IN      PKMA_AUDIO_OPERATION    Operation,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object);

STATIC HRESULT STDMETHODCALLTYPE AudioOperationGetActivateResult(
	IN      PKMA_AUDIO_OPERATION    Operation,
	OUT     HRESULT                 *Result,
	OUT     PPVOID                  ActivatedInterface);

STATIC HRESULT KxmaAudioOperationCreate(
	OUT     PKMA_AUDIO_OPERATION    *OutOperation);

STATIC VOID KxmaCompleteOperation(
	IN      PKMA_AUDIO_OPERATION    Operation,
	IN      PKMA_COMPLETION_HANDLER CompletionHandler,
	IN      HRESULT                 Result,
	IN      PVOID                   ActivatedInterface);

STATIC DWORD WINAPI KxmaAudioWorker(
	IN      PVOID                   Parameter);

STATIC BOOLEAN KxmaInitializeOle32(
	VOID);

///////////////////////////////////////////////////////////////////////////////
// Vtbls
///////////////////////////////////////////////////////////////////////////////

STATIC CONST KMA_AUDIO_OPERATION_VTBL KxmaAudioOperationVtbl = {
	AudioOperationQueryInterface,
	AudioOperationAddRef,
	AudioOperationRelease,
	AudioOperationGetActivateResult
};

///////////////////////////////////////////////////////////////////////////////
// ole32.dll (loaded dynamically so that kx.dll does not gain a static
// dependency on ole32.dll in processes which never activate an audio
// interface)
///////////////////////////////////////////////////////////////////////////////

typedef HRESULT (WINAPI *KMA_COINITIALIZEEX)(PVOID, DWORD);
typedef HRESULT (WINAPI *KMA_COCREATEINSTANCE)(REFCLSID, PVOID, DWORD, REFIID, PPVOID);
typedef VOID (WINAPI *KMA_COUNINITIALIZE)(VOID);

STATIC HMODULE KxmaOle32Module;
STATIC KMA_COINITIALIZEEX KxmaCoInitializeEx;
STATIC KMA_COCREATEINSTANCE KxmaCoCreateInstance;
STATIC KMA_COUNINITIALIZE KxmaCoUninitialize;

STATIC BOOLEAN KxmaInitializeOle32(
	VOID)
{
	if (KxmaCoCreateInstance != NULL) {
		return TRUE;
	}

	KxmaOle32Module = GetModuleHandleW(L"ole32.dll");

	if (KxmaOle32Module == NULL) {
		KxmaOle32Module = LoadLibraryW(L"ole32.dll");
	}

	if (KxmaOle32Module == NULL) {
		return FALSE;
	}

	KxmaCoInitializeEx = (KMA_COINITIALIZEEX) GetProcAddress(
		KxmaOle32Module, "CoInitializeEx");
	KxmaCoCreateInstance = (KMA_COCREATEINSTANCE) GetProcAddress(
		KxmaOle32Module, "CoCreateInstance");
	KxmaCoUninitialize = (KMA_COUNINITIALIZE) GetProcAddress(
		KxmaOle32Module, "CoUninitialize");

	if (KxmaCoInitializeEx == NULL ||
		KxmaCoCreateInstance == NULL ||
		KxmaCoUninitialize == NULL) {
		return FALSE;
	}

	return TRUE;
}

///////////////////////////////////////////////////////////////////////////////
// The IActivateAudioInterfaceAsyncOperation object
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE AudioOperationAddRef(
	IN      PKMA_AUDIO_OPERATION    Operation)
{
	return (ULONG) InterlockedIncrement(&Operation->RefCount);
}

STATIC ULONG STDMETHODCALLTYPE AudioOperationRelease(
	IN      PKMA_AUDIO_OPERATION    Operation)
{
	if (InterlockedDecrement(&Operation->RefCount) == 0) {
		if (Operation->ActivatedInterface != NULL) {
			((PKMA_DEVICE) Operation->ActivatedInterface)->
				lpVtbl->Release(Operation->ActivatedInterface);
		}

		HeapFree(GetProcessHeap(), 0, Operation);
		return 0;
	}

	return Operation->RefCount;
}

STATIC HRESULT STDMETHODCALLTYPE AudioOperationQueryInterface(
	IN      PKMA_AUDIO_OPERATION    Operation,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object)
{
	if (Object == NULL) {
		return E_POINTER;
	}

	*Object = NULL;

	if (IsEqualIID(RefIID, &KmaIID_IUnknown) ||
		IsEqualIID(RefIID, &KmaIID_IActivateAudioInterfaceAsyncOperation)) {

		AudioOperationAddRef(Operation);
		*Object = Operation;
		return S_OK;
	}

	return E_NOINTERFACE;
}

//
// IActivateAudioInterfaceAsyncOperation::GetActivateResult. Can only be
// called after the operation has completed (which the caller knows from
// having received the ActivateCompleted callback).
//

STATIC HRESULT STDMETHODCALLTYPE AudioOperationGetActivateResult(
	IN      PKMA_AUDIO_OPERATION    Operation,
	OUT     HRESULT                 *Result,
	OUT     PPVOID                  ActivatedInterface)
{
	if (Result == NULL || ActivatedInterface == NULL) {
		return E_POINTER;
	}

	*Result = 0;
	*ActivatedInterface = NULL;

	if (!Operation->IsCompleted) {
		//
		// The real implementation does not allow retrieving the result
		// before the operation has completed.
		//

		return KMA_E_ILLEGAL_METHOD_CALL;
	}

	*Result = Operation->ActivateResult;

	if (Operation->ActivatedInterface != NULL) {
		((PKMA_DEVICE) Operation->ActivatedInterface)->
			lpVtbl->AddRef(Operation->ActivatedInterface);
	}

	*ActivatedInterface = Operation->ActivatedInterface;
	return S_OK;
}

STATIC HRESULT KxmaAudioOperationCreate(
	OUT     PKMA_AUDIO_OPERATION    *OutOperation)
{
	PKMA_AUDIO_OPERATION NewOperation;

	*OutOperation = NULL;

	NewOperation = (PKMA_AUDIO_OPERATION) HeapAlloc(
		GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(KMA_AUDIO_OPERATION));

	if (NewOperation == NULL) {
		return E_OUTOFMEMORY;
	}

	NewOperation->lpVtbl = &KxmaAudioOperationVtbl;
	NewOperation->RefCount = 1;
	NewOperation->IsCompleted = FALSE;
	NewOperation->ActivateResult = E_FAIL;

	*OutOperation = NewOperation;
	return S_OK;
}

//
// Completes the operation and invokes the completion handler. The
// references on the operation and on the handler which the caller of
// this function holds are consumed by it.
//

STATIC VOID KxmaCompleteOperation(
	IN      PKMA_AUDIO_OPERATION    Operation,
	IN      PKMA_COMPLETION_HANDLER CompletionHandler,
	IN      HRESULT                 Result,
	IN      PVOID                   ActivatedInterface)
{
	Operation->ActivateResult = Result;
	Operation->ActivatedInterface = ActivatedInterface;
	Operation->IsCompleted = TRUE;

	//
	// The handler is invoked with an operation pointer which outlives the
	// call: we hold a reference for the duration of the callback, which
	// covers handlers which take a reference on the parameter.
	//

	AudioOperationAddRef(Operation);
	CompletionHandler->lpVtbl->ActivateCompleted(
		CompletionHandler, Operation);
	AudioOperationRelease(Operation);

	AudioOperationRelease(Operation);
	CompletionHandler->lpVtbl->Release(CompletionHandler);
}

///////////////////////////////////////////////////////////////////////////////
// The worker thread
///////////////////////////////////////////////////////////////////////////////

//
// Performs the activation on the default render endpoint and completes the
// operation. The parameter is the KMA_AUDIO_WORK structure, which this
// function frees.
//

STATIC DWORD WINAPI KxmaAudioWorker(
	IN      PVOID                   Parameter)
{
	PKMA_AUDIO_WORK Work;
	PKMA_DEVICEENUM Enumerator;
	PKMA_DEVICE Device;
	PVOID ActivatedInterface;
	BOOLEAN ComInitialized;
	HRESULT Result;

	Work = (PKMA_AUDIO_WORK) Parameter;

	Enumerator = NULL;
	Device = NULL;
	ActivatedInterface = NULL;
	ComInitialized = FALSE;

	if (!KxmaInitializeOle32()) {
		Result = E_FAIL;
	} else {
		Result = KxmaCoInitializeEx(NULL, KMA_COINIT_MULTITHREADED);

		if (SUCCEEDED(Result)) {
			ComInitialized = TRUE;
			Result = KxmaCoCreateInstance(
				&KmaCLSID_MMDeviceEnumerator,
				NULL,
				KMA_CLSCTX_ALL,
				&KmaIID_IMMDeviceEnumerator,
				(PPVOID) &Enumerator);
		}

		if (SUCCEEDED(Result)) {
			Result = Enumerator->lpVtbl->GetDefaultAudioEndpoint(
				Enumerator, KMA_ERENDER, KMA_ECONSOLE, (PVOID *) &Device);
		}

		if (SUCCEEDED(Result)) {
			//
			// The caller's riid is activated directly on the endpoint.
			// Windows 7 supports IID_IAudioClient this way; interfaces
			// which were added in Windows 8 or later fail with
			// E_NOINTERFACE, which the caller receives as the activation
			// result.
			//

			Result = Device->lpVtbl->Activate(
				Device, &Work->Riid, KMA_CLSCTX_ALL, NULL, &ActivatedInterface);
		}

		if (Device != NULL) {
			Device->lpVtbl->Release(Device);
		}

		if (Enumerator != NULL) {
			Enumerator->lpVtbl->Release(Enumerator);
		}

		if (ComInitialized) {
			KxmaCoUninitialize();
		}
	}

	//
	// Completing the operation invokes the handler and consumes the
	// references which this function holds on the operation and on the
	// handler.
	//

	if (FAILED(Result)) {
		//
		// The caller receives this HRESULT through the activation
		// operation; the log entry records why the activation did not
		// complete (device enumeration failed, or the interface is one
		// Windows 7 does not support, e.g. IAudioClient2).
		//

		KexLogWarningEvent(
				L"ActivateAudioInterfaceAsync: activating the default render "
				L"endpoint failed.\r\n\r\n"
				L"HRESULT error code: 0x%08lx",
				Result);
	}

	KxmaCompleteOperation(
		Work->Operation,
		Work->CompletionHandler,
		Result,
		ActivatedInterface);

	HeapFree(GetProcessHeap(), 0, Work);
	return 0;
}

///////////////////////////////////////////////////////////////////////////////
// Exported functions
///////////////////////////////////////////////////////////////////////////////

//
// Activates an audio interface asynchronously. The deviceInterfacePath is
// ignored (the default render endpoint is activated); the activation
// parameters are not forwarded. See the file header.
//

KXMIAPI HRESULT WINAPI Ext_ActivateAudioInterfaceAsync(
	IN      PCWSTR                  DeviceInterfacePath,
	IN      REFIID                  RefIID,
	IN      PVOID                   ActivationParams,
	IN      PVOID                   CompletionHandler,
	OUT     PPVOID                  ActivationOperation)
{
	PKMA_AUDIO_OPERATION NewOperation;
	PKMA_AUDIO_WORK Work;
	HANDLE WorkerThread;

	UNREFERENCED_PARAMETER(DeviceInterfacePath);
	UNREFERENCED_PARAMETER(ActivationParams);

	if (ActivationOperation == NULL) {
		return E_POINTER;
	}

	*ActivationOperation = NULL;

	if (RefIID == NULL || CompletionHandler == NULL) {
		return E_INVALIDARG;
	}

	if (DeviceInterfacePath != NULL) {
		//
		// Note in the log that the requested device interface path is
		// being replaced by the default render endpoint, since Windows 7
		// cannot activate by device interface path.
		//

		KexLogDetailEvent(
			L"ActivateAudioInterfaceAsync: device interface paths are not "
			L"supported on Windows 7; the default render endpoint will be "
			L"activated instead.\r\n\r\n"
			L"Device interface path: %s",
			DeviceInterfacePath);
	}

	if (FAILED(KxmaAudioOperationCreate(&NewOperation))) {
		return E_OUTOFMEMORY;
	}

	Work = (PKMA_AUDIO_WORK) HeapAlloc(
		GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(KMA_AUDIO_WORK));

	if (Work == NULL) {
		AudioOperationRelease(NewOperation);
		return E_OUTOFMEMORY;
	}

	Work->Riid = *RefIID;
	Work->CompletionHandler = (PKMA_COMPLETION_HANDLER) CompletionHandler;
	Work->Operation = NewOperation;

	//
	// The work structure owns references on the operation and on the
	// handler until the activation has completed.
	//

	AudioOperationAddRef(NewOperation);
	((PKMA_COMPLETION_HANDLER) CompletionHandler)->
		lpVtbl->AddRef(CompletionHandler);

	WorkerThread = CreateThread(NULL, 0, KxmaAudioWorker, Work, 0, NULL);

	if (WorkerThread == NULL) {
		//
		// Without a worker thread, complete the activation synchronously
		// with an out-of-memory failure, so that the caller still
		// receives the completion callback and a valid operation object.
		//

		KxmaCompleteOperation(
			Work->Operation,
			Work->CompletionHandler,
			E_OUTOFMEMORY,
			NULL);

		HeapFree(GetProcessHeap(), 0, Work);
	} else {
		CloseHandle(WorkerThread);
	}

	//
	// The reference which the caller receives is the one from the
	// creation; the worker thread's reference is separate.
	//

	*ActivationOperation = NewOperation;
	return S_OK;
}
