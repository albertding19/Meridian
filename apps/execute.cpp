#include "cli.hpp"
#include "wire.hpp"

#include "meridian/execution/journal.hpp"
#include "meridian/execution/latency.hpp"
#include "meridian/execution/matching_engine.hpp"
#include "meridian/execution/risk.hpp"
#include "meridian/execution/ticks.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace meridian::execution;
namespace cli  = meridian::cli;
namespace wire = meridian::wire;

static const char* kUsage =
    "Usage: meridian_execute [options]\n"
    "\n"
    "Drives a line-oriented order stream into a price-time priority matching\n"
    "engine. See apps/wire.hpp for the grammar.\n"
    "\n"
    "I/O:\n"
    "  --orders <path>         instruction file (default stdin; '-' for stdin)\n"
    "  --stats                 emit latency summary to stderr on exit\n"
    "  --quiet                 suppress ACK/CXL; keep TRADE lines\n"
    "\n"
    "Durability:\n"
    "  --journal <path>        append every accepted ADD/CXL to a WAL\n"
    "  --no-fsync              fast mode: skip fsync on every record\n"
    "  --replay                replay <journal> before processing new orders\n"
    "\n"
    "Risk gate (0 means no limit):\n"
    "  --max-order-qty <qty>        per-order quantity cap (decimal units)\n"
    "  --max-order-price <px>       per-order limit-price cap\n"
    "  --max-order-notional <val>   per-order notional cap (price * qty)\n"
    "  --max-open-orders <n>        open-order count cap per account\n"
    "  --no-stp                     disable self-trade prevention\n";

