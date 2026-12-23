/*
 * dmanip-stub.dll  --  minimal Direct Manipulation COM stub
 *
 * Purpose: Zed's GPUI (crates/gpui_platform_windows/src/window.rs) creates a
 * DirectManipulationHandler for every window:
 *     DirectManipulationHandler::new(hwnd, scale_factor)
 *         .context("initializing Direct Manipulation")?
 * and its new() calls CoCreateInstance(CLSID_DirectManipulationManager, ...).
 * On Windows 7 that class does not exist (no directmanipulation.dll), the call
 * returns REGDB_E_CLASSNOTREG (0x80040154) and Zed dies with
 * "Zed failed to open a window: initializing Direct Manipulation".
 *
 * This DLL registers itself as that COM class and hands out inert objects.
 * Every method returns S_OK and does nothing, so Zed starts normally.
 * Precision-touchpad pan/zoom gestures are simply never delivered (they were
 * the only reason Zed uses Direct Manipulation); ordinary mouse-wheel
 * scrolling does not go through Direct Manipulation and still works.
 *
 * Vtable layouts and GUIDs verified against the Windows 10 SDK header
 * directmanipulation.h and the mingw-w64 directmanipulation.idl.
 * 64-bit only (matches Zed.exe).
 */

typedef int BOOL;
typedef unsigned int UINT;
typedef unsigned long DWORD;
typedef unsigned long ULONG;
typedef long LONG;
typedef long HRESULT;
typedef void *HWND;
typedef void *HANDLE;
typedef void *HINSTANCE;
typedef void *LPVOID;
typedef float FLOAT;

typedef struct _GUID {
    unsigned long  Data1;
    unsigned short Data2;
    unsigned short Data3;
    unsigned char  Data4[8];
} GUID;
typedef const GUID *REFIID;
typedef const GUID *REFCLSID;

typedef struct tagRECT { LONG left; LONG top; LONG right; LONG bottom; } RECT;

#define WINAPI __stdcall
#define TRUE  1
#define FALSE 0
#ifndef NULL
#define NULL ((void *)0)
#endif

#define S_OK                     ((HRESULT)0)
#define S_FALSE                  ((HRESULT)1)
#define E_NOINTERFACE            ((HRESULT)0x80004002L)
#define E_POINTER                ((HRESULT)0x80004003L)
#define CLASS_E_NOAGGREGATION    ((HRESULT)0x80040110L)
#define CLASS_E_CLASSNOTAVAILABLE ((HRESULT)0x80040111L)

/* DIRECTMANIPULATION_READY per Windows 10 SDK directmanipulation.h */
#define DM_STATUS_READY 5

/* ---- GUIDs (verified against Win10 SDK directmanipulation.h) ---- */

static const GUID c_IID_IUnknown = {
    0x00000000, 0x0000, 0x0000, {0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}
};
static const GUID c_IID_IClassFactory = {
    0x00000001, 0x0000, 0x0000, {0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}
};
static const GUID c_CLSID_DirectManipulationManager = {
    0x54e211b6, 0x3650, 0x4f75, {0x83,0x34,0xfa,0x35,0x95,0x98,0xe1,0xc5}
};
static const GUID c_CLSID_DirectManipulationSharedManager = {
    0x99793286, 0x77cc, 0x4b57, {0x96,0xdb,0x3b,0x35,0x4f,0x6f,0x9f,0xb5}
};
static const GUID c_IID_IDirectManipulationManager = {
    0xfbf5d3b4, 0x70c7, 0x4163, {0x93,0x22,0x5a,0x6f,0x66,0x0d,0x6f,0xbc}
};
static const GUID c_IID_IDirectManipulationManager2 = {
    0xfa1005e9, 0x3d16, 0x484c, {0xbf,0xc9,0x62,0xb6,0x1e,0x56,0xec,0x4e}
};
static const GUID c_IID_IDirectManipulationUpdateManager = {
    0xb0ae62fd, 0xbe34, 0x46e7, {0x9c,0xaa,0xd3,0x61,0xfa,0xcb,0xb9,0xcc}
};
static const GUID c_IID_IDirectManipulationViewport = {
    0x28b85a3d, 0x60a0, 0x48bd, {0x9b,0xa1,0x5c,0xe8,0xd9,0xea,0x3a,0x6d}
};
static const GUID c_IID_IDirectManipulationViewport2 = {
    0x923ccaac, 0x61e1, 0x4385, {0xb7,0x26,0x01,0x7a,0xf1,0x89,0x88,0x2a}
};

