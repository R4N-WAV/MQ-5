#include "engine/param_text.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace mq5 {
namespace {
const char* kModes[] = {"EQ", "PUMP", "COMP", "CLIP"};
const char* kSlopes[] = {"6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct"};
const char* kRoutes[] = {"Stereo", "Mid", "Side", "Left", "Right"};
const char* kRates[] = {"1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64"};
const char* kTimings[] = {"Straight", "Dotted", "Triplet"};

std::string fmt(const char* f, double v) { char b[64]; std::snprintf(b, sizeof b, f, v); return b; }
std::string lower(std::string s) { for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c))); return s; }
bool parseNumber(const std::string& t, double& v, std::string& rest) {
    const char* s = t.c_str(); char* end = nullptr;
    v = std::strtod(s, &end);
    if (end == s || !std::isfinite(v)) return false;
    rest = lower(std::string(end));
    while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.front()))) rest.erase(rest.begin());
    return true;
}
template <size_t N> int matchList(const char* const (&list)[N], const std::string& t) {
    const std::string l = lower(t);
    for (size_t i = 0; i < N; ++i) if (lower(list[i]) == l || lower(list[i]).rfind(l, 0) == 0) return int(i);
    return -1;
}
} // namespace

std::string formatParam(const ParamInfo& p, double n) {
    const double v = toPhysical(p, n);
    const bool edge = p.band == 0 || p.band == 4;
    switch (p.off) {
    case pid::Mode: if (p.band >= 0) return kModes[int(v)]; break;
    case pid::Shape: if (p.band >= 0) return int(v) == 0 ? (p.band == 0 ? "Low Shelf" : "High Shelf") : (p.band == 0 ? "High-Pass" : "Low-Pass"); break;
    case pid::Slope: if (p.band >= 0) return kSlopes[int(v)]; break;
    case pid::Channel: if (p.band >= 0) return kRoutes[int(v)]; break;
    case pid::Rate: if (p.band >= 0) return kRates[int(v)]; break;
    case pid::Timing: if (p.band >= 0) return kTimings[int(v)]; break;
    default: break;
    }
    (void)edge;
    if (p.map == MapKind::Bool) return v >= 0.5 ? "On" : "Off";
    if (p.band >= 0 && p.off == pid::Freq) return v >= 1000.0 ? fmt(v >= 10000.0 ? "%.2f kHz" : "%.3f kHz", v / 1000.0) : fmt(v >= 100.0 ? "%.1f Hz" : "%.2f Hz", v);
    if (p.band >= 0 && p.off == pid::Q) return fmt("%.2f", v);
    if (p.band >= 0 && p.off == pid::CompExpand) {
        if (v == 0.0) return "Idle";
        return (v < 0 ? "Comp " : "Expand ") + fmt("%.1f %%", std::fabs(v));
    }
    if (p.band >= 0 && p.off == pid::ClipDeclip) {
        if (v == 0.0) return "Idle";
        return (v < 0 ? "Clip " : "Declip ") + fmt("%.1f %%", std::fabs(v));
    }
    if (p.band >= 0 && p.off == pid::PumpDepth) return v == 0.0 ? "Idle" : fmt("%+.1f dB", v);
    if (std::string(p.unit) == "dB") return fmt("%+.1f dB", v);
    if (std::string(p.unit) == "%") return fmt("%.1f %%", v);
    return fmt("%.3f", v);
}

bool parseParam(const ParamInfo& p, const std::string& text, double& n) {
    if (p.map == MapKind::Discrete) {
        int idx = -1;
        switch (p.off) {
        case pid::Mode: idx = matchList(kModes, text); break;
        case pid::Slope: { double v; std::string r; if (parseNumber(text, v, r)) { const int k = int(std::lround(v / 6.0)) - 1; idx = k >= 0 && k < 4 ? k : -1; } break; }
        case pid::Channel: idx = matchList(kRoutes, text); break;
        case pid::Rate: idx = matchList(kRates, text); break;
        case pid::Timing: idx = matchList(kTimings, text); break;
        case pid::Shape: { const std::string l = lower(text); idx = l.find("shelf") != std::string::npos ? 0 : (l.find("pass") != std::string::npos ? 1 : -1); break; }
        default: break;
        }
        if (idx < 0) return false;
        n = maps::discreteInv(idx, int(p.a));
        return true;
    }
    if (p.map == MapKind::Bool) {
        const std::string l = lower(text);
        if (l == "on" || l == "1" || l == "true") { n = 1.0; return true; }
        if (l == "off" || l == "0" || l == "false") { n = 0.0; return true; }
        return false;
    }
    std::string l = lower(text), rest;
    double sign = 1.0;
    // signed direction words for the bipolar creative amounts
    for (const char* neg : {"comp", "clip"}) if (l.rfind(neg, 0) == 0) { sign = -1.0; l = l.substr(std::string(neg).size()); }
    for (const char* pos : {"expand", "declip"}) if (l.rfind(pos, 0) == 0) { sign = 1.0; l = l.substr(std::string(pos).size()); }
    if (l == "idle" || l == "") { if (p.map == MapKind::Bipolar) { n = 0.5; return true; } return false; }
    double v;
    if (!parseNumber(l, v, rest)) return false;
    if (p.off == pid::Freq && p.band >= 0 && (rest.rfind("k", 0) == 0)) v *= 1000.0;
    else if (!(rest.empty() || rest == "hz" || rest == "db" || rest == "%" || rest == "khz")) return false;
    v *= sign;
    double lo, hi;
    switch (p.map) {
    case MapKind::Bipolar: lo = -p.a; hi = p.a; break;
    default: lo = p.a; hi = p.b; break;
    }
    v = std::clamp(v, lo, hi);  // clamp only on commit; caller displays the accepted value
    n = toNormalized(p, v);
    return true;
}
} // namespace mq5
