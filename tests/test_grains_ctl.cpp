// Host tests for the grains patch around the engine: WAV loading
// (lib/wav.h, lib/grains_bank.h), the controller (lib/grains_ctl.h) and the
// voice (lib/grains_voice.h). make test
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../lib/grains_voice.h"
#include "preset_test.h"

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

// ---------------------------------------------------------------- WAV files

static void put16(std::vector<uint8_t> &v, uint32_t x) { v.push_back(x & 255); v.push_back(x >> 8 & 255); }
static void put32(std::vector<uint8_t> &v, uint32_t x) { put16(v, x & 0xFFFF); put16(v, x >> 16); }
static void put4(std::vector<uint8_t> &v, const char *s) { v.insert(v.end(), s, s + 4); }

// Value of frame i, channel c, in [-1, 1): a different ramp per channel.
static double test_value(int i, int c) { return std::fmod(0.001 * i * (c + 1) + 0.25 * c, 2.0) - 1.0; }

struct WavSpec {
    uint16_t format, channels, bits;
    uint32_t rate, frames;
    bool extensible, list_before, odd_chunk, stream_size;
    uint32_t truncate;  // bytes cut from the end
};

static std::vector<uint8_t> make_wav(const WavSpec &s) {
    std::vector<uint8_t> v;
    const uint16_t ba = s.channels * (s.bits / 8);
    put4(v, "RIFF"); put32(v, 0); put4(v, "WAVE");
    if (s.list_before) { put4(v, "LIST"); put32(v, 26); for (int i = 0; i < 26; i++) v.push_back('x'); }
    put4(v, "fmt ");
    put32(v, s.extensible ? 40 : 16);
    put16(v, s.extensible ? 0xFFFE : s.format); put16(v, s.channels); put32(v, s.rate);
    put32(v, s.rate * ba); put16(v, ba); put16(v, s.bits);
    if (s.extensible) {
        put16(v, 22); put16(v, s.bits); put32(v, 3);
        put16(v, s.format); for (int i = 0; i < 14; i++) v.push_back(0);  // GUID: subformat first
    }
    if (s.odd_chunk) { put4(v, "junk"); put32(v, 3); v.push_back(1); v.push_back(2); v.push_back(3); v.push_back(0); }
    put4(v, "data"); put32(v, s.stream_size ? 0xFFFFFFFFu : s.frames * ba);
    for (uint32_t i = 0; i < s.frames; i++)
        for (int c = 0; c < s.channels; c++) {
            const double x = test_value(i, c);
            if (s.format == 3) { float f = (float)x; uint32_t u; memcpy(&u, &f, 4); put32(v, u); }
            else if (s.bits == 16) put16(v, (uint32_t)(int32_t)lrint(x * 32767));
            else if (s.bits == 24) { const int32_t q = (int32_t)lrint(x * 8388607); v.push_back(q & 255); v.push_back(q >> 8 & 255); v.push_back(q >> 16 & 255); }
            else if (s.bits == 32) put32(v, (uint32_t)(int32_t)lrint(x * 2147483647.0));
            else v.push_back((uint8_t)(128 + lrint(x * 127)));
        }
    put4(v, "LIST"); put32(v, 4); put4(v, "INFO");  // a chunk after the data: not audio
    const uint32_t riff = (uint32_t)v.size() - 8;
    memcpy(&v[4], &riff, 4);
    v.resize(v.size() - s.truncate);
    return v;
}

// Reads from memory, and checks the SD driver's rule: a read of a sector or
// more starts at a multiple of 512 into a 4-byte aligned buffer.
struct MemReader {
    const std::vector<uint8_t> *f;
    int violations;
    uint32_t read(uint32_t off, uint8_t *buf, uint32_t n) {
        if (n >= 512 && (off % 512 != 0 || (uintptr_t)buf % 4 != 0)) violations++;
        if (off >= f->size()) return 0;
        const uint32_t k = (uint32_t)std::min<size_t>(n, f->size() - off);
        memcpy(buf, f->data() + off, k);
        return k;
    }
};

// Exact-size heap blocks, so ASan traps any write past a loaded source.
struct HeapAlloc {
    std::vector<void *> blocks;
    void *operator()(uint32_t n) { void *p = malloc(n); blocks.push_back(p); return p; }
    ~HeapAlloc() { for (void *p : blocks) free(p); }
};

