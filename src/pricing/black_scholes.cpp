#include "meridian/pricing/black_scholes.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace meridian::pricing {

namespace {
constexpr double kInvSqrt2Pi = 0.39894228040143267793994605993438;
constexpr double kSqrt2 = 1.41421356237309504880168872420970;
}

double norm_pdf(double x) noexcept {
    return kInvSqrt2Pi * std::exp(-0.5 * x * x);
}

double norm_cdf(double x) noexcept {
    return 0.5 * std::erfc(-x / kSqrt2);
}

namespace {

struct BsCore {
    double d1;
    double d2;
    double df_r; // exp(-rT)
    double df_q; // exp(-qT)
    double sqrtT;
};

BsCore compute_core(const OptionSpec& opt, const MarketInputs& mkt) noexcept {
    const double T = opt.maturity;
    const double sqrtT = std::sqrt(T);
    const double vol_sqrtT = mkt.vol * sqrtT;
    const double log_moneyness = std::log(mkt.spot / opt.strike);
    const double drift = (mkt.rate - mkt.dividend + 0.5 * mkt.vol * mkt.vol) * T;
    const double d1 = (log_moneyness + drift) / vol_sqrtT;
    const double d2 = d1 - vol_sqrtT;
    return BsCore{
        d1, d2,
        std::exp(-mkt.rate * T),
        std::exp(-mkt.dividend * T),
        sqrtT,
    };
}

} // namespace

double bs_price(const OptionSpec& opt, const MarketInputs& mkt) noexcept {
    if (opt.maturity <= 0.0 || mkt.vol <= 0.0) {
        const double intrinsic = opt.type == OptionType::Call
            ? std::max(mkt.spot - opt.strike, 0.0)
            : std::max(opt.strike - mkt.spot, 0.0);
        return intrinsic;
    }
    const auto c = compute_core(opt, mkt);
    if (opt.type == OptionType::Call) {
        return mkt.spot * c.df_q * norm_cdf(c.d1) - opt.strike * c.df_r * norm_cdf(c.d2);
    }
    return opt.strike * c.df_r * norm_cdf(-c.d2) - mkt.spot * c.df_q * norm_cdf(-c.d1);
}

Greeks bs_greeks(const OptionSpec& opt, const MarketInputs& mkt) noexcept {
    Greeks g{};
    if (opt.maturity <= 0.0 || mkt.vol <= 0.0) {
        g.price = bs_price(opt, mkt);
        return g;
    }
    const auto c = compute_core(opt, mkt);
    const double pdf_d1 = norm_pdf(c.d1);
    const double S_df_q = mkt.spot * c.df_q;
    const double K_df_r = opt.strike * c.df_r;

    g.price = bs_price(opt, mkt);
    g.gamma = c.df_q * pdf_d1 / (mkt.spot * mkt.vol * c.sqrtT);
    g.vega  = S_df_q * pdf_d1 * c.sqrtT;

    if (opt.type == OptionType::Call) {
        const double Nd1 = norm_cdf(c.d1);
        const double Nd2 = norm_cdf(c.d2);
        g.delta = c.df_q * Nd1;
        g.theta = -(S_df_q * pdf_d1 * mkt.vol) / (2.0 * c.sqrtT)
                  - mkt.rate * K_df_r * Nd2
                  + mkt.dividend * S_df_q * Nd1;
        g.rho   = opt.maturity * K_df_r * Nd2;
    } else {
        const double Nmd1 = norm_cdf(-c.d1);
        const double Nmd2 = norm_cdf(-c.d2);
        g.delta = -c.df_q * Nmd1;
        g.theta = -(S_df_q * pdf_d1 * mkt.vol) / (2.0 * c.sqrtT)
                  + mkt.rate * K_df_r * Nmd2
                  - mkt.dividend * S_df_q * Nmd1;
        g.rho   = -opt.maturity * K_df_r * Nmd2;
    }
    return g;
}

double bs_implied_vol(const OptionSpec& opt,
                      const MarketInputs& mkt,
                      double market_price,
                      double tol,
                      int max_iter) noexcept {
    MarketInputs guess = mkt;
    guess.vol = 0.2; // reasonable seed
    for (int i = 0; i < max_iter; ++i) {
        const double price = bs_price(opt, guess);
        const auto g = bs_greeks(opt, guess);
        const double diff = price - market_price;
        if (std::abs(diff) < tol) {
            return guess.vol;
        }
        if (g.vega < 1e-12) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        guess.vol -= diff / g.vega;
        if (guess.vol <= 0.0) {
            guess.vol = 1e-6;
        }
    }
    return std::numeric_limits<double>::quiet_NaN();
}

} // namespace meridian::pricing
