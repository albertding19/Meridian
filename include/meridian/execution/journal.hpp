#pragma once

#include "meridian/execution/order.hpp"

#include <cstdio>
#include <functional>
#include <string>

namespace meridian::execution {

// Append-only write-ahead journal for the matching engine.
//
// Every ADD and CANCEL that is accepted by risk and handed to the engine is
// written to the journal before being acknowledged to the client. On startup
// the server replays the journal to reconstruct book state.
//
// The on-disk format is a plain-text, space-separated record per line so that
// the journal doubles as a human-readable audit log:
//
//   <seq> ADD <id> <account> <symbol> <side> <type> <tif> <price> <qty> <ts>
//   <seq> CXL <id>
//
// <side>=B|S, <type>=L|M, <tif>=G|I. Prices and quantities are written as
// raw integer ticks so parsing is unambiguous and lossless.
class Journal {
public:
    enum class SyncMode {
        None,     // no fsync — fast, but a crash loses the tail
        OnWrite,  // fsync after every record — durable, slower
    };

    Journal() = default;
    ~Journal();
    Journal(const Journal&) = delete;
    Journal& operator=(const Journal&) = delete;

    // Open the journal for appending. Creates the file if missing.
    bool open(const std::string& path, SyncMode sync = SyncMode::OnWrite);
    void close();
    bool is_open() const noexcept { return fp_ != nullptr; }

    void log_add(const Order& o);
    void log_cancel(OrderId id);

    std::uint64_t sequence() const noexcept { return seq_; }

    // Replay a journal file line-by-line, calling into the caller-provided
    // sinks. Does not require the Journal to be open for writing.
    struct Callbacks {
        std::function<void(const Order&)> on_add;
        std::function<void(OrderId)>      on_cancel;
    };
    static bool replay(const std::string& path, const Callbacks& cb,
                       std::uint64_t* last_seq = nullptr,
                       std::string* err = nullptr);

private:
    void flush_and_sync();

    std::FILE*    fp_   = nullptr;
    SyncMode      sync_ = SyncMode::OnWrite;
    std::uint64_t seq_  = 0;
};

} // namespace meridian::execution
