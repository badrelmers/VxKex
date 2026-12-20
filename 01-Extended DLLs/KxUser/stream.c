///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     stream.c
//
// Abstract:
//
//     Implements the three Win32/WinRT interop exports which live in the
//     api-ms-win-shcore-stream-winrt apiset (hosted in windows.storage.dll
//     on Windows 8 and later):
//
//       CreateRandomAccessStreamOnFile
//       CreateRandomAccessStreamOverStream
//       CreateStreamOverRandomAccessStream
//
//     VxKex rewrites the apiset name to kxuser (see redirects.h). Windows 7
//     has none of these functions, so applications which statically import
//     any of them from the apiset fail to start with the error:
//
//       The procedure entry point CreateRandomAccessStreamOnFile could
//       not be located in the dynamic link library kxuser.
//
//     (reported with NoteCraft, whose print pipeline is built on the
//     winprint crate and the Rust "windows" crate's Win32_System_WinRT
//     feature).
//
//     The functions are implemented for real, on top of Win32 file handles
//     and OLE IStream objects:
//
//       - CreateRandomAccessStreamOnFile opens the file with CreateFileW
//         (FileAccessMode Read = GENERIC_READ, ReadWrite = read+write) and
//         returns an IRandomAccessStream.
//       - CreateRandomAccessStreamOverStream wraps the caller's OLE IStream.
//       - CreateStreamOverRandomAccessStream returns an IStream wrapper.
//         Streams which were produced by this module are unwrapped through
//         their backend (giving an independent file position). Foreign
//         IRandomAccessStream implementations cannot be driven
//         synchronously on Windows 7, so they are rejected with E_NOTIMPL.
//       - GetInputStreamAt / GetOutputStreamAt / CloneStream produce
//         streams with an independent file position: file backends are
//         re-opened by path, and IStream backends are cloned with
//         IStream::Clone. (Sharing the handle would share its file
//         pointer.)
//       - ReadAsync / WriteAsync / FlushAsync are completed synchronously:
//         the operations are returned in the Completed state, and a
//         Completed handler installed on an already completed operation
//         is invoked immediately, per the WinRT contract.
//       - The IBuffer which the caller passes to ReadAsync/WriteAsync is
//         accessed through the caller's own IMemoryBufferByteAccess
//         interface (by querying the object), and its Length is updated
//         through the caller's IBuffer interface.
//
//     The interface IIDs and vtable layouts used here were verified
//     against the bindings which the "windows" crate (generated from the
//     Windows OS metadata) compiles into its callers. In particular, the
//     IRandomAccessStream vtbl contains only its own methods; ReadAsync,
//     WriteAsync, FlushAsync and Close are reached through the
//     IInputStream, IOutputStream and IClosable interface pointers which
//     callers obtain with QueryInterface, exactly like the language
//     projections do.
//
//     Not implemented (documented here):
//
//       - GetRuntimeClassName returns E_NOTIMPL. Creating a real HSTRING
//         requires WindowsCreateString, which does not exist on Windows 7.
//       - The IAsyncOperationWithProgress-shaped objects returned by
//         ReadAsync/WriteAsync answer QueryInterface for IAsyncInfo (and
//         IUnknown/IInspectable), but not for the specific generic
//         instantiation GUIDs (they are computed GUIDs; callers receive
//         the operation pointer directly from the method, so no
//         QueryInterface with those GUIDs is known to happen).
//       - ReadAsync and WriteAsync can only fill the caller's IBuffer if
//         the buffer object answers a QueryInterface for
//         IMemoryBufferByteAccess (the documented interop path). Buffers
//         which do not are rejected with E_NOINTERFACE.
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
#include "kxuserp.h"

//
// The Windows 7 SDK does not have the WinRT headers, so the minimal set of
// types used here is declared locally.
//

#ifndef STDMETHODCALLTYPE
#define STDMETHODCALLTYPE __stdcall
#endif

typedef struct __HSTRING__ *HSTRING;

#define KXU_ASYNC_STATUS_STARTED                        0
#define KXU_ASYNC_STATUS_COMPLETED                      1
#define KXU_ASYNC_STATUS_CANCELED                       2
#define KXU_ASYNC_STATUS_ERROR                          3

//
// HRESULTs which do not exist in the Windows 7 SDK headers.
//

#define KXU_RO_E_CLOSED                                 ((HRESULT) 0x80000013)
#define KXU_E_ILLEGAL_METHOD_CALL                       ((HRESULT) 0x8000000E)

//
// WinRT foundational IIDs.
//

STATIC CONST GUID KxuIID_IUnknown = {
	0x00000000, 0x0000, 0x0000,
	{0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}
};

STATIC CONST GUID KxuIID_IInspectable = {
	0xAF86E2E0, 0xB12D, 0x4C6A,
	{0x9C, 0x5A, 0xD7, 0xAA, 0x65, 0x10, 0x1E, 0x90}
};

STATIC CONST GUID KxuIID_IAgileObject = {
	0x94EA2B94, 0xE9CC, 0x49E0,
	{0xC0, 0xFF, 0xEE, 0x64, 0xCA, 0x8F, 0x5B, 0x90}
};

//
// Windows.Foundation IIDs.
//

STATIC CONST GUID KxuIID_IAsyncAction = {
	0x5A648006, 0x843A, 0x4DA9,
	{0x86, 0x5B, 0x9D, 0x26, 0xE5, 0xDF, 0xAD, 0x7B}
};

STATIC CONST GUID KxuIID_IAsyncInfo = {
	0x00000036, 0x0000, 0x0000,
	{0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}
};

STATIC CONST GUID KxuIID_IClosable = {
	0x30D5A829, 0x7FA4, 0x4026,
	{0x83, 0xBB, 0xD7, 0x5B, 0xAE, 0x4E, 0xA9, 0x9E}
};

//
// Windows.Storage.Streams IIDs.
//

STATIC CONST GUID KxuIID_IBuffer = {
	0x905A0FE0, 0xBC53, 0x11DF,
	{0x8C, 0x49, 0x00, 0x1E, 0x4F, 0xC6, 0x86, 0xDA}
};

STATIC CONST GUID KxuIID_IInputStream = {
	0x905A0FE2, 0xBC53, 0x11DF,
	{0x8C, 0x49, 0x00, 0x1E, 0x4F, 0xC6, 0x86, 0xDA}
};

STATIC CONST GUID KxuIID_IOutputStream = {
	0x905A0FE6, 0xBC53, 0x11DF,
	{0x8C, 0x49, 0x00, 0x1E, 0x4F, 0xC6, 0x86, 0xDA}
};

STATIC CONST GUID KxuIID_IRandomAccessStream = {
	0x905A0FE1, 0xBC53, 0x11DF,
	{0x8C, 0x49, 0x00, 0x1E, 0x4F, 0xC6, 0x86, 0xDA}
};

//
// Win32/WinRT interop IIDs.
//

STATIC CONST GUID KxuIID_IMemoryBufferByteAccess = {
	0x5B0D3235, 0x4DBA, 0x4D44,
	{0x86, 0x5E, 0x8F, 0x1D, 0x0E, 0x4F, 0xD0, 0x4D}
};

//
// The classic OLE IStream IID (0000000C-0000-0000-C000-000000000046).
//

STATIC CONST GUID KxuIID_IStream = {
	0x0000000C, 0x0000, 0x0000,
	{0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}
};

///////////////////////////////////////////////////////////////////////////////
// Foreign objects, as seen by this module
///////////////////////////////////////////////////////////////////////////////

//
// The vtbl layout of the OLE IStream which the caller hands to
// CreateRandomAccessStreamOverStream (and which IStream::Clone hands back).
// Only the slots this module calls are typed; the rest keep the structure
// the size of the real vtable.
//

typedef struct _KXU_COMSTREAM_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *Read)(PVOID, PVOID, ULONG, PULONG);
	HRESULT (STDMETHODCALLTYPE *Write)(PVOID, CONST VOID *, ULONG, PULONG);
	HRESULT (STDMETHODCALLTYPE *Seek)(PVOID, LARGE_INTEGER, DWORD, PULARGE_INTEGER);
	HRESULT (STDMETHODCALLTYPE *SetSize)(PVOID, ULARGE_INTEGER);
	HRESULT (STDMETHODCALLTYPE *CopyTo)(PVOID, PVOID, ULARGE_INTEGER, PULARGE_INTEGER, PULARGE_INTEGER);
	HRESULT (STDMETHODCALLTYPE *Commit)(PVOID, DWORD);
	HRESULT (STDMETHODCALLTYPE *Revert)(PVOID);
	HRESULT (STDMETHODCALLTYPE *LockRegion)(PVOID, ULARGE_INTEGER, ULARGE_INTEGER, DWORD);
	HRESULT (STDMETHODCALLTYPE *UnlockRegion)(PVOID, ULARGE_INTEGER, ULARGE_INTEGER, DWORD);
	HRESULT (STDMETHODCALLTYPE *Stat)(PVOID, PVOID, DWORD);
	HRESULT (STDMETHODCALLTYPE *Clone)(PVOID, PVOID *);
} KXU_COMSTREAM_VTBL, *PKXU_COMSTREAM_VTBL;
typedef CONST KXU_COMSTREAM_VTBL *PCKXU_COMSTREAM_VTBL;

typedef struct _KXU_COMSTREAM {
	PCKXU_COMSTREAM_VTBL lpVtbl;
} KXU_COMSTREAM, *PKXU_COMSTREAM;

//
// The caller's IBuffer, as seen by this module. Slots 3 to 5 are the
// IInspectable methods which this module never calls.
//

typedef struct _KXU_IBUFFER_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	PVOID Reserved3;
	PVOID Reserved4;
	PVOID Reserved5;
	HRESULT (STDMETHODCALLTYPE *GetCapacity)(PVOID, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetLength)(PVOID, PULONG);
	HRESULT (STDMETHODCALLTYPE *SetLength)(PVOID, ULONG);
} KXU_IBUFFER_VTBL, *PKXU_IBUFFER_VTBL;
typedef CONST KXU_IBUFFER_VTBL *PCKXU_IBUFFER_VTBL;

typedef struct _KXU_IBUFFER {
	PCKXU_IBUFFER_VTBL lpVtbl;
} KXU_IBUFFER, *PKXU_IBUFFER;

//
// The caller's IMemoryBufferByteAccess, as seen by this module. The first
// out parameter of GetBuffer is the data pointer, the second one the
// capacity.
//

typedef struct _KXU_BYTEACCESS_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *GetBuffer)(PVOID, PBYTE *, PULONG);
} KXU_BYTEACCESS_VTBL, *PKXU_BYTEACCESS_VTBL;

typedef struct _KXU_BYTEACCESS {
	CONST KXU_BYTEACCESS_VTBL *lpVtbl;
} KXU_BYTEACCESS, *PKXU_BYTEACCESS;

//
// The Completed handler delegate of an async operation or action, which we
// call but never implement. Invoke receives the operation and the status.
//

typedef struct _KXU_COMPLETED_HANDLER_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *Invoke)(PVOID, PVOID, ULONG);
} KXU_COMPLETED_HANDLER_VTBL, *PKXU_COMPLETED_HANDLER_VTBL;

typedef struct _KXU_COMPLETED_HANDLER {
	PKXU_COMPLETED_HANDLER_VTBL lpVtbl;
} KXU_COMPLETED_HANDLER, *PKXU_COMPLETED_HANDLER;

///////////////////////////////////////////////////////////////////////////////
// Object types
///////////////////////////////////////////////////////////////////////////////

//
// The shared backend: a Win32 file handle or an OLE IStream.
//

typedef enum _KXU_BACKEND_TYPE {
	KxuBackendTypeFile = 1,
	KxuBackendTypeComStream = 2
} KXU_BACKEND_TYPE;

typedef struct _KXU_BACKEND {
	volatile LONG RefCount;
	KXU_BACKEND_TYPE Type;

	union {
		HANDLE File;
		PKXU_COMSTREAM ComStream;
	} u;

	//
	// For file backends: a copy of the path and the access mode, so that
	// GetInputStreamAt, CloneStream and IStream::Clone can produce streams
	// with an independent file position by re-opening the file.
	//

	PWSTR FilePath;
	ULONG AccessMode;       // 0 = read only, 1 = read/write
} KXU_BACKEND, *PKXU_BACKEND;

//
// The IRandomAccessStream object. ReadAsync, WriteAsync and FlushAsync live
// on the IInputStream/IOutputStream views and Close lives on the IClosable
// view, which callers reach through QueryInterface - exactly like the
// language projections do.
//

typedef struct _KXU_STREAM KXU_STREAM, *PKXU_STREAM;
typedef struct _KXU_INPUTVIEW KXU_INPUTVIEW, *PKXU_INPUTVIEW;
typedef struct _KXU_OUTPUTVIEW KXU_OUTPUTVIEW, *PKXU_OUTPUTVIEW;
typedef struct _KXU_CLOSABLEVIEW KXU_CLOSABLEVIEW, *PKXU_CLOSABLEVIEW;

typedef struct _KXU_RAS_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PKXU_STREAM, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PKXU_STREAM);
	ULONG (STDMETHODCALLTYPE *Release)(PKXU_STREAM);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXU_STREAM, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXU_STREAM, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXU_STREAM, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetSize)(PKXU_STREAM, PULONGLONG);
	HRESULT (STDMETHODCALLTYPE *SetSize)(PKXU_STREAM, ULONGLONG);
	HRESULT (STDMETHODCALLTYPE *GetInputStreamAt)(PKXU_STREAM, ULONGLONG, PPVOID);
	HRESULT (STDMETHODCALLTYPE *GetOutputStreamAt)(PKXU_STREAM, ULONGLONG, PPVOID);
	HRESULT (STDMETHODCALLTYPE *GetPosition)(PKXU_STREAM, PULONGLONG);
	HRESULT (STDMETHODCALLTYPE *Seek)(PKXU_STREAM, ULONGLONG);
	HRESULT (STDMETHODCALLTYPE *CloneStream)(PKXU_STREAM, PPVOID);
	HRESULT (STDMETHODCALLTYPE *GetCanRead)(PKXU_STREAM, PBOOLEAN);
	HRESULT (STDMETHODCALLTYPE *GetCanWrite)(PKXU_STREAM, PBOOLEAN);
} KXU_RAS_VTBL, *PKXU_RAS_VTBL;
typedef CONST KXU_RAS_VTBL *PCKXU_RAS_VTBL;

