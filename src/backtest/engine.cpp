#include "meridian/backtest/engine.hpp"

#include <random>
#include <unordered_map>

namespace meridian::backtest {

// ---- BarFeed ----
BarFeed BarFeed::synthetic_gbm(const Symbol& symbol,
                               double s0,
                               double mu,
                               double sigma,
                               double dt,
                               std::size_t n,
                               std::uint64_t seed) {
    BarFeed feed;
    std::mt19937_64 rng(seed);
    std::normal_distribution<double> z(0.0, 1.0);
    double s = s0;
    Timestamp ts = 0;
    const double drift = (mu - 0.5 * sigma * sigma) * dt;
    const double diff = sigma * std::sqrt(dt);
    for (std::size_t i = 0; i < n; ++i) {
        const double open = s;
        s *= std::exp(drift + diff * z(rng));
        const double close = s;
        const double high = std::max(open, close) * (1.0 + 0.001 * std::abs(z(rng)));
        const double low  = std::min(open, close) * (1.0 - 0.001 * std::abs(z(rng)));
        feed.push(Bar{ts, symbol, open, high, low, close, 1000.0});
        ts += static_cast<Timestamp>(dt * 1e9);
    }
    return feed;
}

// ---- EngineContext ----
void EngineContext::submit(const Order& order)    { engine_.enqueue_order(order); }
const Portfolio& EngineContext::portfolio() const { return engine_.portfolio(); }
Timestamp EngineContext::now() const              { return engine_.now(); }

// ---- Engine ----
Engine::Engine(BarFeed feed, double starting_cash, ExecutionConfig cfg)
    : feed_(std::move(feed)), portfolio_(starting_cash), cfg_(cfg) {}

void Engine::enqueue_order(const Order& order) {
    pending_.push_back(order);
}

BacktestResult Engine::run(Strategy& strategy) {
    EngineContext ctx(*this);
    strategy.on_start(ctx);

    const auto& bars = feed_.bars();
    std::vector<double> equity_curve;
    equity_curve.reserve(bars.size());

    for (std::size_t i = 0; i < bars.size(); ++i) {
        const Bar& bar = bars[i];
        now_ = bar.ts;

        // Fill any pending orders at this bar's open with slippage.
        for (const Order& order : pending_) {
            const double slip = cfg_.slippage_bps * 1e-4 * bar.open;
            const double fill_price = order.side == Side::Buy
                ? bar.open + slip
                : bar.open - slip;
            Fill fill{bar.ts, order.symbol, order.side, order.quantity, fill_price};
            portfolio_.on_fill(fill);
            // Commission as cash drag (buy or sell).
            // (Left simple for now.)
        }
        pending_.clear();

        // Give the strategy this bar.
        strategy.on_bar(bar, ctx);

        // Mark-to-market on close.
        std::unordered_map<Symbol, double> marks;
        marks[bar.symbol] = bar.close;
        equity_curve.push_back(portfolio_.equity(marks));
    }

    strategy.on_finish(ctx);

    BacktestResult result{
        std::move(equity_curve),
        {},
        portfolio_,
    };
    result.metrics = compute_metrics(result.equity_curve);
    return result;
}

// ---- SmaCrossStrategy ----
SmaCrossStrategy::SmaCrossStrategy(Symbol symbol, std::size_t fast, std::size_t slow, double order_size)
    : symbol_(std::move(symbol)), fast_(fast), slow_(slow), order_size_(order_size) {}

double SmaCrossStrategy::sma(std::size_t window) const {
    if (closes_.size() < window) return 0.0;
    double sum = 0.0;
    for (std::size_t i = closes_.size() - window; i < closes_.size(); ++i) {
        sum += closes_[i];
    }
    return sum / static_cast<double>(window);
}

void SmaCrossStrategy::on_bar(const Bar& bar, EngineContext& ctx) {
    if (bar.symbol != symbol_) return;
    closes_.push_back(bar.close);
    if (closes_.size() < slow_) return;

    const double fast_ma = sma(fast_);
    const double slow_ma = sma(slow_);

    const int desired = fast_ma > slow_ma ? +1 : (fast_ma < slow_ma ? -1 : position_sign_);
    if (desired == position_sign_) return;

    // Flip position: close current (if any) then open new.
    const double qty = order_size_;
    if (position_sign_ != 0) {
        const Side closing = position_sign_ > 0 ? Side::Sell : Side::Buy;
        ctx.submit(Order{symbol_, closing, qty});
    }
    if (desired != 0) {
        const Side opening = desired > 0 ? Side::Buy : Side::Sell;
        ctx.submit(Order{symbol_, opening, qty});
    }
    position_sign_ = desired;
}

} // namespace meridian::backtest
