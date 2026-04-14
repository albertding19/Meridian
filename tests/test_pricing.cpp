#include "meridian/pricing/binomial.hpp"
#include "meridian/pricing/black_scholes.hpp"
#include "meridian/pricing/monte_carlo.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace meridian::pricing;

static int g_failures = 0;

static void expect_near(double actual, double expected, double tol, const char* label) {
    const double diff = std::abs(actual - expected);
    if (diff > tol) {
        std::printf("  FAIL %s: expected %.6f, got %.6f (|diff|=%.6f > tol=%.6f)\n",
                    label, expected, actual, diff, tol);
        ++g_failures;
    } else {
        std::printf("  ok   %s: %.6f (tol %.6f)\n", label, actual, tol);
    }
}

int main() {
    std::printf("test_pricing\n");

    // Put-call parity: C - P = S*e^{-qT} - K*e^{-rT}
    const OptionSpec call{OptionType::Call, 100.0, 1.0};
    const OptionSpec put {OptionType::Put,  100.0, 1.0};
    const MarketInputs mkt{100.0, 0.05, 0.02, 0.25};

    const double c = bs_price(call, mkt);
    const double p = bs_price(put,  mkt);
    const double parity_lhs = c - p;
    const double parity_rhs = mkt.spot * std::exp(-mkt.dividend * call.maturity)
                            - call.strike * std::exp(-mkt.rate * call.maturity);
    expect_near(parity_lhs, parity_rhs, 1e-10, "put-call parity");

    // Binomial European should converge to BS.
    const double bin_eu = crr_price(call, mkt, Exercise::European, 2000);
    expect_near(bin_eu, c, 5e-2, "binomial European -> BS");

    // American call with zero dividend == European call.
    MarketInputs nodiv = mkt;
    nodiv.dividend = 0.0;
    const double am_nodiv = crr_price(call, nodiv, Exercise::American, 1000);
    const double bs_nodiv = bs_price(call, nodiv);
    expect_near(am_nodiv, bs_nodiv, 5e-2, "American call (no div) == BS");

    // Monte Carlo within ~3 standard errors.
    const auto mc = mc_price(call, mkt, 200000, 42);
    expect_near(mc.price, c, 4.0 * mc.std_error + 1e-2, "monte carlo price");

    // Delta sanity: call delta in [0, 1], put delta in [-1, 0].
    const auto gc = bs_greeks(call, mkt);
    const auto gp = bs_greeks(put,  mkt);
    if (!(gc.delta > 0.0 && gc.delta < 1.0)) {
        std::printf("  FAIL call delta out of range: %.6f\n", gc.delta);
        ++g_failures;
    }
    if (!(gp.delta > -1.0 && gp.delta < 0.0)) {
        std::printf("  FAIL put delta out of range: %.6f\n", gp.delta);
        ++g_failures;
    }

    // Implied vol round trip.
    const double iv = bs_implied_vol(call, mkt, c);
    expect_near(iv, mkt.vol, 1e-6, "implied vol round trip");

    std::printf("%s: %d failures\n", g_failures == 0 ? "PASS" : "FAIL", g_failures);
    return g_failures == 0 ? 0 : 1;
}
