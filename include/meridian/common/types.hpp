#pragma once

#include <cstdint>
#include <string>

namespace meridian {

using Price = double;
using Quantity = double;
using OrderId = std::uint64_t;
using Timestamp = std::uint64_t; // nanoseconds since epoch
using Symbol = std::string;

enum class Side : std::uint8_t {
    Buy = 0,
    Sell = 1,
};

constexpr Side opposite(Side s) noexcept {
    return s == Side::Buy ? Side::Sell : Side::Buy;
}

} // namespace meridian
