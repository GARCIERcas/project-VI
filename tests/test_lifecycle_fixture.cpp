// Self-authored Windows x64 DLL for the no-game lifecycle smoke test.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace {
volatile LONG phase = 0;
volatile LONG fault = 0;
thread_local LONG attached = 0;
thread_local LONG touched = 0;

void WINAPI tls_notify(PVOID, DWORD why, PVOID) {
    if (why == DLL_PROCESS_ATTACH) {
        InterlockedCompareExchange(&phase, 1, 0);
    } else if (why == DLL_THREAD_ATTACH) {
        attached = 1;
    } else if (why == DLL_THREAD_DETACH && touched) {
        if (attached != 2) InterlockedIncrement(&fault);
        InterlockedCompareExchange(&phase, 5, 4);
    }
}
}

#if defined(_MSC_VER)
#pragma section(".CRT$XLB", long, read)
#pragma comment(linker, "/include:_tls_used")
#pragma comment(linker, "/include:vi_tls_anchor")
extern "C" __declspec(allocate(".CRT$XLB")) PIMAGE_TLS_CALLBACK vi_tls_anchor = tls_notify;
#else
extern "C" {
PIMAGE_TLS_CALLBACK vi_tls_anchor __attribute__((section(".CRT$XLB"), used)) = tls_notify;
}
#endif

extern "C" BOOL WINAPI DllMain(HINSTANCE, DWORD why, LPVOID) {
    if (why == DLL_PROCESS_ATTACH) {
        return InterlockedCompareExchange(&phase, 2, 1) == 1;
    }
    if (why == DLL_THREAD_ATTACH && attached == 1) attached = 2;
    return TRUE;
}

extern "C" __declspec(dllexport) BOOL WINAPI ViFixtureInit(DWORD abi, ULONG_PTR cookie) {
    if (abi != 1 || cookie != static_cast<ULONG_PTR>(0x56494c4301020304ULL)) return FALSE;
    return InterlockedCompareExchange(&phase, 3, 2) == 2;
}

extern "C" __declspec(dllexport) BOOL WINAPI ViFixtureOnThread() {
    if (attached != 2 || touched || InterlockedCompareExchange(&phase, 4, 3) != 3)
        return FALSE;
    touched = 1;
    return TRUE;
}

extern "C" __declspec(dllexport) BOOL WINAPI ViFixtureShutdown() {
    if (InterlockedCompareExchange(&fault, 0, 0) != 0) return FALSE;
    return InterlockedCompareExchange(&phase, 6, 5) == 5;
}
