#include "meridian/pricing/monte_carlo.hpp"

#include <algorithm>
#include <cmath>
#include <random>

namespace meridian::pricing {

MonteCarloResult mc_price(const OptionSpec& opt,
                          const MarketInputs& mkt,
                          std::uint64_t paths,
                          std::uint64_t seed) noexcept {
    const double T = opt.maturity;
    const double drift = (mkt.rate - mkt.dividend - 0.5 * mkt.vol * mkt.vol) * T;
    const double diffusion = mkt.vol * std::sqrt(T);
    const double disc = std::exp(-mkt.rate * T);
    const bool is_call = opt.type == OptionType::Call;

    std::mt19937_64 rng(seed);
    std::normal_distribution<double> dist(0.0, 1.0);

    const std::uint64_t pair_count = paths / 2;
    double sum = 0.0;
    double sum_sq = 0.0;
    const std::uint64_t sample_count = pair_count * 2;

    for (std::uint64_t i = 0; i < pair_count; ++i) {
        const double z = dist(rng);
        const double exp_diff_pos = std::exp(drift + diffusion * z);
        const double exp_diff_neg = std::exp(drift - diffusion * z);
        const double S1 = mkt.spot * exp_diff_pos;
        const double S2 = mkt.spot * exp_diff_neg;
        const double p1 = is_call ? std::max(S1 - opt.strike, 0.0)
                                  : std::max(opt.strike - S1, 0.0);
        const double p2 = is_call ? std::max(S2 - opt.strike, 0.0)
                                  : std::max(opt.strike - S2, 0.0);
        sum    += p1 + p2;
        sum_sq += p1 * p1 + p2 * p2;
    }

    if (sample_count == 0) {
        return {0.0, 0.0};
    }

    const double mean = sum / static_cast<double>(sample_count);
    const double var  = (sum_sq / static_cast<double>(sample_count)) - mean * mean;
    const double se   = disc * std::sqrt(std::max(var, 0.0) / static_cast<double>(sample_count));

    return {disc * mean, se};
}

} // namespace meridian::pricing
