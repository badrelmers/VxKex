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
// after being resolved through wglGetProcAddress. wgpu's WGL backend
// (NoteCraft) walks a list of versions from 4.6 down to 3.3 and gives up
// silently when the driver refuses every one of them. Serving this
// trampoline instead writes the requested attributes and the driver's
// answer into the log, so that the next NoteCraft log pinpoints exactly
// which context request fails on a Windows 7 machine.
//

#define WGL_CONTEXT_MAJOR_VERSION_ARB		0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB		0x2092
#define WGL_CONTEXT_FLAGS_ARB			0x2094
#define WGL_CONTEXT_PROFILE_MASK_ARB		0x9124

typedef HGLRC (WINAPI *PFN_WGLCREATECONTEXTATTRIBSARB)(
	IN	HDC,
	IN	HGLRC,
	IN	CONST INT *);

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

	MajorVersion = 0;
	MinorVersion = 0;
	ProfileMask = 0;
	ContextFlags = 0;

	//
	// Decode the attribute list for logging only; the list itself is
	// passed to the driver unmodified.
	//

	if (AttribList != NULL) {
		ULONG Index;

		for (Index = 0; AttribList[Index] != 0; Index += 2) {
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
		KexLogErrorEvent(
			L"wglCreateContextAttribsARB could not be resolved from the "
			L"OpenGL driver, so the versioned context request for "
			L"OpenGL %lu.%lu cannot be served.",
			MajorVersion,
			MinorVersion);

		return NULL;
	}

	Context = ((PFN_WGLCREATECONTEXTATTRIBSARB) Proc)(
		DeviceContext,
		ShareContext,
		AttribList);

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

	if (StringEqualA(ProcedureName, "wglCreateContextAttribsARB")) {
		//
		// Serve the logging trampoline (see Ext_wglCreateContextAttribsARB)
		// so that context creation attempts and their results are visible
		// in the VxKex log.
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