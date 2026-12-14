#include "../src/vi_guest_input.h"
#ifdef NDEBUG
#undef NDEBUG  // Keep the synthetic assertions active in release test builds.
#endif
#include <cassert>

int main() {
    vi::GuestKeyboard k;
    constexpr unsigned a = 'A', alt = 0x12u;
    constexpr auto repeat = static_cast<std::intptr_t>(1u << 30);
    auto key = [&](unsigned v, bool held, bool pressed, bool released) {
        const auto state = k.key(v);
        assert(state.held == held && state.pressed == pressed && state.released == released);
    };
    assert(!k.focused());
    assert(k.observe_windows_message(0x100, a, 0));
    key(a, false, false, false);
    assert(k.observe_windows_message(7, 0, 0));
    assert(k.focused());
    k.observe_windows_message(0x100, a, 0);
    key(a, true, true, false);
    k.begin_frame();
    k.observe_windows_message(0x100, a, repeat);
    k.observe_windows_message(0x100, a, 0);
    key(a, true, false, false);
    k.observe_windows_message(0x101, a, 0);
    k.observe_windows_message(0x101, a, 0);
    key(a, false, false, true);
    k.begin_frame();
    k.observe_windows_message(0x100, a, 0);
    k.observe_windows_message(0x101, a, 0);
    key(a, false, true, true);
    k.observe_windows_message(0x104, alt, 0);
    key(alt, true, true, false);
    k.begin_frame();
    k.observe_windows_message(0x001c, 0, 0);
    assert(!k.focused());
    key(alt, false, false, true);
    k.begin_frame();
    k.observe_windows_message(0x001c, 1, 0);
    assert(!k.focused());
    k.observe_windows_message(7, 0, 0);
    k.observe_windows_message(0x104, alt, repeat);
    key(alt, false, false, false);
    k.observe_windows_message(0x105, alt, 0);
    k.observe_windows_message(0x104, alt, 0);
    key(alt, true, true, false);
    k.observe_windows_message(8, 0, 0);
    key(alt, false, true, true);
    k.begin_frame();
    key(alt, false, false, false);
    k.observe_windows_message(7, 0, 0);
    k.event(0, true);
    k.event(256, true);
    key(0, false, false, false);
    key(256, false, false, false);
    assert(!k.observe_windows_message(0x0200, a, 0));

    // Independent held state and edges across overlapping keys.
    constexpr unsigned b = 'B';
    k.begin_frame();
    k.observe_windows_message(0x100, a, 0);
    k.observe_windows_message(0x100, b, 0);
    key(a, true, true, false);
    key(b, true, true, false);
    k.begin_frame();
    key(a, true, false, false);
    key(b, true, false, false);
    k.observe_windows_message(0x101, a, 0);
    k.observe_windows_message(0x100, a, 0);
    k.observe_windows_message(0x100, b, repeat);
    key(a, true, true, true);  // Release followed by a fresh down in one frame.
    key(b, true, false, false);
    k.begin_frame();
    k.observe_windows_message(8, 0, 0);
    k.observe_windows_message(0x001c, 0, 0);  // Duplicate loss is idempotent.
    k.observe_windows_message(0x100, a, 0);    // Unfocused fresh down is ignored.
    k.observe_windows_message(0x101, b, 0);
    key(a, false, false, true);
    key(b, false, false, true);
    k.begin_frame();
    k.observe_windows_message(8, 0, 0);        // Already unfocused: no new releases.
    k.observe_windows_message(0x001c, 1, 0);
    k.observe_windows_message(0x100, a, 0);
    assert(!k.focused());
    k.observe_windows_message(7, 0, 0);
    k.observe_windows_message(0x100, a, repeat);
    k.observe_windows_message(0x100, b, repeat);
    key(a, false, false, false);
    key(b, false, false, false);
    k.observe_windows_message(0x100, b, 0);
    k.observe_windows_message(7, 0, 0);        // Duplicate gain preserves state.
    key(a, false, false, false);
    key(b, true, true, false);
}
