#pragma once

#include "meridian/pricing/instrument.hpp"

#include <cstdint>

namespace meridian::pricing {

struct MonteCarloResult {
    double price;
    double std_error;
};

// European option pricing via geometric Brownian motion with antithetic variates.
MonteCarloResult mc_price(const OptionSpec& opt,
                          const MarketInputs& mkt,
                          std::uint64_t paths = 200000,
                          std::uint64_t seed = 42) noexcept;

} // namespace meridian::pricing