static void test_wav() {
    const WavSpec specs[] = {
        {1, 1, 16, 44100, 3001, false, false, false, false, 0},
        {1, 2, 16, 48000, 5000, false, true, true, false, 0},
        {1, 1, 24, 48000, 3000, false, false, true, false, 0},
        {1, 2, 24, 96000, 2900, false, true, false, false, 0},  // 6-byte frames straddle every block
        {1, 2, 32, 48000, 2100, false, false, false, false, 0},
        {3, 2, 32, 22050, 2500, false, false, false, false, 0},
        {1, 2, 16, 48000, 2222, true, false, false, false, 0},
        {3, 1, 32, 48000, 1500, true, true, false, false, 0},
        {1, 1, 16, 48000, 4000, false, false, false, true, 0},  // stream: data size 0xFFFFFFFF
        {1, 2, 16, 48000, 4000, false, false, false, false, 1000},  // truncated
    };
    for (const WavSpec &s : specs) {
        const std::vector<uint8_t> file = make_wav(s);
        MemReader rd = {&file, 0};
        HeapAlloc alloc;
        std::vector<uint32_t> stage((kMaxBlockAlign + kStage) / 4);
        const GrainSource src = load_wav(rd, (uint32_t)file.size(), (uint8_t *)stage.data(), alloc);
        uint32_t want = s.frames;
        if (s.truncate) want = (uint32_t)(s.frames - (s.truncate - 12 + s.channels * (s.bits / 8) - 1) / (s.channels * (s.bits / 8)));
        // A stream size reads to the end of the file: the trailing LIST chunk
        // (12 bytes) becomes 6 more 16-bit mono frames.
        if (s.stream_size) want += 6;
        CHECK(src.len == (int32_t)want, "fmt %d ch %d bits %d: %d frames, want %u", s.format, s.channels, s.bits, src.len, want);
        CHECK(rd.violations == 0, "fmt %d ch %d bits %d: %d unaligned sector reads", s.format, s.channels, s.bits, rd.violations);
        CHECK(std::fabs(src.ratio - s.rate / 48000.0f) < 1e-6f, "ratio %g", src.ratio);
        double worst = 0;
        const int32_t check = s.stream_size ? (int32_t)s.frames : src.len;
        for (int32_t i = 0; src.data && i < check; i++) {
            double x = test_value(i, 0);
            if (s.channels > 1) x = 0.5 * (x + test_value(i, 1));
            worst = std::fmax(worst, std::fabs(src.data[i] / 32767.0 - x));
        }
        CHECK(worst < 1e-4, "fmt %d ch %d bits %d: sample error %g", s.format, s.channels, s.bits, worst);
    }
    // Rejected: 8-bit, not RIFF, too short, no data chunk.
    const WavSpec bad8 = {1, 1, 8, 48000, 1000, false, false, false, false, 0};
    std::vector<uint8_t> f8 = make_wav(bad8), junk(4000, 7), tiny = make_wav(specs[0]);
    tiny.resize(30);
    const std::vector<uint8_t> *bad[3] = {&f8, &junk, &tiny};
    for (const std::vector<uint8_t> *f : bad) {
        MemReader rd = {f, 0};
        HeapAlloc alloc;
        std::vector<uint32_t> stage((kMaxBlockAlign + kStage) / 4);
        const GrainSource src = load_wav(rd, (uint32_t)f->size(), (uint8_t *)stage.data(), alloc);
        CHECK(src.len == 0 && alloc.blocks.empty(), "a bad file loaded (%d frames)", src.len);
    }
    // Garbage chunk sizes must not loop or read out of bounds.
    std::vector<uint8_t> g = make_wav(specs[0]);
    const uint32_t huge = 0xFFFFFFF0u;
    memcpy(&g[16], &huge, 4);  // fmt chunk size
    MemReader rd = {&g, 0};
    WavFormat wf;
    CHECK(!wav_parse(rd, (uint32_t)g.size(), wf), "huge chunk accepted");
}

static void test_fallback() {
    const int32_t n = (int32_t)(kFallbackSeconds * kSampleRate);
    std::vector<int16_t> mem(n);
    Bank &b = bank();
    bank_init(b, mem.data(), n);
    CHECK(b.count == 1 && b.src[0].len == n && b.src[0].data == mem.data(), "built-in source not published");
    int peak = 0;
    double e0 = 0, e1 = 0;  // brightness: energy of the first difference, first and last 0.1 s
    for (int32_t i = 1; i < n; i++) {
        peak = std::max(peak, std::abs((int)mem[i]));
        const double d = (mem[i] - mem[i - 1]) / 32768.0;
        if (i < 4800) e0 += d * d;
        if (i >= n - 4800) e1 += d * d;
    }
    CHECK(peak > 8000 && peak < 32767, "built-in source peak %d", peak);
    CHECK(e1 > 20 * e0, "built-in source does not brighten: %g -> %g", e0, e1);
    CHECK(&bank_source(b, 5) == &b.src[0] && &bank_source(b, 0) == &b.src[0], "bank_source fallback");
}

