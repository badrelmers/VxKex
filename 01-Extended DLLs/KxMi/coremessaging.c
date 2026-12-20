///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     coremessaging.c
//
// Abstract:
//
//     Implements the Windows 10 CoreMessaging.dll API CreateDispatcherQueueController,
//     which applications statically import through the Rust "windows" crate
//     (e.g. the windows-capture library used by the Zed editor for screen
//     capture, and other modern applications).
//
//     coremessaging.dll is one of the DLLs which VxKex rewrites to kx (see
//     redirects.h). The real CoreMessaging.dll does not exist on Windows 7,
//     so applications which statically import CreateDispatcherQueueController
//     from it fail to start with the error:
//
//       The procedure entry point CreateDispatcherQueueController could not
//       be located in the dynamic link library kx.
//
//     CreateDispatcherQueueController returns a WinRT object pair
//     (IDispatcherQueueController and IDispatcherQueue). These are plain COM
//     objects which can be recreated without any WinRT infrastructure:
//
//       - IDispatcherQueueController::get_DispatcherQueue returns the
//         IDispatcherQueue associated with the creating thread.
//       - IDispatcherQueue::TryEnqueue posts the caller's delegate to the
//         creating thread's message loop, which is exactly what the real
//         DQTYPE_THREAD_CURRENT DispatcherQueue does: the queue is serviced
//         by the thread pumping messages. The delegate is invoked in the
//         window procedure when the thread dispatches the posted message.
//       - IDispatcherQueue::CreateTimer returns an IDispatcherQueueTimer
//         backed by a user timer (SetTimer) on the queue's window.
//       - IDispatcherQueueController::ShutdownQueueAsync returns an
//         IAsyncAction which completes (invoking its Completed handler,
//         per the WinRT contract that a Completed handler set on an already
//         completed action is invoked immediately) when the shutdown
//         message is dispatched by the queue thread. This is what the
//         windows-capture library relies on to exit its capture loop.
//       - IDispatcherQueue2::HasThreadAccess compares the calling thread
//         against the thread which created the queue.
//
//     The interface IIDs and vtable layouts used here were verified against
//     the bindings which the "windows" crate (generated from the Windows OS
//     metadata) compiles into its callers, so QueryInterface results and
//     vtable calls match what such callers expect.
//
//     What is intentionally not implemented:
//
//       - DQTYPE_THREAD_DEDICATED queues (Zed's windows-capture uses
//         DQTYPE_THREAD_CURRENT only). CreateDispatcherQueueController
//         returns E_NOTIMPL for a dedicated thread queue.
//       - Event handlers (ShutdownStarting, ShutdownCompleted and
//         IDispatcherQueueTimer::Tick) are accepted and stored but never
//         invoked, because their handler delegates would be invoked with
//         event-argument objects which we do not fabricate. No known caller
//         uses these events.
//       - GetRuntimeClassName returns E_NOTIMPL because creating a real
//         HSTRING requires WindowsCreateString, which does not exist on
//         Windows 7 (KxMi does not depend on KxCom, which provides an
//         HSTRING implementation).
//
// Author:
//
//     vxiiduu (20-Dec-2026)
//
// Environment:
//
//     Win32
//
// Revision History:
//
//     vxiiduu              20-Dec-2026  Initial creation.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxmip.h"

//
// dispatcherqueue.h (Windows 10 SDK) types, declared locally because the
// Windows 7 SDK does not have them.
//

typedef enum _DISPATCHERQUEUE_THREAD_TYPE {
	DQTYPE_THREAD_DEDICATED = 1,
	DQTYPE_THREAD_CURRENT = 2
} DISPATCHERQUEUE_THREAD_TYPE;

typedef enum _DISPATCHERQUEUE_THREAD_APARTMENTTYPE {
	DQTAT_COM_NONE = 0,
	DQTAT_COM_ASTA = 1,
	DQTAT_COM_STA = 2
} DISPATCHERQUEUE_THREAD_APARTMENTTYPE;

typedef struct _DISPATCHERQUEUE_OPTIONS {
	DWORD                                           dwSize;
	DISPATCHERQUEUE_THREAD_TYPE             threadType;
	DISPATCHERQUEUE_THREAD_APARTMENTTYPE    apartmentType;
} DISPATCHERQUEUE_OPTIONS, *PDISPATCHERQUEUEOPTIONS;

#ifndef HWND_MESSAGE
#define HWND_MESSAGE ((HWND) -3)
#endif

#ifndef STDMETHODCALLTYPE
#define STDMETHODCALLTYPE __stdcall
#endif

typedef struct __HSTRING__ *HSTRING;

#define KXMQ_ASYNC_STATUS_COMPLETED             1

//
// WinRT foundational IIDs (IUnknown, IInspectable, IAgileObject).
//

STATIC CONST GUID KxmIID_IUnknown = {
	0x00000000, 0x0000, 0x0000,
	{0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}
};

STATIC CONST GUID KxmIID_IInspectable = {
	0xAF86E2E0, 0xB12D, 0x4C6A,
	{0x9C, 0x5A, 0xD7, 0xAA, 0x65, 0x10, 0x1E, 0x90}
};

STATIC CONST GUID KxmIID_IAgileObject = {
	0x94EA2B94, 0xE9CC, 0x49E0,
	{0xC0, 0xFF, 0xEE, 0x64, 0xCA, 0x8F, 0x5B, 0x90}
};

//
// Windows.System interface IIDs.
//

STATIC CONST GUID KxmIID_IDispatcherQueueController = {
	0x22F34E66, 0x50DB, 0x4E36,
	{0xA9, 0x8D, 0x61, 0xC0, 0x1B, 0x38, 0x4D, 0x20}
};

STATIC CONST GUID KxmIID_IDispatcherQueue = {
	0x603E88E4, 0xA338, 0x4FFE,
	{0xA4, 0x57, 0xA5, 0xCF, 0xB9, 0xCE, 0xB8, 0x99}
};

STATIC CONST GUID KxmIID_IDispatcherQueue2 = {
	0xC822C647, 0x30EF, 0x506E,
	{0xBD, 0x1E, 0xA6, 0x47, 0xAE, 0x66, 0x75, 0xFF}
};

STATIC CONST GUID KxmIID_IDispatcherQueueTimer = {
	0x5FEABB1D, 0xA31C, 0x4727,
	{0xB1, 0xAC, 0x37, 0x45, 0x46, 0x49, 0xD5, 0x6A}
};

//
// Windows.Foundation interface IIDs.
//

STATIC CONST GUID KxmIID_IAsyncAction = {
	0x5A648006, 0x843A, 0x4DA9,
	{0x86, 0x5B, 0x9D, 0x26, 0xE5, 0xDF, 0xAD, 0x7B}
};

STATIC CONST GUID KxmIID_IAsyncInfo = {
	0x00000036, 0x0000, 0x0000,
	{0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}
};

///////////////////////////////////////////////////////////////////////////////
// Object types
///////////////////////////////////////////////////////////////////////////////

//
// Delegates which we call but never implement. A WinRT delegate interface is
// a COM interface whose vtbl extends IUnknown and has a single Invoke
// method at slot 3.
//

typedef struct _KXM_HANDLER_DELEGATE_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *Invoke)(PVOID);
} KXM_HANDLER_DELEGATE_VTBL, *PKXM_HANDLER_DELEGATE_VTBL;

typedef struct _KXM_HANDLER_DELEGATE {
	PKXM_HANDLER_DELEGATE_VTBL lpVtbl;
} KXM_HANDLER_DELEGATE, *PKXM_HANDLER_DELEGATE;

typedef struct _KXM_COMPLETED_HANDLER_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *Invoke)(PVOID, PVOID, ULONG);
} KXM_COMPLETED_HANDLER_VTBL, *PKXM_COMPLETED_HANDLER_VTBL;

typedef struct _KXM_COMPLETED_HANDLER {
	PKXM_COMPLETED_HANDLER_VTBL lpVtbl;
} KXM_COMPLETED_HANDLER, *PKXM_COMPLETED_HANDLER;

//
// Forward declarations for the object types (the vtbls are defined before
// the function bodies, so the vtbl struct declarations come first).
//

typedef struct _KXM_QUEUE KXM_QUEUE, *PKXM_QUEUE;
typedef struct _KXM_QUEUECONTROLLER KXM_QUEUECONTROLLER, *PKXM_QUEUECONTROLLER;
typedef struct _KXM_TIMER KXM_TIMER, *PKXM_TIMER;
typedef struct _KXM_ASYNC_ACTION KXM_ASYNC_ACTION, *PKXM_ASYNC_ACTION;

//
// The IDispatcherQueueController vtbl.
//

typedef struct _KXM_CONTROLLER_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PKXM_QUEUECONTROLLER, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PKXM_QUEUECONTROLLER);
	ULONG (STDMETHODCALLTYPE *Release)(PKXM_QUEUECONTROLLER);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXM_QUEUECONTROLLER, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXM_QUEUECONTROLLER, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXM_QUEUECONTROLLER, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetDispatcherQueue)(PKXM_QUEUECONTROLLER, PPVOID);
	HRESULT (STDMETHODCALLTYPE *ShutdownQueueAsync)(PKXM_QUEUECONTROLLER, PPVOID);
} KXM_CONTROLLER_VTBL, *PKXM_CONTROLLER_VTBL;
typedef CONST KXM_CONTROLLER_VTBL *PCKXM_CONTROLLER_VTBL;

