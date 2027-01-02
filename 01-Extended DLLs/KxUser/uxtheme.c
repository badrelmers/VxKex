///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     uxtheme.c
//
// Abstract:
//
//     The uxtheme.dll additions. uxtheme.dll exists on Windows 7, but its
//     newer exports do not - most notably OpenThemeDataForDpi, added in
//     Windows 10 1607 for per-monitor-DPI themes. Applications which
//     import it statically (Chromium and Electron - VS Code and its
//     forks, e.g. rscode) then die during process initialization with
//     STATUS_ENTRYPOINT_NOT_FOUND: "The procedure entry point
//     OpenThemeDataForDpi could not be located in the dynamic link
//     library uxtheme.dll", surfaced as a hard error in the VxKex log.
//
//     VxKex rewrites the uxtheme.dll import to kxuser (see
//     KexDll/redirects.h), the same treatment mmdevapi.dll gets for
//     ActivateAudioInterfaceAsync. kxuser forwards every uxtheme export
//     which predates Windows 10 to the genuine uxtheme.dll, and
//     implements OpenThemeDataForDpi on top of OpenThemeData: Windows 7
//     themes are never scaled per monitor, so the DPI argument has no
//     observable meaning and is ignored.
//
//     0050: the forwarders used to be emitted for the 64-bit build only
//     ("matching the rest of the kxuser export surface"), which left the
//     32-bit kxuser with OpenThemeDataForDpi as its ONLY uxtheme export.
//     A 32-bit Chromium (Chrome 110 x32) delay-loads uxtheme.dll; the
//     delay-load rewrite (0039) hands it kxuser, and the resolution of
//     OpenThemeData then fails with STATUS_ENTRY_POINT_NOT_FOUND - the
//     browser CHECK-crashes on the first native-UI operation that needs
//     a theme handle (opening a page, opening a menu). The forwarders
//     are now emitted for both bitnesses, and the two entry points every
//     themed application resolves first - OpenThemeData and
//     OpenThemeDataEx - are real functions so they can never fail to
//     resolve, regardless of how the caller binds them.
//
// Author:
//
//     badrelmers (24-Dec-2026)
//
// Environment:
//
//     Win32
//
// Revision History:
//
//     badrelmers              24-Dec-2026  Initial creation.
//     badrelmers              29-Dec-2026  0050: forwarders for both
//                                           bitnesses; real OpenThemeData
//                                           and OpenThemeDataEx.
//     badrelmers              30-Dec-2026  0057: corrected the resolution
//                                           explanation (dynamic loads are
//                                           rewritten in general; kxuser's
//                                           own kernel32 calls are not).
//     badrelmers              02-Jan-2027  0066: the uxtheme dark-mode
//                                           family, implemented and pinned
//                                           at the real uxtheme ordinals -
//                                           the fix for the API-spoof crash
//                                           of Chrome 159 (the ordinal
//                                           lookup used to land on an
//                                           arbitrary user32 forwarder
//                                           with a different calling
//                                           convention).
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxuserp.h"

//
// uxtheme.h is deliberately kept out of this project (see the _UXTHEME_H_
// guard in buildcfg.h), so the theme handle type is declared here. It
// matches the uxtheme.h declaration exactly.
//

typedef HANDLE HTHEME;

