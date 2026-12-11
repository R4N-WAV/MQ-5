#pragma once
// D05/D13 passive EQ display: static small-signal response from the actual coefficients, dynamic stages
// at unity. Routed bands compose as 2x2 matrices H_i = I + (H-1) a a^T in group order (pass, then EQ).
#include <array>
#include <complex>
#include <vector>
#include "engine/params.h"

namespace mq5::view {
using cd = std::complex<double>;
struct Mat2 { cd a{1}, b{0}, c{0}, d{1}; };  // [[a b][c d]] acting on (L,R)
struct Traces { std::vector<double> f, dbL, dbR, dbM, dbS; bool crossfeed{false}; };
/// norm: normalized values indexed like paramTable(); rate: host rate F (processing at 2F); rev: sound revision
/// (the display draws the response of the law actually loaded, from the same coefficient descriptor).
Traces eqResponse(const std::array<double, kParamCount>& norm, double rate, int points, int rev = 1);
} // namespace mq5::view
