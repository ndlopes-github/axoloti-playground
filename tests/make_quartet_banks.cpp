// make_quartet_banks: quartet's preset banks for the SD card (lib/preset_banks.h).
//
//   make_quartet_banks <out.bin>          the bank SET1 (tests/quartet_set1.h)
//   make_quartet_banks dump <file.bin>    a bank, or a saves file
//                                         (/presets/quartet_<BANK>.bin), as text
//
// `make quartet_banks` writes objects/quartet_banks/set1.bin, which the
// patch takes to /quartet on the card (a file-depend of quartet_ctl.axo).
#include <cstdio>
#include <cstring>
#include <vector>

#include "quartet_set1.h"

using namespace freak;

static int write_bank(const char *path) {
    static uint8_t img[kPsImageBytes];
    qset1_image(img);
    FILE *f = std::fopen(path, "wb");
    if (!f || std::fwrite(img, 1, kPsImageBytes, f) != kPsImageBytes || std::fclose(f) != 0) {
        std::fprintf(stderr, "cannot write %s\n", path);
        return 1;
    }
    std::printf("%s: %d presets, %u bytes\n", path, kNumQSet1, kPsImageBytes);
    for (int k = 0; k < kNumQSet1; k++) std::printf("  pad %d  %-16s %s\n", k + 1, kQSet1[k].p.name, kQSet1[k].status);
    return 0;
}

static int dump(const char *path) {
    FILE *f = std::fopen(path, "rb");
    if (!f) { std::fprintf(stderr, "cannot read %s\n", path); return 1; }
    std::vector<uint8_t> b(64 * 1024);
    const size_t n = std::fread(&b[0], 1, b.size(), f);
    std::fclose(f);
    if (ps_validate(&b[0], (uint32_t)n) != PSV_OK) { std::fprintf(stderr, "%s: not a valid bank\n", path); return 1; }
    static uint8_t img[kPsImageBytes];
    ps_adopt(&b[0], img);
    std::printf("%s: %u saves\n", path, ps_get32(img + 8));
    static QuartetCtl c;
    for (int k = 0; k < kPsSlots; k++) {
        const uint8_t *s = img + kPsHeader + (uint32_t)k * kPsSlotBytes;
        const PsReader r = {s + 2, ps_get16(s)};
        if (r.used == 0) { std::printf("pad %d  (empty: built-in %d)\n", k + 1, k + 1); continue; }
        c.load(kQPresets[k]);
        c.recall_fields(r);
        std::printf("pad %d  %s\n", k + 1, c.name);
        std::printf("  %s, %s, range %s, sub %s, kybd %s, LFO %s%s%s%s%s%s%s\n", kQModeNames[c.mode], kQWaveNames[c.wave],
                    kQRangeNames[c.range], kQSubNames[c.sub], kQKybdNames[c.kybd], kQLfoNames[c.lfo_wave],
                    c.noise ? ", noise" : "", c.env_inv ? ", env inverted" : "", c.vca_gate ? ", VCA gate" : "",
                    c.porta ? ", portamento" : "", c.ensemble ? ", ensemble" : "", c.sh_on ? ", S&H" : "");
        std::printf("  SOUND  lfo rate %d, vcf<lfo %d, vco<lfo %d, vca<lfo %d, lfo delay %d, env->vcf %d, lpf %d, res %d\n",
                    c.knob[0][0], c.knob[0][1], c.knob[0][2], c.knob[0][3], c.knob[0][4], c.knob[0][5], c.knob[0][6], c.knob[0][7]);
        std::printf("  MOD    trig %d, s&h %d, bend->vco %d, bend->vcf %d, bend->vca %d, vibrato %d\n", c.knob[1][0],
                    c.knob[1][1], c.knob[1][4], c.knob[1][5], c.knob[1][6], c.knob[1][7]);
        std::printf("  faders A %d, D %d, S %d, R %d, HPF %d, detune %d, portamento %d\n", c.fader[0], c.fader[1],
                    c.fader[2], c.fader[3], c.fader[4], c.fader[6], c.fader[7]);
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2) return write_bank(argv[1]);
    if (argc == 3 && std::strcmp(argv[1], "dump") == 0) return dump(argv[2]);
    std::fprintf(stderr, "usage: make_quartet_banks <out.bin> | make_quartet_banks dump <file.bin>\n");
    return 2;
}