static BOOL guid_eq(const GUID *a, const GUID *b)
{
    int i;
    if (a->Data1 != b->Data1 || a->Data2 != b->Data2 || a->Data3 != b->Data3)
        return FALSE;
    for (i = 0; i < 8; i++)
        if (a->Data4[i] != b->Data4[i])
            return FALSE;
    return TRUE;
}

/* AddRef through the client object's vtable (slot index 1). */
typedef ULONG (WINAPI *PFN_AddRef)(void *self);
static void keep_alive(void *obj)
{
    void **vt;
    if (!obj)
        return;
    vt = *(void ***)obj;
    ((PFN_AddRef)vt[1])(obj);
}

/* ==================================================================== */
/* IDirectManipulationUpdateManager                                      */
/* ==================================================================== */

typedef struct {
    /* IUnknown */
    HRESULT (WINAPI *QueryInterface)(void *self, REFIID riid, void **ppv);
    ULONG   (WINAPI *AddRef)(void *self);
    ULONG   (WINAPI *Release)(void *self);
    /* IDirectManipulationUpdateManager */
    HRESULT (WINAPI *RegisterWaitHandleCallback)(void *self, HANDLE handle,
                                                 void *handler, DWORD *cookie);
    HRESULT (WINAPI *UnregisterWaitHandleCallback)(void *self, DWORD cookie);
    HRESULT (WINAPI *Update)(void *self, void *provider);
} UMVtbl;

typedef struct { const UMVtbl *vt; LONG ref; } UMObj;

static HRESULT WINAPI um_QueryInterface(void *self, REFIID riid, void **ppv)
{
    UMObj *o = (UMObj *)self;
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    if (guid_eq(riid, &c_IID_IUnknown) ||
        guid_eq(riid, &c_IID_IDirectManipulationUpdateManager)) {
        *ppv = o;
        o->ref++;
        return S_OK;
    }
    return E_NOINTERFACE;
}
static ULONG WINAPI um_AddRef(void *self) { return (ULONG)++((UMObj *)self)->ref; }
static ULONG WINAPI um_Release(void *self) { return (ULONG)--((UMObj *)self)->ref; }

static HRESULT WINAPI um_RegisterWaitHandleCallback(void *self, HANDLE h,
                                                     void *handler, DWORD *cookie)
{ (void)self; (void)h; (void)handler; if (cookie) *cookie = 1; return S_OK; }
static HRESULT WINAPI um_UnregisterWaitHandleCallback(void *self, DWORD cookie)
{ (void)self; (void)cookie; return S_OK; }
static HRESULT WINAPI um_Update(void *self, void *provider)
{ (void)self; (void)provider; return S_OK; }

static const UMVtbl c_um_vtbl = {
    um_QueryInterface, um_AddRef, um_Release,
    um_RegisterWaitHandleCallback,
    um_UnregisterWaitHandleCallback,
    um_Update
};
static UMObj g_update_manager = { &c_um_vtbl, 1 };

/* ==================================================================== */
/* IDirectManipulationViewport (vtable also serves Viewport2)            */
/* ==================================================================== */

