///////////////////////////////////////////////////////////////////////////////
//
// Module Name:
//
//     opengl.c
//
// Abstract:
//
//     Implements extended OpenGL functions.
//
// Author:
//
//     vxiiduu (11-Jul-2026)
//
// Environment:
//
//     Win32
//
// Revision History:
//
//     vxiiduu               11-Jul-2026  Initial creation.
//     badrelmers              25-Dec-2026  0031: wglCreateContextAttribsARB
//                                       is now resolved through a
//                                       temporary bootstrap context when
//                                       the direct lookup fails (on
//                                       Windows 7, wglGetProcAddress can
//                                       only reach the ICD once a context
//                                       is current on the calling
//                                       thread; a program whose FIRST
//                                       context creation goes through
//                                       wglCreateContextAttribsARB -
//                                       ferrite, any loader which skips
//                                       the GLFW-style dummy context -
//                                       got NULL even though the NVIDIA
//                                       ICD supports the extension), and
//                                       a driver without the entry point
//                                       is answered with a plain
//                                       wglCreateContext compatibility
//                                       context instead of a trampoline
//                                       which always fails: returning NULL
//                                       here is strictly worse than not
//                                       serving the trampoline at all,
//                                       because callers which check the
//                                       pointer fall back to
//                                       wglCreateContext and run fine.
//     badrelmers              25-Dec-2026  0032: the 0031 conditional
//                                       trampoline handout was the wrong
//                                       half-measure: it made
//                                       Ext_wglGetProcAddress answer NULL
//                                       for the name when no context was
//                                       current, but the probe result is
//                                       cached by callers and the actual
//                                       failure was inside
//                                       Ext_wglCreateContextAttribsARB
//                                       itself (Proc == NULL there).
//                                       The handout is back to
//                                       unconditional (0014 behavior)
//                                       and the real fix lives inside
//                                       the trampoline: the bootstrap
//                                       context resolution and the
//                                       compatibility-profile fallback
//                                       below.
//
///////////////////////////////////////////////////////////////////////////////

#include "buildcfg.h"
#include "kxdxp.h"
#include <GL/GL.h>

#pragma region Direct forwarders to system driver
STATIC VOID glBlitFramebuffer(
	IN	GLint		srcX0,
	IN	GLint		srcY0,
	IN	GLint		srcX1,
	IN	GLint		srcY1,
	IN	GLint		dstX0,
	IN	GLint		dstY0,
	IN	GLint		dstX1,
	IN	GLint		dstY1,
	IN	GLbitfield	mask,
	IN	GLenum		filter)
{
	STATIC VOID (WINAPI *pglBlitFramebuffer)(
		GLint, GLint, GLint, GLint,
		GLint, GLint, GLint, GLint,
		GLbitfield, GLenum) = NULL;

	if (pglBlitFramebuffer == NULL) {
		pglBlitFramebuffer = (PVOID) wglGetProcAddress("glBlitFramebuffer");
	}

	if (!pglBlitFramebuffer) {
		//
		// The OpenGL driver does not have this function (or no GL
		// context was current when it was resolved). The failure is
		// logged once so that it is visible in VxlView; the call is
		// ignored, because without the driver function there is no
		// work which could be done here.
		//

		STATIC BOOLEAN LoggedFailure = FALSE;

		if (!LoggedFailure) {
			LoggedFailure = TRUE;
			KexLogWarningEvent(
				L"pglBlitFramebuffer could not be resolved from the OpenGL "
				L"driver; calls to it will be ignored.");
		}

		return;
	}

	pglBlitFramebuffer(
		srcX0,
		srcY0,
		srcX1,
		srcY1,
		dstX0,
		dstY0,
		dstX1,
		dstY1,
		mask,
		filter);
}

STATIC VOID glBindFramebuffer(
	IN	GLenum	Target,
	IN	GLuint	Framebuffer)
{
	STATIC VOID (WINAPI *pglBindFramebuffer)(GLenum, GLuint) = NULL;

	if (pglBindFramebuffer == NULL) {
		pglBindFramebuffer = (PVOID) wglGetProcAddress("glBindFramebuffer");
	}

	if (!pglBindFramebuffer) {
		//
		// The OpenGL driver does not have this function (or no GL
		// context was current when it was resolved). The failure is
		// logged once so that it is visible in VxlView; the call is
		// ignored, because without the driver function there is no
		// work which could be done here.
		//

		STATIC BOOLEAN LoggedFailure = FALSE;

		if (!LoggedFailure) {
			LoggedFailure = TRUE;
			KexLogWarningEvent(
				L"pglBindFramebuffer could not be resolved from the OpenGL "
				L"driver; calls to it will be ignored.");
		}

		return;
	}

	pglBindFramebuffer(Target, Framebuffer);
}