typedef struct _KXM_QUEUECONTROLLER {
	PCKXM_CONTROLLER_VTBL lpVtbl;
	volatile LONG RefCount;
	PKXM_QUEUE Queue;
} KXM_QUEUECONTROLLER;

//
// The IDispatcherQueue vtbl.
//

typedef struct _KXM_QUEUE_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PKXM_QUEUE, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PKXM_QUEUE);
	ULONG (STDMETHODCALLTYPE *Release)(PKXM_QUEUE);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXM_QUEUE, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXM_QUEUE, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXM_QUEUE, PULONG);
	HRESULT (STDMETHODCALLTYPE *CreateTimer)(PKXM_QUEUE, PPVOID);
	HRESULT (STDMETHODCALLTYPE *TryEnqueue)(PKXM_QUEUE, PVOID, PBOOLEAN);
	HRESULT (STDMETHODCALLTYPE *TryEnqueueWithPriority)(PKXM_QUEUE, LONG, PVOID, PBOOLEAN);
	HRESULT (STDMETHODCALLTYPE *ShutdownStarting)(PKXM_QUEUE, PVOID, PLONG64);
	HRESULT (STDMETHODCALLTYPE *RemoveShutdownStarting)(PKXM_QUEUE, LONG64);
	HRESULT (STDMETHODCALLTYPE *ShutdownCompleted)(PKXM_QUEUE, PVOID, PLONG64);
	HRESULT (STDMETHODCALLTYPE *RemoveShutdownCompleted)(PKXM_QUEUE, LONG64);
} KXM_QUEUE_VTBL, *PKXM_QUEUE_VTBL;
typedef CONST KXM_QUEUE_VTBL *PCKXM_QUEUE_VTBL;

//
// The IDispatcherQueue2 view of the queue. The view shares the queue's
// reference count, like the access sub-object in KxDx's d3d11interop.c.
//
// Note that the IInspectable part of the view vtbl (slots 3 to 5) is
// physically shared with the queue object: the functions are typed with the
// queue pointer (which they ignore) so that the function pointer types in
// the vtbl match the function definitions, and the ABI is identical
// because every "this" argument is a pointer.
//

typedef struct _KXM_QUEUE2_VIEW_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXM_QUEUE, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXM_QUEUE, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXM_QUEUE, PULONG);
	HRESULT (STDMETHODCALLTYPE *HasThreadAccess)(PVOID, PBOOLEAN);
} KXM_QUEUE2_VIEW_VTBL, *PKXM_QUEUE2_VIEW_VTBL;
typedef CONST KXM_QUEUE2_VIEW_VTBL *PCKXM_QUEUE2_VIEW_VTBL;

typedef struct _KXM_QUEUE2_VIEW {
	PCKXM_QUEUE2_VIEW_VTBL lpVtbl;
} KXM_QUEUE2_VIEW, *PKXM_QUEUE2_VIEW;

#define KXMQ_MAX_EVENT_HANDLERS 8

typedef struct _KXM_QUEUE {
	PCKXM_QUEUE_VTBL lpVtbl;
	volatile LONG RefCount;

	//
	// The hidden window which services this queue on the owning thread.
	// It is created on the thread which called
	// CreateDispatcherQueueController and is never destroyed (the
	// resources are reclaimed at process exit).
	//

	HWND Window;
	ULONG ThreadId;
	BOOLEAN IsShutdown;

	//
	// The event handlers are stored but never invoked (see the file
	// header); the token handed out is the array index plus one.
	//

	PKXM_HANDLER_DELEGATE ShutdownStartingHandlers[KXMQ_MAX_EVENT_HANDLERS];
	PKXM_HANDLER_DELEGATE ShutdownCompletedHandlers[KXMQ_MAX_EVENT_HANDLERS];

	//
	// The IDispatcherQueue2 sub-object view.
	//

	KXM_QUEUE2_VIEW Queue2View;
} KXM_QUEUE;

//
// The IDispatcherQueueTimer vtbl.
//

typedef struct _KXM_TIMER_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PKXM_TIMER, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PKXM_TIMER);
	ULONG (STDMETHODCALLTYPE *Release)(PKXM_TIMER);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXM_TIMER, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXM_TIMER, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXM_TIMER, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetInterval)(PKXM_TIMER, PLONG64);
	HRESULT (STDMETHODCALLTYPE *SetInterval)(PKXM_TIMER, LONG64);
	HRESULT (STDMETHODCALLTYPE *GetIsRunning)(PKXM_TIMER, PBOOLEAN);
	HRESULT (STDMETHODCALLTYPE *GetIsRepeating)(PKXM_TIMER, PBOOLEAN);
	HRESULT (STDMETHODCALLTYPE *SetIsRepeating)(PKXM_TIMER, BOOLEAN);
	HRESULT (STDMETHODCALLTYPE *Start)(PKXM_TIMER);
	HRESULT (STDMETHODCALLTYPE *Stop)(PKXM_TIMER);
	HRESULT (STDMETHODCALLTYPE *Tick)(PKXM_TIMER, PVOID, PLONG64);
	HRESULT (STDMETHODCALLTYPE *RemoveTick)(PKXM_TIMER, LONG64);
} KXM_TIMER_VTBL, *PKXM_TIMER_VTBL;
typedef CONST KXM_TIMER_VTBL *PCKXM_TIMER_VTBL;

typedef struct _KXM_TIMER {
	PCKXM_TIMER_VTBL lpVtbl;
	volatile LONG RefCount;
	PKXM_QUEUE Queue;
	HWND Window;

	//
	// SetTimer is keyed on the address of the timer object, so that the
	// timer callback can find the timer which fired without any global
	// list.
	//

	UINT_PTR TimerId;
	ULONG IntervalMs;
	BOOLEAN IsRepeating;
	BOOLEAN IsRunning;

	PKXM_HANDLER_DELEGATE TickHandlers[KXMQ_MAX_EVENT_HANDLERS];
} KXM_TIMER;

//
// The IAsyncAction vtbl (returned by ShutdownQueueAsync) and the IAsyncInfo
// view.
//

typedef struct _KXM_ASYNC_ACTION_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PKXM_ASYNC_ACTION, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PKXM_ASYNC_ACTION);
	ULONG (STDMETHODCALLTYPE *Release)(PKXM_ASYNC_ACTION);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXM_ASYNC_ACTION, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXM_ASYNC_ACTION, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXM_ASYNC_ACTION, PULONG);
	HRESULT (STDMETHODCALLTYPE *SetCompleted)(PKXM_ASYNC_ACTION, PVOID);
	HRESULT (STDMETHODCALLTYPE *GetCompleted)(PKXM_ASYNC_ACTION, PPVOID);
	HRESULT (STDMETHODCALLTYPE *GetResults)(PKXM_ASYNC_ACTION);
} KXM_ASYNC_ACTION_VTBL, *PKXM_ASYNC_ACTION_VTBL;
typedef CONST KXM_ASYNC_ACTION_VTBL *PCKXM_ASYNC_ACTION_VTBL;

typedef struct _KXM_ASYNC_INFO_VIEW_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXM_ASYNC_ACTION, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXM_ASYNC_ACTION, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXM_ASYNC_ACTION, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetId)(PVOID, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetStatus)(PVOID, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetErrorCode)(PVOID, HRESULT *);
	HRESULT (STDMETHODCALLTYPE *Cancel)(PVOID);
	HRESULT (STDMETHODCALLTYPE *Close)(PVOID);
} KXM_ASYNC_INFO_VIEW_VTBL, *PKXM_ASYNC_INFO_VIEW_VTBL;
typedef CONST KXM_ASYNC_INFO_VIEW_VTBL *PCKXM_ASYNC_INFO_VIEW_VTBL;

typedef struct _KXM_ASYNC_INFO_VIEW {
	PCKXM_ASYNC_INFO_VIEW_VTBL lpVtbl;
} KXM_ASYNC_INFO_VIEW, *PKXM_ASYNC_INFO_VIEW;

typedef struct _KXM_ASYNC_ACTION {
	PCKXM_ASYNC_ACTION_VTBL lpVtbl;
	volatile LONG RefCount;
	PKXM_QUEUE Queue;

	//
	// The AsyncActionCompletedHandler delegate set through
	// IAsyncAction::put_Completed. We take our own reference on it.
	//

	volatile PVOID CompletedHandler;
	BOOLEAN IsCompleted;

	//
	// The IAsyncInfo sub-object view.
	//

	KXM_ASYNC_INFO_VIEW InfoView;
} KXM_ASYNC_ACTION;

//
// The work item posted to the queue's window by TryEnqueue.
//

typedef struct _KXM_DISPATCH_ITEM {
	PKXM_HANDLER_DELEGATE Handler;
} KXM_DISPATCH_ITEM, *PKXM_DISPATCH_ITEM;

///////////////////////////////////////////////////////////////////////////////
// user32.dll (loaded dynamically so that kx.dll does not get a static
// dependency on user32.dll in processes which never use a dispatcher queue)
///////////////////////////////////////////////////////////////////////////////

