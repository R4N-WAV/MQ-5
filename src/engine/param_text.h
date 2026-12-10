#pragma once
// D10 display strings and typed entry, independent of any SDK or GUI.
#include <string>
#include "engine/params.h"

namespace mq5 {
std::string formatParam(const ParamInfo& p, double normalized);
/// Parse typed text (units optional, "k" for kHz, signed direction words accepted).
/// Returns false on invalid input; clamps on commit and returns the accepted normalized value.
bool parseParam(const ParamInfo& p, const std::string& text, double& normalized);
} // namespace mq5