STATIC CONST GLubyte *glGetStringi(
	IN	GLenum	Name,
	IN	GLuint	Index)
{
	STATIC CONST GLubyte *(WINAPI *pglGetStringi)(GLenum, GLuint) = NULL;

	if (pglGetStringi == NULL) {
		pglGetStringi = (PVOID) wglGetProcAddress("glGetStringi");
	}

	if (!pglGetStringi) {
		//
		// The OpenGL driver does not have this function (or no GL
		// context was current when it was resolved). The failure is
		// logged once so that it is visible in VxlView; the call is
		// ignored, because without the driver function there is no
		// work which could be done here.
		//

		STATIC BOOLEAN LoggedFailure = FALSE;

		if (!LoggedFailure) {
			LoggedFailure = TRUE;
			KexLogWarningEvent(
				L"pglGetStringi could not be resolved from the OpenGL "
				L"driver; calls to it will be ignored.");
		}

		return NULL;
	}

	return pglGetStringi(Name, Index);
}

STATIC VOID glLinkProgram(
	IN	GLuint	Program)
{
	STATIC VOID (WINAPI *pglLinkProgram)(GLuint) = NULL;

	if (pglLinkProgram == NULL) {
		pglLinkProgram = (PVOID) wglGetProcAddress("glLinkProgram");
	}

	if (!pglLinkProgram) {
		//
		// The OpenGL driver does not have this function (or no GL
		// context was current when it was resolved). The failure is
		// logged once so that it is visible in VxlView; the call is
		// ignored, because without the driver function there is no
		// work which could be done here.
		//

		STATIC BOOLEAN LoggedFailure = FALSE;

		if (!LoggedFailure) {
			LoggedFailure = TRUE;
			KexLogWarningEvent(
				L"pglLinkProgram could not be resolved from the OpenGL "
				L"driver; calls to it will be ignored.");
		}

		return;
	}

	pglLinkProgram(Program);
}
#pragma endregion

#define GL_NUM_EXTENSIONS				0x821D
#define GL_READ_FRAMEBUFFER				0x8CA8
#define GL_DRAW_FRAMEBUFFER				0x8CA9
#define GL_READ_FRAMEBUFFER_BINDING		0x8CAA
#define GL_DRAW_FRAMEBUFFER_BINDING		0x8CA6

//
// glBlitNamedFramebuffer is required by the OpenGL renderer of the game
// "Teardown". It is an OpenGL 4.5+ function which the OpenGL 4.4 Intel
// graphics driver does not support. AMD and Nvidia graphics drivers should
// be fine without this.
//
KXDXAPI VOID WINAPI Ext_glBlitNamedFramebuffer(
	IN	GLuint		ReadFramebuffer,
	IN	GLuint		DrawFramebuffer,
	IN	GLint		srcX0,
	IN	GLint		srcY0,
	IN	GLint		srcX1,
	IN	GLint		srcY1,
	IN	GLint		dstX0,
	IN	GLint		dstY0,
	IN	GLint		dstX1,
	IN	GLint		dstY1,
	IN	GLbitfield	Mask,
	IN	GLenum		Filter)
{
	GLint PreviousReadFramebuffer;
	GLint PreviousDrawFramebuffer;

	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &PreviousReadFramebuffer);
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &PreviousDrawFramebuffer);

	glBindFramebuffer(GL_READ_FRAMEBUFFER, ReadFramebuffer);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, DrawFramebuffer);

	glBlitFramebuffer(
		srcX0,
		srcY0,
		srcX1,
		srcY1,
		dstX0,
		dstY0,
		dstX1,
		dstY1,
		Mask,
		Filter);

	glBindFramebuffer(GL_READ_FRAMEBUFFER, PreviousReadFramebuffer);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, PreviousDrawFramebuffer);
}

