#pragma once
// Minimal dependency-free test runner. Each test is tagged with a Data Pack
// test ID (T01..T16) or P00 for infrastructure checks.
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace mq5test {
struct Case { std::string id, name; std::function<void()> fn; };
inline std::vector<Case>& registry() { static std::vector<Case> r; return r; }
struct Reg { Reg(const char* id, const char* n, std::function<void()> f) { registry().push_back({id, n, std::move(f)}); } };
inline int& failures() { static int f = 0; return f; }
inline int& checks() { static int c = 0; return c; }
inline void report(bool ok, const char* expr, const char* file, int line, const std::string& msg) {
    ++checks();
    if (!ok) { ++failures(); std::printf("    FAIL %s:%d  %s  %s\n", file, line, expr, msg.c_str()); }
}
inline void note(const char* fmt, double a = 0, double b = 0, double c = 0) {
    std::printf("      · "); std::printf(fmt, a, b, c); std::printf("\n");
}
}
#define MQ5_CAT2(a, b) a##b
#define MQ5_CAT(a, b) MQ5_CAT2(a, b)
#define MQ5_TEST(id, name) \
    static void MQ5_CAT(mq5t_, __LINE__)(); \
    static mq5test::Reg MQ5_CAT(mq5r_, __LINE__)(id, name, MQ5_CAT(mq5t_, __LINE__)); \
    static void MQ5_CAT(mq5t_, __LINE__)()
#define CHECK(e) mq5test::report(static_cast<bool>(e), #e, __FILE__, __LINE__, "")
#define CHECK_LE(a, b) do { const double _a = (a), _b = (b); \
    mq5test::report(_a <= _b, #a " <= " #b, __FILE__, __LINE__, std::to_string(_a) + " vs " + std::to_string(_b)); } while (0)
#define CHECK_NEAR(a, b, tol) do { const double _a = (a), _b = (b); \
    mq5test::report(std::fabs(_a - _b) <= (tol), #a " ~ " #b, __FILE__, __LINE__, \
        std::to_string(_a) + " vs " + std::to_string(_b) + " (tol " + std::to_string(tol) + ")"); } while (0)
