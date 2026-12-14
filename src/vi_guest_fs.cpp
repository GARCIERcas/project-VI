#include "vi_guest_fs.h"
#include <winternl.h>
#include <new>
#include <cstring>

namespace vi {
namespace {
struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { reset(); }
    void reset(HANDLE next = INVALID_HANDLE_VALUE) {
        if (value != INVALID_HANDLE_VALUE) CloseHandle(value);
        value = next;
    }
    HANDLE release() {
        const auto old = value;
        value = INVALID_HANDLE_VALUE;
        return old;
    }
};

constexpr wchar_t upper(wchar_t c) {
    return c >= L'a' && c <= L'z' ? c - (L'a' - L'A') : c;
}
bool component(std::wstring_view part) {
    if (part.empty() || part.size() > 255 || part.front() == L' ' ||
        part.back() == L' ' || part.back() == L'.') return false;
    for (wchar_t c : part) {
        c = upper(c);
        if (!((c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') ||
              c == L'_' || c == L'-' || c == L'.' || c == L' ')) return false;
    }
    auto stem = part.substr(0, part.find(L'.'));
    while (!stem.empty() && stem.back() == L' ') stem.remove_suffix(1);
    wchar_t name[5]{};
    if (stem.size() <= 4) {
        for (std::size_t i = 0; i < stem.size(); ++i) name[i] = upper(stem[i]);
        const std::wstring_view word(name);
        if (word == L"CON" || word == L"PRN" || word == L"AUX" || word == L"NUL")
            return false;
        if (word.size() == 4 && word[3] >= L'0' && word[3] <= L'9' &&
            (word.substr(0, 3) == L"COM" || word.substr(0, 3) == L"LPT"))
            return false;
    }
    return true;
}

bool valid_guest(std::wstring_view path) {
    if (path.size() <= 3 || path.size() > 1024 || upper(path[0]) != L'G' ||
        path[1] != L':' || path[2] != L'\\') return false;
    path.remove_prefix(3);
    for (;;) {
        const auto sep = path.find(L'\\');
        if (!component(path.substr(0, sep))) return false;
        if (sep == path.npos) return true;
        path.remove_prefix(sep + 1);
    }
}

DWORD inspect(HANDLE handle, bool directory) {
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileType(handle) != FILE_TYPE_DISK) return ERROR_ACCESS_DENIED;
    if (!GetFileInformationByHandle(handle, &info)) return GetLastError();
    if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
        return ERROR_ACCESS_DENIED;
    if (((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) != directory)
        return ERROR_ACCESS_DENIED;
    if (!directory && info.nNumberOfLinks != 1) return ERROR_ACCESS_DENIED;
    return ERROR_SUCCESS;
}

using NtOpen = NTSTATUS(NTAPI*)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES,
                               PIO_STATUS_BLOCK, ULONG, ULONG);
using NtError = ULONG(NTAPI*)(NTSTATUS);

template<class Fn>
Fn nt_symbol(HMODULE module, const char* name) {
    const FARPROC address = GetProcAddress(module, name);
    Fn fn{};
    static_assert(sizeof(fn) == sizeof(address));
    std::memcpy(&fn, &address, sizeof(fn));
    return fn;
}
DWORD open_child(HANDLE directory, std::wstring_view part, bool folder, Handle& out) {
    // ntdll is the system module that is already mapped in every Win32 process.
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return ERROR_NOT_SUPPORTED;
    const auto nt_open = nt_symbol<NtOpen>(ntdll, "NtOpenFile");
    const auto nt_error = nt_symbol<NtError>(ntdll, "RtlNtStatusToDosError");
    if (!nt_open || !nt_error) return ERROR_NOT_SUPPORTED;
    const auto len = static_cast<USHORT>(part.size() * sizeof(wchar_t));
    UNICODE_STRING name{len, len, const_cast<PWSTR>(part.data())};
    constexpr ULONG case_insensitive = 0x40; // OBJ_CASE_INSENSITIVE
    constexpr ULONG dont_reparse = 0x1000;   // OBJ_DONT_REPARSE
    constexpr ULONG sync_io = 0x20;          // FILE_SYNCHRONOUS_IO_NONALERT
    constexpr ULONG open_reparse = 0x00200000; // FILE_OPEN_REPARSE_POINT
    constexpr ULONG directory_file = 0x1;    // FILE_DIRECTORY_FILE
    constexpr ULONG non_directory = 0x40;    // FILE_NON_DIRECTORY_FILE
    OBJECT_ATTRIBUTES attributes{};
    attributes.Length = sizeof(attributes);
    attributes.RootDirectory = directory;
    attributes.ObjectName = &name;
    attributes.Attributes = case_insensitive | dont_reparse;
    IO_STATUS_BLOCK status{};
    HANDLE h{};
    const ACCESS_MASK access = SYNCHRONIZE | FILE_READ_ATTRIBUTES |
                               (folder ? FILE_TRAVERSE : FILE_READ_DATA);
    const auto result = nt_open(&h, access, &attributes, &status, FILE_SHARE_READ,
                                sync_io | open_reparse | (folder ? directory_file : non_directory));
    if (result < 0) return nt_error(result);
    out.reset(h);
    return inspect(h, folder);
}
}