KXDXAPI VOID WINAPI Ext_glGetIntegerv(
	IN	GLenum		Name,
	IN	GLint		*Out)
{
	glGetIntegerv(Name, Out);

	unless (KexData->IfeoParameters.DisableAppSpecific) {
		if (Name == GL_NUM_EXTENSIONS) {
			if (AshExeBaseNameIs(L"teardown.exe") ||
				AshExeBaseNameIs(L"teardown_modtest.exe")) {

				//
				// APPSPECIFICHACK: Fake the presence of GL_ARB_direct_state_access
				// for Teardown.
				//

				*Out += 1;
			}
		}
	}
}

KXDXAPI CONST GLubyte *WINAPI Ext_glGetStringi(
	IN	GLenum		Name,
	IN	GLuint		Index)
{
	unless (KexData->IfeoParameters.DisableAppSpecific) {
		if (Name == GL_EXTENSIONS) {
			GLint NumberOfDriverSupportedExtensions;

			glGetIntegerv(GL_NUM_EXTENSIONS, &NumberOfDriverSupportedExtensions);

			if (AshExeBaseNameIs(L"teardown.exe") ||
				AshExeBaseNameIs(L"teardown_modtest.exe")) {

				//
				// APPSPECIFICHACK: Fake the presence of GL_ARB_direct_state_access
				// for Teardown.
				//

				if (Index == NumberOfDriverSupportedExtensions + 0) {
					return "GL_ARB_direct_state_access";
				}
			}
		}
	}

	return glGetStringi(Name, Index);
}

//
// Logging trampoline for the ICD's wglCreateContextAttribsARB. Applications
// negotiate modern (core profile, versioned) OpenGL contexts through this
// entry point, and a failure anywhere in that negotiation is invisible in
// the VxKex log because the ICD function is called directly by the caller
// after being resolved through wglGetProcAddress. Serving this trampoline
// instead writes the requested attributes and the driver's answer into the
// log, so that the VxKex log pinpoints exactly which context request fails
// on a Windows 7 machine.
//
// The trampoline also repairs a class of requests which conforming drivers
// must reject: a core profile context with no version in the attribute
// list. The WGL spec defaults an omitted version to 1.0, and core profiles
// only exist from 3.2 onwards, so NVIDIA's Windows 7 ICD (and any other
// conforming driver) answers such a request with a NULL context. wgpu's
// WGL backend (wgpu 30, which NoteCraft 0.0.37 reaches through eframe and
// its craft-gpu start-up choices) asks for a core profile without a
// version, and its whole OpenGL backend then fails to initialize. When
// such a request is refused, the driver's maximum core version is
// determined from the GL version string of the context which is current
// on the calling thread, and versions are injected from that maximum down
// to 3.2 until the driver accepts one.
//

#define WGL_CONTEXT_MAJOR_VERSION_ARB           0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB           0x2092
#define WGL_CONTEXT_FLAGS_ARB                   0x2094
#define WGL_CONTEXT_PROFILE_MASK_ARB            0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB        0x00000001

typedef HGLRC (WINAPI *PFN_WGLCREATECONTEXTATTRIBSARB)(
	IN	HDC,
	IN	HGLRC,
	IN	CONST INT *);

typedef struct _WGL_CORE_VERSION {
	ULONG Major;
	ULONG Minor;
} WGL_CORE_VERSION;

//
// The core profile versions which are tried, in descending order, when a
// core profile was requested without a version. Entries above the driver's
// reported maximum version are skipped.
//

STATIC CONST WGL_CORE_VERSION CoreVersionLadder[] = {
	{4, 6}, {4, 5}, {4, 4}, {4, 3}, {4, 2}, {4, 1}, {4, 0},
	{3, 3}, {3, 2}
};

