#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cwchar>
#include <string>

#ifndef _WIN64
#error This fixture requires Windows x64.
#endif
#if !defined(_M_X64) && !defined(__x86_64__)
#error This fixture requires AMD64.
#endif

namespace {
constexpr wchar_t kChild[] = L"--vi-internal-self-test";
constexpr wchar_t kWaitChild[] = L"--vi-internal-timeout-test";
constexpr DWORD kChildPass = 73;
constexpr DWORD kTimedOut = 124;

struct Handle {
    HANDLE value;
    explicit Handle(HANDLE handle) : value(handle) {}
    ~Handle() { if (value) CloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

int win_error(const char* operation, DWORD code) {
    std::fprintf(stderr, "%s failed (Win32 %lu)\n", operation,
                 static_cast<unsigned long>(code));
    return 1;
}

int launch_self(bool check_timeout) {
    wchar_t image[32768];
    const DWORD length = GetModuleFileNameW(nullptr, image,
        static_cast<DWORD>(sizeof(image) / sizeof(*image)));
    if (!length) return win_error("GetModuleFileNameW", GetLastError());
    if (length >= sizeof(image) / sizeof(*image))
        return win_error("GetModuleFileNameW", ERROR_INSUFFICIENT_BUFFER);

    Handle job(CreateJobObjectW(nullptr, nullptr));
    if (!job.value) return win_error("CreateJobObjectW", GetLastError());
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags =
        JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    limits.BasicLimitInformation.ActiveProcessLimit = 1;
    if (!SetInformationJobObject(job.value, JobObjectExtendedLimitInformation,
                                &limits, sizeof(limits)))
        return win_error("SetInformationJobObject", GetLastError());

    // The target and its only possible arguments are fixed by this program.
    std::wstring command = L"\"";
    command.append(image, length);
    command += L"\" ";
    command += check_timeout ? kWaitChild : kChild;
    wchar_t environment[2] = {};
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(image, command.data(), nullptr, nullptr, FALSE,
                        CREATE_SUSPENDED | CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                        environment, nullptr, &startup, &process))
        return win_error("CreateProcessW", GetLastError());
    Handle child(process.hProcess);
    Handle thread(process.hThread);
    if (!AssignProcessToJobObject(job.value, child.value)) {
        const DWORD error = GetLastError();
        // The uncontained child has not been resumed.
        TerminateProcess(child.value, 1);
        return win_error("AssignProcessToJobObject", error);
    }
    if (ResumeThread(thread.value) == static_cast<DWORD>(-1))
        return win_error("ResumeThread", GetLastError());

    const DWORD result = WaitForSingleObject(child.value, check_timeout ? 250 : 5000);
    if (result == WAIT_TIMEOUT) {
        if (!TerminateJobObject(job.value, kTimedOut))
            return win_error("TerminateJobObject", GetLastError());
        if (WaitForSingleObject(child.value, 5000) != WAIT_OBJECT_0) {
            std::fputs("Timed-out fixture did not confirm exit.\n", stderr);
            return 1;
        }
        DWORD timed_out_exit = 0;
        if (!GetExitCodeProcess(child.value, &timed_out_exit))
            return win_error("GetExitCodeProcess", GetLastError());
        if (check_timeout && timed_out_exit == kTimedOut) {
            std::puts("PASS: timed-out self-test terminated.");
            return 0;
        }
        std::fputs("Unexpected fixture timeout.\n", stderr);
        return 1;
    }
    if (result != WAIT_OBJECT_0)
        return win_error("WaitForSingleObject", GetLastError());
    DWORD exit_code = 0;
    if (!GetExitCodeProcess(child.value, &exit_code))
        return win_error("GetExitCodeProcess", GetLastError());
    if (check_timeout || exit_code != kChildPass) {
        std::fprintf(stderr, "Unexpected fixture exit: %lu\n",
                     static_cast<unsigned long>(exit_code));
        return 1;
    }
    std::puts("PASS: native x64 self-test exited with the expected status.");
    return 0;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    // These fixture modes never touch application data or launch other programs.
    if (argc == 2 && std::wcscmp(argv[1], kChild) == 0) return kChildPass;
    if (argc == 2 && std::wcscmp(argv[1], kWaitChild) == 0) {
        Sleep(10000);
        return kChildPass;
    }
    if (argc == 1) return launch_self(false);
    if (argc == 2 && std::wcscmp(argv[1], L"--check-timeout") == 0)
        return launch_self(true);
    std::fputs("Usage: vi-worker.exe [--check-timeout]\n", stderr);
    return 2;
}
