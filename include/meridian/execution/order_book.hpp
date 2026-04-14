#pragma once

#include "meridian/execution/order.hpp"

#include <functional>
#include <list>
#include <map>
#include <unordered_map>
#include <vector>

namespace meridian::execution {

// Price-time priority limit order book for a single symbol.
// Levels are ordered by price; orders within a level are FIFO.
class OrderBook {
public:
    using TradeCallback = std::function<void(const Trade&)>;

    // Add a resting limit order. Caller should match first if aggressive.
    void add_limit(const Order& order);

    // Cancel an order by id. Returns true if found.
    bool cancel(OrderId id);

    // Match an incoming taker order against the book, firing trades via cb.
    // Returns the unfilled remainder quantity.
    Qty match(Order taker, const TradeCallback& cb);

    // Best bid/ask prices (0 if that side is empty).
    Ticks best_bid() const noexcept;
    Ticks best_ask() const noexcept;

    // Self-trade-prevention query: returns true iff an incoming order from
    // `taker_account` at the given price would match against any resting
    // order owned by the same account. Market orders pass kNoPrice as the
    // sentinel, which makes the check accept any same-account opposite-side
    // resting order.
    static constexpr Ticks kNoPrice = 0;
    bool crosses_same_account(Side taker_side,
                              OrderType taker_type,
                              Ticks taker_price,
                              AccountId taker_account) const noexcept;

    std::size_t depth(Side side) const noexcept;
    std::size_t total_orders() const noexcept { return index_.size(); }

private:
    struct Level {
        std::list<Order> orders;
        Qty total_qty = 0;
    };

    std::map<Ticks, Level, std::greater<>> bids_;
    std::map<Ticks, Level, std::less<>>    asks_;

    struct Locator {
        Side side;
        Ticks price;
        std::list<Order>::iterator it;
    };
    std::unordered_map<OrderId, Locator> index_;

    template <typename BookSide>
    Qty match_side(Order& taker, BookSide& book, const TradeCallback& cb);
};

} // namespace meridian::execution
