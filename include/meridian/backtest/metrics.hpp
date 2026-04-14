#pragma once

#include <vector>

namespace meridian::backtest {

struct PerformanceMetrics {
    double total_return;      // final/starting - 1
    double annualized_return;
    double annualized_vol;
    double sharpe;            // assumes rf = 0
    double max_drawdown;      // positive number, as fraction
    std::size_t bars;
};

// Compute metrics from an equity curve. bars_per_year = 252 for daily.
PerformanceMetrics compute_metrics(const std::vector<double>& equity_curve,
                                   double bars_per_year = 252.0);

} // namespace meridian::backtest
