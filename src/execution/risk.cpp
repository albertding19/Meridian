#include "meridian/execution/risk.hpp"

#include "meridian/execution/order_book.hpp"

namespace meridian::execution {

const char* risk_reason(RiskResult r) noexcept {
    switch (r) {
    case RiskResult::Ok:                   return "ok";
    case RiskResult::RejectMaxQty:         return "max_order_qty";
    case RiskResult::RejectMaxPrice:       return "max_order_price";
    case RiskResult::RejectMaxNotional:    return "max_order_notional";
    case RiskResult::RejectMaxOpenOrders:  return "max_open_orders";
    case RiskResult::RejectSelfTrade:      return "self_trade";
    case RiskResult::RejectBadOrder:       return "bad_order";
    }
    return "unknown";
}

RiskResult RiskGate::check(const Order& o, const OrderBook& book) const {
    // Basic sanity (these should have been caught by wire parsing, but we
    // defend in depth — anything hitting the book must be legal).
    if (o.quantity <= 0)                                   return RiskResult::RejectBadOrder;
    if (o.type == OrderType::Limit && o.price <= 0)        return RiskResult::RejectBadOrder;

    if (cfg_.max_order_qty > 0 && o.quantity > cfg_.max_order_qty) {
        return RiskResult::RejectMaxQty;
    }
    if (cfg_.max_order_price > 0 && o.type == OrderType::Limit && o.price > cfg_.max_order_price) {
        return RiskResult::RejectMaxPrice;
    }
    if (cfg_.max_order_notional > 0 && o.type == OrderType::Limit) {
        // notional = price_ticks * qty_ticks / 1e9, expressed in "ticks of unit value".
        // We do the division last to avoid overflow on absurd inputs.
        const __int128 notional = static_cast<__int128>(o.price) * static_cast<__int128>(o.quantity)
                                  / static_cast<__int128>(kTicksPerUnit);
        if (notional > static_cast<__int128>(cfg_.max_order_notional)) {
            return RiskResult::RejectMaxNotional;
        }
    }
    if (cfg_.max_open_orders_per_account > 0 && o.account != kNoAccount) {
        const std::size_t n = open_orders(o.account);
        if (n >= cfg_.max_open_orders_per_account) {
            return RiskResult::RejectMaxOpenOrders;
        }
    }
    if (cfg_.self_trade_prevention && o.account != kNoAccount) {
        if (book.crosses_same_account(o.side, o.type, o.price, o.account)) {
            return RiskResult::RejectSelfTrade;
        }
    }
    return RiskResult::Ok;
}

void RiskGate::on_accept(const Order& o) {
    if (o.account == kNoAccount) return;
    account_open_[o.account].insert(o.id);
    order_to_account_[o.id] = o.account;
}

void RiskGate::on_cancel(OrderId id) {
    auto it = order_to_account_.find(id);
    if (it == order_to_account_.end()) return;
    const AccountId a = it->second;
    auto set_it = account_open_.find(a);
    if (set_it != account_open_.end()) {
        set_it->second.erase(id);
        if (set_it->second.empty()) account_open_.erase(set_it);
    }
    order_to_account_.erase(it);
}

void RiskGate::on_fully_filled(OrderId id) {
    on_cancel(id); // same bookkeeping: remove from open set
}

std::size_t RiskGate::open_orders(AccountId a) const {
    auto it = account_open_.find(a);
    return it == account_open_.end() ? 0 : it->second.size();
}

} // namespace meridian::execution
