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
// not, LoadLibraryW loads it - the DLL rewrite only rewrites import-table
// names in place (dllrewrt.c in KexDll), so a runtime load always resolves
// the genuine uxtheme.dll, the same way KxMi's audio.c resolves the real
// ole32.dll.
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

#ifdef _M_X64

//
// Forwarders to the genuine uxtheme.dll, generated from the uxtheme.dll
// export table of Windows 10 19041. The uxtheme export set only ever grows
// from one Windows version to the next, so this table is a superset of the
// Windows 7 one; forwarding an export which Windows 7 does not have is
// harmless - it only matters if something imports it, and in that case the
// outcome is the same as before the redirection. OpenThemeDataForDpi,
// implemented above, is the one deliberate omission.
//
// Like the user32/shlwapi forwarders in forwards.c, these are emitted for
// the 64-bit build only, matching the rest of the kxuser export surface.
//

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
#pragma comment(linker, "/EXPORT:OpenThemeData=uxtheme.OpenThemeData")
#pragma comment(linker, "/EXPORT:OpenThemeDataEx=uxtheme.OpenThemeDataEx")
#pragma comment(linker, "/EXPORT:SetThemeAppProperties=uxtheme.SetThemeAppProperties")
#pragma comment(linker, "/EXPORT:SetWindowTheme=uxtheme.SetWindowTheme")
#pragma comment(linker, "/EXPORT:SetWindowThemeAttribute=uxtheme.SetWindowThemeAttribute")
#pragma comment(linker, "/EXPORT:ThemeInitApiHook=uxtheme.ThemeInitApiHook")
#pragma comment(linker, "/EXPORT:UpdatePanningFeedback=uxtheme.UpdatePanningFeedback")

#endif