typedef struct {
    /* IUnknown */
    HRESULT (WINAPI *QueryInterface)(void *self, REFIID riid, void **ppv);
    ULONG   (WINAPI *AddRef)(void *self);
    ULONG   (WINAPI *Release)(void *self);
    /* IDirectManipulationViewport */
    HRESULT (WINAPI *Enable)(void *self);
    HRESULT (WINAPI *Disable)(void *self);
    HRESULT (WINAPI *SetContact)(void *self, UINT id);
    HRESULT (WINAPI *ReleaseContact)(void *self, UINT id);
    HRESULT (WINAPI *ReleaseAllContacts)(void *self);
    HRESULT (WINAPI *GetStatus)(void *self, DWORD *status);
    HRESULT (WINAPI *GetTag)(void *self, REFIID riid, void **object, DWORD *id);
    HRESULT (WINAPI *SetTag)(void *self, void *object, DWORD id);
    HRESULT (WINAPI *GetViewportRect)(void *self, RECT *viewport);
    HRESULT (WINAPI *SetViewportRect)(void *self, const RECT *viewport);
    HRESULT (WINAPI *ZoomToRect)(void *self, FLOAT left, FLOAT top,
                                FLOAT right, FLOAT bottom, BOOL animate);
    HRESULT (WINAPI *SetViewportTransform)(void *self, const FLOAT *matrix, DWORD count);
    HRESULT (WINAPI *SyncDisplayTransform)(void *self, const FLOAT *matrix, DWORD count);
    HRESULT (WINAPI *GetPrimaryContent)(void *self, REFIID riid, void **object);
    HRESULT (WINAPI *AddContent)(void *self, void *content);
    HRESULT (WINAPI *RemoveContent)(void *self, void *content);
    HRESULT (WINAPI *SetViewportOptions)(void *self, DWORD options);
    HRESULT (WINAPI *AddConfiguration)(void *self, DWORD configuration);
    HRESULT (WINAPI *RemoveConfiguration)(void *self, DWORD configuration);
    HRESULT (WINAPI *ActivateConfiguration)(void *self, DWORD configuration);
    HRESULT (WINAPI *SetManualGesture)(void *self, DWORD configuration);
    HRESULT (WINAPI *SetChaining)(void *self, DWORD enabledTypes);
    HRESULT (WINAPI *AddEventHandler)(void *self, HWND window,
                                      void *eventHandler, DWORD *cookie);
    HRESULT (WINAPI *RemoveEventHandler)(void *self, DWORD cookie);
    HRESULT (WINAPI *SetInputMode)(void *self, DWORD mode);
    HRESULT (WINAPI *SetUpdateMode)(void *self, DWORD mode);
    HRESULT (WINAPI *Stop)(void *self);
    HRESULT (WINAPI *Abandon)(void *self);
    /* IDirectManipulationViewport2 */
    HRESULT (WINAPI *AddBehavior)(void *self, void *behavior, DWORD *cookie);
    HRESULT (WINAPI *RemoveBehavior)(void *self, DWORD cookie);
    HRESULT (WINAPI *RemoveAllBehaviors)(void *self);
} VPVtbl;

typedef struct { const VPVtbl *vt; LONG ref; } VPObj;

static HRESULT WINAPI vp_QueryInterface(void *self, REFIID riid, void **ppv)
{
    VPObj *o = (VPObj *)self;
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    if (guid_eq(riid, &c_IID_IUnknown) ||
        guid_eq(riid, &c_IID_IDirectManipulationViewport) ||
        guid_eq(riid, &c_IID_IDirectManipulationViewport2)) {
        *ppv = o;
        o->ref++;
        return S_OK;
    }
    return E_NOINTERFACE;
}
static ULONG WINAPI vp_AddRef(void *self) { return (ULONG)++((VPObj *)self)->ref; }
static ULONG WINAPI vp_Release(void *self) { return (ULONG)--((VPObj *)self)->ref; }

static HRESULT WINAPI vp_Enable(void *s) { (void)s; return S_OK; }
static HRESULT WINAPI vp_Disable(void *s) { (void)s; return S_OK; }
static HRESULT WINAPI vp_SetContact(void *s, UINT i) { (void)s; (void)i; return S_OK; }
static HRESULT WINAPI vp_ReleaseContact(void *s, UINT i) { (void)s; (void)i; return S_OK; }
static HRESULT WINAPI vp_ReleaseAllContacts(void *s) { (void)s; return S_OK; }

static HRESULT WINAPI vp_GetStatus(void *self, DWORD *status)
{
    (void)self;
    if (status)
        *status = DM_STATUS_READY;  /* "ready" -> Zed sees no active gesture */
    return S_OK;
}

