///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     datapdf.c
//
// Abstract:
//
//     Implements the PdfCreateRenderer export of windows.data.pdf.dll.
//
//     Windows.Data.Pdf.dll is a Windows 8+ WinRT DLL which does not exist on
//     Windows 7. Applications which statically import its one Win32 interop
//     export, PdfCreateRenderer (for example NoteCraft, whose print pipeline
//     is built on the winprint crate and the Rust "windows" crate's
//     Win32_System_WinRT_Pdf feature), fail to start with the error:
//
//       The program can't start because windows.data.pdf.dll is missing
//       from your computer.
//
//     VxKex rewrites the windows.data.pdf.dll import to kx (see
//     redirects.h), so this export makes such applications start again.
//
//     The real PdfCreateRenderer wraps an IDXGIDevice into an
//     IPdfRendererNative object which can rasterize PDF pages (through the
//     Windows.Data.Pdf WinRT machinery) onto Direct2D/DXGI surfaces.
//     Reimplementing the PDF renderer is out of scope, so this stub fails
//     gracefully: the export resolves the import, and the application
//     receives an error when it actually tries to render a PDF through the
//     Windows.Data.Pdf API (printing falls back to an error dialog rather
//     than the application failing to start).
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

KXMIAPI HRESULT WINAPI Ext_PdfCreateRenderer(
	IN	PPVOID	Device OPTIONAL,
	OUT	PPVOID	Renderer)
{
	//
	// Device is an IDXGIDevice; Renderer receives the IPdfRendererNative
	// interface pointer. Both are opaque to this stub.
	//

	if (Renderer != NULL) {
		*Renderer = NULL;
	}

	KexLogDetailEvent(
		L"PdfCreateRenderer was called. The Windows.Data.Pdf renderer is not "
		L"available on Windows 7, so the PDF rendering request has failed.");

	UNREFERENCED_PARAMETER(Device);

	return E_NOTIMPL;
}
