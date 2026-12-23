#define NEED_VERSION_DEFS
#include "buildcfg.h"
#include "kxdxp.h"

PKEX_PROCESS_DATA KexData = NULL;

BOOL WINAPI DllMain(
	IN	PVOID		DllBase,
	IN	ULONG		Reason,
	IN	PCONTEXT	Context)
{
	if (Reason == DLL_PROCESS_ATTACH) {
		NTSTATUS Status;
		WCHAR DllPath[512];

		Status = LdrDisableThreadCalloutsForDll(DllBase);
		ASSERT (NT_SUCCESS(Status));

		Status = KexDataInitialize(&KexData);
		ASSERT (NT_SUCCESS(Status));

		//
		// Build marker. The "The VxKex version is..." banner printed by
		// KexDll only changes when the whole deployment is refreshed, so a
		// stale kxdx.dll has historically been indistinguishable from a
		// current one. This line instead identifies this kxdx.dll image
		// itself: any debug log which does not contain it was produced by
		// an older image (win7-fixes 0014 and earlier, builds 2388 and
		// below, whose legacy swap chain translation passed an
		// uninitialized Flags field to IDXGIFactory::CreateSwapChain).
		//

		if (GetModuleFileNameW((HMODULE) DllBase, DllPath, ARRAYSIZE(DllPath)) != 0) {
			KexLogInformationEvent(
				L"KxDx build marker: VxKex %hs + win7-fixes patch 0015 "
				L"(CreateSwapChainForHwnd legacy Blt-model translation; "
				L"the legacy Flags field is initialized). Full path to "
				L"the DLL: %ws.",
				KEX_VERSION_STR,
				DllPath);
		}
	}

	return TRUE;
}