// ---------------------------------------------------------------- controller

static void cc16(GrainsCtl &c, uint8_t cc, int count = 9) { c.midi(0xBF, cc, 127, count); c.midi(0xBF, cc, 0, count); }

static void test_keys() {
    GrainsCtl c;
    c.init();
    c.midi(0x90, 60, 100, 1);
    CHECK(c.gate && c.sounding == 60 && c.strikes == 1 && c.notes == 1, "first key");
    c.midi(0x90, 64, 50, 1);
    CHECK(c.sounding == 64 && c.strikes == 1 && c.notes == 2, "legato key must not start a phrase");
    c.midi(0x90, 64, 0, 1);  // note-on velocity 0 = release
    CHECK(c.gate && c.sounding == 60, "release returns to the held key");
    c.midi(0x80, 60, 0, 1);
    CHECK(!c.gate, "all keys up: gate off");
    c.midi(0x90, 62, 100, 1);
    CHECK(c.strikes == 2, "new phrase");
    c.midi(0x80, 62, 0, 1);

    cc16(c, 115);  // Play: HOLD on
    CHECK(c.hold, "hold on");
    c.midi(0x90, 67, 100, 1);
    c.midi(0x80, 67, 0, 1);
    CHECK(c.gate && c.sounding == 67, "hold keeps the note");
    c.midi(0x90, 69, 100, 1);
    CHECK(c.strikes == 4 && c.sounding == 69, "a key after release under hold starts a phrase");
    c.midi(0x80, 69, 0, 1);
    cc16(c, 115);  // Play: HOLD off
    CHECK(!c.hold && !c.gate, "hold off ends the note");

    c.midi(0xB0, 64, 127, 1);  // pedal down
    c.midi(0x90, 72, 100, 1);
    c.midi(0x80, 72, 0, 1);
    CHECK(c.gate, "pedal keeps the note");
    c.midi(0xB0, 64, 0, 1);
    CHECK(!c.gate, "pedal up ends it");

    for (int n = 40; n < 40 + 2 * kNoteStack; n++) c.midi(0x90, (uint8_t)n, 90, 1);  // overflow the stack
    CHECK(c.nstack == kNoteStack && c.sounding == 40 + 2 * kNoteStack - 1, "full stack");
    for (int n = 40; n < 40 + 2 * kNoteStack; n++) c.midi(0x80, (uint8_t)n, 0, 1);
    CHECK(c.nstack == 0 && !c.gate, "stack empties");
}

static void test_controls() {
    GrainsCtl c;
    c.init();
    c.midi(0xB0, 41, 30, 9);  // knob 1 in pot mode 2 = GRAIN page, not yet caught up: scaled pickup
    CHECK(c.page == GPAGE_GRAIN, "pot mode 2 = GRAIN page");
    c.midi(0xB0, 41, 0, 9);
    CHECK(c.knob[GPAGE_GRAIN][GK_DENSITY] == 0, "density follows to 0: %d", c.knob[GPAGE_GRAIN][GK_DENSITY]);
    CHECK(c.knob[GPAGE_SOUND][K_LFORATE] == kGrainPresets[0].knob[GPAGE_SOUND][K_LFORATE], "LFO RATE untouched");
    c.midi(0xB0, 23, 64, 9);
    CHECK(c.page == GPAGE_SOUND && GK_POSITION == 2 && GK_SIZE == 3 && GK_SPICE == 4, "pot mode 1 = SOUND page; POSITION, SIZE, SPICE stored in TIMBRE's, COLOR's, SPICE's places");
    c.midi(0xB0, 58, 64, 9);
    CHECK(c.page == GPAGE_FX, "pot mode 3 = FX page");
    cc16(c, 51); cc16(c, 104); cc16(c, 106);
    CHECK(c.page == GPAGE_FX, "the old page buttons do nothing");
    const int m0 = c.mode;
    cc16(c, 116);
    CHECK(c.mode == (m0 + 1) % NUM_GMODES, "Stop = next grain mode");
    cc16(c, 116); cc16(c, 116);
    CHECK(c.mode == m0, "three modes, then round");
    {   // PATCH pad mode bottom row (ch 14): patches 9-16 since 2026-12-05, not presets
        const int p0 = c.preset;
        c.midi(0x9D, patch_pad_note(6), 100, 9);
        CHECK(c.preset == p0, "PATCH pad mode bottom pad 7 (ch 14) changed the preset");
    }
    const bool mp0 = c.modpos;
    c.midi(0xB0, 14, 127, 9);
    CHECK(c.modpos != mp0, "fader button 4: the press that sends 127 acts");
    c.midi(0xB0, 14, 0, 9);
    CHECK(c.modpos == mp0, "fader button 4: the next press (0) acts too");
    cc16(c, 75);
    c.tick();
    CHECK(c.freeze_latch && gbus().freeze, "Quantise = freeze latch");
    c.source = 1;
    cc16(c, 103, 3);
    CHECK(c.source == 2, "track > steps the source");
    cc16(c, 103, 3);
    CHECK(c.source == 0, "and wraps: %d", c.source);
    c.source = 7;  // a preset source that is not loaded
    cc16(c, 102, 3);
    CHECK(c.source == 1, "track < from a missing source: %d", c.source);
    cc16(c, 103, 0);
    CHECK(c.source == 1, "no sources: no step");
    c.midi(0x99, 38, 90, 9);  // bottom pad 3 = SCRUB
    c.midi(0xA9, 38, 20, 9);  // pressure
    c.tick();
    CHECK(std::fabs(gbus().position - 20 / 127.0f) < 1e-6f, "SCRUB pressure sets the position");
    c.midi(0x99, 38, 0, 9);
    c.midi(0x99, 41, 100, 9);  // top pad 2 = preset 1
    CHECK(c.preset == 1 && c.mode == kGrainPresets[1].mode, "pad preset");
    cc16(c, 74);
    CHECK(c.mode >= 0 && c.mode < NUM_GMODES, "dice");
    cc16(c, 77);
    CHECK(c.preset == 0, "Undo = preset 0");
}

