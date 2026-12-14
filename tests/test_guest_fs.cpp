#include "../src/vi_guest_fs.h"
#include <array>
#include <cstdio>
#include <cstring>
#include <string>

namespace {
struct Fixture {
    std::wstring root, mounted, dir, file, empty, outside, link, hard;
    ~Fixture() {
        if (!link.empty()) DeleteFileW(link.c_str());
        if (!hard.empty()) DeleteFileW(hard.c_str());
        if (!file.empty()) DeleteFileW(file.c_str());
        if (!empty.empty()) DeleteFileW(empty.c_str());
        if (!outside.empty()) DeleteFileW(outside.c_str());
        if (!dir.empty()) RemoveDirectoryW(dir.c_str());
        if (!mounted.empty()) RemoveDirectoryW(mounted.c_str());
        if (!root.empty()) RemoveDirectoryW(root.c_str());
    }
};
int fail(const char* operation, DWORD code) {
    std::fprintf(stderr, "%s: %lu\n", operation, static_cast<unsigned long>(code));
    return 1;
}
}

int main(int argc, char** argv) {
    const bool require_hard_links = argc == 2 && std::strcmp(argv[1], "--require-hard-links") == 0;
    if (argc != 1 && !require_hard_links) return fail("test usage", ERROR_INVALID_PARAMETER);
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
    fixture.mounted = fixture.root + L"\\mounted";
    if (!CreateDirectoryW(fixture.mounted.c_str(), nullptr)) return fail("fixture mount", GetLastError());
    fixture.dir = fixture.mounted + L"\\data";
    if (!CreateDirectoryW(fixture.dir.c_str(), nullptr)) return fail("fixture dir", GetLastError());
    fixture.file = fixture.dir + L"\\hello.txt";
    const HANDLE file = CreateFileW(fixture.file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return fail("create fixture", GetLastError());
    DWORD written = 0;
    const BOOL wrote = WriteFile(file, "hello", 5, &written, nullptr);
    CloseHandle(file);
    if (!wrote || written != 5) return fail("write fixture", written);

    fixture.empty = fixture.dir + L"\\empty.txt";
    const HANDLE empty = CreateFileW(fixture.empty.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                     FILE_ATTRIBUTE_NORMAL, nullptr);
    if (empty == INVALID_HANDLE_VALUE) return fail("create empty fixture", GetLastError());
    CloseHandle(empty);
    fixture.outside = fixture.root + L"\\outside.txt";
    const HANDLE outside = CreateFileW(fixture.outside.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                       FILE_ATTRIBUTE_NORMAL, nullptr);
    if (outside == INVALID_HANDLE_VALUE) return fail("create sibling fixture", GetLastError());
    const BOOL wrote_sibling = WriteFile(outside, "sibling", 7, &written, nullptr);
    CloseHandle(outside);
    if (!wrote_sibling || written != 7) return fail("write sibling fixture", written);

    // Stage both aliases before taking the read-only root handle. Targets
    // are own synthetic fixtures on the same volume, outside that root.
    wchar_t volume[MAX_PATH]{};
    DWORD filesystem_flags = 0;
    if (!GetVolumePathNameW(fixture.root.c_str(), volume, MAX_PATH) ||
        !GetVolumeInformationW(volume, nullptr, 0, nullptr, nullptr, &filesystem_flags, nullptr, 0))
        return fail("query fixture volume capability", GetLastError());
    const bool hard_supported = (filesystem_flags & FILE_SUPPORTS_HARD_LINKS) != 0;
    if (hard_supported || require_hard_links) {
        const auto path = fixture.mounted + L"\\hard.txt";
        if (!CreateHardLinkW(path.c_str(), fixture.outside.c_str(), nullptr))
            return fail("create required hard-link fixture", GetLastError());
        fixture.hard = path;
    } else {
        std::puts("SKIP hard-link fixture: volume reports no hard-link support");
    }
    const auto link_path = fixture.mounted + L"\\link.txt";
    if (CreateSymbolicLinkW(link_path.c_str(), fixture.outside.c_str(), 2)) {
        fixture.link = link_path;
    } else {
        const auto error = GetLastError();
        if (error != ERROR_PRIVILEGE_NOT_HELD && error != ERROR_NOT_SUPPORTED &&
            error != ERROR_INVALID_PARAMETER && error != ERROR_ACCESS_DENIED)
            return fail("create symlink fixture", error);
        std::printf("SKIP symlink fixture: Windows error %lu\n", static_cast<unsigned long>(error));
    }

    vi::GuestFs fs;
    std::vector<unsigned char> data{0xff};
    if (const auto status = fs.read(L"G:\\data\\hello.txt", 5, data);
        status != ERROR_INVALID_HANDLE || !data.empty()) return fail("unopened guest root", status);
    if (const auto status = fs.open(fixture.mounted.c_str()); status) return fail("open root", status);
    if (const auto status = fs.read(L"g:\\DATA\\HELLO.TXT", 5, data);
        status || data != std::vector<unsigned char>{'h', 'e', 'l', 'l', 'o'})
        return fail("case-insensitive read", status);
    if (const auto status = fs.read(L"G:\\data\\hello.txt", 4, data);
        status != ERROR_FILE_TOO_LARGE || !data.empty()) return fail("read limit", status);
    data = {0xff};
    if (const auto status = fs.read(L"G:\\data\\hello.txt", vi::GuestFs::max_read + 1, data);
        status != ERROR_INVALID_PARAMETER || !data.empty()) return fail("global read limit", status);
    constexpr std::array invalid{L"C:\\hello.txt", L"G:hello.txt", L"G:\\",
        L"G:\\..\\hello.txt", L"G:\\data\\.\\hello.txt", L"G:\\data\\hello.txt:stream",
        L"G:\\data\\NUL.txt", L"G:\\data\\COM1.txt", L"G:\\data\\hello.txt.",
        L"G:\\data\\hello.txt ", L"G:/data/hello.txt", L"G:\\\\data\\hello.txt",
        L"\\\\?\\G:\\data\\hello.txt"};
    for (auto path : invalid) {
        data = {0xff};
        const auto status = fs.read(path, 64, data);
        if (status != ERROR_INVALID_NAME || !data.empty()) return fail("reject guest path", status);
    }
    data = {0xff};
    if (const auto status = fs.read(L"G:\\data", 64, data); !status || !data.empty())
        return fail("reject directory read", status);
    data = {0xff};
    if (const auto status = fs.read(L"G:\\data\\missing.txt", 5, data);
        status != ERROR_FILE_NOT_FOUND || !data.empty()) return fail("missing file", status);
    data = {0xff};
    if (const auto status = fs.read(L"G:\\data\\empty.txt", 0, data);
        status || !data.empty()) return fail("zero-byte file with zero limit", status);
    for (const auto limit : {std::size_t{5}, vi::GuestFs::max_read}) {
        if (const auto status = fs.read(L"G:\\data\\hello.txt", limit, data);
            status || data != std::vector<unsigned char>{'h', 'e', 'l', 'l', 'o'})
            return fail("repeated read after failures", status);
    }
    if (!fixture.link.empty()) {
        data = {0xff};
        if (const auto status = fs.read(L"G:\\link.txt", 64, data); !status || !data.empty())
            return fail("reject file symlink", status);
        std::puts("PASS: file symlink to fixture sibling rejected.");
    }
    if (!fixture.hard.empty()) {
        data = {0xff};
        if (const auto status = fs.read(L"G:\\hard.txt", 64, data);
            status != ERROR_ACCESS_DENIED || !data.empty()) return fail("reject hard link", status);
        std::puts("PASS: file hard link to fixture sibling rejected with access denied.");
    }
    // Read through the host as well: guest reads/failures left fixture bytes
    // and length untouched.
    const HANDLE check = CreateFileW(fixture.file.c_str(), GENERIC_READ, FILE_SHARE_READ,
                                     nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (check == INVALID_HANDLE_VALUE) return fail("reopen original file", GetLastError());
    std::array<char, 6> original{};
    DWORD count = 0;
    const auto read = ReadFile(check, original.data(), static_cast<DWORD>(original.size()), &count, nullptr);
    CloseHandle(check);
    if (!read || count != 5 || std::memcmp(original.data(), "hello", 5) != 0)
        return fail("original host fixture unchanged", count);
    std::puts("PASS: existing, missing, empty and limited reads leave the original unchanged.");
    std::puts("Guest FS smoke test passed");
    return 0;
}