//
// The IInputStream view (IInspectable + ReadAsync).
//

typedef struct _KXU_INPUTVIEW_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXU_STREAM, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXU_STREAM, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXU_STREAM, PULONG);
	HRESULT (STDMETHODCALLTYPE *ReadAsync)(PKXU_INPUTVIEW, PVOID, ULONG, ULONG, PPVOID);
} KXU_INPUTVIEW_VTBL, *PKXU_INPUTVIEW_VTBL;
typedef CONST KXU_INPUTVIEW_VTBL *PCKXU_INPUTVIEW_VTBL;

typedef struct _KXU_INPUTVIEW {
	PCKXU_INPUTVIEW_VTBL lpVtbl;
} KXU_INPUTVIEW;

//
// The IOutputStream view (IInspectable + WriteAsync + FlushAsync).
//

typedef struct _KXU_OUTPUTVIEW_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXU_STREAM, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXU_STREAM, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXU_STREAM, PULONG);
	HRESULT (STDMETHODCALLTYPE *WriteAsync)(PKXU_OUTPUTVIEW, PVOID, PPVOID);
	HRESULT (STDMETHODCALLTYPE *FlushAsync)(PKXU_OUTPUTVIEW, PPVOID);
} KXU_OUTPUTVIEW_VTBL, *PKXU_OUTPUTVIEW_VTBL;
typedef CONST KXU_OUTPUTVIEW_VTBL *PCKXU_OUTPUTVIEW_VTBL;

typedef struct _KXU_OUTPUTVIEW {
	PCKXU_OUTPUTVIEW_VTBL lpVtbl;
} KXU_OUTPUTVIEW;

//
// The IClosable view (IInspectable + Close).
//

typedef struct _KXU_CLOSABLEVIEW_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXU_STREAM, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXU_STREAM, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXU_STREAM, PULONG);
	HRESULT (STDMETHODCALLTYPE *Close)(PKXU_CLOSABLEVIEW);
} KXU_CLOSABLEVIEW_VTBL, *PKXU_CLOSABLEVIEW_VTBL;
typedef CONST KXU_CLOSABLEVIEW_VTBL *PCKXU_CLOSABLEVIEW_VTBL;

typedef struct _KXU_CLOSABLEVIEW {
	PCKXU_CLOSABLEVIEW_VTBL lpVtbl;
} KXU_CLOSABLEVIEW;

typedef struct _KXU_STREAM {
	PCKXU_RAS_VTBL lpVtbl;
	volatile LONG RefCount;

	//
	// NULL once the stream has been closed.
	//

	PKXU_BACKEND Backend;

	KXU_INPUTVIEW InputView;
	KXU_OUTPUTVIEW OutputView;
	KXU_CLOSABLEVIEW ClosableView;
} KXU_STREAM;

//
// The completed operation returned by ReadAsync and WriteAsync. The vtbl
// shape is the IAsyncOperationWithProgress shape (put_Progress,
// get_Progress, put_Completed, get_Completed, GetResults); the generic
// instantiation GUID is not answered (see the file header).
//

typedef enum _KXU_ASYNCOP_RESULT_KIND {
	KxuAsyncResultBuffer = 1,
	KxuAsyncResultUInt32 = 2
} KXU_ASYNCOP_RESULT_KIND;

typedef struct _KXU_ASYNCOP KXU_ASYNCOP, *PKXU_ASYNCOP;

typedef struct _KXU_ASYNCOP_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PKXU_ASYNCOP, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PKXU_ASYNCOP);
	ULONG (STDMETHODCALLTYPE *Release)(PKXU_ASYNCOP);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXU_ASYNCOP, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXU_ASYNCOP, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXU_ASYNCOP, PULONG);
	HRESULT (STDMETHODCALLTYPE *SetProgress)(PKXU_ASYNCOP, PVOID);
	HRESULT (STDMETHODCALLTYPE *GetProgress)(PKXU_ASYNCOP, PPVOID);
	HRESULT (STDMETHODCALLTYPE *SetCompleted)(PKXU_ASYNCOP, PVOID);
	HRESULT (STDMETHODCALLTYPE *GetCompleted)(PKXU_ASYNCOP, PPVOID);
	HRESULT (STDMETHODCALLTYPE *GetResults)(PKXU_ASYNCOP, PVOID);
} KXU_ASYNCOP_VTBL, *PKXU_ASYNCOP_VTBL;
typedef CONST KXU_ASYNCOP_VTBL *PCKXU_ASYNCOP_VTBL;

//
// The IAsyncInfo view of the operation (IInspectable + Id, Status,
// ErrorCode, Cancel, Close).
//

typedef struct _KXU_ASYNCINFOVIEW_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXU_ASYNCOP, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXU_ASYNCOP, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXU_ASYNCOP, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetId)(PKXU_ASYNCOP, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetStatus)(PKXU_ASYNCOP, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetErrorCode)(PKXU_ASYNCOP, HRESULT *);
	HRESULT (STDMETHODCALLTYPE *Cancel)(PKXU_ASYNCOP);
	HRESULT (STDMETHODCALLTYPE *Close)(PKXU_ASYNCOP);
} KXU_ASYNCINFOVIEW_VTBL, *PKXU_ASYNCINFOVIEW_VTBL;
typedef CONST KXU_ASYNCINFOVIEW_VTBL *PCKXU_ASYNCINFOVIEW_VTBL;

typedef struct _KXU_ASYNCINFOVIEW {
	PCKXU_ASYNCINFOVIEW_VTBL lpVtbl;
} KXU_ASYNCINFOVIEW, *PKXU_ASYNCINFOVIEW;

typedef struct _KXU_ASYNCOP {
	PCKXU_ASYNCOP_VTBL lpVtbl;
	volatile LONG RefCount;

	KXU_ASYNCOP_RESULT_KIND ResultKind;
	PKXU_IBUFFER ResultBuffer;      // the caller's buffer (kind == Buffer)
	ULONG ResultUInt32;             // bytes written (kind == UInt32)
	HRESULT ErrorCode;

	volatile PVOID CompletedHandler;
	KXU_ASYNCINFOVIEW InfoView;
} KXU_ASYNCOP;

//
// The completed IAsyncAction returned by FlushAsync.
//

typedef struct _KXU_ASYNCACTION KXU_ASYNCACTION, *PKXU_ASYNCACTION;

typedef struct _KXU_ASYNCACTION_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PKXU_ASYNCACTION, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PKXU_ASYNCACTION);
	ULONG (STDMETHODCALLTYPE *Release)(PKXU_ASYNCACTION);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXU_ASYNCACTION, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXU_ASYNCACTION, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXU_ASYNCACTION, PULONG);
	HRESULT (STDMETHODCALLTYPE *SetCompleted)(PKXU_ASYNCACTION, PVOID);
	HRESULT (STDMETHODCALLTYPE *GetCompleted)(PKXU_ASYNCACTION, PPVOID);
	HRESULT (STDMETHODCALLTYPE *GetResults)(PKXU_ASYNCACTION);
} KXU_ASYNCACTION_VTBL, *PKXU_ASYNCACTION_VTBL;
typedef CONST KXU_ASYNCACTION_VTBL *PCKXU_ASYNCACTION_VTBL;

typedef struct _KXU_ACTIONINFOVIEW_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PVOID, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PVOID);
	ULONG (STDMETHODCALLTYPE *Release)(PVOID);
	HRESULT (STDMETHODCALLTYPE *GetIids)(PKXU_ASYNCACTION, PULONG, IID **);
	HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(PKXU_ASYNCACTION, HSTRING *);
	HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(PKXU_ASYNCACTION, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetId)(PKXU_ASYNCACTION, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetStatus)(PKXU_ASYNCACTION, PULONG);
	HRESULT (STDMETHODCALLTYPE *GetErrorCode)(PKXU_ASYNCACTION, HRESULT *);
	HRESULT (STDMETHODCALLTYPE *Cancel)(PKXU_ASYNCACTION);
	HRESULT (STDMETHODCALLTYPE *Close)(PKXU_ASYNCACTION);
} KXU_ACTIONINFOVIEW_VTBL, *PKXU_ACTIONINFOVIEW_VTBL;
typedef CONST KXU_ACTIONINFOVIEW_VTBL *PCKXU_ACTIONINFOVIEW_VTBL;

typedef struct _KXU_ACTIONINFOVIEW {
	PCKXU_ACTIONINFOVIEW_VTBL lpVtbl;
} KXU_ACTIONINFOVIEW, *PKXU_ACTIONINFOVIEW;

typedef struct _KXU_ASYNCACTION {
	PCKXU_ASYNCACTION_VTBL lpVtbl;
	volatile LONG RefCount;
	HRESULT ErrorCode;
	volatile PVOID CompletedHandler;
	KXU_ACTIONINFOVIEW InfoView;
} KXU_ASYNCACTION;

//
// The OLE IStream object returned by CreateStreamOverRandomAccessStream.
//

typedef struct _KXU_ISTREAM KXU_ISTREAM, *PKXU_ISTREAM;

typedef struct _KXU_ISTREAM_VTBL {
	HRESULT (STDMETHODCALLTYPE *QueryInterface)(PKXU_ISTREAM, REFIID, PPVOID);
	ULONG (STDMETHODCALLTYPE *AddRef)(PKXU_ISTREAM);
	ULONG (STDMETHODCALLTYPE *Release)(PKXU_ISTREAM);
	HRESULT (STDMETHODCALLTYPE *Read)(PKXU_ISTREAM, PVOID, ULONG, PULONG);
	HRESULT (STDMETHODCALLTYPE *Write)(PKXU_ISTREAM, CONST VOID *, ULONG, PULONG);
	HRESULT (STDMETHODCALLTYPE *Seek)(PKXU_ISTREAM, LARGE_INTEGER, DWORD, PULARGE_INTEGER);
	HRESULT (STDMETHODCALLTYPE *SetSize)(PKXU_ISTREAM, ULARGE_INTEGER);
	HRESULT (STDMETHODCALLTYPE *CopyTo)(PKXU_ISTREAM, PVOID, ULARGE_INTEGER, PULARGE_INTEGER, PULARGE_INTEGER);
	HRESULT (STDMETHODCALLTYPE *Commit)(PKXU_ISTREAM, DWORD);
	HRESULT (STDMETHODCALLTYPE *Revert)(PKXU_ISTREAM);
	HRESULT (STDMETHODCALLTYPE *LockRegion)(PKXU_ISTREAM, ULARGE_INTEGER, ULARGE_INTEGER, DWORD);
	HRESULT (STDMETHODCALLTYPE *UnlockRegion)(PKXU_ISTREAM, ULARGE_INTEGER, ULARGE_INTEGER, DWORD);
	HRESULT (STDMETHODCALLTYPE *Stat)(PKXU_ISTREAM, PVOID, DWORD);
	HRESULT (STDMETHODCALLTYPE *Clone)(PKXU_ISTREAM, PVOID *);
} KXU_ISTREAM_VTBL, *PKXU_ISTREAM_VTBL;
typedef CONST KXU_ISTREAM_VTBL *PCKXU_ISTREAM_VTBL;

//
// STATSTG, as filled by IStream::Stat. The layout matches the OLE one.
//

typedef struct _KXU_STATSTG {
	PWSTR pwstrName;
	ULONG Type;
	ULARGE_INTEGER cbSize;
	FILETIME mtime;
	FILETIME ctime;
	FILETIME atime;
	ULONG grfMode;
	ULONG grfLocksSupported;
	GUID clsid;
	ULONG grfStateBits;
	ULONG Reserved;
} KXU_STATSTG, *PKXU_STATSTG;

#define KXU_STGTY_STREAM                                        2
#define KXU_STGM_READ                                           0x00000000
#define KXU_STGM_READWRITE                                      0x00000002

typedef struct _KXU_ISTREAM {
	PCKXU_ISTREAM_VTBL lpVtbl;
	volatile LONG RefCount;

	//
	// NULL once the stream has been closed.
	//

	PKXU_BACKEND Backend;
} KXU_ISTREAM;

///////////////////////////////////////////////////////////////////////////////
// Prototypes
///////////////////////////////////////////////////////////////////////////////

//
// Backend.
//

STATIC PKXU_BACKEND KxuBackendAddRef(
	IN      PKXU_BACKEND    Backend);

STATIC PKXU_BACKEND KxuBackendRelease(
	IN      PKXU_BACKEND    Backend);

STATIC HRESULT KxuBackendCreateForFile(
	IN      PCWSTR                  FilePath,
	IN      ULONG                   AccessMode,
	OUT     PKXU_BACKEND    *OutBackend);

STATIC HRESULT KxuBackendCreateForStream(
	IN      PVOID                   ComStream,
	OUT     PKXU_BACKEND    *OutBackend);

STATIC HRESULT KxuBackendClone(
	IN      PKXU_BACKEND    Backend,
	OUT     PKXU_BACKEND    *OutBackend);

STATIC HRESULT KxuBackendRead(
	IN      PKXU_BACKEND    Backend,
	OUT     PVOID                   Buffer,
	IN      ULONG                   Count,
	OUT     PULONG          ActualRead);

STATIC HRESULT KxuBackendWrite(
	IN      PKXU_BACKEND    Backend,
	IN      CONST VOID              *Buffer,
	IN      ULONG                   Count,
	OUT     PULONG          ActualWrite);

STATIC HRESULT KxuBackendSeek(
	IN      PKXU_BACKEND    Backend,
	IN      ULONGLONG               Position);

