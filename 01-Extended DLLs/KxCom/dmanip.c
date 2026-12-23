///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     dmanip.c
//
// Abstract:
//
//     This module implements the Direct Manipulation COM classes which
//     Windows 8+ provides through directmanipulation.dll, and serves them
//     from KxCom's CoCreateInstance/CoGetClassObject funnels.
//
//     Zed (and every Chromium/Electron application) creates a
//     DirectManipulationManager for each of its windows to receive
//     precision-touchpad pan/zoom gestures. On Windows 7 the CLSID is not
//     registered at all, CoCreateInstance returns REGDB_E_CLASSNOTREG, and
//     Zed aborts startup with "initializing Direct Manipulation".
//
//     The objects handed out here are inert: every method succeeds and does
//     nothing (the same proven behavior as the previously delivered
//     standalone dmanip-stub.dll, whose vtable layouts were verified against
//     the Windows 10 SDK directmanipulation.h and the mingw-w64
//     directmanipulation.idl, and which Zed ran with). Precision-touchpad
//     gestures are simply never delivered - they are the only reason these
//     applications use Direct Manipulation. Ordinary mouse-wheel scrolling
//     does not go through Direct Manipulation and is unaffected.
//
//     IDirectManipulationManager3 is deliberately NOT served (its additional
//     vtable slots are not part of the verified layout; requesting it fails
//     cleanly with E_NOINTERFACE and a log entry).
//
// Author:
//
//     badrelmers
//
// Environment:
//
//     Win32 mode.
//
// Revision History:
//
//     Author		   24-Dec-2026	Initial creation (patch 0016).
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxcomp.h"

//
// The maximum number of client event-handler objects we keep alive.
// We never call into the handlers (no gesture will ever be delivered),
// but AddEventHandler must accept them or the caller aborts.
//

#define DMDMANIP_MAX_EVENT_HANDLER_REFERENCES	64

//
// Reference counts for the process-lifetime singleton objects. The objects
// are never freed; the counts are kept for COM contract correctness only.
//

STATIC VOLATILE LONG CDirectManipulationManagerRefCount = 0;
STATIC VOLATILE LONG CDirectManipulationUpdateManagerRefCount = 0;
STATIC VOLATILE LONG CDirectManipulationViewportRefCount = 0;
STATIC VOLATILE LONG CDirectManipulationClassFactoryRefCount = 0;

STATIC PVOID DmdmanipEventHandlerReferences[DMDMANIP_MAX_EVENT_HANDLER_REFERENCES];
STATIC ULONG DmdmanipEventHandlerReferenceCount = 0;

//
// IDirectManipulationManager / IDirectManipulationManager2
//
// The single 11-slot vtable serves both the Manager and Manager2 interface
// IDs: the Manager2 slots are the tail of the table and are invisible to
// a Manager-only caller. The same holds for the 34-slot viewport table.
//

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationManager_QueryInterface(
	IN	IDirectManipulationManager	*This,
	IN	REFIID						RefIID,
	OUT	PPVOID						Object)
{
	ASSERT (This != NULL);
	ASSERT (RefIID != NULL);
	ASSERT (Object != NULL);

	*Object = NULL;

	if (IsEqualIID(RefIID, &IID_IUnknown) ||
		IsEqualIID(RefIID, &IID_IDirectManipulationManager) ||
		IsEqualIID(RefIID, &IID_IDirectManipulationManager2)) {

		*Object = This;
		This->lpVtbl->AddRef(This);
	} else {
		LPOLESTR IidAsString;

		StringFromIID(RefIID, &IidAsString);

		KexLogWarningEvent(
			L"QueryInterface called with unsupported IID: %s",
			IidAsString);

		CoTaskMemFree(IidAsString);
		return E_NOINTERFACE;
	}

	return S_OK;
}

KXCOMAPI ULONG STDMETHODCALLTYPE CDirectManipulationManager_AddRef(
	IN	IDirectManipulationManager	*This)
{
	return (ULONG) ++CDirectManipulationManagerRefCount;
}

