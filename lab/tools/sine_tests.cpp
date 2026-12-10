// mq5_sine_tests: listening tests for every MQ-5 feature, built from pure sine waves.
//
//   mq5_sine_tests <out-dir>
//
// Each test file is  A (reference) | 0.5 s silence | B (feature on).
//   Feature tests:  A = the same sine through MQ-5 at neutral (so only the feature differs).
//   Box-tone tests: A = the raw sine (so you hear what the always-on analog line adds).
// All renders use the production engine (48 kHz, stereo, 512-sample blocks, transport playing at 120 BPM),
// latency-compensated, written as 32-bit float WAV. A measurement report is written to REPORT.md.
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "harness/harness.h"
#include "oracle/fft.h"
#include "oracle/wav.h"

using namespace mq5;
using namespace mq5lab;

namespace {
constexpr double F = 48000.0, PI = 3.14159265358979323846;
using Set = std::vector<std::pair<uint32_t, double>>;   // ParamID -> physical value
uint32_t B(int band, uint32_t off) { return pid::band(band) + off; }
double dbfs(double db) { return std::pow(10.0, db / 20.0); }

// ---------------------------------------------------------------- pure-sine sources (raised-cosine 20 ms edges)
void fade(Buf& b) {
    const size_t n = size_t(0.02 * F);
    for (auto& c : b)
        for (size_t i = 0; i < n && i < c.size(); ++i) {
            const double g = 0.5 - 0.5 * std::cos(PI * double(i) / double(n));
            c[i] *= g; c[c.size() - 1 - i] *= g;
        }
}
Buf tone(double f, double db, double sec) {
    Buf b = sine(F, f, dbfs(db), (long long)(sec * F), 2); fade(b); return b;
}
Buf sweep(double f0, double f1, double db, double sec) {   // logarithmic sine sweep
    const size_t n = size_t(sec * F); const double a = dbfs(db), L = std::log(f1 / f0);
    Buf b(2, std::vector<double>(n));
    for (size_t i = 0; i < n; ++i) {
        const double t = double(i) / F;
        const double ph = 2 * PI * f0 * sec / L * (std::exp(t / sec * L) - 1.0);
        b[0][i] = b[1][i] = a * std::sin(ph);
    }
    fade(b); return b;
}
Buf steps(double f, double lowDb, double highDb, double period, double sec) {   // level alternates every period
    const size_t n = size_t(sec * F); Buf b(2, std::vector<double>(n));
    const size_t ramp = size_t(0.002 * F);
    for (size_t i = 0; i < n; ++i) {
        const double t = double(i) / F; const size_t k = size_t(t / period);
        const size_t into = i - size_t(double(k) * period * F);
        const double cur = (k % 2) ? highDb : lowDb, prev = (k % 2) ? lowDb : highDb;
        const double g = k == 0 || into >= ramp ? dbfs(cur) : dbfs(prev) + (dbfs(cur) - dbfs(prev)) * double(into) / double(ramp);
        b[0][i] = b[1][i] = g * std::sin(2 * PI * f * t);
    }
    fade(b); return b;
}
Buf plucks(double f, double db, double perSec, double decayMs, double sec) {   // decaying sine notes
    const size_t n = size_t(sec * F); Buf b(2, std::vector<double>(n));
    const size_t period = size_t(F / perSec), att = size_t(0.003 * F);
    for (size_t i = 0; i < n; ++i) {
        const size_t j = i % period; const double t = double(j) / F;
        const double env = (j < att ? double(j) / double(att) : 1.0) * std::exp(-t / (decayMs / 1000.0));
        b[0][i] = b[1][i] = dbfs(db) * env * std::sin(2 * PI * f * double(i) / F);
    }
    fade(b); return b;
}
Buf clipped(double f, double db, double railDb, double sec) {   // a sine hard-clipped before MQ-5 (DECLIP source)
    Buf b = tone(f, db, sec); const double r = dbfs(railDb);
    for (auto& c : b) for (auto& x : c) x = std::clamp(x, -r, r);
    return b;
}
Buf leftOnly(Buf b) { std::fill(b[1].begin(), b[1].end(), 0.0); return b; }

// ---------------------------------------------------------------- engine render
Buf render(const Buf& in, const Set& s, bool linear = false, double bpm = 120.0) {
    auto e = makeEngine(F, 2, 512);
    e->diag.linearizeLine = linear;
    for (auto& [id, v] : s) setPhys(*e, id, v);
    e->reset();
    const long long D = e->latency();
    Buf x = in; for (auto& c : x) c.resize(c.size() + size_t(D), 0.0);
    TransportPlan tp; tp.bpm = bpm;
    Buf out = run(*e, x, {}, {512}, tp);
    for (auto& c : out) c.erase(c.begin(), c.begin() + D);
    return out;
}

// ---------------------------------------------------------------- measurement helpers
double rmsDb(const Buf& b, int ch, double t0, double t1) {
    const size_t a = size_t(t0 * F), z = std::min(b[size_t(ch)].size(), size_t(t1 * F));
    return 20 * std::log10(std::max(1e-12, rms(b[size_t(ch)], a, z)));
}
double peakOf(const Buf& b) { double p = 0; for (auto& c : b) for (double x : c) p = std::max(p, std::fabs(x)); return p; }
double toneDb(const Buf& b, int ch, double f, double t0, double sec) {   // windowed level of one frequency
    const size_t a = size_t(t0 * F), n = size_t(sec * F);
    std::vector<double> x(n);
    double wsum = 0;
    for (size_t i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * PI * double(i) / double(n)); x[i] = b[size_t(ch)][a + i] * w; wsum += w; }
    double re = 0, im = 0;
    for (size_t i = 0; i < n; ++i) { const double ph = 2 * PI * f * double(i) / F; re += x[i] * std::cos(ph); im -= x[i] * std::sin(ph); }
    return 20 * std::log10(std::max(1e-15, 2 * std::sqrt(re * re + im * im) / wsum));
}
std::string harmonics(const Buf& b, double f, double t0, double sec, int upTo = 5) {
    const double h1 = toneDb(b, 0, f, t0, sec);
    std::string s; char t[64];
    for (int h = 2; h <= upTo; ++h) {
        if (f * h > 20000) break;
        std::snprintf(t, sizeof t, "%sH%d %.1f dBc", h == 2 ? "" : ", ", h, toneDb(b, 0, f * h, t0, sec) - h1);
        s += t;
    }
    return s;
}

