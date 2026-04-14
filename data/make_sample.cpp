// Helper that emits a sample CSV (ts,open,high,low,close,volume) for backtesting.
// Built as part of the Meridian project via CMake.
#include "meridian/backtest/market_data.hpp"

#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    const std::size_t n = (argc > 1) ? static_cast<std::size_t>(std::atoi(argv[1])) : 750;
    const auto feed = meridian::backtest::BarFeed::synthetic_gbm(
        "SAMPLE", /*s0=*/100.0, /*mu=*/0.08, /*sigma=*/0.22,
        /*dt=*/1.0 / 252.0, /*n=*/n, /*seed=*/2026);
    std::puts("ts,open,high,low,close,volume");
    for (const auto& b : feed.bars()) {
        std::printf("%llu,%.6f,%.6f,%.6f,%.6f,%.2f\n",
                    static_cast<unsigned long long>(b.ts),
                    b.open, b.high, b.low, b.close, b.volume);
    }
    return 0;
}
