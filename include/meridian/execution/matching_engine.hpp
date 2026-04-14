#pragma once

#include "meridian/execution/order.hpp"
#include "meridian/execution/order_book.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace meridian::execution {

// Single-threaded matching engine over multiple symbols.
// Applies standard matching rules: Limit orders match the opposite side
// up to their limit price, remaining quantity rests on the book.
// IOC orders never rest. Market orders cross any price.
class MatchingEngine {
public:
    using TradeCallback = OrderBook::TradeCallback;

    explicit MatchingEngine(TradeCallback cb = {}) : on_trade_(std::move(cb)) {}

    // Swap the trade callback. Used by journal replay to suppress broadcast
    // while rebuilding state, then restore the live callback.
    void set_trade_callback(TradeCallback cb) { on_trade_ = std::move(cb); }
    const TradeCallback& trade_callback() const noexcept { return on_trade_; }

    // Process a single order end-to-end. Returns number of trades generated.
    std::size_t on_order(const Order& incoming);

    // Cancel an order by id (any symbol).
    bool cancel(OrderId id);

    // Inspect a book for a given symbol.
    const OrderBook& book(const std::string& symbol) const;

    std::size_t trade_count() const noexcept { return total_trades_; }

private:
    std::unordered_map<std::string, OrderBook> books_;
    std::unordered_map<OrderId, std::string>   order_to_symbol_;
    TradeCallback on_trade_;
    std::size_t total_trades_ = 0;

    OrderBook& book_for(const SymbolId& symbol);
};

} // namespace meridian::execution
