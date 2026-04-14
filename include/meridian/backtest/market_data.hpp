#pragma once

#include "meridian/common/types.hpp"

#include <string>
#include <vector>

namespace meridian::backtest {

// Re-export common types so consumers of this namespace see them unqualified.
using meridian::OrderId;
using meridian::Price;
using meridian::Quantity;
using meridian::Side;
using meridian::Symbol;
using meridian::Timestamp;

struct Bar {
    Timestamp ts;
    Symbol symbol;
    double open;
    double high;
    double low;
    double close;
    double volume;
};

struct Tick {
    Timestamp ts;
    Symbol symbol;
    double bid;
    double ask;
    double last;
};

// Simple in-memory feed that replays bars in order.
class BarFeed {
public:
    void push(Bar bar) { bars_.push_back(std::move(bar)); }
    const std::vector<Bar>& bars() const noexcept { return bars_; }
    std::size_t size() const noexcept { return bars_.size(); }

    // Generate a synthetic GBM price path for demos.
    static BarFeed synthetic_gbm(const Symbol& symbol,
                                 double s0,
                                 double mu,
                                 double sigma,
                                 double dt,
                                 std::size_t n,
                                 std::uint64_t seed = 1);

private:
    std::vector<Bar> bars_;
};

} // namespace meridian::backtest
