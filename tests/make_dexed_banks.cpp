// make_dexed_banks: builds the dexed patch's four cartridges from the CC0
// Yamaha-DX7-patch-library (tools/make_dexed_banks.sh fetches it at a pinned
// commit and runs this). Nuno (2026-12-02): "exactly the E-Pianos, Rhodes,
// Prophets, FM Basses, as much as possible".
//
// Method, per category (as Nuno's Rhodes Classics / Prophet-1 cartridges):
//  - every 32-voice bulk file (4104 bytes, DX7 header) whose checksum is
//    valid (a bank that fails it may be damaged, so it is not used at all);
//  - voices grouped by sound: the 118 parameter bytes, name excluded; a
//    sound's copies = how many times it occurs in those banks;
//  - only copies whose own name matches the category count (names below;
//    names that join two sounds, with &, / or +, are left out), as in
//    Nuno's Rhodes Classics: a sound copied under another name does not
//    pull it in. A sound goes to the category with the most such copies
//    (ties: RHODES, E-PIANO, PROPHET, BASS), and the voice is stored as
//    its first copy under a matching name (path order);
//  - ranked by those copies (most widespread first; ties: first file in path
//    order), and the first 32 that render as a playable note are kept:
//    a bare voice (velocity 100, held 1 s, C4; basses C2) must peak between
//    0.1 (-20 dBFS) and 1.0 and stay finite;
//  - and that use no amplitude modulation (every operator's AMS = 0). For
//    each operator with AMS > 0, msfa's Dx7Note::compute calls a double
//    exp() on every block (software double on the board, roughly the cost
//    of a whole voice), so six notes of such a voice took the patch to
//    100 % DSP (Nuno, 2026-12-02: the 12 voices that had it).
// Writes <out>/1_epiano.syx, 2_rhodes.syx, 3_proph.syx, 4_bass.syx (voices
// verbatim, a valid checksum), <out>/index.txt, and <tex> (the voice lists
// for the cheat sheet).
#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "dexed_render.h"

