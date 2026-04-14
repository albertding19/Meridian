#include "cli.hpp"

#include "meridian/pricing/binomial.hpp"
#include "meridian/pricing/black_scholes.hpp"
#include "meridian/pricing/monte_carlo.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace meridian::pricing;
namespace cli = meridian::cli;

static const char* kUsage =
    "Usage: meridian_price [options]\n"
    "\n"
    "  --type call|put            (required)\n"
    "  --spot <S>                 (required)\n"
    "  --strike <K>               (required)\n"
    "  --maturity <T years>       (required)\n"
    "  --vol <sigma>              (required, unless --iv)\n"
    "  --rate <r>                 default 0.0\n"
    "  --div <q>                  default 0.0\n"
    "  --method bs|crr|mc|all     default bs\n"
    "  --exercise euro|american   default euro (crr only)\n"
    "  --steps <n>                default 500 (crr)\n"
    "  --paths <n>                default 200000 (mc)\n"
    "  --seed <n>                 default 42 (mc)\n"
    "  --greeks                   also emit Black-Scholes Greeks\n"
    "  --iv <market_price>        solve implied vol and exit\n"
    "\n"
    "Output format: one `key value` per line (machine-readable).\n";

int main(int argc, char** argv) {
    if (argc < 2 || cli::flag(argc, argv, "--help") || cli::flag(argc, argv, "-h")) {
        std::fputs(kUsage, stderr);
        return argc < 2 ? 2 : 0;
    }

    const std::string type_s = cli::require(argc, argv, "--type", kUsage);
    OptionType type;
    if (type_s == "call")      type = OptionType::Call;
    else if (type_s == "put")  type = OptionType::Put;
    else {
        std::fprintf(stderr, "error: --type must be call or put (got %s)\n", type_s.c_str());
        return 2;
    }

    OptionSpec opt{
        type,
        cli::require_double(argc, argv, "--strike",   kUsage),
        cli::require_double(argc, argv, "--maturity", kUsage),
    };
    MarketInputs mkt{
        cli::require_double(argc, argv, "--spot", kUsage),
        cli::opt_double(argc, argv, "--rate", 0.0),
        cli::opt_double(argc, argv, "--div",  0.0),
        /*vol=*/0.0,
    };

    // Implied vol mode.
    if (const char* iv_px = cli::opt(argc, argv, "--iv")) {
        const double market_px = std::atof(iv_px);
        const double iv = bs_implied_vol(opt, mkt, market_px);
        if (std::isnan(iv)) {
            std::fprintf(stderr, "error: implied vol did not converge\n");
            return 1;
        }
        std::printf("implied_vol %.10f\n", iv);
        return 0;
    }

    mkt.vol = cli::require_double(argc, argv, "--vol", kUsage);
    if (mkt.vol <= 0.0) {
        std::fprintf(stderr, "error: --vol must be positive\n");
        return 2;
    }

    const std::string method = cli::opt_str(argc, argv, "--method", "bs");

    auto run_bs = [&]() {
        std::printf("bs_price %.10f\n", bs_price(opt, mkt));
    };
    auto run_crr = [&]() {
        const std::string ex = cli::opt_str(argc, argv, "--exercise", "euro");
        const Exercise e = (ex == "american") ? Exercise::American : Exercise::European;
        const int steps = static_cast<int>(cli::opt_int(argc, argv, "--steps", 500));
        std::printf("crr_price %.10f\n", crr_price(opt, mkt, e, steps));
        std::printf("crr_exercise %s\n", ex.c_str());
        std::printf("crr_steps %d\n", steps);
    };
    auto run_mc = [&]() {
        const auto paths = static_cast<std::uint64_t>(
            cli::opt_int(argc, argv, "--paths", 200000));
        const auto seed  = static_cast<std::uint64_t>(
            cli::opt_int(argc, argv, "--seed", 42));
        const auto r = mc_price(opt, mkt, paths, seed);
        std::printf("mc_price %.10f\n", r.price);
        std::printf("mc_std_error %.10f\n", r.std_error);
        std::printf("mc_paths %llu\n", static_cast<unsigned long long>(paths));
    };

    if (method == "bs")       run_bs();
    else if (method == "crr") run_crr();
    else if (method == "mc")  run_mc();
    else if (method == "all") { run_bs(); run_crr(); run_mc(); }
    else {
        std::fprintf(stderr, "error: --method must be bs|crr|mc|all (got %s)\n", method.c_str());
        return 2;
    }

    if (cli::flag(argc, argv, "--greeks")) {
        const auto g = bs_greeks(opt, mkt);
        std::printf("delta %.10f\n", g.delta);
        std::printf("gamma %.10f\n", g.gamma);
        std::printf("vega %.10f\n",  g.vega);
        std::printf("theta %.10f\n", g.theta);
        std::printf("rho %.10f\n",   g.rho);
    }
    return 0;
}