STATIC HRESULT KxuBackendGetPosition(
	IN      PKXU_BACKEND    Backend,
	OUT     PULONGLONG              Position);

STATIC HRESULT KxuBackendGetSize(
	IN      PKXU_BACKEND    Backend,
	OUT     PULONGLONG              Size);

STATIC HRESULT KxuBackendSetSize(
	IN      PKXU_BACKEND    Backend,
	IN      ULONGLONG               Size);

STATIC HRESULT KxuBackendFlush(
	IN      PKXU_BACKEND    Backend);

//
// The IRandomAccessStream object and its views.
//

STATIC ULONG STDMETHODCALLTYPE StreamAddRef(
	IN      PKXU_STREAM             Stream);

STATIC ULONG STDMETHODCALLTYPE StreamRelease(
	IN      PKXU_STREAM             Stream);

STATIC HRESULT STDMETHODCALLTYPE StreamQueryInterface(
	IN      PKXU_STREAM             Stream,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object);

STATIC HRESULT STDMETHODCALLTYPE StreamGetIids(
	IN      PKXU_STREAM             Stream,
	OUT     PULONG                  NumberOfIids,
	OUT     IID                     **Iids);

STATIC HRESULT STDMETHODCALLTYPE StreamGetRuntimeClassName(
	IN      PKXU_STREAM             Stream,
	OUT     HSTRING                 *ClassName);

STATIC HRESULT STDMETHODCALLTYPE StreamGetTrustLevel(
	IN      PKXU_STREAM             Stream,
	OUT     PULONG                  TrustLevel);

STATIC HRESULT STDMETHODCALLTYPE StreamGetSize(
	IN      PKXU_STREAM             Stream,
	OUT     PULONGLONG              Size);

STATIC HRESULT STDMETHODCALLTYPE StreamSetSize(
	IN      PKXU_STREAM             Stream,
	IN      ULONGLONG               Size);

STATIC HRESULT STDMETHODCALLTYPE StreamGetInputStreamAt(
	IN      PKXU_STREAM             Stream,
	IN      ULONGLONG               Position,
	OUT     PPVOID                  InputStream);

STATIC HRESULT STDMETHODCALLTYPE StreamGetOutputStreamAt(
	IN      PKXU_STREAM             Stream,
	IN      ULONGLONG               Position,
	OUT     PPVOID                  OutputStream);

STATIC HRESULT STDMETHODCALLTYPE StreamGetPosition(
	IN      PKXU_STREAM             Stream,
	OUT     PULONGLONG              Position);

STATIC HRESULT STDMETHODCALLTYPE StreamSeek(
	IN      PKXU_STREAM             Stream,
	IN      ULONGLONG               Position);

STATIC HRESULT STDMETHODCALLTYPE StreamCloneStream(
	IN      PKXU_STREAM             Stream,
	OUT     PPVOID                  ClonedStream);

STATIC HRESULT STDMETHODCALLTYPE StreamGetCanRead(
	IN      PKXU_STREAM             Stream,
	OUT     PBOOLEAN                CanRead);

STATIC HRESULT STDMETHODCALLTYPE StreamGetCanWrite(
	IN      PKXU_STREAM             Stream,
	OUT     PBOOLEAN                CanWrite);

STATIC HRESULT KxuStreamCreate(
	IN      PKXU_BACKEND    Backend,
	OUT     PKXU_STREAM     *OutStream);

//
// IInputStream view.
//

STATIC ULONG STDMETHODCALLTYPE InputViewAddRef(
	IN      PVOID                   This);

STATIC ULONG STDMETHODCALLTYPE InputViewRelease(
	IN      PVOID                   This);

STATIC HRESULT STDMETHODCALLTYPE InputViewQueryInterface(
	IN      PVOID                   This,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object);

STATIC HRESULT STDMETHODCALLTYPE InputViewReadAsync(
	IN      PKXU_INPUTVIEW          This,
	IN      PVOID                   Buffer,
	IN      ULONG                   Count,
	IN      ULONG                   Options,
	OUT     PPVOID                  Operation);

//
// IOutputStream view.
//

STATIC ULONG STDMETHODCALLTYPE OutputViewAddRef(
	IN      PVOID                   This);

STATIC ULONG STDMETHODCALLTYPE OutputViewRelease(
	IN      PVOID                   This);

STATIC HRESULT STDMETHODCALLTYPE OutputViewQueryInterface(
	IN      PVOID                   This,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object);

STATIC HRESULT STDMETHODCALLTYPE OutputViewWriteAsync(
	IN      PKXU_OUTPUTVIEW This,
	IN      PVOID                   Buffer,
	OUT     PPVOID                  Operation);

STATIC HRESULT STDMETHODCALLTYPE OutputViewFlushAsync(
	IN      PKXU_OUTPUTVIEW This,
	OUT     PPVOID                  Action);

//
// IClosable view.
//

STATIC ULONG STDMETHODCALLTYPE ClosableViewAddRef(
	IN      PVOID                   This);

STATIC ULONG STDMETHODCALLTYPE ClosableViewRelease(
	IN      PVOID                   This);

STATIC HRESULT STDMETHODCALLTYPE ClosableViewQueryInterface(
	IN      PVOID                   This,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object);

STATIC HRESULT STDMETHODCALLTYPE ClosableViewClose(
	IN      PKXU_CLOSABLEVIEW       This);

//
// The completed operations.
//

STATIC ULONG STDMETHODCALLTYPE AsyncOpAddRef(
	IN      PKXU_ASYNCOP            Operation);

