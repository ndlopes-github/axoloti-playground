// Host tests of lib/preset_store.h: the image format, the records, the
// gesture, the sequence lock, and the save and load protocol on a fake card
// that can fail or lose power at every step.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "../lib/preset_banks.h"
#include "../lib/preset_store.h"

using namespace freak;

static int failures = 0;
#define CHECK(cond, ...)                                    \
    do {                                                    \
        if (!(cond)) {                                      \
            failures++;                                     \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                       \
            std::printf("\n");                              \
        }                                                   \
    } while (0)

static uint32_t rng = 12345u;
static uint32_t rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

// ---- a fake card
struct Crash {};
struct FakeFs {
    std::map<std::string, std::vector<uint8_t> > files;
    bool dir;
    int ops, crash_at, fail_at;
    std::string read_err;  // reading this path fails
    FakeFs() : dir(false), ops(0), crash_at(-1), fail_at(-1) {}
    // the next operation: throws at crash_at (power lost), true at fail_at
    bool step() {
        const int i = ops++;
        if (i == crash_at) throw Crash();
        return i == fail_at;
    }
    int read(const char *path, uint8_t *buf, uint32_t max, uint32_t *got) {
        if (step() || read_err == path) return PS_ERR;
        std::map<std::string, std::vector<uint8_t> >::const_iterator f = files.find(path);
        if (f == files.end()) return PS_NOFILE;
        if (f->second.size() > max) return PS_TOOBIG;
        if (!f->second.empty()) memcpy(buf, &f->second[0], f->second.size());
        *got = (uint32_t)f->second.size();
        return PS_OK;
    }
    int write(const char *path, const uint8_t *buf, uint32_t n) {
        const int i = ops++;
        if (i == crash_at) {  // power lost halfway: half the file there
            files[path] = std::vector<uint8_t>(buf, buf + n / 2);
            throw Crash();
        }
        if (i == fail_at) return PS_ERR;
        if (!dir) return PS_ERR;
        files[path] = std::vector<uint8_t>(buf, buf + n);
        return PS_OK;
    }
    int unlink(const char *path) {
        if (step()) return PS_ERR;
        return files.erase(path) ? PS_OK : PS_NOFILE;
    }
    int rename(const char *from, const char *to) {
        if (step()) return PS_ERR;
        if (!files.count(from) || files.count(to)) return PS_ERR;  // FatFs: FR_EXIST if the target exists
        files[to] = files[from];
        files.erase(from);
        return PS_OK;
    }
    int mkdir(const char *) {
        if (step()) return PS_ERR;
        if (dir) return PS_EXISTS;
        dir = true;
        return PS_OK;
    }
};

static uint8_t image[kPsImageBytes], stage[kPsImageBytes], bufa[kPsImageBytes], bufb[kPsImageBytes];

static void store_ready() {
    PresetStore &s = pstore();
    s.image = image;
    s.name = "test";
    s.seq = s.want = s.written = s.saves = s.failures = 0;
    ps_empty(image, 0);
    s.state = PS_READY;
}

// A controller with a few fields, for ps_save.
struct Toy {
    uint8_t knob[8];
    int wave;
    bool flag;
    uint32_t seed;
    int extra;  // bytes of padding records (to test the fit)
    void save_fields(PsWriter &w) const {
        w.raw(1, knob, 8);
        w.u8(2, wave);
        w.u8(3, flag);
        w.raw(4, &seed, 4);
        for (int i = 0; i < extra; i++) w.u8((uint8_t)(10 + (i % 200)), i);
    }
    void recall_fields(const PsReader &r) {
        r.bytes(1, knob, 8, 128);
        r.u8(2, wave, 5);
        r.flag(3, flag);
        r.raw(4, &seed, 4);
    }
};

static Toy random_toy() {
    Toy t;
    for (int i = 0; i < 8; i++) t.knob[i] = (uint8_t)(rnd() % 128);
    t.wave = (int)(rnd() % 5);
    t.flag = rnd() & 1;
    t.seed = rnd();
    t.extra = 0;
    return t;
}
static bool same(const Toy &a, const Toy &b) {
    return memcmp(a.knob, b.knob, 8) == 0 && a.wave == b.wave && a.flag == b.flag && a.seed == b.seed;
}

