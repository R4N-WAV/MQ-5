#include "mq5_test.h"
#include <chrono>
#include <cstring>

int main(int argc, char** argv) {
    const char* filter = nullptr;
    for (int i = 1; i < argc; ++i)
        if (!std::strcmp(argv[i], "--filter") && i + 1 < argc) filter = argv[++i];
    int run = 0, failedCases = 0;
    for (auto& c : mq5test::registry()) {
        if (filter && c.id.find(filter) == std::string::npos) continue;
        const int before = mq5test::failures();
        const auto t0 = std::chrono::steady_clock::now();
        std::printf("[%s] %s\n", c.id.c_str(), c.name.c_str());
        c.fn();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const bool ok = mq5test::failures() == before;
        if (!ok) ++failedCases;
        std::printf("  -> %s (%.1f ms)\n", ok ? "pass" : "FAIL", ms);
        ++run;
    }
    std::printf("\n%d cases, %d checks, %d failed checks, %d failed cases\n", run, mq5test::checks(),
                mq5test::failures(), failedCases);
    return mq5test::failures() == 0 ? 0 : 1;
}
