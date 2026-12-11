// mq5_render: headless renderer and fixture generator. No DAW required.
//
//   mq5_render --gen sine:400:0.5:3 --rate 48000 --write-input in.wav --out out.wav (continued)
//              --set 1310=-40 --set 1300=2 --block 512 --bpm 120 (continued)
//   mq5_render --in mix.wav --out mix_mq5.wav --preset 2
//
// --set <ParamID>=<physical value> (e.g. 1310 = B3 EQ gain dB, 1300 = B3 mode index).
// --preset <n> applies factory listening candidate n (0-based). --list prints parameters/presets.
// Output is IEEE float 32 (or --f64), latency-compensated with --compensate.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "harness/harness.h"
#include "oracle/wav.h"

using namespace mq5;
using namespace mq5lab;

static void usage() {
    std::puts("usage: mq5_render (--in file.wav | --gen kind:...) --out file.wav [options]\n"
              "  --gen sine:f:amp:sec | noise:amp:sec | impulse:sec | clipped:f:rail:sec\n"
              "  --rate F            sample rate for generated input (default 48000)\n"
              "  --mono              generate mono\n"
              "  --write-input path  also write the generated input\n"
              "  --set ID=value      physical parameter value (repeatable)\n"
              "  --preset n          factory listening candidate n\n"
              "  --block n           block size (default 512)\n"
              "  --bpm x             transport tempo (default 120, playing from 0)\n"
              "  --compensate        remove plug-in latency from the output\n"
              "  --linear            linearize the global line (diagnostic)\n"
              "  --f64               write 64-bit float\n"
              "  --rev n             sound revision: 0 = beta.2 EQ/CLIP laws, 1 = 0.3.0 (default)\n"
              "  --list              list parameters and presets");
}

int main(int argc, char** argv) {
    std::string inPath, outPath, gen, writeIn;
    double F = 48000, bpm = 120;
    int block = 512, preset = -1, nc = 2;
    bool comp = false, lin = false, f64 = false;
    int rev = mq5::dsp::kSoundRevCurrent;
    std::vector<std::pair<uint32_t, double>> sets;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { if (i + 1 >= argc) { usage(); std::exit(2); } return argv[++i]; };
        if (a == "--in") inPath = next();
        else if (a == "--out") outPath = next();
        else if (a == "--gen") gen = next();
        else if (a == "--rate") F = std::atof(next().c_str());
        else if (a == "--mono") nc = 1;
        else if (a == "--write-input") writeIn = next();
        else if (a == "--set") { const auto s = next(); const auto eq = s.find('='); sets.push_back({uint32_t(std::stoul(s.substr(0, eq))), std::atof(s.substr(eq + 1).c_str())}); }
        else if (a == "--preset") preset = std::atoi(next().c_str());
        else if (a == "--block") block = std::atoi(next().c_str());
        else if (a == "--bpm") bpm = std::atof(next().c_str());
        else if (a == "--compensate") comp = true;
        else if (a == "--linear") lin = true;
        else if (a == "--f64") f64 = true;
        else if (a == "--rev" && i + 1 < argc) rev = std::atoi(argv[++i]);
        else if (a == "--list") {
            for (auto& p : paramTable()) std::printf("%5u  %-24s %s\n", p.id, p.name, p.unit);
            int k = 0; for (auto& p : factoryPresets()) std::printf("preset %d: %s (listening candidate, not approved)\n", k++, p.name.c_str());
            return 0;
        } else { usage(); return 2; }
    }
    Wav w; w.rate = F;
    if (!inPath.empty()) {
        if (!readWav(inPath, w)) { std::fprintf(stderr, "cannot read %s\n", inPath.c_str()); return 1; }
        F = w.rate; nc = int(std::min<size_t>(2, w.ch.size()));
        w.ch.resize(size_t(nc));
    } else if (!gen.empty()) {
        std::vector<double> v; size_t p = 0; std::string kind = gen.substr(0, gen.find(':'));
        std::string rest = gen.find(':') == std::string::npos ? "" : gen.substr(gen.find(':') + 1);
        while (!rest.empty()) { p = rest.find(':'); v.push_back(std::atof(rest.substr(0, p).c_str())); if (p == std::string::npos) break; rest = rest.substr(p + 1); }
        auto arg = [&](size_t k, double d) { return k < v.size() ? v[k] : d; };
        Buf b;
        if (kind == "sine") b = sine(F, arg(0, 1000), arg(1, 0.5), (long long)(arg(2, 2) * F), nc);
        else if (kind == "clipped") { b = sine(F, arg(0, 1000), 1.0, (long long)(arg(2, 2) * F), nc, 0.27); for (auto& c : b) for (auto& x : c) x = std::clamp(x, -arg(1, 0.8), arg(1, 0.8)); }
        else if (kind == "noise") { b.assign(size_t(nc), std::vector<double>(size_t(arg(1, 2) * F))); uint32_t s = 1; for (auto& c : b) for (auto& x : c) { s = s * 1664525u + 1013904223u; x = arg(0, 0.25) * ((s >> 8) / 8388608.0 - 1.0); } }
        else if (kind == "impulse") { b.assign(size_t(nc), std::vector<double>(size_t(arg(0, 1) * F), 0.0)); for (auto& c : b) c[0] = 1.0; }
        else { usage(); return 2; }
        w.ch = b;
        if (!writeIn.empty()) writeWav(writeIn, w, f64);
    } else { usage(); return 2; }
    if (outPath.empty()) { usage(); return 2; }

    auto e = makeEngine(F, nc, block);
    if (!e->prepared()) { std::fprintf(stderr, "unsupported configuration (rate %.0f)\n", F); return 1; }
    e->diag.linearizeLine = lin;
    e->setSoundRevision(rev);
    if (preset >= 0) {
        const auto fp = factoryPresets();
        if (preset >= int(fp.size())) { std::fprintf(stderr, "no preset %d\n", preset); return 2; }
        for (int k = 0; k < kParamCount; ++k) e->setParamImmediate(paramTable()[size_t(k)].id, fp[size_t(preset)].sound.norm[size_t(k)]);
    }
    for (auto& s : sets) {
        if (paramIndex(s.first) < 0) { std::fprintf(stderr, "unknown parameter %u\n", s.first); return 2; }
        setPhys(*e, s.first, s.second);
    }
    e->reset();
    const long long D = e->latency();
    Buf in = w.ch;
    if (comp) for (auto& c : in) c.resize(c.size() + size_t(D), 0.0);
    TransportPlan tp; tp.bpm = bpm;
    auto out = run(*e, in, {}, {block}, tp);
    if (comp) for (auto& c : out) c.erase(c.begin(), c.begin() + D);
    Wav o; o.rate = F; o.ch = out;
    if (!writeWav(outPath, o, f64)) { std::fprintf(stderr, "cannot write %s\n", outPath.c_str()); return 1; }
    std::printf("rendered %zu frames x %d ch at %.0f Hz, latency %lld samples%s\n", o.ch[0].size(), nc, F, D, comp ? " (compensated)" : "");
    return 0;
}