// ---- the format
static void test_format() {
    store_ready();
    CHECK(ps_validate(image, kPsImageBytes) == PSV_BAD, "an unsealed image passed");
    ps_seal(image, 1);
    CHECK(ps_validate(image, kPsImageBytes) == PSV_OK, "an empty sealed image failed");
    Toy t = random_toy();
    CHECK(ps_save(t, 3), "save");
    memcpy(stage, image, kPsImageBytes);
    ps_seal(stage, 2);
    CHECK(ps_validate(stage, kPsImageBytes) == PSV_OK, "a saved slot failed");
    CHECK(ps_validate(stage, kPsImageBytes - 1) == PSV_BAD, "a short file passed");
    // every single-byte change is caught (FNV-1a: one byte changes the hash)
    int missed = 0;
    for (uint32_t i = 0; i < kPsImageBytes; i++) {
        uint8_t f[kPsImageBytes];
        memcpy(f, stage, kPsImageBytes);
        f[i] ^= (uint8_t)(1 + rnd() % 255);
        const int v = ps_validate(f, kPsImageBytes);
        if (v == PSV_OK) missed++;
    }
    CHECK(missed == 0, "%d single-byte corruptions passed", missed);
    // a later version is never ours to replace
    memcpy(bufa, stage, kPsImageBytes);
    bufa[4] = kPsVersion + 1;
    CHECK(ps_validate(bufa, kPsImageBytes) == PSV_NEWER, "a newer version not reported");
    // a broken record chain with a good checksum
    memcpy(bufa, stage, kPsImageBytes);
    uint8_t *s = bufa + kPsHeader + 3 * kPsSlotBytes;
    s[2 + 1] = 250;  // the first record's length runs past the slot's used bytes
    ps_seal(bufa, 2);
    CHECK(ps_validate(bufa, kPsImageBytes) == PSV_BAD, "a broken chain passed");
    // another slot size adopts: 128 (the save fits) and 512
    for (int sb = 128; sb <= 512; sb *= 4) {
        std::vector<uint8_t> f(kPsHeader + kPsSlots * sb, 0);
        memcpy(&f[0], stage, kPsHeader);
        ps_put16(&f[6], (uint32_t)sb);
        for (int k = 0; k < kPsSlots; k++) {
            const uint8_t *src = stage + kPsHeader + k * kPsSlotBytes;
            memcpy(&f[kPsHeader + k * sb], src, 2 + ps_get16(src));
        }
        ps_put32(&f[12], ps_checksum(&f[0], (uint32_t)f.size()));
        CHECK(ps_validate(&f[0], (uint32_t)f.size()) == PSV_OK, "slot size %d failed", sb);
        ps_adopt(&f[0], bufb);
        CHECK(memcmp(bufb + kPsHeader, stage + kPsHeader, kPsImageBytes - kPsHeader) == 0, "slot size %d: slots differ", sb);
    }
}

// ---- records
static void test_records() {
    uint8_t buf[64];
    PsWriter w = {buf, sizeof buf, true};
    w.u8(1, 7);
    const uint8_t two[2] = {200, 3};
    w.raw(2, two, 2);
    w.u8(3, 1);
    w.u8(4, (uint8_t)(int8_t)-2);
    const uint32_t used = (uint32_t)(sizeof buf - w.room);
    CHECK(w.ok && used == 3 + 4 + 3 + 3, "writer: %u bytes", used);
    PsReader r = {buf, used};
    int a = -1, b = -1, s = 0;
    bool f = false;
    uint8_t t2[2] = {0, 0};
    CHECK(r.u8(1, a, 8) && a == 7, "u8");
    CHECK(!r.u8(1, b, 7) && b == -1, "u8 out of range was used");
    CHECK(!r.u8(2, b, 256) && b == -1, "a 2-byte record read as u8");
    CHECK(!r.bytes(2, t2, 2, 128) && t2[0] == 0, "bytes over the limit were used");
    CHECK(r.bytes(2, t2, 2, 256) && t2[0] == 200 && t2[1] == 3, "bytes");
    CHECK(r.flag(3, f) && f, "flag");
    CHECK(!r.flag(1, f), "7 read as a flag");
    CHECK(r.s8(4, s, -3, 3) && s == -2, "s8");
    CHECK(!r.s8(4, s, 0, 3) && s == -2, "s8 out of range was used");
    CHECK(!r.u8(9, a, 256), "an absent tag found");
    // a chain cut short: the reader stops, never reads past used
    PsReader cut = {buf, used - 1};
    CHECK(!cut.u8(4, a, 256), "a record past the end read");
    // overflow: ok goes false, room never wraps
    PsWriter o = {buf, 5, true};
    o.u8(1, 1);
    o.u8(2, 2);
    CHECK(!o.ok && o.room == 2, "overflow: ok %d room %u", o.ok, o.room);
}

