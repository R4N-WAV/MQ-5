#pragma once
// Permanent identifiers (generated once 2026-12-10; never change). See docs/INVENTORY.md.
#include "mq5_version.h"
#include "pluginterfaces/base/funknown.h"

namespace mq5vst {
static const Steinberg::FUID kProcessorUID(0xC81D6B2B, 0x35804301, 0xB1F215EB, 0xB9BF5C93);
static const Steinberg::FUID kControllerUID(0x0FA5229E, 0xE14E4434, 0xB8250139, 0xC8FE90F3);
inline constexpr const char* kVendor = "R4N";
inline constexpr const char* kProduct = "MQ-5";
inline constexpr const char* kVersion = MQ5_VERSION_STRING;   // from the VERSION file
inline constexpr const char* kCategory = "Fx|EQ";
} // namespace mq5vst
