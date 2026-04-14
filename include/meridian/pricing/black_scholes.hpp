#pragma once

#include "meridian/pricing/instrument.hpp"

namespace meridian::pricing {

struct Greeks {
    double price;
    double delta;
    double gamma;
    double vega;   // per 1.00 vol (multiply by 0.01 for per-1%)
    double theta;  // per year
    double rho;    // per 1.00 rate
};

// Standard normal CDF and PDF.
double norm_cdf(double x) noexcept;
double norm_pdf(double x) noexcept;

// Black-Scholes-Merton closed form.
double bs_price(const OptionSpec& opt, const MarketInputs& mkt) noexcept;
Greeks bs_greeks(const OptionSpec& opt, const MarketInputs& mkt) noexcept;

// Newton-Raphson implied vol from market price. Returns NaN on failure.
double bs_implied_vol(const OptionSpec& opt,
                      const MarketInputs& mkt,
                      double market_price,
                      double tol = 1e-8,
                      int max_iter = 100) noexcept;

} // namespace meridian::pricing
