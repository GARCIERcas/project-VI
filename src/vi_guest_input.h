#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace vi {
// Event-only keyboard adapter. Feed messages from the owning window's UI
// thread; never polls the OS or captures input when the window lacks focus.
class GuestKeyboard {
public:
    struct Key { bool held{}, pressed{}, released{}; };

    // Call once before dispatching the events for a frame, then read states.
    void begin_frame() noexcept {
        for (auto& key : keys_) key.pressed = key.released = false;
    }

    void focus(bool active) noexcept {
        if (focused_ == active) return;
        focused_ = active;
        if (!active) {
            for (auto& key : keys_) {
                if (key.held) key.released = true;
                key.held = false;
            }
        }
    }

    void event(std::uintptr_t vk, bool down, bool was_down = false) noexcept {
        if (!focused_ || vk == 0 || vk >= keys_.size()) return;
        auto& key = keys_[vk];
        if (down) {
            // Repeat events after regain must not resurrect stale held state.
            if (!key.held && !was_down) {
                key.held = key.pressed = true;
            }
        } else if (key.held) {
            key.held = false;
            key.released = true;
        }
    }

    // Returns whether the event was observed. Still delegate to normal
    // window handling (e.g. DefWindowProc for Alt+F4 and system keys).
    bool observe_windows_message(std::uint32_t message, std::uintptr_t wparam,
                                 std::intptr_t lparam) noexcept {
        switch (message) {
            case 0x0007: focus(true); return true;  // WM_SETFOCUS
            case 0x0008: focus(false); return true; // WM_KILLFOCUS
            case 0x001C:                          // WM_ACTIVATEAPP
                if (!wparam) focus(false);
                return true;  // Activation alone does not give keyboard focus.
            case 0x0100: // WM_KEYDOWN
            case 0x0104: // WM_SYSKEYDOWN
                event(wparam, true, (static_cast<std::uintptr_t>(lparam) & (1u << 30)) != 0);
                return true;
            case 0x0101: // WM_KEYUP
            case 0x0105: // WM_SYSKEYUP
                event(wparam, false);
                return true;
            default:
                return false;
        }
    }

    [[nodiscard]] Key key(std::uintptr_t vk) const noexcept {
        return vk < keys_.size() ? keys_[vk] : Key{};
    }
    [[nodiscard]] bool focused() const noexcept { return focused_; }
private:
    std::array<Key, 256> keys_{};
    bool focused_{};
};
}
