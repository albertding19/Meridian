#include "meridian/execution/journal.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>

namespace meridian::execution {

namespace {

char side_char(Side s)          { return s == Side::Buy      ? 'B' : 'S'; }
char type_char(OrderType t)     { return t == OrderType::Limit ? 'L' : 'M'; }
char tif_char(TimeInForce t)    { return t == TimeInForce::Gtc ? 'G' : 'I'; }

bool parse_side(char c, Side& out) {
    if (c == 'B') { out = Side::Buy;  return true; }
    if (c == 'S') { out = Side::Sell; return true; }
    return false;
}
bool parse_type(char c, OrderType& out) {
    if (c == 'L') { out = OrderType::Limit;  return true; }
    if (c == 'M') { out = OrderType::Market; return true; }
    return false;
}
bool parse_tif(char c, TimeInForce& out) {
    if (c == 'G') { out = TimeInForce::Gtc; return true; }
    if (c == 'I') { out = TimeInForce::Ioc; return true; }
    return false;
}

} // namespace

Journal::~Journal() { close(); }

bool Journal::open(const std::string& path, SyncMode sync) {
    close();
    sync_ = sync;
    fp_ = std::fopen(path.c_str(), "ab+");
    if (!fp_) return false;
    std::setvbuf(fp_, nullptr, _IOFBF, 65536);
    return true;
}

void Journal::close() {
    if (fp_) {
        flush_and_sync();
        std::fclose(fp_);
        fp_ = nullptr;
    }
}

void Journal::flush_and_sync() {
    if (!fp_) return;
    std::fflush(fp_);
    if (sync_ == SyncMode::OnWrite) {
        ::fsync(::fileno(fp_));
    }
}

void Journal::log_add(const Order& o) {
    if (!fp_) return;
    ++seq_;
    std::fprintf(fp_,
        "%llu ADD %llu %u %s %c %c %c %lld %lld %llu\n",
        static_cast<unsigned long long>(seq_),
        static_cast<unsigned long long>(o.id),
        static_cast<unsigned>(o.account),
        o.symbol.data,
        side_char(o.side), type_char(o.type), tif_char(o.tif),
        static_cast<long long>(o.price),
        static_cast<long long>(o.quantity),
        static_cast<unsigned long long>(o.ts));
    flush_and_sync();
}

void Journal::log_cancel(OrderId id) {
    if (!fp_) return;
    ++seq_;
    std::fprintf(fp_, "%llu CXL %llu\n",
        static_cast<unsigned long long>(seq_),
        static_cast<unsigned long long>(id));
    flush_and_sync();
}

bool Journal::replay(const std::string& path, const Callbacks& cb,
                     std::uint64_t* last_seq, std::string* err) {
    std::ifstream in(path);
    if (!in) {
        // Missing file is fine — fresh start.
        if (last_seq) *last_seq = 0;
        return true;
    }
    std::uint64_t seq = 0;
    std::string line;
    std::size_t lineno = 0;
    while (std::getline(in, line)) {
        ++lineno;
        if (line.empty()) continue;
        std::istringstream ss(line);
        std::uint64_t rec_seq;
        std::string op;
        if (!(ss >> rec_seq >> op)) {
            if (err) *err = "malformed record at line " + std::to_string(lineno);
            return false;
        }
        seq = rec_seq;
        if (op == "ADD") {
            unsigned long long id = 0;
            unsigned           acct = 0;
            std::string        symbol;
            char side_s = 0, type_s = 0, tif_s = 0;
            long long          price_raw = 0, qty_raw = 0;
            unsigned long long ts = 0;
            if (!(ss >> id >> acct >> symbol >> side_s >> type_s >> tif_s
                     >> price_raw >> qty_raw >> ts)) {
                if (err) *err = "malformed ADD at line " + std::to_string(lineno);
                return false;
            }
            Order o{};
            o.id       = static_cast<OrderId>(id);
            o.symbol   = SymbolId(symbol.c_str());
            if (!parse_side(side_s, o.side) ||
                !parse_type(type_s, o.type) ||
                !parse_tif (tif_s,  o.tif)) {
                if (err) *err = "bad ADD enum at line " + std::to_string(lineno);
                return false;
            }
            o.price    = static_cast<Ticks>(price_raw);
            o.quantity = static_cast<Qty>(qty_raw);
            o.ts       = static_cast<Timestamp>(ts);
            o.account  = static_cast<AccountId>(acct);
            if (cb.on_add) cb.on_add(o);
        } else if (op == "CXL") {
            unsigned long long id = 0;
            if (!(ss >> id)) {
                if (err) *err = "malformed CXL at line " + std::to_string(lineno);
                return false;
            }
            if (cb.on_cancel) cb.on_cancel(static_cast<OrderId>(id));
        } else {
            if (err) *err = "unknown record '" + op + "' at line " + std::to_string(lineno);
            return false;
        }
    }
    if (last_seq) *last_seq = seq;
    return true;
}

} // namespace meridian::execution
