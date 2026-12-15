// Standalone no-game process; deliberately has no module path argument.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <string>

namespace {
using Init = BOOL(WINAPI*)(DWORD, ULONG_PTR);
using Step = BOOL(WINAPI*)();
struct Run { Step step; };
DWORD WINAPI worker(LPVOID context) {
    return static_cast<Run*>(context)->step() ? 0u : 1u;
}
int failed(const char* label) {
    std::fprintf(stderr, "%s (Win32 %lu)\n", label, static_cast<unsigned long>(GetLastError()));
    return 1;
}
int cycle(const std::wstring& path) {
    const HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return failed("load synthetic fixture");
    const auto init = reinterpret_cast<Init>(GetProcAddress(module, "ViFixtureInit"));
    const auto on_thread = reinterpret_cast<Step>(GetProcAddress(module, "ViFixtureOnThread"));
    const auto shutdown = reinterpret_cast<Step>(GetProcAddress(module, "ViFixtureShutdown"));
    if (!init || !on_thread || !shutdown) return failed("resolve fixture exports");
    const FARPROC missing = GetProcAddress(module, "ViFixtureNoSuchExport");
    if (missing || GetLastError() != ERROR_PROC_NOT_FOUND) return failed("missing export must fail");
    constexpr ULONG_PTR cookie = static_cast<ULONG_PTR>(0x56494c4301020304ULL);
    if (shutdown() || on_thread()) return failed("reject out-of-order calls");
    if (init(0, cookie) || init(2, cookie)) return failed("reject wrong ABI");
    if (init(1, cookie ^ 1)) return failed("reject wrong cookie");
    if (shutdown() || on_thread()) return failed("bad init must not advance lifecycle");
    if (!init(1, cookie) || init(1, cookie)) return failed("exactly one successful init");
    if (on_thread() || shutdown()) return failed("reject wrong thread and early shutdown");
    Run args{on_thread};
    const HANDLE thread = CreateThread(nullptr, 0, worker, &args, 0, nullptr);
    if (!thread) return failed("start synthetic worker");
    const DWORD waited = WaitForSingleObject(thread, 10000);
    if (waited != WAIT_OBJECT_0) {
        // Never unload a DLL whose worker may still be executing.
        // End this disposable smoke-test process without a stack lifetime race.
        std::fputs("fixture thread did not exit\n", stderr);
        TerminateProcess(GetCurrentProcess(), 1);
        return 1;
    }
    DWORD code = 1;
    const BOOL got_exit = GetExitCodeThread(thread, &code);
    CloseHandle(thread);
    if (!got_exit || code != 0) return failed("TLS not ready before worker entry");
    if (!shutdown() || shutdown()) return failed("exactly one shutdown after TLS detach");
    if (init(1, cookie) || on_thread()) return failed("reject calls after shutdown");
    if (!FreeLibrary(module)) return failed("unload fixture");
    return 0;
}
}

int main() {
    static_assert(sizeof(void*) == 8);
    wchar_t exe[32768]{};
    const DWORD n = GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(_countof(exe)));
    if (!n || n >= _countof(exe)) return failed("find fixture directory");
    const std::wstring self(exe, n);
    const auto sep = self.find_last_of(L"\\/");
    if (sep == self.npos) return failed("find fixture directory");
    const auto path = self.substr(0, sep + 1) + L"vi_lifecycle_fixture.dll";
    for (unsigned pass = 1; pass <= 2; ++pass) {
        if (cycle(path) != 0) {
            std::fprintf(stderr, "fixture cycle %u failed\n", pass);
            return 1;
        }
    }
    std::puts("Windows x64 synthetic lifecycle passed");
    return 0;
}