typedef ATOM (WINAPI *KXM_REGISTERCLASSW)(CONST WNDCLASSW *);
typedef HWND (WINAPI *KXM_CREATEWINDOWEXW)(DWORD, LPCWSTR, LPCWSTR, DWORD,
	INT, INT, INT, INT, HWND, HMENU, HINSTANCE, LPVOID);
typedef BOOL (WINAPI *KXM_POSTMESSAGEW)(HWND, UINT, WPARAM, LPARAM);
typedef LRESULT (WINAPI *KXM_DEFWINDOWPROCW)(HWND, UINT, WPARAM, LPARAM);
typedef UINT_PTR (WINAPI *KXM_SETTIMER)(HWND, UINT_PTR, UINT, TIMERPROC);
typedef BOOL (WINAPI *KXM_KILLTIMER)(HWND, UINT_PTR);

#define WM_KXMQ_DISPATCH                (WM_APP + 0x51)
#define WM_KXMQ_SHUTDOWN        (WM_APP + 0x52)

#define KXMQ_WINDOW_CLASS       L"KxmDispatcherQueueWindow"

STATIC HMODULE KxmUser32Module;
STATIC KXM_REGISTERCLASSW KxmRegisterClassW;
STATIC KXM_CREATEWINDOWEXW KxmCreateWindowExW;
STATIC KXM_POSTMESSAGEW KxmPostMessageW;
STATIC KXM_DEFWINDOWPROCW KxmDefWindowProcW;
STATIC KXM_SETTIMER KxmSetTimer;
STATIC KXM_KILLTIMER KxmKillTimer;

///////////////////////////////////////////////////////////////////////////////
// Prototypes
///////////////////////////////////////////////////////////////////////////////

STATIC BOOLEAN KxmInitializeUser32(VOID);
STATIC BOOLEAN KxmEnsureWindowClass(VOID);

STATIC LRESULT CALLBACK KxmWndProc(
	IN      HWND    Window,
	IN      UINT    Message,
	IN      WPARAM  WParam,
	IN      LPARAM  LParam);

STATIC VOID CALLBACK KxmTimerProc(
	IN      HWND    Window,
	IN      UINT    Message,
	IN      UINT_PTR        TimerId,
	IN      DWORD   TickCount);

STATIC HRESULT KxmWriteIids(
	IN      ULONG   NumberOfIids,
	IN      CONST GUID      *Iids,
	OUT     PULONG  NumberOfIidsOut,
	OUT     IID     **IidsOut);

STATIC HRESULT KxmStoreEventHandler(
	IN      PPVOID  HandlerSlots,
	IN      PVOID   Handler,
	OUT     PLONG64 Token);

STATIC HRESULT KxmRemoveEventHandler(
	IN      PPVOID  HandlerSlots,
	IN      LONG64  Token);

//
// Queue (IDispatcherQueue).
//

STATIC ULONG STDMETHODCALLTYPE QueueAddRef(
	IN      PKXM_QUEUE      Queue);

STATIC ULONG STDMETHODCALLTYPE QueueRelease(
	IN      PKXM_QUEUE      Queue);

STATIC HRESULT STDMETHODCALLTYPE QueueQueryInterface(
	IN      PKXM_QUEUE      Queue,
	IN      REFIID          RefIID,
	OUT     PPVOID          Object);

STATIC HRESULT STDMETHODCALLTYPE QueueGetIids(
	IN      PKXM_QUEUE      Queue,
	OUT     PULONG          NumberOfIids,
	OUT     IID             **Iids);

STATIC HRESULT STDMETHODCALLTYPE QueueGetRuntimeClassName(
	IN      PKXM_QUEUE      Queue,
	OUT     HSTRING         *ClassName);

STATIC HRESULT STDMETHODCALLTYPE QueueGetTrustLevel(
	IN      PKXM_QUEUE      Queue,
	OUT     PULONG          TrustLevel);

STATIC HRESULT STDMETHODCALLTYPE QueueCreateTimer(
	IN      PKXM_QUEUE      Queue,
	OUT     PPVOID          Timer);

STATIC HRESULT STDMETHODCALLTYPE QueueTryEnqueue(
	IN      PKXM_QUEUE      Queue,
	IN      PVOID           Handler,
	OUT     PBOOLEAN        Result);

STATIC HRESULT STDMETHODCALLTYPE QueueTryEnqueueWithPriority(
	IN      PKXM_QUEUE      Queue,
	IN      LONG            Priority,
	IN      PVOID           Handler,
	OUT     PBOOLEAN        Result);

STATIC HRESULT STDMETHODCALLTYPE QueueShutdownStarting(
	IN      PKXM_QUEUE      Queue,
	IN      PVOID           Handler,
	OUT     PLONG64         Token);

STATIC HRESULT STDMETHODCALLTYPE QueueRemoveShutdownStarting(
	IN      PKXM_QUEUE      Queue,
	IN      LONG64          Token);

STATIC HRESULT STDMETHODCALLTYPE QueueShutdownCompleted(
	IN      PKXM_QUEUE      Queue,
	IN      PVOID           Handler,
	OUT     PLONG64         Token);

STATIC HRESULT STDMETHODCALLTYPE QueueRemoveShutdownCompleted(
	IN      PKXM_QUEUE      Queue,
	IN      LONG64          Token);

//
// Queue2 view (IDispatcherQueue2).
//

STATIC ULONG STDMETHODCALLTYPE Queue2ViewAddRef(
	IN      PVOID           This);

STATIC ULONG STDMETHODCALLTYPE Queue2ViewRelease(
	IN      PVOID           This);

STATIC HRESULT STDMETHODCALLTYPE Queue2ViewQueryInterface(
	IN      PVOID           This,
	IN      REFIID          RefIID,
	OUT     PPVOID          Object);

STATIC HRESULT STDMETHODCALLTYPE Queue2ViewHasThreadAccess(
	IN      PVOID           This,
	OUT     PBOOLEAN        Result);

//
// Timer (IDispatcherQueueTimer).
//

STATIC ULONG STDMETHODCALLTYPE TimerAddRef(
	IN      PKXM_TIMER      Timer);

STATIC ULONG STDMETHODCALLTYPE TimerRelease(
	IN      PKXM_TIMER      Timer);

STATIC HRESULT STDMETHODCALLTYPE TimerQueryInterface(
	IN      PKXM_TIMER      Timer,
	IN      REFIID          RefIID,
	OUT     PPVOID          Object);

STATIC HRESULT STDMETHODCALLTYPE TimerGetIids(
	IN      PKXM_TIMER      Timer,
	OUT     PULONG          NumberOfIids,
	OUT     IID             **Iids);

STATIC HRESULT STDMETHODCALLTYPE TimerGetRuntimeClassName(
	IN      PKXM_TIMER      Timer,
	OUT     HSTRING         *ClassName);

STATIC HRESULT STDMETHODCALLTYPE TimerGetTrustLevel(
	IN      PKXM_TIMER      Timer,
	OUT     PULONG          TrustLevel);

STATIC HRESULT STDMETHODCALLTYPE TimerGetInterval(
	IN      PKXM_TIMER      Timer,
	OUT     PLONG64         Interval);

STATIC HRESULT STDMETHODCALLTYPE TimerSetInterval(
	IN      PKXM_TIMER      Timer,
	IN      LONG64          Interval);

STATIC HRESULT STDMETHODCALLTYPE TimerGetIsRunning(
	IN      PKXM_TIMER      Timer,
	OUT     PBOOLEAN        Result);

STATIC HRESULT STDMETHODCALLTYPE TimerGetIsRepeating(
	IN      PKXM_TIMER      Timer,
	OUT     PBOOLEAN        Result);

STATIC HRESULT STDMETHODCALLTYPE TimerSetIsRepeating(
	IN      PKXM_TIMER      Timer,
	IN      BOOLEAN         IsRepeating);

STATIC HRESULT STDMETHODCALLTYPE TimerStart(
	IN      PKXM_TIMER      Timer);

STATIC HRESULT STDMETHODCALLTYPE TimerStop(
	IN      PKXM_TIMER      Timer);

STATIC HRESULT STDMETHODCALLTYPE TimerTick(
	IN      PKXM_TIMER      Timer,
	IN      PVOID           Handler,
	OUT     PLONG64         Token);

STATIC HRESULT STDMETHODCALLTYPE TimerRemoveTick(
	IN      PKXM_TIMER      Timer,
	IN      LONG64          Token);

//
// Async action (IAsyncAction) and its IAsyncInfo view.
//

STATIC ULONG STDMETHODCALLTYPE AsyncActionAddRef(
	IN      PKXM_ASYNC_ACTION       Action);

