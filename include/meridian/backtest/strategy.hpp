#pragma once

#include "meridian/backtest/market_data.hpp"
#include "meridian/common/types.hpp"

#include <string>
#include <vector>

namespace meridian::backtest {

struct Order {
    Symbol symbol;
    Side side;
    double quantity;
};

class EngineContext;

// Abstract strategy. Implement on_bar and call ctx.submit to place orders.
class Strategy {
public:
    virtual ~Strategy() = default;
    virtual void on_start(EngineContext& ctx) {}
    virtual void on_bar(const Bar& bar, EngineContext& ctx) = 0;
    virtual void on_finish(EngineContext& ctx) {}
};

// Simple moving-average crossover strategy included for demos/tests.
class SmaCrossStrategy final : public Strategy {
public:
    SmaCrossStrategy(Symbol symbol, std::size_t fast, std::size_t slow, double order_size);

    void on_bar(const Bar& bar, EngineContext& ctx) override;

private:
    Symbol symbol_;
    std::size_t fast_;
    std::size_t slow_;
    double order_size_;
    std::vector<double> closes_;
    int position_sign_ = 0; // -1, 0, +1

    double sma(std::size_t window) const;
};

} // namespace meridian::backtest
