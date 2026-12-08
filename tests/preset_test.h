// Helpers for the controllers' saved-preset tests (lib/preset_store.h).
#ifndef PRESET_TEST_H
#define PRESET_TEST_H

#include <cstring>

#include "../lib/preset_store.h"

namespace pstest {

static uint8_t g_img[freak::kPsImageBytes];

// A store with no saved presets, as on a card without the file.
inline void ready() {
    freak::PresetStore &s = freak::pstore();
    s.image = g_img;
    s.name = "test";
    s.seq = s.want = s.written = s.saves = s.failures = 0;
    freak::ps_empty(g_img, 0);
    s.state = freak::PS_READY;
}
// No store: a bench, no card.
inline void absent() {
    freak::pstore().state = freak::PS_ABSENT;
    freak::pstore().image = 0;
}

// The bytes of a bus (or any POD), to compare whole states.
template <class T> struct Snap {
    uint8_t b[sizeof(T)];
    void take(const T &x) { memcpy(b, &x, sizeof(T)); }
    bool same(const T &x) const { return memcmp(b, &x, sizeof(T)) == 0; }
};

// The size of a controller's records (they must fit kPsSlotBytes - 2).
template <class C> uint32_t record_bytes(const C &c) {
    freak::PsWriter w = {0, 1u << 20, true};
    c.save_fields(w);
    return (1u << 20) - w.room;
}

// The records of a controller's panel, into buf (then a reader over them).
template <class C> freak::PsReader records(const C &c, uint8_t *buf, uint32_t n) {
    freak::PsWriter w = {buf, n, true};
    c.save_fields(w);
    freak::PsReader r = {buf, n - w.room};
    return r;
}

}  // namespace pstest

#endif