// ---- ps_save, ps_clear, the fit
static void test_save() {
    store_ready();
    Toy t = random_toy(), u;
    CHECK(!ps_saved(2) && ps_save(t, 2) && ps_saved(2), "save slot 2");
    CHECK(pstore().want == 1 && pstore().seq == 2 && pstore().last_slot == 2 && pstore().last_op == PSG_SAVE,
          "save bookkeeping: want %u seq %u", pstore().want, pstore().seq);
    u = random_toy();
    u.recall_fields(ps_reader(2));
    CHECK(same(t, u), "recall differs from the save");
    // a save that does not fit keeps the old one
    Toy big = random_toy();
    big.extra = 200;
    CHECK(!ps_save(big, 2) && pstore().want == 1, "an oversized save was accepted");
    u = random_toy();
    u.recall_fields(ps_reader(2));
    CHECK(same(t, u), "an oversized save destroyed the old one");
    // the exact fit: 8+2, 1+2, 1+2, 4+2 = 22 bytes, then 3-byte records up to 254
    Toy fit = random_toy();
    fit.extra = (int)(kPsSlotBytes - 2 - 22) / 3;
    CHECK(ps_save(fit, 5), "a save of %u bytes did not fit", 22 + 3 * fit.extra);
    fit.extra++;
    CHECK(!ps_save(fit, 6), "a save over the slot fitted");
    CHECK(ps_clear(2) && !ps_saved(2) && !ps_clear(2), "clear");
    CHECK(pstore().last_op == PSG_RESTORE, "clear bookkeeping");
    // no store: nothing saved, nothing claimed
    pstore().state = PS_READONLY;
    CHECK(!ps_save(t, 1) && !ps_saved(5), "saved while read-only");
    pstore().state = PS_ABSENT;
    CHECK(!ps_save(t, 1) && !ps_saved(5), "saved without a store");
    store_ready();
    CHECK(!ps_save(t, -1) && !ps_save(t, kPsSlots), "a slot out of range");
}

// ---- the gesture
static void test_gesture() {
    PsGesture g;
    g.init();
    CHECK(g.take(0) == PSG_NONE, "armed at start");
    CHECK(g.cc(52, 127, 100) && g.take(200) == PSG_SAVE && g.take(201) == PSG_NONE, "lock + pad, consumed");
    g.cc(52, 127, 100);
    g.cc(52, 0, 150);
    CHECK(g.take(200) == PSG_NONE, "released lock still armed");
    g.cc(51, 127, 100);
    CHECK(g.take(100 + kPsArmTicks) == PSG_RESTORE, "select + pad within 3 s");
    g.cc(51, 127, 100);
    CHECK(g.take(101 + kPsArmTicks) == PSG_NONE, "armed after 3 s");
    g.cc(52, 127, 0xFFFFFF00u);
    CHECK(g.take(0x00000100u) == PSG_SAVE, "tick wrap");
    g.cc(51, 127, 10);
    g.cc(52, 127, 20);
    g.cc(51, 0, 30);  // select's release does not disarm lock
    CHECK(g.take(40) == PSG_SAVE, "the last press wins, the other's release ignored");
    CHECK(!g.cc(53, 127, 0) && !g.cc(104, 127, 0), "other CCs taken");
}

// ---- the sequence lock
static int waits = 0;
static void test_snapshot() {
    store_ready();
    Toy t = random_toy();
    ps_save(t, 0);
    pstore().seq = pstore().seq + 1;  // a change in progress
    waits = 0;
    ps_snapshot(stage, [] {
        if (++waits == 3) {  // the change ends
            ps_put16(ps_slot(0), 0);
            pstore().seq = pstore().seq + 1;
        }
    });
    CHECK(waits == 3 && ps_get16(stage + kPsHeader) == 0, "snapshot copied during a change (waits %d)", waits);
}

// ---- load and write, with failures and power cuts at every step
static void slots_of(const uint8_t *img, std::vector<uint8_t> &out) {
    out.assign(img + kPsHeader, img + kPsImageBytes);
}

// one save of the image as the controller left it: snapshot, seal, write
static int save_now(FakeFs &fs, bool *dir_ok) {
    ps_snapshot(stage, [] {});
    const uint32_t saves = pstore().saves + 1;
    ps_seal(stage, saves);
    pstore().saves = saves;  // every attempt: a leftover .new never ties with the next save
    return ps_write(fs, "test", stage, bufa, dir_ok);
}