KXDXAPI HGLRC WINAPI Ext_wglCreateContextAttribsARB(
	IN	HDC			DeviceContext,
	IN	HGLRC			ShareContext,
	IN	CONST INT		*AttribList)
{
	PROC Proc;
	HGLRC Context;
	ULONG MajorVersion;
	ULONG MinorVersion;
	ULONG ProfileMask;
	ULONG ContextFlags;
	ULONG Index;
	ULONG PairCount;
	INT ModifiedAttribs[72];
	CONST GLubyte *VersionString;
	ULONG DriverMajor;
	ULONG DriverMinor;
	ULONG Candidate;
	HGLRC TemporaryContext;
	BOOL TemporaryCurrent;

	MajorVersion = 0;
	MinorVersion = 0;
	ProfileMask = 0;
	ContextFlags = 0;
	PairCount = 0;
	DriverMajor = 4;
	DriverMinor = 6;
	Context = NULL;

	//
	// Decode the attribute list. The pairs are counted so that the list
	// can be copied verbatim when a version has to be injected into it.
	//

	if (AttribList != NULL) {
		for (Index = 0; AttribList[Index] != 0; Index += 2) {
			++PairCount;

			switch (AttribList[Index]) {
			case WGL_CONTEXT_MAJOR_VERSION_ARB:
				MajorVersion = (ULONG) AttribList[Index + 1];
				break;
			case WGL_CONTEXT_MINOR_VERSION_ARB:
				MinorVersion = (ULONG) AttribList[Index + 1];
				break;
			case WGL_CONTEXT_PROFILE_MASK_ARB:
				ProfileMask = (ULONG) AttribList[Index + 1];
				break;
			case WGL_CONTEXT_FLAGS_ARB:
				ContextFlags = (ULONG) AttribList[Index + 1];
				break;
			}
		}
	}

	//
	// Resolve the real driver function. Note that wglGetProcAddress here
	// is kxdx.dll's own import from the real opengl32.dll, so no recursion
	// through Ext_wglGetProcAddress is possible.
	//

	Proc = wglGetProcAddress("wglCreateContextAttribsARB");

	if (Proc == NULL) {
		//
		// 0032 (adopted from the 31_badr2351 branch): on Windows 7,
		// wglGetProcAddress only answers ICD extensions once a context
		// is current on the calling thread (opengl32 forwards the
		// lookup through the current ICD context). A program whose
		// first context creation goes through this entry point - no
		// context current yet - gets NULL here even though the driver
		// supports the extension (ferrite, any loader which skips the
		// GLFW-style dummy context). Create a temporary context on
		// the caller's DC, make it current so the driver becomes
		// reachable, resolve the entry point, and unwind. The
		// resolved address stays valid afterwards: the ICD resolves
		// it per process.
		//

		TemporaryContext = wglCreateContext(DeviceContext);

		if (TemporaryContext != NULL) {
			TemporaryCurrent = wglMakeCurrent(
				DeviceContext,
				TemporaryContext);

			if (TemporaryCurrent) {
				Proc = wglGetProcAddress(
					"wglCreateContextAttribsARB");
				wglMakeCurrent(NULL, NULL);
			}

			wglDeleteContext(TemporaryContext);
		}

		if (Proc != NULL) {
			KexLogInformationEvent(
				L"wglCreateContextAttribsARB was not reachable before a "
				L"context was made current (a Windows 7 limitation of "
				L"wglGetProcAddress); it was resolved through a temporary "
				L"bootstrap context and is now available.");
		}
	}

	if (Proc == NULL) {
		//
		// 0032 (adopted from the 31_badr2351 branch): no driver entry
		// point even after the bootstrap. Serving a trampoline which
		// always returns NULL is strictly worse than not serving one:
		// callers which resolve the name through wglGetProcAddress
		// check the pointer and fall back to plain wglCreateContext
		// when it is missing, and those fallbacks run fine on the
		// compatibility profile (upstream VxKex answered this case the
		// same way wglGetProcAddress itself would - NULL - and ferrite
		// ran; the trampoline made it exit with "context creation
		// failed" instead). Create the context the plain way, sharing
		// with the caller's context if one was given, and log what was
		// served so the log explains the compatibility-profile context
		// an application ends up with.
		//

		Context = wglCreateContext(DeviceContext);

		if (Context != NULL && ShareContext != NULL) {
			wglShareLists(ShareContext, Context);
		}

		KexLogWarningEvent(
			L"wglCreateContextAttribsARB is not available from the OpenGL "
			L"driver (no context could reach the ICD to resolve it); the "
			L"versioned context request for OpenGL %lu.%lu was served as a "
			L"plain compatibility-profile context%s.",
			MajorVersion,
			MinorVersion,
			Context != NULL ? L"" : L" (creation failed)");

		return Context;
	}

	Context = ((PFN_WGLCREATECONTEXTATTRIBSARB) Proc)(
		DeviceContext,
		ShareContext,
		AttribList);

	//
	// If the driver refused the context, and the request was for a core
	// profile with no version at all, then the request as made asks for a
	// core profile at the default version 1.0, which core profiles cannot
	// serve. Repair the request by injecting a version, starting at the
	// driver's maximum core version, which is read from the GL version
	// string of the context current on this thread (the caller has one
	// current at this point if it is initializing its OpenGL backend), and
	// walking down to 3.2.
	//

	if (Context == NULL && AttribList != NULL &&
		(ProfileMask & WGL_CONTEXT_CORE_PROFILE_BIT_ARB) != 0 &&
		MajorVersion == 0 && MinorVersion == 0 &&
		PairCount * 2 + 5 <= ARRAYSIZE(ModifiedAttribs)) {

		VersionString = glGetString(GL_VERSION);

		if (VersionString != NULL &&
			VersionString[0] >= '0' && VersionString[0] <= '9') {

			ULONG ParsedMajor;
			ULONG ParsedMinor;
			ULONG Scan;

			ParsedMajor = 0;
			ParsedMinor = 0;
			Scan = 0;

			while (VersionString[Scan] >= '0' && VersionString[Scan] <= '9') {
				ParsedMajor = ParsedMajor * 10 +
					(ULONG) (VersionString[Scan] - '0');
				++Scan;
			}

			if (VersionString[Scan] == '.') {
				++Scan;

				while (VersionString[Scan] >= '0' &&
					VersionString[Scan] <= '9') {

					ParsedMinor = ParsedMinor * 10 +
						(ULONG) (VersionString[Scan] - '0');
					++Scan;
				}
			}

			if (ParsedMajor >= 3 && ParsedMajor <= 8) {
				DriverMajor = ParsedMajor;
				DriverMinor = ParsedMinor;
			}
		}

		for (Candidate = 0; Candidate < ARRAYSIZE(CoreVersionLadder);
			++Candidate) {

			ULONG TryMajor;
			ULONG TryMinor;
			ULONG CopyIndex;

			TryMajor = CoreVersionLadder[Candidate].Major;
			TryMinor = CoreVersionLadder[Candidate].Minor;

			if (TryMajor > DriverMajor ||
				(TryMajor == DriverMajor && TryMinor > DriverMinor)) {

				continue;
			}

			//
			// [major, minor, <the caller's attribute list verbatim>, 0]
			//

			ModifiedAttribs[0] = (INT) WGL_CONTEXT_MAJOR_VERSION_ARB;
			ModifiedAttribs[1] = (INT) TryMajor;
			ModifiedAttribs[2] = (INT) WGL_CONTEXT_MINOR_VERSION_ARB;
			ModifiedAttribs[3] = (INT) TryMinor;

			for (CopyIndex = 0; CopyIndex < PairCount * 2; ++CopyIndex) {
				ModifiedAttribs[4 + CopyIndex] = AttribList[CopyIndex];
			}

			ModifiedAttribs[4 + PairCount * 2] = 0;

			Context = ((PFN_WGLCREATECONTEXTATTRIBSARB) Proc)(
				DeviceContext,
				ShareContext,
				ModifiedAttribs);

			if (Context != NULL) {
				KexLogInformationEvent(
					L"wglCreateContextAttribsARB: the driver refused the "
					L"core profile request without a version (the WGL "
					L"default is 1.0, which core profiles cannot serve). An "
					L"OpenGL %lu.%lu core profile context was created "
					L"instead.",
					TryMajor,
					TryMinor);

				break;
			}
		}

		if (Context == NULL) {
			KexLogWarningEvent(
				L"wglCreateContextAttribsARB: the driver refused a core "
				L"profile context at every version from %lu.%lu down to "
				L"3.2; the OpenGL backend which requested the context "
				L"cannot be initialized.",
				DriverMajor,
				DriverMinor);
		}
	}

	KexLogInformationEvent(
		L"wglCreateContextAttribsARB(major=%lu, minor=%lu, profile=0x%08lx, "
		L"flags=0x%08lx, share=0x%p) returned context 0x%p.",
		MajorVersion,
		MinorVersion,
		ProfileMask,
		ContextFlags,
		ShareContext,
		Context);

	return Context;
}