//
// OpenThemeDataForDpi (uxtheme.dll, Windows 10 1607+). On Windows 10 this
// opens a theme handle rendered for the given DPI. Windows 7 visual styles
// are not scaled per monitor, so the faithful emulation is the ordinary
// OpenThemeData result; the DPI parameter is ignored. The real
// OpenThemeData is resolved from the genuine uxtheme.dll - normally it is
// already loaded, because the other uxtheme imports of the redirected
// application resolve through the forwarders below and load it; if it is
// not, LoadLibraryW loads it.
//
// Why these runtime loads get the GENUINE uxtheme.dll (0057, correcting
// the older claim that "a runtime load always resolves the genuine DLL"):
// dynamic loads and handle lookups ARE rewritten in general - an
// application's GetModuleHandleW/LoadLibraryW("uxtheme.dll") goes through
// kxbase's Ext_ wrappers (module.c), which set the
// KexLdrShouldRewriteDll TEB flag, and kernel32's own ntdll import is
// rewritten to kxnt, so the request lands in KexDll's
// KexLdrGetDllHandleEx/KexLdrLoadDll - where the flag makes it rewrite
// uxtheme.dll to kxuser. But this code runs inside kxuser, a VxKex
// extended DLL whose imports are never rewritten: it calls kernel32
// DIRECTLY, without any Ext_ wrapper and without setting the flag. The
// request still lands in KexDll (kernel32 -> kxnt -> KexLdr*), but the
// flag is clear and the return address sits inside kernel32 - a Windows
// module, which the dynamic-rewrite logic exempts
// (KexShouldRewriteDynamicImportsOfDll). No rewrite happens, and the
// genuine uxtheme.dll resolves. (This is also why the forwarder list
// below must exist for both bitnesses: the *application's* uxtheme
// lookups are NOT exempt - they get kxuser.)
//

HTHEME WINAPI OpenThemeDataForDpi(
        IN      HWND    Window,
        IN      LPCWSTR ClassList,
        IN      UINT    Dpi)
{
        HTHEME (WINAPI * OpenThemeDataProc) (HWND, LPCWSTR);
        HMODULE Uxtheme;

        UNREFERENCED_PARAMETER(Dpi);

        Uxtheme = GetModuleHandleW(L"uxtheme.dll");

        if (Uxtheme == NULL) {
                Uxtheme = LoadLibraryW(L"uxtheme.dll");

                if (Uxtheme == NULL) {
                        SetLastError(ERROR_MOD_NOT_FOUND);
                        return NULL;
                }
        }

        OpenThemeDataProc = (HTHEME (WINAPI *) (HWND, LPCWSTR))
                GetProcAddress(Uxtheme, "OpenThemeData");

        if (OpenThemeDataProc == NULL) {
                SetLastError(ERROR_PROC_NOT_FOUND);
                return NULL;
        }

        return OpenThemeDataProc(Window, ClassList);
}

//
// OpenThemeData and OpenThemeDataEx (uxtheme.dll, Windows XP+). These are
// the first two uxtheme functions every themed application resolves, and
// the ones whose resolution failure is fatal for Chromium (the delay-load
// CHECK in the browser process). They are implemented as real functions -
// not forwarders - so that the export always exists in the export table
// of both bitnesses of kxuser and can never fail to resolve, no matter
// which path the caller uses to bind it (static import, delay import or
// a runtime GetProcAddress). The real uxtheme.dll is resolved the same
// way OpenThemeDataForDpi above does it.
//

HTHEME WINAPI OpenThemeData(
        IN      HWND    Window,
        IN      LPCWSTR ClassList)
{
        HTHEME (WINAPI * OpenThemeDataProc) (HWND, LPCWSTR);
        HMODULE Uxtheme;

        Uxtheme = GetModuleHandleW(L"uxtheme.dll");

        if (Uxtheme == NULL) {
                Uxtheme = LoadLibraryW(L"uxtheme.dll");

                if (Uxtheme == NULL) {
                        SetLastError(ERROR_MOD_NOT_FOUND);
                        return NULL;
                }
        }

        OpenThemeDataProc = (HTHEME (WINAPI *) (HWND, LPCWSTR))
                GetProcAddress(Uxtheme, "OpenThemeData");

        if (OpenThemeDataProc == NULL) {
                SetLastError(ERROR_PROC_NOT_FOUND);
                return NULL;
        }

        return OpenThemeDataProc(Window, ClassList);
}

