#pragma once
#include <cstddef>
#include <string_view>
#include <vector>
#include <windows.h>

namespace vi {
// trusted_root must be an absolute path on a local disk; its ancestors and
// filesystem/ACLs are trusted. Open once; guest input never selects this path.
class GuestFs {
public:
    static constexpr std::size_t max_read = 16 * 1024 * 1024;
    GuestFs() = default;
    GuestFs(const GuestFs&) = delete;
    GuestFs& operator=(const GuestFs&) = delete;
    ~GuestFs();
    DWORD open(const wchar_t* trusted_root);
    // Accepts G:\ style paths only. On failure leaves output empty.
    DWORD read(std::wstring_view guest_path, std::size_t limit,
               std::vector<unsigned char>& output) const;
private:
    HANDLE root_ = INVALID_HANDLE_VALUE;
};
}