static void test_protocol() {
    // an empty card
    {
        FakeFs fs;
        CHECK(ps_load(fs, "test", image, bufa, bufb) == PS_READY, "empty card not ready");
        for (int k = 0; k < kPsSlots; k++) CHECK(ps_get16(image + kPsHeader + k * kPsSlotBytes) == 0, "empty card: slot %d", k);
    }
    // a save and a load
    {
        FakeFs fs;
        store_ready();
        bool dir = false;
        Toy t = random_toy();
        ps_save(t, 4);
        CHECK(save_now(fs, &dir) == PS_OK && dir && fs.files.count("/presets/test.bin") && !fs.files.count("/presets/test.new"),
              "save: files");
        std::vector<uint8_t> want, got;
        slots_of(image, want);
        uint8_t img2[kPsImageBytes];
        CHECK(ps_load(fs, "test", img2, bufa, bufb) == PS_READY, "load after a save");
        slots_of(img2, got);
        CHECK(want == got && ps_get32(img2 + 8) == 1, "load: slots or count differ");
    }
    // the folder exists already
    {
        FakeFs fs;
        fs.dir = true;
        store_ready();
        bool dir = false;
        CHECK(save_now(fs, &dir) == PS_OK, "save with /presets there");
    }
    // power cut at every operation, over a series of saves: the load then
    // finds the last completed save or the one in progress, never less
    int cases = 0, newer = 0;
    for (int crash = 0; crash < 6; crash++) {
        for (int round = 0; round < 40; round++) {
            FakeFs fs;
            store_ready();
            bool dir = false;
            std::vector<uint8_t> done, doing, got;
            // a few completed saves first (round 0: none)
            for (int n = 0; n < round % 4; n++) {
                Toy t = random_toy();
                ps_save(t, (int)(rnd() % kPsSlots));
                if (rnd() % 4 == 0) ps_clear((int)(rnd() % kPsSlots));
                CHECK(save_now(fs, &dir) == PS_OK, "setup save");
            }
            slots_of(image, done);
            Toy t = random_toy();
            ps_save(t, (int)(rnd() % kPsSlots));
            slots_of(image, doing);
            fs.ops = 0;
            fs.crash_at = crash;
            bool cut = false;
            try {
                save_now(fs, &dir);
            } catch (const Crash &) {
                cut = true;
            }
            fs.crash_at = -1;
            uint8_t img2[kPsImageBytes];
            const int st = ps_load(fs, "test", img2, bufa, bufb);
            slots_of(img2, got);
            CHECK(st == PS_READY, "crash %d round %d: state %d", crash, round, st);
            CHECK(got == done || got == doing, "crash %d round %d: the load found neither save", crash, round);
            cases += cut;
            newer += cut && got == doing && got != done;
            // and the next save after the restart works and wins
            store_ready();
            memcpy(image, img2, kPsImageBytes);
            pstore().saves = ps_get32(img2 + 8);
            Toy t2 = random_toy();
            ps_save(t2, 1);
            std::vector<uint8_t> next;
            slots_of(image, next);
            bool dir2 = false;
            CHECK(save_now(fs, &dir2) == PS_OK, "crash %d round %d: the next save failed", crash, round);
            CHECK(ps_load(fs, "test", img2, bufa, bufb) == PS_READY, "after recovery");
            slots_of(img2, got);
            CHECK(got == next, "crash %d round %d: the next save was not found", crash, round);
            CHECK(!fs.files.count("/presets/test.new"), "crash %d round %d: a .new left after a good save", crash, round);
        }
    }
    CHECK(cases > 150 && newer > 20, "power cuts exercised: %d, the in-progress save kept %d", cases, newer);
    // a failure (not a cut) at each step: an error code, the files still load
    for (int fail = 0; fail < 6; fail++) {
        FakeFs fs;
        store_ready();
        bool dir = false;
        Toy t = random_toy();
        ps_save(t, 0);
        CHECK(save_now(fs, &dir) == PS_OK, "setup");
        std::vector<uint8_t> done, doing, got;
        slots_of(image, done);
        Toy u = random_toy();
        ps_save(u, 0);
        slots_of(image, doing);
        fs.ops = 0;
        fs.fail_at = fail;
        const int r = save_now(fs, &dir);
        fs.fail_at = -1;
        uint8_t img2[kPsImageBytes];
        CHECK(ps_load(fs, "test", img2, bufa, bufb) == PS_READY, "fail %d: state", fail);
        slots_of(img2, got);
        if (fail < 4) CHECK(r != PS_OK && (r >> 4) >= 2 && (r >> 4) <= 6, "fail %d: result %d", fail, r);
        CHECK(got == (r == PS_OK ? doing : done) || got == doing, "fail %d: lost the old save", fail);
    }
    // a corrupt .bin alone: ready and empty (nothing in it is usable)
    {
        FakeFs fs;
        store_ready();
        bool dir = false;
        Toy t = random_toy();
        ps_save(t, 0);
        save_now(fs, &dir);
        fs.files["/presets/test.bin"][100] ^= 1;
        CHECK(ps_load(fs, "test", image, bufa, bufb) == PS_READY && !ps_saved(0), "corrupt .bin");
        fs.files["/presets/test.bin"].resize(5000);
        CHECK(ps_load(fs, "test", image, bufa, bufb) == PS_READY, "an oversized .bin");
    }
    // a read error, a newer version: read-only, the files untouched
    {
        FakeFs fs;
        store_ready();
        bool dir = false;
        Toy t = random_toy();
        ps_save(t, 0);
        save_now(fs, &dir);
        fs.read_err = "/presets/test.bin";
        CHECK(ps_load(fs, "test", image, bufa, bufb) == PS_READONLY, "a read error is not read-only");
        fs.read_err = "";
        std::vector<uint8_t> &f = fs.files["/presets/test.bin"];
        f[4] = kPsVersion + 1;
        CHECK(ps_load(fs, "test", image, bufa, bufb) == PS_READONLY, "a newer file is not read-only");
    }
}

