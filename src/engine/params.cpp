#include <cstdio>
#include "engine/params.h"

namespace mq5 {
namespace {
std::array<ParamInfo, kParamCount> buildTable() {
    std::array<ParamInfo, kParamCount> t{};
    int k = 0;
    t[k++] = {pid::Input, -1, 0, MapKind::Linear, -24, 24, 0, PClass::G, "Input", "dB"};
    t[k++] = {pid::Output, -1, 0, MapKind::Linear, -24, 24, 0, PClass::G, "Output", "dB"};
    t[k++] = {pid::AutoGain, -1, 0, MapKind::Bool, 0, 1, 0, PClass::X, "Auto Gain", ""};
    t[k++] = {pid::Bypass, -1, 0, MapKind::Bool, 0, 1, 0, PClass::B, "Bypass", ""};
    static const char* names[5][kBandOffsetCount] = {};
    static char store[5][kBandOffsetCount][40];
    for (int b = 0; b < kBands; ++b) {
        for (int o = 0; o < kBandOffsetCount; ++o) {
            const auto& d = kBandParams[o];
            if (d.edgeOnly && !bandHasShape(b)) continue;
            std::snprintf(store[b][o], sizeof(store[b][o]), "B%d %s", b + 1, d.name);
            names[b][o] = store[b][o];
            const double def = d.off == pid::Freq ? kDefaultFreq[b] : d.def;
            t[k++] = {pid::band(b + 1) + d.off, b, d.off, d.map, d.a, d.b, def, d.cls, names[b][o], d.unit};
        }
    }
    return t;
}
} // namespace

const std::array<ParamInfo, kParamCount>& paramTable() {
    static const auto t = buildTable();
    return t;
}
int paramIndex(uint32_t id) noexcept {
    const auto& t = paramTable();
    // IDs are sparse but few; binary search over the sorted table (built in ascending order).
    int lo = 0, hi = kParamCount - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        if (t[mid].id == id) return mid;
        if (t[mid].id < id) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}
} // namespace mq5