static HRESULT WINAPI vp_GetTag(void *s, REFIID r, void **object, DWORD *id)
{ (void)s; (void)r; if (object) *object = NULL; if (id) *id = 0; return S_OK; }
static HRESULT WINAPI vp_SetTag(void *s, void *o, DWORD i)
{ (void)s; (void)o; (void)i; return S_OK; }
static HRESULT WINAPI vp_GetViewportRect(void *s, RECT *viewport)
{
    (void)s;
    if (viewport) {
        viewport->left = 0;  viewport->top = 0;
        viewport->right = 1000; viewport->bottom = 1000;
    }
    return S_OK;
}
static HRESULT WINAPI vp_SetViewportRect(void *s, const RECT *viewport)
{ (void)s; (void)viewport; return S_OK; }
static HRESULT WINAPI vp_ZoomToRect(void *s, FLOAT l, FLOAT t, FLOAT r, FLOAT b, BOOL a)
{ (void)s; (void)l; (void)t; (void)r; (void)b; (void)a; return S_OK; }
static HRESULT WINAPI vp_SetViewportTransform(void *s, const FLOAT *m, DWORD c)
{ (void)s; (void)m; (void)c; return S_OK; }
static HRESULT WINAPI vp_SyncDisplayTransform(void *s, const FLOAT *m, DWORD c)
{ (void)s; (void)m; (void)c; return S_OK; }
static HRESULT WINAPI vp_GetPrimaryContent(void *s, REFIID r, void **object)
{ (void)s; (void)r; if (object) *object = NULL; return E_NOINTERFACE; }
static HRESULT WINAPI vp_AddContent(void *s, void *c) { (void)s; (void)c; return S_OK; }
static HRESULT WINAPI vp_RemoveContent(void *s, void *c) { (void)s; (void)c; return S_OK; }
static HRESULT WINAPI vp_SetViewportOptions(void *s, DWORD o) { (void)s; (void)o; return S_OK; }
static HRESULT WINAPI vp_AddConfiguration(void *s, DWORD c) { (void)s; (void)c; return S_OK; }
static HRESULT WINAPI vp_RemoveConfiguration(void *s, DWORD c) { (void)s; (void)c; return S_OK; }
static HRESULT WINAPI vp_ActivateConfiguration(void *s, DWORD c) { (void)s; (void)c; return S_OK; }
static HRESULT WINAPI vp_SetManualGesture(void *s, DWORD c) { (void)s; (void)c; return S_OK; }
static HRESULT WINAPI vp_SetChaining(void *s, DWORD c) { (void)s; (void)c; return S_OK; }

/* Hold a reference to the client's event-handler object so it stays alive.
 * We never call into it: no gesture events will ever be delivered. */
#define DM_MAX_HANDLERS 64
static void *g_handlers[DM_MAX_HANDLERS];
static DWORD g_cookie_seq = 0;

static HRESULT WINAPI vp_AddEventHandler(void *self, HWND window,
                                        void *eventHandler, DWORD *cookie)
{
    (void)self; (void)window;
    if (!cookie)
        return E_POINTER;
    keep_alive(eventHandler);
    if (g_cookie_seq < DM_MAX_HANDLERS)
        g_handlers[g_cookie_seq] = eventHandler;
    g_cookie_seq++;
    *cookie = g_cookie_seq;
    return S_OK;
}
static HRESULT WINAPI vp_RemoveEventHandler(void *s, DWORD cookie)
{ (void)s; (void)cookie; return S_OK; }
static HRESULT WINAPI vp_SetInputMode(void *s, DWORD m) { (void)s; (void)m; return S_OK; }
static HRESULT WINAPI vp_SetUpdateMode(void *s, DWORD m) { (void)s; (void)m; return S_OK; }
static HRESULT WINAPI vp_Stop(void *s) { (void)s; return S_OK; }
static HRESULT WINAPI vp_Abandon(void *s) { (void)s; return S_OK; }
static HRESULT WINAPI vp_AddBehavior(void *s, void *b, DWORD *cookie)
{ (void)s; (void)b; if (cookie) *cookie = 0; return S_OK; }
static HRESULT WINAPI vp_RemoveBehavior(void *s, DWORD c) { (void)s; (void)c; return S_OK; }
static HRESULT WINAPI vp_RemoveAllBehaviors(void *s) { (void)s; return S_OK; }

static const VPVtbl c_vp_vtbl = {
    vp_QueryInterface, vp_AddRef, vp_Release,
    vp_Enable, vp_Disable, vp_SetContact, vp_ReleaseContact,
    vp_ReleaseAllContacts, vp_GetStatus, vp_GetTag, vp_SetTag,
    vp_GetViewportRect, vp_SetViewportRect, vp_ZoomToRect,
    vp_SetViewportTransform, vp_SyncDisplayTransform, vp_GetPrimaryContent,
    vp_AddContent, vp_RemoveContent, vp_SetViewportOptions,
    vp_AddConfiguration, vp_RemoveConfiguration, vp_ActivateConfiguration,
    vp_SetManualGesture, vp_SetChaining, vp_AddEventHandler,
    vp_RemoveEventHandler, vp_SetInputMode, vp_SetUpdateMode,
    vp_Stop, vp_Abandon,
    vp_AddBehavior, vp_RemoveBehavior, vp_RemoveAllBehaviors
};
static VPObj g_viewport = { &c_vp_vtbl, 1 };

