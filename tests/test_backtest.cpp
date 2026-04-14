#include "meridian/backtest/engine.hpp"

#include <cmath>
#include <cstdio>

using namespace meridian::backtest;

static int g_failures = 0;

static void check(bool ok, const char* label) {
    if (ok) {
        std::printf("  ok   %s\n", label);
    } else {
        std::printf("  FAIL %s\n", label);
        ++g_failures;
    }
}

namespace {

// Buy on bar 2, sell on bar 4 — verify cash flow and realized P&L.
class ScriptStrategy final : public Strategy {
public:
    void on_bar(const Bar& bar, EngineContext& ctx) override {
        ++bars_seen_;
        if (bars_seen_ == 2) {
            ctx.submit(Order{bar.symbol, Side::Buy, 10.0});
        }
        if (bars_seen_ == 4) {
            ctx.submit(Order{bar.symbol, Side::Sell, 10.0});
        }
    }
private:
    int bars_seen_ = 0;
};

} // namespace

int main() {
    std::printf("test_backtest\n");

    // Portfolio accounting.
    {
        Portfolio p(1000.0);
        p.on_fill(Fill{0, "X", Side::Buy, 10.0, 50.0});
        check(std::abs(p.cash() - 500.0) < 1e-9, "cash after buy");
        check(p.positions().at("X").quantity == 10.0, "qty after buy");

        p.on_fill(Fill{0, "X", Side::Sell, 4.0, 60.0});
        check(std::abs(p.cash() - 740.0) < 1e-9, "cash after partial sell");
        check(std::abs(p.positions().at("X").realized_pnl - 40.0) < 1e-9, "realized pnl");
    }

    // Metrics on a flat curve.
    {
        std::vector<double> curve(10, 100.0);
        const auto m = compute_metrics(curve);
        check(std::abs(m.total_return) < 1e-12, "flat total return");
        check(std::abs(m.max_drawdown) < 1e-12, "flat drawdown");
    }

    // Metrics on a rising then falling curve.
    {
        std::vector<double> curve{100, 110, 120, 90};
        const auto m = compute_metrics(curve);
        check(std::abs(m.max_drawdown - 0.25) < 1e-9, "drawdown 25%");
    }

    // End-to-end engine run.
    {
        auto feed = BarFeed::synthetic_gbm("T", 100.0, 0.05, 0.20, 1.0/252.0, 20, 1);
        Engine engine(std::move(feed), 10000.0);
        ScriptStrategy strat;
        const auto result = engine.run(strat);
        check(result.equity_curve.size() == 20, "equity curve length");
        check(result.portfolio.fills().size() == 2, "two fills");
        check(result.portfolio.positions().at("T").quantity == 0.0, "flat at end");
    }

    std::printf("%s: %d failures\n", g_failures == 0 ? "PASS" : "FAIL", g_failures);
    return g_failures == 0 ? 0 : 1;
}