static void walk(const std::string &dir, std::vector<std::string> &out) {
    DIR *d = opendir(dir.c_str());
    if (!d) return;
    while (dirent *e = readdir(d)) {
        const std::string n = e->d_name;
        if (n == "." || n == ".." || n == ".git") continue;
        const std::string p = dir + "/" + n;
        struct stat st;
        if (stat(p.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) walk(p, out);
        else if (S_ISREG(st.st_mode) && st.st_size == 4104) out.push_back(p);
    }
    closedir(d);
}

static bool has(const std::string &s, const char *t) { return s.find(t) != std::string::npos; }
static bool combo(const std::string &s) { return has(s, "&") || has(s, "/") || has(s, "+"); }
// t at a word start: at the beginning or after a character that is not a
// letter ("THE PIANO" is not "E PIANO", "VALENTINE" not "TINE").
static bool has_word(const std::string &s, const char *t) {
    for (size_t i = s.find(t); i != std::string::npos; i = s.find(t, i + 1))
        if (i == 0 || !std::isalpha((unsigned char)s[i - 1])) return true;
    return false;
}
// Fender: the Rhodes, not the Fender bass.
static bool is_rhodes(const std::string &s) {
    return !combo(s) &&
           (has(s, "RHOD") || has(s, "RHOAD") || has(s, "RHDS") || (has(s, "FENDER") && !has(s, "BASS")));
}
static bool is_epiano(const std::string &s) {
    if (combo(s) || is_rhodes(s) || has(s, "CLAV")) return false;
    static const char *const k[] = {"E.PIANO", "EPIANO", "E PIANO", "E-PIANO", "E.PNO", "EPNO", "E PNO", "E-PNO",
                                    "ELEC P", "ELEC.P", "ELECP", "ELEC-P", "ELECTRIC P", "WURL", "TINE", "E.P."};
    for (const char *t : k)
        if (has_word(s, t)) return true;
    return false;
}
static bool is_prophet(const std::string &s) { return !combo(s) && (has(s, "PROPH") || has(s, "PROFET")); }
static bool is_bass(const std::string &s) {
    if (combo(s) || !has(s, "BASS")) return false;
    static const char *const no[] = {"BASSOON", "BASSON", "DRUM", "DRM", "KICK", "CLAR", "FLUT", "VOIC", "VOX",
                                     "CHOIR", "TROM", "TUBA", "SAX", "BARI"};
    for (const char *t : no)
        if (has(s, t)) return false;
    return true;
}

struct Sound {  // per category: copies under a matching name, the first of them
    uint8_t packed[4][128];
    int copies[4] = {0, 0, 0, 0};
    int first[4] = {0, 0, 0, 0};  // index of its file in path order
    int slot[4] = {0, 0, 0, 0};
};
static bool (*const kMatch[4])(const std::string &) = {is_epiano, is_rhodes, is_prophet, is_bass};

static std::string latex(const std::string &s) {
    std::string o;
    for (char c : s) {
        switch (c) {
        case '\\': o += "\\textbackslash{}"; break;
        case '{': case '}': case '$': case '&': case '#': case '_': case '%': o += '\\'; o += c; break;
        case '^': o += "\\^{}"; break;
        case '~': o += "\\~{}"; break;
        case '<': o += "\\textless{}"; break;
        case '>': o += "\\textgreater{}"; break;
        case '|': o += "\\textbar{}"; break;
        case '"': o += "''"; break;
        default: o += (c >= 32 && c < 127) ? c : '?';
        }
    }
    while (!o.empty() && o.back() == ' ') o.pop_back();
    return o;
}

int main(int argc, char **argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: %s <library dir> <out dir> <voices.tex>\n", argv[0]);
        return 2;
    }
    const std::string root = argv[1], out = argv[2], tex = argv[3];
    msfa::msfa_init(48000.0);
    std::vector<std::string> files;
    walk(root, files);
    std::sort(files.begin(), files.end());
    std::map<std::string, Sound> sounds;  // key: the 118 parameter bytes
    int banks = 0, bad = 0;
    std::vector<uint8_t> f(4104);
    for (size_t fi = 0; fi < files.size(); fi++) {
        FILE *fp = std::fopen(files[fi].c_str(), "rb");
        if (!fp) continue;
        const size_t got = std::fread(f.data(), 1, 4104, fp);
        std::fclose(fp);
        if (!dx7_bulk_header_ok(f.data(), (long)got)) continue;
        if (dx7_checksum(f.data() + 6) != f[4102]) { bad++; continue; }
        banks++;
        for (int v = 0; v < 32; v++) {
            const uint8_t *p = f.data() + 6 + 128 * v;
            std::string name;
            for (int i = 118; i < 128; i++) name += (char)std::toupper(p[i] & 0x7F);
            int c = -1;
            for (int k = 0; k < 4 && c < 0; k++) if (kMatch[k](name)) c = k;
            if (c < 0) continue;
            Sound &s = sounds[std::string((const char *)p, 118)];
            if (s.copies[c] == 0) { std::memcpy(s.packed[c], p, 128); s.first[c] = (int)fi; s.slot[c] = v + 1; }
            s.copies[c]++;
        }
    }
    std::printf("%d banks with a valid checksum (%d with a bad one, skipped), %zu distinct sounds\n", banks, bad,
                sounds.size());

    struct Cat { const char *file, *title; int key; };
    const Cat cats[4] = {{"1_epiano.syx", "E-PIANOS", 60}, {"2_rhodes.syx", "E-PIANOS 2", 60},
                         {"3_proph.syx", "POLY BRASS", 60}, {"4_bass.syx", "FM BASSES", 36}};
    // A sound goes to the category with the most matching copies; ties go
    // in the order RHODES, E-PIANO, PROPHET, BASS.
    const int order[4] = {1, 0, 2, 3};
    std::map<std::string, int> owner;
    for (auto &kv : sounds) {
        int best = -1;
        for (int oi = 0; oi < 4; oi++) {
            const int c = order[oi];
            if (kv.second.copies[c] > 0 && (best < 0 || kv.second.copies[c] > kv.second.copies[best])) best = c;
        }
        if (best >= 0) owner[kv.first] = best;
    }
    FILE *idx = std::fopen((out + "/index.txt").c_str(), "w");
    FILE *tx = std::fopen(tex.c_str(), "w");
    if (!idx || !tx) { std::fprintf(stderr, "cannot write the outputs\n"); return 1; }
    std::fprintf(idx, "# dexed cartridges, built by tools/make_dexed_banks.sh from the CC0 Yamaha-DX7-patch-library\n"
                      "# (github.com/visualizersdotnl/Yamaha-DX7-patch-library): per category, the 32 most widespread\n"
                      "# distinct sounds (banks with a valid checksum only) that use no amplitude modulation\n"
                      "# and render as a playable note.\n"
                      "file\tslot\tname\tcopies\tpeak_dBFS\tfirst_source\n");
    std::fprintf(tx, "%% Generated by tools/make_dexed_banks.sh (tests/make_dexed_banks.cpp): do not edit.\n");
    int status = 0;
    for (int c = 0; c < 4; c++) {
        std::vector<const std::pair<const std::string, Sound> *> cand;
        for (auto &kv : sounds)
            if (owner.count(kv.first) && owner[kv.first] == c) cand.push_back(&kv);
        std::sort(cand.begin(), cand.end(), [c](const std::pair<const std::string, Sound> *a,
                                                const std::pair<const std::string, Sound> *b) {
            if (a->second.copies[c] != b->second.copies[c]) return a->second.copies[c] > b->second.copies[c];
            if (a->second.first[c] != b->second.first[c]) return a->second.first[c] < b->second.first[c];
            return a->second.slot[c] < b->second.slot[c];
        });
        std::vector<uint8_t> bank(4104, 0);
        bank[0] = 0xF0; bank[1] = 0x43; bank[2] = 0x00; bank[3] = 0x09; bank[4] = 0x20; bank[5] = 0x00;
        int n = 0, rejected = 0, rejected_ams = 0;
        std::fprintf(tx, "\\dxbank{%d}{%s}{%%\n", c + 1, cats[c].title);
        for (auto *kv : cand) {
            if (n == 32) break;
            const Sound &s = kv->second;
            std::string name((const char *)s.packed[c] + 118, 10);
            for (char &ch : name) ch = (char)(ch & 0x7F);
            if (has(name, "INIT VOICE")) { rejected++; continue; }
            bool ams = false;  // packed operator byte 13, bits 0-1
            for (int op = 0; op < 6; op++) ams = ams || (s.packed[c][op * 17 + 13] & 3) != 0;
            if (ams) { rejected_ams++; continue; }
            const float pk = dx_bare_peak(s.packed[c], cats[c].key, 100, 1.0f);
            if (!(pk >= 0.1f && pk <= 1.0f)) { rejected++; continue; }
            std::memcpy(bank.data() + 6 + 128 * n, s.packed[c], 128);
            n++;
            std::fprintf(idx, "%s\t%d\t%s\t%d\t%.1f\t%s #%d\n", cats[c].file, n, name.c_str(), s.copies[c],
                         20.0f * std::log10(pk), files[s.first[c]].c_str() + root.size() + 1, s.slot[c]);
            if ((n - 1) % 8 == 0) std::fprintf(tx, "  \\dxg{%d}\n", (n - 1) / 8 + 1);
            std::fprintf(tx, "  \\dxv{%d}{%s}\n", (n - 1) % 8 + 1, latex(name).c_str());
        }
        std::fprintf(tx, "}\n");
        bank[4102] = (uint8_t)dx7_checksum(bank.data() + 6);
        bank[4103] = 0xF7;
        std::printf("%-10s %3zu candidates, %d kept, %d skipped for amplitude modulation, %d rejected (silent, too loud or INIT)\n", cats[c].title,
                    cand.size(), n, rejected_ams, rejected);
        if (n < 32) { std::fprintf(stderr, "%s: only %d voices\n", cats[c].title, n); status = 1; continue; }
        FILE *o = std::fopen((out + "/" + cats[c].file).c_str(), "wb");
        if (!o || std::fwrite(bank.data(), 1, 4104, o) != 4104) { std::fprintf(stderr, "cannot write %s\n", cats[c].file); return 1; }
        std::fclose(o);
    }
    std::fclose(idx);
    std::fclose(tx);
    return status;
}