KXCOMAPI ULONG STDMETHODCALLTYPE CDirectManipulationManager_Release(
	IN	IDirectManipulationManager	*This)
{
	return (ULONG) --CDirectManipulationManagerRefCount;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationManager_Activate(
	IN	IDirectManipulationManager	*This,
	IN	HWND						Window)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationManager_Deactivate(
	IN	IDirectManipulationManager	*This,
	IN	HWND						Window)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationManager_RegisterHitTestTarget(
	IN	IDirectManipulationManager	*This,
	IN	HWND						Window,
	IN	HWND						HitTestWindow,
	IN	ULONG						Type)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationManager_ProcessInput(
	IN	IDirectManipulationManager	*This,
	IN	const MSG					*Message,
	OUT	BOOL						*Handled)
{
	//
	// Tell the caller that Direct Manipulation did not consume the message,
	// so the application's own input path continues normally.
	//

	if (Handled != NULL) {
		*Handled = FALSE;
	}

	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationManager_GetUpdateManager(
	IN	IDirectManipulationManager	*This,
	IN	REFIID						RefIID,
	OUT	PPVOID						Object)
{
	ASSERT (RefIID != NULL);
	ASSERT (Object != NULL);

	*Object = NULL;

	if (IsEqualIID(RefIID, &IID_IUnknown) ||
		IsEqualIID(RefIID, &IID_IDirectManipulationUpdateManager)) {

		*Object = &CDirectManipulationUpdateManager;
		CDirectManipulationUpdateManager.lpVtbl->AddRef(
			&CDirectManipulationUpdateManager);

		return S_OK;
	}

	return E_NOINTERFACE;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationManager_CreateViewport(
	IN	IDirectManipulationManager	*This,
	IN	PVOID						FrameInfoProvider,
	IN	HWND						Window,
	IN	REFIID						RefIID,
	OUT	PPVOID						Object)
{
	ASSERT (RefIID != NULL);
	ASSERT (Object != NULL);

	*Object = NULL;

	if (IsEqualIID(RefIID, &IID_IUnknown) ||
		IsEqualIID(RefIID, &IID_IDirectManipulationViewport) ||
		IsEqualIID(RefIID, &IID_IDirectManipulationViewport2)) {

		*Object = &CDirectManipulationViewport;
		CDirectManipulationViewport.lpVtbl->AddRef(&CDirectManipulationViewport);

		return S_OK;
	}

	return E_NOINTERFACE;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationManager_CreateContent(
	IN	IDirectManipulationManager	*This,
	IN	PVOID						FrameInfoProvider,
	IN	REFCLSID					RefCLSID,
	IN	REFIID						RefIID,
	OUT	PPVOID						Object)
{
	//
	// There is no content on a Windows 7 stub; the caller takes the
	// E_NOINTERFACE path.
	//

	ASSERT (Object != NULL);
	*Object = NULL;
	return E_NOINTERFACE;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationManager_CreateBehavior(
	IN	IDirectManipulationManager	*This,
	IN	REFCLSID					RefCLSID,
	IN	REFIID						RefIID,
	OUT	PPVOID						Object)
{
	ASSERT (Object != NULL);
	*Object = NULL;
	return E_NOINTERFACE;
}

//
// IDirectManipulationUpdateManager
//

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationUpdateManager_QueryInterface(
	IN	IDirectManipulationUpdateManager	*This,
	IN	REFIID								RefIID,
	OUT	PPVOID								Object)
{
	ASSERT (This != NULL);
	ASSERT (RefIID != NULL);
	ASSERT (Object != NULL);

	*Object = NULL;

	if (IsEqualIID(RefIID, &IID_IUnknown) ||
		IsEqualIID(RefIID, &IID_IDirectManipulationUpdateManager)) {

		*Object = This;
		This->lpVtbl->AddRef(This);
	} else {
		LPOLESTR IidAsString;

		StringFromIID(RefIID, &IidAsString);

		KexLogWarningEvent(
			L"QueryInterface called with unsupported IID: %s",
			IidAsString);

		CoTaskMemFree(IidAsString);
		return E_NOINTERFACE;
	}

	return S_OK;
}

KXCOMAPI ULONG STDMETHODCALLTYPE CDirectManipulationUpdateManager_AddRef(
	IN	IDirectManipulationUpdateManager	*This)
{
	return (ULONG) ++CDirectManipulationUpdateManagerRefCount;
}

KXCOMAPI ULONG STDMETHODCALLTYPE CDirectManipulationUpdateManager_Release(
	IN	IDirectManipulationUpdateManager	*This)
{
	return (ULONG) --CDirectManipulationUpdateManagerRefCount;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationUpdateManager_RegisterWaitHandleCallback(
	IN	IDirectManipulationUpdateManager	*This,
	IN	HANDLE							WaitHandle,
	IN	PVOID								EventHandler,
	OUT	PULONG								Cookie)
{
	if (Cookie != NULL) {
		*Cookie = 1;
	}

	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationUpdateManager_UnregisterWaitHandleCallback(
	IN	IDirectManipulationUpdateManager	*This,
	IN	ULONG								Cookie)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationUpdateManager_Update(
	IN	IDirectManipulationUpdateManager	*This,
	IN	PVOID								Provider)
{
	return S_OK;
}

//
// IDirectManipulationViewport / IDirectManipulationViewport2
//

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_QueryInterface(
	IN	IDirectManipulationViewport	*This,
	IN	REFIID							RefIID,
	OUT	PPVOID							Object)
{
	ASSERT (This != NULL);
	ASSERT (RefIID != NULL);
	ASSERT (Object != NULL);

	*Object = NULL;

	if (IsEqualIID(RefIID, &IID_IUnknown) ||
		IsEqualIID(RefIID, &IID_IDirectManipulationViewport) ||
		IsEqualIID(RefIID, &IID_IDirectManipulationViewport2)) {

		*Object = This;
		This->lpVtbl->AddRef(This);
	} else {
		LPOLESTR IidAsString;

		StringFromIID(RefIID, &IidAsString);

		KexLogWarningEvent(
			L"QueryInterface called with unsupported IID: %s",
			IidAsString);

		CoTaskMemFree(IidAsString);
		return E_NOINTERFACE;
	}

	return S_OK;
}

KXCOMAPI ULONG STDMETHODCALLTYPE CDirectManipulationViewport_AddRef(
	IN	IDirectManipulationViewport	*This)
{
	return (ULONG) ++CDirectManipulationViewportRefCount;
}

KXCOMAPI ULONG STDMETHODCALLTYPE CDirectManipulationViewport_Release(
	IN	IDirectManipulationViewport	*This)
{
	return (ULONG) --CDirectManipulationViewportRefCount;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_Enable(
	IN	IDirectManipulationViewport	*This)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_Disable(
	IN	IDirectManipulationViewport	*This)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_SetContact(
	IN	IDirectManipulationViewport	*This,
	IN	ULONG						Id)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_ReleaseContact(
	IN	IDirectManipulationViewport	*This,
	IN	ULONG						Id)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_ReleaseAllContacts(
	IN	IDirectManipulationViewport	*This)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_GetStatus(
	IN	IDirectManipulationViewport	*This,
	OUT	PULONG						Status)
{
	//
	// DIRECTMANIPULATION_READY (5): the caller sees no active gesture and
	// takes no action.
	//

	if (Status != NULL) {
		*Status = 5;
	}

	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_GetTag(
	IN	IDirectManipulationViewport	*This,
	IN	REFIID							RefIID,
	OUT	PPVOID							Object,
	OUT	PULONG						Id)
{
	ASSERT (Object != NULL);

	*Object = NULL;
	if (Id != NULL) {
		*Id = 0;
	}

	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_SetTag(
	IN	IDirectManipulationViewport	*This,
	IN	PVOID						Object,
	IN	ULONG						Id)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_GetViewportRect(
	IN	IDirectManipulationViewport	*This,
	OUT	RECTL						*Viewport)
{
	//
	// A non-degenerate rectangle; the standalone stub shipped the same
	// values and every caller took them without complaint.
	//

	if (Viewport != NULL) {
		Viewport->left = 0;
		Viewport->top = 0;
		Viewport->right = 1000;
		Viewport->bottom = 1000;
	}

	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_SetViewportRect(
	IN	IDirectManipulationViewport	*This,
	IN	const RECTL					*Viewport)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_ZoomToRect(
	IN	IDirectManipulationViewport	*This,
	IN	FLOAT						Left,
	IN	FLOAT						Top,
	IN	FLOAT						Right,
	IN	FLOAT						Bottom,
	IN	BOOL						Animate)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_SetViewportTransform(
	IN	IDirectManipulationViewport	*This,
	IN	const FLOAT					*Matrix,
	IN	ULONG						PointCount)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_SyncDisplayTransform(
	IN	IDirectManipulationViewport	*This,
	IN	const FLOAT					*Matrix,
	IN	ULONG						PointCount)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_GetPrimaryContent(
	IN	IDirectManipulationViewport	*This,
	IN	REFIID							RefIID,
	OUT	PPVOID							Object)
{
	ASSERT (Object != NULL);

	*Object = NULL;
	return E_NOINTERFACE;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_AddContent(
	IN	IDirectManipulationViewport	*This,
	IN	PVOID						Content)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_RemoveContent(
	IN	IDirectManipulationViewport	*This,
	IN	PVOID						Content)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_SetViewportOptions(
	IN	IDirectManipulationViewport	*This,
	IN	ULONG						Options)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_AddConfiguration(
	IN	IDirectManipulationViewport	*This,
	IN	ULONG						Configuration)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_RemoveConfiguration(
	IN	IDirectManipulationViewport	*This,
	IN	ULONG						Configuration)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_ActivateConfiguration(
	IN	IDirectManipulationViewport	*This,
	IN	ULONG						Configuration)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_SetManualGesture(
	IN	IDirectManipulationViewport	*This,
	IN	ULONG						GestureConfiguration)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_SetChaining(
	IN	IDirectManipulationViewport	*This,
	IN	ULONG						EnabledTypes)
{
	return S_OK;
}

//
// AddEventHandler keeps a reference to the client's event-handler object
// so it stays alive; we never call into it.
//

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_AddEventHandler(
	IN	IDirectManipulationViewport	*This,
	IN	HWND						Window,
	IN	PVOID						EventHandler,
	OUT	PULONG						Cookie)
{
	ASSERT (Cookie != NULL);

	if (Cookie == NULL) {
		return E_POINTER;
	}

	if (DmdmanipEventHandlerReferenceCount < DMDMANIP_MAX_EVENT_HANDLER_REFERENCES) {
		DmdmanipEventHandlerReferences[DmdmanipEventHandlerReferenceCount] = EventHandler;

		if (EventHandler != NULL) {
			PVOID *Vtable;

			//
			// AddRef through the client object's vtable (slot 1).
			//

			Vtable = *(PVOID **) EventHandler;
			((ULONG (STDMETHODCALLTYPE *) (PVOID)) Vtable[1])(EventHandler);
		}
	}

	DmdmanipEventHandlerReferenceCount++;
	*Cookie = DmdmanipEventHandlerReferenceCount;

	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_RemoveEventHandler(
	IN	IDirectManipulationViewport	*This,
	IN	ULONG						Cookie)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_SetInputMode(
	IN	IDirectManipulationViewport	*This,
	IN	ULONG						Mode)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_SetUpdateMode(
	IN	IDirectManipulationViewport	*This,
	IN	ULONG						Mode)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_Stop(
	IN	IDirectManipulationViewport	*This)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_Abandon(
	IN	IDirectManipulationViewport	*This)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_AddBehavior(
	IN	IDirectManipulationViewport	*This,
	IN	PVOID						Behavior,
	OUT	PULONG						Cookie)
{
	if (Cookie != NULL) {
		*Cookie = 0;
	}

	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_RemoveBehavior(
	IN	IDirectManipulationViewport	*This,
	IN	ULONG						Cookie)
{
	return S_OK;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationViewport_RemoveAllBehaviors(
	IN	IDirectManipulationViewport	*This)
{
	return S_OK;
}

//
// The class factory handed out by CoGetClassObject. One factory instance
// exists per served CLSID; CreateInstance decides which singleton to hand
// out by comparing its own 'This' against the two instances.
//

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationClassFactory_QueryInterface(
	IN	DMDMANIP_CLASSFACTORY	*This,
	IN	REFIID					RefIID,
	OUT	PPVOID					Object)
{
	ASSERT (This != NULL);
	ASSERT (RefIID != NULL);
	ASSERT (Object != NULL);

	*Object = NULL;

	if (IsEqualIID(RefIID, &IID_IUnknown) ||
		IsEqualIID(RefIID, &IID_IDmanipClassFactory)) {

		*Object = This;
		This->lpVtbl->AddRef(This);
	} else {
		LPOLESTR IidAsString;

		StringFromIID(RefIID, &IidAsString);

		KexLogWarningEvent(
			L"QueryInterface called with unsupported IID: %s",
			IidAsString);

		CoTaskMemFree(IidAsString);
		return E_NOINTERFACE;
	}

	return S_OK;
}

KXCOMAPI ULONG STDMETHODCALLTYPE CDirectManipulationClassFactory_AddRef(
	IN	DMDMANIP_CLASSFACTORY	*This)
{
	return (ULONG) ++CDirectManipulationClassFactoryRefCount;
}

KXCOMAPI ULONG STDMETHODCALLTYPE CDirectManipulationClassFactory_Release(
	IN	DMDMANIP_CLASSFACTORY	*This)
{
	return (ULONG) --CDirectManipulationClassFactoryRefCount;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationClassFactory_CreateInstance(
	IN	DMDMANIP_CLASSFACTORY	*This,
	IN	LPUNKNOWN				OuterUnknown,
	IN	REFIID					RefIID,
	OUT	PPVOID					Object)
{
	HRESULT Result;

	ASSERT (This != NULL);
	ASSERT (RefIID != NULL);
	ASSERT (Object != NULL);

	*Object = NULL;

	if (OuterUnknown != NULL) {
		return CLASS_E_NOAGGREGATION;
	}

	if (This == &CDirectManipulationSharedManagerClassFactory) {
		Result = CDirectManipulationUpdateManager_QueryInterface(
			&CDirectManipulationUpdateManager,
			RefIID,
			Object);
	} else {
		Result = CDirectManipulationManager_QueryInterface(
			&CDirectManipulationManager,
			RefIID,
			Object);
	}

	return Result;
}

KXCOMAPI HRESULT STDMETHODCALLTYPE CDirectManipulationClassFactory_LockServer(
	IN	DMDMANIP_CLASSFACTORY	*This,
	IN	BOOL					Lock)
{
	return S_OK;
}

#pragma warning(disable:4028)

IDirectManipulationManagerVtbl CDirectManipulationManagerVtbl = {
	CDirectManipulationManager_QueryInterface,
	CDirectManipulationManager_AddRef,
	CDirectManipulationManager_Release,

	CDirectManipulationManager_Activate,
	CDirectManipulationManager_Deactivate,
	CDirectManipulationManager_RegisterHitTestTarget,
	CDirectManipulationManager_ProcessInput,
	CDirectManipulationManager_GetUpdateManager,
	CDirectManipulationManager_CreateViewport,
	CDirectManipulationManager_CreateContent,

	CDirectManipulationManager_CreateBehavior
};

IDirectManipulationManager CDirectManipulationManager = {
	&CDirectManipulationManagerVtbl
};

IDirectManipulationUpdateManagerVtbl CDirectManipulationUpdateManagerVtbl = {
	CDirectManipulationUpdateManager_QueryInterface,
	CDirectManipulationUpdateManager_AddRef,
	CDirectManipulationUpdateManager_Release,

	CDirectManipulationUpdateManager_RegisterWaitHandleCallback,
	CDirectManipulationUpdateManager_UnregisterWaitHandleCallback,
	CDirectManipulationUpdateManager_Update
};

IDirectManipulationUpdateManager CDirectManipulationUpdateManager = {
	&CDirectManipulationUpdateManagerVtbl
};

IDirectManipulationViewportVtbl CDirectManipulationViewportVtbl = {
	CDirectManipulationViewport_QueryInterface,
	CDirectManipulationViewport_AddRef,
	CDirectManipulationViewport_Release,

	CDirectManipulationViewport_Enable,
	CDirectManipulationViewport_Disable,
	CDirectManipulationViewport_SetContact,
	CDirectManipulationViewport_ReleaseContact,
	CDirectManipulationViewport_ReleaseAllContacts,
	CDirectManipulationViewport_GetStatus,
	CDirectManipulationViewport_GetTag,
	CDirectManipulationViewport_SetTag,
	CDirectManipulationViewport_GetViewportRect,
	CDirectManipulationViewport_SetViewportRect,
	CDirectManipulationViewport_ZoomToRect,
	CDirectManipulationViewport_SetViewportTransform,
	CDirectManipulationViewport_SyncDisplayTransform,
	CDirectManipulationViewport_GetPrimaryContent,
	CDirectManipulationViewport_AddContent,
	CDirectManipulationViewport_RemoveContent,
	CDirectManipulationViewport_SetViewportOptions,
	CDirectManipulationViewport_AddConfiguration,
	CDirectManipulationViewport_RemoveConfiguration,
	CDirectManipulationViewport_ActivateConfiguration,
	CDirectManipulationViewport_SetManualGesture,
	CDirectManipulationViewport_SetChaining,
	CDirectManipulationViewport_AddEventHandler,
	CDirectManipulationViewport_RemoveEventHandler,
	CDirectManipulationViewport_SetInputMode,
	CDirectManipulationViewport_SetUpdateMode,
	CDirectManipulationViewport_Stop,
	CDirectManipulationViewport_Abandon,

	CDirectManipulationViewport_AddBehavior,
	CDirectManipulationViewport_RemoveBehavior,
	CDirectManipulationViewport_RemoveAllBehaviors
};

IDirectManipulationViewport CDirectManipulationViewport = {
	&CDirectManipulationViewportVtbl
};

DMDMANIP_CLASSFACTORYVtbl CDirectManipulationClassFactoryVtbl = {
	CDirectManipulationClassFactory_QueryInterface,
	CDirectManipulationClassFactory_AddRef,
	CDirectManipulationClassFactory_Release,

	CDirectManipulationClassFactory_CreateInstance,
	CDirectManipulationClassFactory_LockServer
};

DMDMANIP_CLASSFACTORY CDirectManipulationManagerClassFactory = {
	&CDirectManipulationClassFactoryVtbl
};

DMDMANIP_CLASSFACTORY CDirectManipulationSharedManagerClassFactory = {
	&CDirectManipulationClassFactoryVtbl
};

#pragma warning(default:4028)

//
// Compile-time vtable size checks. If any of these fail to compile, a slot
// was added or removed wrongly (the slot counts were verified against the
// Windows 10 SDK directmanipulation.h).
//

typedef char DmdmanipAssertManagerVtbl[
	(sizeof(IDirectManipulationManagerVtbl) == 11 * sizeof(PVOID)) ? 1 : -1];
typedef char DmdmanipAssertUpdateManagerVtbl[
	(sizeof(IDirectManipulationUpdateManagerVtbl) == 6 * sizeof(PVOID)) ? 1 : -1];
typedef char DmdmanipAssertViewportVtbl[
	(sizeof(IDirectManipulationViewportVtbl) == 34 * sizeof(PVOID)) ? 1 : -1];
typedef char DmdmanipAssertClassFactoryVtbl[
	(sizeof(DMDMANIP_CLASSFACTORYVtbl) == 5 * sizeof(PVOID)) ? 1 : -1];

//
// Returns TRUE if the Direct Manipulation stub is enabled for this program.
// (It can be disabled with the "Disable Direct Manipulation" option in the
// VxKex configuration GUI, the KEX_DISABLEDIRECTMANIPULATION IFEO value, or
// KexCfg.exe.)
//

BOOLEAN DmanipIsEnabled(
	VOID)
{
	return KexData->IfeoParameters.DisableDirectManipulation == 0;
}

//
// The one place that answers "which singleton does this CLSID produce?".
// Returns E_NOINTERFACE if the CLSID is not a served Direct Manipulation
// class.
//

STATIC HRESULT DmanipQueryInterfaceOnClass(
	IN	REFCLSID				RefCLSID,
	IN	REFIID					RefIID,
	OUT	PPVOID					Object)
{
	ASSERT (RefCLSID != NULL);
	ASSERT (RefIID != NULL);
	ASSERT (Object != NULL);

	*Object = NULL;

	if (IsEqualIID(RefCLSID, &CLSID_DirectManipulationManager)) {
		return CDirectManipulationManager_QueryInterface(
			&CDirectManipulationManager,
			RefIID,
			Object);
	}

	if (IsEqualIID(RefCLSID, &CLSID_DirectManipulationSharedManager)) {
		return CDirectManipulationUpdateManager_QueryInterface(
			&CDirectManipulationUpdateManager,
			RefIID,
			Object);
	}

	return E_NOINTERFACE;
}

//
// Called from Ext_CoCreateInstance. Returns TRUE if the CLSID was served
// (check *Result for the HRESULT); FALSE if the CLSID is not a Direct
// Manipulation class and the real CoCreateInstance should run.
//

BOOLEAN DmanipTryServeCoCreateInstance(
	IN	REFCLSID				RefCLSID,
	IN	LPUNKNOWN				OuterUnknown,
	IN	ULONG					ClassContext,
	IN	REFIID					RefIID,
	OUT	PPVOID					Instance,
	OUT	HRESULT					*Result)
{
	LPOLESTR IidAsString;

	ASSERT (RefCLSID != NULL);
	ASSERT (RefIID != NULL);
	ASSERT (Instance != NULL);
	ASSERT (Result != NULL);

	if (!DmanipIsEnabled()) {
		return FALSE;
	}

	if (!IsEqualIID(RefCLSID, &CLSID_DirectManipulationManager) &&
		!IsEqualIID(RefCLSID, &CLSID_DirectManipulationSharedManager)) {

		return FALSE;
	}

	//
	// The CLSID is ours from this point on: fill the outputs. The caller's
	// out parameters are not touched on the FALSE paths above.
	//

	*Instance = NULL;

	if (OuterUnknown != NULL) {
		*Result = CLASS_E_NOAGGREGATION;
	} else {
		*Result = DmanipQueryInterfaceOnClass(RefCLSID, RefIID, Instance);
	}

	StringFromIID(RefIID, &IidAsString);

	KexLogInformationEvent(
		L"Served the Direct Manipulation stub class %s.\r\n\r\n"
		L"IID: %s\r\nHRESULT: 0x%08lx\r\nInstance: 0x%p",
		IsEqualIID(RefCLSID, &CLSID_DirectManipulationManager)
			? L"DirectManipulationManager"
			: L"DirectManipulationSharedManager",
		IidAsString,
		*Result,
		*Instance);

	CoTaskMemFree(IidAsString);

	return TRUE;
}

//
// Called from Ext_CoCreateInstanceEx for the MULTI_QI case.
//

BOOLEAN DmanipTryServeCoCreateInstanceEx(
	IN		REFCLSID			RefCLSID,
	IN		LPUNKNOWN			OuterUnknown,
	IN		ULONG				ClassContext,
	IN		ULONG				NumberOfInterfaces,
	IN OUT	MULTI_QI			*Interfaces,
	OUT		HRESULT				*Result)
{
	ULONG Index;
	ULONG SuccessfulInterfaces;

	ASSERT (RefCLSID != NULL);
	ASSERT (Interfaces != NULL);
	ASSERT (Result != NULL);

	if (!DmanipIsEnabled()) {
		return FALSE;
	}

	if (!IsEqualIID(RefCLSID, &CLSID_DirectManipulationManager) &&
		!IsEqualIID(RefCLSID, &CLSID_DirectManipulationSharedManager)) {

		return FALSE;
	}

	SuccessfulInterfaces = 0;

	if (OuterUnknown != NULL) {
		for (Index = 0; Index < NumberOfInterfaces; Index++) {
			Interfaces[Index].pItf = NULL;
			Interfaces[Index].hr = CLASS_E_NOAGGREGATION;
		}

		*Result = CLASS_E_NOAGGREGATION;
		return TRUE;
	}

	for (Index = 0; Index < NumberOfInterfaces; Index++) {
		Interfaces[Index].hr = DmanipQueryInterfaceOnClass(
			RefCLSID,
			Interfaces[Index].pIID,
			&Interfaces[Index].pItf);

		if (SUCCEEDED(Interfaces[Index].hr)) {
			SuccessfulInterfaces++;
		}
	}

	if (SuccessfulInterfaces == NumberOfInterfaces) {
		*Result = S_OK;
	} else if (SuccessfulInterfaces != 0) {
		*Result = S_FALSE;
	} else {
		*Result = Interfaces[0].hr;
	}

	KexLogInformationEvent(
		L"Served the Direct Manipulation stub class %s (CoCreateInstanceEx, "
		L"%lu of %lu interfaces).\r\n\r\nHRESULT: 0x%08lx",
		IsEqualIID(RefCLSID, &CLSID_DirectManipulationManager)
			? L"DirectManipulationManager"
			: L"DirectManipulationSharedManager",
		SuccessfulInterfaces,
		NumberOfInterfaces,
		*Result);

	return TRUE;
}

//
// Called from Ext_CoGetClassObject.
//

BOOLEAN DmanipTryServeGetClassObject(
	IN	REFCLSID				RefCLSID,
	IN	ULONG					ClassContext,
	IN	REFIID					RefIID,
	OUT	PPVOID					ClassObject,
	OUT	HRESULT					*Result)
{
	DMDMANIP_CLASSFACTORY *ClassFactory;
	LPOLESTR IidAsString;

	ASSERT (RefCLSID != NULL);
	ASSERT (RefIID != NULL);
	ASSERT (ClassObject != NULL);
	ASSERT (Result != NULL);

	if (!DmanipIsEnabled()) {
		return FALSE;
	}

	if (!IsEqualIID(RefCLSID, &CLSID_DirectManipulationManager) &&
		!IsEqualIID(RefCLSID, &CLSID_DirectManipulationSharedManager)) {

		return FALSE;
	}

	//
	// The CLSID is ours from this point on: fill the outputs.
	//

	*ClassObject = NULL;

	if (IsEqualIID(RefCLSID, &CLSID_DirectManipulationSharedManager)) {
		ClassFactory = &CDirectManipulationSharedManagerClassFactory;
	} else {
		ClassFactory = &CDirectManipulationManagerClassFactory;
	}

	if (IsEqualIID(RefIID, &IID_IUnknown) ||
		IsEqualIID(RefIID, &IID_IDmanipClassFactory)) {

		*ClassObject = ClassFactory;
		ClassFactory->lpVtbl->AddRef(ClassFactory);
		*Result = S_OK;
	} else {
		*Result = E_NOINTERFACE;
	}

	StringFromIID(RefIID, &IidAsString);

	KexLogInformationEvent(
		L"Served the Direct Manipulation stub class factory.\r\n\r\n"
		L"IID: %s\r\nHRESULT: 0x%08lx\r\nClassObject: 0x%p",
		IidAsString,
		*Result,
		*ClassObject);

	CoTaskMemFree(IidAsString);

	return TRUE;
}