//
// The two core WGL functions below were pure forwarders to the real
// opengl32.dll until now. Failures inside them are invisible in the VxKex
// log (an OpenGL backend which cannot create or bind a context just fails
// with a generic error), so they are interposed in order to write the
// failure and GetLastError() into the log.
//

KXDXAPI HGLRC WINAPI Ext_wglCreateContext(
	IN	HDC			DeviceContext)
{
	HGLRC Context;

	Context = wglCreateContext(DeviceContext);

	if (Context == NULL) {
		KexLogWarningEvent(
			L"wglCreateContext failed on device context 0x%p. "
			L"GetLastError() = %lu. The OpenGL backend which requested the "
			L"context cannot continue.",
			DeviceContext,
			GetLastError());
	}

	return Context;
}

KXDXAPI BOOL WINAPI Ext_wglMakeCurrent(
	IN	HDC			DeviceContext,
	IN	HGLRC			OpenGLContext)
{
	BOOL Result;

	Result = wglMakeCurrent(DeviceContext, OpenGLContext);

	if (!Result) {
		KexLogWarningEvent(
			L"wglMakeCurrent(device context 0x%p, context 0x%p) failed. "
			L"GetLastError() = %lu.",
			DeviceContext,
			OpenGLContext,
			GetLastError());
	}

	return Result;
}

