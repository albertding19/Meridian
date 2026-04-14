#include "cli.hpp"

#include "meridian/backtest/engine.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace meridian::backtest;
namespace cli = meridian::cli;

static const char* kUsage =
    "Usage: meridian_backtest --data <csv> --symbol <sym> [options]\n"
    "\n"
    "  --data <path>          CSV file: ts,open,high,low,close[,volume]\n"
    "                         (header row optional; use - for stdin)\n"
    "  --symbol <sym>         symbol label attached to each bar\n"
    "  --cash <amount>        starting cash (default 100000)\n"
    "  --strategy sma_cross   only strategy supported today\n"
    "  --fast <n>             SMA fast window  (default 10)\n"
    "  --slow <n>             SMA slow window  (default 30)\n"
    "  --size <qty>           order size per signal (default 100)\n"
    "  --slippage-bps <bps>   per-side slippage in bps (default 0)\n"
    "  --bars-per-year <n>    annualisation factor  (default 252)\n"
    "  --print-equity         write ts,equity lines to stdout\n"
    "  --print-fills          write fills to stderr\n";

namespace {

std::vector<std::string> split(const std::string& line, char delim) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : line) {
        if (c == delim) { out.push_back(cur); cur.clear(); }
        else            { cur.push_back(c); }
    }
    out.push_back(cur);
    return out;
}

bool looks_numeric(const std::string& s) {
    if (s.empty()) return false;
    for (char c : s) {
        if (!(std::isdigit(static_cast<unsigned char>(c)) || c == '-' || c == '.' || c == '+' || c == 'e' || c == 'E')) {
            return false;
        }
    }
    return true;
}

BarFeed load_csv(std::istream& in, const std::string& symbol) {
    BarFeed feed;
    std::string line;
    bool first = true;
    std::size_t lineno = 0;
    while (std::getline(in, line)) {
        ++lineno;
        if (line.empty()) continue;
        if (line.back() == '\r') line.pop_back();
        auto cols = split(line, ',');
        if (cols.size() < 5) {
            std::fprintf(stderr, "warning: line %zu has %zu columns, skipping\n", lineno, cols.size());
            continue;
        }
        // Detect and skip header row (first line, non-numeric first column).
        if (first) {
            first = false;
            if (!looks_numeric(cols[0])) continue;
        }
        Bar bar{};
        bar.ts     = static_cast<Timestamp>(std::strtoull(cols[0].c_str(), nullptr, 10));
        bar.symbol = symbol;
        bar.open   = std::atof(cols[1].c_str());
        bar.high   = std::atof(cols[2].c_str());
        bar.low    = std::atof(cols[3].c_str());
        bar.close  = std::atof(cols[4].c_str());
        bar.volume = cols.size() > 5 ? std::atof(cols[5].c_str()) : 0.0;
        feed.push(std::move(bar));
    }
    return feed;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || cli::flag(argc, argv, "--help") || cli::flag(argc, argv, "-h")) {
        std::fputs(kUsage, stderr);
        return argc < 2 ? 2 : 0;
    }

    const std::string data_path = cli::require(argc, argv, "--data",   kUsage);
    const std::string symbol    = cli::require(argc, argv, "--symbol", kUsage);
    const double starting_cash  = cli::opt_double(argc, argv, "--cash", 100000.0);

    BarFeed feed;
    if (data_path == "-") {
        feed = load_csv(std::cin, symbol);
    } else {
        std::ifstream f(data_path);
        if (!f) {
            std::fprintf(stderr, "error: cannot open %s\n", data_path.c_str());
            return 1;
        }
        feed = load_csv(f, symbol);
    }
    if (feed.size() == 0) {
        std::fprintf(stderr, "error: no bars loaded from %s\n", data_path.c_str());
        return 1;
    }

    ExecutionConfig cfg;
    cfg.slippage_bps = cli::opt_double(argc, argv, "--slippage-bps", 0.0);

    Engine engine(std::move(feed), starting_cash, cfg);

    const std::string strategy_name = cli::opt_str(argc, argv, "--strategy", "sma_cross");
    if (strategy_name != "sma_cross") {
        std::fprintf(stderr, "error: unknown --strategy %s\n", strategy_name.c_str());
        return 2;
    }
    const auto fast = static_cast<std::size_t>(cli::opt_int(argc, argv, "--fast", 10));
    const auto slow = static_cast<std::size_t>(cli::opt_int(argc, argv, "--slow", 30));
    const double size = cli::opt_double(argc, argv, "--size", 100.0);
    if (fast >= slow) {
        std::fprintf(stderr, "error: --fast (%zu) must be less than --slow (%zu)\n", fast, slow);
        return 2;
    }

    SmaCrossStrategy strategy(symbol, fast, slow, size);
    const BacktestResult result = engine.run(strategy);

    if (cli::flag(argc, argv, "--print-fills")) {
        for (const auto& f : result.portfolio.fills()) {
            std::fprintf(stderr, "fill ts=%llu %s %s qty=%.4f px=%.4f\n",
                static_cast<unsigned long long>(f.ts),
                f.symbol.c_str(),
                f.side == Side::Buy ? "BUY" : "SELL",
                f.quantity, f.price);
        }
    }

    if (cli::flag(argc, argv, "--print-equity")) {
        const auto& bars = result.portfolio.fills(); (void)bars;
        for (std::size_t i = 0; i < result.equity_curve.size(); ++i) {
            std::printf("%zu %.6f\n", i, result.equity_curve[i]);
        }
        return 0;
    }

    const double ending_equity = result.equity_curve.back();
    std::printf("bars %zu\n",           result.metrics.bars);
    std::printf("fills %zu\n",          result.portfolio.fills().size());
    std::printf("starting_cash %.4f\n", result.portfolio.starting_cash());
    std::printf("ending_equity %.4f\n", ending_equity);
    std::printf("total_return %.6f\n",  result.metrics.total_return);
    std::printf("annualized_return %.6f\n", result.metrics.annualized_return);
    std::printf("annualized_vol %.6f\n",    result.metrics.annualized_vol);
    std::printf("sharpe %.6f\n",        result.metrics.sharpe);
    std::printf("max_drawdown %.6f\n",  result.metrics.max_drawdown);
    return 0;
}