/* ==================================================================== */
/* IDirectManipulationManager (vtable also serves Manager2)              */
/* ==================================================================== */

typedef struct {
    /* IUnknown */
    HRESULT (WINAPI *QueryInterface)(void *self, REFIID riid, void **ppv);
    ULONG   (WINAPI *AddRef)(void *self);
    ULONG   (WINAPI *Release)(void *self);
    /* IDirectManipulationManager */
    HRESULT (WINAPI *Activate)(void *self, HWND window);
    HRESULT (WINAPI *Deactivate)(void *self, HWND window);
    HRESULT (WINAPI *RegisterHitTestTarget)(void *self, HWND window,
                                            HWND hittest, DWORD type);
    HRESULT (WINAPI *ProcessInput)(void *self, const void *msg, BOOL *handled);
    HRESULT (WINAPI *GetUpdateManager)(void *self, REFIID riid, void **obj);
    HRESULT (WINAPI *CreateViewport)(void *self, void *frame, HWND window,
                                     REFIID riid, void **obj);
    HRESULT (WINAPI *CreateContent)(void *self, void *frame, REFCLSID clsid,
                                    REFIID riid, void **obj);
    /* IDirectManipulationManager2 */
    HRESULT (WINAPI *CreateBehavior)(void *self, REFCLSID clsid,
                                     REFIID riid, void **obj);
} MgrVtbl;

typedef struct { const MgrVtbl *vt; LONG ref; } MgrObj;

static HRESULT WINAPI mgr_QueryInterface(void *self, REFIID riid, void **ppv)
{
    MgrObj *o = (MgrObj *)self;
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    if (guid_eq(riid, &c_IID_IUnknown) ||
        guid_eq(riid, &c_IID_IDirectManipulationManager) ||
        guid_eq(riid, &c_IID_IDirectManipulationManager2)) {
        *ppv = o;
        o->ref++;
        return S_OK;
    }
    return E_NOINTERFACE;
}
static ULONG WINAPI mgr_AddRef(void *self) { return (ULONG)++((MgrObj *)self)->ref; }
static ULONG WINAPI mgr_Release(void *self) { return (ULONG)--((MgrObj *)self)->ref; }

static HRESULT WINAPI mgr_Activate(void *self, HWND w) { (void)self; (void)w; return S_OK; }
static HRESULT WINAPI mgr_Deactivate(void *self, HWND w) { (void)self; (void)w; return S_OK; }
static HRESULT WINAPI mgr_RegisterHitTestTarget(void *self, HWND w, HWND h, DWORD t)
{ (void)self; (void)w; (void)h; (void)t; return S_OK; }
static HRESULT WINAPI mgr_ProcessInput(void *self, const void *msg, BOOL *handled)
{
    (void)self; (void)msg;
    if (handled)
        *handled = FALSE;
    return S_OK;
}
static HRESULT WINAPI mgr_GetUpdateManager(void *self, REFIID riid, void **obj)
{
    (void)self;
    if (!obj)
        return E_POINTER;
    *obj = NULL;
    if (guid_eq(riid, &c_IID_IDirectManipulationUpdateManager) ||
        guid_eq(riid, &c_IID_IUnknown)) {
        g_update_manager.ref++;
        *obj = &g_update_manager;
        return S_OK;
    }
    return E_NOINTERFACE;
}
static HRESULT WINAPI mgr_CreateViewport(void *self, void *frame, HWND window,
                                          REFIID riid, void **obj)
{
    (void)self; (void)frame; (void)window;
    if (!obj)
        return E_POINTER;
    *obj = NULL;
    if (guid_eq(riid, &c_IID_IDirectManipulationViewport) ||
        guid_eq(riid, &c_IID_IDirectManipulationViewport2) ||
        guid_eq(riid, &c_IID_IUnknown)) {
        g_viewport.ref++;
        *obj = &g_viewport;
        return S_OK;
    }
    return E_NOINTERFACE;
}
static HRESULT WINAPI mgr_CreateContent(void *self, void *frame, REFCLSID clsid,
                                         REFIID riid, void **obj)
{
    (void)self; (void)frame; (void)clsid; (void)riid;
    if (obj)
        *obj = NULL;
    return E_NOINTERFACE;
}
static HRESULT WINAPI mgr_CreateBehavior(void *self, REFCLSID clsid,
                                         REFIID riid, void **obj)
{
    (void)self; (void)clsid; (void)riid;
    if (obj)
        *obj = NULL;
    return E_NOINTERFACE;
}

