#pragma once
// D10.2 state and presets. Non-real-time only (allocates, may touch disk).
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "engine/params.h"

namespace mq5 {
inline constexpr double kRangeList[5] = {3, 6, 12, 18, 24};

struct ViewState {
    bool spectrumVisible{true};  // new instance and factory reset: visible
    int rangeIdx{1};             // +-6 dB
    double scale{1.0};           // beta.2 panel scale (0.8/1.0/1.2/1.4); read only to migrate old projects
    int width{0}, height{0};     // 0.3.0: last accepted editor size in logical px (0 = not saved yet)
    bool operator==(const ViewState&) const = default;
};
/// Sound revision (EQ/CLIP laws; not a host parameter). 0 = legacy beta.2 laws for states and presets saved
/// before 0.3.0 (no revision record), 1 = 0.3.0 laws for new instances, Init and factory presets.
inline constexpr int kSoundRevisionCurrent = 1;
struct SoundSnapshot {
    std::array<double, kParamCount> norm{};   // indexed like paramTable()
    int rev{kSoundRevisionCurrent};
    bool operator==(const SoundSnapshot&) const = default;
};
struct PluginState {
    std::array<SoundSnapshot, 2> bank{};      // A, B (initially A == B)
    int activeBank{0};
    ViewState view{};
    bool operator==(const PluginState&) const = default;
};

SoundSnapshot defaultSound();
PluginState defaultState();

/// Project state blob (sound banks + view). Little-endian MQ5S, schema 1, CRC32.
std::vector<uint8_t> serializeState(const PluginState& s, bool includeView = true);
/// Transactional: on failure `out` is untouched. migrations receives notes for skipped/missing fields.
bool deserializeState(const uint8_t* data, size_t size, PluginState& out, std::string* error = nullptr,
                      std::vector<std::string>* migrations = nullptr);

/// Sound preset blob (no view state: presets never hide the spectrum or change UI scale).
struct Preset { std::string uuid; std::string name; bool factory{false}; bool approved{false}; SoundSnapshot sound; };
std::vector<uint8_t> serializePreset(const Preset& p);
bool deserializePreset(const uint8_t* data, size_t size, Preset& out, std::string* error = nullptr);

/// Atomic save: write <path>.tmp then rename over <path>. Returns false on any I/O failure.
bool writeFileAtomic(const std::string& path, const std::vector<uint8_t>& bytes, std::string* error = nullptr);
bool readFile(const std::string& path, std::vector<uint8_t>& bytes);
/// Random RFC 4122 v4 UUID string.
std::string makeUuid();

/// D10.2 listening candidates (factory set, not yet owner-approved).
std::vector<Preset> factoryPresets();

uint32_t crc32(const uint8_t* data, size_t n) noexcept;
} // namespace mq5