HTHEME WINAPI OpenThemeDataEx(
        IN      HWND    Window,
        IN      LPCWSTR ClassList,
        IN      DWORD   Flags)
{
        HTHEME (WINAPI * OpenThemeDataExProc) (HWND, LPCWSTR, DWORD);
        HMODULE Uxtheme;

        Uxtheme = GetModuleHandleW(L"uxtheme.dll");

        if (Uxtheme == NULL) {
                Uxtheme = LoadLibraryW(L"uxtheme.dll");

                if (Uxtheme == NULL) {
                        SetLastError(ERROR_MOD_NOT_FOUND);
                        return NULL;
                }
        }

        OpenThemeDataExProc = (HTHEME (WINAPI *) (HWND, LPCWSTR, DWORD))
                GetProcAddress(Uxtheme, "OpenThemeDataEx");

        if (OpenThemeDataExProc == NULL) {
                SetLastError(ERROR_PROC_NOT_FOUND);
                return NULL;
        }

        return OpenThemeDataExProc(Window, ClassList, Flags);
}

//
// Forwarders to the genuine uxtheme.dll, generated from the uxtheme.dll
// export table of Windows 10 19041. The uxtheme export set only ever grows
// from one Windows version to the next, so this table is a superset of the
// Windows 7 one; forwarding an export which Windows 7 does not have is
// harmless - it only matters if something imports it, and in that case the
// outcome is the same as before the redirection. OpenThemeDataForDpi,
// OpenThemeData and OpenThemeDataEx, implemented above, are the three
// deliberate omissions.
//
// 0050: these used to be emitted for the 64-bit build only; they are now
// emitted for both bitnesses. A forwarder is a pure export-table string -
// there is no code, so nothing is bitness-specific about it, and the
// 32-bit kxuser needs them just as much: the DLL rewrite maps uxtheme.dll
// to kxuser for 32-bit applications too (Chrome x32 dying on its first
// OpenThemeData resolution was the evidence).
//

//
// 0066: The uxtheme dark-mode family (Windows 10 1809+). These exports do
// not exist by name in any uxtheme.dll - Windows exposes them by ORDINAL
// only - and that is exactly how Chromium 118 and newer (and every
// Electron application) resolves them: base/win/dark_mode_support.cc
// calls GetProcAddress(uxtheme, MAKEINTRESOURCE(133)) for
// AllowDarkModeForWindow and MAKEINTRESOURCE(135) for SetPreferredAppMode,
// but only when the reported OS version is Windows 10 RS5 (1809) or newer.
//
// That version gate is why the whole family never mattered under VxKex
// until the version spoof: with the real Windows 7 version reported,
// Chromium never resolves these ordinals at all. With the spoof active,
// it does - and PinSystemLibrary("uxtheme.dll") is redirected to kxuser
// (module.c sets the rewrite flag, see the 0057 comment above), so the
// ordinal lookups ran against KXUSER's export table. kxuser's ordinals
// are auto-assigned in declaration order (the def file entries first,
// then the uxtheme and user32 forwarder pragmas), which has nothing in
// common with uxtheme's real ordinal space - so Chromium's ordinals 133
// and 135 landed on two arbitrary USER32 FORWARDERS (a crash dump shows
// AllowDarkModeForWindow resolving to user32!CallWindowProcW and
// SetPreferredAppMode to user32!CascadeChildWindows).
//
// The consequence was the long-standing "version spoof crashes Chrome"
// bug: Chromium calls SetPreferredAppMode(kAllowDark=1) - one argument -
// but CascadeChildWindows is the legacy two-argument cascade API
// (HWND, UINT), so it returned with RET 8 instead of RET 4, leaving the
// stack pointer four bytes too high. Every later zero-argument call then
// pushed its return address into a local that held the startup object
// pointer, the last such call left its own return address in its place,
// and the observer-installation routine dereferenced code bytes as an
// object pointer - the deterministic C0000005 at chrome.dll+0x16A2D7F
// reading 0x12D82 (the relative-displacement bytes of an unrelated CALL
// instruction) in every captured spoof crash.
//
// The fix has two halves. This file implements the family and exports it
// BY NAME through kxuser.def. The ordinal lookups are translated to
// those names in KxBase's Ext_GetProcAddress (see KxBase/module.c) - the
// chokepoint every application GetProcAddress already flows through.
// Ordinal pins in the def file were tried first and CANNOT work: the
// ~2350 forwarder pragmas occupy a contiguous auto-assigned ordinal
// range covering 104-135, and a pinned ordinal inside that range is a
// duplicate (LNK1121). The name probe in Ext_GetProcAddress doubles as
// the module identity check - only kxuser exports these names (the real
// uxtheme.dll exposes the family by ordinal only), so lookups against
// any other module fall through to the plain ordinal query unchanged.
//
// Windows 7 has no immersive dark mode, so the semantics are benign
// defaults: no policy to refresh, apps do not use dark mode, and every
// "allow dark mode" request succeeds harmlessly (Chromium only uses
// these as hints).
//
// AllowDarkModeForApp (also ordinal 135 on RS5 builds, before 19H1
// renamed it SetPreferredAppMode) is deliberately not exported: no
// VxKex configuration can report an RS5-but-not-19H1 version (the Win10
// spoof is 19045, the Win11 spoof 22000 - both 19H1+), so Chromium
// always takes the SetPreferredAppMode path.
//

