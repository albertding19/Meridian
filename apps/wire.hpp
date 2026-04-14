#pragma once

// Shared wire protocol for the Meridian order gateway.
// Grammar (one instruction per line, whitespace-separated):
//
//   ADD    <id> <symbol> <BUY|SELL> <LIMIT|MARKET> <GTC|IOC> <price> <qty>
//   CANCEL <id>
//   QUIT
//
// Response grammar (produced by the matching side):
//
//   TRADE  <maker_id> <taker_id> <price> <qty>
//   ACK    <id> <trades>
//   CXL    <id> <ok|missing>
//   REJ    <reason>
//   BYE
//
// Prices and quantities are transmitted as decimal strings and converted
// to fixed-point Ticks internally. "100.25" becomes 100_250_000_000 ticks.

#include "meridian/execution/order.hpp"
#include "meridian/execution/ticks.hpp"

#include <cctype>
#include <cstdio>
#include <sstream>
#include <string>

namespace meridian::wire {

enum class Op { Add, Cancel, Quit, Unknown };

struct ParseResult {
    Op op = Op::Unknown;
    execution::Order add{};              // valid when op == Add
    execution::OrderId cancel_id = 0;    // valid when op == Cancel
    const char* reject_reason = nullptr; // non-null => reject this line
};

inline std::string upper(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

inline bool parse_side(const std::string& s, execution::Side& out) {
    const auto u = upper(s);
    if (u == "BUY")  { out = execution::Side::Buy;  return true; }
    if (u == "SELL") { out = execution::Side::Sell; return true; }
    return false;
}

inline bool parse_type(const std::string& s, execution::OrderType& out) {
    const auto u = upper(s);
    if (u == "LIMIT")  { out = execution::OrderType::Limit;  return true; }
    if (u == "MARKET") { out = execution::OrderType::Market; return true; }
    return false;
}

inline bool parse_tif(const std::string& s, execution::TimeInForce& out) {
    const auto u = upper(s);
    if (u == "GTC") { out = execution::TimeInForce::Gtc; return true; }
    if (u == "IOC") { out = execution::TimeInForce::Ioc; return true; }
    return false;
}

inline ParseResult parse_line(const std::string& line) {
    ParseResult r;
    std::istringstream ss(line);
    std::string op;
    if (!(ss >> op)) return r;
    const std::string op_u = upper(op);

    if (op_u == "ADD") {
        execution::OrderId id{};
        std::string symbol, side_s, type_s, tif_s, price_s, qty_s;
        if (!(ss >> id >> symbol >> side_s >> type_s >> tif_s >> price_s >> qty_s)) {
            r.reject_reason = "malformed_add";
            return r;
        }
        execution::Order o{};
        o.id     = id;
        o.symbol = execution::SymbolId(symbol.c_str());
        if (!parse_side(side_s, o.side)) { r.reject_reason = "bad_side"; return r; }
        if (!parse_type(type_s, o.type)) { r.reject_reason = "bad_type"; return r; }
        if (!parse_tif (tif_s,  o.tif))  { r.reject_reason = "bad_tif";  return r; }

        execution::Ticks price_ticks = 0, qty_ticks = 0;
        if (!execution::parse_ticks(price_s, price_ticks)) {
            r.reject_reason = "bad_price_format";
            return r;
        }
        if (!execution::parse_ticks(qty_s, qty_ticks)) {
            r.reject_reason = "bad_qty_format";
            return r;
        }
        if (qty_ticks <= 0) { r.reject_reason = "bad_qty"; return r; }
        if (o.type == execution::OrderType::Limit && price_ticks <= 0) {
            r.reject_reason = "bad_price";
            return r;
        }
        o.price    = price_ticks;
        o.quantity = qty_ticks;
        o.ts       = 0;
        o.account  = execution::kNoAccount;
        r.op  = Op::Add;
        r.add = o;
        return r;
    }
    if (op_u == "CANCEL") {
        execution::OrderId id{};
        if (!(ss >> id)) { r.reject_reason = "malformed_cancel"; return r; }
        r.op = Op::Cancel;
        r.cancel_id = id;
        return r;
    }
    if (op_u == "QUIT") { r.op = Op::Quit; return r; }

    r.reject_reason = "unknown_op";
    return r;
}

inline std::string format_trade(const execution::Trade& t) {
    std::string s = "TRADE ";
    s += std::to_string(t.maker_id);
    s += ' ';
    s += std::to_string(t.taker_id);
    s += ' ';
    s += execution::format_ticks(t.price);
    s += ' ';
    s += execution::format_ticks(t.quantity);
    s += '\n';
    return s;
}

inline std::string format_ack(execution::OrderId id, std::size_t trades) {
    char buf[64];
    std::snprintf(buf, sizeof(buf),
        "ACK %llu %zu\n", static_cast<unsigned long long>(id), trades);
    return std::string(buf);
}

inline std::string format_cxl(execution::OrderId id, bool ok) {
    char buf[64];
    std::snprintf(buf, sizeof(buf),
        "CXL %llu %s\n", static_cast<unsigned long long>(id), ok ? "ok" : "missing");
    return std::string(buf);
}

inline std::string format_rej(const char* reason) {
    std::string s = "REJ ";
    s += reason;
    s += '\n';
    return s;
}

} // namespace meridian::wire
