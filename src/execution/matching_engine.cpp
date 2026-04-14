#include "meridian/execution/matching_engine.hpp"

#include <stdexcept>

namespace meridian::execution {

OrderBook& MatchingEngine::book_for(const SymbolId& symbol) {
    return books_[symbol.str()];
}

std::size_t MatchingEngine::on_order(const Order& incoming) {
    OrderBook& book = book_for(incoming.symbol);

    std::size_t trades_here = 0;
    auto cb = [&](const Trade& t) {
        ++trades_here;
        ++total_trades_;
        if (on_trade_) on_trade_(t);
    };

    Order working = incoming;

    const Qty remaining = book.match(working, cb);
    working.quantity = remaining;

    const bool should_rest =
        working.quantity > 0 &&
        working.type == OrderType::Limit &&
        working.tif == TimeInForce::Gtc;

    if (should_rest) {
        book.add_limit(working);
        order_to_symbol_[working.id] = working.symbol.str();
    }

    return trades_here;
}

bool MatchingEngine::cancel(OrderId id) {
    auto it = order_to_symbol_.find(id);
    if (it == order_to_symbol_.end()) return false;
    auto book_it = books_.find(it->second);
    if (book_it == books_.end()) return false;
    const bool ok = book_it->second.cancel(id);
    if (ok) order_to_symbol_.erase(it);
    return ok;
}

const OrderBook& MatchingEngine::book(const std::string& symbol) const {
    auto it = books_.find(symbol);
    if (it == books_.end()) {
        throw std::out_of_range("no book for symbol");
    }
    return it->second;
}

} // namespace meridian::execution