static void test_maps() {
    CHECK(scan_speed(64) == 0.0f && scan_speed(61) == 0.0f && scan_speed(67) == 0.0f, "scan centre still");
    CHECK(scan_speed(60) < 0.0f && scan_speed(68) > 0.0f, "scan dead band too wide");
    CHECK(std::fabs(scan_speed(127) - 4.0f) < 0.01f && std::fabs(scan_speed(0) + 4.0f) < 0.1f, "scan ends");
    CHECK(std::fabs(scan_speed(107) - 1.0f) < 0.05f && std::fabs(scan_speed(21) + 1.0f) < 0.05f, "scan x1 at 107/21: %g %g", scan_speed(107), scan_speed(21));
    for (int v = 68; v < 127; v++) CHECK(scan_speed((uint8_t)(v + 1)) > scan_speed((uint8_t)v), "scan not increasing at %d", v);
    CHECK(std::fabs(grain_size(0) - 0.005f) < 1e-5f && std::fabs(grain_size(127) - 1.0f) < 1e-3f, "size range");
    CHECK(std::fabs(grain_density(0) - 0.5f) < 1e-4f && std::fabs(grain_density(127) - 200.0f) < 0.1f, "density range");
    CHECK(grain_burst(0) == 1 && grain_burst(127) == kMaxGrains, "burst range");
    for (int i = 0; i < kNumGrainPresets; i++) {
        const GrainPreset &p = kGrainPresets[i];
        bool ok = p.mode < NUM_GMODES && p.source >= 1 && p.source <= 8 && p.fmode < 3 && p.lfo_target < NUM_GLFO_TARGETS && p.lfo_wave < kNumLfoWaves;
        for (int g = 0; g < NUM_GPAGES; g++)
            for (int k = 0; k < 8; k++) ok = ok && p.knob[g][k] <= 127;
        for (int f = 0; f < 8; f++) ok = ok && p.fader[f] <= 127;
        CHECK(ok, "preset %d out of range", i);
    }
}

// ---------------------------------------------------------------- voice

static void test_voice() {
    const int32_t n = (int32_t)(kFallbackSeconds * kSampleRate);
    std::vector<int16_t> mem(n);
    bank_init(bank(), mem.data(), n);
    for (int mode = 0; mode < NUM_GMODES; mode++) {
        GrainsCtl c;
        c.init();
        c.mode = mode;
        c.tick();
        static GrainVoice v;
        v.init(77);
        double held = 0, after = 0, peak = 0;
        bool finite = true;
        const int blocks = (int)(3.0f * kControlRate);
        for (int k = 0; k < blocks; k++) {
            if (k == 10) c.midi(0x90, 60, 110, 1);
            if (k == (int)kControlRate) c.midi(0x80, 60, 0, 1);
            c.tick();
            float l[kBlock], r[kBlock];
            v.render(l, r);
            for (int i = 0; i < kBlock; i++) {
                finite = finite && std::isfinite(l[i]) && std::isfinite(r[i]);
                peak = std::fmax(peak, std::fmax(std::fabs(l[i]), std::fabs(r[i])));
                if (k > 300 && k < (int)kControlRate) held += l[i] * l[i];
                if (k > 2.5f * kControlRate) after += l[i] * l[i];
            }
        }
        CHECK(finite, "mode %d: non-finite output", mode);
        CHECK(peak <= 0.5 + 1e-6, "mode %d: peak %g above 0.5", mode, peak);
        CHECK(held > 1.0, "mode %d: silent while held (energy %g)", mode, held);
        CHECK(after < 1e-6, "mode %d: still sounding after release (energy %g)", mode, after);
        std::printf("info: mode %d: peak %.3f, energy held %.1f\n", mode, peak, held);
    }
}