static const MgrVtbl c_mgr_vtbl = {
    mgr_QueryInterface, mgr_AddRef, mgr_Release,
    mgr_Activate, mgr_Deactivate, mgr_RegisterHitTestTarget, mgr_ProcessInput,
    mgr_GetUpdateManager, mgr_CreateViewport, mgr_CreateContent, mgr_CreateBehavior
};
static MgrObj g_manager = { &c_mgr_vtbl, 1 };

/* ==================================================================== */
/* IClassFactory                                                         */
/* ==================================================================== */

typedef struct {
    HRESULT (WINAPI *QueryInterface)(void *self, REFIID riid, void **ppv);
    ULONG   (WINAPI *AddRef)(void *self);
    ULONG   (WINAPI *Release)(void *self);
    HRESULT (WINAPI *CreateInstance)(void *self, void *outer,
                                      REFIID riid, void **ppobj);
    HRESULT (WINAPI *LockServer)(void *self, BOOL lock);
} FactoryVtbl;

typedef struct { const FactoryVtbl *vt; LONG ref; } FactoryObj;

static HRESULT WINAPI fct_QueryInterface(void *self, REFIID riid, void **ppv)
{
    FactoryObj *o = (FactoryObj *)self;
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    if (guid_eq(riid, &c_IID_IUnknown) || guid_eq(riid, &c_IID_IClassFactory)) {
        *ppv = o;
        o->ref++;
        return S_OK;
    }
    return E_NOINTERFACE;
}
static ULONG WINAPI fct_AddRef(void *self) { return (ULONG)++((FactoryObj *)self)->ref; }
static ULONG WINAPI fct_Release(void *self) { return (ULONG)--((FactoryObj *)self)->ref; }

static HRESULT WINAPI fct_CreateInstance(void *self, void *outer,
                                          REFIID riid, void **ppobj)
{
    (void)self;
    if (!ppobj)
        return E_POINTER;
    *ppobj = NULL;
    if (outer)
        return CLASS_E_NOAGGREGATION;
    if (guid_eq(riid, &c_IID_IUnknown) ||
        guid_eq(riid, &c_IID_IDirectManipulationManager) ||
        guid_eq(riid, &c_IID_IDirectManipulationManager2)) {
        g_manager.ref++;
        *ppobj = &g_manager;
        return S_OK;
    }
    return E_NOINTERFACE;
}
static HRESULT WINAPI fct_LockServer(void *self, BOOL lock)
{ (void)self; (void)lock; return S_OK; }

static const FactoryVtbl c_fct_vtbl = {
    fct_QueryInterface, fct_AddRef, fct_Release,
    fct_CreateInstance, fct_LockServer
};
static FactoryObj g_factory = { &c_fct_vtbl, 1 };

/* ==================================================================== */
/* DLL exports                                                           */
/* ==================================================================== */

__declspec(dllexport)
HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void **ppv)
{
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    if (guid_eq(rclsid, &c_CLSID_DirectManipulationManager) ||
        guid_eq(rclsid, &c_CLSID_DirectManipulationSharedManager)) {
        if (guid_eq(riid, &c_IID_IClassFactory) || guid_eq(riid, &c_IID_IUnknown)) {
            g_factory.ref++;
            *ppv = &g_factory;
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    return CLASS_E_CLASSNOTAVAILABLE;
}

__declspec(dllexport)
HRESULT WINAPI DllCanUnloadNow(void)
{
    return S_FALSE;  /* never unload; objects are process-lifetime statics */
}

BOOL WINAPI DllMainCRTStartup(HINSTANCE hinst, DWORD reason, LPVOID reserved)
{
    (void)hinst; (void)reason; (void)reserved;
    return TRUE;
}

/* ---- compile-time vtable size checks (catches any slot miscount) ---- */
typedef char chk_guid_size[(sizeof(GUID) == 16) ? 1 : -1];
typedef char chk_um_vtbl[(sizeof(UMVtbl) ==  6 * sizeof(void *)) ? 1 : -1];
typedef char chk_vp_vtbl[(sizeof(VPVtbl) == 34 * sizeof(void *)) ? 1 : -1];
typedef char chk_mgr_vtbl[(sizeof(MgrVtbl) == 11 * sizeof(void *)) ? 1 : -1];
typedef char chk_fct_vtbl[(sizeof(FactoryVtbl) ==  5 * sizeof(void *)) ? 1 : -1];
