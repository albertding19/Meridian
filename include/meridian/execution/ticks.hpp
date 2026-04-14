#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace meridian::execution {

// Fixed-point types for the execution hot path.
//
// Prices and quantities are stored as int64 "ticks" where 1e9 ticks = 1 unit.
// Nine decimal places gives us headroom for crypto (satoshi/wei-style pricing)
// while still leaving an effective range of ±9.2 * 10^9 units — more than
// enough for equities, FX, or any realistic instrument.
//
// Using integers here is non-negotiable for a real venue: double arithmetic
// loses ULPs on every add/subtract, and those rounding errors compound into
// silent book corruption and broken cash accounting over billions of events.

using Ticks = std::int64_t;
using Qty   = std::int64_t;

constexpr Ticks kTicksPerUnit = 1'000'000'000;

// Convert a floating-point unit value into ticks with round-half-away-from-zero.
// Intended for constants and test helpers, not hot-path use.
constexpr Ticks to_ticks(double units) noexcept {
    const double scaled = units * static_cast<double>(kTicksPerUnit);
    return scaled >= 0.0
        ? static_cast<Ticks>(scaled + 0.5)
        : static_cast<Ticks>(scaled - 0.5);
}

constexpr double to_decimal(Ticks t) noexcept {
    return static_cast<double>(t) / static_cast<double>(kTicksPerUnit);
}

// Parse a decimal string ("100", "100.25", "-0.00000001") into ticks.
// Returns false on malformed input. Extra fractional digits beyond 9 are
// truncated, not rounded, so callers who care about rounding should
// pre-round before calling.
bool parse_ticks(std::string_view s, Ticks& out) noexcept;

// Format ticks as a decimal string with up to 9 fractional digits. Trailing
// zeros are trimmed, with at least one digit kept after the point ("1.0" not
// "1.").
std::string format_ticks(Ticks t);

} // namespace meridian::execution