STATIC ULONG KxUserPreferredAppMode;

//
// RefreshImmersiveColorPolicyState (uxtheme ordinal 104). Nothing to
// refresh on Windows 7; callers re-read their cached colors afterwards,
// which keeps working.
//

VOID WINAPI Ext_RefreshImmersiveColorPolicyState(
	VOID)
{
}

//
// ShouldAppsUseDarkMode (uxtheme ordinal 132). Windows 7 has no system
// dark mode, so the answer is no.
//

BOOL WINAPI Ext_ShouldAppsUseDarkMode(
	VOID)
{
	return FALSE;
}

//
// AllowDarkModeForWindow (uxtheme ordinal 133). The request is
// acknowledged; the window simply never renders dark on Windows 7.
//

BOOL WINAPI Ext_AllowDarkModeForWindow(
	IN		HWND	Window,
	IN		BOOL	Allow)
{
	UNREFERENCED_PARAMETER(Window);
	UNREFERENCED_PARAMETER(Allow);

	return TRUE;
}

//
// SetPreferredAppMode (uxtheme ordinal 135). The mode is remembered (and
// reported as the previous mode, like the real API does); it makes no
// difference to anything on Windows 7.
//

ULONG WINAPI Ext_SetPreferredAppMode(
	IN		ULONG	AppMode)
{
	ULONG PreviousMode;

	PreviousMode = KxUserPreferredAppMode;
	KxUserPreferredAppMode = AppMode;

	return PreviousMode;
}


