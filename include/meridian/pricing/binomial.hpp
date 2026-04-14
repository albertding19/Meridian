#pragma once

#include "meridian/pricing/instrument.hpp"

namespace meridian::pricing {

// Cox-Ross-Rubinstein binomial tree.
// Supports European and American exercise.
double crr_price(const OptionSpec& opt,
                 const MarketInputs& mkt,
                 Exercise exercise,
                 int steps = 400) noexcept;

} // namespace meridian::pricing