// ---- banks (lib/preset_banks.h)
// One pass of the writer thread (preset_board.h): the store's image, under
// the store's name, then written = want.
static int writer_pass(FakeFs &fs, bool *dir_ok) {
    PresetStore &s = pstore();
    const uint32_t want = s.want;
    if (want == s.written) return PS_OK;
    ps_snapshot(stage, [] {});
    const uint32_t saves = s.saves + 1;
    ps_seal(stage, saves);
    s.saves = saves;
    const int r = ps_write(fs, s.name, stage, bufa, dir_ok);
    s.written = want;
    return r;
}
// A sealed image with toy t in slot k, as a file.
static void put_bank(FakeFs &fs, const char *path, const Toy &t, int k, uint32_t saves) {
    uint8_t *keep = pstore().image;
    const uint32_t want = pstore().want, seq = pstore().seq;  // not a change of the store under test
    uint8_t img[kPsImageBytes];
    pstore().image = img;
    pstore().state = PS_READY;
    ps_empty(img, 0);
    ps_save(t, k);
    ps_seal(img, saves);
    fs.files[path] = std::vector<uint8_t>(img, img + kPsImageBytes);
    pstore().image = keep;
    pstore().want = want;
    pstore().seq = seq;
}
static bool recalls(int k, const Toy &want) {  // the shipped slot, then the save, over a zero toy
    Toy t;
    memset(&t, 0, sizeof t);
    PsReader r;
    if (pb_shipped(k, r)) t.recall_fields(r);
    if (ps_saved(k)) t.recall_fields(ps_reader(k));
    return same(t, want);
}

