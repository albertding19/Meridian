#include "meridian/pricing/binomial.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace meridian::pricing {

double crr_price(const OptionSpec& opt,
                 const MarketInputs& mkt,
                 Exercise exercise,
                 int steps) noexcept {
    if (steps < 1) steps = 1;
    const double T  = opt.maturity;
    const double dt = T / steps;
    const double u  = std::exp(mkt.vol * std::sqrt(dt));
    const double d  = 1.0 / u;
    const double a  = std::exp((mkt.rate - mkt.dividend) * dt);
    const double p  = (a - d) / (u - d);
    const double disc = std::exp(-mkt.rate * dt);

    std::vector<double> values(steps + 1);
    const bool is_call = opt.type == OptionType::Call;

    // Terminal payoff.
    for (int i = 0; i <= steps; ++i) {
        const double ST = mkt.spot * std::pow(u, steps - i) * std::pow(d, i);
        values[i] = is_call ? std::max(ST - opt.strike, 0.0)
                            : std::max(opt.strike - ST, 0.0);
    }

    // Backward induction.
    for (int step = steps - 1; step >= 0; --step) {
        for (int i = 0; i <= step; ++i) {
            const double cont = disc * (p * values[i] + (1.0 - p) * values[i + 1]);
            if (exercise == Exercise::American) {
                const double S = mkt.spot * std::pow(u, step - i) * std::pow(d, i);
                const double intrinsic = is_call ? std::max(S - opt.strike, 0.0)
                                                 : std::max(opt.strike - S, 0.0);
                values[i] = std::max(cont, intrinsic);
            } else {
                values[i] = cont;
            }
        }
    }

    return values[0];
}

} // namespace meridian::pricing
