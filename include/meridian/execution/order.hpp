#pragma once

#include "meridian/common/types.hpp"
#include "meridian/execution/ticks.hpp"

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace meridian::execution {

// Re-export the bits of the common types we actually use here.
// Note: we intentionally do NOT re-export meridian::Price / Quantity —
// the execution layer uses Ticks / Qty instead (see ticks.hpp).
using meridian::OrderId;
using meridian::Side;
using meridian::Symbol;
using meridian::Timestamp;

// Account identifier. The server uses socket fds cast to this type; the
// batch tool uses 1 for everything. Zero means "no account assigned" — it
// never participates in self-trade prevention.
using AccountId = std::uint32_t;
constexpr AccountId kNoAccount = 0;

enum class OrderType : std::uint8_t {
    Limit,
    Market,
};

enum class TimeInForce : std::uint8_t {
    Gtc,
    Ioc,
};

// Fixed-size symbol so Order stays trivially copyable for the hot path.
struct SymbolId {
    static constexpr std::size_t kMaxLen = 16;
    char data[kMaxLen];

    SymbolId() noexcept { std::memset(data, 0, kMaxLen); }
    SymbolId(const char* s) noexcept {
        std::memset(data, 0, kMaxLen);
        if (s) {
            std::size_t n = 0;
            while (n < kMaxLen - 1 && s[n] != '\0') { data[n] = s[n]; ++n; }
        }
    }
    SymbolId(const std::string& s) noexcept : SymbolId(s.c_str()) {}

    std::string_view view() const noexcept { return std::string_view(data); }
    std::string str() const { return std::string(data); }

    bool operator==(const SymbolId& rhs) const noexcept {
        return std::memcmp(data, rhs.data, kMaxLen) == 0;
    }
};

struct Order {
    OrderId     id;
    SymbolId    symbol;
    Side        side;
    OrderType   type;
    TimeInForce tif;
    Ticks       price;
    Qty         quantity;
    Timestamp   ts;
    AccountId   account;
};

struct Trade {
    OrderId   maker_id;
    OrderId   taker_id;
    Ticks     price;
    Qty       quantity;
    Timestamp ts;
};

} // namespace meridian::execution