struct Test {
    std::string file, title, listen; Buf a, b; std::string measure;
};
std::vector<Test> gTests;
FILE* gReport = nullptr;

void save(const std::string& dir, Test& t) {
    const size_t gap = size_t(0.5 * F);
    Wav w; w.rate = F; w.ch.assign(2, {});
    for (int c = 0; c < 2; ++c) {
        auto& o = w.ch[size_t(c)];
        o = t.a[size_t(c)]; o.resize(o.size() + gap, 0.0);
        o.insert(o.end(), t.b[size_t(c)].begin(), t.b[size_t(c)].end());
    }
    const double pk = peakOf(w.ch);
    char extra[96] = "";
    if (pk > 0.98) {   // never deliver a clipping file: scale both halves equally and say so
        const double g = 0.98 / pk;
        for (auto& c : w.ch) for (auto& x : c) x *= g;
        std::snprintf(extra, sizeof extra, " (file scaled %.1f dB to avoid clipping)", 20 * std::log10(g));
    }
    writeWav(dir + "/" + t.file + ".wav", w);
    const double la = 20 * std::log10(std::max(1e-12, peakOf(t.a))), lb = 20 * std::log10(std::max(1e-12, peakOf(t.b)));
    std::fprintf(gReport, "### %s — %s\n\n**Listen for:** %s\n\n- A peak %.1f dBFS, B peak %.1f dBFS%s\n%s\n\n",
                 t.file.c_str(), t.title.c_str(), t.listen.c_str(), la, lb, extra, t.measure.c_str());
    std::printf("%-36s A %6.1f  B %6.1f dBFS%s\n", t.file.c_str(), la, lb, extra);
}
void add(const std::string& dir, std::string file, std::string title, std::string listen, Buf a, Buf b, std::string measure = "") {
    Test t{std::move(file), std::move(title), std::move(listen), std::move(a), std::move(b), std::move(measure)};
    save(dir, t);
}
std::string fmt(const char* f, ...) {
    char buf[512]; va_list ap; va_start(ap, f); std::vsnprintf(buf, sizeof buf, f, ap); va_end(ap); return buf;
}
void section(const char* name) { std::fprintf(gReport, "## %s\n\n", name); std::printf("== %s\n", name); }
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::puts("usage: mq5_sine_tests <out-dir>"); return 2; }
    const std::string dir = argv[1];
    gReport = std::fopen((dir + "/REPORT.md").c_str(), "w");
    if (!gReport) { std::fprintf(stderr, "cannot write %s/REPORT.md\n", dir.c_str()); return 1; }
    std::fprintf(gReport, "# MQ-5 sine-wave listening tests — measurements\n\n"
                          "Generated by `mq5_sine_tests` from the production engine (48 kHz, 512-sample blocks, 120 BPM playing).\n"
                          "Each file: A | 0.5 s silence | B. Levels in dBFS; harmonics relative to the fundamental (dBc).\n\n");
    const Set neutral{};
    using namespace pid;

    // ============================================================ 00 box tone
    section("00 Box tone (the always-on analog line)");
    for (double f : {50.0, 100.0, 1000.0}) {
        const Buf src = tone(f, -12, 4);
        const Buf box = render(src, neutral);
        add(dir, fmt("00_box_tone_%gHz_-12dBFS", f), fmt("raw %g Hz sine vs MQ-5 at neutral", f),
            "B is the plug-in with nothing switched on: the magnetic branch and valve return that are always in the signal path. "
            "On a pure sine any change is added harmonics (a little warmth/density), not EQ.",
            src, box, "- A (raw): " + harmonics(src, f, 1, 2) + "\n- B (MQ-5): " + harmonics(box, f, 1, 2) +
            fmt("\n- level change at %g Hz: %+.3f dB", f, toneDb(box, 0, f, 1, 2) - toneDb(src, 0, f, 1, 2)));
    }
    for (double drive : {6.0, 12.0, 24.0}) {
        const Buf src = tone(100, -12, 4);
        const Buf hot = render(src, {{Input, drive}, {Output, -drive}});
        add(dir, fmt("00_box_tone_100Hz_driven_+%gdB", drive), fmt("raw 100 Hz vs MQ-5 driven: Input +%g dB, Output -%g dB", drive, drive),
            "Same output level, but the line is hit harder, so the box colour is stronger than at neutral.",
            src, hot, "- B (MQ-5 driven): " + harmonics(hot, 100, 1, 2) + fmt("\n- level change: %+.2f dB", toneDb(hot, 0, 100, 1, 2) - toneDb(src, 0, 100, 1, 2)));
    }
    {   // the box's contribution alone: (MQ-5) - (MQ-5 with the line linearized), amplified
        for (double f : {100.0, 1000.0}) {
            const Buf src = tone(f, -12, 4);
            Buf diff = render(src, neutral); const Buf lin = render(src, neutral, true);
            for (int c = 0; c < 2; ++c) for (size_t i = 0; i < diff[0].size(); ++i) diff[size_t(c)][i] -= lin[size_t(c)][i];
            const double pk = peakOf(diff), g = pk > 0 ? dbfs(-12) / pk : 1.0;
            for (auto& c : diff) for (auto& x : c) x *= g;
            add(dir, fmt("00_box_tone_%gHz_ISOLATED_+%.0fdB", f, 20 * std::log10(g)),
                fmt("only what the box adds to a %g Hz sine, amplified %.0f dB", f, 20 * std::log10(g)),
                "A is the sine; B is the difference between MQ-5 and MQ-5 with its analog line made linear, turned up so you can hear it. "
                "This is the box's own sound on its own: its harmonics, at a level you would never hear in isolation.",
                src, diff, fmt("- unamplified residual peak: %.1f dBFS (%.1f dB below the sine)", 20 * std::log10(pk), -12 - 20 * std::log10(pk)) +
                "\n- residual spectrum relative to the sine: " + [&] {
                    std::string s; for (int h = 1; h <= 5; ++h) { if (f * h > 20000) break; s += fmt("%sH%d %.1f dB", h == 1 ? "" : ", ", h, toneDb(diff, 0, f * h, 1, 2) - 20 * std::log10(g) - (-12)); } return s; }());
        }
    }
    {
        const Buf src = sweep(20, 20000, -12, 10);
        add(dir, "00_box_tone_sweep", "raw 20 Hz–20 kHz sine sweep vs MQ-5 at neutral",
            "The box across the whole range. The analog line's low-frequency behaviour shows most at the start of the sweep.", src, render(src, neutral));
    }
    {
        const Buf src = tone(100, -12, 4);
        add(dir, "00_global_bypass_100Hz", "MQ-5 at neutral vs MQ-5 with BYPASS on",
            "BYPASS removes the box entirely: B is the raw sine (bit-exact, delayed only). If you hear A and B differ, that difference is the box tone.",
            render(src, neutral), render(src, {{Bypass, 1}}));
    }

    // ============================================================ 01 EQ
    section("01 EQ (sweeps: the boost/cut is heard as the sweep passes the band)");
    const Buf sw = sweep(20, 20000, -18, 10);
    auto eqTest = [&](const char* file, const char* title, const char* listen, const Set& s, double fProbe) {
        const Buf a = render(sw, neutral), b = render(sw, s);
        // steady-tone measurement at the probe frequency
        const Buf t = tone(fProbe, -18, 2); const Buf ta = render(t, neutral), tb = render(t, s);
        add(dir, file, title, listen, a, b, fmt("- level change on a steady %g Hz sine: left %+.2f dB, right %+.2f dB", fProbe,
            toneDb(tb, 0, fProbe, 0.5, 1) - toneDb(ta, 0, fProbe, 0.5, 1), toneDb(tb, 1, fProbe, 0.5, 1) - toneDb(ta, 1, fProbe, 0.5, 1)));
    };
    eqTest("01_eq_bell_B3_1kHz_+12dB", "B3 bell +12 dB at 1 kHz, Q 0.7", "The sweep gets clearly louder around 1 kHz, then falls back.",
           {{B(3, Freq), 1000}, {B(3, Q), 0.7}, {B(3, EqGain), 12}}, 1000);
    eqTest("01_eq_bell_B3_1kHz_-12dB", "B3 bell -12 dB at 1 kHz, Q 0.7", "The sweep dips around 1 kHz.",
           {{B(3, Freq), 1000}, {B(3, Q), 0.7}, {B(3, EqGain), -12}}, 1000);
    eqTest("01_eq_bell_B3_1kHz_+12dB_Q5", "B3 bell +12 dB at 1 kHz, Q 5 (narrow)", "A short, sharp swell right at 1 kHz.",
           {{B(3, Freq), 1000}, {B(3, Q), 5}, {B(3, EqGain), 12}}, 1000);
    eqTest("01_eq_lowshelf_B1_100Hz_+12dB", "B1 low shelf +12 dB at 100 Hz", "Everything below ~100 Hz is louder; the top is unchanged.",
           {{B(1, Freq), 100}, {B(1, EqGain), 12}}, 50);
    eqTest("01_eq_highshelf_B5_5kHz_+12dB", "B5 high shelf +12 dB at 5 kHz", "The top of the sweep gets louder from ~5 kHz up.",
           {{B(5, Freq), 5000}, {B(5, EqGain), 12}}, 10000);
    for (int sl = 0; sl < 4; ++sl)
        eqTest(fmt("01_eq_highpass_B1_200Hz_%ddBoct", 6 * (sl + 1)).c_str(), fmt("B1 high-pass at 200 Hz, %d dB/oct", 6 * (sl + 1)).c_str(),
               "The start of the sweep is quieter, fading in towards 200 Hz. Steeper slopes cut the lows harder.",
               {{B(1, Shape), 1}, {B(1, Freq), 200}, {B(1, Slope), double(sl)}}, 50);
    eqTest("01_eq_highpass_B1_200Hz_24dB_resonance", "B1 high-pass at 200 Hz, 24 dB/oct, Q 5 (resonance)", "A resonant bump just above 200 Hz before the cut.",
           {{B(1, Shape), 1}, {B(1, Freq), 200}, {B(1, Slope), 3}, {B(1, Q), 5}}, 200);
    eqTest("01_eq_lowpass_B5_2kHz_24dBoct", "B5 low-pass at 2 kHz, 24 dB/oct", "The sweep fades out above 2 kHz.",
           {{B(5, Shape), 1}, {B(5, Freq), 2000}, {B(5, Slope), 3}}, 5000);
    eqTest("01_eq_band_bypass", "B3 +12 dB at 1 kHz but B3 BYPASS on", "No difference: band bypass removes the band.",
           {{B(3, Freq), 1000}, {B(3, EqGain), 12}, {B(3, BandBypass), 1}}, 1000);

    // ============================================================ 02 channel routing
    section("02 Channel routing (listen on headphones)");
    eqTest("02_route_left_B3_1kHz_+12dB", "B3 +12 dB at 1 kHz on the LEFT channel only", "Only the left ear gets louder at 1 kHz.",
           {{B(3, Freq), 1000}, {B(3, EqGain), 12}, {B(3, Channel), 3}}, 1000);
    eqTest("02_route_right_B3_1kHz_+12dB", "B3 +12 dB at 1 kHz on the RIGHT channel only", "Only the right ear gets louder at 1 kHz.",
           {{B(3, Freq), 1000}, {B(3, EqGain), 12}, {B(3, Channel), 4}}, 1000);
    eqTest("02_route_mid_B3_1kHz_+12dB", "B3 +12 dB at 1 kHz on MID (centred sine)", "Same as stereo for a centred sine: both ears louder.",
           {{B(3, Freq), 1000}, {B(3, EqGain), 12}, {B(3, Channel), 1}}, 1000);
    eqTest("02_route_side_B3_1kHz_+12dB_centred", "B3 +12 dB on SIDE, centred sine", "No difference: a centred sine has no side signal.",
           {{B(3, Freq), 1000}, {B(3, EqGain), 12}, {B(3, Channel), 2}}, 1000);
    {
        const Buf src = leftOnly(tone(1000, -18, 4));
        const Set s{{B(3, Freq), 1000}, {B(3, EqGain), 12}, {B(3, Channel), 2}};
        const Buf a = render(src, neutral), b = render(src, s);
        add(dir, "02_route_side_B3_1kHz_+12dB_leftpanned", "B3 +12 dB on SIDE, sine panned hard left",
            "The sine now has side content: the image gets wider; the right ear hears an out-of-phase copy appear.",
            a, b, fmt("- left %+.2f dB, right goes from %.1f to %.1f dBFS", toneDb(b, 0, 1000, 1, 2) - toneDb(a, 0, 1000, 1, 2), toneDb(a, 1, 1000, 1, 2), toneDb(b, 1, 1000, 1, 2)));
    }

    // ============================================================ 03 PUMP
    section("03 PUMP (tempo-synced ducking, 120 BPM)");
    const Buf low = tone(200, -12, 8);
    auto pumpTest = [&](const std::string& file, const std::string& title, const std::string& listen, Set s) {
        s.push_back({B(2, pid::Mode), 1}); s.push_back({B(2, Freq), 200});
        const Buf a = render(low, neutral), b = render(low, s);
        std::vector<double> env;
        for (double t = 2; t < 6; t += 0.01) env.push_back(rmsDb(b, 0, t, t + 0.01));
        const double lo = *std::min_element(env.begin(), env.end()), hi = *std::max_element(env.begin(), env.end()), mid = (lo + hi) / 2;
        int dips = 0, below = 0;
        for (size_t i = 0; i < env.size(); ++i) { if (env[i] < mid) ++below; if (i && env[i] < mid && env[i - 1] >= mid) ++dips; }
        add(dir, file, title, listen, a, b, fmt("- level swing %.1f dB (%.1f to %.1f dBFS RMS); %.2f pumps per second; %.0f %% of the time in the dip",
                                                  hi - lo, lo, hi, dips / 4.0, 100.0 * below / double(env.size())));
    };
    pumpTest("03_pump_B2_-12dB_quarter", "B2 PUMP -12 dB, 1/4 notes", "The tone ducks on every beat (2 per second) and swells back.", {{B(2, PumpDepth), -12}});
    pumpTest("03_pump_B2_-6dB_quarter", "B2 PUMP -6 dB, 1/4 notes", "Same rhythm, gentler.", {{B(2, PumpDepth), -6}});
    pumpTest("03_pump_B2_+12dB_quarter", "B2 PUMP +12 dB (positive depth), 1/4 notes", "The opposite shape: the tone swells up on the beat.", {{B(2, PumpDepth), 12}});
    pumpTest("03_pump_B2_-12dB_eighth", "B2 PUMP -12 dB, 1/8 notes", "Twice as fast.", {{B(2, PumpDepth), -12}, {B(2, Rate), 3}});
    pumpTest("03_pump_B2_-12dB_sixteenth", "B2 PUMP -12 dB, 1/16 notes", "Fast tremolo-like pumping.", {{B(2, PumpDepth), -12}, {B(2, Rate), 4}});
    pumpTest("03_pump_B2_-12dB_half", "B2 PUMP -12 dB, 1/2 notes", "Slow: once per second.", {{B(2, PumpDepth), -12}, {B(2, Rate), 1}});
    pumpTest("03_pump_B2_-12dB_quarter_dotted", "B2 PUMP -12 dB, dotted 1/4", "Dotted rhythm against the beat.", {{B(2, PumpDepth), -12}, {B(2, Timing), 1}});
    pumpTest("03_pump_B2_-12dB_quarter_triplet", "B2 PUMP -12 dB, 1/4 triplets", "Three pumps per two beats.", {{B(2, PumpDepth), -12}, {B(2, Timing), 2}});
    pumpTest("03_pump_B2_-12dB_attack_60pct", "B2 PUMP -12 dB, attack 60 %", "The duck arrives slowly instead of snapping down.", {{B(2, PumpDepth), -12}, {B(2, Attack), 60}});
    pumpTest("03_pump_B2_-12dB_release_10pct", "B2 PUMP -12 dB, release 10 %", "Recovers quickly: short, choppy dips.", {{B(2, PumpDepth), -12}, {B(2, Release), 10}});
    pumpTest("03_pump_B2_-12dB_offset_+50pct", "B2 PUMP -12 dB, offset +50 %", "Same pattern shifted by half a step: ducks between the beats.", {{B(2, PumpDepth), -12}, {B(2, Offset), 50}});

    // ============================================================ 04 COMP / EXPAND
    section("04 COMP and EXPAND (optical dynamics)");
    const Buf stp = steps(1000, -30, -6, 1.0, 8);
    auto stepSwing = [&](const Buf& x) { return rmsDb(x, 0, 3.2, 3.9) - rmsDb(x, 0, 2.2, 2.9); };   // loud - quiet (dB)
    auto compTest = [&](const std::string& file, const std::string& title, const std::string& listen, Set s, const Buf& src, bool stepsSig) {
        s.push_back({B(3, pid::Mode), 2}); s.push_back({B(3, Freq), 1000});
        const Buf a = render(src, neutral), b = render(src, s);
        std::string m = stepsSig ? fmt("- loud/quiet difference: A %.1f dB, B %.1f dB (input steps are 24 dB)", stepSwing(a), stepSwing(b))
                                 : fmt("- RMS: A %.1f dBFS, B %.1f dBFS", rmsDb(a, 0, 1, 7), rmsDb(b, 0, 1, 7));
        add(dir, file, title, listen, a, b, m);
    };
    compTest("04_comp_B3_-40pct_steps", "B3 COMP 40 % on a 1 kHz sine alternating -30 / -6 dBFS each second",
             "The loud seconds come down; listen to the edges of each step for the optical attack and release.", {{B(3, CompExpand), -40}}, stp, true);
    compTest("04_comp_B3_-80pct_steps", "B3 COMP 80 %, same signal", "Much stronger levelling: loud and quiet get much closer.", {{B(3, CompExpand), -80}}, stp, true);
    compTest("04_comp_B3_-80pct_makeup_+6dB", "B3 COMP 80 % with makeup +6 dB", "As above, then 6 dB louder overall.", {{B(3, CompExpand), -80}, {B(3, Makeup), 6}}, stp, true);
    compTest("04_expand_B3_+80pct_steps", "B3 EXPAND 80 % on the stepped sine", "EXPAND restores detail on decaying material; on flat steps the change is small (by design).",
             {{B(3, CompExpand), 80}}, stp, true);
    const Buf pl = plucks(1000, -10, 3, 180, 8);
    compTest("04_expand_B3_+80pct_plucks", "B3 EXPAND 80 % on decaying 1 kHz sine notes", "The notes sound more pronounced: stronger onsets against the decays.",
             {{B(3, CompExpand), 80}}, pl, false);
    compTest("04_comp_B3_-80pct_plucks", "B3 COMP 80 % on decaying 1 kHz sine notes", "The opposite: onsets held down, decays brought up (longer, flatter notes).",
             {{B(3, CompExpand), -80}}, pl, false);
    {
        const Buf st = tone(1000, -12, 4);
        compTest("04_expand_B3_+100pct_steady", "B3 EXPAND 100 % on a steady sine", "No difference on purpose once the tone is steady (only the very first onset is touched): a steady tone has no detail to recover.",
                 {{B(3, CompExpand), 100}}, st, false);
    }

    // ============================================================ 05 CLIP / DECLIP
    section("05 CLIP and DECLIP");
    auto clipTest = [&](const std::string& file, const std::string& title, const std::string& listen, Set s, const Buf& src, double f) {
        s.push_back({B(3, pid::Mode), 3}); s.push_back({B(3, Freq), f});
        const Buf a = render(src, neutral), b = render(src, s);
        add(dir, file, title, listen, a, b, "- A: " + harmonics(a, f, 1, 2, 9) + "\n- B: " + harmonics(b, f, 1, 2, 9));
    };
    const Buf c200 = tone(200, -6, 4);
    clipTest("05_clip_B3_-40pct_200Hz", "B3 CLIP 40 % on a 200 Hz sine at -6 dBFS", "Buzzier and brighter: odd harmonics added, peaks flattened.", {{B(3, ClipDeclip), -40}}, c200, 200);
    clipTest("05_clip_B3_-80pct_200Hz", "B3 CLIP 80 %", "Strong saturation, close to a square-ish tone.", {{B(3, ClipDeclip), -80}}, c200, 200);
    // Softness and containment are compared at 30 %: at 80 % the sine is clipped flat either way and they barely differ.
    clipTest("05_clip_B3_-30pct_soft0", "B3 CLIP 30 %, softness 0 % (hard knee)", "Edgier: more high harmonics (compare with soft100).", {{B(3, ClipDeclip), -30}, {B(3, Softness), 0}}, c200, 200);
    clipTest("05_clip_B3_-30pct_soft100", "B3 CLIP 30 %, softness 100 % (soft knee)", "Rounder: the high harmonics are much lower.", {{B(3, ClipDeclip), -30}, {B(3, Softness), 100}}, c200, 200);
    clipTest("05_clip_B3_-30pct_contain0", "B3 CLIP 30 %, containment 0 %", "Harmonics spread freely upward (compare with contain100).", {{B(3, ClipDeclip), -30}, {B(3, Containment), 0}}, c200, 200);
    clipTest("05_clip_B3_-30pct_contain100", "B3 CLIP 30 %, containment 100 %", "Harmonics held closer to the band: less fizz on top.", {{B(3, ClipDeclip), -30}, {B(3, Containment), 100}}, c200, 200);
    {
        const Buf s3 = sweep(100, 10000, -6, 8);
        add(dir, "05_clip_B3_-80pct_sweep", "B3 CLIP 80 % at 1 kHz on a 100 Hz–10 kHz sweep",
            "Saturation follows the band: strongest as the sweep passes 1 kHz. No whistling tones moving the wrong way (no aliasing).",
            render(s3, neutral), render(s3, {{B(3, pid::Mode), 3}, {B(3, Freq), 1000}, {B(3, ClipDeclip), -80}}));
    }
    {
        const Buf orig = tone(200, -6, 4), clp = clipped(200, -6, -12, 4);
        const Set s{{B(1, pid::Mode), 3}, {B(1, Freq), 22000}, {B(1, ClipDeclip), 100}};
        const Buf a = render(clp, neutral), b = render(clp, s);
        add(dir, "05_declip_B1_+100pct_clipped_sine", "200 Hz sine hard-clipped 6 dB before MQ-5: as-is vs DECLIP 100 % (B1, full range)",
            "A is a damaged (clipped) sine: buzzy. B is repaired: the buzz drops and the tone gets closer to a clean sine.",
            a, b, "- clean sine: " + harmonics(render(orig, neutral), 200, 1, 2, 7) + "\n- A clipped: " + harmonics(a, 200, 1, 2, 7) + "\n- B declipped: " + harmonics(b, 200, 1, 2, 7));
        const Buf cl = tone(200, -6, 4);
        add(dir, "05_declip_B1_+100pct_clean_sine", "DECLIP 100 % on a clean (unclipped) sine",
            "No difference: DECLIP only acts on clipped peaks.", render(cl, neutral), render(cl, s));
    }

    // ============================================================ 06 global
    section("06 Global strip");
    {
        const Buf src = tone(1000, -18, 4);
        add(dir, "06_input_+6dB", "Input +6 dB", "B is 6 dB louder (and drives the box harder).", render(src, neutral), render(src, {{Input, 6}}),
            fmt("- level change: %+.2f dB", toneDb(render(src, {{Input, 6}}), 0, 1000, 1, 2) - toneDb(render(src, neutral), 0, 1000, 1, 2)));
        add(dir, "06_output_-6dB", "Output -6 dB", "B is 6 dB quieter.", render(src, neutral), render(src, {{Output, -6}}));
        const Buf lng = tone(1000, -18, 10);
        const double ref = rmsDb(render(lng, neutral), 0, 7, 9.5);
        for (double gain : {6.0, 12.0}) {
            const Set boost{{B(3, Freq), 1000}, {B(3, EqGain), gain}};
            Set boostAg = boost; boostAg.push_back({AutoGain, 1});
            const Buf a = render(lng, boost), b = render(lng, boostAg);
            add(dir, fmt("06_autogain_with_+%gdB_EQ", gain), fmt("B3 +%g dB at 1 kHz: Auto Gain off vs on", gain),
                "B starts loud and glides back towards the original loudness over about 2 s. Auto Gain corrects at most 9 dB "
                "(spec 12.2), so a +12 dB boost ends 3 dB louder than neutral; +6 dB is matched fully.", a, b,
                fmt("- neutral %.1f dBFS RMS; A (off) %.1f; B (on) after 1 s %.1f, settled %.1f", ref, rmsDb(a, 0, 7, 9.5), rmsDb(b, 0, 1, 1.5), rmsDb(b, 0, 7, 9.5)));
        }
    }
    std::fclose(gReport);
    return 0;
}