STATIC ULONG STDMETHODCALLTYPE AsyncActionRelease(
	IN      PKXM_ASYNC_ACTION       Action);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionQueryInterface(
	IN      PKXM_ASYNC_ACTION       Action,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetIids(
	IN      PKXM_ASYNC_ACTION       Action,
	OUT     PULONG                  NumberOfIids,
	OUT     IID                     **Iids);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetRuntimeClassName(
	IN      PKXM_ASYNC_ACTION       Action,
	OUT     HSTRING                 *ClassName);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetTrustLevel(
	IN      PKXM_ASYNC_ACTION       Action,
	OUT     PULONG                  TrustLevel);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionSetCompleted(
	IN      PKXM_ASYNC_ACTION       Action,
	IN      PVOID                   Handler);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetCompleted(
	IN      PKXM_ASYNC_ACTION       Action,
	OUT     PPVOID                  Handler);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetResults(
	IN      PKXM_ASYNC_ACTION       Action);

STATIC ULONG STDMETHODCALLTYPE AsyncInfoViewAddRef(
	IN      PVOID           This);

STATIC ULONG STDMETHODCALLTYPE AsyncInfoViewRelease(
	IN      PVOID           This);

STATIC HRESULT STDMETHODCALLTYPE AsyncInfoViewQueryInterface(
	IN      PVOID           This,
	IN      REFIID          RefIID,
	OUT     PPVOID          Object);

STATIC HRESULT STDMETHODCALLTYPE AsyncInfoViewGetId(
	IN      PVOID           This,
	OUT     PULONG          Id);

STATIC HRESULT STDMETHODCALLTYPE AsyncInfoViewGetStatus(
	IN      PVOID           This,
	OUT     PULONG          Status);

STATIC HRESULT STDMETHODCALLTYPE AsyncInfoViewGetErrorCode(
	IN      PVOID           This,
	OUT     HRESULT         *ErrorCode);

STATIC HRESULT STDMETHODCALLTYPE AsyncInfoViewCancel(
	IN      PVOID           This);

STATIC HRESULT STDMETHODCALLTYPE AsyncInfoViewClose(
	IN      PVOID           This);

//
// Controller (IDispatcherQueueController).
//

STATIC ULONG STDMETHODCALLTYPE ControllerAddRef(
	IN      PKXM_QUEUECONTROLLER    Controller);

STATIC ULONG STDMETHODCALLTYPE ControllerRelease(
	IN      PKXM_QUEUECONTROLLER    Controller);

STATIC HRESULT STDMETHODCALLTYPE ControllerQueryInterface(
	IN      PKXM_QUEUECONTROLLER    Controller,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object);

STATIC HRESULT STDMETHODCALLTYPE ControllerGetIids(
	IN      PKXM_QUEUECONTROLLER    Controller,
	OUT     PULONG                  NumberOfIids,
	OUT     IID                     **Iids);

STATIC HRESULT STDMETHODCALLTYPE ControllerGetRuntimeClassName(
	IN      PKXM_QUEUECONTROLLER    Controller,
	OUT     HSTRING                 *ClassName);

STATIC HRESULT STDMETHODCALLTYPE ControllerGetTrustLevel(
	IN      PKXM_QUEUECONTROLLER    Controller,
	OUT     PULONG                  TrustLevel);

STATIC HRESULT STDMETHODCALLTYPE ControllerGetDispatcherQueue(
	IN      PKXM_QUEUECONTROLLER    Controller,
	OUT     PPVOID                  QueueOut);

STATIC HRESULT STDMETHODCALLTYPE ControllerShutdownQueueAsync(
	IN      PKXM_QUEUECONTROLLER    Controller,
	OUT     PPVOID                  ActionOut);

///////////////////////////////////////////////////////////////////////////////
// Static vtbls
///////////////////////////////////////////////////////////////////////////////

STATIC CONST KXM_QUEUE_VTBL KxmQueueVtbl = {
	QueueQueryInterface,
	QueueAddRef,
	QueueRelease,
	QueueGetIids,
	QueueGetRuntimeClassName,
	QueueGetTrustLevel,
	QueueCreateTimer,
	QueueTryEnqueue,
	QueueTryEnqueueWithPriority,
	QueueShutdownStarting,
	QueueRemoveShutdownStarting,
	QueueShutdownCompleted,
	QueueRemoveShutdownCompleted
};

STATIC CONST KXM_QUEUE2_VIEW_VTBL KxmQueue2ViewVtbl = {
	Queue2ViewQueryInterface,
	Queue2ViewAddRef,
	Queue2ViewRelease,
	QueueGetIids,
	QueueGetRuntimeClassName,
	QueueGetTrustLevel,
	Queue2ViewHasThreadAccess
};

STATIC CONST KXM_TIMER_VTBL KxmTimerVtbl = {
	TimerQueryInterface,
	TimerAddRef,
	TimerRelease,
	TimerGetIids,
	TimerGetRuntimeClassName,
	TimerGetTrustLevel,
	TimerGetInterval,
	TimerSetInterval,
	TimerGetIsRunning,
	TimerGetIsRepeating,
	TimerSetIsRepeating,
	TimerStart,
	TimerStop,
	TimerTick,
	TimerRemoveTick
};

STATIC CONST KXM_ASYNC_ACTION_VTBL KxmAsyncActionVtbl = {
	AsyncActionQueryInterface,
	AsyncActionAddRef,
	AsyncActionRelease,
	AsyncActionGetIids,
	AsyncActionGetRuntimeClassName,
	AsyncActionGetTrustLevel,
	AsyncActionSetCompleted,
	AsyncActionGetCompleted,
	AsyncActionGetResults
};

STATIC CONST KXM_ASYNC_INFO_VIEW_VTBL KxmAsyncInfoViewVtbl = {
	AsyncInfoViewQueryInterface,
	AsyncInfoViewAddRef,
	AsyncInfoViewRelease,
	AsyncActionGetIids,
	AsyncActionGetRuntimeClassName,
	AsyncActionGetTrustLevel,
	AsyncInfoViewGetId,
	AsyncInfoViewGetStatus,
	AsyncInfoViewGetErrorCode,
	AsyncInfoViewCancel,
	AsyncInfoViewClose
};

STATIC CONST KXM_CONTROLLER_VTBL KxmControllerVtbl = {
	ControllerQueryInterface,
	ControllerAddRef,
	ControllerRelease,
	ControllerGetIids,
	ControllerGetRuntimeClassName,
	ControllerGetTrustLevel,
	ControllerGetDispatcherQueue,
	ControllerShutdownQueueAsync
};

//
// The Queue2View and InfoView sub-objects answer their GetIids /
// GetRuntimeClassName / GetTrustLevel slots with the main object's methods,
// which ignore This.
//

///////////////////////////////////////////////////////////////////////////////
// user32 helpers
///////////////////////////////////////////////////////////////////////////////

//
// Load user32.dll and resolve the functions we need. This uses the same
// benign-race, lazily-initialized pattern as tbs.c (the worst case is that
// two threads perform the same assignments twice).
//

STATIC BOOLEAN KxmInitializeUser32(VOID)
{
	STATIC BOOLEAN AlreadyInitialized = FALSE;
	HMODULE User32;

	if (AlreadyInitialized) {
		return KxmPostMessageW != NULL;
	}

	User32 = LoadLibraryW(L"user32.dll");

	if (User32 != NULL) {
		KxmRegisterClassW = (KXM_REGISTERCLASSW) GetProcAddress(
			User32, "RegisterClassW");
		KxmCreateWindowExW = (KXM_CREATEWINDOWEXW) GetProcAddress(
			User32, "CreateWindowExW");
		KxmPostMessageW = (KXM_POSTMESSAGEW) GetProcAddress(
			User32, "PostMessageW");
		KxmDefWindowProcW = (KXM_DEFWINDOWPROCW) GetProcAddress(
			User32, "DefWindowProcW");
		KxmSetTimer = (KXM_SETTIMER) GetProcAddress(
			User32, "SetTimer");
		KxmKillTimer = (KXM_KILLTIMER) GetProcAddress(
			User32, "KillTimer");

		KxmUser32Module = User32;
	}

	AlreadyInitialized = TRUE;

	if (KxmPostMessageW == NULL) {
		KexLogDetailEvent(L"coremessaging.c: failed to load user32.dll functions.");
		return FALSE;
	}

	return TRUE;
}

//
// Register the window class used by all dispatcher queues in the process.
//

STATIC BOOLEAN KxmEnsureWindowClass(VOID)
{
	STATIC BOOLEAN AlreadyRegistered = FALSE;
	WNDCLASSW WindowClass;
	HMODULE Module;
	ATOM ClassAtom;

	if (AlreadyRegistered) {
		return TRUE;
	}

	if (!GetModuleHandleExW(
		GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
		GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		(LPCWSTR) KxmWndProc,
		&Module)) {
		return FALSE;
	}

	RtlZeroMemory(&WindowClass, sizeof(WindowClass));
	WindowClass.lpfnWndProc = KxmWndProc;
	WindowClass.hInstance = Module;
	WindowClass.lpszClassName = KXMQ_WINDOW_CLASS;

	ClassAtom = KxmRegisterClassW(&WindowClass);

	if (ClassAtom == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
		return FALSE;
	}

	AlreadyRegistered = TRUE;
	return TRUE;
}

///////////////////////////////////////////////////////////////////////////////
// Common helpers
///////////////////////////////////////////////////////////////////////////////

//
// Helper macro for the IUnknown/IInspectable/IAgileObject part of the
// QueryInterface implementations.
//

#define KXMQ_IS_INSPECTABLE_BASE(IID)   (IsEqualIID((IID), &KxmIID_IUnknown) || \
					 IsEqualIID((IID), &KxmIID_IInspectable) || \
					 IsEqualIID((IID), &KxmIID_IAgileObject))

//
// Writes NumberOfIids interface IDs (allocated with CoTaskMemAlloc, which
// the caller releases with CoTaskMemFree, per the WinRT contract) into the
// output parameters.
//