GuestFs::~GuestFs() {
    if (root_ != INVALID_HANDLE_VALUE) CloseHandle(root_);
}

DWORD GuestFs::open(const wchar_t* trusted_root) {
    if (root_ != INVALID_HANDLE_VALUE) return ERROR_ALREADY_INITIALIZED;
    if (!trusted_root) return ERROR_INVALID_NAME;
    const std::wstring_view path(trusted_root);
    if (path.size() <= 3 || path.size() > 240 || upper(path[0]) < L'A' ||
        upper(path[0]) > L'Z' || path[1] != L':' || path[2] != L'\\' ||
        path.back() == L'\\' || path.find(L':', 2) != path.npos ||
        path.find(L'/') != path.npos) return ERROR_INVALID_NAME;
    const wchar_t drive[]{path[0], L':', L'\\', 0};
    if (GetDriveTypeW(drive) != DRIVE_FIXED) return ERROR_NOT_SUPPORTED;
    Handle root;
    root.reset(CreateFileW(trusted_root, FILE_TRAVERSE | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                          FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                          FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (root.value == INVALID_HANDLE_VALUE) return GetLastError();
    const DWORD check = inspect(root.value, true);
    if (check != ERROR_SUCCESS) return check;
    root_ = root.release();
    return ERROR_SUCCESS;
}

DWORD GuestFs::read(std::wstring_view path, std::size_t limit,
                    std::vector<unsigned char>& output) const {
    output.clear();
    if (!valid_guest(path)) return ERROR_INVALID_NAME;
    if (root_ == INVALID_HANDLE_VALUE) return ERROR_INVALID_HANDLE;
    if (limit > max_read) return ERROR_INVALID_PARAMETER;
    path.remove_prefix(3);
    Handle dir;
    Handle file;
    HANDLE parent = root_;
    for (;;) {
        const auto sep = path.find(L'\\');
        const bool folder = sep != path.npos;
        Handle child;
        const DWORD error = open_child(parent, path.substr(0, sep), folder, child);
        if (error != ERROR_SUCCESS) return error;
        if (!folder) {
            file.reset(child.release());
            break;
        }
        dir.reset(child.release());
        parent = dir.value;
        path.remove_prefix(sep + 1);
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.value, &size)) return GetLastError();
    if (size.QuadPart < 0 || static_cast<unsigned long long>(size.QuadPart) > limit)
        return ERROR_FILE_TOO_LARGE;
    std::vector<unsigned char> data;
    try {
        data.resize(static_cast<std::size_t>(size.QuadPart));
    } catch (const std::bad_alloc&) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    // The verified handle is used for sizing and reading. No write/delete sharing.
    std::size_t done = 0;
    while (done < data.size()) {
        DWORD got = 0;
        if (!ReadFile(file.value, data.data() + done, static_cast<DWORD>(data.size() - done),
                      &got, nullptr)) return GetLastError();
        if (!got) return ERROR_HANDLE_EOF;
        done += got;
    }
    output.swap(data);
    return ERROR_SUCCESS;
}
}