// Saved presets (lib/preset_store.h): the gesture over MIDI, the round trip
// of random panels, and coverage: the records of preset i laid over preset j
// give preset i's buses, for every pair (a field load() sets but the records
// miss would show). The controller publishes in tick(), which also moves
// the LFO: the buses are compared as a copy of the controller would publish
// them from the same clock (LFO, tick count). grains handles MIDI in the
// MIDI threads, so a saved preset, a save and a restore wait for tick():
// the MIDI handler then writes nothing but the request.
static GrainsCtl sgc;
static const int kCount = 9;  // the built-in source and the starter bank
static void pub_at(const Lfo &lfo, uint32_t ticks) {
    static GrainsCtl y;
    memcpy(&y, &sgc, sizeof y);
    y.lfo = lfo; y.ticks = ticks;
    y.ps_req = 0;
    y.tick();
}
struct GrainPub {
    pstest::Snap<Bus> b;
    pstest::Snap<GrainBus> g;
    Lfo lfo;
    uint32_t ticks;
    void take() {
        lfo = sgc.lfo; ticks = sgc.ticks;
        pub_at(lfo, ticks);
        b.take(bus()); g.take(gbus());
    }
    bool same() const { pub_at(lfo, ticks); return b.same(bus()) && g.same(gbus()); }
};
static void midi(uint8_t s, uint8_t d1, uint8_t d2) { sgc.midi(s, d1, d2, kCount); }
static void lock(int v) { midi(0xBF, 52, (uint8_t)v); }
static void select_(int v) { midi(0xBF, 51, (uint8_t)v); }
static uint8_t top_pad_note(int k) { return (uint8_t)(k < 4 ? 40 + k : 44 + k); }
static void top_pad(int k) { midi(0x99, top_pad_note(k), 100); midi(0x89, top_pad_note(k), 0); sgc.tick(); }
static bool midi_writes_only_request(uint8_t s, uint8_t d1, uint8_t d2) {
    static uint8_t before[sizeof(GrainsCtl)];
    memcpy(before, &sgc, sizeof sgc);
    midi(s, d1, d2);
    const uint8_t req = sgc.ps_req;
    const PsGesture gs = sgc.psg;
    memcpy(&sgc.psg, before + offsetof(GrainsCtl, psg), sizeof sgc.psg);
    sgc.ps_req = before[offsetof(GrainsCtl, ps_req)];
    const bool same = memcmp(before, &sgc, sizeof sgc) == 0;
    sgc.ps_req = req;
    sgc.psg = gs;
    return same;
}
static void test_saved_presets() {
    pstest::ready();
    sgc.init();
    for (int t = 0; t < 500; t++) sgc.tick();  // the LFO somewhere other than its start
    const uint32_t nrec = pstest::record_bytes(sgc);
    CHECK(nrec <= kPsSlotBytes - 2, "grains records %u bytes, slot %u", nrec, kPsSlotBytes - 2);
    std::printf("grains saved preset: %u bytes of records\n", nrec);
    GrainPub want;
    uint8_t buf[kPsSlotBytes];
    for (int i = 0; i < kNumGrainPresets; i++)
        for (int j = 0; j < kNumGrainPresets; j++) {
            sgc.apply_preset(i);
            want.take();
            const PsReader r = pstest::records(sgc, buf, sizeof buf);
            sgc.apply_preset(j);
            sgc.recall_fields(r);
            CHECK(want.same(), "preset %d's records over preset %d: another bus", i + 1, j + 1);
        }
    // the source is checked against the bank's size, not the sources loaded
    {
        sgc.apply_preset(0);
        sgc.source = kMaxSources - 1;
        const PsReader r = pstest::records(sgc, buf, sizeof buf);
        sgc.apply_preset(1);
        sgc.recall_fields(r);
        CHECK(sgc.source == kMaxSources - 1, "source %d not recalled", kMaxSources - 1);
        uint8_t *v = const_cast<uint8_t *>(r.find(6, 1));
        CHECK(v != 0, "no source record");
        if (v) *v = (uint8_t)kMaxSources;
        sgc.apply_preset(1);
        sgc.recall_fields(r);
        CHECK(sgc.source == kGrainPresets[1].source, "source %d out of range recalled: %d", kMaxSources, sgc.source);
    }
    // random panels: save with the gesture, play another preset, recall
    uint32_t seed = 11;
    auto rnd = [&seed]() { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; };
    // source, mode, dice, Undo, Loop (not Play, Quantise or Click: HOLD, the freeze latch and a tapped rate are not saved)
    static const uint8_t cc16s[] = {102, 103, 116, 74, 77, 118};
    int bad = 0, bad_midi = 0;
    for (int it = 0; it < 300; it++) {
        for (int m = 0; m < 12; m++) {
            const uint32_t x = rnd() % 5, v = rnd() % 128;
            if (x == 0) midi(0xB0, (uint8_t)(21 + rnd() % 8), (uint8_t)v);        // SOUND
            else if (x == 1) midi(0xB0, (uint8_t)(41 + rnd() % 8), (uint8_t)v);   // GRAIN
            else if (x == 2) midi(0xB0, (uint8_t)(51 + rnd() % 8), (uint8_t)v);   // FX
            else if (x == 3) midi(0xB0, (uint8_t)(rnd() % 2 ? 71 + rnd() % 8 : 11 + rnd() % 8), (uint8_t)v);  // faders, buttons 1-8
            else { sgc.ticks += 977; midi(0xBF, cc16s[rnd() % 6], 127); }
            sgc.tick();
        }
        const int k = (int)(rnd() % 8), j = (int)((k + 1 + rnd() % 7) % 8);
        want.take();
        const uint32_t w0 = pstore().want;
        lock(127);
        if (!midi_writes_only_request(0x99, top_pad_note(k), 100) || pstore().want != w0) bad_midi++;
        midi(0x89, top_pad_note(k), 0);
        sgc.tick();
        lock(0);
        if (!want.same() || sgc.preset != k || pstore().want != w0 + 1 || !ps_saved(k)) bad++;
        top_pad(j);
        if (!midi_writes_only_request(0x99, top_pad_note(k), 100)) bad_midi++;  // saved: deferred whole
        midi(0x89, top_pad_note(k), 0);
        sgc.tick();
        if (!want.same() || sgc.preset != k) bad++;
    }
    CHECK(bad == 0, "random panels: %d of 300 saves or recalls differ", bad);
    CHECK(bad_midi == 0, "random panels: the MIDI handler wrote the panel %d times", bad_midi);
    // a released Lock, and one held over 3 s, recall instead
    const uint32_t w0 = pstore().want;
    lock(127); lock(0); top_pad(2);
    CHECK(pstore().want == w0 && sgc.preset == 2, "a released Lock saved");
    lock(127);
    for (uint32_t t = 0; t <= kPsArmTicks + 1; t++) sgc.tick();
    top_pad(3);
    CHECK(pstore().want == w0 && sgc.preset == 3, "Lock armed after 3 s");
    // Select + pad: the built-in back, and heard at once
    GrainPub builtin;
    pstest::absent();
    sgc.init();
    sgc.apply_preset(4);
    builtin.take();
    pstest::ready();
    sgc.init();
    midi(0xB0, 73, 5); sgc.tick();     // fader 3 (cutoff) jumps at power-on
    lock(127); top_pad(4); lock(0); sgc.tick();
    CHECK(ps_saved(4), "slot 5 not saved");
    top_pad(0);
    select_(127);
    CHECK(midi_writes_only_request(0x99, top_pad_note(4), 100), "Select + pad: the MIDI handler wrote the panel");
    sgc.tick();
    select_(0);
    CHECK(!ps_saved(4) && builtin.same() && sgc.preset == 4, "Select + pad: not the built-in");
    // power-on, Undo and NEXT PRESET recall a saved preset 1
    midi(0xB0, 73, 9); sgc.tick();
    lock(127); top_pad(0); lock(0); sgc.tick();
    want.take();
    sgc.init();
    CHECK(want.same(), "power-on is not the saved preset 1");
    top_pad(5);
    cc16(sgc, 77, kCount); sgc.tick();
    CHECK(want.same() && sgc.preset == 0, "Undo is not the saved preset 1");
    top_pad(7);
    midi(0xB0, 19, 127); sgc.tick();  // fader button 9: next preset, 8 -> 1
    CHECK(want.same() && sgc.preset == 0, "NEXT PRESET is not the saved preset 1");
    // no store: the gesture does nothing
    pstest::absent();
    sgc.init();
    want.take();
    lock(127); top_pad(6); lock(0); sgc.tick();
    CHECK(want.same() && sgc.preset == 0 && !ps_saved(6), "without a store the gesture acted");
    pstest::absent();
}