STATIC HRESULT KxmWriteIids(
	IN      ULONG   NumberOfIids,
	IN      CONST GUID      *Iids,
	OUT     PULONG  NumberOfIidsOut,
	OUT     IID     **IidsOut)
{
	IID *AllocatedIids;
	ULONG Index;

	ASSERT (NumberOfIidsOut != NULL);
	ASSERT (IidsOut != NULL);

	*NumberOfIidsOut = 0;
	*IidsOut = NULL;

	AllocatedIids = (IID *) CoTaskMemAlloc(NumberOfIids * sizeof(IID));

	if (AllocatedIids == NULL) {
		return E_OUTOFMEMORY;
	}

	for (Index = 0; Index < NumberOfIids; Index++) {
		AllocatedIids[Index] = Iids[Index];
	}

	*NumberOfIidsOut = NumberOfIids;
	*IidsOut = AllocatedIids;
	return S_OK;
}

//
// The event registration methods accept the delegate (taking a reference)
// and hand out a token, but the delegates are never invoked - see the file
// header. The token is the array index plus one, and zero means failure.
//

STATIC HRESULT KxmStoreEventHandler(
	IN      PPVOID  HandlerSlots,
	IN      PVOID   Handler,
	OUT     PLONG64 Token)
{
	PKXM_HANDLER_DELEGATE *Slots;
	ULONG Index;

	if (Token == NULL) {
		return E_POINTER;
	}

	*Token = 0;

	if (Handler == NULL) {
		return S_OK;
	}

	Slots = (PKXM_HANDLER_DELEGATE *) HandlerSlots;

	for (Index = 0; Index < KXMQ_MAX_EVENT_HANDLERS; Index++) {
		if (Slots[Index] == NULL) {
			Slots[Index] = (PKXM_HANDLER_DELEGATE) Handler;
			Slots[Index]->lpVtbl->AddRef(Slots[Index]);
			*Token = (LONG64) (Index + 1);
			return S_OK;
		}
	}

	//
	// All event handler slots are in use.
	//

	return E_OUTOFMEMORY;
}

