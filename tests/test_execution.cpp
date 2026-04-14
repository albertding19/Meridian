#include "meridian/execution/journal.hpp"
#include "meridian/execution/matching_engine.hpp"
#include "meridian/execution/risk.hpp"
#include "meridian/execution/ring_buffer.hpp"
#include "meridian/execution/ticks.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

using namespace meridian::execution;

static int g_failures = 0;

static void check(bool ok, const char* label) {
    if (ok) std::printf("  ok   %s\n", label);
    else    { std::printf("  FAIL %s\n", label); ++g_failures; }
}

static Order make_order(OrderId id, Side side, double px, double qty,
                        OrderType type = OrderType::Limit,
                        TimeInForce tif = TimeInForce::Gtc,
                        AccountId account = kNoAccount) {
    Order o{};
    o.id       = id;
    o.symbol   = SymbolId("AAA");
    o.side     = side;
    o.type     = type;
    o.tif      = tif;
    o.price    = to_ticks(px);
    o.quantity = to_ticks(qty);
    o.ts       = 0;
    o.account  = account;
    return o;
}

int main() {
    std::printf("test_execution\n");

    // ---- Ticks parsing/formatting round trip ----
    {
        Ticks t = 0;
        check(parse_ticks("100",         t) && t == to_ticks(100.0),       "parse integer");
        check(parse_ticks("100.25",      t) && t == to_ticks(100.25),      "parse decimal");
        check(parse_ticks("-0.000000001",t) && t == -1,                    "parse negative smallest");
        check(parse_ticks("123.456789",  t) && t == 123456789000LL,        "parse 6 decimals");
        check(!parse_ticks("abc",   t),                                    "reject non-numeric");
        check(!parse_ticks("",      t),                                    "reject empty");
        check(format_ticks(to_ticks(100.25))     == "100.25",              "format trim zeros");
        check(format_ticks(to_ticks(1.0))        == "1.0",                 "format keeps one dp");
        check(format_ticks(-1)                    == "-0.000000001",       "format tiny negative");
    }

    // ---- OrderBook: price-time priority ----
    {
        OrderBook book;
        book.add_limit(make_order(1, Side::Buy, 100.0, 5));
        book.add_limit(make_order(2, Side::Buy, 100.0, 3));  // same price, later
        book.add_limit(make_order(3, Side::Buy,  99.0, 10));
        check(book.best_bid() == to_ticks(100.0), "best bid");
        check(book.depth(Side::Buy) == 2, "two bid levels");

        std::vector<Trade> trades;
        book.match(make_order(10, Side::Sell, 100.0, 6),
                   [&](const Trade& t) { trades.push_back(t); });
        check(trades.size() == 2,                       "two fills on sweep");
        check(trades[0].maker_id == 1,                  "first fill against oldest");
        check(trades[0].quantity == to_ticks(5.0),      "first fill qty");
        check(trades[1].maker_id == 2,                  "second fill against next");
        check(trades[1].quantity == to_ticks(1.0),      "second fill qty");
    }

    // ---- OrderBook: cancel ----
    {
        OrderBook book;
        book.add_limit(make_order(1, Side::Sell, 101.0, 5));
        book.add_limit(make_order(2, Side::Sell, 101.0, 5));
        check(book.cancel(1),               "cancel first");
        check(!book.cancel(1),              "cancel missing returns false");
        std::vector<Trade> trades;
        book.match(make_order(10, Side::Buy, 101.0, 5),
                   [&](const Trade& t) { trades.push_back(t); });
        check(trades.size() == 1 && trades[0].maker_id == 2, "skips cancelled order");
    }

    // ---- Matching engine: IOC does not rest ----
    {
        MatchingEngine eng;
        eng.on_order(make_order(1, Side::Sell, 100.0, 10));
        const auto trades = eng.on_order(
            make_order(2, Side::Buy, 100.0, 5, OrderType::Limit, TimeInForce::Ioc));
        check(trades == 1, "IOC trade");
        check(!eng.cancel(2), "IOC not resting");
        check(eng.book("AAA").best_ask() == to_ticks(100.0), "maker still present");
    }

    // ---- Self-trade prevention ----
    {
        OrderBook book;
        // Same account 7 has a resting SELL at 100.
        book.add_limit(make_order(1, Side::Sell, 100.0, 5, OrderType::Limit,
                                  TimeInForce::Gtc, /*account=*/7));
        // BUY from same account that would cross -> should be flagged.
        check(book.crosses_same_account(Side::Buy,  OrderType::Limit,
                                        to_ticks(100.0), 7),
              "STP: buy crosses same account");
        // BUY from a different account -> fine.
        check(!book.crosses_same_account(Side::Buy, OrderType::Limit,
                                         to_ticks(100.0), 8),
              "STP: buy from other account OK");
        // BUY from same account below the ask -> no cross.
        check(!book.crosses_same_account(Side::Buy, OrderType::Limit,
                                         to_ticks(99.0), 7),
              "STP: non-crossing limit OK");
        // Market order from same account with any same-side resting -> flagged.
        check(book.crosses_same_account(Side::Buy, OrderType::Market,
                                        OrderBook::kNoPrice, 7),
              "STP: market hits any same-account resting");
    }

    // ---- Risk gate: max qty ----
    {
        RiskConfig cfg;
        cfg.max_order_qty = to_ticks(100.0);
        RiskGate gate(cfg);
        OrderBook empty_book;
        auto small = make_order(1, Side::Buy, 10.0, 50.0);
        small.account = 1;
        auto big = make_order(2, Side::Buy, 10.0, 200.0);
        big.account = 1;
        check(gate.check(small, empty_book) == RiskResult::Ok,           "risk: small passes");
        check(gate.check(big,   empty_book) == RiskResult::RejectMaxQty, "risk: big rejected");
    }

    // ---- Risk gate: max open orders ----
    {
        RiskConfig cfg;
        cfg.max_open_orders_per_account = 2;
        RiskGate gate(cfg);
        OrderBook empty_book;
        Order a = make_order(1, Side::Buy, 10.0, 1.0); a.account = 5;
        Order b = make_order(2, Side::Buy, 10.0, 1.0); b.account = 5;
        Order c = make_order(3, Side::Buy, 10.0, 1.0); c.account = 5;
        check(gate.check(a, empty_book) == RiskResult::Ok, "first order fits");
        gate.on_accept(a);
        check(gate.check(b, empty_book) == RiskResult::Ok, "second order fits");
        gate.on_accept(b);
        check(gate.check(c, empty_book) == RiskResult::RejectMaxOpenOrders, "third rejected");
        gate.on_cancel(1);
        check(gate.check(c, empty_book) == RiskResult::Ok, "after cancel fits again");
    }

    // ---- Journal: round trip replay ----
    {
        const std::string path = std::filesystem::temp_directory_path().string() + "/meridian_test_journal.log";
        std::remove(path.c_str());

        // Build a live engine, log its state, then rebuild from the log.
        MatchingEngine live;
        Journal jr;
        check(jr.open(path), "journal open");

        auto add = [&](const Order& o) {
            jr.log_add(o);
            live.on_order(o);
        };
        auto cxl = [&](OrderId id) {
            jr.log_cancel(id);
            live.cancel(id);
        };

        add(make_order(1, Side::Sell, 100.0, 10.0));
        add(make_order(2, Side::Buy,   99.0,  5.0));
        add(make_order(3, Side::Buy,   98.5,  7.0));
        cxl(2);
        jr.close();

        // Replay into a fresh engine.
        MatchingEngine replayed;
        Journal::Callbacks cb;
        cb.on_add    = [&](const Order& o)     { replayed.on_order(o); };
        cb.on_cancel = [&](OrderId id)         { replayed.cancel(id); };
        std::string err;
        check(Journal::replay(path, cb, nullptr, &err), "journal replay ok");

        check(replayed.book("AAA").best_ask() == to_ticks(100.0),   "replay best ask");
        check(replayed.book("AAA").best_bid() == to_ticks(98.5),    "replay best bid after cancel");
        check(replayed.book("AAA").total_orders() == 2,             "replay order count");

        std::remove(path.c_str());
    }

    // ---- Ring buffer: SPSC across threads ----
    {
        SpscRingBuffer<std::uint64_t, 1024> ring;
        constexpr std::uint64_t N = 100000;
        std::uint64_t observed_sum = 0;
        std::thread consumer([&] {
            std::uint64_t got = 0;
            std::uint64_t v;
            while (got < N) {
                if (ring.try_pop(v)) { observed_sum += v; ++got; }
            }
        });
        for (std::uint64_t i = 1; i <= N; ++i) {
            while (!ring.try_push(i)) { /* spin */ }
        }
        consumer.join();
        const std::uint64_t expected = N * (N + 1) / 2;
        check(observed_sum == expected, "SPSC sum matches");
    }

    std::printf("%s: %d failures\n", g_failures == 0 ? "PASS" : "FAIL", g_failures);
    return g_failures == 0 ? 0 : 1;
}