// The panel (2026-12-18, the common ground): every value on exactly one
// control; each CC moves the value written out here (independently of
// kGPanelKnob / kGPanelFader); power-on jumps; pickup follows the value
// after a preset and after dice; LFO RATE (fader 1) sets the LFO's rate.
static void test_panel() {
    int seen[NUM_GV] = {0};
    for (int g = 0; g < NUM_GPAGES; g++)
        for (int k = 0; k < 8; k++) seen[kGPanelKnob[g][k]]++;
    for (int f = 0; f < NUM_FADERS; f++) seen[kGPanelFader[f]]++;
    int bad = 0;
    for (int id = 0; id < NUM_GV; id++) bad += seen[id] != 1;
    CHECK(bad == 0, "panel: %d values not on exactly one control", bad);

    struct Want { int cc; uint8_t *(*at)(GrainsCtl &); const char *name; };
    static const Want want[] = {
        {71, [](GrainsCtl &c) { return &c.knob[GPAGE_SOUND][K_LFORATE]; }, "fader 1 LFO RATE"},
        {72, [](GrainsCtl &c) { return &c.knob[GPAGE_SOUND][K_LFOAMT]; }, "fader 2 LFO AMOUNT"},
        {73, [](GrainsCtl &c) { return &c.knob[GPAGE_SOUND][K_CUTOFF]; }, "fader 3 CUTOFF"},
        {74, [](GrainsCtl &c) { return &c.knob[GPAGE_SOUND][K_RESO]; }, "fader 4 RESONANCE"},
        {75, [](GrainsCtl &c) { return &c.knob[GPAGE_SOUND][GK_POSITION]; }, "fader 5 POSITION"},
        {76, [](GrainsCtl &c) { return &c.knob[GPAGE_SOUND][GK_SIZE]; }, "fader 6 SIZE"},
        {77, [](GrainsCtl &c) { return &c.knob[GPAGE_SOUND][GK_SPICE]; }, "fader 7 SPICE"},
        {78, [](GrainsCtl &c) { return &c.knob[GPAGE_SOUND][K_ENVAMT]; }, "fader 8 ENV AMT"},
        {79, [](GrainsCtl &c) { return &c.fader[F_MASTER]; }, "fader 9 volume"},
        {21, [](GrainsCtl &c) { return &c.fader[F_AA]; }, "knob 1 amp A"},
        {22, [](GrainsCtl &c) { return &c.fader[F_AD]; }, "knob 2 amp D"},
        {23, [](GrainsCtl &c) { return &c.fader[F_AS]; }, "knob 3 amp S"},
        {24, [](GrainsCtl &c) { return &c.fader[F_AR]; }, "knob 4 amp R"},
        {25, [](GrainsCtl &c) { return &c.fader[F_MA]; }, "knob 5 mod A"},
        {26, [](GrainsCtl &c) { return &c.fader[F_MD]; }, "knob 6 mod D"},
        {27, [](GrainsCtl &c) { return &c.fader[F_MS]; }, "knob 7 mod S"},
        {28, [](GrainsCtl &c) { return &c.fader[F_MR]; }, "knob 8 mod R"},
    };
    for (const Want &w : want) {
        static GrainsCtl c, ref;
        c.init();
        ref = c;
        c.midi(0xB0, (uint8_t)w.cc, 37, 9);  // power-on: the SOUND knobs and the faders jump
        CHECK(*w.at(c) == 37, "%s: CC %d did not set its value (%d)", w.name, w.cc, *w.at(c));
        *w.at(ref) = 37;
        bool same = true;
        for (int g = 0; g < NUM_GPAGES; g++)
            for (int i = 0; i < 8; i++) same = same && c.knob[g][i] == ref.knob[g][i];
        for (int f = 0; f < NUM_FADERS; f++) same = same && c.fader[f] == ref.fader[f];
        CHECK(same, "%s: CC %d moved another value", w.name, w.cc);
    }
    for (int i = 0; i < 8; i++) {  // GRAIN (pot mode 2) and FX (pot mode 3) knobs: their own values, picked up
        static GrainsCtl c;
        c.init();
        c.midi(0xB0, (uint8_t)(41 + i), 127, 9); c.midi(0xB0, (uint8_t)(41 + i), 0, 9);
        CHECK(c.knob[GPAGE_GRAIN][i] == 0, "pot mode 2 knob %d: not GRAIN value %d", i + 1, i);
        c.init();
        c.midi(0xB0, (uint8_t)(51 + i), 127, 9); c.midi(0xB0, (uint8_t)(51 + i), 0, 9);
        CHECK(c.knob[GPAGE_FX][i] == 0, "pot mode 3 knob %d: not FX value %d", i + 1, i);
    }
    {   // fader buttons: 1 LFO WAVE (under LFO RATE), 2 LFO TARGET, 3 FILTER MODE (under CUTOFF)
        static GrainsCtl c;
        c.init();
        const int w0 = c.lfo_wave, t0 = c.lfo_target, f0 = c.fmode;
        c.midi(0xB0, 11, 127, 9);
        CHECK(c.lfo_wave == (w0 + 1) % kNumLfoWaves && c.fmode == f0 && c.lfo_target == t0, "button 1: LFO wave %d, fmode %d", c.lfo_wave, c.fmode);
        c.midi(0xB0, 12, 127, 9);
        CHECK(c.lfo_target == (t0 + 1) % NUM_GLFO_TARGETS && c.lfo_wave == (w0 + 1) % kNumLfoWaves, "button 2: LFO target %d", c.lfo_target);
        c.midi(0xB0, 13, 127, 9);
        CHECK(c.fmode == (f0 + 1) % 3 && c.lfo_wave == (w0 + 1) % kNumLfoWaves, "button 3: fmode %d, LFO wave %d", c.fmode, c.lfo_wave);
    }
    {   // LFO RATE is fader 1; SOUND knob 1 (amp attack) leaves the rate
        static GrainsCtl c;
        c.init();
        const float hz0 = c.lfo_hz;
        c.midi(0xB0, 21, 127, 9);
        CHECK(c.lfo_hz == hz0, "knob 1 changed the LFO rate");
        c.midi(0xB0, 71, 127, 9);
        CHECK(std::fabs(c.lfo_hz - 20.0f) < 0.05f, "fader 1 did not set the LFO rate (%g)", c.lfo_hz);
    }
    {   // pickup per value after a preset: fader 6 at 0 and knob 6 at 127
        static GrainsCtl c;
        c.init();
        c.midi(0xB0, 76, 0, 9); c.midi(0xB0, 26, 127, 9);
        c.apply_preset(1);
        const int p1 = kGrainPresets[1].knob[GPAGE_SOUND][GK_SIZE], d1 = kGrainPresets[1].fader[F_MD];
        CHECK(p1 > 0 && !c.picked[GV_SOUND + GK_SIZE] && c.anchor_phys[GV_SOUND + GK_SIZE] == 0,
              "preset: size not re-anchored on fader 6");
        CHECK(d1 > 0 && !c.picked[GV_FADER + F_MD] && c.anchor_phys[GV_FADER + F_MD] == 127, "preset: mod decay not re-anchored on knob 6");
        c.midi(0xB0, 76, 1, 9);
        CHECK(c.knob[GPAGE_SOUND][GK_SIZE] > p1, "fader 6 one step up: size %d, not scaled up from %d", c.knob[GPAGE_SOUND][GK_SIZE], p1);
        c.midi(0xB0, 26, 126, 9);
        CHECK(c.fader[F_MD] < d1 && c.knob[GPAGE_SOUND][GK_SIZE] > p1, "knob 6 one step down: mod decay %d (from %d)", c.fader[F_MD], d1);
    }
    {   // dice on the GRAIN page: the sound values are on the faders, which
        // re-anchor; the GRAIN knobs re-anchor too
        static GrainsCtl c;
        c.init();
        c.midi(0xB0, 73, 0, 9);   // cutoff fader at 0, value 0
        c.midi(0xB0, 42, 0, 9);   // GRAIN page, knob 2 (SCAN) at 0
        for (int t = 0; t < 77; t++) c.tick();
        cc16(c, 74);              // dice: cutoff 60..120
        const int cut = c.knob[GPAGE_SOUND][K_CUTOFF];
        CHECK(!c.picked[GV_SOUND + K_CUTOFF] && c.anchor_phys[GV_SOUND + K_CUTOFF] == 0, "dice: cutoff not re-anchored on fader 3");
        c.midi(0xB0, 73, 1, 9);
        CHECK(c.knob[GPAGE_SOUND][K_CUTOFF] > cut, "after dice fader 3 one step up jumped to %d (was %d)", c.knob[GPAGE_SOUND][K_CUTOFF], cut);
        CHECK(c.anchor_phys[GV_GRAIN + GK_SCAN] == 0 && c.anchor_val[GV_GRAIN + GK_SCAN] == c.knob[GPAGE_GRAIN][GK_SCAN],
              "dice: the GRAIN page not re-anchored");
    }
}

int main() {
    test_wav();
    test_fallback();
    test_keys();
    test_controls();
    test_panel();
    test_saved_presets();
    test_maps();
    test_voice();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("grains ctl/bank/voice: all tests passed\n");
    return 0;
}
