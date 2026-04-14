#pragma once

#include "meridian/common/types.hpp"

#include <unordered_map>
#include <vector>

namespace meridian::backtest {

struct Position {
    double quantity = 0.0;
    double avg_price = 0.0;
    double realized_pnl = 0.0;
};

struct Fill {
    Timestamp ts;
    Symbol symbol;
    Side side;
    double quantity;
    double price;
};

class Portfolio {
public:
    explicit Portfolio(double starting_cash) : cash_(starting_cash), starting_cash_(starting_cash) {}

    void on_fill(const Fill& fill);

    // Mark-to-market equity at current prices.
    double equity(const std::unordered_map<Symbol, double>& marks) const;

    double cash() const noexcept { return cash_; }
    double starting_cash() const noexcept { return starting_cash_; }
    const std::unordered_map<Symbol, Position>& positions() const noexcept { return positions_; }
    const std::vector<Fill>& fills() const noexcept { return fills_; }

private:
    double cash_;
    double starting_cash_;
    std::unordered_map<Symbol, Position> positions_;
    std::vector<Fill> fills_;
};

} // namespace meridian::backtest
