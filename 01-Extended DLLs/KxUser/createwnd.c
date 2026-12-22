///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     createwnd.c
//
// Abstract:
//
//     Extended window creation.
//
//     WS_EX_NOREDIRECTIONBITMAP (0x02000000) is a Windows 8+ extended
//     window style which requests that a window be created without the
//     legacy redirection surface, for windows whose content is presented
//     through DirectComposition. Windows 7's user32 does not know the
//     style and rejects it, so CreateWindowExW fails with
//     ERROR_INVALID_PARAMETER and the application dies at window creation.
//     Zed's GPUI window creation (CreateWindowExW with
//     WS_EX_NOREDIRECTIONBITMAP unless DirectComposition is disabled) fails
//     this way with 0x80070057.
//
//     KxUser removes the style before forwarding the call to the real
//     user32 implementation; the window then renders through the legacy
//     redirection surface, which is the only presentation path Windows 7
//     has. Each removal is logged so that it is visible in VxlView.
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
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxuserp.h"

#ifndef WS_EX_NOREDIRECTIONBITMAP
#define WS_EX_NOREDIRECTIONBITMAP 0x02000000L
#endif

KXUSERAPI HWND WINAPI Ext_CreateWindowExW(
		IN	DWORD	ExStyle,
		IN	PCWSTR	ClassName,
		IN	PCWSTR	WindowName OPTIONAL,
		IN	DWORD	Style,
		IN	int	X,
		IN	int	Y,
		IN	int	Width,
		IN	int	Height,
		IN	HWND	Parent OPTIONAL,
		IN	HMENU	Menu OPTIONAL,
		IN	HINSTANCE Instance OPTIONAL,
		IN	PVOID	CreateParam OPTIONAL)
{
	STATIC BOOLEAN LoggedHookActive = FALSE;

	//
	// Windows 7 has no WS_EX_NOREDIRECTIONBITMAP; KxUser removes it before
	// the call reaches the real user32. The first call also writes a marker
	// event into the VxKex log, so that a log taken from a machine where
	// window creation still fails shows immediately whether this interposed
	// CreateWindowExW (patch 0012/0013) is actually deployed in that
	// process, or whether a stale kxuser.dll without the hook is loaded.
	//

	if (!LoggedHookActive) {
		LoggedHookActive = TRUE;

		KexLogInformationEvent(
			L"KxUser is interposing CreateWindowExW in this process; the "
			L"Windows 8+ style WS_EX_NOREDIRECTIONBITMAP will be removed "
			L"when it is seen.");
	}

	if (ExStyle & WS_EX_NOREDIRECTIONBITMAP) {
		ExStyle &= ~((DWORD) WS_EX_NOREDIRECTIONBITMAP);

		KexLogInformationEvent(
			L"CreateWindowExW: removed the Windows 8+ extended style "
			L"WS_EX_NOREDIRECTIONBITMAP from the window of class \"%ws\" "
			L"because Windows 7 cannot create a window with it. The window "
			L"renders through the legacy redirection surface instead.",
			ClassName);
	}

	return CreateWindowExW(
		ExStyle,
		ClassName,
		WindowName,
		Style,
		X,
		Y,
		Width,
		Height,
		Parent,
		Menu,
		Instance,
		CreateParam);
}
