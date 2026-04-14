#pragma once

#include "meridian/backtest/market_data.hpp"
#include "meridian/backtest/metrics.hpp"
#include "meridian/backtest/portfolio.hpp"
#include "meridian/backtest/strategy.hpp"

#include <memory>
#include <vector>

namespace meridian::backtest {

// Execution model for fills: next-bar-open with optional slippage.
struct ExecutionConfig {
    double slippage_bps = 0.0; // per-side
    double commission_per_share = 0.0;
};

class Engine;

class EngineContext {
public:
    explicit EngineContext(Engine& engine) : engine_(engine) {}

    void submit(const Order& order);
    const Portfolio& portfolio() const;
    Timestamp now() const;

private:
    Engine& engine_;
};

struct BacktestResult {
    std::vector<double> equity_curve;
    PerformanceMetrics metrics;
    Portfolio portfolio;
};

class Engine {
public:
    Engine(BarFeed feed, double starting_cash, ExecutionConfig cfg = {});

    BacktestResult run(Strategy& strategy);

    // Used by EngineContext.
    void enqueue_order(const Order& order);
    const Portfolio& portfolio() const noexcept { return portfolio_; }
    Timestamp now() const noexcept { return now_; }

private:
    BarFeed feed_;
    Portfolio portfolio_;
    ExecutionConfig cfg_;
    Timestamp now_ = 0;
    std::vector<Order> pending_;
};

} // namespace meridian::backtest
