// mq5_bench: D15 workload cases measured per callback. Results on this machine are
// PROVISIONAL (not the owner's i5-11600K); report percentiles, never just the mean.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "harness/harness.h"

using namespace mq5;
using namespace mq5lab;

struct Stats { double mean, p50, p95, p99, p999, worst; long over; };
static Stats stats(std::vector<double> v, double deadline) {
    std::sort(v.begin(), v.end());
    auto q = [&](double p) { return v[std::min(v.size() - 1, size_t(p * double(v.size())))]; };
    double s = 0; long over = 0; for (double x : v) { s += x; over += x > deadline; }
    return {s / double(v.size()), q(.5), q(.95), q(.99), q(.999), v.back(), over};
}

static void setupCase(Engine& e, char c) {
    switch (c) {
    case 'N': break;
    case 'T':
        setPhys(e, pid::band(1) + pid::EqGain, 1);
        setPhys(e, pid::band(2) + pid::Mode, 1); setPhys(e, pid::band(2) + pid::PumpDepth, -5);
        setPhys(e, pid::band(3) + pid::Mode, 2); setPhys(e, pid::band(3) + pid::CompExpand, -40);
        setPhys(e, pid::band(4) + pid::Mode, 2); setPhys(e, pid::band(4) + pid::CompExpand, 25);
        setPhys(e, pid::band(5) + pid::EqGain, 1);
        break;
    case 'C': {
        const double soft[5] = {0, 25, 50, 75, 100};
        for (int b = 1; b <= 5; ++b) {
            setPhys(e, pid::band(b) + pid::Mode, 3); setPhys(e, pid::band(b) + pid::ClipDeclip, -80);
            setPhys(e, pid::band(b) + pid::Softness, soft[b - 1]); setPhys(e, pid::band(b) + pid::Freq, 300.0 * b);
            setPhys(e, pid::band(b) + pid::Q, 0.3);
        }
        break;
    }
    case 'R':
        for (int b = 1; b <= 5; ++b) { setPhys(e, pid::band(b) + pid::Mode, 3); setPhys(e, pid::band(b) + pid::ClipDeclip, 100); }
        break;
    case 'X': setupCase(e, 'T'); break;
    }
}

int main(int argc, char** argv) {
    double F = 48000; int block = 512; double seconds = 20; std::string cases = "NTCRX"; int instances = 1;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--rate")) F = std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--block")) block = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--seconds")) seconds = std::atof(argv[++i]);
        else if (!std::strcmp(argv[i], "--cases")) cases = argv[++i];
        else if (!std::strcmp(argv[i], "--instances")) instances = std::atoi(argv[++i]);
    }
    const double deadlineUs = 1e6 * block / F;
    std::printf("F=%.0f block=%d deadline=%.1f us, %d serial instance(s), %.0f s per case (PROVISIONAL machine)\n",
                F, block, deadlineUs, instances, seconds);
    std::printf("case  input   mean_us  p50_us  p95_us  p99_us  p99.9_us  worst_us  p99/deadline  over\n");
    if (cases.find('K') != std::string::npos) {
        // Control: fixed arithmetic of comparable duration, timed identically. Spikes seen here
        // are attributable to the environment (scheduler/VM), not to the engine.
        const long blocks = long(seconds * F / block);
        std::vector<double> times; volatile double sink = 0;
        const long iters = std::atol(std::getenv("MQ5_CONTROL_ITERS") ? std::getenv("MQ5_CONTROL_ITERS") : "60000");
        for (long b = 0; b < blocks; ++b) {
            const auto t0 = std::chrono::steady_clock::now();
            double a = 1.0;
            for (long i = 0; i < iters; ++i) a = a * 0.999999 + 1e-9;
            sink = sink + a;
            const auto t1 = std::chrono::steady_clock::now();
            if (b > 20) times.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        }
        const auto st = stats(times, deadlineUs);
        std::printf("K     control%8.1f %7.1f %7.1f %7.1f %9.1f %9.1f %12.3f %5ld\n", st.mean, st.p50, st.p95, st.p99, st.p999, st.worst, st.p99 / deadlineUs, st.over);
    }
    for (char c : cases) {
        if (c == 'K') continue;
        for (int sig = 0; sig < (c == 'N' ? 2 : 1); ++sig) {
            std::vector<std::unique_ptr<Engine>> es;
            for (int k = 0; k < instances; ++k) { es.push_back(makeEngine(F, 2, block)); setupCase(*es.back(), c); es.back()->reset(); }
            std::vector<double> l(static_cast<size_t>(block)), r(static_cast<size_t>(block)), times;
            const long blocks = long(seconds * F / block);
            uint32_t s = 12345;
            std::vector<ParamEvent> ev(8);
            for (long b = 0; b < blocks; ++b) {
                for (int i = 0; i < block; ++i) {
                    s = s * 1664525u + 1013904223u;
                    const double n = ((s >> 8) / 8388608.0 - 1.0);
                    const double t = double(b * block + i) / F;
                    double v = (c == 'N' && sig == 0) ? 0.0 : 0.25 * n + 0.4 * std::sin(2 * M_PI * 110 * t);
                    if (c == 'R') v = std::clamp(0.95 * std::sin(2 * M_PI * 180 * t) + 0.05 * n, -0.8, 0.8);
                    l[size_t(i)] = v; r[size_t(i)] = 0.8 * v;
                }
                int nev = 0;
                if (c == 'X' && (b * block) % int(0.02 * F) < block) {   // toggle every ~20 ms
                    ev[size_t(nev++)] = {0, pid::band(3) + pid::Mode, double(b % 4) / 3.0};
                    ev[size_t(nev++)] = {block / 2, pid::band(2) + pid::Channel, double(b % 5) / 4.0};
                    ev[size_t(nev++)] = {block - 1, pid::band(4) + pid::Freq, 0.3 + 0.4 * (double(b % 50) / 50.0)};
                }
                const double* ip[2] = {l.data(), r.data()}; double* op[2] = {l.data(), r.data()};
                const auto t0 = std::chrono::steady_clock::now();
                for (auto& e : es) e->process<double>(ip, op, block, ev.data(), nev, Transport{true, true, 120, true, double(b * block) * 2.0 / F});
                const auto t1 = std::chrono::steady_clock::now();
                if (b > 20) times.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
            }
            const auto st = stats(times, deadlineUs);
            std::printf("%c     %-6s %8.1f %7.1f %7.1f %7.1f %9.1f %9.1f %12.3f %5ld\n", c, c == 'N' ? (sig ? "noise" : "silent") : "mixed",
                        st.mean, st.p50, st.p95, st.p99, st.p999, st.worst, st.p99 / deadlineUs, st.over);
        }
    }
    return 0;
}