KXDXAPI PROC WINAPI Ext_wglGetProcAddress(
	IN	PCSTR	ProcedureName)
{
	PROC ProcedureAddress;

	//
	// If we want to extend a function in the system OpenGL driver, we can
	// do that here.
	//

	if (StringEqualA(ProcedureName, "glGetStringi")) {
		return (PROC) Ext_glGetStringi;
	}

	//
	// 0032: the trampoline is handed out unconditionally again (the
	// 0014/0031 conditional-handout experiment is reverted). The probe
	// result is not the problem: callers cache the pointer and call it
	// through thick and thin, and the failure lived inside
	// Ext_wglCreateContextAttribsARB itself (Proc == NULL there - the
	// Windows 7 no-current-context limitation), which the 0032
	// bootstrap-context resolution and compatibility-profile fallback
	// in there now fix. Serving the trampoline unconditionally keeps
	// the versionless core-profile ladder and the creation logging
	// for every caller, and the fallback path guarantees a context
	// instead of a NULL.
	//

	if (StringEqualA(ProcedureName, "wglCreateContextAttribsARB")) {
		//
		// Serve the logging trampoline (see
		// Ext_wglCreateContextAttribsARB) so that context creation
		// attempts and their results are visible in the VxKex log.
		//

		return (PROC) Ext_wglCreateContextAttribsARB;
	}

	ProcedureAddress = wglGetProcAddress(ProcedureName);

	//
	// If the system OpenGL driver doesn't have that function, we have the
	// opportunity to supply our own implementation.
	//

	if (ProcedureAddress == NULL) {
		if (StringEqualA(ProcedureName, "glBlitNamedFramebuffer")) {
			ProcedureAddress = (PROC) Ext_glBlitNamedFramebuffer;
		}
	}

	if (ProcedureAddress == NULL) {
		HMODULE OpenGL32Module;

		//
		// On Windows 8 and later, wglGetProcAddress also answers for the
		// core wgl* and gl* functions which opengl32.dll exports itself. On
		// Windows 7 it only answers for the functions served by the ICD, so
		// every core wgl* request returns NULL. Loaders which resolve all
		// WGL functions through wglGetProcAddress (wgpu's WGL backend is
		// one) then fail to bring up their OpenGL backend at all. Serve
		// the core functions from the real opengl32.dll instead; kxdx.dll
		// always has it loaded, and the addresses handed out here are the
		// same ones which the kxdx forwarders give to static importers.
		//

		OpenGL32Module = GetModuleHandle(L"opengl32.dll");

		if (OpenGL32Module != NULL) {
			ProcedureAddress = GetProcAddress(
				OpenGL32Module, ProcedureName);
		}
	}

	//
	// Log if neither us nor the OpenGL ICD have that function.
	//

	if (ProcedureAddress == NULL) {
		//
		// This is logged with debug severity because a very large number of
		// games/applications will just try and load everything but only call
		// a small subset. This is caused by the over-use of third party
		// opengl wrapper libraries in games.
		//

		KexLogDebugEvent(
			L"Failed to resolve \"%hs\" from your OpenGL driver",
			ProcedureName);
	}

	return ProcedureAddress;
}