#pragma comment(linker, "/EXPORT:BeginBufferedAnimation=uxtheme.BeginBufferedAnimation")
#pragma comment(linker, "/EXPORT:BeginBufferedPaint=uxtheme.BeginBufferedPaint")
#pragma comment(linker, "/EXPORT:BeginPanningFeedback=uxtheme.BeginPanningFeedback")
#pragma comment(linker, "/EXPORT:BufferedPaintClear=uxtheme.BufferedPaintClear")
#pragma comment(linker, "/EXPORT:BufferedPaintInit=uxtheme.BufferedPaintInit")
#pragma comment(linker, "/EXPORT:BufferedPaintRenderAnimation=uxtheme.BufferedPaintRenderAnimation")
#pragma comment(linker, "/EXPORT:BufferedPaintSetAlpha=uxtheme.BufferedPaintSetAlpha")
#pragma comment(linker, "/EXPORT:BufferedPaintStopAllAnimations=uxtheme.BufferedPaintStopAllAnimations")
#pragma comment(linker, "/EXPORT:BufferedPaintUnInit=uxtheme.BufferedPaintUnInit")
#pragma comment(linker, "/EXPORT:CloseThemeData=uxtheme.CloseThemeData")
#pragma comment(linker, "/EXPORT:DllCanUnloadNow=uxtheme.DllCanUnloadNow")
#pragma comment(linker, "/EXPORT:DllGetActivationFactory=uxtheme.DllGetActivationFactory")
#pragma comment(linker, "/EXPORT:DllGetClassObject=uxtheme.DllGetClassObject")
#pragma comment(linker, "/EXPORT:DrawThemeBackground=uxtheme.DrawThemeBackground")
#pragma comment(linker, "/EXPORT:DrawThemeBackgroundEx=uxtheme.DrawThemeBackgroundEx")
#pragma comment(linker, "/EXPORT:DrawThemeEdge=uxtheme.DrawThemeEdge")
#pragma comment(linker, "/EXPORT:DrawThemeIcon=uxtheme.DrawThemeIcon")
#pragma comment(linker, "/EXPORT:DrawThemeParentBackground=uxtheme.DrawThemeParentBackground")
#pragma comment(linker, "/EXPORT:DrawThemeParentBackgroundEx=uxtheme.DrawThemeParentBackgroundEx")
#pragma comment(linker, "/EXPORT:DrawThemeText=uxtheme.DrawThemeText")
#pragma comment(linker, "/EXPORT:DrawThemeTextEx=uxtheme.DrawThemeTextEx")
#pragma comment(linker, "/EXPORT:EnableThemeDialogTexture=uxtheme.EnableThemeDialogTexture")
#pragma comment(linker, "/EXPORT:EnableTheming=uxtheme.EnableTheming")
#pragma comment(linker, "/EXPORT:EndBufferedAnimation=uxtheme.EndBufferedAnimation")
#pragma comment(linker, "/EXPORT:EndBufferedPaint=uxtheme.EndBufferedPaint")
#pragma comment(linker, "/EXPORT:EndPanningFeedback=uxtheme.EndPanningFeedback")
#pragma comment(linker, "/EXPORT:GetBufferedPaintBits=uxtheme.GetBufferedPaintBits")
#pragma comment(linker, "/EXPORT:GetBufferedPaintDC=uxtheme.GetBufferedPaintDC")
#pragma comment(linker, "/EXPORT:GetBufferedPaintTargetDC=uxtheme.GetBufferedPaintTargetDC")
#pragma comment(linker, "/EXPORT:GetBufferedPaintTargetRect=uxtheme.GetBufferedPaintTargetRect")
#pragma comment(linker, "/EXPORT:GetColorFromPreference=uxtheme.GetColorFromPreference")
#pragma comment(linker, "/EXPORT:GetCurrentThemeName=uxtheme.GetCurrentThemeName")
#pragma comment(linker, "/EXPORT:GetImmersiveColorFromColorSetEx=uxtheme.GetImmersiveColorFromColorSetEx")
#pragma comment(linker, "/EXPORT:GetImmersiveUserColorSetPreference=uxtheme.GetImmersiveUserColorSetPreference")
#pragma comment(linker, "/EXPORT:GetThemeAnimationProperty=uxtheme.GetThemeAnimationProperty")
#pragma comment(linker, "/EXPORT:GetThemeAnimationTransform=uxtheme.GetThemeAnimationTransform")
#pragma comment(linker, "/EXPORT:GetThemeAppProperties=uxtheme.GetThemeAppProperties")
#pragma comment(linker, "/EXPORT:GetThemeBackgroundContentRect=uxtheme.GetThemeBackgroundContentRect")
#pragma comment(linker, "/EXPORT:GetThemeBackgroundExtent=uxtheme.GetThemeBackgroundExtent")
#pragma comment(linker, "/EXPORT:GetThemeBackgroundRegion=uxtheme.GetThemeBackgroundRegion")
#pragma comment(linker, "/EXPORT:GetThemeBitmap=uxtheme.GetThemeBitmap")
#pragma comment(linker, "/EXPORT:GetThemeBool=uxtheme.GetThemeBool")
#pragma comment(linker, "/EXPORT:GetThemeColor=uxtheme.GetThemeColor")
#pragma comment(linker, "/EXPORT:GetThemeDocumentationProperty=uxtheme.GetThemeDocumentationProperty")
#pragma comment(linker, "/EXPORT:GetThemeEnumValue=uxtheme.GetThemeEnumValue")
#pragma comment(linker, "/EXPORT:GetThemeFilename=uxtheme.GetThemeFilename")
#pragma comment(linker, "/EXPORT:GetThemeFont=uxtheme.GetThemeFont")
#pragma comment(linker, "/EXPORT:GetThemeInt=uxtheme.GetThemeInt")
#pragma comment(linker, "/EXPORT:GetThemeIntList=uxtheme.GetThemeIntList")
#pragma comment(linker, "/EXPORT:GetThemeMargins=uxtheme.GetThemeMargins")
#pragma comment(linker, "/EXPORT:GetThemeMetric=uxtheme.GetThemeMetric")
#pragma comment(linker, "/EXPORT:GetThemePartSize=uxtheme.GetThemePartSize")
#pragma comment(linker, "/EXPORT:GetThemePosition=uxtheme.GetThemePosition")
#pragma comment(linker, "/EXPORT:GetThemePropertyOrigin=uxtheme.GetThemePropertyOrigin")
#pragma comment(linker, "/EXPORT:GetThemeRect=uxtheme.GetThemeRect")
#pragma comment(linker, "/EXPORT:GetThemeStream=uxtheme.GetThemeStream")
#pragma comment(linker, "/EXPORT:GetThemeString=uxtheme.GetThemeString")
#pragma comment(linker, "/EXPORT:GetThemeSysBool=uxtheme.GetThemeSysBool")
#pragma comment(linker, "/EXPORT:GetThemeSysColor=uxtheme.GetThemeSysColor")
#pragma comment(linker, "/EXPORT:GetThemeSysColorBrush=uxtheme.GetThemeSysColorBrush")
#pragma comment(linker, "/EXPORT:GetThemeSysFont=uxtheme.GetThemeSysFont")
#pragma comment(linker, "/EXPORT:GetThemeSysInt=uxtheme.GetThemeSysInt")
#pragma comment(linker, "/EXPORT:GetThemeSysSize=uxtheme.GetThemeSysSize")
#pragma comment(linker, "/EXPORT:GetThemeSysString=uxtheme.GetThemeSysString")
#pragma comment(linker, "/EXPORT:GetThemeTextExtent=uxtheme.GetThemeTextExtent")
#pragma comment(linker, "/EXPORT:GetThemeTextMetrics=uxtheme.GetThemeTextMetrics")
#pragma comment(linker, "/EXPORT:GetThemeTimingFunction=uxtheme.GetThemeTimingFunction")
#pragma comment(linker, "/EXPORT:GetThemeTransitionDuration=uxtheme.GetThemeTransitionDuration")
#pragma comment(linker, "/EXPORT:GetUserColorPreference=uxtheme.GetUserColorPreference")
#pragma comment(linker, "/EXPORT:GetWindowTheme=uxtheme.GetWindowTheme")
#pragma comment(linker, "/EXPORT:HitTestThemeBackground=uxtheme.HitTestThemeBackground")
#pragma comment(linker, "/EXPORT:IsAppThemed=uxtheme.IsAppThemed")
#pragma comment(linker, "/EXPORT:IsCompositionActive=uxtheme.IsCompositionActive")
#pragma comment(linker, "/EXPORT:IsThemeActive=uxtheme.IsThemeActive")
#pragma comment(linker, "/EXPORT:IsThemeBackgroundPartiallyTransparent=uxtheme.IsThemeBackgroundPartiallyTransparent")
#pragma comment(linker, "/EXPORT:IsThemeDialogTextureEnabled=uxtheme.IsThemeDialogTextureEnabled")
#pragma comment(linker, "/EXPORT:IsThemePartDefined=uxtheme.IsThemePartDefined")
#pragma comment(linker, "/EXPORT:SetThemeAppProperties=uxtheme.SetThemeAppProperties")
#pragma comment(linker, "/EXPORT:SetWindowTheme=uxtheme.SetWindowTheme")
#pragma comment(linker, "/EXPORT:SetWindowThemeAttribute=uxtheme.SetWindowThemeAttribute")
#pragma comment(linker, "/EXPORT:ThemeInitApiHook=uxtheme.ThemeInitApiHook")
#pragma comment(linker, "/EXPORT:UpdatePanningFeedback=uxtheme.UpdatePanningFeedback")
