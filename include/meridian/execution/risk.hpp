#pragma once

#include "meridian/execution/order.hpp"

#include <cstddef>
#include <unordered_map>
#include <unordered_set>

namespace meridian::execution {

class OrderBook;

struct RiskConfig {
    // Hard per-order limits. Zero means "no limit".
    Qty   max_order_qty   = 0;
    Ticks max_order_price = 0;  // applies to limit orders only
    Qty   max_order_notional = 0; // price * qty, scaled (ticks * qty / 1e9)
    std::size_t max_open_orders_per_account = 0;

    // Self-trade prevention: reject any ADD that would cross one of the
    // same account's own resting orders.
    bool self_trade_prevention = true;
};

enum class RiskResult : std::uint8_t {
    Ok,
    RejectMaxQty,
    RejectMaxPrice,
    RejectMaxNotional,
    RejectMaxOpenOrders,
    RejectSelfTrade,
    RejectBadOrder,
};

const char* risk_reason(RiskResult r) noexcept;

// Enforces pre-trade risk limits in front of the matching engine.
// The gate keeps its own per-account bookkeeping so that account-level
// limits (max open orders, STP) stay O(1)/O(k) per check instead of
// scanning the whole book.
class RiskGate {
public:
    explicit RiskGate(RiskConfig cfg = {}) : cfg_(cfg) {}

    const RiskConfig& config() const noexcept { return cfg_; }
    void set_config(RiskConfig cfg) noexcept { cfg_ = cfg; }

    // Run all checks on an incoming order. Requires the book the order
    // will be matched against so STP can consult the opposite side.
    RiskResult check(const Order& o, const OrderBook& book) const;

    // State updates. The server calls these after a successful action
    // so the gate stays in sync with the matching engine.
    void on_accept(const Order& o);
    void on_cancel(OrderId id);
    void on_fully_filled(OrderId id);

    std::size_t open_orders(AccountId a) const;

private:
    RiskConfig cfg_;
    std::unordered_map<AccountId, std::unordered_set<OrderId>> account_open_;
    std::unordered_map<OrderId, AccountId> order_to_account_;
};

} // namespace meridian::execution