static void test_banks() {
    static uint8_t ship[3][kPsImageBytes], over[3][kPsImageBytes];
    FakeFs fs;
    fs.dir = true;
    store_ready();
    PresetBanks &b = pbanks();
    pb_init(b);
    const Toy a = random_toy(), sv = random_toy(), c = random_toy();
    put_bank(fs, "/qb/SETA.BIN", a, 2, 1);
    put_bank(fs, "/presets/test_SETA.bin", sv, 2, 5);  // a save over slot 3
    put_bank(fs, "/qb/BAD.BIN", a, 0, 1);
    fs.files["/qb/BAD.BIN"][40] ^= 1;  // the checksum fails
    put_bank(fs, "/qb/NEWER.BIN", a, 0, 1);
    fs.files["/qb/NEWER.BIN"][4] = kPsVersion + 1;
    put_bank(fs, "/qb/TWO.BIN", c, 0, 1);
    put_bank(fs, "/qb/THREE.BIN", a, 0, 1);
    put_bank(fs, "/presets/test_THREE.new", c, 1, 3);  // an interrupted save: only the .new
    fs.read_err = "/presets/test_TWO.bin";  // TWO's saves unreadable (and no .new): saving off

    CHECK(pb_load_bank(fs, "/qb", "SETA.BIN", "test", ship[0], over[0], bufa, bufb) && b.count == 1, "SETA not loaded");
    CHECK(std::strcmp(b.bank[1].name, "SETA") == 0 && std::strcmp(b.bank[1].store, "test_SETA") == 0, "SETA's names: %s, %s",
          b.bank[1].name, b.bank[1].store);
    CHECK(b.bank[1].state == PS_READY && b.bank[1].saves == 5, "SETA's saves: state %d, count %u", b.bank[1].state, b.bank[1].saves);
    CHECK(!pb_load_bank(fs, "/qb", "BAD.BIN", "test", ship[1], over[1], bufa, bufb) && b.count == 1, "a bad checksum loaded");
    CHECK(!pb_load_bank(fs, "/qb", "NEWER.BIN", "test", ship[1], over[1], bufa, bufb) && b.count == 1, "a newer format loaded");
    CHECK(!pb_load_bank(fs, "/qb", "MISSING.BIN", "test", ship[1], over[1], bufa, bufb) && b.count == 1, "a missing file loaded");
    CHECK(!pb_load_bank(fs, "/qb", "TWO.BIN", "a_patch_name_1234", ship[1], over[1], bufa, bufb) && b.toolong == 1 && b.count == 1,
          "a store name over 20 characters loaded");
    CHECK(pb_load_bank(fs, "/qb", "TWO.BIN", "test", ship[1], over[1], bufa, bufb) && b.count == 2, "TWO not loaded");
    CHECK(b.bank[2].state == PS_READONLY, "TWO: an unreadable saves file did not turn saving off");
    CHECK(pb_load_bank(fs, "/qb", "THREE.BIN", "test", ship[2], over[2], bufa, bufb) && b.count == 3 && b.bank[3].state == PS_READY &&
              b.bank[3].saves == 3,
          "THREE: its interrupted save not adopted");

    // bank 0 current: no shipped slots; SETA: its shipped slot under its save
    PsReader r;
    CHECK(!pb_shipped(2, r) && b.cur == 0, "bank 0 has shipped slots");
    CHECK(pb_select(1) && pstore().image == over[0] && std::strcmp(pstore().name, "test_SETA") == 0 && pstore().saves == 5,
          "select SETA: the store is not SETA's saves");
    CHECK(recalls(2, sv) && pb_shipped(2, r) && !pb_shipped(0, r), "SETA slot 3: not the save over the shipped slot");
    ps_clear(2);  // Select + pad: the shipped slot back
    CHECK(recalls(2, a), "SETA slot 3 cleared: not the shipped slot");
    // a save in SETA: no switch until it is written, then to SETA's file
    bool dir_ok = false;
    ps_save(c, 4);
    CHECK(!pb_idle() && !pb_select(0) && b.cur == 1, "a switch while a save waits for the writer");
    CHECK(writer_pass(fs, &dir_ok) == PS_OK && pb_idle(), "SETA's save not written");
    CHECK(fs.files.count("/presets/test_SETA.bin") && !fs.files.count("/presets/test.bin"), "the save went to another file");
    CHECK(pb_select(0) && pstore().image == image && std::strcmp(pstore().name, "test") == 0 && pstore().saves == 0 &&
              pstore().state == PS_READY,
          "back to bank 0: not bank 0's store");
    CHECK(!ps_saved(4) && !pb_shipped(2, r), "bank 0 sees SETA's slots");
    // the save count travels with its bank
    CHECK(pb_select(1) && pstore().saves == 6, "SETA's count after its save: %u (want 6: 5, then one write for the clear and the save)",
          pstore().saves);
    uint8_t img2[kPsImageBytes];
    CHECK(ps_load(fs, "test_SETA", img2, bufa, bufb) == PS_READY && ps_get32(img2 + 8) == 6, "SETA's file has another count");
    // TWO: its shipped slot, saving off; THREE: its .new
    CHECK(pb_select(2) && recalls(0, c) && pstore().state == PS_READONLY && !ps_save(a, 5), "TWO: shipped, read-only");
    CHECK(pb_select(3) && recalls(0, a) && recalls(1, c) && ps_saved(1), "THREE: shipped slot 1, the .new's slot 2");
    CHECK(pb_select(0) && pb_select(0) && b.cur == 0 && !pb_select(4) && !pb_select(-1), "bank indices");
    pb_init(b);
}

int main() {
    test_format();
    test_records();
    test_save();
    test_gesture();
    test_snapshot();
    test_protocol();
    test_banks();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("presets: all tests passed\n");
    return 0;
}
