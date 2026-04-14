#include "meridian/backtest/metrics.hpp"

#include <algorithm>
#include <cmath>

namespace meridian::backtest {

PerformanceMetrics compute_metrics(const std::vector<double>& equity, double bars_per_year) {
    PerformanceMetrics m{};
    m.bars = equity.size();
    if (equity.size() < 2) {
        return m;
    }

    const double start = equity.front();
    const double end   = equity.back();
    m.total_return = start != 0.0 ? (end / start - 1.0) : 0.0;

    std::vector<double> rets;
    rets.reserve(equity.size() - 1);
    for (std::size_t i = 1; i < equity.size(); ++i) {
        if (equity[i - 1] != 0.0) {
            rets.push_back(equity[i] / equity[i - 1] - 1.0);
        } else {
            rets.push_back(0.0);
        }
    }

    double sum = 0.0;
    for (double r : rets) sum += r;
    const double mean = sum / static_cast<double>(rets.size());

    double var = 0.0;
    for (double r : rets) var += (r - mean) * (r - mean);
    var /= static_cast<double>(rets.size());
    const double sd = std::sqrt(var);

    m.annualized_return = mean * bars_per_year;
    m.annualized_vol    = sd * std::sqrt(bars_per_year);
    m.sharpe = m.annualized_vol > 0.0 ? (m.annualized_return / m.annualized_vol) : 0.0;

    double peak = equity.front();
    double mdd = 0.0;
    for (double v : equity) {
        peak = std::max(peak, v);
        if (peak > 0.0) {
            mdd = std::max(mdd, (peak - v) / peak);
        }
    }
    m.max_drawdown = mdd;
    return m;
}

} // namespace meridian::backtest