STATIC HRESULT KxmRemoveEventHandler(
	IN      PPVOID  HandlerSlots,
	IN      LONG64  Token)
{
	PKXM_HANDLER_DELEGATE *Slots;
	ULONG Index;

	Index = (ULONG) Token;

	if (Index == 0 || Index > KXMQ_MAX_EVENT_HANDLERS) {
		return E_INVALIDARG;
	}

	Slots = (PKXM_HANDLER_DELEGATE *) HandlerSlots;

	if (Slots[Index - 1] == NULL) {
		return E_INVALIDARG;
	}

	Slots[Index - 1]->lpVtbl->Release(Slots[Index - 1]);
	Slots[Index - 1] = NULL;
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// DispatcherQueue (IDispatcherQueue / IDispatcherQueue2)
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE QueueAddRef(
	IN      PKXM_QUEUE      Queue)
{
	return (ULONG) InterlockedIncrement(&Queue->RefCount);
}

STATIC ULONG STDMETHODCALLTYPE QueueRelease(
	IN      PKXM_QUEUE      Queue)
{
	LONG NewRefCount;
	ULONG Index;

	NewRefCount = InterlockedDecrement(&Queue->RefCount);

	if (NewRefCount == 0) {
		//
		// Release the references held on any registered (but never
		// invoked - see the file header) event handlers before freeing
		// the queue.
		//

		for (Index = 0; Index < KXMQ_MAX_EVENT_HANDLERS; Index++) {
			if (Queue->ShutdownStartingHandlers[Index] != NULL) {
				Queue->ShutdownStartingHandlers[Index]->lpVtbl->
					Release(Queue->ShutdownStartingHandlers[Index]);
			}

			if (Queue->ShutdownCompletedHandlers[Index] != NULL) {
				Queue->ShutdownCompletedHandlers[Index]->lpVtbl->
					Release(Queue->ShutdownCompletedHandlers[Index]);
			}
		}

		//
		// The window is deliberately not destroyed: DestroyWindow must
		// be called from the owning thread, and the queue can be
		// released from any thread. A single message-only window per
		// queue lives until process exit.
		//

		HeapFree(GetProcessHeap(), 0, Queue);
	}

	return (ULONG) NewRefCount;
}

STATIC HRESULT STDMETHODCALLTYPE QueueQueryInterface(
	IN      PKXM_QUEUE      Queue,
	IN      REFIID          RefIID,
	OUT     PPVOID          Object)
{
	if (Object == NULL) {
		return E_POINTER;
	}

	*Object = NULL;

	if (KXMQ_IS_INSPECTABLE_BASE(RefIID) ||
		IsEqualIID(RefIID, &KxmIID_IDispatcherQueue)) {

		QueueAddRef(Queue);
		*Object = Queue;
		return S_OK;
	}

	if (IsEqualIID(RefIID, &KxmIID_IDispatcherQueue2)) {
		QueueAddRef(Queue);
		*Object = &Queue->Queue2View;
		return S_OK;
	}

	return E_NOINTERFACE;
}

STATIC HRESULT STDMETHODCALLTYPE QueueGetIids(
	IN      PKXM_QUEUE      Queue,
	OUT     PULONG          NumberOfIids,
	OUT     IID             **Iids)
{
	GUID QueueIids[2];

	UNREFERENCED_PARAMETER(Queue);

	if (NumberOfIids == NULL || Iids == NULL) {
		return E_POINTER;
	}

	QueueIids[0] = KxmIID_IDispatcherQueue;
	QueueIids[1] = KxmIID_IDispatcherQueue2;

	return KxmWriteIids(2, QueueIids, NumberOfIids, Iids);
}

STATIC HRESULT STDMETHODCALLTYPE QueueGetRuntimeClassName(
	IN      PKXM_QUEUE      Queue,
	OUT     HSTRING         *ClassName)
{
	UNREFERENCED_PARAMETER(Queue);
	UNREFERENCED_PARAMETER(ClassName);

	//
	// See the file header. No caller is known to invoke this method, and
	// we cannot create a real HSTRING on Windows 7.
	//

	KexLogWarningEvent(
			L"IDispatcherQueue::GetRuntimeClassName is not implemented: the "
			L"kx dispatcher queue cannot create an HSTRING on Windows 7.");

	return E_NOTIMPL;
}

STATIC HRESULT STDMETHODCALLTYPE QueueGetTrustLevel(
	IN      PKXM_QUEUE      Queue,
	OUT     PULONG          TrustLevel)
{
	UNREFERENCED_PARAMETER(Queue);

	if (TrustLevel == NULL) {
		return E_POINTER;
	}

	*TrustLevel = 0; // BaseTrust
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE QueueCreateTimer(
	IN      PKXM_QUEUE      Queue,
	OUT     PPVOID          Timer)
{
	PKXM_TIMER NewTimer;

	if (Timer == NULL) {
		return E_POINTER;
	}

	*Timer = NULL;

	NewTimer = (PKXM_TIMER) HeapAlloc(
		GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(KXM_TIMER));

	if (NewTimer == NULL) {
		return E_OUTOFMEMORY;
	}

	NewTimer->lpVtbl = &KxmTimerVtbl;
	NewTimer->RefCount = 1;
	NewTimer->Queue = Queue;
	NewTimer->Window = Queue->Window;
	NewTimer->IsRepeating = FALSE;
	NewTimer->IsRunning = FALSE;

	QueueAddRef(Queue);

	*Timer = NewTimer;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE QueueTryEnqueue(
	IN      PKXM_QUEUE      Queue,
	IN      PVOID           Handler,
	OUT     PBOOLEAN        Result)
{
	PKXM_DISPATCH_ITEM Item;

	if (Result == NULL) {
		return E_POINTER;
	}

	*Result = FALSE;

	if (Handler == NULL) {
		return S_OK;
	}

	//
	// After the queue has been shut down (or if the creating thread and
	// its window are gone), enqueueing is not possible anymore. The real
	// TryEnqueue reports this as a FALSE result rather than an error.
	//

	if (Queue->IsShutdown) {
		return S_OK;
	}

	Item = (PKXM_DISPATCH_ITEM) HeapAlloc(
		GetProcessHeap(), 0, sizeof(KXM_DISPATCH_ITEM));

	if (Item == NULL) {
		return S_OK;
	}

	Item->Handler = (PKXM_HANDLER_DELEGATE) Handler;
	Item->Handler->lpVtbl->AddRef(Item->Handler);

	if (!KxmPostMessageW(Queue->Window, WM_KXMQ_DISPATCH, 0, (LPARAM) Item)) {
		Item->Handler->lpVtbl->Release(Item->Handler);
		HeapFree(GetProcessHeap(), 0, Item);
		return S_OK;
	}

	*Result = TRUE;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE QueueTryEnqueueWithPriority(
	IN      PKXM_QUEUE      Queue,
	IN      LONG            Priority,
	IN      PVOID           Handler,
	OUT     PBOOLEAN        Result)
{
	//
	// All priorities are dispatched equally quickly. (The real queue
	// dispatches higher priority items first; deferring priority
	// ordering only affects scheduling, not semantics.)
	//

	UNREFERENCED_PARAMETER(Priority);

	return QueueTryEnqueue(Queue, Handler, Result);
}

STATIC HRESULT STDMETHODCALLTYPE QueueShutdownStarting(
	IN      PKXM_QUEUE      Queue,
	IN      PVOID           Handler,
	OUT     PLONG64 Token)
{
	return KxmStoreEventHandler((PPVOID) Queue->ShutdownStartingHandlers, Handler, Token);
}

STATIC HRESULT STDMETHODCALLTYPE QueueRemoveShutdownStarting(
	IN      PKXM_QUEUE      Queue,
	IN      LONG64          Token)
{
	return KxmRemoveEventHandler((PPVOID) Queue->ShutdownStartingHandlers, Token);
}

STATIC HRESULT STDMETHODCALLTYPE QueueShutdownCompleted(
	IN      PKXM_QUEUE      Queue,
	IN      PVOID           Handler,
	OUT     PLONG64 Token)
{
	return KxmStoreEventHandler((PPVOID) Queue->ShutdownCompletedHandlers, Handler, Token);
}

STATIC HRESULT STDMETHODCALLTYPE QueueRemoveShutdownCompleted(
	IN      PKXM_QUEUE      Queue,
	IN      LONG64          Token)
{
	return KxmRemoveEventHandler((PPVOID) Queue->ShutdownCompletedHandlers, Token);
}

//
// IDispatcherQueue2 view.
//

STATIC ULONG STDMETHODCALLTYPE Queue2ViewAddRef(
	IN      PVOID           This)
{
	PKXM_QUEUE Queue;

	Queue = CONTAINING_RECORD(This, KXM_QUEUE, Queue2View);
	return QueueAddRef(Queue);
}

STATIC ULONG STDMETHODCALLTYPE Queue2ViewRelease(
	IN      PVOID           This)
{
	PKXM_QUEUE Queue;

	Queue = CONTAINING_RECORD(This, KXM_QUEUE, Queue2View);
	return QueueRelease(Queue);
}

STATIC HRESULT STDMETHODCALLTYPE Queue2ViewQueryInterface(
	IN      PVOID           This,
	IN      REFIID          RefIID,
	OUT     PPVOID          Object)
{
	PKXM_QUEUE Queue;

	if (Object == NULL) {
		return E_POINTER;
	}

	Queue = CONTAINING_RECORD(This, KXM_QUEUE, Queue2View);

	if (IsEqualIID(RefIID, &KxmIID_IDispatcherQueue2)) {
		QueueAddRef(Queue);
		*Object = This;
		return S_OK;
	}

	//
	// Everything else (IUnknown, IInspectable, IDispatcherQueue, ...) is
	// answered by the main view of the queue.
	//

	return QueueQueryInterface(Queue, RefIID, Object);
}

STATIC HRESULT STDMETHODCALLTYPE Queue2ViewHasThreadAccess(
	IN      PVOID           This,
	OUT     PBOOLEAN        Result)
{
	PKXM_QUEUE Queue;

	if (Result == NULL) {
		return E_POINTER;
	}

	Queue = CONTAINING_RECORD(This, KXM_QUEUE, Queue2View);

	*Result = (GetCurrentThreadId() == Queue->ThreadId);
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// DispatcherQueueTimer (IDispatcherQueueTimer)
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE TimerAddRef(
	IN      PKXM_TIMER      Timer)
{
	return (ULONG) InterlockedIncrement(&Timer->RefCount);
}

STATIC ULONG STDMETHODCALLTYPE TimerRelease(
	IN      PKXM_TIMER      Timer)
{
	LONG NewRefCount;
	ULONG Index;

	NewRefCount = InterlockedDecrement(&Timer->RefCount);

	if (NewRefCount == 0) {
		//
		// The timer callback receives the address of the timer object
		// as the timer identifier, so the object must remain valid
		// while the timer is running. Kill the timer before freeing.
		//

		if (Timer->IsRunning && Timer->Window != NULL) {
			KxmKillTimer(Timer->Window, (UINT_PTR) Timer);
		}

		//
		// Release the references held on any registered (but never
		// invoked - see the file header) Tick handlers.
		//

		for (Index = 0; Index < KXMQ_MAX_EVENT_HANDLERS; Index++) {
			if (Timer->TickHandlers[Index] != NULL) {
				Timer->TickHandlers[Index]->lpVtbl->
					Release(Timer->TickHandlers[Index]);
			}
		}

		QueueRelease(Timer->Queue);
		HeapFree(GetProcessHeap(), 0, Timer);
	}

	return (ULONG) NewRefCount;
}

STATIC HRESULT STDMETHODCALLTYPE TimerQueryInterface(
	IN      PKXM_TIMER      Timer,
	IN      REFIID          RefIID,
	OUT     PPVOID          Object)
{
	if (Object == NULL) {
		return E_POINTER;
	}

	*Object = NULL;

	if (KXMQ_IS_INSPECTABLE_BASE(RefIID) ||
		IsEqualIID(RefIID, &KxmIID_IDispatcherQueueTimer)) {

		TimerAddRef(Timer);
		*Object = Timer;
		return S_OK;
	}

	return E_NOINTERFACE;
}

STATIC HRESULT STDMETHODCALLTYPE TimerGetIids(
	IN      PKXM_TIMER      Timer,
	OUT     PULONG          NumberOfIids,
	OUT     IID             **Iids)
{
	GUID TimerIids[1];

	UNREFERENCED_PARAMETER(Timer);

	if (NumberOfIids == NULL || Iids == NULL) {
		return E_POINTER;
	}

	TimerIids[0] = KxmIID_IDispatcherQueueTimer;

	return KxmWriteIids(1, TimerIids, NumberOfIids, Iids);
}

STATIC HRESULT STDMETHODCALLTYPE TimerGetRuntimeClassName(
	IN      PKXM_TIMER      Timer,
	OUT     HSTRING         *ClassName)
{
	UNREFERENCED_PARAMETER(Timer);
	UNREFERENCED_PARAMETER(ClassName);

	return E_NOTIMPL;
}

STATIC HRESULT STDMETHODCALLTYPE TimerGetTrustLevel(
	IN      PKXM_TIMER      Timer,
	OUT     PULONG          TrustLevel)
{
	UNREFERENCED_PARAMETER(Timer);

	if (TrustLevel == NULL) {
		return E_POINTER;
	}

	*TrustLevel = 0; // BaseTrust
	return S_OK;
}

//
// The WinRT TimeSpan is a 64-bit count of 100-nanosecond units, which (being
// exactly 8 bytes) is passed by value in a register. The vtbl slot
// signature declares it as LONG64, which has the same ABI.
//

STATIC HRESULT STDMETHODCALLTYPE TimerGetInterval(
	IN      PKXM_TIMER      Timer,
	OUT     PLONG64         Interval)
{
	if (Interval == NULL) {
		return E_POINTER;
	}

	*Interval = (LONG64) Timer->IntervalMs * 10000;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE TimerSetInterval(
	IN      PKXM_TIMER      Timer,
	IN      LONG64          Interval)
{
	ULONG IntervalMs;

	//
	// Convert the 100ns WinRT TimeSpan to milliseconds for SetTimer.
	//

	IntervalMs = (ULONG) (Interval / 10000);

	if (IntervalMs == 0) {
		IntervalMs = 1;
	}

	Timer->IntervalMs = IntervalMs;

	if (Timer->IsRunning && Timer->Window != NULL) {
		KxmSetTimer(Timer->Window, (UINT_PTR) Timer, IntervalMs, KxmTimerProc);
	}

	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE TimerGetIsRunning(
	IN      PKXM_TIMER      Timer,
	OUT     PBOOLEAN        Result)
{
	if (Result == NULL) {
		return E_POINTER;
	}

	*Result = Timer->IsRunning;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE TimerGetIsRepeating(
	IN      PKXM_TIMER      Timer,
	OUT     PBOOLEAN        Result)
{
	if (Result == NULL) {
		return E_POINTER;
	}

	*Result = Timer->IsRepeating;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE TimerSetIsRepeating(
	IN      PKXM_TIMER      Timer,
	IN      BOOLEAN         IsRepeating)
{
	Timer->IsRepeating = IsRepeating;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE TimerStart(
	IN      PKXM_TIMER      Timer)
{
	if (Timer->Window == NULL) {
		return E_FAIL;
	}

	if (Timer->IsRunning) {
		return S_OK;
	}

	if (KxmSetTimer(Timer->Window, (UINT_PTR) Timer, Timer->IntervalMs, KxmTimerProc) == 0) {
		return E_FAIL;
	}

	Timer->IsRunning = TRUE;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE TimerStop(
	IN      PKXM_TIMER      Timer)
{
	if (Timer->IsRunning && Timer->Window != NULL) {
		KxmKillTimer(Timer->Window, (UINT_PTR) Timer);
	}

	Timer->IsRunning = FALSE;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE TimerTick(
	IN      PKXM_TIMER      Timer,
	IN      PVOID           Handler,
	OUT     PLONG64         Token)
{
	//
	// Tick handlers are stored but never invoked - see the file header.
	//

	return KxmStoreEventHandler((PPVOID) Timer->TickHandlers, Handler, Token);
}

STATIC HRESULT STDMETHODCALLTYPE TimerRemoveTick(
	IN      PKXM_TIMER      Timer,
	IN      LONG64          Token)
{
	return KxmRemoveEventHandler((PPVOID) Timer->TickHandlers, Token);
}

///////////////////////////////////////////////////////////////////////////////
// IAsyncAction (returned by ShutdownQueueAsync)
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE AsyncActionAddRef(
	IN      PKXM_ASYNC_ACTION       Action)
{
	return (ULONG) InterlockedIncrement(&Action->RefCount);
}

STATIC ULONG STDMETHODCALLTYPE AsyncActionRelease(
	IN      PKXM_ASYNC_ACTION       Action)
{
	LONG NewRefCount;
	PVOID CompletedHandler;

	NewRefCount = InterlockedDecrement(&Action->RefCount);

	if (NewRefCount == 0) {
		CompletedHandler = InterlockedExchangePointer(
			&Action->CompletedHandler, NULL);

		if (CompletedHandler != NULL) {
			((PKXM_COMPLETED_HANDLER) CompletedHandler)->
				lpVtbl->Release(CompletedHandler);
		}

		QueueRelease(Action->Queue);
		HeapFree(GetProcessHeap(), 0, Action);
	}

	return (ULONG) NewRefCount;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionQueryInterface(
	IN      PKXM_ASYNC_ACTION       Action,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object)
{
	if (Object == NULL) {
		return E_POINTER;
	}

	*Object = NULL;

	if (KXMQ_IS_INSPECTABLE_BASE(RefIID) ||
		IsEqualIID(RefIID, &KxmIID_IAsyncAction)) {

		AsyncActionAddRef(Action);
		*Object = Action;
		return S_OK;
	}

	//
	// IAsyncInfo is the required companion interface of every WinRT
	// asynchronous action (the windows crate queries for it when the
	// action is awaited).
	//

	if (IsEqualIID(RefIID, &KxmIID_IAsyncInfo)) {
		AsyncActionAddRef(Action);
		*Object = &Action->InfoView;
		return S_OK;
	}

	return E_NOINTERFACE;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetIids(
	IN      PKXM_ASYNC_ACTION       Action,
	OUT     PULONG                  NumberOfIids,
	OUT     IID                     **Iids)
{
	GUID ActionIids[2];

	UNREFERENCED_PARAMETER(Action);

	if (NumberOfIids == NULL || Iids == NULL) {
		return E_POINTER;
	}

	ActionIids[0] = KxmIID_IAsyncAction;
	ActionIids[1] = KxmIID_IAsyncInfo;

	return KxmWriteIids(2, ActionIids, NumberOfIids, Iids);
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetRuntimeClassName(
	IN      PKXM_ASYNC_ACTION       Action,
	OUT     HSTRING                 *ClassName)
{
	UNREFERENCED_PARAMETER(Action);
	UNREFERENCED_PARAMETER(ClassName);

	return E_NOTIMPL;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetTrustLevel(
	IN      PKXM_ASYNC_ACTION       Action,
	OUT     PULONG                  TrustLevel)
{
	UNREFERENCED_PARAMETER(Action);

	if (TrustLevel == NULL) {
		return E_POINTER;
	}

	*TrustLevel = 0; // BaseTrust
	return S_OK;
}

//
// IAsyncAction::put_Completed. Per the WinRT contract, if the action has
// already completed, the handler is invoked immediately (this is the path
// used when ShutdownQueueAsync's posted message was dispatched before the
// caller managed to install its Completed handler).
//

STATIC HRESULT STDMETHODCALLTYPE AsyncActionSetCompleted(
	IN      PKXM_ASYNC_ACTION       Action,
	IN      PVOID                   Handler)
{
	PVOID PreviousHandler;

	PreviousHandler = InterlockedExchangePointer(
		&Action->CompletedHandler, Handler);

	if (PreviousHandler != NULL) {
		//
		// The caller is replacing a previously set handler. Release the
		// reference we hold on the previous one.
		//

		((PKXM_COMPLETED_HANDLER) PreviousHandler)->
			lpVtbl->Release(PreviousHandler);
	}

	if (Handler != NULL) {
		((PKXM_COMPLETED_HANDLER) Handler)->lpVtbl->AddRef(Handler);

		if (Action->IsCompleted) {
			((PKXM_COMPLETED_HANDLER) Handler)->lpVtbl->Invoke(
				Handler,
				Action,
				KXMQ_ASYNC_STATUS_COMPLETED);
		}
	}

	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetCompleted(
	IN      PKXM_ASYNC_ACTION       Action,
	OUT     PPVOID                  Handler)
{
	PVOID CurrentHandler;

	if (Handler == NULL) {
		return E_POINTER;
	}

	CurrentHandler = Action->CompletedHandler;

	if (CurrentHandler != NULL) {
		((PKXM_COMPLETED_HANDLER) CurrentHandler)->
			lpVtbl->AddRef(CurrentHandler);
	}

	*Handler = CurrentHandler;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetResults(
	IN      PKXM_ASYNC_ACTION       Action)
{
	//
	// ShutdownQueueAsync's action has no results.
	//

	UNREFERENCED_PARAMETER(Action);

	return S_OK;
}

//
// IAsyncInfo view of the shutdown action.
//

STATIC ULONG STDMETHODCALLTYPE AsyncInfoViewAddRef(
	IN      PVOID           This)
{
	PKXM_ASYNC_ACTION Action;

	Action = CONTAINING_RECORD(This, KXM_ASYNC_ACTION, InfoView);
	return AsyncActionAddRef(Action);
}

STATIC ULONG STDMETHODCALLTYPE AsyncInfoViewRelease(
	IN      PVOID           This)
{
	PKXM_ASYNC_ACTION Action;

	Action = CONTAINING_RECORD(This, KXM_ASYNC_ACTION, InfoView);
	return AsyncActionRelease(Action);
}

STATIC HRESULT STDMETHODCALLTYPE AsyncInfoViewQueryInterface(
	IN      PVOID           This,
	IN      REFIID          RefIID,
	OUT     PPVOID          Object)
{
	PKXM_ASYNC_ACTION Action;

	if (Object == NULL) {
		return E_POINTER;
	}

	Action = CONTAINING_RECORD(This, KXM_ASYNC_ACTION, InfoView);

	if (IsEqualIID(RefIID, &KxmIID_IAsyncInfo)) {
		AsyncActionAddRef(Action);
		*Object = This;
		return S_OK;
	}

	return AsyncActionQueryInterface(Action, RefIID, Object);
}

STATIC HRESULT STDMETHODCALLTYPE AsyncInfoViewGetId(
	IN      PVOID           This,
	OUT     PULONG          Id)
{
	UNREFERENCED_PARAMETER(This);

	if (Id == NULL) {
		return E_POINTER;
	}

	*Id = 0;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncInfoViewGetStatus(
	IN      PVOID           This,
	OUT     PULONG          Status)
{
	PKXM_ASYNC_ACTION Action;

	if (Status == NULL) {
		return E_POINTER;
	}

	Action = CONTAINING_RECORD(This, KXM_ASYNC_ACTION, InfoView);

	*Status = Action->IsCompleted ? KXMQ_ASYNC_STATUS_COMPLETED : 0;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncInfoViewGetErrorCode(
	IN      PVOID           This,
	OUT     HRESULT         *ErrorCode)
{
	UNREFERENCED_PARAMETER(This);

	if (ErrorCode == NULL) {
		return E_POINTER;
	}

	*ErrorCode = S_OK;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncInfoViewCancel(
	IN      PVOID           This)
{
	//
	// Cancelling the shutdown action is not meaningful.
	//

	UNREFERENCED_PARAMETER(This);
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncInfoViewClose(
	IN      PVOID           This)
{
	UNREFERENCED_PARAMETER(This);
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// DispatcherQueueController (IDispatcherQueueController)
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE ControllerAddRef(
	IN      PKXM_QUEUECONTROLLER    Controller)
{
	return (ULONG) InterlockedIncrement(&Controller->RefCount);
}

STATIC ULONG STDMETHODCALLTYPE ControllerRelease(
	IN      PKXM_QUEUECONTROLLER    Controller)
{
	LONG NewRefCount;

	NewRefCount = InterlockedDecrement(&Controller->RefCount);

	if (NewRefCount == 0) {
		QueueRelease(Controller->Queue);
		HeapFree(GetProcessHeap(), 0, Controller);
	}

	return (ULONG) NewRefCount;
}

STATIC HRESULT STDMETHODCALLTYPE ControllerQueryInterface(
	IN      PKXM_QUEUECONTROLLER    Controller,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object)
{
	if (Object == NULL) {
		return E_POINTER;
	}

	*Object = NULL;

	if (KXMQ_IS_INSPECTABLE_BASE(RefIID) ||
		IsEqualIID(RefIID, &KxmIID_IDispatcherQueueController)) {

		ControllerAddRef(Controller);
		*Object = Controller;
		return S_OK;
	}

	return E_NOINTERFACE;
}

STATIC HRESULT STDMETHODCALLTYPE ControllerGetIids(
	IN      PKXM_QUEUECONTROLLER    Controller,
	OUT     PULONG                  NumberOfIids,
	OUT     IID                     **Iids)
{
	GUID ControllerIids[1];

	UNREFERENCED_PARAMETER(Controller);

	if (NumberOfIids == NULL || Iids == NULL) {
		return E_POINTER;
	}

	ControllerIids[0] = KxmIID_IDispatcherQueueController;

	return KxmWriteIids(1, ControllerIids, NumberOfIids, Iids);
}

STATIC HRESULT STDMETHODCALLTYPE ControllerGetRuntimeClassName(
	IN      PKXM_QUEUECONTROLLER    Controller,
	OUT     HSTRING                 *ClassName)
{
	UNREFERENCED_PARAMETER(Controller);
	UNREFERENCED_PARAMETER(ClassName);

	return E_NOTIMPL;
}

STATIC HRESULT STDMETHODCALLTYPE ControllerGetTrustLevel(
	IN      PKXM_QUEUECONTROLLER    Controller,
	OUT     PULONG                  TrustLevel)
{
	UNREFERENCED_PARAMETER(Controller);

	if (TrustLevel == NULL) {
		return E_POINTER;
	}

	*TrustLevel = 0; // BaseTrust
	return S_OK;
}

//
// IDispatcherQueueController::get_DispatcherQueue.
//

STATIC HRESULT STDMETHODCALLTYPE ControllerGetDispatcherQueue(
	IN      PKXM_QUEUECONTROLLER    Controller,
	OUT     PPVOID                  QueueOut)
{
	if (QueueOut == NULL) {
		return E_POINTER;
	}

	QueueAddRef(Controller->Queue);
	*QueueOut = Controller->Queue;
	return S_OK;
}

//
// IDispatcherQueueController::ShutdownQueueAsync.
//
// The completion is driven by the queue thread: this method creates the
// IAsyncAction, posts a shutdown message to the queue's window, and returns.
// When the queue thread dispatches the message, the window procedure marks
// the action completed and invokes its Completed handler (e.g. the
// windows-capture library's handler, which calls PostQuitMessage to exit its
// final message loop).
//
// If the message cannot be posted (the queue thread is gone), the action is
// completed immediately, and a Completed handler installed later through
// IAsyncAction::put_Completed is invoked immediately on the calling
// thread, which is exactly what the WinRT contract prescribes for a
// handler set on an already completed action.
//

STATIC HRESULT STDMETHODCALLTYPE ControllerShutdownQueueAsync(
	IN      PKXM_QUEUECONTROLLER    Controller,
	OUT     PPVOID                  ActionOut)
{
	PKXM_ASYNC_ACTION Action;

	if (ActionOut == NULL) {
		return E_POINTER;
	}

	*ActionOut = NULL;

	Action = (PKXM_ASYNC_ACTION) HeapAlloc(
		GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(KXM_ASYNC_ACTION));

	if (Action == NULL) {
		return E_OUTOFMEMORY;
	}

	Action->lpVtbl = &KxmAsyncActionVtbl;
	Action->RefCount = 1;
	Action->Queue = Controller->Queue;
	Action->InfoView.lpVtbl = &KxmAsyncInfoViewVtbl;
	QueueAddRef(Controller->Queue);

	//
	// The posted message carries a reference of its own.
	//

	AsyncActionAddRef(Action);

	if (!KxmPostMessageW(Controller->Queue->Window, WM_KXMQ_SHUTDOWN, 0, (LPARAM) Action)) {
		Action->IsCompleted = TRUE;
		Controller->Queue->IsShutdown = TRUE;
	}

	*ActionOut = Action;
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// Window procedure and timer callback
///////////////////////////////////////////////////////////////////////////////

STATIC LRESULT CALLBACK KxmWndProc(
	IN      HWND    Window,
	IN      UINT    Message,
	IN      WPARAM  WParam,
	IN      LPARAM  LParam)
{
	switch (Message) {
	case WM_KXMQ_DISPATCH:
	{
		PKXM_DISPATCH_ITEM Item;

		//
		// A work item enqueued through IDispatcherQueue::TryEnqueue.
		// Invoke the delegate's only method (slot 3 of the delegate
		// vtbl, after IUnknown), then release our reference.
		//

		Item = (PKXM_DISPATCH_ITEM) LParam;
		Item->Handler->lpVtbl->Invoke(Item->Handler);
		Item->Handler->lpVtbl->Release(Item->Handler);
		HeapFree(GetProcessHeap(), 0, Item);
		return 0;
	}
	case WM_KXMQ_SHUTDOWN:
	{
		PKXM_ASYNC_ACTION Action;
		PVOID CompletedHandler;

		//
		// ShutdownQueueAsync has posted this message. Complete the
		// action and invoke its Completed handler (if one has been
		// installed), then release the reference which the posted
		// message carried.
		//

		Action = (PKXM_ASYNC_ACTION) LParam;

		CompletedHandler = InterlockedExchangePointer(
			&Action->CompletedHandler, NULL);

		Action->IsCompleted = TRUE;
		Action->Queue->IsShutdown = TRUE;

		if (CompletedHandler != NULL) {
			((PKXM_COMPLETED_HANDLER) CompletedHandler)->lpVtbl->Invoke(
				CompletedHandler,
				Action,
				KXMQ_ASYNC_STATUS_COMPLETED);

			((PKXM_COMPLETED_HANDLER) CompletedHandler)->lpVtbl->Release(
				CompletedHandler);
		}

		Action->lpVtbl->Release(Action);
		return 0;
	}
	default:
		return KxmDefWindowProcW(Window, Message, WParam, LParam);
	}
}

STATIC VOID CALLBACK KxmTimerProc(
	IN      HWND    Window,
	IN      UINT    Message,
	IN      UINT_PTR        TimerId,
	IN      DWORD   TickCount)
{
	PKXM_TIMER Timer;

	UNREFERENCED_PARAMETER(TickCount);
	ASSERT (Message == WM_TIMER);

	//
	// The timer identifier is the address of the timer object. The Tick
	// event is not invoked (see the file header), but a one-shot timer
	// must still stop itself.
	//

	Timer = (PKXM_TIMER) TimerId;

	if (Timer != NULL && !Timer->IsRepeating) {
		KxmKillTimer(Window, TimerId);
		Timer->IsRunning = FALSE;
	}
}

///////////////////////////////////////////////////////////////////////////////
// Exported function
///////////////////////////////////////////////////////////////////////////////

//
// On x64, the 12-byte DispatcherQueueOptions structure which the C++
// declaration passes by value is passed by reference at the ABI level, so
// the first parameter is a pointer here.
//
// Note that the second parameter is typed as IInspectable ** in the
// function's Win32 contract; callers (such as the Rust "windows" crate
// binding) receive the interface pointer without a QueryInterface round
// trip, so the object returned must have the IDispatcherQueueController
// vtbl layout as its first slot.
//

KXMIAPI HRESULT WINAPI Ext_CreateDispatcherQueueController(
	IN      PDISPATCHERQUEUEOPTIONS Options,
	OUT     PPVOID                  ControllerOut)
{
	PKXM_QUEUE Queue;
	PKXM_QUEUECONTROLLER Controller;
	HWND Window;
	HMODULE Module;

	if (ControllerOut == NULL) {
		return E_POINTER;
	}

	*ControllerOut = NULL;

	if (Options == NULL || Options->dwSize < sizeof(DISPATCHERQUEUE_OPTIONS)) {
		return E_INVALIDARG;
	}

	//
	// Only a queue serviced by the calling thread's message loop is
	// implemented. A dedicated thread queue would require spinning up a
	// thread with its own message loop; no known caller uses it.
	//

	if (Options->threadType != DQTYPE_THREAD_CURRENT) {
		KexLogDetailEvent(
			L"CreateDispatcherQueueController: DQTYPE_THREAD_DEDICATED is not implemented.");
		return E_NOTIMPL;
	}

	if (!KxmInitializeUser32()) {
		return E_FAIL;
	}

	if (!KxmEnsureWindowClass()) {
		return E_FAIL;
	}

	if (!GetModuleHandleExW(
		GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
		GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		(LPCWSTR) KxmWndProc,
		&Module)) {
		return E_FAIL;
	}

	//
	// A message-only window (parented to HWND_MESSAGE) receives no
	// broadcast messages and never appears in the taskbar or the z-order.
	//

	Window = KxmCreateWindowExW(
		0,
		KXMQ_WINDOW_CLASS,
		NULL,
		0,
		0, 0, 0, 0,
		HWND_MESSAGE,
		NULL,
		Module,
		NULL);

	if (Window == NULL) {
		KexLogDetailEvent(
			L"CreateDispatcherQueueController: CreateWindowExW failed with error %lu.",
			GetLastError());
		return E_FAIL;
	}

	Queue = (PKXM_QUEUE) HeapAlloc(
		GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(KXM_QUEUE));

	if (Queue == NULL) {
		return E_OUTOFMEMORY;
	}

	Queue->lpVtbl = &KxmQueueVtbl;
	Queue->RefCount = 1;
	Queue->Window = Window;
	Queue->ThreadId = GetCurrentThreadId();
	Queue->IsShutdown = FALSE;
	Queue->Queue2View.lpVtbl = &KxmQueue2ViewVtbl;

	Controller = (PKXM_QUEUECONTROLLER) HeapAlloc(
		GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(KXM_QUEUECONTROLLER));

	if (Controller == NULL) {
		HeapFree(GetProcessHeap(), 0, Queue);
		return E_OUTOFMEMORY;
	}

	Controller->lpVtbl = &KxmControllerVtbl;
	Controller->RefCount = 1;
	Controller->Queue = Queue;

	KexLogDetailEvent(
		L"Created a DispatcherQueueController for thread %lu.",
		Queue->ThreadId);

	*ControllerOut = Controller;
	return S_OK;
}