STATIC ULONG STDMETHODCALLTYPE AsyncOpRelease(
	IN      PKXU_ASYNCOP            Operation);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpQueryInterface(
	IN      PKXU_ASYNCOP            Operation,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpGetIids(
	IN      PKXU_ASYNCOP            Operation,
	OUT     PULONG                  NumberOfIids,
	OUT     IID                     **Iids);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpGetRuntimeClassName(
	IN      PKXU_ASYNCOP            Operation,
	OUT     HSTRING                 *ClassName);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpGetTrustLevel(
	IN      PKXU_ASYNCOP            Operation,
	OUT     PULONG                  TrustLevel);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpSetProgress(
	IN      PKXU_ASYNCOP            Operation,
	IN      PVOID                   Handler);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpGetProgress(
	IN      PKXU_ASYNCOP            Operation,
	OUT     PPVOID                  Handler);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpSetCompleted(
	IN      PKXU_ASYNCOP            Operation,
	IN      PVOID                   Handler);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpGetCompleted(
	IN      PKXU_ASYNCOP            Operation,
	OUT     PPVOID                  Handler);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpGetResults(
	IN      PKXU_ASYNCOP            Operation,
	OUT     PVOID                   Results);

STATIC HRESULT KxuAsyncOpCreate(
	IN      KXU_ASYNCOP_RESULT_KIND ResultKind,
	IN      PKXU_IBUFFER            ResultBuffer,
	IN      ULONG                   ResultUInt32,
	IN      HRESULT         ErrorCode,
	OUT     PKXU_ASYNCOP    *OutOperation);

//
// The IAsyncInfo view of the operation.
//

STATIC ULONG STDMETHODCALLTYPE AsyncOpInfoViewAddRef(
	IN      PVOID                   This);

STATIC ULONG STDMETHODCALLTYPE AsyncOpInfoViewRelease(
	IN      PVOID                   This);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpInfoViewQueryInterface(
	IN      PVOID                   This,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpInfoViewGetId(
	IN      PVOID                   This,
	OUT     PULONG                  Id);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpInfoViewGetStatus(
	IN      PVOID                   This,
	OUT     PULONG                  Status);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpInfoViewGetErrorCode(
	IN      PVOID                   This,
	OUT     HRESULT                 *ErrorCode);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpInfoViewCancel(
	IN      PVOID                   This);

STATIC HRESULT STDMETHODCALLTYPE AsyncOpInfoViewClose(
	IN      PVOID                   This);

//
// The completed IAsyncAction.
//

STATIC ULONG STDMETHODCALLTYPE AsyncActionAddRef(
	IN      PKXU_ASYNCACTION        Action);

STATIC ULONG STDMETHODCALLTYPE AsyncActionRelease(
	IN      PKXU_ASYNCACTION        Action);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionQueryInterface(
	IN      PKXU_ASYNCACTION        Action,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetIids(
	IN      PKXU_ASYNCACTION        Action,
	OUT     PULONG                  NumberOfIids,
	OUT     IID                     **Iids);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetRuntimeClassName(
	IN      PKXU_ASYNCACTION        Action,
	OUT     HSTRING                 *ClassName);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetTrustLevel(
	IN      PKXU_ASYNCACTION        Action,
	OUT     PULONG                  TrustLevel);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionSetCompleted(
	IN      PKXU_ASYNCACTION        Action,
	IN      PVOID                   Handler);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetCompleted(
	IN      PKXU_ASYNCACTION        Action,
	OUT     PPVOID                  Handler);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetResults(
	IN      PKXU_ASYNCACTION        Action);

STATIC HRESULT KxuAsyncActionCreate(
	IN      HRESULT         ErrorCode,
	OUT     PKXU_ASYNCACTION        *OutAction);

//
// The IAsyncInfo view of the action.
//

STATIC ULONG STDMETHODCALLTYPE AsyncActionInfoViewAddRef(
	IN      PVOID                   This);

STATIC ULONG STDMETHODCALLTYPE AsyncActionInfoViewRelease(
	IN      PVOID                   This);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionInfoViewQueryInterface(
	IN      PVOID                   This,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionInfoViewGetId(
	IN      PVOID                   This,
	OUT     PULONG                  Id);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionInfoViewGetStatus(
	IN      PVOID                   This,
	OUT     PULONG                  Status);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionInfoViewGetErrorCode(
	IN      PVOID                   This,
	OUT     HRESULT                 *ErrorCode);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionInfoViewCancel(
	IN      PVOID                   This);

STATIC HRESULT STDMETHODCALLTYPE AsyncActionInfoViewClose(
	IN      PVOID                   This);

//
// The OLE IStream object.
//

STATIC ULONG STDMETHODCALLTYPE ComStreamAddRef(
	IN      PKXU_ISTREAM            ComStream);

STATIC ULONG STDMETHODCALLTYPE ComStreamRelease(
	IN      PKXU_ISTREAM            ComStream);

STATIC HRESULT STDMETHODCALLTYPE ComStreamQueryInterface(
	IN      PKXU_ISTREAM            ComStream,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object);

STATIC HRESULT STDMETHODCALLTYPE ComStreamRead(
	IN      PKXU_ISTREAM            ComStream,
	OUT     PVOID                   Buffer,
	IN      ULONG                   Count,
	OUT     PULONG                  ActualRead);

STATIC HRESULT STDMETHODCALLTYPE ComStreamWrite(
	IN      PKXU_ISTREAM            ComStream,
	IN      CONST VOID              *Buffer,
	IN      ULONG                   Count,
	OUT     PULONG                  ActualWrite);

STATIC HRESULT STDMETHODCALLTYPE ComStreamSeek(
	IN      PKXU_ISTREAM            ComStream,
	IN      LARGE_INTEGER           Move,
	IN      DWORD                   Origin,
	OUT     PULARGE_INTEGER         NewPosition);

STATIC HRESULT STDMETHODCALLTYPE ComStreamSetSize(
	IN      PKXU_ISTREAM            ComStream,
	IN      ULARGE_INTEGER          NewSize);

STATIC HRESULT STDMETHODCALLTYPE ComStreamCopyTo(
	IN      PKXU_ISTREAM            ComStream,
	IN      PVOID                   TargetStream,
	IN      ULARGE_INTEGER          Count,
	OUT     PULARGE_INTEGER         ActualRead,
	OUT     PULARGE_INTEGER         ActualWritten);

STATIC HRESULT STDMETHODCALLTYPE ComStreamCommit(
	IN      PKXU_ISTREAM            ComStream,
	IN      DWORD                   CommitFlags);

STATIC HRESULT STDMETHODCALLTYPE ComStreamRevert(
	IN      PKXU_ISTREAM            ComStream);

STATIC HRESULT STDMETHODCALLTYPE ComStreamLockRegion(
	IN      PKXU_ISTREAM            ComStream,
	IN      ULARGE_INTEGER          Offset,
	IN      ULARGE_INTEGER          Count,
	IN      DWORD                   LockType);

STATIC HRESULT STDMETHODCALLTYPE ComStreamUnlockRegion(
	IN      PKXU_ISTREAM            ComStream,
	IN      ULARGE_INTEGER          Offset,
	IN      ULARGE_INTEGER          Count,
	IN      DWORD                   LockType);

STATIC HRESULT STDMETHODCALLTYPE ComStreamStat(
	IN      PKXU_ISTREAM            ComStream,
	OUT     PVOID                   Statistics,
	IN      DWORD                   StatFlags);

STATIC HRESULT STDMETHODCALLTYPE ComStreamClone(
	IN      PKXU_ISTREAM            ComStream,
	OUT     PVOID                   *ClonedStream);

STATIC HRESULT KxuComStreamCreate(
	IN      PKXU_BACKEND    Backend,
	OUT     PKXU_ISTREAM    *OutComStream);

//
// Helpers.
//

STATIC HRESULT KxuWriteIids(
	IN      ULONG                   NumberOfIids,
	IN      CONST GUID              *Iids,
	OUT     PULONG                  NumberOfIidsOut,
	OUT     IID                     **IidsOut);

STATIC HRESULT KxuGetBufferData(
	IN      PVOID                   Buffer,
	OUT     PKXU_IBUFFER            *OutBufferObject,
	OUT     PBYTE                   *OutData,
	OUT     PULONG                  OutCapacity);

///////////////////////////////////////////////////////////////////////////////
// Vtbls
///////////////////////////////////////////////////////////////////////////////

//
// The vtbls are defined here, after the prototypes of every function they
// reference but before the first function which uses them.
//

STATIC CONST KXU_RAS_VTBL KxuRasVtbl = {
	StreamQueryInterface,
	StreamAddRef,
	StreamRelease,
	StreamGetIids,
	StreamGetRuntimeClassName,
	StreamGetTrustLevel,
	StreamGetSize,
	StreamSetSize,
	StreamGetInputStreamAt,
	StreamGetOutputStreamAt,
	StreamGetPosition,
	StreamSeek,
	StreamCloneStream,
	StreamGetCanRead,
	StreamGetCanWrite
};

//
// Note that the IInspectable part of the view vtbls (slots 3 to 5) is
// physically shared with the stream object: the functions are typed with
// the stream pointer (which they ignore) so that the function pointer types
// in the vtbl match the function definitions, and the ABI is identical
// because every "this" argument is a pointer.
//

STATIC CONST KXU_INPUTVIEW_VTBL KxuInputViewVtbl = {
	InputViewQueryInterface,
	InputViewAddRef,
	InputViewRelease,
	StreamGetIids,
	StreamGetRuntimeClassName,
	StreamGetTrustLevel,
	InputViewReadAsync
};

STATIC CONST KXU_OUTPUTVIEW_VTBL KxuOutputViewVtbl = {
	OutputViewQueryInterface,
	OutputViewAddRef,
	OutputViewRelease,
	StreamGetIids,
	StreamGetRuntimeClassName,
	StreamGetTrustLevel,
	OutputViewWriteAsync,
	OutputViewFlushAsync
};

STATIC CONST KXU_CLOSABLEVIEW_VTBL KxuClosableViewVtbl = {
	ClosableViewQueryInterface,
	ClosableViewAddRef,
	ClosableViewRelease,
	StreamGetIids,
	StreamGetRuntimeClassName,
	StreamGetTrustLevel,
	ClosableViewClose
};

STATIC CONST KXU_ASYNCOP_VTBL KxuAsyncOpVtbl = {
	AsyncOpQueryInterface,
	AsyncOpAddRef,
	AsyncOpRelease,
	AsyncOpGetIids,
	AsyncOpGetRuntimeClassName,
	AsyncOpGetTrustLevel,
	AsyncOpSetProgress,
	AsyncOpGetProgress,
	AsyncOpSetCompleted,
	AsyncOpGetCompleted,
	AsyncOpGetResults
};

//
// Like the stream views above, the IAsyncInfo views share the IInspectable
// part of the operation's vtbl.
//

STATIC CONST KXU_ASYNCINFOVIEW_VTBL KxuAsyncOpInfoViewVtbl = {
	AsyncOpInfoViewQueryInterface,
	AsyncOpInfoViewAddRef,
	AsyncOpInfoViewRelease,
	AsyncOpGetIids,
	AsyncOpGetRuntimeClassName,
	AsyncOpGetTrustLevel,
	AsyncOpInfoViewGetId,
	AsyncOpInfoViewGetStatus,
	AsyncOpInfoViewGetErrorCode,
	AsyncOpInfoViewCancel,
	AsyncOpInfoViewClose
};

STATIC CONST KXU_ASYNCACTION_VTBL KxuAsyncActionVtbl = {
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

STATIC CONST KXU_ACTIONINFOVIEW_VTBL KxuAsyncActionInfoViewVtbl = {
	AsyncActionInfoViewQueryInterface,
	AsyncActionInfoViewAddRef,
	AsyncActionInfoViewRelease,
	AsyncActionGetIids,
	AsyncActionGetRuntimeClassName,
	AsyncActionGetTrustLevel,
	AsyncActionInfoViewGetId,
	AsyncActionInfoViewGetStatus,
	AsyncActionInfoViewGetErrorCode,
	AsyncActionInfoViewCancel,
	AsyncActionInfoViewClose
};

STATIC CONST KXU_ISTREAM_VTBL KxuComStreamVtbl = {
	ComStreamQueryInterface,
	ComStreamAddRef,
	ComStreamRelease,
	ComStreamRead,
	ComStreamWrite,
	ComStreamSeek,
	ComStreamSetSize,
	ComStreamCopyTo,
	ComStreamCommit,
	ComStreamRevert,
	ComStreamLockRegion,
	ComStreamUnlockRegion,
	ComStreamStat,
	ComStreamClone
};

///////////////////////////////////////////////////////////////////////////////
// Helpers
///////////////////////////////////////////////////////////////////////////////

//
// Writes NumberOfIids interface IDs (allocated with CoTaskMemAlloc, which the
// caller releases with CoTaskMemFree, per the WinRT contract) into the out
// parameters.
//

STATIC HRESULT KxuWriteIids(
	IN      ULONG                   NumberOfIids,
	IN      CONST GUID              *Iids,
	OUT     PULONG                  NumberOfIidsOut,
	OUT     IID                     **IidsOut)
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
// Retrieves the data pointer and capacity of the caller's IBuffer through
// its IMemoryBufferByteAccess interface, and the IBuffer interface pointer
// (through QueryInterface with IID_IBuffer) for the Length property
// methods. The caller must release the returned interface reference.
//

STATIC HRESULT KxuGetBufferData(
	IN      PVOID                   Buffer,
	OUT     PKXU_IBUFFER            *OutBufferObject,
	OUT     PBYTE                   *OutData,
	OUT     PULONG                  OutCapacity)
{
	PKXU_IBUFFER BufferObject;
	PKXU_BYTEACCESS ByteAccess;
	PBYTE Data;
	ULONG Capacity;
	HRESULT Result;

	ASSERT (Buffer != NULL);
	ASSERT (OutBufferObject != NULL);
	ASSERT (OutData != NULL);
	ASSERT (OutCapacity != NULL);

	*OutBufferObject = NULL;
	*OutData = NULL;
	*OutCapacity = 0;

	//
	// QueryInterface for IMemoryBufferByteAccess gives us the data
	// pointer and the capacity of the buffer.
	//

	Result = ((PKXU_IBUFFER) Buffer)->lpVtbl->QueryInterface(
		Buffer, &KxuIID_IMemoryBufferByteAccess, (PPVOID) &ByteAccess);

	if (FAILED(Result)) {
		return Result;
	}

	Result = ByteAccess->lpVtbl->GetBuffer(ByteAccess, &Data, &Capacity);
	ByteAccess->lpVtbl->Release(ByteAccess);

	if (FAILED(Result)) {
		return Result;
	}

	//
	// QueryInterface for IBuffer gives us the object on which the Length
	// property methods can be invoked.
	//

	Result = ((PKXU_IBUFFER) Buffer)->lpVtbl->QueryInterface(
		Buffer, &KxuIID_IBuffer, (PPVOID) &BufferObject);

	if (FAILED(Result)) {
		return Result;
	}

	*OutBufferObject = BufferObject;
	*OutData = Data;
	*OutCapacity = Capacity;
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// Backend
///////////////////////////////////////////////////////////////////////////////

STATIC PKXU_BACKEND KxuBackendAddRef(
	IN      PKXU_BACKEND    Backend)
{
	InterlockedIncrement(&Backend->RefCount);
	return Backend;
}

STATIC PKXU_BACKEND KxuBackendRelease(
	IN      PKXU_BACKEND    Backend)
{
	if (InterlockedDecrement(&Backend->RefCount) == 0) {
		if (Backend->Type == KxuBackendTypeFile) {
			CloseHandle(Backend->u.File);
		} else {
			Backend->u.ComStream->lpVtbl->Release(Backend->u.ComStream);
		}

		if (Backend->FilePath != NULL) {
			HeapFree(GetProcessHeap(), 0, Backend->FilePath);
		}

		HeapFree(GetProcessHeap(), 0, Backend);
		return NULL;
	}

	return Backend;
}

STATIC HRESULT KxuBackendCreateForFile(
	IN      PCWSTR                  FilePath,
	IN      ULONG                   AccessMode,
	OUT     PKXU_BACKEND    *OutBackend)
{
	PKXU_BACKEND Backend;
	PWSTR CopiedPath;
	ULONG PathLength;
	HANDLE File;
	DWORD DesiredAccess;
	DWORD ShareMode;

	ASSERT (FilePath != NULL);
	ASSERT (AccessMode <= 1);

	*OutBackend = NULL;

	if (AccessMode == 0) {
		DesiredAccess = GENERIC_READ;
		ShareMode = FILE_SHARE_READ;
	} else {
		DesiredAccess = GENERIC_READ | GENERIC_WRITE;
		ShareMode = FILE_SHARE_READ | FILE_SHARE_WRITE;
	}

	File = CreateFileW(
		FilePath,
		DesiredAccess,
		ShareMode,
		NULL,
		OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL,
		NULL);

	if (File == INVALID_HANDLE_VALUE) {
		return HRESULT_FROM_WIN32(GetLastError());
	}

	Backend = (PKXU_BACKEND) HeapAlloc(
		GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(KXU_BACKEND));

	if (Backend == NULL) {
		CloseHandle(File);
		return E_OUTOFMEMORY;
	}

	PathLength = (ULONG) ((lstrlenW(FilePath) + 1) * sizeof(WCHAR));
	CopiedPath = (PWSTR) HeapAlloc(GetProcessHeap(), 0, PathLength);

	if (CopiedPath == NULL) {
		CloseHandle(File);
		HeapFree(GetProcessHeap(), 0, Backend);
		return E_OUTOFMEMORY;
	}

	RtlCopyMemory(CopiedPath, FilePath, PathLength);

	Backend->RefCount = 1;
	Backend->Type = KxuBackendTypeFile;
	Backend->u.File = File;
	Backend->FilePath = CopiedPath;
	Backend->AccessMode = AccessMode;

	*OutBackend = Backend;
	return S_OK;
}

STATIC HRESULT KxuBackendCreateForStream(
	IN      PVOID                   ComStream,
	OUT     PKXU_BACKEND    *OutBackend)
{
	PKXU_BACKEND Backend;

	ASSERT (ComStream != NULL);

	*OutBackend = NULL;

	Backend = (PKXU_BACKEND) HeapAlloc(
		GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(KXU_BACKEND));

	if (Backend == NULL) {
		return E_OUTOFMEMORY;
	}

	((PKXU_COMSTREAM) ComStream)->lpVtbl->AddRef(ComStream);

	Backend->RefCount = 1;
	Backend->Type = KxuBackendTypeComStream;
	Backend->u.ComStream = (PKXU_COMSTREAM) ComStream;
	Backend->AccessMode = 1;        // the IStream was opened by the caller

	*OutBackend = Backend;
	return S_OK;
}

//
// Produces a backend with an independent file position. File backends are
// re-opened by path; IStream backends are cloned with IStream::Clone.
//

STATIC HRESULT KxuBackendClone(
	IN      PKXU_BACKEND    Backend,
	OUT     PKXU_BACKEND    *OutBackend)
{
	PKXU_COMSTREAM ClonedComStream;
	PKXU_COMSTREAM ComStream;
	HRESULT Result;

	ASSERT (Backend != NULL);

	*OutBackend = NULL;

	if (Backend->Type == KxuBackendTypeFile) {
		return KxuBackendCreateForFile(
			Backend->FilePath, Backend->AccessMode, OutBackend);
	}

	ComStream = Backend->u.ComStream;
	Result = ComStream->lpVtbl->Clone(ComStream, (PVOID *) &ClonedComStream);

	if (FAILED(Result)) {
		return Result;
	}

	Result = KxuBackendCreateForStream(ClonedComStream, OutBackend);
	ClonedComStream->lpVtbl->Release(ClonedComStream);

	return Result;
}

STATIC HRESULT KxuBackendRead(
	IN      PKXU_BACKEND    Backend,
	OUT     PVOID                   Buffer,
	IN      ULONG                   Count,
	OUT     PULONG          ActualRead)
{
	ULONG BytesRead;
	HRESULT Result;

	ASSERT (Backend != NULL);

	if (ActualRead == NULL) {
		return E_POINTER;
	}

	*ActualRead = 0;

	if (Backend->Type == KxuBackendTypeFile) {
		if (!ReadFile(Backend->u.File, Buffer, Count, &BytesRead, NULL)) {
			return HRESULT_FROM_WIN32(GetLastError());
		}
	} else {
		Result = Backend->u.ComStream->lpVtbl->Read(
			Backend->u.ComStream, Buffer, Count, &BytesRead);

		if (FAILED(Result)) {
			return Result;
		}
	}

	*ActualRead = BytesRead;
	return S_OK;
}

STATIC HRESULT KxuBackendWrite(
	IN      PKXU_BACKEND    Backend,
	IN      CONST VOID              *Buffer,
	IN      ULONG                   Count,
	OUT     PULONG          ActualWrite)
{
	ULONG BytesWritten;
	HRESULT Result;

	ASSERT (Backend != NULL);

	if (ActualWrite == NULL) {
		return E_POINTER;
	}

	*ActualWrite = 0;

	if (Backend->Type == KxuBackendTypeFile) {
		if (!WriteFile(Backend->u.File, Buffer, Count, &BytesWritten, NULL)) {
			return HRESULT_FROM_WIN32(GetLastError());
		}
	} else {
		Result = Backend->u.ComStream->lpVtbl->Write(
			Backend->u.ComStream, Buffer, Count, &BytesWritten);

		if (FAILED(Result)) {
			return Result;
		}
	}

	*ActualWrite = BytesWritten;
	return S_OK;
}

//
// Seeks to an absolute position. STREAM_SEEK_SET has the same value as
// FILE_BEGIN.
//

STATIC HRESULT KxuBackendSeek(
	IN      PKXU_BACKEND    Backend,
	IN      ULONGLONG               Position)
{
	LARGE_INTEGER Distance;
	HRESULT Result;

	ASSERT (Backend != NULL);

	Distance.QuadPart = (LONGLONG) Position;

	if (Backend->Type == KxuBackendTypeFile) {
		if (!SetFilePointerEx(Backend->u.File, Distance, NULL, FILE_BEGIN)) {
			return HRESULT_FROM_WIN32(GetLastError());
		}

		return S_OK;
	}

	Result = Backend->u.ComStream->lpVtbl->Seek(
		Backend->u.ComStream, Distance, 0, NULL);

	return Result;
}

//
// Determines the current position. STREAM_SEEK_CUR has the same value as
// FILE_CURRENT.
//

STATIC HRESULT KxuBackendGetPosition(
	IN      PKXU_BACKEND    Backend,
	OUT     PULONGLONG              Position)
{
	LARGE_INTEGER Distance;
	LARGE_INTEGER NewFilePosition;
	ULARGE_INTEGER NewStreamPosition;
	HRESULT Result;

	ASSERT (Backend != NULL);

	if (Position == NULL) {
		return E_POINTER;
	}

	*Position = 0;
	Distance.QuadPart = 0;

	if (Backend->Type == KxuBackendTypeFile) {
		// SetFilePointerEx reports the new position through a
		// LARGE_INTEGER, unlike IStream::Seek which reports through a
		// ULARGE_INTEGER; keep one correctly typed variable for each.
		if (!SetFilePointerEx(
			Backend->u.File, Distance, &NewFilePosition, FILE_CURRENT)) {

			return HRESULT_FROM_WIN32(GetLastError());
		}

		*Position = (ULONGLONG) NewFilePosition.QuadPart;
		return S_OK;
	}

	Result = Backend->u.ComStream->lpVtbl->Seek(
			Backend->u.ComStream, Distance, 1, &NewStreamPosition);

	if (FAILED(Result)) {
		return Result;
	}

	*Position = NewStreamPosition.QuadPart;
	return S_OK;
}

//
// Determines the size of the backend. For IStream backends this is done
// by seeking to the end (STREAM_SEEK_END) and restoring the original
// position afterwards.
//

STATIC HRESULT KxuBackendGetSize(
	IN      PKXU_BACKEND    Backend,
	OUT     PULONGLONG              Size)
{
	ULARGE_INTEGER EndPosition;
	LARGE_INTEGER Distance;
	ULONGLONG OriginalPosition;
	HRESULT Result;

	ASSERT (Backend != NULL);

	if (Size == NULL) {
		return E_POINTER;
	}

	*Size = 0;

	if (Backend->Type == KxuBackendTypeFile) {
		LARGE_INTEGER FileSize;

		if (!GetFileSizeEx(Backend->u.File, &FileSize)) {
			return HRESULT_FROM_WIN32(GetLastError());
		}

		*Size = (ULONGLONG) FileSize.QuadPart;
		return S_OK;
	}

	//
	// Remember the current position, seek to the end, and restore the
	// original position afterwards.
	//

	Result = KxuBackendGetPosition(Backend, &OriginalPosition);

	if (FAILED(Result)) {
		return Result;
	}

	Distance.QuadPart = 0;

	Result = Backend->u.ComStream->lpVtbl->Seek(
		Backend->u.ComStream, Distance, 2, &EndPosition);

	//
	// Restoring the original position is attempted regardless of the
	// result, so that a failed size query does not move the stream.
	//

	KxuBackendSeek(Backend, OriginalPosition);

	if (FAILED(Result)) {
		return Result;
	}

	*Size = EndPosition.QuadPart;
	return S_OK;
}

//
// STREAM_SEEK_SET has the same value as FILE_BEGIN.
//

STATIC HRESULT KxuBackendSetSize(
	IN      PKXU_BACKEND    Backend,
	IN      ULONGLONG               Size)
{
	ULARGE_INTEGER NewSize;
	HRESULT Result;

	ASSERT (Backend != NULL);

	NewSize.QuadPart = Size;

	if (Backend->Type == KxuBackendTypeFile) {
		LARGE_INTEGER Distance;

		//
		// The WinRT put_Size truncates or extends the stream at Size.
		// SetFilePointerEx + SetEndOfFile does exactly that (the file
		// pointer ends up at the new end of the file, which matches the
		// behavior of the real implementation after a resize).
		//

		Distance.QuadPart = (LONGLONG) Size;

		if (!SetFilePointerEx(Backend->u.File, Distance, NULL, FILE_BEGIN)) {
			return HRESULT_FROM_WIN32(GetLastError());
		}

		if (!SetEndOfFile(Backend->u.File)) {
			return HRESULT_FROM_WIN32(GetLastError());
		}

		return S_OK;
	}

	Result = Backend->u.ComStream->lpVtbl->SetSize(
		Backend->u.ComStream, NewSize);

	return Result;
}

//
// STREAM_SEEK_CUR has the same value as FILE_CURRENT; STGC_DEFAULT is 0.
//

STATIC HRESULT KxuBackendFlush(
	IN      PKXU_BACKEND    Backend)
{
	HRESULT Result;

	ASSERT (Backend != NULL);

	if (Backend->Type == KxuBackendTypeFile) {
		if (!FlushFileBuffers(Backend->u.File)) {
			return HRESULT_FROM_WIN32(GetLastError());
		}

		return S_OK;
	}

	Result = Backend->u.ComStream->lpVtbl->Commit(Backend->u.ComStream, 0);
	return Result;
}

///////////////////////////////////////////////////////////////////////////////
// The IRandomAccessStream object
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE StreamAddRef(
	IN      PKXU_STREAM             Stream)
{
	return (ULONG) InterlockedIncrement(&Stream->RefCount);
}

STATIC ULONG STDMETHODCALLTYPE StreamRelease(
	IN      PKXU_STREAM             Stream)
{
	if (InterlockedDecrement(&Stream->RefCount) == 0) {
		if (Stream->Backend != NULL) {
			KxuBackendRelease(Stream->Backend);
		}

		HeapFree(GetProcessHeap(), 0, Stream);
		return 0;
	}

	return Stream->RefCount;
}

STATIC HRESULT STDMETHODCALLTYPE StreamQueryInterface(
	IN      PKXU_STREAM             Stream,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object)
{
	if (Object == NULL) {
		return E_POINTER;
	}

	*Object = NULL;

	if (IsEqualIID(RefIID, &KxuIID_IUnknown) ||
		IsEqualIID(RefIID, &KxuIID_IInspectable) ||
		IsEqualIID(RefIID, &KxuIID_IRandomAccessStream) ||
		IsEqualIID(RefIID, &KxuIID_IAgileObject)) {

		StreamAddRef(Stream);
		*Object = Stream;
		return S_OK;
	}

	if (IsEqualIID(RefIID, &KxuIID_IInputStream)) {
		StreamAddRef(Stream);
		*Object = &Stream->InputView;
		return S_OK;
	}

	if (IsEqualIID(RefIID, &KxuIID_IOutputStream)) {
		StreamAddRef(Stream);
		*Object = &Stream->OutputView;
		return S_OK;
	}

	if (IsEqualIID(RefIID, &KxuIID_IClosable)) {
		StreamAddRef(Stream);
		*Object = &Stream->ClosableView;
		return S_OK;
	}

	return E_NOINTERFACE;
}

STATIC HRESULT STDMETHODCALLTYPE StreamGetIids(
	IN      PKXU_STREAM             Stream,
	OUT     PULONG                  NumberOfIids,
	OUT     IID                     **Iids)
{
	GUID StreamIids[5];

	UNREFERENCED_PARAMETER(Stream);

	if (NumberOfIids == NULL || Iids == NULL) {
		return E_POINTER;
	}

	StreamIids[0] = KxuIID_IRandomAccessStream;
	StreamIids[1] = KxuIID_IInputStream;
	StreamIids[2] = KxuIID_IOutputStream;
	StreamIids[3] = KxuIID_IClosable;
	StreamIids[4] = KxuIID_IAgileObject;

	return KxuWriteIids(5, StreamIids, NumberOfIids, Iids);
}

STATIC HRESULT STDMETHODCALLTYPE StreamGetRuntimeClassName(
	IN      PKXU_STREAM             Stream,
	OUT     HSTRING                 *ClassName)
{
	UNREFERENCED_PARAMETER(Stream);
	UNREFERENCED_PARAMETER(ClassName);

	//
	// See the file header. No caller is known to invoke this method, and
	// we cannot create a real HSTRING on Windows 7.
	//

	KexLogWarningEvent(
			L"IRandomAccessStream::GetRuntimeClassName is not implemented: "
			L"kxuser stream objects cannot create an HSTRING on Windows 7.");

	return E_NOTIMPL;
}

STATIC HRESULT STDMETHODCALLTYPE StreamGetTrustLevel(
	IN      PKXU_STREAM             Stream,
	OUT     PULONG                  TrustLevel)
{
	UNREFERENCED_PARAMETER(Stream);

	if (TrustLevel == NULL) {
		return E_POINTER;
	}

	*TrustLevel = 0;        // BaseTrust
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE StreamGetSize(
	IN      PKXU_STREAM             Stream,
	OUT     PULONGLONG              Size)
{
	if (Size == NULL) {
		return E_POINTER;
	}

	*Size = 0;

	if (Stream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	return KxuBackendGetSize(Stream->Backend, Size);
}

STATIC HRESULT STDMETHODCALLTYPE StreamSetSize(
	IN      PKXU_STREAM             Stream,
	IN      ULONGLONG               Size)
{
	if (Stream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	return KxuBackendSetSize(Stream->Backend, Size);
}

//
// GetInputStreamAt and GetOutputStreamAt return streams with an independent
// file position, seeked to the requested position.
//

STATIC HRESULT STDMETHODCALLTYPE StreamGetInputStreamAt(
	IN      PKXU_STREAM             Stream,
	IN      ULONGLONG               Position,
	OUT     PPVOID                  InputStream)
{
	PKXU_BACKEND ClonedBackend;
	PKXU_STREAM NewStream;
	HRESULT Result;

	if (InputStream == NULL) {
		return E_POINTER;
	}

	*InputStream = NULL;

	if (Stream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	Result = KxuBackendClone(Stream->Backend, &ClonedBackend);

	if (FAILED(Result)) {
		return Result;
	}

	Result = KxuBackendSeek(ClonedBackend, Position);

	if (SUCCEEDED(Result)) {
		Result = KxuStreamCreate(ClonedBackend, &NewStream);
	}

	//
	// The creation takes its own reference on the backend, so the one we
	// hold from cloning can be released regardless of the result.
	//

	KxuBackendRelease(ClonedBackend);

	if (FAILED(Result)) {
		return Result;
	}

	*InputStream = &NewStream->InputView;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE StreamGetOutputStreamAt(
	IN      PKXU_STREAM             Stream,
	IN      ULONGLONG               Position,
	OUT     PPVOID                  OutputStream)
{
	PKXU_BACKEND ClonedBackend;
	PKXU_STREAM NewStream;
	HRESULT Result;

	if (OutputStream == NULL) {
		return E_POINTER;
	}

	*OutputStream = NULL;

	if (Stream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	Result = KxuBackendClone(Stream->Backend, &ClonedBackend);

	if (FAILED(Result)) {
		return Result;
	}

	Result = KxuBackendSeek(ClonedBackend, Position);

	if (SUCCEEDED(Result)) {
		Result = KxuStreamCreate(ClonedBackend, &NewStream);
	}

	KxuBackendRelease(ClonedBackend);

	if (FAILED(Result)) {
		return Result;
	}

	*OutputStream = &NewStream->OutputView;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE StreamGetPosition(
	IN      PKXU_STREAM             Stream,
	OUT     PULONGLONG              Position)
{
	if (Position == NULL) {
		return E_POINTER;
	}

	*Position = 0;

	if (Stream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	return KxuBackendGetPosition(Stream->Backend, Position);
}

STATIC HRESULT STDMETHODCALLTYPE StreamSeek(
	IN      PKXU_STREAM             Stream,
	IN      ULONGLONG               Position)
{
	if (Stream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	return KxuBackendSeek(Stream->Backend, Position);
}

//
// CloneStream returns a stream with an independent file position at the
// current position of this stream.
//

STATIC HRESULT STDMETHODCALLTYPE StreamCloneStream(
	IN      PKXU_STREAM             Stream,
	OUT     PPVOID                  ClonedStream)
{
	PKXU_BACKEND ClonedBackend;
	PKXU_STREAM NewStream;
	ULONGLONG CurrentPosition;
	HRESULT Result;

	if (ClonedStream == NULL) {
		return E_POINTER;
	}

	*ClonedStream = NULL;

	if (Stream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	Result = KxuBackendGetPosition(Stream->Backend, &CurrentPosition);

	if (FAILED(Result)) {
		return Result;
	}

	Result = KxuBackendClone(Stream->Backend, &ClonedBackend);

	if (FAILED(Result)) {
		return Result;
	}

	Result = KxuBackendSeek(ClonedBackend, CurrentPosition);

	if (SUCCEEDED(Result)) {
		Result = KxuStreamCreate(ClonedBackend, &NewStream);
	}

	KxuBackendRelease(ClonedBackend);

	if (FAILED(Result)) {
		return Result;
	}

	*ClonedStream = NewStream;
	return S_OK;
}

//
// Streams produced by this module are always readable. (For file backends
// both access modes include GENERIC_READ; IStream backends were opened by
// the caller and are assumed readable as well.)
//

STATIC HRESULT STDMETHODCALLTYPE StreamGetCanRead(
	IN      PKXU_STREAM             Stream,
	OUT     PBOOLEAN                CanRead)
{
	UNREFERENCED_PARAMETER(Stream);

	if (CanRead == NULL) {
		return E_POINTER;
	}

	*CanRead = TRUE;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE StreamGetCanWrite(
	IN      PKXU_STREAM             Stream,
	OUT     PBOOLEAN                CanWrite)
{
	if (CanWrite == NULL) {
		return E_POINTER;
	}

	*CanWrite = FALSE;

	if (Stream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	*CanWrite = (Stream->Backend->AccessMode == 1);
	return S_OK;
}

STATIC HRESULT KxuStreamCreate(
	IN      PKXU_BACKEND    Backend,
	OUT     PKXU_STREAM     *OutStream)
{
	PKXU_STREAM NewStream;

	ASSERT (Backend != NULL);

	*OutStream = NULL;

	NewStream = (PKXU_STREAM) HeapAlloc(
		GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(KXU_STREAM));

	if (NewStream == NULL) {
		return E_OUTOFMEMORY;
	}

	NewStream->lpVtbl = &KxuRasVtbl;
	NewStream->RefCount = 1;
	NewStream->Backend = KxuBackendAddRef(Backend);

	NewStream->InputView.lpVtbl = &KxuInputViewVtbl;
	NewStream->OutputView.lpVtbl = &KxuOutputViewVtbl;
	NewStream->ClosableView.lpVtbl = &KxuClosableViewVtbl;

	*OutStream = NewStream;
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// The IInputStream view
///////////////////////////////////////////////////////////////////////////////

//
// Note that the IInspectable part of the view vtbl (slots 3 to 5) is
// physically shared with the stream object: the functions are typed with
// the stream pointer (which they ignore), so the ABI is correct because
// every "this" argument is a pointer.
//

STATIC ULONG STDMETHODCALLTYPE InputViewAddRef(
	IN      PVOID                   This)
{
	PKXU_STREAM Stream;

	Stream = CONTAINING_RECORD(This, KXU_STREAM, InputView);
	return StreamAddRef(Stream);
}

STATIC ULONG STDMETHODCALLTYPE InputViewRelease(
	IN      PVOID                   This)
{
	PKXU_STREAM Stream;

	Stream = CONTAINING_RECORD(This, KXU_STREAM, InputView);
	return StreamRelease(Stream);
}

STATIC HRESULT STDMETHODCALLTYPE InputViewQueryInterface(
	IN      PVOID                   This,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object)
{
	PKXU_STREAM Stream;

	if (Object == NULL) {
		return E_POINTER;
	}

	Stream = CONTAINING_RECORD(This, KXU_STREAM, InputView);

	if (IsEqualIID(RefIID, &KxuIID_IInputStream)) {
		StreamAddRef(Stream);
		*Object = This;
		return S_OK;
	}

	//
	// Everything else (IUnknown, IInspectable, IRandomAccessStream, ...)
	// is answered by the main view of the stream.
	//

	return StreamQueryInterface(Stream, RefIID, Object);
}

//
// IInputStream::ReadAsync. The read is performed synchronously into the
// caller's buffer and the returned operation is already completed.
//

STATIC HRESULT STDMETHODCALLTYPE InputViewReadAsync(
	IN      PKXU_INPUTVIEW          This,
	IN      PVOID                   Buffer,
	IN      ULONG                   Count,
	IN      ULONG                   Options,
	OUT     PPVOID                  Operation)
{
	PKXU_STREAM Stream;
	PKXU_IBUFFER BufferObject;
	PKXU_ASYNCOP NewOperation;
	PBYTE Data;
	ULONG Capacity;
	ULONG ActualRead;
	HRESULT Result;

	UNREFERENCED_PARAMETER(Options);

	if (Operation == NULL) {
		return E_POINTER;
	}

	*Operation = NULL;

	Stream = CONTAINING_RECORD(This, KXU_STREAM, InputView);

	if (Stream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	if (Buffer == NULL) {
		return E_INVALIDARG;
	}

	//
	// Retrieve the data pointer of the caller's buffer.
	//

	Result = KxuGetBufferData(Buffer, &BufferObject, &Data, &Capacity);

	if (FAILED(Result)) {
		return Result;
	}

	if (Count > Capacity) {
		BufferObject->lpVtbl->Release(BufferObject);
		return E_INVALIDARG;
	}

	//
	// Perform the read into the caller's buffer.
	//

	Result = KxuBackendRead(Stream->Backend, Data, Count, &ActualRead);

	if (FAILED(Result)) {
		BufferObject->lpVtbl->Release(BufferObject);
		return Result;
	}

	//
	// Update the buffer's Length property. The Length of the buffer is
	// what the caller reads after the operation completes.
	//

	BufferObject->lpVtbl->SetLength(BufferObject, ActualRead);

	Result = KxuAsyncOpCreate(
		KxuAsyncResultBuffer,
		BufferObject,
		0,
		S_OK,
		&NewOperation);

	//
	// KxuAsyncOpCreate takes its own reference on the buffer object.
	//

	BufferObject->lpVtbl->Release(BufferObject);

	if (FAILED(Result)) {
		return Result;
	}

	*Operation = NewOperation;
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// The IOutputStream view
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE OutputViewAddRef(
	IN      PVOID                   This)
{
	PKXU_STREAM Stream;

	Stream = CONTAINING_RECORD(This, KXU_STREAM, OutputView);
	return StreamAddRef(Stream);
}

STATIC ULONG STDMETHODCALLTYPE OutputViewRelease(
	IN      PVOID                   This)
{
	PKXU_STREAM Stream;

	Stream = CONTAINING_RECORD(This, KXU_STREAM, OutputView);
	return StreamRelease(Stream);
}

STATIC HRESULT STDMETHODCALLTYPE OutputViewQueryInterface(
	IN      PVOID                   This,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object)
{
	PKXU_STREAM Stream;

	if (Object == NULL) {
		return E_POINTER;
	}

	Stream = CONTAINING_RECORD(This, KXU_STREAM, OutputView);

	if (IsEqualIID(RefIID, &KxuIID_IOutputStream)) {
		StreamAddRef(Stream);
		*Object = This;
		return S_OK;
	}

	return StreamQueryInterface(Stream, RefIID, Object);
}

//
// IOutputStream::WriteAsync. Writes the Length bytes of the caller's
// buffer, synchronously.
//

STATIC HRESULT STDMETHODCALLTYPE OutputViewWriteAsync(
	IN      PKXU_OUTPUTVIEW This,
	IN      PVOID                   Buffer,
	OUT     PPVOID                  Operation)
{
	PKXU_STREAM Stream;
	PKXU_IBUFFER BufferObject;
	PKXU_ASYNCOP NewOperation;
	PBYTE Data;
	ULONG Capacity;
	ULONG Length;
	ULONG ActualWritten;
	HRESULT Result;

	if (Operation == NULL) {
		return E_POINTER;
	}

	*Operation = NULL;

	Stream = CONTAINING_RECORD(This, KXU_STREAM, OutputView);

	if (Stream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	if (Buffer == NULL) {
		return E_INVALIDARG;
	}

	Result = KxuGetBufferData(Buffer, &BufferObject, &Data, &Capacity);

	if (FAILED(Result)) {
		return Result;
	}

	//
	// The number of bytes to write is the Length of the caller's buffer.
	//

	Result = BufferObject->lpVtbl->GetLength(BufferObject, &Length);

	if (FAILED(Result)) {
		BufferObject->lpVtbl->Release(BufferObject);
		return Result;
	}

	if (Length > Capacity) {
		//
		// Not reachable with well-formed buffers; guards foreign ones.
		//

		BufferObject->lpVtbl->Release(BufferObject);
		return E_INVALIDARG;
	}

	Result = KxuBackendWrite(Stream->Backend, Data, Length, &ActualWritten);

	if (FAILED(Result)) {
		BufferObject->lpVtbl->Release(BufferObject);
		return Result;
	}

	Result = KxuAsyncOpCreate(
		KxuAsyncResultUInt32,
		NULL,
		ActualWritten,
		S_OK,
		&NewOperation);

	BufferObject->lpVtbl->Release(BufferObject);

	if (FAILED(Result)) {
		return Result;
	}

	*Operation = NewOperation;
	return S_OK;
}

//
// IOutputStream::FlushAsync.
//

STATIC HRESULT STDMETHODCALLTYPE OutputViewFlushAsync(
	IN      PKXU_OUTPUTVIEW This,
	OUT     PPVOID                  Action)
{
	PKXU_STREAM Stream;
	PKXU_ASYNCACTION NewAction;
	HRESULT FlushResult;
	HRESULT Result;

	if (Action == NULL) {
		return E_POINTER;
	}

	*Action = NULL;

	Stream = CONTAINING_RECORD(This, KXU_STREAM, OutputView);

	if (Stream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	FlushResult = KxuBackendFlush(Stream->Backend);

	//
	// A flush error is reported through the completed action's ErrorCode,
	// like the real implementation does.
	//

	Result = KxuAsyncActionCreate(FlushResult, &NewAction);

	if (FAILED(Result)) {
		return Result;
	}

	*Action = NewAction;
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// The IClosable view
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE ClosableViewAddRef(
	IN      PVOID                   This)
{
	PKXU_STREAM Stream;

	Stream = CONTAINING_RECORD(This, KXU_STREAM, ClosableView);
	return StreamAddRef(Stream);
}

STATIC ULONG STDMETHODCALLTYPE ClosableViewRelease(
	IN      PVOID                   This)
{
	PKXU_STREAM Stream;

	Stream = CONTAINING_RECORD(This, KXU_STREAM, ClosableView);
	return StreamRelease(Stream);
}

STATIC HRESULT STDMETHODCALLTYPE ClosableViewQueryInterface(
	IN      PVOID                   This,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object)
{
	PKXU_STREAM Stream;

	if (Object == NULL) {
		return E_POINTER;
	}

	Stream = CONTAINING_RECORD(This, KXU_STREAM, ClosableView);

	if (IsEqualIID(RefIID, &KxuIID_IClosable)) {
		StreamAddRef(Stream);
		*Object = This;
		return S_OK;
	}

	return StreamQueryInterface(Stream, RefIID, Object);
}

//
// IClosable::Close. The stream's backend is released; further calls on the
// stream report RO_E_CLOSED.
//

STATIC HRESULT STDMETHODCALLTYPE ClosableViewClose(
	IN      PKXU_CLOSABLEVIEW       This)
{
	PKXU_STREAM Stream;

	Stream = CONTAINING_RECORD(This, KXU_STREAM, ClosableView);

	if (Stream->Backend != NULL) {
		KxuBackendRelease(Stream->Backend);
		Stream->Backend = NULL;
	}

	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// The completed operation (ReadAsync / WriteAsync)
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE AsyncOpAddRef(
	IN      PKXU_ASYNCOP            Operation)
{
	return (ULONG) InterlockedIncrement(&Operation->RefCount);
}

STATIC ULONG STDMETHODCALLTYPE AsyncOpRelease(
	IN      PKXU_ASYNCOP            Operation)
{
	if (InterlockedDecrement(&Operation->RefCount) == 0) {
		if (Operation->ResultBuffer != NULL) {
			Operation->ResultBuffer->lpVtbl->Release(
				Operation->ResultBuffer);
		}

		HeapFree(GetProcessHeap(), 0, Operation);
		return 0;
	}

	return Operation->RefCount;
}

//
// QueryInterface answers IAsyncInfo (and the foundational interfaces). The
// specific generic instantiation GUID of IAsyncOperationWithProgress is a
// computed GUID which is not answered here - see the file header.
//

STATIC HRESULT STDMETHODCALLTYPE AsyncOpQueryInterface(
	IN      PKXU_ASYNCOP            Operation,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object)
{
	if (Object == NULL) {
		return E_POINTER;
	}

	*Object = NULL;

	if (IsEqualIID(RefIID, &KxuIID_IUnknown) ||
		IsEqualIID(RefIID, &KxuIID_IInspectable) ||
		IsEqualIID(RefIID, &KxuIID_IAgileObject)) {

		AsyncOpAddRef(Operation);
		*Object = Operation;
		return S_OK;
	}

	if (IsEqualIID(RefIID, &KxuIID_IAsyncInfo)) {
		AsyncOpAddRef(Operation);
		*Object = &Operation->InfoView;
		return S_OK;
	}

	return E_NOINTERFACE;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncOpGetIids(
	IN      PKXU_ASYNCOP            Operation,
	OUT     PULONG                  NumberOfIids,
	OUT     IID                     **Iids)
{
	GUID OperationIids[2];

	UNREFERENCED_PARAMETER(Operation);

	if (NumberOfIids == NULL || Iids == NULL) {
		return E_POINTER;
	}

	OperationIids[0] = KxuIID_IAsyncInfo;
	OperationIids[1] = KxuIID_IAgileObject;

	return KxuWriteIids(2, OperationIids, NumberOfIids, Iids);
}

STATIC HRESULT STDMETHODCALLTYPE AsyncOpGetRuntimeClassName(
	IN      PKXU_ASYNCOP            Operation,
	OUT     HSTRING                 *ClassName)
{
	UNREFERENCED_PARAMETER(Operation);
	UNREFERENCED_PARAMETER(ClassName);

	return E_NOTIMPL;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncOpGetTrustLevel(
	IN      PKXU_ASYNCOP            Operation,
	OUT     PULONG                  TrustLevel)
{
	UNREFERENCED_PARAMETER(Operation);

	if (TrustLevel == NULL) {
		return E_POINTER;
	}

	*TrustLevel = 0;        // BaseTrust
	return S_OK;
}

//
// IAsyncOperationWithProgress::put_Progress. The operation is completed
// before it is handed out, so there is no progress to report. The handler
// is accepted but never invoked.
//

STATIC HRESULT STDMETHODCALLTYPE AsyncOpSetProgress(
	IN      PKXU_ASYNCOP            Operation,
	IN      PVOID                   Handler)
{
	UNREFERENCED_PARAMETER(Operation);
	UNREFERENCED_PARAMETER(Handler);

	return S_OK;
}

//
// IAsyncOperationWithProgress::get_Progress. No progress handler was
// stored.
//

STATIC HRESULT STDMETHODCALLTYPE AsyncOpGetProgress(
	IN      PKXU_ASYNCOP            Operation,
	OUT     PPVOID                  Handler)
{
	UNREFERENCED_PARAMETER(Operation);

	if (Handler == NULL) {
		return E_POINTER;
	}

	*Handler = NULL;
	return S_OK;
}

//
// IAsyncOperationWithProgress::put_Completed. Per the WinRT contract, if
// the operation has already completed, the handler is invoked immediately.
//

STATIC HRESULT STDMETHODCALLTYPE AsyncOpSetCompleted(
	IN      PKXU_ASYNCOP            Operation,
	IN      PVOID                   Handler)
{
	PVOID PreviousHandler;

	PreviousHandler = InterlockedExchangePointer(
		&Operation->CompletedHandler, Handler);

	if (PreviousHandler != NULL) {
		//
		// The caller is replacing a previously set handler. Release the
		// reference we hold on the previous one.
		//

		((PKXU_COMPLETED_HANDLER) PreviousHandler)->
			lpVtbl->Release(PreviousHandler);
	}

	if (Handler != NULL) {
		((PKXU_COMPLETED_HANDLER) Handler)->lpVtbl->AddRef(Handler);

		//
		// The operation is always created in the completed state.
		//

		((PKXU_COMPLETED_HANDLER) Handler)->lpVtbl->Invoke(
			Handler,
			Operation,
			KXU_ASYNC_STATUS_COMPLETED);
	}

	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncOpGetCompleted(
	IN      PKXU_ASYNCOP            Operation,
	OUT     PPVOID                  Handler)
{
	PVOID CurrentHandler;

	if (Handler == NULL) {
		return E_POINTER;
	}

	CurrentHandler = Operation->CompletedHandler;

	if (CurrentHandler != NULL) {
		((PKXU_COMPLETED_HANDLER) CurrentHandler)->
			lpVtbl->AddRef(CurrentHandler);
	}

	*Handler = CurrentHandler;
	return S_OK;
}

//
// IAsyncOperationWithProgress::GetResults. For ReadAsync the result is the
// IBuffer; for WriteAsync the result is the number of bytes written.
//

STATIC HRESULT STDMETHODCALLTYPE AsyncOpGetResults(
	IN      PKXU_ASYNCOP            Operation,
	OUT     PVOID                   Results)
{
	if (Results == NULL) {
		return E_POINTER;
	}

	if (Operation->ResultKind == KxuAsyncResultBuffer) {
		if (Operation->ResultBuffer != NULL) {
			Operation->ResultBuffer->lpVtbl->AddRef(
				Operation->ResultBuffer);
		}

		*((PPVOID) Results) = Operation->ResultBuffer;
	} else {
		*((PULONG) Results) = Operation->ResultUInt32;
	}

	return S_OK;
}

STATIC HRESULT KxuAsyncOpCreate(
	IN      KXU_ASYNCOP_RESULT_KIND ResultKind,
	IN      PKXU_IBUFFER            ResultBuffer,
	IN      ULONG                   ResultUInt32,
	IN      HRESULT         ErrorCode,
	OUT     PKXU_ASYNCOP    *OutOperation)
{
	PKXU_ASYNCOP NewOperation;

	*OutOperation = NULL;

	NewOperation = (PKXU_ASYNCOP) HeapAlloc(
		GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(KXU_ASYNCOP));

	if (NewOperation == NULL) {
		return E_OUTOFMEMORY;
	}

	NewOperation->lpVtbl = &KxuAsyncOpVtbl;
	NewOperation->RefCount = 1;
	NewOperation->ResultKind = ResultKind;
	NewOperation->ErrorCode = ErrorCode;
	NewOperation->InfoView.lpVtbl = &KxuAsyncOpInfoViewVtbl;

	if (ResultKind == KxuAsyncResultBuffer && ResultBuffer != NULL) {
		ResultBuffer->lpVtbl->AddRef(ResultBuffer);
		NewOperation->ResultBuffer = ResultBuffer;
	} else {
		NewOperation->ResultUInt32 = ResultUInt32;
	}

	*OutOperation = NewOperation;
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// The IAsyncInfo view of the operation
///////////////////////////////////////////////////////////////////////////////

//
// Note that the IInspectable part of the view vtbl (slots 3 to 5) is
// physically shared with the operation object, like the stream views
// above.
//

STATIC ULONG STDMETHODCALLTYPE AsyncOpInfoViewAddRef(
	IN      PVOID                   This)
{
	PKXU_ASYNCOP Operation;

	Operation = CONTAINING_RECORD(This, KXU_ASYNCOP, InfoView);
	return AsyncOpAddRef(Operation);
}

STATIC ULONG STDMETHODCALLTYPE AsyncOpInfoViewRelease(
	IN      PVOID                   This)
{
	PKXU_ASYNCOP Operation;

	Operation = CONTAINING_RECORD(This, KXU_ASYNCOP, InfoView);
	return AsyncOpRelease(Operation);
}

STATIC HRESULT STDMETHODCALLTYPE AsyncOpInfoViewQueryInterface(
	IN      PVOID                   This,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object)
{
	PKXU_ASYNCOP Operation;

	if (Object == NULL) {
		return E_POINTER;
	}

	Operation = CONTAINING_RECORD(This, KXU_ASYNCOP, InfoView);

	if (IsEqualIID(RefIID, &KxuIID_IAsyncInfo)) {
		AsyncOpAddRef(Operation);
		*Object = This;
		return S_OK;
	}

	return AsyncOpQueryInterface(Operation, RefIID, Object);
}

//
// IAsyncInfo::Id. Synchronous operations do not have an asynchronous
// operation ID.
//

STATIC HRESULT STDMETHODCALLTYPE AsyncOpInfoViewGetId(
	IN      PVOID                   This,
	OUT     PULONG                  Id)
{
	UNREFERENCED_PARAMETER(This);

	if (Id == NULL) {
		return E_POINTER;
	}

	*Id = 0;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncOpInfoViewGetStatus(
	IN      PVOID                   This,
	OUT     PULONG                  Status)
{
	UNREFERENCED_PARAMETER(This);

	if (Status == NULL) {
		return E_POINTER;
	}

	*Status = KXU_ASYNC_STATUS_COMPLETED;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncOpInfoViewGetErrorCode(
	IN      PVOID                   This,
	OUT     HRESULT                 *ErrorCode)
{
	PKXU_ASYNCOP Operation;

	if (ErrorCode == NULL) {
		return E_POINTER;
	}

	Operation = CONTAINING_RECORD(This, KXU_ASYNCOP, InfoView);
	*ErrorCode = Operation->ErrorCode;
	return S_OK;
}

//
// IAsyncInfo::Cancel. Cancelling an already completed operation has no
// effect; the real implementation reports E_ILLEGAL_METHOD_CALL for this
// case.
//

STATIC HRESULT STDMETHODCALLTYPE AsyncOpInfoViewCancel(
	IN      PVOID                   This)
{
	UNREFERENCED_PARAMETER(This);

	return KXU_E_ILLEGAL_METHOD_CALL;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncOpInfoViewClose(
	IN      PVOID                   This)
{
	UNREFERENCED_PARAMETER(This);
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// The completed IAsyncAction (FlushAsync)
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE AsyncActionAddRef(
	IN      PKXU_ASYNCACTION        Action)
{
	return (ULONG) InterlockedIncrement(&Action->RefCount);
}

STATIC ULONG STDMETHODCALLTYPE AsyncActionRelease(
	IN      PKXU_ASYNCACTION        Action)
{
	if (InterlockedDecrement(&Action->RefCount) == 0) {
		HeapFree(GetProcessHeap(), 0, Action);
		return 0;
	}

	return Action->RefCount;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionQueryInterface(
	IN      PKXU_ASYNCACTION        Action,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object)
{
	if (Object == NULL) {
		return E_POINTER;
	}

	*Object = NULL;

	if (IsEqualIID(RefIID, &KxuIID_IUnknown) ||
		IsEqualIID(RefIID, &KxuIID_IInspectable) ||
		IsEqualIID(RefIID, &KxuIID_IAsyncAction) ||
		IsEqualIID(RefIID, &KxuIID_IAgileObject)) {

		AsyncActionAddRef(Action);
		*Object = Action;
		return S_OK;
	}

	if (IsEqualIID(RefIID, &KxuIID_IAsyncInfo)) {
		AsyncActionAddRef(Action);
		*Object = &Action->InfoView;
		return S_OK;
	}

	return E_NOINTERFACE;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetIids(
	IN      PKXU_ASYNCACTION        Action,
	OUT     PULONG                  NumberOfIids,
	OUT     IID                     **Iids)
{
	GUID ActionIids[3];

	UNREFERENCED_PARAMETER(Action);

	if (NumberOfIids == NULL || Iids == NULL) {
		return E_POINTER;
	}

	ActionIids[0] = KxuIID_IAsyncAction;
	ActionIids[1] = KxuIID_IAsyncInfo;
	ActionIids[2] = KxuIID_IAgileObject;

	return KxuWriteIids(3, ActionIids, NumberOfIids, Iids);
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetRuntimeClassName(
	IN      PKXU_ASYNCACTION        Action,
	OUT     HSTRING                 *ClassName)
{
	UNREFERENCED_PARAMETER(Action);
	UNREFERENCED_PARAMETER(ClassName);

	return E_NOTIMPL;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetTrustLevel(
	IN      PKXU_ASYNCACTION        Action,
	OUT     PULONG                  TrustLevel)
{
	UNREFERENCED_PARAMETER(Action);

	if (TrustLevel == NULL) {
		return E_POINTER;
	}

	*TrustLevel = 0;        // BaseTrust
	return S_OK;
}

//
// IAsyncAction::put_Completed. Like the operations above, the action is
// completed before it is handed out, so the handler is invoked immediately.
//

STATIC HRESULT STDMETHODCALLTYPE AsyncActionSetCompleted(
	IN      PKXU_ASYNCACTION        Action,
	IN      PVOID                   Handler)
{
	PVOID PreviousHandler;

	PreviousHandler = InterlockedExchangePointer(
		&Action->CompletedHandler, Handler);

	if (PreviousHandler != NULL) {
		((PKXU_COMPLETED_HANDLER) PreviousHandler)->
			lpVtbl->Release(PreviousHandler);
	}

	if (Handler != NULL) {
		((PKXU_COMPLETED_HANDLER) Handler)->lpVtbl->AddRef(Handler);
		((PKXU_COMPLETED_HANDLER) Handler)->lpVtbl->Invoke(
			Handler,
			Action,
			KXU_ASYNC_STATUS_COMPLETED);
	}

	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetCompleted(
	IN      PKXU_ASYNCACTION        Action,
	OUT     PPVOID                  Handler)
{
	PVOID CurrentHandler;

	if (Handler == NULL) {
		return E_POINTER;
	}

	CurrentHandler = Action->CompletedHandler;

	if (CurrentHandler != NULL) {
		((PKXU_COMPLETED_HANDLER) CurrentHandler)->
			lpVtbl->AddRef(CurrentHandler);
	}

	*Handler = CurrentHandler;
	return S_OK;
}

//
// IAsyncAction::GetResults. FlushAsync's action has no results.
//

STATIC HRESULT STDMETHODCALLTYPE AsyncActionGetResults(
	IN      PKXU_ASYNCACTION        Action)
{
	UNREFERENCED_PARAMETER(Action);

	return S_OK;
}

STATIC HRESULT KxuAsyncActionCreate(
	IN      HRESULT         ErrorCode,
	OUT     PKXU_ASYNCACTION        *OutAction)
{
	PKXU_ASYNCACTION NewAction;

	*OutAction = NULL;

	NewAction = (PKXU_ASYNCACTION) HeapAlloc(
		GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(KXU_ASYNCACTION));

	if (NewAction == NULL) {
		return E_OUTOFMEMORY;
	}

	NewAction->lpVtbl = &KxuAsyncActionVtbl;
	NewAction->RefCount = 1;
	NewAction->ErrorCode = ErrorCode;
	NewAction->InfoView.lpVtbl = &KxuAsyncActionInfoViewVtbl;

	*OutAction = NewAction;
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// The IAsyncInfo view of the action
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE AsyncActionInfoViewAddRef(
	IN      PVOID                   This)
{
	PKXU_ASYNCACTION Action;

	Action = CONTAINING_RECORD(This, KXU_ASYNCACTION, InfoView);
	return AsyncActionAddRef(Action);
}

STATIC ULONG STDMETHODCALLTYPE AsyncActionInfoViewRelease(
	IN      PVOID                   This)
{
	PKXU_ASYNCACTION Action;

	Action = CONTAINING_RECORD(This, KXU_ASYNCACTION, InfoView);
	return AsyncActionRelease(Action);
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionInfoViewQueryInterface(
	IN      PVOID                   This,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object)
{
	PKXU_ASYNCACTION Action;

	if (Object == NULL) {
		return E_POINTER;
	}

	Action = CONTAINING_RECORD(This, KXU_ASYNCACTION, InfoView);

	if (IsEqualIID(RefIID, &KxuIID_IAsyncInfo)) {
		AsyncActionAddRef(Action);
		*Object = This;
		return S_OK;
	}

	return AsyncActionQueryInterface(Action, RefIID, Object);
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionInfoViewGetId(
	IN      PVOID                   This,
	OUT     PULONG                  Id)
{
	UNREFERENCED_PARAMETER(This);

	if (Id == NULL) {
		return E_POINTER;
	}

	*Id = 0;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionInfoViewGetStatus(
	IN      PVOID                   This,
	OUT     PULONG                  Status)
{
	UNREFERENCED_PARAMETER(This);

	if (Status == NULL) {
		return E_POINTER;
	}

	*Status = KXU_ASYNC_STATUS_COMPLETED;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionInfoViewGetErrorCode(
	IN      PVOID                   This,
	OUT     HRESULT                 *ErrorCode)
{
	PKXU_ASYNCACTION Action;

	if (ErrorCode == NULL) {
		return E_POINTER;
	}

	Action = CONTAINING_RECORD(This, KXU_ASYNCACTION, InfoView);
	*ErrorCode = Action->ErrorCode;
	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionInfoViewCancel(
	IN      PVOID                   This)
{
	UNREFERENCED_PARAMETER(This);

	return KXU_E_ILLEGAL_METHOD_CALL;
}

STATIC HRESULT STDMETHODCALLTYPE AsyncActionInfoViewClose(
	IN      PVOID                   This)
{
	UNREFERENCED_PARAMETER(This);
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// The OLE IStream object
///////////////////////////////////////////////////////////////////////////////

STATIC ULONG STDMETHODCALLTYPE ComStreamAddRef(
	IN      PKXU_ISTREAM            ComStream)
{
	return (ULONG) InterlockedIncrement(&ComStream->RefCount);
}

STATIC ULONG STDMETHODCALLTYPE ComStreamRelease(
	IN      PKXU_ISTREAM            ComStream)
{
	if (InterlockedDecrement(&ComStream->RefCount) == 0) {
		if (ComStream->Backend != NULL) {
			KxuBackendRelease(ComStream->Backend);
		}

		HeapFree(GetProcessHeap(), 0, ComStream);
		return 0;
	}

	return ComStream->RefCount;
}

STATIC HRESULT STDMETHODCALLTYPE ComStreamQueryInterface(
	IN      PKXU_ISTREAM            ComStream,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Object)
{
	if (Object == NULL) {
		return E_POINTER;
	}

	*Object = NULL;

	if (IsEqualIID(RefIID, &KxuIID_IUnknown) ||
		IsEqualIID(RefIID, &KxuIID_IStream)) {

		ComStreamAddRef(ComStream);
		*Object = ComStream;
		return S_OK;
	}

	return E_NOINTERFACE;
}

STATIC HRESULT STDMETHODCALLTYPE ComStreamRead(
	IN      PKXU_ISTREAM            ComStream,
	OUT     PVOID                   Buffer,
	IN      ULONG                   Count,
	OUT     PULONG                  ActualRead)
{
	if (ComStream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	return KxuBackendRead(ComStream->Backend, Buffer, Count, ActualRead);
}

STATIC HRESULT STDMETHODCALLTYPE ComStreamWrite(
	IN      PKXU_ISTREAM            ComStream,
	IN      CONST VOID              *Buffer,
	IN      ULONG                   Count,
	OUT     PULONG                  ActualWrite)
{
	if (ComStream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	return KxuBackendWrite(ComStream->Backend, Buffer, Count, ActualWrite);
}

//
// IStream::Seek. Only the three standard origins are supported; the
// resulting position is written back to the caller.
//

STATIC HRESULT STDMETHODCALLTYPE ComStreamSeek(
	IN      PKXU_ISTREAM            ComStream,
	IN      LARGE_INTEGER           Move,
	IN      DWORD                   Origin,
	OUT     PULARGE_INTEGER         NewPosition)
{
	ULONGLONG CurrentPosition;
	ULONGLONG TargetPosition;
	HRESULT Result;

	if (ComStream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	if (Origin > 2) {
		return E_INVALIDARG;
	}

	if (Origin == 1) {
		Result = KxuBackendGetPosition(
			ComStream->Backend, &CurrentPosition);

		if (FAILED(Result)) {
			return Result;
		}

		//
		// The addition wraps around correctly for negative moves.
		//

		TargetPosition = CurrentPosition + (ULONGLONG) Move.QuadPart;
	} else if (Origin == 2) {
		ULONGLONG Size;

		Result = KxuBackendGetSize(ComStream->Backend, &Size);

		if (FAILED(Result)) {
			return Result;
		}

		TargetPosition = Size + (ULONGLONG) Move.QuadPart;
	} else {
		TargetPosition = (ULONGLONG) Move.QuadPart;
	}

	Result = KxuBackendSeek(ComStream->Backend, TargetPosition);

	if (FAILED(Result)) {
		return Result;
	}

	if (NewPosition != NULL) {
		NewPosition->QuadPart = TargetPosition;
	}

	return S_OK;
}

STATIC HRESULT STDMETHODCALLTYPE ComStreamSetSize(
	IN      PKXU_ISTREAM            ComStream,
	IN      ULARGE_INTEGER          NewSize)
{
	if (ComStream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	return KxuBackendSetSize(ComStream->Backend, NewSize.QuadPart);
}

//
// IStream::CopyTo is not needed by the interop callers of this module.
//

STATIC HRESULT STDMETHODCALLTYPE ComStreamCopyTo(
	IN      PKXU_ISTREAM            ComStream,
	IN      PVOID                   TargetStream,
	IN      ULARGE_INTEGER          Count,
	OUT     PULARGE_INTEGER         ActualRead,
	OUT     PULARGE_INTEGER         ActualWritten)
{
	UNREFERENCED_PARAMETER(ComStream);
	UNREFERENCED_PARAMETER(TargetStream);
	UNREFERENCED_PARAMETER(Count);

	if (ActualRead != NULL) {
		ActualRead->QuadPart = 0;
	}

	if (ActualWritten != NULL) {
		ActualWritten->QuadPart = 0;
	}

	return E_NOTIMPL;
}

//
// IStream::Commit flushes the backend.
//

STATIC HRESULT STDMETHODCALLTYPE ComStreamCommit(
	IN      PKXU_ISTREAM            ComStream,
	IN      DWORD                   CommitFlags)
{
	UNREFERENCED_PARAMETER(CommitFlags);

	if (ComStream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	return KxuBackendFlush(ComStream->Backend);
}

STATIC HRESULT STDMETHODCALLTYPE ComStreamRevert(
	IN      PKXU_ISTREAM            ComStream)
{
	UNREFERENCED_PARAMETER(ComStream);
	return E_NOTIMPL;
}

STATIC HRESULT STDMETHODCALLTYPE ComStreamLockRegion(
	IN      PKXU_ISTREAM            ComStream,
	IN      ULARGE_INTEGER          Offset,
	IN      ULARGE_INTEGER          Count,
	IN      DWORD                   LockType)
{
	UNREFERENCED_PARAMETER(ComStream);
	UNREFERENCED_PARAMETER(Offset);
	UNREFERENCED_PARAMETER(Count);
	UNREFERENCED_PARAMETER(LockType);

	return E_NOTIMPL;
}

STATIC HRESULT STDMETHODCALLTYPE ComStreamUnlockRegion(
	IN      PKXU_ISTREAM            ComStream,
	IN      ULARGE_INTEGER          Offset,
	IN      ULARGE_INTEGER          Count,
	IN      DWORD                   LockType)
{
	UNREFERENCED_PARAMETER(ComStream);
	UNREFERENCED_PARAMETER(Offset);
	UNREFERENCED_PARAMETER(Count);
	UNREFERENCED_PARAMETER(LockType);

	return E_NOTIMPL;
}

//
// IStream::Stat. The STATSTG layout matches the OLE one; the name is not
// returned (the projection frees it with CoTaskMemFree if the caller did
// not pass STATFLAG_NONAME, which is safe for a NULL name).
//

STATIC HRESULT STDMETHODCALLTYPE ComStreamStat(
	IN      PKXU_ISTREAM            ComStream,
	OUT     PVOID                   Statistics,
	IN      DWORD                   StatFlags)
{
	PKXU_STATSTG Stat;
	ULONGLONG Size;
	HRESULT Result;

	UNREFERENCED_PARAMETER(StatFlags);

	if (Statistics == NULL) {
		return E_POINTER;
	}

	if (ComStream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	Stat = (PKXU_STATSTG) Statistics;
	RtlZeroMemory(Stat, sizeof(KXU_STATSTG));

	Stat->Type = KXU_STGTY_STREAM;
	Stat->grfMode = (ComStream->Backend->AccessMode == 1) ?
		KXU_STGM_READWRITE : KXU_STGM_READ;

	Result = KxuBackendGetSize(ComStream->Backend, &Size);

	if (SUCCEEDED(Result)) {
		Stat->cbSize.QuadPart = Size;
	}

	return Result;
}

//
// IStream::Clone produces a stream with an independent file position.
//

STATIC HRESULT STDMETHODCALLTYPE ComStreamClone(
	IN      PKXU_ISTREAM            ComStream,
	OUT     PVOID                   *ClonedStream)
{
	PKXU_BACKEND ClonedBackend;
	PKXU_ISTREAM NewComStream;
	HRESULT Result;

	if (ClonedStream == NULL) {
		return E_POINTER;
	}

	*ClonedStream = NULL;

	if (ComStream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	Result = KxuBackendClone(ComStream->Backend, &ClonedBackend);

	if (FAILED(Result)) {
		return Result;
	}

	Result = KxuComStreamCreate(ClonedBackend, &NewComStream);
	KxuBackendRelease(ClonedBackend);

	if (FAILED(Result)) {
		return Result;
	}

	*ClonedStream = NewComStream;
	return S_OK;
}

STATIC HRESULT KxuComStreamCreate(
	IN      PKXU_BACKEND    Backend,
	OUT     PKXU_ISTREAM    *OutComStream)
{
	PKXU_ISTREAM NewComStream;

	ASSERT (Backend != NULL);

	*OutComStream = NULL;

	NewComStream = (PKXU_ISTREAM) HeapAlloc(
		GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(KXU_ISTREAM));

	if (NewComStream == NULL) {
		return E_OUTOFMEMORY;
	}

	NewComStream->lpVtbl = &KxuComStreamVtbl;
	NewComStream->RefCount = 1;
	NewComStream->Backend = KxuBackendAddRef(Backend);

	*OutComStream = NewComStream;
	return S_OK;
}

///////////////////////////////////////////////////////////////////////////////
// Exported functions
///////////////////////////////////////////////////////////////////////////////

//
// Creates an IRandomAccessStream over a file. accessMode is a
// FileAccessMode value: 0 (Read) or 1 (ReadWrite).
//

KXUSERAPI HRESULT WINAPI CreateRandomAccessStreamOnFile(
	IN      PCWSTR                  FilePath,
	IN      ULONG                   AccessMode,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Stream)
{
	PKXU_BACKEND Backend;
	PKXU_STREAM NewStream;
	HRESULT Result;

	if (Stream == NULL) {
		return E_POINTER;
	}

	*Stream = NULL;

	if (FilePath == NULL || AccessMode > 1) {
		return E_INVALIDARG;
	}

	Result = KxuBackendCreateForFile(FilePath, AccessMode, &Backend);

	if (FAILED(Result)) {
		return Result;
	}

	Result = KxuStreamCreate(Backend, &NewStream);

	//
	// The creation takes its own reference on the backend.
	//

	KxuBackendRelease(Backend);

	if (FAILED(Result)) {
		return Result;
	}

	//
	// The QueryInterface reference is handed to the caller; the creation
	// reference held by this function is consumed by it. On failure the
	// creation reference is the only one, and the object is freed.
	//

	Result = StreamQueryInterface(NewStream, RefIID, Stream);
	StreamRelease(NewStream);

	return Result;
}

//
// Creates an IRandomAccessStream over the caller's OLE IStream.
// options is a BSOS_OPTIONS value; both values behave identically for
// this implementation.
//

KXUSERAPI HRESULT WINAPI CreateRandomAccessStreamOverStream(
	IN      PVOID                   ComStream,
	IN      ULONG                   Options,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  Stream)
{
	PKXU_BACKEND Backend;
	PKXU_STREAM NewStream;
	HRESULT Result;

	UNREFERENCED_PARAMETER(Options);

	if (Stream == NULL) {
		return E_POINTER;
	}

	*Stream = NULL;

	if (ComStream == NULL) {
		return E_INVALIDARG;
	}

	Result = KxuBackendCreateForStream(ComStream, &Backend);

	if (FAILED(Result)) {
		return Result;
	}

	Result = KxuStreamCreate(Backend, &NewStream);

	//
	// The creation takes its own reference on the backend (which also
	// holds the reference on the caller's IStream).
	//

	KxuBackendRelease(Backend);

	if (FAILED(Result)) {
		return Result;
	}

	Result = StreamQueryInterface(NewStream, RefIID, Stream);
	StreamRelease(NewStream);

	return Result;
}

//
// Creates an OLE IStream over an IRandomAccessStream. Streams produced by
// this module are unwrapped through their backend, which gives the new
// stream an independent file position. Foreign IRandomAccessStream
// implementations cannot be driven synchronously on Windows 7, so they are
// rejected with E_NOTIMPL.
//

KXUSERAPI HRESULT WINAPI CreateStreamOverRandomAccessStream(
	IN      PVOID                   RandomAccessStream,
	IN      REFIID                  RefIID,
	OUT     PPVOID                  ComStream)
{
	PKXU_STREAM Stream;
	PKXU_BACKEND ClonedBackend;
	PKXU_ISTREAM NewComStream;
	HRESULT Result;

	if (ComStream == NULL) {
		return E_POINTER;
	}

	*ComStream = NULL;

	if (RandomAccessStream == NULL) {
		return E_INVALIDARG;
	}

	if (((PKXU_STREAM) RandomAccessStream)->lpVtbl !=
		&KxuRasVtbl) {

		//
		// This is not a stream produced by this module.
		//

		KexLogWarningEvent(
				L"CreateStreamOverRandomAccessStream: the caller passed an "
				L"IRandomAccessStream which was not created by kxuser. Windows 7 "
				L"cannot drive a foreign stream implementation synchronously, so "
				L"the call fails with E_NOTIMPL.");

		return E_NOTIMPL;
	}

	Stream = (PKXU_STREAM) RandomAccessStream;

	if (Stream->Backend == NULL) {
		return KXU_RO_E_CLOSED;
	}

	Result = KxuBackendClone(Stream->Backend, &ClonedBackend);

	if (FAILED(Result)) {
		return Result;
	}

	Result = KxuComStreamCreate(ClonedBackend, &NewComStream);
	KxuBackendRelease(ClonedBackend);

	if (FAILED(Result)) {
		return Result;
	}

	//
	// The QueryInterface reference is handed to the caller; the creation
	// reference held by this function is consumed by it.
	//

	Result = ComStreamQueryInterface(NewComStream, RefIID, ComStream);
	ComStreamRelease(NewComStream);

	return Result;
}
