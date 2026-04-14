#include "meridian/execution/order_book.hpp"

#include <algorithm>

namespace meridian::execution {

void OrderBook::add_limit(const Order& order) {
    if (order.quantity <= 0) return;
    if (order.side == Side::Buy) {
        auto& level = bids_[order.price];
        level.orders.push_back(order);
        level.total_qty += order.quantity;
        auto it = std::prev(level.orders.end());
        index_[order.id] = Locator{Side::Buy, order.price, it};
    } else {
        auto& level = asks_[order.price];
        level.orders.push_back(order);
        level.total_qty += order.quantity;
        auto it = std::prev(level.orders.end());
        index_[order.id] = Locator{Side::Sell, order.price, it};
    }
}

bool OrderBook::cancel(OrderId id) {
    auto idx_it = index_.find(id);
    if (idx_it == index_.end()) return false;
    const auto& loc = idx_it->second;
    if (loc.side == Side::Buy) {
        auto lvl_it = bids_.find(loc.price);
        if (lvl_it != bids_.end()) {
            lvl_it->second.total_qty -= loc.it->quantity;
            lvl_it->second.orders.erase(loc.it);
            if (lvl_it->second.orders.empty()) bids_.erase(lvl_it);
        }
    } else {
        auto lvl_it = asks_.find(loc.price);
        if (lvl_it != asks_.end()) {
            lvl_it->second.total_qty -= loc.it->quantity;
            lvl_it->second.orders.erase(loc.it);
            if (lvl_it->second.orders.empty()) asks_.erase(lvl_it);
        }
    }
    index_.erase(idx_it);
    return true;
}

template <typename BookSide>
Qty OrderBook::match_side(Order& taker, BookSide& book, const TradeCallback& cb) {
    while (taker.quantity > 0 && !book.empty()) {
        auto best_it = book.begin();
        const Ticks level_px = best_it->first;

        if (taker.type == OrderType::Limit) {
            if (taker.side == Side::Buy  && level_px > taker.price) break;
            if (taker.side == Side::Sell && level_px < taker.price) break;
        }

        auto& level = best_it->second;
        while (taker.quantity > 0 && !level.orders.empty()) {
            Order& maker = level.orders.front();
            const Qty fill_qty = std::min(taker.quantity, maker.quantity);
            const Ticks fill_px = maker.price;

            if (cb) {
                cb(Trade{maker.id, taker.id, fill_px, fill_qty, taker.ts});
            }

            maker.quantity  -= fill_qty;
            taker.quantity  -= fill_qty;
            level.total_qty -= fill_qty;

            if (maker.quantity == 0) {
                index_.erase(maker.id);
                level.orders.pop_front();
            }
        }

        if (level.orders.empty()) {
            book.erase(best_it);
        }
    }
    return taker.quantity;
}

Qty OrderBook::match(Order taker, const TradeCallback& cb) {
    if (taker.side == Side::Buy) {
        return match_side(taker, asks_, cb);
    }
    return match_side(taker, bids_, cb);
}

Ticks OrderBook::best_bid() const noexcept {
    return bids_.empty() ? 0 : bids_.begin()->first;
}

Ticks OrderBook::best_ask() const noexcept {
    return asks_.empty() ? 0 : asks_.begin()->first;
}

bool OrderBook::crosses_same_account(Side taker_side,
                                     OrderType taker_type,
                                     Ticks taker_price,
                                     AccountId taker_account) const noexcept {
    if (taker_account == kNoAccount) return false;

    auto scan = [&](const auto& book) -> bool {
        for (const auto& [level_px, level] : book) {
            if (taker_type == OrderType::Limit) {
                if (taker_side == Side::Buy  && level_px > taker_price) break;
                if (taker_side == Side::Sell && level_px < taker_price) break;
            }
            for (const auto& maker : level.orders) {
                if (maker.account == taker_account) return true;
            }
        }
        return false;
    };

    return taker_side == Side::Buy ? scan(asks_) : scan(bids_);
}

std::size_t OrderBook::depth(Side side) const noexcept {
    return side == Side::Buy ? bids_.size() : asks_.size();
}

} // namespace meridian::execution
