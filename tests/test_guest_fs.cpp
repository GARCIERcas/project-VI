#include "../src/vi_guest_fs.h"
#include <array>
#include <cstdio>
#include <string>

namespace {
struct Fixture {
    std::wstring root, dir, file, link, hard;
    ~Fixture() {
        if (!link.empty()) DeleteFileW(link.c_str());
        if (!hard.empty()) DeleteFileW(hard.c_str());
        if (!file.empty()) DeleteFileW(file.c_str());
        if (!dir.empty()) RemoveDirectoryW(dir.c_str());
        if (!root.empty()) RemoveDirectoryW(root.c_str());
    }
};
int fail(const char* operation, DWORD code) {
    std::fprintf(stderr, "%s: %lu\n", operation, static_cast<unsigned long>(code));
    return 1;
}
}

int main() {
    Fixture fixture;
    wchar_t temp[MAX_PATH]{};
    const DWORD n = GetTempPathW(MAX_PATH, temp);
    if (!n || n >= MAX_PATH) return fail("temp path", GetLastError());
    fixture.root = std::wstring(temp) + L"vi-guest-fs-" + std::to_wstring(GetCurrentProcessId()) +
                   L"-" + std::to_wstring(GetTickCount64());
    if (!CreateDirectoryW(fixture.root.c_str(), nullptr)) {
        fixture.root.clear();
        return fail("fixture root", GetLastError());
    }
    fixture.dir = fixture.root + L"\\data";
    if (!CreateDirectoryW(fixture.dir.c_str(), nullptr)) return fail("fixture dir", GetLastError());
    fixture.file = fixture.dir + L"\\hello.txt";
    const HANDLE file = CreateFileW(fixture.file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return fail("create fixture", GetLastError());
    DWORD written = 0;
    const BOOL wrote = WriteFile(file, "hello", 5, &written, nullptr);
    CloseHandle(file);
    if (!wrote || written != 5) return fail("write fixture", written);

    vi::GuestFs fs;
    if (const auto status = fs.open(fixture.root.c_str()); status) return fail("open root", status);
    std::vector<unsigned char> data;
    if (const auto status = fs.read(L"g:\\DATA\\HELLO.TXT", 5, data);
        status || data != std::vector<unsigned char>{'h', 'e', 'l', 'l', 'o'})
        return fail("case-insensitive read", status);
    if (const auto status = fs.read(L"G:\\data\\hello.txt", 4, data);
        status != ERROR_FILE_TOO_LARGE || !data.empty()) return fail("read limit", status);
    if (const auto status = fs.read(L"G:\\data\\hello.txt", vi::GuestFs::max_read + 1, data);
        status != ERROR_INVALID_PARAMETER || !data.empty()) return fail("global read limit", status);
    constexpr std::array invalid{L"C:\\hello.txt", L"G:hello.txt", L"G:\\",
        L"G:\\..\\hello.txt", L"G:\\data\\.\\hello.txt", L"G:\\data\\hello.txt:stream",
        L"G:\\data\\NUL.txt", L"G:\\data\\COM1.txt", L"G:\\data\\hello.txt.",
        L"G:\\data\\hello.txt ", L"G:/data/hello.txt", L"G:\\\\data\\hello.txt",
        L"\\\\?\\G:\\data\\hello.txt"};
    for (auto path : invalid) {
        const auto status = fs.read(path, 64, data);
        if (status != ERROR_INVALID_NAME || !data.empty()) return fail("reject guest path", status);
    }
    if (const auto status = fs.read(L"G:\\data", 64, data); !status || !data.empty())
        return fail("reject directory read", status);
    fixture.link = fixture.root + L"\\link.txt";
    if (CreateSymbolicLinkW(fixture.link.c_str(), fixture.file.c_str(), 2)) {
        if (const auto status = fs.read(L"G:\\link.txt", 64, data); !status || !data.empty())
            return fail("reject file symlink", status);
    } else {
        std::puts("SKIP symlink fixture: unavailable with current privileges/filesystem");
    }
    fixture.hard = fixture.root + L"\\hard.txt";
    if (CreateHardLinkW(fixture.hard.c_str(), fixture.file.c_str(), nullptr)) {
        if (const auto status = fs.read(L"G:\\hard.txt", 64, data); !status || !data.empty())
            return fail("reject hard link", status);
    } else {
        std::puts("SKIP hard-link fixture: unavailable on filesystem");
    }
    std::puts("Guest FS smoke test passed");
    return 0;
}