int main(int argc, char** argv) {
    if (cli::flag(argc, argv, "--help") || cli::flag(argc, argv, "-h")) {
        std::fputs(kUsage, stderr);
        return 0;
    }

    const std::string orders_path  = cli::opt_str(argc, argv, "--orders", "-");
    const bool quiet    = cli::flag(argc, argv, "--quiet");
    const bool do_stats = cli::flag(argc, argv, "--stats");

    const std::string journal_path = cli::opt_str(argc, argv, "--journal", "");
    const bool        do_replay    = cli::flag(argc, argv, "--replay");
    const bool        no_fsync     = cli::flag(argc, argv, "--no-fsync");

    // Risk config. Values on the command line are decimal units; we convert
    // to the fixed-point Ticks space up front so the hot path is integer-only.
    RiskConfig risk_cfg;
    risk_cfg.max_order_qty       = to_ticks(cli::opt_double(argc, argv, "--max-order-qty",      0.0));
    risk_cfg.max_order_price     = to_ticks(cli::opt_double(argc, argv, "--max-order-price",    0.0));
    risk_cfg.max_order_notional  = to_ticks(cli::opt_double(argc, argv, "--max-order-notional", 0.0));
    risk_cfg.max_open_orders_per_account = static_cast<std::size_t>(
        cli::opt_int(argc, argv, "--max-open-orders", 0));
    risk_cfg.self_trade_prevention = !cli::flag(argc, argv, "--no-stp");

    std::size_t trade_count = 0;
    MatchingEngine eng([&](const Trade& t) {
        std::fputs(wire::format_trade(t).c_str(), stdout);
        ++trade_count;
    });
    RiskGate risk(risk_cfg);

    Journal journal;
    if (!journal_path.empty()) {
        const auto sync = no_fsync ? Journal::SyncMode::None : Journal::SyncMode::OnWrite;
        if (!journal.open(journal_path, sync)) {
            std::fprintf(stderr, "error: cannot open journal %s\n", journal_path.c_str());
            return 1;
        }
    }

    // Replay path: apply the on-disk journal into the engine without
    // broadcasting the re-derived trades back out. Also re-seed the risk
    // gate's per-account bookkeeping so STP stays consistent across restarts.
    if (do_replay && !journal_path.empty()) {
        auto saved_cb = eng.trade_callback();
        eng.set_trade_callback({}); // suppress broadcast during replay
        Journal::Callbacks cb;
        cb.on_add = [&](const Order& o) {
            eng.on_order(o);
            risk.on_accept(o);
        };
        cb.on_cancel = [&](OrderId id) {
            eng.cancel(id);
            risk.on_cancel(id);
        };
        std::string err;
        std::uint64_t last_seq = 0;
        if (!Journal::replay(journal_path, cb, &last_seq, &err)) {
            std::fprintf(stderr, "error: replay failed: %s\n", err.c_str());
            return 1;
        }
        eng.set_trade_callback(saved_cb);
        if (do_stats) {
            std::fprintf(stderr, "replayed %llu records\n",
                (unsigned long long)last_seq);
        }
    }

    std::istream* in = &std::cin;
    std::ifstream file;
    if (orders_path != "-") {
        file.open(orders_path);
        if (!file) {
            std::fprintf(stderr, "error: cannot open %s\n", orders_path.c_str());
            return 1;
        }
        in = &file;
    }

    std::vector<std::uint64_t> latencies;
    std::string line;
    std::size_t lineno = 0;
    std::size_t accepted = 0, cancelled = 0, rejected = 0;

    // Batch mode gets a single synthetic account so STP within the file works.
    constexpr AccountId kBatchAccount = 1;

    while (std::getline(*in, line)) {
        ++lineno;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto hash = line.find('#');
        if (hash != std::string::npos) line.erase(hash);

        auto parsed = wire::parse_line(line);

        if (parsed.reject_reason) {
            std::printf("REJ %zu %s\n", lineno, parsed.reject_reason);
            ++rejected;
            continue;
        }
        switch (parsed.op) {
        case wire::Op::Add: {
            parsed.add.account = kBatchAccount;

            // Risk check against a const book reference. The engine will
            // look up the per-symbol book itself inside on_order, but the
            // risk gate needs the same book view for STP — we fetch it via
            // the engine's read-only accessor, falling back to an empty
            // book if the symbol has never been seen.
            const OrderBook* book_ptr = nullptr;
            OrderBook empty_book_fallback;
            try {
                book_ptr = &eng.book(parsed.add.symbol.str());
            } catch (...) {
                book_ptr = &empty_book_fallback;
            }
            const RiskResult rr = risk.check(parsed.add, *book_ptr);
            if (rr != RiskResult::Ok) {
                std::printf("REJ %zu %s\n", lineno, risk_reason(rr));
                ++rejected;
                break;
            }

            // Journal BEFORE handing to the engine so a crash leaves a
            // record of the intended action.
            journal.log_add(parsed.add);
            risk.on_accept(parsed.add);

            const auto t0 = LatencyTimer::now();
            const std::size_t trades_here = eng.on_order(parsed.add);
            const auto t1 = LatencyTimer::now();
            latencies.push_back(LatencyTimer::nanos_between(t0, t1));

            // If the order didn't rest (market, IOC, fully filled GTC), drop
            // it from the risk gate's open-order bookkeeping. We can detect
            // "not resting" by checking whether eng.cancel would succeed —
            // cheap enough for the batch tool.
            const bool resting =
                parsed.add.type == OrderType::Limit &&
                parsed.add.tif  == TimeInForce::Gtc &&
                (trades_here == 0 || eng.book(parsed.add.symbol.str())
                    .total_orders() > 0);
            if (!resting) {
                risk.on_fully_filled(parsed.add.id);
            }

            if (!quiet) std::fputs(wire::format_ack(parsed.add.id, trades_here).c_str(), stdout);
            ++accepted;
            break;
        }
        case wire::Op::Cancel: {
            const bool ok = eng.cancel(parsed.cancel_id);
            if (ok) {
                journal.log_cancel(parsed.cancel_id);
                risk.on_cancel(parsed.cancel_id);
            }
            if (!quiet) std::fputs(wire::format_cxl(parsed.cancel_id, ok).c_str(), stdout);
            if (ok) ++cancelled; else ++rejected;
            break;
        }
        case wire::Op::Quit:
            goto done;
        case wire::Op::Unknown:
            break;
        }
    }
done:
    journal.close();

    if (do_stats) {
        std::fprintf(stderr, "accepted %zu\n",  accepted);
        std::fprintf(stderr, "cancelled %zu\n", cancelled);
        std::fprintf(stderr, "rejected %zu\n",  rejected);
        std::fprintf(stderr, "trades %zu\n",    trade_count);
        if (!latencies.empty()) {
            std::sort(latencies.begin(), latencies.end());
            const auto pct = [&](double p) {
                const std::size_t idx = std::min(
                    latencies.size() - 1,
                    static_cast<std::size_t>(p * static_cast<double>(latencies.size())));
                return latencies[idx];
            };
            std::fprintf(stderr, "latency_p50_ns %llu\n", (unsigned long long)pct(0.50));
            std::fprintf(stderr, "latency_p90_ns %llu\n", (unsigned long long)pct(0.90));
            std::fprintf(stderr, "latency_p99_ns %llu\n", (unsigned long long)pct(0.99));
            std::fprintf(stderr, "latency_max_ns %llu\n", (unsigned long long)latencies.back());
        }
    }
    return 0;
}
