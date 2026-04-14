#include "meridian/backtest/portfolio.hpp"

#include <algorithm>
#include <cmath>

namespace meridian::backtest {

void Portfolio::on_fill(const Fill& fill) {
    const double signed_qty = fill.side == Side::Buy ? fill.quantity : -fill.quantity;
    const double notional = fill.price * fill.quantity;
    cash_ += fill.side == Side::Buy ? -notional : notional;

    auto& pos = positions_[fill.symbol];
    const double new_qty = pos.quantity + signed_qty;

    if (pos.quantity == 0.0 || (pos.quantity > 0.0) == (signed_qty > 0.0)) {
        // Opening or adding in the same direction: update average price.
        if (new_qty != 0.0) {
            pos.avg_price = (pos.avg_price * pos.quantity + fill.price * signed_qty) / new_qty;
        }
    } else {
        // Reducing or flipping: realize P&L on the closed portion.
        const double close_qty = std::min(std::abs(signed_qty), std::abs(pos.quantity));
        const double pnl_per_unit = pos.quantity > 0.0
            ? (fill.price - pos.avg_price)
            : (pos.avg_price - fill.price);
        pos.realized_pnl += pnl_per_unit * close_qty;
        if ((pos.quantity > 0.0) != (new_qty > 0.0) && new_qty != 0.0) {
            // Flipped: new average = fill price for the remainder.
            pos.avg_price = fill.price;
        }
    }

    pos.quantity = new_qty;
    fills_.push_back(fill);
}

double Portfolio::equity(const std::unordered_map<Symbol, double>& marks) const {
    double eq = cash_;
    for (const auto& [sym, pos] : positions_) {
        auto it = marks.find(sym);
        if (it != marks.end()) {
            eq += pos.quantity * it->second;
        } else {
            eq += pos.quantity * pos.avg_price;
        }
    }
    return eq;
}

} // namespace meridian::backtest
